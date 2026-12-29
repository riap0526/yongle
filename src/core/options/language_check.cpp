// See language_check.h.
#include "core/options/language_check.h"

#include "core/diag/guard.h"
#include "core/game.h"
#include "core/lang/convert.h"
#include "core/lang/eng_check.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/options/menu.h"
#include "core/options/menu_text.h"
#include "core/options/options_host.h"
#include "core/platform/files.h"
#include "core/ui/notice.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace core::options::language_check {
namespace {

namespace mt = core::options::menu_text;
namespace check = core::lang::check;
using core::lang::Str;
using core::lang::Tr;

const core::lang::GameFiles *g_files = nullptr;
const check::GameTexts *g_texts = nullptr;
int g_seen = -1;          // core::lang::g_changes at the last run
bool g_foldersDone = false; // the folders that are no usable language: looked at once
bool g_forTest = false;
std::string g_base;                     // "" in the game
const wchar_t *g_oursForTest = nullptr;
core::diag::Feature g_feature{"check of a language (core/options/language_check)"};

// Measures with the game's painter and draws nothing.
class MeasuringPainter : public Painter {
public:
    MeasuringPainter(Painter &real, std::vector<check::Cut> *cuts) : real_(real), cuts_(cuts) {}
    void Where(std::string where) { where_ = std::move(where); }

