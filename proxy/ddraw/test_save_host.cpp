// Offline test of core/options/save_host: the save window in a game on a fake game layer (no DLL, no game), through
// the options window's input slot: opening in each mode, the starting name, Load and Save handed to the game at the
// next loop pass, a save the player declined opening the window again, a file gone since the window opened, Cancel,
// the sort button remembered, and an error while drawing (closed, the game's own dialog from then on). Makes and
// removes test_save_host_tmp\; the Recycle Bin is not used.
#include "core/diag/guard.h"
#include "core/display/virtual_display.h"
#include "core/options/options_host.h"
#include "core/options/pause_menu.h"
#include "core/options/menu_text.h"
#include "core/options/save_host.h"
#include "core/save/file_names.h"
#include "core/settings/settings.h"
#include "core/ui/notice.h"
#include "draw_record.h"

#include <windows.h>

#include <process.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace co = core::options;
namespace oh = core::options::options_host;
namespace pm = core::options::pause_menu;
namespace sh = core::options::save_host;
namespace sf = core::options::save_files;

// ---------------------------------------------------------------------------------------------------------------
// What the hosts use from the rest of the core, faked

const core::display::ModalInput *g_modal = nullptr;
std::string g_sortValue = "newest", g_requested;
bool g_capture = false;

namespace core::display {
void SetModalInput(const ModalInput *input) { g_modal = input; }
} // namespace core::display
namespace core::input::keys {
bool IsOptionsKey(unsigned, unsigned) { return false; }
} // namespace core::input::keys
namespace core::settings {
void RequestSave() {}
void RunPending() {}
void SaveWaiting() {}
int Find(const char *, const char *) { return -1; }
int Register(const Item &) { return 7; }
void Value(int, char *out, size_t size) { std::snprintf(out, size, "%s", g_sortValue.c_str()); }
void Request(int, const char *value, bool) { g_requested = value; }
} // namespace core::settings
namespace core::ui {
void SetOtherCapture(bool waiting, unsigned) { g_capture = waiting; }
bool g_typing = false;
void SetTypingCapture(bool typing) { g_typing = typing; }
void SetListedElsewhere(const int *, int) {}
} // namespace core::ui
std::string g_did; // OpenOr: the game's dialog and the notice, in their order
namespace core::ui::notice {
void PostAnywhere(const core::lang::Str &text, const core::lang::Str *) { g_did += std::string("told: ") + text.english; }
} // namespace core::ui::notice
namespace core::options::setting_rows {
std::vector<int> g_none;
void Clear() {}
void SetDry(bool) {}
bool Dry() { return false; }
const std::vector<int> &Listed() { return g_none; }
} // namespace core::options::setting_rows

namespace {

int g_failures = 0;
void Check(bool ok, const char *what)
{
    std::printf("%-78s %s\n", what, ok ? "ok" : "FAILED");
    g_failures += ok ? 0 : 1;
}

bool g_fault = false;
class FakePainter : public co::Painter {
public:
    std::vector<std::string> texts;
    std::vector<co::Font> fonts; // of each text
    void Fault()
    {
        if (g_fault) {
            *static_cast<volatile int *>(nullptr) = 1; // an access violation, as a fault in the game's art would be
        }
    }
    void Panel(int, int, int, int) override { Fault(); }
    void Inset(int, int, int, int) override {}
    void ButtonBar(int, int, int, int) override {}
    void Frame(int, int, int, int) override {}
    void Strip(int, int, int) override {}
    void Check(int, int, bool) override {}
    void ArrowButton(int, int, co::Arrow, co::ArrowState) override {}
    void Knob(int, int) override {}
    void Thumb(int, int) override {}
    void Line(int, int, int) override {}
    void Text(const char *t, int x, int y, co::Font f) override
    {
        RecordDraw("text", t, x, y, 0, static_cast<int>(f));
        texts.push_back(t);
        fonts.push_back(f);
    }
    int TextWidth(const char *t, co::Font f) override
    {
        RecordDraw("width", t, 0, 0, 0, static_cast<int>(f));
        return 7 * static_cast<int>(std::strlen(t));
    }
    void TipBox(int, int, int, int) override {}
    bool Has(const char *t) const
    {
        for (const auto &s : texts) {
            if (s == t) return true;
        }
        return false;
    }
    bool Has(const char *t, co::Font f) const
    {
        for (size_t i = 0; i < texts.size(); ++i) {
            if (texts[i] == t && fonts[i] == f) return true;
        }
        return false;
    }
};
FakePainter g_painter;
int g_redraws = 0;

int Origin_x = 0, Origin_y = 0;
void Origin(int *x, int *y)
{
    *x = Origin_x;
    *y = Origin_y;
}
void BeginDraw()
{
    g_painter.texts.clear();
    g_painter.fonts.clear();
}
void Redraw() { ++g_redraws; }
void Click() {}
bool CanDraw(unsigned long) { return true; }
void Act(int) {}
std::vector<co::Page> Pages() { return {}; }
bool Reserved(unsigned, unsigned) { return false; }
// The game's picture: none, or (g_frameOn) a 16-bit one of our own.
bool g_frameOn = false;
std::vector<unsigned char> g_frame(800 * 600 * 2);
bool Frame(oh::GameFrame *f)
{
    if (!g_frameOn) {
        return false;
    }
    *f = oh::GameFrame{g_frame.data(), 800 * 2, 800, 600, 0};
    return true;
}

// The preview: every file is a 2 x 2 map of a city of 1,234 people.
std::string g_previewBytes; // the last file read for one
bool PreviewRead(const unsigned char *data, size_t size, co::save_preview::Preview *out, std::string *)
{
    g_previewBytes.assign(reinterpret_cast<const char *>(data), size);
    out->mapWidth = out->mapHeight = 2;
    out->tiles.assign(4, co::save_preview::Tile{});
    out->population = 1234;
    return true;
}
const char *g_previewCity = "Preview City";
void PreviewWords(const co::save_preview::Preview &, std::string *city, std::string *date, std::string *)
{
    *city = g_previewCity;
    *date = "Nov 584 BC";
}

const pm::PauseGame kPause("test", g_painter, co::MenuLook(), &Origin, &BeginDraw, &Redraw, &Click, &CanDraw, &Act,
                           &oh::PauseOptionsKey);
const oh::OptionsGame kOptions(kPause, core::lang::Str{"t.title", "Options"}, &Pages, oh::kNoHotkeys, &Reserved, nullptr, 0,
                               false, &Frame);

const char *const kDir = "test_save_host_tmp\\";
std::string g_city = "New Atlantis.", g_last = "older";
int g_confirms = 0;
co::SaveMode g_confirmMode = co::SaveMode::Delete;
std::string g_confirmName;
bool g_confirmDone = true;

// The games' own function gives the folder without its last backslash.
std::string Folder() { return std::string(kDir, std::strlen(kDir) - 1); }
std::string City() { return g_city; }
std::string Last() { return g_last; }
void Texts(co::SaveTexts *t)
{
    g_painter.Fault(); // asked for while the window opens
    t->title[0] = "Saving adventure";
    t->title[1] = "Loading adventure";
    t->title[2] = "Delete a file";
    t->missing = "File does not exist";
}
bool g_previewAtConfirm = false; // the preview's words in the picture when the game's dialog code ran
bool Confirm(co::SaveMode mode, const char *name)
{
    g_previewAtConfirm = g_painter.Has("Preview City") && g_painter.Has("Population:");
    ++g_confirms;
    g_confirmMode = mode;
    g_confirmName = name;
    return g_confirmDone;
}

const sh::SaveGame kSave(kPause, &Folder, &City, &Last, &Texts, &Confirm, core::options::save_files::ExtraLetters{},
                         co::Font::Disabled,
                         &Frame, nullptr, nullptr, nullptr, nullptr, nullptr);

// The game layer's word on a load that was not done: with a reason the window opens again, without one it does not.
std::string g_refusal;
int g_refusedAsked = 0;
bool RefusedLoad(std::string *why)
{
    ++g_refusedAsked;
    *why = g_refusal;
    return !g_refusal.empty();
}
const sh::SaveGame kSaveR(kPause, &Folder, &City, &Last, &Texts, &Confirm, core::options::save_files::ExtraLetters{},
                         co::Font::Disabled,
                         &Frame, nullptr, nullptr, nullptr, nullptr, nullptr, &RefusedLoad);

// What a detour of the game layer comes to: the game's own dialog, a word to the player.
std::string Did(co::SaveMode mode)
{
    g_did.clear();
    sh::OpenOr(mode, [] { g_did += "theirs. "; });
    return g_did;
}

// The export (a game with files of another extension): Big.svx went past the counts, the others can be exported; the
// bytes are the file's name; the game's question answers g_askYes.
bool g_askYes = false, g_bytesFail = false, g_checkFault = false;
int g_asks = 0, g_checks = 0;
sh::Exportable Check_(const std::string &path)
{
    ++g_checks;
    if (g_checkFault) {
        *static_cast<volatile int *>(nullptr) = 1;
    }
    return path.find("Big.svx") != std::string::npos    ? sh::Exportable::WentPast
           : path.find("Colony.svx") != std::string::npos ? sh::Exportable::HomeMissing
                                                          : sh::Exportable::Yes;
}
bool Bytes(const std::string &path, std::vector<unsigned char> *out, std::string *why)
{
    if (g_bytesFail) {
        *why = "made to fail";
        return false;
    }
    const std::string text = "EXPORTED " + path;
    out->assign(text.begin(), text.end());
    return true;
}
bool Ask()
{
    ++g_asks;
    return g_askYes;
}
const sh::ExportGame kExport(&Check_, &Bytes, &Ask);
const sh::SaveGame kSaveX(kPause, &Folder, &City, &Last, &Texts, &Confirm, core::options::save_files::ExtraLetters{},
                          co::Font::Disabled, &Frame, ".svx", nullptr, nullptr, &kExport, nullptr);
bool g_standIns = true;
bool StandInsNow() { return g_standIns; }
const sh::SaveGame kSaveS(kPause, &Folder, &City, &Last, &Texts, &Confirm, core::options::save_files::ExtraLetters{},
                          co::Font::Disabled, &Frame, ".svx", nullptr, nullptr, &kExport, &StandInsNow);

std::string Content(const char *name)
{
    std::string s;
    if (FILE *f = std::fopen((std::string(kDir) + name).c_str(), "rb")) {
        char b[256];
        size_t n = 0;
        while ((n = std::fread(b, 1, sizeof b, f)) > 0) {
            s.append(b, n);
        }
        std::fclose(f);
    }
    return s;
}

FILETIME WriteTimeOf(const char *name)
{
    WIN32_FILE_ATTRIBUTE_DATA a{};
    GetFileAttributesExA((std::string(kDir) + name).c_str(), GetFileExInfoStandard, &a);
    return a.ftLastWriteTime;
}

bool HasStart(const char *start)
{
    for (const auto &s : g_painter.texts) {
        if (s.rfind(start, 0) == 0) return true;
    }
    return false;
}

void Touch(const char *name, int minutesAgo)
{
    const std::string path = std::string(kDir) + name;
    HANDLE h = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER t{{now.dwLowDateTime, now.dwHighDateTime}};
    t.QuadPart -= static_cast<ULONGLONG>(minutesAgo) * 600000000ull;
    FILETIME ft{t.LowPart, t.HighPart};
    SetFileTime(h, nullptr, nullptr, &ft);
    CloseHandle(h);
}

// A file with these bytes and this last write time.
void Put(const char *name, const std::string &bytes, FILETIME written)
{
    const std::string path = std::string(kDir) + name;
    HANDLE h = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD done = 0;
    WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &done, nullptr);
    SetFileTime(h, nullptr, nullptr, &written);
    CloseHandle(h);
}

