#include "core/options/save_host.h"

#include "core/diag/guard.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/options/menu_text.h"
#include "core/save/replace.h"
#include "core/settings/settings.h"
#include "core/ui/settings_view.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <memory>
#include <utility>
#include <vector>

namespace core::options::save_host {
namespace {

namespace mt = core::options::menu_text;
namespace sf = core::options::save_files;
namespace cs = core::settings;
using core::lang::Tr;

const SaveGame *g_game = nullptr;
bool g_attached = false;
bool g_open = false;
SaveWindow g_window;
core::diag::Feature g_feature{"save window (core/options/save_host)"};
int g_sortSetting = -1;
unsigned g_lastVk = 0; // the last key pressed in the window: held from the game until released after it closes
bool g_nextFromPause = false; // FromPauseMenu: the next Open comes from the pause menu
bool g_fromPause = false;     // the window open now came from it

// A name to hand to the game at the next game loop pass.
struct Pending {
    bool due = false;
    bool exporting = false; // the file to export (Load), not to read
    SaveMode mode = SaveMode::Load;
    std::string name;
    std::string file; // Load: the chosen file
    int first = 0;    // the list's first row shown, for the window opened again (after an export, a refused load)
};
Pending g_pending;

// The export: its own guard (a fault leaves the window without the button), and the selected file's answer, kept
// while the same file (by its time and size) stays selected.
core::diag::Feature g_exportFeature{"save window's export (core/options/save_host)"};
struct ExportSeen {
    bool valid = false;
    std::string path;
    uint64_t written = 0, size = 0;
    Exportable result = Exportable::Damaged;
};
ExportSeen g_exportSeen;
bool g_timeFailsForTest = false; // the export's time cannot be set (SetExportTimeFailsForTest)
core::options::save_files::Removed (*g_recycle)(const std::string &) = &core::options::save_files::ToRecycleBin;

namespace pl = core::options::save_preview_loader;

// The preview.
std::unique_ptr<PreviewGame> g_preview;
bool g_iconsTried = false;
struct Icon {
    std::vector<uint16_t> px;
    int w = 0, h = 0;
    PixelsRef Ref() const { return px.empty() ? PixelsRef{} : PixelsRef{px.data(), w, h}; }
};
Icon g_populationIcon, g_fundsIcon;
std::shared_ptr<pl::Done> g_shown; // the preview drawn now (kept while the window draws it)

const char *const kOrders[] = {"newest", "name"};
const char *const kOrderLabels[] = {"newest (the newest first)", "name (by name)"};

sf::Order SortSetting()
{
    char v[cs::kValueSize] = "";
    if (g_sortSetting >= 0) {
        cs::Value(g_sortSetting, v, sizeof v);
    }
    return std::strcmp(v, "name") == 0 ? sf::Order::Name : sf::Order::Newest;
}

// The picture under the window, kept at its first drawing and put back where the window was when it closes (some of the
// games' screens draw only part of the screen again).
struct Under {
    options_host::GameFrame frame;
    std::vector<unsigned char> rows;
    bool kept = false;
};
Under g_under;
bool g_takeUnder = false;

void DropUnder()
{
    g_under.kept = false;
    std::vector<unsigned char>().swap(g_under.rows);
}

bool Usable(const options_host::GameFrame &f)
{
    return f.pixels != nullptr && f.width > 0 && f.height > 0 && f.pitch >= f.width * 2;
}

void TakeUnder()
{
    g_takeUnder = false;
    DropUnder();
    options_host::GameFrame f;
    if (!g_game->frame(&f) || !Usable(f)) {
        return;
    }
    const size_t row = static_cast<size_t>(f.width) * 2;
    g_under.rows.resize(row * static_cast<size_t>(f.height));
    for (int y = 0; y < f.height; ++y) {
        std::memcpy(&g_under.rows[row * y], f.pixels + static_cast<size_t>(f.pitch) * y, row);
    }
    g_under.frame = f;
    g_under.kept = true;
}

void PutUnderBack()
{
    if (!g_under.kept) {
        return;
    }
    options_host::GameFrame f;
    const options_host::GameFrame &k = g_under.frame;
    if (g_game->frame(&f) && Usable(f) && f.pixels == k.pixels && f.pitch == k.pitch && f.width == k.width &&
        f.height == k.height && f.screen == k.screen) {
        // Only where the window was: the rest is as the game has drawn it since. The kept picture is older there: opened
        // from the File menu it still has the menu, which showed again under the game's "overwrite?" box.
        int ox = 0, oy = 0;
        g_game->pause.origin(&ox, &oy);
        const int x0 = std::clamp(ox + SaveWindow::kX, 0, f.width);
        const int x1 = std::clamp(ox + SaveWindow::kX + SaveWindow::kW, x0, f.width);
        const int y0 = std::clamp(oy + SaveWindow::kY, 0, f.height);
        const int y1 = std::clamp(oy + SaveWindow::kY + SaveWindow::kH, y0, f.height);
        const size_t row = static_cast<size_t>(f.width) * 2, from = static_cast<size_t>(x0) * 2;
        for (int y = y0; y < y1; ++y) {
            std::memcpy(f.pixels + static_cast<size_t>(f.pitch) * y + from, &g_under.rows[row * y] + from,
                        static_cast<size_t>(x1 - x0) * 2);
        }
    }
    DropUnder();
}

void Capture(bool on)
{
    core::ui::SetOtherCapture(on, on ? 0 : g_lastVk);
    core::ui::SetTypingCapture(on);
}

void Close(const char *why)
{
    if (!g_open) {
        return;
    }
    g_open = false;
    Capture(false);
    g_takeUnder = false;
    PutUnderBack();
    g_game->pause.redraw();
    core_log("save window: closed (%s)", why);
}

// After an error: closed, nothing pending, nothing put back.
void Reset()
{
    g_open = false;
    g_pending = Pending{};
    Capture(false);
    g_takeUnder = false;
    DropUnder();
}

const char *ModeName(SaveMode m)
{
    return m == SaveMode::Save ? "save" : m == SaveMode::Load ? "load" : "delete";
}

// The saves folder ending in a backslash: the games' own function returns it without one (they add it before the
// name).
std::string Folder()
{
    std::string dir = g_game->folder();
    if (!dir.empty() && dir.back() != '\\' && dir.back() != '/') {
        dir += '\\';
    }
    return dir;
}

int MaxLength()
{
    return sf::MaxNameLength(static_cast<int>(Folder().size()));
}

std::vector<sf::Entry> Files()
{
    std::vector<sf::Entry> files = sf::List(Folder(), ".sav", MaxLength());
    if (g_game->otherExtension) {
        for (sf::Entry &e : sf::List(Folder(), g_game->otherExtension, MaxLength())) {
            if (g_game->classify) {
                g_game->classify(Folder() + e.file, &e);
            }
            files.push_back(std::move(e));
        }
    }
    return files;
}

std::string StartName(const char **source)
{
    const int max = MaxLength();
    std::string name = sf::Clean(g_game->cityName(), g_game->extra, GetACP(), max);
    *source = "the city's name";
    if (name.empty()) {
        name = sf::Clean(g_game->lastName(), g_game->extra, GetACP(), max);
        *source = "no city's name: the name last read or saved";
    }
    return name;
}

// The clipboard's owner: the game's window (Windows wants a window to put text on the clipboard).
HWND ClipboardOwner()
{
    HWND w = GetActiveWindow();
    return w ? w : GetForegroundWindow();
}

std::wstring ClipboardGet()
{
    constexpr size_t kMost = 4096; // far more than a name; the rest is left out
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        return std::wstring();
    }
    if (!OpenClipboard(ClipboardOwner())) {
        core_log("save window: the clipboard could not be opened (error %lu)", GetLastError());
        return std::wstring();
    }
    std::wstring text;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        const size_t room = GlobalSize(h) / sizeof(wchar_t);
        if (const auto *p = static_cast<const wchar_t *>(GlobalLock(h))) {
            text.assign(p, wcsnlen(p, std::min(room, kMost)));
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return text;
}

void ClipboardSet(const std::wstring &text)
{
    if (!OpenClipboard(ClipboardOwner())) {
        core_log("save window: the clipboard could not be opened (error %lu)", GetLastError());
        return;
    }
    EmptyClipboard();
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
    bool ok = false;
    if (g) {
        if (auto *p = static_cast<wchar_t *>(GlobalLock(g))) {
            std::memcpy(p, text.c_str(), (text.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(g);
            ok = SetClipboardData(CF_UNICODETEXT, g) != nullptr;
        }
        if (!ok) {
            GlobalFree(g);
        }
    }
    CloseClipboard();
    if (!ok) {
        core_log("save window: the text could not be put on the clipboard (error %lu)", GetLastError());
    }
}

// A number with its thousands separated (both games' own panels write them so).
std::string Thousands(int v)
{
    const std::string digits = std::to_string(v < 0 ? -static_cast<long long>(v) : static_cast<long long>(v));
    const char *const separator = Tr(mt::kThousands);
    std::string out;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && (digits.size() - i) % 3 == 0) {
            out += separator;
        }
        out += digits[i];
    }
    return v < 0 ? "-" + out : out;
}

// The selected file's preview for the window (under the preview's own guard: the game layer's words are the game's).
void UpdatePreviewNow(void *)
{
    const unsigned now = GetTickCount();
    const sf::Entry *e = g_window.SelectedEntry();
    if (e && e->openable) {
        pl::Want(Folder() + e->file, e->written, e->size, now);
    }
    else {
        pl::Want(std::string(), 0, 0, now);
    }
    std::shared_ptr<pl::Done> d;
    SavePreview v;
    switch (pl::Get(now, &d)) {
    case pl::State::Reading: v.state = SavePreview::State::Reading; break;
    case pl::State::Ready:
        if (!d->ok) {
            v.state = SavePreview::State::NoPreview;
            break;
        }
        if (const int texts = core::lang::g_changes.load(std::memory_order_acquire); d->wordsMade != texts) {
            d->wordsMade = texts;
            const save_preview::Preview &p = d->preview;
            std::string campaign = p.campaign; // the game layer makes UTF-8 of it
            g_preview->words(p, &d->city, &d->date, &campaign);
            d->level = campaign;
            if (p.mission > 0 && !campaign.empty()) {
                d->level = core::lang::Format(mt::kSaveMission, campaign, p.mission);
            }
            d->population = Thousands(p.population);
            d->funds = Thousands(p.funds);
        }
        v.state = SavePreview::State::Ready;
        v.city = d->city;
        v.level = d->level;
        v.date = d->date;
        v.population = d->population;
        v.funds = d->funds;
        v.map = PixelsRef{d->map.empty() ? nullptr : d->map.data(), d->mapW, d->mapH};
        break;
    default: break;
    }
    g_shown = std::move(d);
    g_window.SetPreview(std::move(v));
}

void DrawPreviewNow(void *)
{
    g_window.DrawPreview(g_game->pause.painter);
}

// Both under the preview's guard: a fault leaves the window without a preview, the window itself goes on.
void Preview(bool draw)
{
    if (!g_preview || !pl::Available()) {
        g_window.SetPreview(SavePreview{});
        g_shown.reset();
        return;
    }
    if (!core::diag::Guarded(pl::Feature(), draw ? &DrawPreviewNow : &UpdatePreviewNow, nullptr)) {
        g_window.SetPreview(SavePreview{});
        g_shown.reset();
        core_log("save window: the preview is switched off after an error; the window goes on without it");
    }
}

// Opened from the pause menu: Cancel, and a save done, show it again (the game stays paused); a load goes to the city.
void BackToPause()
{
    if (g_fromPause) {
        g_fromPause = false;
        pause_menu::Reopen();
    }
}

struct OpenArgs {
    SaveMode mode;
    std::string name; // Save: the name to start with ("": the default)
    bool given;
    std::string select = {};  // Load, given: the file selected again (after an export or a refused load)
    std::string message = {}; // ... and the line in place of the title ("": none)
    std::string exported = {}; // ... or what the export did, below the preview ("": none)
    bool exportFailed = false;
    int first = -1;      // given: the list's first row shown (-1: where the window last had it)
};

void OpenNow(void *p)
{
    const OpenArgs &a = *static_cast<const OpenArgs *>(p);
    SaveTexts t;
    t.action[0] = Tr(mt::kSaveSave);
    t.action[1] = Tr(mt::kSaveLoad);
    t.action[2] = Tr(mt::kSaveDelete);
    t.cancel = Tr(mt::kSaveCancel);
    t.sortNewest = Tr(mt::kSortNewest);
    t.sortName = Tr(mt::kSortName);
    t.filter = Tr(mt::kSaveFilter);
    t.newFile = Tr(mt::kSaveNewFile);
    t.saved = Tr(mt::kSaved);
    t.notOpenable = Tr(mt::kSaveNotOpenable);
    t.reading = Tr(mt::kSaveReading);
    t.noPreview = Tr(mt::kSaveNoPreview);
    t.population = Tr(mt::kSavePopulation);
    t.funds = Tr(mt::kSaveFunds);
    t.exportAction = Tr(mt::kSaveExport);
    g_game->texts(&t);
    g_window.SetTexts(t);
    g_window.SetClipboard(Clipboard{&ClipboardGet, &ClipboardSet});
    if (g_preview && !g_iconsTried) {
        g_iconsTried = true;
        const std::wstring pack = GameFolder() + g_preview->iconPack;
        for (auto [icon, group] : {std::pair{&g_populationIcon, g_preview->populationIcon},
                                   std::pair{&g_fundsIcon, g_preview->fundsIcon}}) {
            if (!save_minimap::ReadGroupPicture(pack, group, &icon->px, &icon->w, &icon->h)) {
                icon->px.clear();
                core_log("save window: the preview's icon (group %d) could not be read; its number goes without", group);
            }
        }
    }
    g_window.SetIcons(g_populationIcon.Ref(), g_fundsIcon.Ref());
    g_window.SetTimeText(&sf::FormatFileTime);
    g_window.SetMessageFont(g_game->messageFont);
    const int max = MaxLength();
    g_window.SetNameRules(g_game->extra, GetACP(), max);
    std::vector<sf::Entry> files = Files();
    const char *source = "given back";
    std::string name = a.name;
    if (!a.given) {
        g_fromPause = g_nextFromPause; // opened again after a declined save: where it came from stays
        name = a.mode == SaveMode::Save ? StartName(&source) : std::string();
    }
    g_nextFromPause = false;
    const int shownFrom = a.first >= 0 ? a.first : g_window.FirstRow();
    g_window.Open(a.mode, files, SortSetting(), name);
    if (a.given) {
        if (!a.select.empty()) {
            g_window.SelectFile(a.select);
        }
        g_window.ShowFrom(shownFrom); // back after a declined save: the list where it was, not scrolled anew
        if (!a.message.empty()) {
            g_window.ShowMessage(a.message);
        }
        g_window.ShowExportMessage(a.exported, a.exportFailed);
    }
    g_exportSeen = ExportSeen{}; // the files may have changed
    g_window.Touch(GetTickCount());
    DropUnder();
    g_takeUnder = true;
    g_open = true;
    g_lastVk = 0;
    Capture(true);
    core_log("save window: opened (%s%s; %d file(s) in %s, names up to %d)", ModeName(a.mode),
             g_fromPause ? " from the pause menu" : "", static_cast<int>(files.size()), Folder().c_str(), max);
    if (a.mode == SaveMode::Save) {
        core_log("save window: the name to start with: \"%s\" (%s)", name.c_str(), source);
        if (g_game->otherExtension) {
            // Saving under the name of a .sav moves that one into the Recycle Bin while the game waits.
            sf::LoadRecycleBinAhead(Folder());
        }
    }
}

bool OpenWith(const OpenArgs &a)
{
    if (!Available()) {
        if (g_attached) {
            core_log("save window: not available after an error; the game's own dialog opens");
        }
        return false;
    }
    if (g_open) {
        return true;
    }
    OpenArgs copy = a;
    if (!core::diag::Guarded(g_feature, &OpenNow, &copy)) {
        Reset();
        core_log("save window: could not open; the game's own dialog opens");
        return false;
    }
    return true;
}

void Delete(const std::string &file)
{
    const std::string path = Folder() + file;
    const sf::Removed r = sf::ToRecycleBin(path);
    if (r == sf::Removed::Recycled) {
        core_log("save window: %s moved to the Recycle Bin", path.c_str());
        g_window.SetFiles(Files());
        return;
    }
    core_log("save window: %s not deleted (%s)", path.c_str(),
             r == sf::Removed::NoRecycleBin ? "the drive has no Recycle Bin" : "the delete failed");
    g_window.ShowMessage(Tr(r == sf::Removed::NoRecycleBin ? mt::kSaveNoRecycleBin : mt::kSaveNotDeleted));
    g_window.SetFiles(Files());
}

bool EndsWithNoCase(const std::string &s, const char *tail)
{
    const size_t n = std::strlen(tail);
    return s.size() >= n && _stricmp(s.c_str() + s.size() - n, tail) == 0;
}

const char *ExportNote(Exportable r)
{
    switch (r) {
    case Exportable::Yes: return "";
    case Exportable::WentPast: return Tr(mt::kExportWentPast);
    case Exportable::HomeWentPast: return Tr(mt::kExportHomeWentPast);
    case Exportable::HomeTooLarge: return Tr(mt::kExportHomeTooLarge);
    case Exportable::HomeMissing: return Tr(mt::kExportHomeMissing);
    default: return Tr(mt::kExportDamaged);
    }
}

const char *ExportName(Exportable r)
{
    switch (r) {
    case Exportable::Yes: return "can be exported";
    case Exportable::WentPast: return "not exported: the city went past the original game's counts";
    case Exportable::HomeWentPast: return "not exported: its home city went past the original game's counts";
    case Exportable::HomeTooLarge: return "not exported: its home city is too large for the original game's save";
    case Exportable::HomeMissing: return "not exported: a colony whose home city is not in the save";
    default: return "not exported: it does not check out";
    }
}

// The export button for the selected file (Load, a file of the other extension), the answer kept for the same file.
void UpdateExportNow(void *)
{
    SaveExport x;
    const sf::Entry *e = g_window.SelectedEntry();
    if (g_game->exporting && g_game->otherExtension && g_window.Mode() == SaveMode::Load && e &&
        EndsWithNoCase(e->file, g_game->otherExtension)) {
        x.offered = true;
        if (e->openable) { // one that cannot be read has its own line already
            const std::string path = Folder() + e->file;
            if (!g_exportSeen.valid || g_exportSeen.path != path || g_exportSeen.written != e->written ||
                g_exportSeen.size != e->size) {
                g_exportSeen = ExportSeen{true, path, e->written, e->size, g_game->exporting->check(path)};
                core_log("save window: %s %s", path.c_str(), ExportName(g_exportSeen.result));
            }
            x.enabled = g_exportSeen.result == Exportable::Yes;
            x.note = ExportNote(g_exportSeen.result);
        }
    }
    g_window.SetExport(std::move(x));
}

void UpdateExport()
{
    if (!core::diag::Enabled(g_exportFeature) || !core::diag::Guarded(g_exportFeature, &UpdateExportNow, nullptr)) {
        if (g_window.Export().offered) {
            core_log("save window: the export is switched off after an error; the window goes on without it");
        }
        g_window.SetExport(SaveExport{});
    }
}

struct ExportArgs {
    std::string path, target;
    std::string why;
    bool ok = false;
    bool recycled = false;    // a newer file of the target's name went to the Recycle Bin first
    bool notRecycled = false; // ... or could not, and nothing was written
};

// The target's last write time is a later second than the file's: a save the game wrote by itself after the file (the
// fallback when our write failed). The same second is not newer: an earlier export gave the target the file's time.
bool NewerThan(const WIN32_FILE_ATTRIBUTE_DATA &target, const WIN32_FILE_ATTRIBUTE_DATA &file)
{
    auto seconds = [](const FILETIME &t) {
        return ((static_cast<uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime) / 10000000u;
    };
    return seconds(target.ftLastWriteTime) > seconds(file.ftLastWriteTime);
}

void ExportFileNow(void *p)
{
    ExportArgs &a = *static_cast<ExportArgs *>(p);
    if (!g_game || !g_game->exporting) {
        a.why = "no export in this game";
        return;
    }
    WIN32_FILE_ATTRIBUTE_DATA from{};
    if (!GetFileAttributesExA(a.path.c_str(), GetFileExInfoStandard, &from)) {
        a.why = "its time cannot be read (error " + std::to_string(GetLastError()) + ")";
        return;
    }
    std::vector<unsigned char> bytes;
    if (!g_game->exporting->bytes(a.path, &bytes, &a.why)) {
        return;
    }
    // A newer target holds later play than the file: it goes to the Recycle Bin before it is replaced. Where Windows
    // would delete it for good instead, or the move fails, it stays and nothing is written (as for the other file of a
    // save's name, core/save/replace's RemoveOther).
    WIN32_FILE_ATTRIBUTE_DATA old{};
    if (GetFileAttributesExA(a.target.c_str(), GetFileExInfoStandard, &old) && NewerThan(old, from)) {
        const sf::Removed r = g_recycle(a.target);
        if (r != sf::Removed::Recycled) {
            a.notRecycled = true;
            a.why = std::string("a newer ") + a.target + " is kept: " +
                    (r == sf::Removed::NoRecycleBin ? "the drive has no Recycle Bin" : "the move to the Recycle Bin failed");
            return;
        }
        a.recycled = true;
        core_log("save window: the newer %s moved to the Recycle Bin before the export", a.target.c_str());
    }
    if (!core::save::replace::Write(a.target, bytes, false, &a.why)) {
        return;
    }
    // The same last write time as the file: of the two, the game layer reads the other one in the same second.
    const HANDLE h = CreateFileA(a.target.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    const bool timed = h != INVALID_HANDLE_VALUE && !g_timeFailsForTest &&
                       SetFileTime(h, nullptr, nullptr, &from.ftLastWriteTime);
    const DWORD error = GetLastError();
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
    }
    if (!timed) {
        DeleteFileA(a.target.c_str()); // never a .sav newer than the file it came from
        a.why = "its time could not be set (error " + std::to_string(error) + "); the new file is removed";
        return;
    }
    a.ok = true;
    core_log("save window: %s exported as %s (%lu bytes)", a.path.c_str(), a.target.c_str(),
             static_cast<unsigned long>(bytes.size()));
}

bool ExportFileGuarded(ExportArgs *a)
{
    if (!core::diag::Enabled(g_exportFeature)) {
        a->why = "the export is off after an error";
        return false;
    }
    if (!core::diag::Guarded(g_exportFeature, &ExportFileNow, a)) {
        a->why = "an error while exporting; the export is off from now on";
        return false;
    }
    return a->ok;
}

// The export the window asked for, at the game loop pass: the window drawn into the game's picture first (the game's
// question box shows over it, as for a save), the question when a .sav of the name is there, then the export.
struct ExportRun {
    std::string name, file;
    bool asked = false, declined = false, ok = false;
    std::string why;
};

void ExportAskNow(void *p)
{
    ExportRun &r = *static_cast<ExportRun *>(p);
    const std::string target = Folder() + r.name + ".sav";
    if (GetFileAttributesA(target.c_str()) != INVALID_FILE_ATTRIBUTES) {
        options_host::GameFrame f;
        if (g_game->frame(&f) && Usable(f)) {
            g_game->pause.beginDraw();
            g_window.Draw(g_game->pause.painter, GetTickCount());
            Preview(true);
        }
        r.asked = true;
        r.declined = !g_game->exporting->askReplace();
    }
}

void RunExport(const Pending &p)
{
    ExportRun r;
    r.name = p.name;
    r.file = p.file;
    if (!core::diag::Enabled(g_exportFeature) || !core::diag::Guarded(g_exportFeature, &ExportAskNow, &r)) {
        r.declined = true;
        r.why = "the export is off after an error";
    }
    OpenArgs o{SaveMode::Load, std::string(), true};
    if (r.declined) {
        core_log("save window: %s not exported (%s)", p.file.c_str(),
                 r.why.empty() ? "the player declined to replace the .sav" : r.why.c_str());
        o.exportFailed = !r.why.empty();
        o.exported = o.exportFailed ? Tr(mt::kExportFailed) : "";
    }
    else {
        ExportArgs a;
        a.path = Folder() + p.file;
        a.target = Folder() + p.name + ".sav";
        if (ExportFileGuarded(&a)) {
            o.exported = Tr(a.recycled ? mt::kExportedRecycled : mt::kExported);
        }
        else {
            core_log("save window: %s NOT exported: %s", a.path.c_str(), a.why.c_str());
            o.exported = Tr(a.notRecycled ? mt::kExportNotRecycled : mt::kExportFailed);
            o.exportFailed = true;
        }
    }
    o.select = p.file;
    o.first = p.first;
    OpenWith(o);
}

// What the window asked for after an input.
void Act()
{
    const SaveRequest r = g_window.Take();
    switch (r.kind) {
    case SaveRequest::Close:
        Close("Cancel");
        BackToPause();
        break;
    case SaveRequest::SortChanged:
        if (g_sortSetting >= 0) {
            cs::Request(g_sortSetting, kOrders[g_window.Order() == sf::Order::Name ? 1 : 0], true);
        }
        break;
    case SaveRequest::Delete: Delete(r.name); break;
    case SaveRequest::Export:
        g_pending = Pending{};
        g_pending.due = true;
        g_pending.exporting = true;
        g_pending.mode = SaveMode::Load;
        g_pending.name = r.name;
        g_pending.file = r.file;
        g_pending.first = g_window.FirstRow();
        Close("Export");
        break;
    case SaveRequest::Confirm: {
        if (r.mode == SaveMode::Load) {
            // The list was made when the window opened: the file may be gone since.
            const std::string path = Folder() + (r.file.empty() ? r.name + ".sav" : r.file);
            if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
                SaveTexts t;
                g_game->texts(&t);
                g_window.ShowMessage(t.missing);
                g_window.SetFiles(Files());
                core_log("save window: %s is not there any more", path.c_str());
                break;
            }
        }
        g_pending.due = true;
        g_pending.mode = r.mode;
        g_pending.name = r.name;
        g_pending.file = r.file;
        g_pending.first = g_window.FirstRow();
        Close(r.mode == SaveMode::Save ? "Save" : "Load");
        break;
    }
    default: break;
    }
}

struct Message {
    UINT m;
    WPARAM w;
    int x, y;
};

void HandleNow(void *p)
{
    const Message &msg = *static_cast<const Message *>(p);
    int ox = 0, oy = 0;
    g_game->pause.origin(&ox, &oy);
    const int x = msg.x - ox, y = msg.y - oy;
    if (msg.m != WM_MOUSEMOVE) {
        g_window.Touch(GetTickCount()); // the text cursor shown at once after a key or a click
    }
    UpdateExport(); // the button as it is for the file selected now
    switch (msg.m) {
    case WM_MOUSEMOVE: g_window.MouseMove(x, y); break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        g_game->pause.click();
        g_window.MouseDown(x, y, GetTickCount());
        break;
    case WM_LBUTTONUP: g_window.MouseUp(x, y); break;
    case WM_RBUTTONUP: g_window.RightClick(); break;
    case WM_MOUSEWHEEL: g_window.Wheel(GET_WHEEL_DELTA_WPARAM(msg.w) / WHEEL_DELTA); break;
    case WM_KEYDOWN: {
        g_lastVk = static_cast<unsigned>(msg.w);
        // Ctrl with Alt is AltGr on many keyboards (its letters are typed): not a shortcut.
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0 && (GetKeyState(VK_MENU) & 0x8000) == 0;
        g_window.Key(static_cast<int>(msg.w), ctrl, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
        break;
    }
    case WM_CHAR: g_window.Char(static_cast<unsigned char>(msg.w)); break;
    default: break;
    }
    Act();
}

void DrawNow(void *)
{
    if (g_takeUnder) {
        TakeUnder();
    }
    Preview(false);
    UpdateExport();
    g_game->pause.beginDraw();
    g_window.Draw(g_game->pause.painter, GetTickCount());
    Preview(true);
    g_window.DrawTooltip(g_game->pause.painter, GetTickCount());
    g_game->pause.redraw(); // the screen under the window is drawn again next frame
}

struct Handover {
    SaveMode mode;
    std::string name;
    std::string file;
    bool done = false;
    bool refused = false; // Load, not done: the window again, with why
    std::string why = {};
};

void HandOverNow(void *p)
{
    Handover &h = *static_cast<Handover *>(p);
    // A save: the window drawn into the game's picture first, so that the game's own "overwrite?" box (drawn over
    // the picture as it is) shows over our window, as part of it, the preview included. The game draws its screen
    // again afterwards.
    options_host::GameFrame f;
    if (h.mode == SaveMode::Save && g_game->frame(&f) && Usable(f)) {
        g_game->pause.beginDraw();
        g_window.Draw(g_game->pause.painter, GetTickCount());
        Preview(true);
    }
    if (h.mode == SaveMode::Load && g_game->chosen && !h.file.empty()) {
        g_game->chosen(Folder() + h.file);
    }
    h.done = g_game->confirm(h.mode, h.name.c_str());
    if (!h.done && h.mode == SaveMode::Load && g_game->refused) {
        h.refused = g_game->refused(&h.why);
    }
}

} // namespace

void RegisterSettings()
{
    using cs::Effect;
    using cs::Item;
    using cs::Type;
    g_sortSetting = cs::Register(Item{
        "ui", "save_window_sort", "Save window: order",
        "How the Load, Save and Delete window lists the saves when it opens. Its sort button changes it, and the "
        "window remembers the last choice here.",
        Type::Choice, "newest", Effect::Live, true, true, 0, 0, 0, nullptr, kOrders, kOrderLabels, 2});
}

void Attach(const SaveGame &game)
{
    g_game = &game;
    g_attached = true;
    core_log("save window: available (%s)", game.pause.logName);
}

bool Available()
{
    return g_attached && core::diag::Enabled(g_feature);
}

std::wstring GameFolder()
{
    wchar_t path[MAX_PATH];
    DWORD len = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return std::wstring();
    }
    while (len > 0 && path[len - 1] != L'\\') {
        --len;
    }
    return std::wstring(path, len);
}

std::string DateText(const std::string &month, int year, const std::string &before, const std::string &after)
{
    return year < 0 ? core::lang::Format(mt::kSaveDateBefore, month, -year, before)
                    : core::lang::Format(mt::kSaveDateAfter, month, after, year);
}

void AttachPreview(const PreviewGame &game)
{
    g_preview = std::make_unique<PreviewGame>(game);
    pl::Attach(pl::Game(game.read, game.art));
    core_log("save window: previews available (%ls)", game.art.pack.c_str());
}

bool Open(SaveMode mode)
{
    const bool ok = OpenWith(OpenArgs{mode, std::string(), false});
    g_nextFromPause = false; // also when the game's own dialog opens instead
    return ok;
}

void FromPauseMenu()
{
    g_nextFromPause = true;
}

bool IsOpen()
{
    return g_open;
}

void HandleMessage(UINT m, WPARAM w, LPARAM l, int x, int y)
{
    (void)l;
    if (!g_open) {
        return;
    }
    Message msg{m, w, x, y};
    if (!core::diag::Guarded(g_feature, &HandleNow, &msg)) {
        Reset();
        g_game->pause.redraw();
        core_log("save window: closed after an error; the game's own dialog opens from now on");
    }
}

void OnPresent(unsigned long caller)
{
    if (!g_open || !g_game->pause.canDraw(caller)) {
        return;
    }
    if (!core::diag::Guarded(g_feature, &DrawNow, nullptr)) {
        Reset();
        g_game->pause.redraw();
        core_log("save window: closed after an error while drawing; the game's own dialog opens from now on");
    }
}

void RunPending()
{
    if (!g_pending.due || !g_attached) {
        return;
    }
    if (g_pending.exporting) {
        const Pending p = g_pending;
        g_pending = Pending{};
        RunExport(p);
        return;
    }
    Handover h{g_pending.mode, g_pending.name, g_pending.file};
    const int first = g_pending.first;
    g_pending = Pending{};
    if (!core::diag::Guarded(g_feature, &HandOverNow, &h)) {
        Reset();
        core_log("save window: an error while handing \"%s\" to the game", h.name.c_str());
        return;
    }
    core_log("save window: %s \"%s\" %s", ModeName(h.mode), h.name.c_str(),
             h.done                       ? "done by the game"
             : h.mode == SaveMode::Save ? "not done by the game (the player declined)"
             : h.refused                ? "not read: the window opens again and says why"
                                        : "not read");
    if (!h.done && h.mode == SaveMode::Save) {
        OpenWith(OpenArgs{SaveMode::Save, h.name, true}); // back to the window, the name as it was
    }
    else if (h.done && h.mode == SaveMode::Save) {
        BackToPause();
    }
    else if (h.refused) {
        OpenArgs o{SaveMode::Load, std::string(), true};
        o.select = h.file;
        o.message = h.why;
        o.first = first;
        OpenWith(o);
    }
    else {
        g_fromPause = false; // a load goes to the city
    }
}

bool ExportFile(const std::string &path, const std::string &target, std::string *why)
{
    ExportArgs a;
    a.path = path;
    a.target = target;
    const bool ok = ExportFileGuarded(&a);
    if (!ok) {
        core_log("save window: %s NOT exported: %s", path.c_str(), a.why.c_str());
    }
    if (why) {
        *why = a.why;
    }
    return ok;
}

void SetExportTimeFailsForTest(bool on)
{
    g_timeFailsForTest = on;
}

void SetExportRecycleForTest(Recycle_fn recycle)
{
    g_recycle = recycle ? recycle : &core::options::save_files::ToRecycleBin;
}

} // namespace core::options::save_host