    void Panel(int, int, int, int) override {}
    void Inset(int, int, int, int) override {}
    void ButtonBar(int, int, int, int) override {}
    void Frame(int, int, int, int) override {}
    void Strip(int, int, int) override {}
    void Check(int, int, bool) override {}
    void ArrowButton(int, int, Arrow, ArrowState) override {}
    void Knob(int, int) override {}
    void Thumb(int, int) override {}
    void Line(int, int, int) override {}
    void Text(const char *, int, int, Font) override {}
    int TextWidth(const char *text, Font f) override { return real_.TextWidth(text, f); }
    void TipBox(int, int, int, int) override {}
    void NameText(const std::string &, const std::string &, int, int, Font) override {}
    int NameTextWidth(const std::string &name, const std::string &whole, Font f) override
    {
        return real_.NameTextWidth(name, whole, f);
    }
    void WasCut(const std::string &whole, const std::string &shown, int room, Font f) override
    {
        for (const check::Cut &c : *cuts_) {
            if (c.text == whole && c.room == room) {
                return;
            }
        }
        cuts_->push_back(check::Cut{whole, shown, real_.TextWidth(whole.c_str(), f), room, where_});
    }

private:
    Painter &real_;
    std::vector<check::Cut> *cuts_;
    std::string where_;
};

int Held(const void *ctx)
{
    return static_cast<int>(reinterpret_cast<intptr_t>(ctx));
}

void Hold(Value *v, int value)
{
    v->get = &Held;
    v->set = nullptr;
    v->ctx = reinterpret_cast<const void *>(static_cast<intptr_t>(value));
}

// How many values of a row are to be seen.
int ValuesOf(const Row &r)
{
    switch (r.kind) {
    case Kind::Choice: return std::max(1, static_cast<int>(r.choices.size()));
    case Kind::Check:
    case Kind::Slider: // the smallest (automatic, where it has that) and the largest
    case Kind::CheckSlider: return 2;
    default: return 1;
    }
}

bool Gate(const Page &page, const Row &row)
{
    if (row.id.empty()) {
        return false;
    }
    for (const Category &c : page.categories) {
        for (const Row &r : c.rows) {
            if (r.shownIfId == row.id) {
                return true;
            }
        }
    }
    return false;
}

void DrawScrolled(Window &w, Painter &p)
{
    constexpr int kRows = 5; // fewer than are seen at once
    for (int before = -1; w.FirstRow() != before;) {
        before = w.FirstRow();
        w.Draw(p);
        w.Wheel(-kRows);
    }
}

// The line under the Hotkeys window's rows in its turns, with a row that waits for a key.
void KeyNotes(Window &w, const Category &category, Painter &p)
{
    const auto key = std::find_if(category.rows.begin(), category.rows.end(), [](const Row &r) { return r.kind == Kind::Key; });
    if (key == category.rows.end()) {
        return;
    }
    const struct {
        std::string text;
        bool error; // drawn in another font
    } notes[] = {{Tr(mt::kKeyNotChanged), false},
                 {Tr(mt::kKeyClearHint), false},
                 {Tr(mt::kKeyNotUsable), true},
                 {Tr(mt::kKeyReserved), true},
                 {core::lang::Format(mt::kKeyInUse, "Ctrl+Shift+F12", key->label), true}};
    for (const auto &note : notes) {
        w.WaitForCheck(note.text, note.error);
        w.Draw(p);
    }
}

// --- the files ---

std::wstring Wide(const std::string &ansi)
{
    std::wstring out(static_cast<size_t>(MultiByteToWideChar(CP_ACP, 0, ansi.data(), static_cast<int>(ansi.size()), nullptr, 0)),
                     L'\0');
    MultiByteToWideChar(CP_ACP, 0, ansi.data(), static_cast<int>(ansi.size()), out.data(), static_cast<int>(out.size()));
    return out;
}

bool ReadWhole(const std::wstring &path, std::string *out, DWORD most = 16u << 20)
{
    out->clear();
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    const DWORD size = GetFileSize(f, nullptr);
    DWORD got = 0;
    bool ok = size != INVALID_FILE_SIZE && size <= most;
    if (ok && size > 0) {
        out->resize(size);
        ok = ReadFile(f, out->data(), size, &got, nullptr) && got == size;
    }
    CloseHandle(f);
    return ok;
}

bool WriteWhole(const std::wstring &path, const std::string &text)
{
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD done = 0;
    const bool ok = WriteFile(f, text.data(), static_cast<DWORD>(text.size()), &done, nullptr) && done == text.size();
    return CloseHandle(f) && ok;
}

constexpr char kWritten[] = "# As the game wrote it: ";

// The file with a last line that tells whether somebody has changed it since.
std::string Signed(const std::string &text)
{
    return text + kWritten + core::lang::Fingerprint(text.c_str()) + "\r\n";
}

bool AsWritten(const std::string &file)
{
    const size_t at = file.rfind(kWritten);
    return at != std::string::npos && Signed(file.substr(0, at)) == file;
}

// The file under a name that is not taken yet: <name>.old.txt, <name>.old2.txt, ...
bool PutAside(const std::wstring &folder, const wchar_t *name)
{
    for (int n = 1; n < 1000; ++n) {
        const std::wstring old = folder + name + L".old" + (n > 1 ? std::to_wstring(n) : L"") + L".txt";
        if (MoveFileW((folder + name + L".txt").c_str(), old.c_str())) {
            return true;
        }
        if (GetLastError() != ERROR_ALREADY_EXISTS && GetLastError() != ERROR_FILE_EXISTS) {
            return false;
        }
    }
    return false;
}

// A file to go on with. One that is there is written over only when it is as the game wrote it: somebody's work stays.
bool WriteSheet(const std::wstring &folder, const wchar_t *name, const std::string &text)
{
    if (text.empty()) {
        return true;
    }
    const std::wstring path = folder + name + L".txt";
    std::string there;
    const bool isThere = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    if (isThere && !(ReadWhole(path, &there) && AsWritten(there)) && !PutAside(folder, name)) {
        return false;
    }
    return WriteWhole(path, Signed(text));
}

bool WriteIn(const std::wstring &folder, const check::Made &made)
{
    CreateDirectoryW(folder.c_str(), nullptr);
    return WriteSheet(folder, L"common", made.common) && WriteSheet(folder, L"game", made.game) &&
           WriteWhole(folder + L"report.txt", made.report);
}

void Write(const std::string &language, const check::Made &made)
{
    const std::wstring name = Wide(language);
    const bool besideGame = g_forTest ? g_oursForTest == nullptr : core_files_where_now() == CORE_FILES_GAME_FOLDER;
    std::wstring folder = Wide(g_base) + L"languages\\" + name + L"\\check\\";
    bool ok = besideGame && WriteIn(folder, made);
    if (!ok) {
        const std::wstring ours = std::wstring(g_oursForTest ? g_oursForTest : core_files_folder()) + L"language_check\\";
        CreateDirectoryW(ours.c_str(), nullptr);
        folder = ours + name + L"\\";
        ok = WriteIn(folder, made);
    }
    core_log("language check: languages\\%s: %d of our texts in the language, %d not used, %d not translated, %d too wide; %s "
             "%ls",
             language.c_str(), made.shown, made.notUsed, made.notTranslated, made.tooWide,
             ok ? "report.txt is in" : "the report could NOT be written to", folder.c_str());
}

// --- one language ---

check::Given About(const std::string &folder)
{
    check::Given given(*g_texts);
    given.product = core_game()->product;
    given.version = core_game()->version;
    given.folder = folder;
    given.showable = &core::lang::ShowableNow;
    return given;
}

std::wstring PathIn(const std::string &folder, const char *name)
{
    return Wide(g_base + "languages\\" + folder + "\\" + name);
}

// Why a folder with a pack.ini is not among the languages.
std::string WhyNot(const std::string &folder, const core::lang::PackInfo &info)
{
    if (!core::lang::FolderNameUsable(folder)) {
        return "the folder's name can only have letters, digits, '-' and '_'";
    }
    if (_stricmp(folder.c_str(), core::lang::kAuto) == 0 || _stricmp(folder.c_str(), core::lang::kEnglish) == 0) {
        return "the folder's name has a meaning of its own in the settings; give it another one";
    }
    return info.ok ? "it has no text file that can be used" : "pack.ini: " + info.why;
}

void CheckUnusable()
{
    const std::vector<core::lang::Language> usable = core::lang::Languages(*g_files, g_base, false);
    WIN32_FIND_DATAA found;
    const HANDLE h = FindFirstFileA((g_base + "languages\\*").c_str(), &found);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        const std::string folder = found.cFileName;
        std::string ini;
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || folder == "." || folder == ".." ||
            std::any_of(usable.begin(), usable.end(), [&](const core::lang::Language &l) { return l.folder == folder; }) ||
            !ReadWhole(PathIn(folder, "pack.ini"), &ini, core::lang::kLargestPack) || !check::Asked(ini)) {
            continue; // one that is too large is told in the log only
        }
        check::Given given = About(folder);
        given.info = core::lang::ReadPack(ini, g_files->game);
        given.info.why = WhyNot(folder, given.info);
        given.info.ok = false;
        Write(folder, check::Make(given));
    } while (FindNextFileA(h, &found));
    FindClose(h);
}