FILETIME Plus(FILETIME t, long long ticks)
{
    ULARGE_INTEGER u{{t.dwLowDateTime, t.dwHighDateTime}};
    u.QuadPart += static_cast<ULONGLONG>(ticks);
    return FILETIME{u.LowPart, u.HighPart};
}

// The export's Recycle Bin: a recycled file is renamed to "<name>.binned" (the real Recycle Bin is never used).
sf::Removed g_recycleAnswer = sf::Removed::Recycled;
int g_recycles = 0;
sf::Removed FakeRecycle(const std::wstring &path)
{
    ++g_recycles;
    if (g_recycleAnswer == sf::Removed::Recycled) {
        MoveFileExW(path.c_str(), (path + L".binned").c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    return g_recycleAnswer;
}

void Send(UINT m, WPARAM w, int x = 0, int y = 0)
{
    g_modal->message(m, w, 0, x, y);
}

void Draw()
{
    oh::OnPresent(0);
}

// --- Files with names that look alike ---------------------------------------------------------------------------------
// A name with a letter the ANSI code page may not have beside the plain one: Windows' ANSI functions list, read, replace
// and delete the one for the other. Whatever is done with a row is done with its file; the other keeps its bytes.

const std::wstring kLikeDir = L"test_save_host_tmp\\";
const std::wstring kGrave = L"\u00c0thens", kPlain = L"Athens", kTemple = L"\u5929\u58c7";

void PutW(const std::wstring &name, const std::string &bytes, int minutesAgo)
{
    HANDLE h = CreateFileW((kLikeDir + name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD done = 0;
    WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &done, nullptr);
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    const FILETIME ft = Plus(now, -600000000ll * minutesAgo);
    SetFileTime(h, nullptr, nullptr, &ft);
    CloseHandle(h);
}

std::string GetW(const std::wstring &name)
{
    HANDLE h = CreateFileW((kLikeDir + name).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return "(none)";
    }
    char b[256];
    DWORD got = 0;
    ReadFile(h, b, sizeof(b), &got, nullptr);
    CloseHandle(h);
    return std::string(b, got);
}

std::wstring g_recycledPath;
sf::Removed RecycleLike(const std::wstring &path)
{
    g_recycledPath = path;
    DeleteFileW(path.c_str());
    return sf::Removed::Recycled;
}

// The rows, newest first: the one selected at the start is the first the game can open.
constexpr int kRowX = co::SaveWindow::kX + 24 + 40;
int RowAt(int k) { return co::SaveWindow::kY + 92 + 8 + k * co::SaveWindow::kRowH + 10; }

void ClickRow(int k)
{
    Send(WM_LBUTTONDOWN, 0, kRowX, RowAt(k));
    Send(WM_LBUTTONUP, 0, kRowX, RowAt(k));
}

void Clear()
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((kLikeDir + L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        DeleteFileW((kLikeDir + fd.cFileName).c_str());
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

bool Here(const std::wstring &name) { return GetFileAttributesW((kLikeDir + name).c_str()) != INVALID_FILE_ATTRIBUTES; }

void LookAlikes()
{
    const int actionX = co::SaveWindow::kX + co::SaveWindow::kW - 24 - 48 - 104;
    const int buttonY = co::SaveWindow::kY + co::SaveWindow::kH - 41 + 12;
    auto action = [&] {
        Send(WM_LBUTTONDOWN, 0, actionX, buttonY);
        Send(WM_LBUTTONUP, 0, actionX, buttonY);
    };
    std::string graveBytes;
    const bool graveOk = core::save::file_names::Exact(kGrave, &graveBytes); // the code page has it
    sh::SetRecycleForTest(&RecycleLike);
    sh::Attach(kSaveX);
    Clear();

    // Delete: the one with the mark, then (the files again) the plain one.
    for (int k = 0; k < 2; ++k) {
        PutW(kGrave + L".sav", "GRAVE", 1);
        PutW(kPlain + L".sav", "PLAIN", 2);
        sh::Open(co::SaveMode::Delete);
        ClickRow(k);
        action();
        const std::wstring gone = (k == 0 ? kGrave : kPlain) + L".sav", left = (k == 0 ? kPlain : kGrave) + L".sav";
        Check(g_recycledPath == kLikeDir + gone && !Here(gone) && GetW(left) == (k == 0 ? "PLAIN" : "GRAVE"),
              k == 0 ? "alike: Delete on the name with a mark: that file, not the plain one"
                     : "alike: Delete on the plain name: that file, not the one with a mark");
        Send(WM_KEYDOWN, VK_ESCAPE);
        Clear();
    }

    // Load: the plain one's preview and name; the other one only where the code page has its letter.
    PutW(kGrave + L".sav", "GRAVE", 1);
    PutW(kPlain + L".sav", "PLAIN", 2);
    sh::Open(co::SaveMode::Load);
    ClickRow(1);
    Draw();
    Sleep(200);
    Draw();
    Check(g_previewBytes == "PLAIN", "alike: the preview is the selected file's");
    int before = g_confirms;
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(g_confirms == before + 1 && g_confirmName == "Athens", "alike: Load on the plain name: that name for the game");
    sh::Open(co::SaveMode::Load);
    ClickRow(0);
    before = g_confirms;
    Draw();
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(graveOk ? g_confirms == before + 1 && g_confirmName == graveBytes : g_confirms == before && sh::IsOpen(),
          "alike: Load on the name with a mark: its own name for the game, or none");
    Send(WM_KEYDOWN, VK_ESCAPE);

    // Save: a click on the one with a mark never puts the plain name in the box; the plain name typed selects the plain
    // file.
    g_city = "Zzz";
    sh::Open(co::SaveMode::Save);
    ClickRow(0);
    before = g_confirms;
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check((g_confirms == before && sh::IsOpen()) || (g_confirmName != "Athens" && (g_confirmName == "Zzz" || g_confirmName == graveBytes)),
          "alike: Save on the name with a mark: not under the plain name");
    Send(WM_KEYDOWN, VK_ESCAPE);
    g_city = "Athens";
    sh::Open(co::SaveMode::Save);
    Draw();
    Check(!g_painter.Has("New file") && g_painter.Has("Athens.sav"), "alike: Save: the plain name is the plain file's");
    Send(WM_KEYDOWN, VK_ESCAPE);
    Clear();

    // Only the one with a mark is there: the plain name is a new file.
    PutW(kGrave + L".sav", "GRAVE", 1);
    sh::Open(co::SaveMode::Save);
    Draw();
    Check(g_painter.Has("New file"), "alike: Save: the plain name beside only the other one is a new file");
    Send(WM_KEYDOWN, VK_ESCAPE);
    Clear();

    // The export: beside a .sav with a mark, and of a file with one.
    PutW(kGrave + L".svx", "GRAVE SVX", 1);
    PutW(kPlain + L".svx", "PLAIN SVX", 2);
    PutW(kGrave + L".sav", "GRAVE", 3);
    g_asks = 0;
    g_askYes = true;
    const int exportX = 300;
    auto exports = [&](int row) {
        sh::Open(co::SaveMode::Load);
        ClickRow(row);
        Draw();
        Send(WM_LBUTTONDOWN, 0, exportX, buttonY);
        Send(WM_LBUTTONUP, 0, exportX, buttonY);
        sh::RunPending();
        Draw();
        Send(WM_KEYDOWN, VK_ESCAPE);
    };
    exports(1);
    Check(g_asks == 0 && GetW(kPlain + L".sav") == "EXPORTED test_save_host_tmp\\Athens.svx" && GetW(kGrave + L".sav") == "GRAVE",
          "alike: the export of the plain one: its own .sav, without a question about the other");
    DeleteFileW((kLikeDir + kPlain + L".sav").c_str());
    PutW(kPlain + L".sav", "PLAIN", 60);
    exports(0);
    Check(GetW(kPlain + L".sav") == "PLAIN" && GetW(kPlain + L".svx") == "PLAIN SVX" &&
              (graveOk || GetW(kGrave + L".sav") == "GRAVE"),
          "alike: the export of the one with a mark never touches the plain one");
    std::string why;
    PutW(kPlain + L".sav", "PLAIN", 0); // newer than the .svx: to the Recycle Bin
    PutW(kGrave + L".sav", "GRAVE", 0);
    Check(sh::ExportFile("test_save_host_tmp\\Athens.svx", "test_save_host_tmp\\Athens.sav", &why) &&
              g_recycledPath == kLikeDir + L"Athens.sav" && GetW(kGrave + L".sav") == "GRAVE",
          "alike: a newer .sav to the Recycle Bin before the export: the plain one");
    Clear();

    // A name of the ANSI code page's own letters, whatever they are: the game is given exactly its bytes.
    std::string bytes;
    if (core::save::file_names::Exact(kTemple, &bytes)) {
        PutW(kTemple + L".sav", "TEMPLE", 1);
        PutW(L"Athens.sav", "PLAIN", 2);
        sh::Open(co::SaveMode::Load);
        ClickRow(0);
        Draw();
        Sleep(200);
        Draw();
        Send(WM_KEYDOWN, VK_RETURN);
        sh::RunPending();
        Check(g_confirmName == bytes && g_previewBytes == "TEMPLE", "own letters: Load: the preview and exactly its name");
        sh::Open(co::SaveMode::Save);
        ClickRow(0);
        Send(WM_KEYDOWN, VK_RETURN);
        sh::RunPending();
        Check(g_confirmMode == co::SaveMode::Save && g_confirmName == bytes, "own letters: Save over it: exactly its name");
        g_city.clear();
        g_last = bytes;
        sh::Open(co::SaveMode::Save);
        Send(WM_KEYDOWN, VK_RETURN);
        sh::RunPending();
        Check(g_confirmName == bytes, "own letters: Save without a city: the last name, while its file is there");
        Clear();
        sh::Open(co::SaveMode::Save);
        Send(WM_KEYDOWN, VK_RETURN);
        sh::RunPending();
        Check(g_confirmName == "City", "own letters: ... and an English one when it is not");
    }
    else {
        std::printf("  (this code page has no Chinese: the names of its own letters not tested)\n");
    }

    // The name a save starts with.
    const struct {
        std::string city;
        const char *want;
    } starts[] = {{"New  Sparta ", "New Sparta"}, {"Krak\xf3w", "Krakow"}, {"\xe5\xa4\xa9\xe5\xa3\x87", "City"}, {"...", "City"},
                  {"\xa4\xd1\xbe\xc2 2", "City"}, {"Lin'an", "Lin'an"}};
    bool names = true;
    for (const auto &s : starts) {
        g_city = s.city;
        sh::Open(co::SaveMode::Save);
        Send(WM_KEYDOWN, VK_RETURN);
        sh::RunPending();
        if (g_confirmName != s.want) {
            std::printf("  \"%s\", not \"%s\"\n", g_confirmName.c_str(), s.want);
            names = false;
        }
    }
    Check(names, "the name a save starts with is in English letters");
    g_city = "New Atlantis.";
    g_last = "older";
    sh::SetRecycleForTest(nullptr);
    sh::Attach(kSave);
}

// The same with files whose names no ANSI code page here has: the game knows each by a name that stands for it, and what
// it does with that name is done with that file. Beside each, one that differs in a letter.
void OtherNames()
{
    namespace fn = core::save::file_names;
    const std::wstring one = L"\u0e01\u0e02\U0001f3db", two = L"\u0e01\u0e03\U0001f3db";
    std::string exact;
    const bool given = !fn::Exact(one, &exact); // only a Windows whose ANSI code page is UTF-8 has them
    auto file = [](const std::string &name, const char *ext) { return fn::Real(std::string(kDir) + name + ext); };
    const int buttonY = co::SaveWindow::kY + co::SaveWindow::kH - 41 + 12;
    sh::SetRecycleForTest(&RecycleLike);
    sh::Attach(kSaveS);
    Clear();
    PutW(one + L".sav", "ONE", 1);
    PutW(two + L".svx", "TWO", 2);
    PutW(L"Athens.sav", "PLAIN", 3);

    PutW(L"file-12345678.sav.part", "LEFT", 1);
    sh::Open(co::SaveMode::Load);
    Check(!Here(L"file-12345678.sav.part") && GetW(one + L".sav") == "ONE", "others: what an ended run left goes when the window opens");
    Send(WM_KEYDOWN, VK_ESCAPE);

    std::string names[2];
    for (int k = 0; k < 2; ++k) {
        sh::Open(co::SaveMode::Load);
        ClickRow(k);
        Draw();
        Sleep(200);
        Draw();
        const int before = g_confirms;
        Send(WM_KEYDOWN, VK_RETURN);
        sh::RunPending();
        names[k] = g_confirmName;
        Check(g_confirms == before + 1 && g_confirmMode == co::SaveMode::Load && fn::IsStandIn(g_confirmName) == given &&
                  file(g_confirmName, k ? ".svx" : ".sav") == kLikeDir + (k ? two + L".svx" : one + L".sav") &&
                  g_previewBytes == (k ? "TWO" : "ONE"),
              k ? "others: Load on the second: its file, its preview" : "others: Load on the first: its file, its preview");
    }
    Check(names[0] != names[1], "others: two names for the game");

    // Save over the first; then under a name made from it.
    g_city = "Athens";
    sh::Open(co::SaveMode::Save);
    ClickRow(0);
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(g_confirmMode == co::SaveMode::Save && g_confirmName == names[0], "others: Save over the first: its name");
    sh::Open(co::SaveMode::Save);
    ClickRow(0);
    Send(WM_CHAR, '2');
    Draw();
    Check(g_painter.Has("New file"), "others: a letter more: a new file");
    g_confirmDone = false; // the player says No to something the game asks
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    g_confirmDone = true;
    Check(fn::IsStandIn(g_confirmName) == given && g_confirmName != names[0] && file(g_confirmName, ".svx") == kLikeDir + one + L"2.svx",
          "others: Save under it: a name for the game, which makes that file");
    Draw();
    Check(sh::IsOpen() && g_painter.Has("New file"), "others: ... declined: the window again, with the name as it was");
    const std::string declined = g_confirmName;
    const int confirms = g_confirms;
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(g_confirms == confirms + 1 && g_confirmName == declined, "others: ... Save again: the same file, not our name for it");

    // No city: the last name, which the game has as one of ours.
    g_city.clear();
    g_last = names[0];
    sh::Open(co::SaveMode::Save);
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(g_confirmName == names[0], "others: Save without a city: the last file");
    g_last = "file-00000000";
    sh::Open(co::SaveMode::Save);
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(g_confirmName == "City", "others: ... an English name when it is gone, not ours");

    // The export writes the .sav of the same name.
    g_asks = 0;
    sh::Open(co::SaveMode::Load);
    ClickRow(1);
    Draw();
    Send(WM_LBUTTONDOWN, 0, 300, buttonY);
    Send(WM_LBUTTONUP, 0, 300, buttonY);
    sh::RunPending();
    Draw();
    Send(WM_KEYDOWN, VK_ESCAPE);
    Check(g_asks == 0 && GetW(two + L".sav") == "EXPORTED test_save_host_tmp\\" + names[1] + ".svx" && GetW(one + L".sav") == "ONE" &&
              GetW(L"Athens.sav") == "PLAIN", "others: the export: a .sav of the file's own name");
    DeleteFileW((kLikeDir + two + L".sav").c_str());

    // Delete.
    sh::Open(co::SaveMode::Delete);
    ClickRow(0);
    const int actionX = co::SaveWindow::kX + co::SaveWindow::kW - 24 - 48 - 104;
    Send(WM_LBUTTONDOWN, 0, actionX, buttonY);
    Send(WM_LBUTTONUP, 0, actionX, buttonY);
    Send(WM_KEYDOWN, VK_ESCAPE);
    Check(!Here(one + L".sav") && GetW(two + L".svx") == "TWO" && GetW(L"Athens.sav") == "PLAIN", "others: Delete: that file");

    // A .sav and a .svx whose names would have the same one: the two kinds are listed one after the other, and neither
    // can be read.
    if (given) {
        const std::wstring twins[2] = {L"\u6e48\u4e1c\u50fb\u0e01\U0001f3db", L"\u5cf4\u4e23\u5109\u0e01\U0001f3db"};
        PutW(twins[0] + L".sav", "A", 0);
        PutW(twins[1] + L".svx", "B", 0);
        for (int k = 0; k < 2; ++k) {
            sh::Open(co::SaveMode::Load);
            ClickRow(k);
            const int before = g_confirms;
            Send(WM_KEYDOWN, VK_RETURN);
            sh::RunPending();
            Check(g_confirms == before && sh::IsOpen(), "others: two with the same name for the game: neither is read");
            Send(WM_KEYDOWN, VK_ESCAPE);
            g_city = "Zzz";
            fn::ForgetForTest(); // the first window of a run: nothing is known of the two before it lists them
            sh::Open(co::SaveMode::Save);
            ClickRow(k);
            Send(WM_KEYDOWN, VK_RETURN);
            sh::RunPending();
            Check(g_confirms == before + 1 && g_confirmName == "Zzz", "others: ... nor saved over");
        }
        Check(fn::StandIn(kDir, twins[0]).empty() && fn::StandIn(kDir, twins[1]).empty(),
              "others: ... the two do have the same one");
        DeleteFileW((kLikeDir + twins[0] + L".sav").c_str());
        DeleteFileW((kLikeDir + twins[1] + L".svx").c_str());
    }

    // The game layer cannot, as things are: listed, and nothing of it given to the game.
    PutW(one + L".sav", "ONE", 1);
    g_standIns = false;
    for (const co::SaveMode mode : {co::SaveMode::Load, co::SaveMode::Save}) {
        g_city = "Zzz";
        sh::Open(mode);
        ClickRow(0);
        const int before = g_confirms;
        Send(WM_KEYDOWN, VK_RETURN);
        sh::RunPending();
        // Save: the row cannot be picked, so the name in the box stays the city's.
        const bool saves = mode == co::SaveMode::Save;
        Check(g_confirms == before + (given && !saves ? 0 : 1) && (!saves || g_confirmName == (given ? "Zzz" : exact)),
              mode == co::SaveMode::Load ? "others: not now: Load gives the game nothing" : "others: not now: Save gives no such name");
        Send(WM_KEYDOWN, VK_ESCAPE);
    }
    g_standIns = true;
    Clear();
    g_city = "New Atlantis.";
    g_last = "older";
    sh::SetRecycleForTest(nullptr);
    sh::Attach(kSave);
}

// Text from an input method (core/input/ime gives it to the slot's box): a name never on the disk before, which the
// game can only have by one that stands for it.
void InputMethod()
{
    namespace fn = core::save::file_names;
    using core::input::ime::Wanted;
    const core::input::ime::Box *const box = g_modal->text;
    auto file = [](const std::string &name, const char *ext) { return fn::Real(std::string(kDir) + name + ext); };
    sh::SetRecycleForTest(&RecycleLike);
    sh::Attach(kSaveS);
    Clear();
    g_city = "Athens";
    RECT r{};
    Check(box && box->wanted() == Wanted::No && !box->place(&r), "input method: closed: the box takes nothing");
    box->composing(L"\u9577", 1);
    box->typed(L"\u9577");
    sh::Open(co::SaveMode::Save);
    Origin_x = 100;
    Origin_y = 200;
    Draw();
    Check(box->wanted() == Wanted::Yes && g_painter.Has("Athens"), "input method: open: it does, and nothing came before");
    Check(box->place(&r) && r.left == 100 + co::SaveWindow::kX + 24 + 12 + 6 * 7 && r.top == 200 + co::SaveWindow::kY + 48 &&
              r.bottom == r.top + 32, "input method: where the text goes on, in the game's picture");
    Origin_x = Origin_y = 0;

    // Two letters every double-byte page has, one that none has; and a name of 30 letters, too long in bytes.
    const std::wstring names[] = {L"\u5929\u4e00\u0e01", std::wstring(30, L'\u4e00')};
    for (const std::wstring &own : names) {
        sh::Open(co::SaveMode::Save);
        Send(WM_KEYDOWN, VK_END);
        for (int i = 0; i < 40; ++i) {
            Send(WM_KEYDOWN, VK_BACK);
        }
        box->composing(own, own.size());
        Draw();
        const std::string shown = fn::Utf8(own);
        Check(g_painter.Has(shown.c_str()), "input method: composed text drawn");
        box->composing(std::wstring(), 0);
        box->typed(own);
        Draw();
        Check(g_painter.Has(shown.c_str()) && g_painter.Has("New file"), "input method: a new file's name");
        Send(WM_KEYDOWN, VK_RETURN);
        sh::RunPending();
        const std::string forGame = g_confirmName;
        std::string exact; // a Windows whose ANSI code page is UTF-8 has every letter, but not that many bytes
        const bool own8 = fn::Exact(own, &exact) && exact.size() <= 50;
        Check(!sh::IsOpen() && fn::IsStandIn(forGame) == !own8 && file(forGame, ".svx") == kLikeDir + own + L".svx",
              "input method: saved: the game's name for it makes the file of its own name");
        // What the game layer does with that name: the file, and nothing beside it.
        const HANDLE h = CreateFileW(file(forGame, ".svx").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
        DWORD done = 0;
        WriteFile(h, "MADE", 4, &done, nullptr);
        CloseHandle(h);
        int others = 0;
        WIN32_FIND_DATAW fd;
        const HANDLE f = FindFirstFileW((kLikeDir + L"file-*").c_str(), &fd);
        if (f != INVALID_HANDLE_VALUE) {
            ++others;
            FindClose(f);
        }
        Check(GetW(own + L".svx") == "MADE" && others == 0, "input method: ... and no file of our name for it");
        // After a restart the game asks for the last save by that name.
        fn::ForgetForTest();
        Check(file(forGame, ".svx") == kLikeDir + own + L".svx", "input method: ... found again by it in the next run");
        g_city.clear();
        g_last = forGame;
        sh::Open(co::SaveMode::Save);
        Draw();
        Check(g_painter.Has(shown.c_str()), "input method: ... and the next save starts with it");
        Send(WM_KEYDOWN, VK_ESCAPE);
        g_city = "Athens";
    }

    // The search.
    PutW(L"Athens.sav", "PLAIN", 3);
    sh::Open(co::SaveMode::Load);
    box->typed(L"\u0e01");
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(file(g_confirmName, ".svx") == kLikeDir + names[0] + L".svx", "input method: the search finds it, Enter loads it");

    Clear();
    g_city = "New Atlantis.";
    g_last = "older";
    sh::SetRecycleForTest(nullptr);
    sh::Attach(kSave);
}

} // namespace

const char *const kTold = "theirs. told: Can't open now: please restart the game.";

// The window's first error comes while it opens (a process of its own: an error switches the window off for the rest of
// the run). 0: that same key press opened the game's own dialog and told the player.
int FirstErrorWhileOpening()
{
    core::diag::InstallExceptionLog();
    sh::RegisterSettings();
    oh::Attach(kOptions);
    sh::Attach(kSaveX);
    g_fault = true;
    const std::string first = Did(co::SaveMode::Load);
    g_fault = false;
    return first != kTold ? 1 : sh::IsOpen() || g_capture ? 2 : sh::Available() ? 3 : Did(co::SaveMode::Delete) != kTold ? 4 : 0;
}

int main(int argc, char **argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0); // every line out before a crash
    if (argc > 1) {
        return FirstErrorWhileOpening();
    }
    const std::string self = std::string("\"") + argv[0] + "\"";
    Check(_spawnl(_P_WAIT, argv[0], self.c_str(), "opening", nullptr) == 0,
          "an error while it opens: the game's own dialog, then the word, at once");
    CreateDirectoryA("test_save_host_tmp", nullptr);
    Touch("Athens.sav", 30);
    Touch("Sparta.sav", 5);
    Touch("Troy.sav", 60);
    core::diag::InstallExceptionLog(); // an error under a guard is caught, as in the DLL
    sf::SetRecycleBinAheadForTest(false); // no thread of the shell in this folder, but in its own check below
    sh::RegisterSettings();
    oh::Attach(kOptions);
    RECT place{};
    Check(!g_modal->text->finishes(10, 10) && !g_modal->text->place(&place) &&
              g_modal->text->wanted() == core::input::ime::Wanted::Never,
          "the options window without the save window: a click there asks a box that is not there");
    Check(!sh::AttachWhen(false, kSave) && !sh::Available() && !sh::Open(co::SaveMode::Load) &&
              !sh::Open(co::SaveMode::Save) && !sh::Open(co::SaveMode::Delete),
          "not every function hooked: none opens our window");
    Check(Did(co::SaveMode::Load) == "theirs. ", "... and the game's own dialogs open without a word");
    Check(sh::AttachWhen(true, kSave) && sh::Available(), "all hooked: available");

    // The preview's date as the games' top panels write it.
    Check(sh::DateText("Nov", -584, "BC", "AD") == "Nov 584 BC" && sh::DateText("Jan", 0, "BC", "AD") == "Jan AD 0" &&
              sh::DateText("Mar", 12, "BCE", "CE") == "Mar CE 12",
          "a date: the number and the word before the common era, the word and the number after");

    // Load: the newest file selected; Enter closes the window and hands it to the game at the next loop pass.
    Check(sh::Open(co::SaveMode::Load) && sh::IsOpen() && oh::IsOpen() && g_modal->active(),
          "load: opens; the game is paused and the input slot is the window's");
    Check(g_capture && core::ui::g_typing,
          "load: the window takes every key but the function keys (our screenshot and report keys still work)");
    Draw();
    Check(g_painter.Has("Loading adventure") && g_painter.Has("Sparta.sav"), "load: the game's title, the newest file");
    Send(WM_KEYDOWN, VK_RETURN);
    Check(!sh::IsOpen() && !g_capture && g_confirms == 0, "load: Enter closes the window; nothing handed over yet");
    sh::RunPending();
    Check(g_confirms == 1 && g_confirmMode == co::SaveMode::Load && g_confirmName == "Sparta",
          "load: handed to the game at the next loop pass");
    sh::RunPending();
    Check(g_confirms == 1, "load: only once");

    // A file gone since the window opened: the game's own "File does not exist", the window stays.
    sh::Open(co::SaveMode::Load);
    DeleteFileA((std::string(kDir) + "Sparta.sav").c_str());
    Send(WM_KEYDOWN, VK_RETURN);
    Draw();
    Check(sh::IsOpen() && g_painter.Has("File does not exist") && !g_painter.Has("Sparta.sav"),
          "load: a file gone meanwhile says so; the list again");
    Send(WM_KEYDOWN, VK_ESCAPE);
    sh::RunPending();
    Check(!sh::IsOpen() && g_confirms == 1, "Esc closes; nothing handed over");

    // Save: the city's name cleaned as the starting name; declined (No to "overwrite?"): the window again.
    Check(sh::Open(co::SaveMode::Save), "save: opens");
    Draw();
    Check(g_painter.Has("New file"), "save: the city's name (its '.' dropped) is a new file");
    g_confirmDone = false;
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(g_confirms == 2 && g_confirmMode == co::SaveMode::Save && g_confirmName == "New Atlantis",
          "save: the name handed to the game");
    Check(sh::IsOpen(), "save: declined by the player: the window again");
    g_confirmDone = true;
    Send(WM_CHAR, '2');
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(!sh::IsOpen() && g_confirmName == "New Atlantis2", "save: the name as it was, typed on, then saved");
    g_city = "";
    sh::Open(co::SaveMode::Save);
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(g_confirmName == "older", "save: no city: the last name read or saved");

    // From the pause menu: Cancel and a save done bring it back; a load goes to the city.
    pm::Open("Pause", {"Load", "Save"});
    pm::Close("an item");
    sh::FromPauseMenu();
    sh::Open(co::SaveMode::Load);
    Send(WM_KEYDOWN, VK_ESCAPE);
    Check(!sh::IsOpen() && pm::IsOpen(), "from the pause menu: Cancel brings the pause menu back");
    pm::Close("an item");
    sh::FromPauseMenu();
    sh::Open(co::SaveMode::Save);
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(!sh::IsOpen() && pm::IsOpen(), "from the pause menu: a save done brings it back");
    pm::Close("an item");
    sh::FromPauseMenu();
    sh::Open(co::SaveMode::Load);
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(!sh::IsOpen() && !pm::IsOpen(), "from the pause menu: a load goes to the city");
    sh::Open(co::SaveMode::Load);
    Send(WM_KEYDOWN, VK_ESCAPE);
    Check(!pm::IsOpen(), "from the File menu: Cancel does not open the pause menu");

    // A longer list scrolled, a save declined: the window again with the list where it was (not scrolled anew).
    char name[16];
    for (int i = 0; i < 25; ++i) {
        std::snprintf(name, sizeof(name), "z%02d.sav", i);
        Touch(name, 100 + i); // after Athens and Troy, newest first
    }
    g_city = "z05";
    sh::Open(co::SaveMode::Save);
    Send(WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA)); // three rows down: z05 (row 7) still shown
    Draw();
    Check(!g_painter.Has("Athens.sav") && g_painter.Has("z20.sav"), "a long list: scrolled three rows");
    g_confirmDone = false;
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    g_confirmDone = true;
    Draw();
    Check(sh::IsOpen() && g_confirmName == "z05" && !g_painter.Has("Athens.sav") && g_painter.Has("z20.sav"),
          "save declined: the list where it was");
    Send(WM_KEYDOWN, VK_ESCAPE);
    g_city = "New Atlantis.";

    // The sort button: remembered in the setting.
    sh::Open(co::SaveMode::Delete);
    const int sortX = co::SaveWindow::kX + 24 + 80, sortY = co::SaveWindow::kY + co::SaveWindow::kH - 41 + 12;
    Send(WM_LBUTTONDOWN, 0, sortX, sortY);
    Send(WM_LBUTTONUP, 0, sortX, sortY);
    Check(g_requested == "name", "the sort button's order is remembered (the setting)");
    Draw();
    Check(g_painter.Has("Delete a file"), "delete: the game's title");
    Send(WM_KEYDOWN, VK_ESCAPE);

    // The preview: drawn with the window, and also into the game's picture before a save goes to the game (its own
    // "overwrite?" box shows over that picture).
    co::save_preview_loader::SetSynchronousForTest(true);
    sh::AttachPreview(sh::PreviewGame(&PreviewRead,
                                      co::save_minimap::Sg3Setup(L"test_save_host_tmp\\none.sg3", 0, 0x3a, 1, {}, {}, {}),
                                      &PreviewWords, L"test_save_host_tmp\\none.sg3", 1, 2));
    g_frameOn = true;
    g_city = "Athens"; // a file that is there: Save starts on it
    Check(sh::Open(co::SaveMode::Save), "preview: the save window opens");
    Draw();
    Sleep(200); // the file is read 150 ms after it is selected
    Draw();
    Check(g_painter.Has("Preview City") && g_painter.Has("Population:") && g_painter.Has("1,234"),
          "preview: the selected file's words with the window");
    g_previewCity = "Een Stad";
    Draw();
    Check(g_painter.Has("Preview City"), "preview: the words are made once");
    ++core::lang::g_changes; // another language
    Draw();
    Check(g_painter.Has("Een Stad") && !g_painter.Has("Preview City"), "preview: ... for a language");
    g_previewCity = "Preview City";
    ++core::lang::g_changes;
    Draw();
    g_confirmDone = false;
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(g_previewAtConfirm, "preview: also in the picture under the game's own \"overwrite?\" box");
    Send(WM_KEYDOWN, VK_ESCAPE);
    // Opened from the File menu: the menu is still in the picture at the window's first drawing. The game draws its
    // screen again without it; under the game's box it must not be back, and where the window was is as it was before.
    Origin_x = 80;
    Origin_y = 48; // the window at the picture's top left, 800 x 576 of its 800 x 600
    const size_t outside = 590 * 1600 + 20, inside = 300 * 1600 + 20;
    g_frame[outside] = g_frame[inside] = 0x11; // the menu, and what is under the window
    sh::Open(co::SaveMode::Save);
    Draw();
    g_frame[outside] = 0x22; // the game's next drawing
    g_frame[inside] = 0x33;  // the window's
    Draw();
    Send(WM_KEYDOWN, VK_RETURN);
    Check(!sh::IsOpen() && g_frame[outside] == 0x22 && g_frame[inside] == 0x11,
          "under: put back only where the window was, the rest as the game has drawn it since");
    sh::RunPending();
    Origin_x = Origin_y = 0;
    g_confirmDone = true;
    Send(WM_KEYDOWN, VK_ESCAPE);
    g_frameOn = false;
    g_city = "New Atlantis.";

    // A load that was not done: a game layer without a word on it closes the window; with a reason the window opens
    // again, the same file selected, the reason in place of the title; one refused in the city closes it.
    auto load = [&](const char *filter, bool done) {
        for (const char *c = filter; *c; ++c) {
            Send(WM_CHAR, static_cast<unsigned char>(*c));
        }
        Draw();
        g_confirmDone = done;
        Send(WM_KEYDOWN, VK_RETURN);
        sh::RunPending();
        g_confirmDone = true;
        Draw();
    };
    sh::Open(co::SaveMode::Load);
    load("Troy", false);
    Check(!sh::IsOpen() && g_confirmName == "Troy", "load not done: a game layer without a word on it: closed");
    sh::Attach(kSaveR);
    g_refusal = "Can't open: this save is damaged.";
    sh::Open(co::SaveMode::Load);
    load("Troy", false);
    Check(sh::IsOpen() && g_refusedAsked == 1 && g_painter.Has(g_refusal.c_str()) &&
              !g_painter.Has("Loading adventure") && g_painter.Has("Troy.sav"),
          "load refused: the window again, the reason in place of the title");
    int asked = g_confirms;
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Draw();
    Check(g_confirms == asked + 1 && g_confirmName == "Troy" && !sh::IsOpen(),
          "load refused: the same file was selected; read this time, the window stays closed");
    Check(g_refusedAsked == 1, "load done: the game layer is not asked why");
    sh::Open(co::SaveMode::Load);
    load("Troy", false);
    Send(WM_KEYDOWN, VK_ESCAPE);
    sh::RunPending();
    Check(!sh::IsOpen(), "load refused, then Esc: closed, nothing more");
    g_refusal.clear();
    sh::Open(co::SaveMode::Load);
    load("Troy", false);
    Check(!sh::IsOpen() && g_refusedAsked == 3, "load refused where the game layer told the player: closed");
    asked = g_refusedAsked;
    sh::Open(co::SaveMode::Save);
    g_refusal = "not for a save";
    g_confirmDone = false;
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    g_confirmDone = true;
    Draw();
    Check(sh::IsOpen() && g_refusedAsked == asked && !g_painter.Has("not for a save"),
          "save declined: the window again as ever, the game layer not asked");
    Send(WM_KEYDOWN, VK_ESCAPE);
    sh::Attach(kSave);

    // The export: a game without it shows no button.
    sh::Open(co::SaveMode::Load);
    Draw();
    Check(!g_painter.Has("Export for the original game"), "export: a game without it has no button");
    Send(WM_KEYDOWN, VK_ESCAPE);
    // The Recycle Bin's parts are loaded ahead when a game with files of another extension opens the Save window.
    sf::SetRecycleBinAheadForTest(true);
    sh::Open(co::SaveMode::Save);
    Check(!sf::WaitForRecycleBinAhead(0), "ahead: a game with .sav files only: nothing loaded");
    Send(WM_KEYDOWN, VK_ESCAPE);
    sh::Attach(kSaveX);
    sh::Open(co::SaveMode::Load);
    Check(!sf::WaitForRecycleBinAhead(0), "ahead: the Load window: nothing loaded");
    Send(WM_KEYDOWN, VK_ESCAPE);
    sh::Open(co::SaveMode::Save);
    Check(sf::WaitForRecycleBinAhead(60000), "ahead: the Save window: loaded on a thread of its own");
    Send(WM_KEYDOWN, VK_ESCAPE);
    sh::Open(co::SaveMode::Save);
    Check(sf::WaitForRecycleBinAhead(60000), "ahead: ... and every time it opens");
    Send(WM_KEYDOWN, VK_ESCAPE);
    sf::SetRecycleBinAheadForTest(false);
    g_checks = 0;
    Touch("Athens.svx", 1); // the newest: selected when Load opens; Athens.sav is there too
    Touch("Big.svx", 2);
    Touch("Delos.svx", 3);
    const FILETIME athensTime = WriteTimeOf("Athens.svx");
    const int exportX = 300, exportY = co::SaveWindow::kY + co::SaveWindow::kH - 41 + 12; // its middle
    auto clickExport = [&] {
        Send(WM_LBUTTONDOWN, 0, exportX, exportY);
        Send(WM_LBUTTONUP, 0, exportX, exportY);
    };
    auto onExport = [&] { // the cursor on the button for as long as its tooltip takes
        Draw();
        Send(WM_MOUSEMOVE, 0, exportX, exportY);
        Draw();
        Sleep(150);
        Draw();
    };
    sh::Open(co::SaveMode::Load);
    Draw();
    Check(g_painter.Has("Athens.svx") && g_painter.Has("Export for the original game") && g_checks == 1,
          "export: a file of the other extension selected: the button, its answer asked once");
    Draw();
    Check(g_checks == 1, "export: the answer kept while the same file stays selected");
    // Athens.sav is there: the game's question first; No leaves it, the window opens again on the file.
    const std::string before = Content("Athens.sav");
    g_askYes = false;
    clickExport();
    Check(!sh::IsOpen() && g_asks == 0, "export: the click closes the window; nothing done yet");
    sh::RunPending();
    Draw();
    Check(g_asks == 1 && Content("Athens.sav") == before && sh::IsOpen() && g_painter.Has("Loading adventure") &&
              !HasStart("Exported") && !g_painter.Has(co::menu_text::kExportFailed.english),
          "export: a .sav of the name is there: the game's question; No: nothing written, the window again");
    g_askYes = true;
    clickExport();
    sh::RunPending();
    Draw();
    const FILETIME exportedTime = WriteTimeOf("Athens.sav");
    Check(g_asks == 2 && Content("Athens.sav") == "EXPORTED test_save_host_tmp\\Athens.svx" &&
              CompareFileTime(&exportedTime, &athensTime) == 0,
          "export: Yes: Athens.sav replaced with the game layer's bytes, the .svx's time to the 100 ns");
    Check(sh::IsOpen() && g_painter.Has(co::menu_text::kExported.english, co::Font::Normal) &&
              g_painter.Has("Loading adventure", co::Font::Title) && g_painter.Has("Athens.svx") &&
              g_painter.Has("Athens.sav"),
          "export: the window again on the file, the line beside the title, the new .sav listed");
    // A file without a .sav of its name: no question.
    Send(WM_KEYDOWN, VK_ESCAPE);
    sh::Open(co::SaveMode::Load);
    Send(WM_CHAR, 'D'); // the filter: Delos.svx selected
    Draw();
    clickExport();
    sh::RunPending();
    Check(g_asks == 2 && Content("Delos.sav") == "EXPORTED test_save_host_tmp\\Delos.svx",
          "export: no .sav of the name: written without a question");
    // A city that went past the counts: the button greyed out, why below the preview; a click does nothing.
    Send(WM_KEYDOWN, VK_ESCAPE);
    sh::Open(co::SaveMode::Load);
    Send(WM_CHAR, 'B');
    onExport();
    Check(g_painter.Has("Big.svx") && g_painter.Has("Export for the original game") && HasStart("Can't export:"),
          "export: a city that went past the counts: the button greyed out with why");
    Send(WM_MOUSEMOVE, 0, 10, 10);
    Draw();
    Check(!HasStart("Can't export:"), "export: ... why only while the cursor is on the button");
    clickExport();
    Check(sh::IsOpen(), "export: ... its click does nothing");
    Send(WM_KEYDOWN, VK_ESCAPE);
    Touch("Colony.svx", 4);
    sh::Open(co::SaveMode::Load);
    Send(WM_CHAR, 'C');
    onExport();
    Check(g_painter.Has("Colony.svx") && HasStart("Can't export: its home city"),
          "export: a colony saved without its home city: greyed out with why");
    DeleteFileA((std::string(kDir) + "Colony.svx").c_str());
    // The game layer's bytes fail: nothing written, the window says so.
    Send(WM_KEYDOWN, VK_ESCAPE);
    DeleteFileA((std::string(kDir) + "Delos.sav").c_str());
    sh::Open(co::SaveMode::Load);
    Send(WM_CHAR, 'D');
    Draw();
    g_bytesFail = true;
    clickExport();
    sh::RunPending();
    Draw();
    g_bytesFail = false;
    Check(GetFileAttributesA((std::string(kDir) + "Delos.sav").c_str()) == INVALID_FILE_ATTRIBUTES &&
              g_painter.Has("The file could not be exported.", co::Font::Disabled) &&
              g_painter.Has("Loading adventure", co::Font::Title),
          "export: it fails: nothing written, the window says so in the other font, the title stays");
    // The time cannot be set after the old .sav was replaced: the new one is removed, so that no .sav newer than the
    // file stays; the window says it failed.
    Send(WM_KEYDOWN, VK_ESCAPE);
    Touch("Delos.sav", 40); // older than Delos.svx: the filter still selects the .svx
    sh::Open(co::SaveMode::Load);
    Send(WM_CHAR, 'D');
    Draw();
    sh::SetExportTimeFailsForTest(true);
    clickExport();
    sh::RunPending();
    Draw();
    sh::SetExportTimeFailsForTest(false);
    Check(g_asks == 3 && GetFileAttributesA((std::string(kDir) + "Delos.sav").c_str()) == INVALID_FILE_ATTRIBUTES &&
              g_painter.Has("The file could not be exported.", co::Font::Disabled),
          "export: the time cannot be set: the new .sav removed, the window says so");
    // A .sav of the name newer than the .svx (the game wrote it by itself after ours failed): into the Recycle Bin
    // before it is replaced; when it cannot go there, it stays and nothing is written. Older or the same second: replaced.
    {
        sh::SetRecycleForTest(&FakeRecycle);
        const std::string svx = std::string(kDir) + "Delos.svx", sav = std::string(kDir) + "Delos.sav";
        const std::string binned = sav + ".binned", exported = "EXPORTED test_save_host_tmp\\Delos.svx";
        // Delos.svx at a whole second, so that "the same second" below is one.
        const FILETIME was = WriteTimeOf("Delos.svx");
        const uint64_t wasTicks = (static_cast<uint64_t>(was.dwHighDateTime) << 32) | was.dwLowDateTime;
        const FILETIME svxTime = Plus(was, -static_cast<long long>(wasTicks % 10000000u));
        Put("Delos.svx", "", svxTime);
        const long long minute = 600000000ll;
        std::string why;
        Put("Delos.sav", "NEWER", Plus(svxTime, minute));
        g_recycleAnswer = sf::Removed::Recycled;
        g_recycles = 0;
        Check(sh::ExportFile(svx, sav, &why) && g_recycles == 1 && Content("Delos.sav.binned") == "NEWER" &&
                  Content("Delos.sav") == exported,
              "export: a newer .sav: into the Recycle Bin first, then replaced");
        DeleteFileA(binned.c_str());
        Put("Delos.sav", "NEWER", Plus(svxTime, minute));
        g_recycleAnswer = sf::Removed::NoRecycleBin;
        Check(!sh::ExportFile(svx, sav, &why) && why.find("no Recycle Bin") != std::string::npos &&
                  Content("Delos.sav") == "NEWER" && GetFileAttributesA(binned.c_str()) == INVALID_FILE_ATTRIBUTES,
              "export: a newer .sav on a drive without a Recycle Bin: kept, nothing written");
        g_recycleAnswer = sf::Removed::Failed;
        Check(!sh::ExportFile(svx, sav, &why) && why.find("failed") != std::string::npos &&
                  Content("Delos.sav") == "NEWER",
              "export: a newer .sav the Recycle Bin did not take: kept, nothing written");
        g_recycleAnswer = sf::Removed::Recycled;
        g_recycles = 0;
        Put("Delos.sav", "OLDER", Plus(svxTime, -minute));
        Check(sh::ExportFile(svx, sav, &why) && g_recycles == 0 && Content("Delos.sav") == exported,
              "export: an older .sav: replaced, not into the Recycle Bin");
        Put("Delos.sav", "SAME SECOND", Plus(svxTime, 9000000)); // 0.9 s later, the same second
        Check(sh::ExportFile(svx, sav, &why) && g_recycles == 0 && Content("Delos.sav") == exported,
              "export: a .sav of the same second (an earlier export): replaced, not into the Recycle Bin");
        // In the window: the line says where the newer one went, or why nothing was written.
        Put("Delos.sav", "NEWER", Plus(svxTime, minute));
        sh::Open(co::SaveMode::Load);
        Send(WM_CHAR, 'D');
        Send(WM_KEYDOWN, VK_DOWN); // Delos.sav is the newest of the two: the .svx is the next row
        Draw();
        clickExport();
        sh::RunPending();
        Draw();
        Check(Content("Delos.sav.binned") == "NEWER" && Content("Delos.sav") == exported &&
                  g_painter.Has("Exported. The old .sav is in the Recycle Bin.", co::Font::Normal),
              "export: in the window, a newer .sav recycled: the line says so");
        DeleteFileA(binned.c_str());
        Send(WM_KEYDOWN, VK_ESCAPE);
        Put("Delos.sav", "NEWER", Plus(svxTime, minute));
        g_recycleAnswer = sf::Removed::NoRecycleBin;
        sh::Open(co::SaveMode::Load);
        Send(WM_CHAR, 'D');
        Send(WM_KEYDOWN, VK_DOWN);
        Draw();
        clickExport();
        sh::RunPending();
        Draw();
        Check(Content("Delos.sav") == "NEWER" &&
                  g_painter.Has(co::menu_text::kExportNotRecycled.english, co::Font::Disabled),
              "export: in the window, a newer .sav that cannot be recycled: kept, the line says why");
        g_recycleAnswer = sf::Removed::Recycled;
        // The shell itself faults (a program that extends it): the export and the window's Delete say so and go on.
        sh::SetRecycleForTest(nullptr);
        sf::SetShellForTest(+[](const wchar_t *) { *static_cast<volatile int *>(nullptr) = 1; });
        Send(WM_KEYDOWN, VK_ESCAPE);
        Check(!sh::ExportFile(svx, sav, &why) && Content("Delos.sav") == "NEWER" && sh::Available(),
              "export: the shell faults over the newer .sav: kept, nothing written, the window still there");
        Put("Delos.sav", "OLDER", Plus(svxTime, -minute));
        Check(sh::ExportFile(svx, sav, &why) && Content("Delos.sav") == exported,
              "export: ... the next one, with nothing to move, works");
        sf::SetShellForTest(+[](const wchar_t *) { *static_cast<volatile int *>(nullptr) = 1; });
        sh::Open(co::SaveMode::Delete);
        Send(WM_CHAR, 'D');
        Send(WM_KEYDOWN, VK_DOWN);
        Send(WM_KEYDOWN, VK_RETURN);
        Draw();
        Check(sh::IsOpen() && sh::Available() && Content("Delos.sav") == exported &&
                  g_painter.Has(co::menu_text::kSaveNotDeleted.english, co::Font::Disabled),
              "delete: the shell faults: the file stays, the window says so and stays open");
        Send(WM_KEYDOWN, VK_ESCAPE);
        sf::SetShellForTest(nullptr);
        DeleteFileA(sav.c_str());
        DeleteFileA(binned.c_str());
    }
    // An error in the game layer's answer: only the export is gone, the window stays.
    Send(WM_KEYDOWN, VK_ESCAPE);
    MoveFileW(L"test_save_host_tmp", L"test_save_host_kept"); // the files of the other tests aside for these
    CreateDirectoryW(L"test_save_host_tmp", nullptr);
    LookAlikes();
    OtherNames();
    InputMethod();
    Check(RemoveDirectoryW(L"test_save_host_tmp") != 0, "alike: nothing left");
    MoveFileW(L"test_save_host_kept", L"test_save_host_tmp");
    sh::Attach(kSaveX);
    sh::Open(co::SaveMode::Load);
    Send(WM_CHAR, 'D'); // Delos.svx selected: its answer is asked at the next drawing, and it faults
    g_checkFault = true;
    Draw();
    g_checkFault = false;
    Draw();
    Check(sh::IsOpen() && sh::Available() && g_painter.Has("Delos.svx") &&
              !g_painter.Has("Export for the original game"),
          "export: an error in it switches only the export off; the window goes on");
    std::string why;
    Check(!sh::ExportFile(std::string(kDir) + "Delos.svx", std::string(kDir) + "Delos.sav", &why) && !why.empty(),
          "export: ... ExportFile too");
    Send(WM_KEYDOWN, VK_ESCAPE);
    for (const char *f : {"Athens.svx", "Big.svx", "Delos.svx", "Delos.sav"}) {
        DeleteFileA((std::string(kDir) + f).c_str());
    }
    sh::Attach(kSave);
    Check(Did(co::SaveMode::Delete).empty() && sh::IsOpen(), "ours opens: not the game's own dialog, no word"); // open for the error below

    // An error while drawing: closed, and the game's own dialog from then on.
    g_fault = true;
    Draw();
    g_fault = false;
    Check(!sh::IsOpen() && !g_capture, "an error while drawing closes the window");
    Check(!sh::Open(co::SaveMode::Load) && !sh::Available(), "... and it is not available any more");
    Check(Did(co::SaveMode::Load) == "theirs. ", "... no word where the game's own dialog lists every save");
    sh::Attach(kSaveX);
    const std::string told = kTold;
    Check(Did(co::SaveMode::Load) == told && Did(co::SaveMode::Load) == told && Did(co::SaveMode::Delete) == told,
          "... where it does not: told each time, once that dialog is open");
    Check(Did(co::SaveMode::Save) == "theirs. ", "... but not for Save, which works there");
    sh::Attach(kSave);
    Check(g_modal->text->wanted() == core::input::ime::Wanted::Never, "... nor its box for an input method");

    for (const char *f : {"Athens.sav", "Troy.sav"}) {
        DeleteFileA((std::string(kDir) + f).c_str());
    }
    for (int i = 0; i < 25; ++i) {
        std::snprintf(name, sizeof(name), "z%02d.sav", i);
        DeleteFileA((std::string(kDir) + name).c_str());
    }
    RemoveDirectoryA("test_save_host_tmp");
    std::printf("%s (%d failure(s))\n", g_failures ? "FAILED" : "PASSED", g_failures);
    return g_failures ? 1 : 0;
}
