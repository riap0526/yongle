#include "core/options/save_host.h"

#include "core/diag/guard.h"
#include "core/log.h"
#include "core/options/menu_text.h"
#include "core/settings/settings.h"
#include "core/ui/settings_view.h"

#include <windows.h>

#include <cstring>
#include <vector>

namespace core::options::save_host {
namespace {

namespace mt = core::options::menu_text;
namespace sf = core::options::save_files;
namespace cs = core::settings;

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
    SaveMode mode = SaveMode::Load;
    std::string name;
};
Pending g_pending;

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

// The picture under the window, kept at its first drawing and put back when it closes (some of the games' screens draw
// only part of the screen again; core/options/options_host does the same).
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
        const size_t row = static_cast<size_t>(f.width) * 2;
        for (int y = 0; y < f.height; ++y) {
            std::memcpy(f.pixels + static_cast<size_t>(f.pitch) * y, &g_under.rows[row * y], row);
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
    return sf::List(Folder(), ".sav", MaxLength());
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
};

void OpenNow(void *p)
{
    const OpenArgs &a = *static_cast<const OpenArgs *>(p);
    SaveTexts t;
    t.action[0] = mt::kSaveSave;
    t.action[1] = mt::kSaveLoad;
    t.action[2] = mt::kSaveDelete;
    t.cancel = mt::kSaveCancel;
    t.sortNewest = mt::kSortNewest;
    t.sortName = mt::kSortName;
    t.filter = mt::kSaveFilter;
    t.newFile = mt::kSaveNewFile;
    t.saved = mt::kSaved;
    t.notOpenable = mt::kSaveNotOpenable;
    g_game->texts(&t);
    g_window.SetTexts(t);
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
    const int shownFrom = g_window.FirstRow();
    g_window.Open(a.mode, files, SortSetting(), name);
    if (a.given) {
        g_window.ShowFrom(shownFrom); // back after a declined save: the list where it was, not scrolled anew
    }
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
    g_window.ShowMessage(r == sf::Removed::NoRecycleBin ? mt::kSaveNoRecycleBin : mt::kSaveNotDeleted);
    g_window.SetFiles(Files());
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
    case SaveRequest::Confirm: {
        if (r.mode == SaveMode::Load) {
            // The list was made when the window opened: the file may be gone since.
            const std::string path = Folder() + r.name + ".sav";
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
    case WM_KEYDOWN:
        g_lastVk = static_cast<unsigned>(msg.w);
        g_window.Key(static_cast<int>(msg.w), (GetKeyState(VK_CONTROL) & 0x8000) != 0);
        break;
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
    g_game->pause.beginDraw();
    g_window.Draw(g_game->pause.painter, GetTickCount());
    g_game->pause.redraw(); // the screen under the window is drawn again next frame
}

struct Handover {
    SaveMode mode;
    std::string name;
    bool done = false;
};

void HandOverNow(void *p)
{
    Handover &h = *static_cast<Handover *>(p);
    // A save: the window drawn into the game's picture first, so that the game's own "overwrite?" box (drawn over
    // the picture as it is) shows over our window, as part of it. The game draws its screen again afterwards.
    options_host::GameFrame f;
    if (h.mode == SaveMode::Save && g_game->frame(&f) && Usable(f)) {
        g_game->pause.beginDraw();
        g_window.Draw(g_game->pause.painter, GetTickCount());
    }
    h.done = g_game->confirm(h.mode, h.name.c_str());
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
    Handover h{g_pending.mode, g_pending.name};
    g_pending = Pending{};
    if (!core::diag::Guarded(g_feature, &HandOverNow, &h)) {
        Reset();
        core_log("save window: an error while handing \"%s\" to the game", h.name.c_str());
        return;
    }
    core_log("save window: %s \"%s\" %s", ModeName(h.mode), h.name.c_str(),
             h.done ? "done by the game" : "not done by the game (the player declined)");
    if (!h.done && h.mode == SaveMode::Save) {
        OpenWith(OpenArgs{SaveMode::Save, h.name, true}); // back to the window, the name as it was
    }
    else if (h.done && h.mode == SaveMode::Save) {
        BackToPause();
    }
    else {
        g_fromPause = false; // a load goes to the city
    }
}

} // namespace core::options::save_host