// whole: whether the language's whole files are used at all.
check::GameFileFound GameFileIn(const std::string &folder, const core::lang::GameFile &file, bool whole)
{
    check::GameFileFound out;
    out.name = file.name;
    std::string lang, english;
    if (const char *lines = core::lang::LinesFile(file.kind); lines && ReadWhole(PathIn(folder, lines), &lang)) {
        out.lines = lines;
    }
    if (!whole) {
        return out;
    }
    out.there = ReadWhole(PathIn(folder, file.name), &lang);
    if (!out.there) {
        return out;
    }
    if (!ReadWhole(Wide(g_base + file.name), &english)) {
        out.verdict.why = "the English file to compare with cannot be read";
        return out;
    }
    switch (file.kind) {
    case core::lang::FileKind::Text:
        out.verdict = core::lang::CheckText(lang, english);
        if (out.verdict.ok) {
            out.verdict = core::lang::CheckCodes(lang, english);
        }
        if (out.verdict.ok && g_files->rooms) {
            const char *const editor = g_files->rooms->editorFile;
            out.verdict = core::lang::CheckRoom(lang, english, *g_files->rooms, editor && _stricmp(file.name, editor) == 0);
        }
        if (out.verdict.ok) {
            out.changedNames = check::ChangedNames(lang, english, *g_texts);
        }
        break;
    case core::lang::FileKind::Messages:
        out.verdict = core::lang::CheckMessages(lang, english);
        if (out.verdict.ok && g_files->rooms) {
            out.verdict = core::lang::CheckTitles(lang, english, *g_files->rooms);
        }
        break;
    case core::lang::FileKind::Keyed: out.verdict = core::lang::CheckKeyed(lang, english); break;
    }
    return out;
}

// The lines under the "Check for updates" button, which are only there after the browser could not be opened: as wide as a
// row of the options window beside its list.
void MeasureUpdates(Painter &real, std::vector<check::Cut> *cuts)
{
    const char *const page = core_game()->latest_page;
    if (!page || Tr(mt::kUpdatesFailed) == mt::kUpdatesFailed.english) {
        return;
    }
    const std::string note = core::lang::Format(mt::kUpdatesFailed, page);
    constexpr int kRoom = kWidth - 16 - Window::kListX - 2 * 16;
    for (size_t from = 0; from < note.size();) {
        const size_t end = std::min(note.find('\n', from), note.size());
        const int wide = real.TextWidth(note.substr(from, end - from).c_str(), Font::Disabled);
        if (wide > kRoom) {
            cuts->push_back(check::Cut{note, note, wide, kRoom, "under Check for updates, when the page can't be opened"});
        }
        from = end + 1;
    }
}

// The pause menu's items that are ours, and the messages in the city: one line of at most 460 pixels with a little room at its
// ends, and so many bytes of the game's.
void MeasureOthers(Painter &real, const MenuLook &pauseLook, std::vector<check::Cut> *cuts)
{
    MeasuringPainter p(real, cuts);
    p.Where("the pause menu");
    Menu menu;
    menu.SetLook(pauseLook);
    menu.Set(Tr(mt::kPauseTitle),
             {Tr(mt::kPauseContinue), Tr(mt::kMenuReplayMap), Tr(mt::kPauseOptions), Tr(mt::kMenuExitToMainMenu)});
    menu.Draw(p);
    constexpr int kNoticeRoom = 440, kNoticeBytes = core::ui::notice::kTextSize - 1;
    for (int i = 0; i < g_texts->count; ++i) {
        const Str text = g_texts->ours[i].Text();
        if (std::strncmp(text.key, "notice", 6) != 0 || text.key[6] != '.' || Tr(text) == text.english) {
            continue;
        }
        const std::string shown = Tr(text);
        const int bytes = static_cast<int>(std::strlen(core::lang::ForGame(shown.c_str()).Get()));
        const int wide = real.TextWidth(shown.c_str(), Font::Normal); // both games' font for them
        const std::string where = "a message in the city, one line";
        if (bytes > kNoticeBytes) {
            cuts->push_back(check::Cut{shown, "...", bytes, kNoticeBytes, where, true});
        }
        else if (wide > kNoticeRoom) {
            cuts->push_back(check::Cut{shown, shown, wide, kNoticeRoom, where});
        }
    }
}

struct Job {
    Painter &painter;
    const MenuLook &pauseLook;
};

void RunNow(void *p)
{
    const Job &job = *static_cast<const Job *>(p);
    const char *why = nullptr;
    if (!g_forTest && !core::lang::GameBase(&g_base, &why)) {
        return; // no language can be used then; the log says why
    }
    if (!g_foldersDone) {
        g_foldersDone = true;
        CheckUnusable();
    }
    const std::string folder = core::lang::Current();
    std::string ini;
    if (folder.empty() || !ReadWhole(PathIn(folder, "pack.ini"), &ini, core::lang::kLargestPack) || !check::Asked(ini)) {
        return;
    }
    const DWORD start = GetTickCount();
    check::Given given = About(folder);
    given.info = core::lang::ReadPack(ini, g_files->game);
    if (given.info.ok) {
        for (const char *name : {"common.txt", "game.txt"}) {
            check::OurFile file;
            file.name = name;
            file.there = ReadWhole(PathIn(folder, name), &file.text);
            given.ours.push_back(std::move(file));
        }
        for (int i = 0; i < g_files->count; ++i) {
            check::GameFileFound file = GameFileIn(folder, g_files->files[i], given.info.gameFilesOk);
            if (given.info.gameFilesOk || !file.lines.empty()) {
                given.gameFiles.push_back(std::move(file));
            }
        }
        struct Measuring {
            Painter &real;
            std::vector<check::Cut> *cuts;
        } measuring{job.painter, &given.cuts};
        options_host::EachWindow(
            [](void *ctx, Window &w, std::vector<Page> pages, const std::string &name) {
                const Measuring &m = *static_cast<const Measuring *>(ctx);
                Measure(w, pages, name, m.real, m.cuts);
            },
            &measuring);
        MeasureOthers(job.painter, job.pauseLook, &given.cuts);
        MeasureUpdates(job.painter, &given.cuts);
    }
    Write(folder, check::Make(given));
    core_log("language check: it took %lu ms", GetTickCount() - start);
}

bool Due()
{
    return g_files && g_seen != core::lang::g_changes.load(std::memory_order_acquire) && core::diag::Enabled(g_feature);
}

void Run(Painter &painter, const MenuLook &pauseLook)
{
    g_seen = core::lang::g_changes.load(std::memory_order_acquire);
    Job job{painter, pauseLook};
    if (!core::diag::Guarded(g_feature, &RunNow, &job)) {
        core_log("language check: stopped by an error; there is no report");
    }
}

} // namespace

std::vector<Page> AtValues(std::vector<Page> pages, int gate, int other)
{
    for (Page &page : pages) {
        std::vector<std::pair<Row *, int>> held;
        for (Category &c : page.categories) {
            for (Row &r : c.rows) {
                const int values = ValuesOf(r);
                if (r.kind == Kind::Choice || r.kind == Kind::Check || r.kind == Kind::Slider || r.kind == Kind::CheckSlider) {
                    held.push_back({&r, (Gate(page, r) ? gate : other) % values});
                }
            }
        }
        for (const auto &[r, value] : held) {
            if (r->kind == Kind::Slider || r->kind == Kind::CheckSlider) {
                Hold(&r->value, value == 0 ? (r->hasAuto ? r->min - r->step : r->min) : r->max);
                if (r->kind == Kind::CheckSlider) {
                    Hold(&r->toggle, 1);
                }
            }
            else {
                Hold(&r->value, value);
            }
        }
    }
    return pages;
}

void Measure(Window &w, const std::vector<Page> &pages, const std::string &name, Painter &real,
             std::vector<check::Cut> *cuts)
{
    MeasuringPainter p(real, cuts);
    for (size_t page = 0; page < pages.size(); ++page) {
        int gates = 1;
        for (const Category &c : pages[page].categories) {
            for (const Row &r : c.rows) {
                gates = Gate(pages[page], r) ? std::max(gates, ValuesOf(r)) : gates;
            }
        }
        for (size_t c = 0; c < pages[page].categories.size(); ++c) {
            const Category &category = pages[page].categories[c];
            int others = 1;
            for (const Row &r : category.rows) {
                others = Gate(pages[page], r) ? others : std::max(others, ValuesOf(r));
            }
            const std::string part = !category.name.empty() ? category.name : pages[page].name;
            p.Where(name + (part.empty() ? "" : ": " + part));
            for (int g = 0; g < gates; ++g) {
                for (int o = 0; o < others; ++o) {
                    w.SetPages(AtValues(pages, g, o));
                    w.Open(static_cast<int>(page), static_cast<int>(c));
                    DrawScrolled(w, p);
                }
            }
            KeyNotes(w, category, p);
        }
    }
    p.Where(name);
    w.AskForRun(GetTickCount());
    w.Draw(p);
}

void Attach(const core::lang::GameFiles &files, const check::GameTexts &texts)
{
    g_files = &files;
    g_texts = &texts;
    options_host::WhenIdle(&Due, &Run);
}

void SetFoldersForTest(const std::string &base, const wchar_t *ours)
{
    g_forTest = true;
    g_base = base;
    g_oursForTest = ours;
    g_seen = -1;
    g_foldersDone = false;
}

bool DueForTest()
{
    return Due();
}

void RunForTest(Painter &painter, const MenuLook &pauseLook)
{
    Run(painter, pauseLook);
}

} // namespace core::options::language_check
