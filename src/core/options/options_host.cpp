#include "core/options/options_host.h"

#include "core/diag/guard.h"
#include "core/display/virtual_display.h"
#include "core/input/keys.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/options/menu_text.h"
#include "core/options/save_host.h"
#include "core/options/setting_rows.h"
#include "core/settings/settings.h"
#include "core/ui/hotkey.h"
#include "core/ui/settings_view.h"

#include <windows.h>

#include <cstring>
#include <string>
#include <vector>

namespace core::options::options_host {
namespace {

namespace pm = core::options::pause_menu;
namespace mt = core::options::menu_text;
namespace cs = core::settings;
namespace sr = core::options::setting_rows;
using core::lang::Tr;

const OptionsGame *g_game = nullptr;
Window g_window; // the options window
Window g_keys;   // the Hotkeys window, over it or alone (from the game's Options menu)
Window g_reading; // a window to read, over the options window (OpenOver)
bool g_open = false;     // either is open
bool g_keysOpen = false; // the Hotkeys window is the one shown
bool g_keysOnly = false; // ... opened alone: closing it closes everything
bool g_readingOpen = false; // g_reading is the one shown
bool g_waiting = false;  // a Key row waits for a key (core/ui SetOtherCapture)
core::diag::Feature g_feature{"options window (core/options/options_host)"};
bool (*g_idleDue)() = nullptr; // WhenIdle
void (*g_idleRun)(Painter &painter, const MenuLook &pauseLook) = nullptr;

// The picture under the window, kept at its first drawing (the header says why).
struct Under {
    GameFrame frame;                 // the picture it was taken from
    std::vector<unsigned char> rows; // width * 2 bytes per row, top to bottom
    bool kept = false;
};
Under g_under;
bool g_takeUnder = false; // the next drawing keeps the picture first

void DropUnder()
{
    g_under.kept = false;
    std::vector<unsigned char>().swap(g_under.rows); // a whole screen: not held while the window is closed
}

bool UsableFrame(const GameFrame &f)
{
    return f.pixels != nullptr && f.width > 0 && f.height > 0 && f.pitch >= f.width * 2;
}

bool SameFrame(const GameFrame &a, const GameFrame &b)
{
    return a.pixels == b.pixels && a.pitch == b.pitch && a.width == b.width && a.height == b.height &&
           a.screen == b.screen;
}

void TakeUnder()
{
    g_takeUnder = false;
    DropUnder();
    GameFrame f;
    if (!g_game->frame(&f) || !UsableFrame(f)) {
        core_log("options window: the picture under it is not kept (no usable picture)");
        return;
    }
    const size_t row = static_cast<size_t>(f.width) * 2;
    g_under.rows.resize(row * static_cast<size_t>(f.height));
    for (int y = 0; y < f.height; ++y) {
        std::memcpy(&g_under.rows[row * y], f.pixels + static_cast<size_t>(f.pitch) * y, row);
    }
    g_under.frame = f;
    g_under.kept = true;
    core_log("options window: the picture under it kept (%d x %d, screen 0x%02x)", f.width, f.height, f.screen);
}

// Before the game draws its screen again: what it does not draw again (the city behind a dialog) is as it was.
void PutUnderBack()
{
    if (!g_under.kept) {
        return;
    }
    GameFrame f;
    const bool same = g_game->frame(&f) && UsableFrame(f) && SameFrame(f, g_under.frame);
    if (same) {
        const size_t row = static_cast<size_t>(f.width) * 2;
        for (int y = 0; y < f.height; ++y) {
            std::memcpy(f.pixels + static_cast<size_t>(f.pitch) * y, &g_under.rows[row * y], row);
        }
        core_log("options window: the picture under it put back (screen 0x%02x)", f.screen);
    }
    else {
        const GameFrame &k = g_under.frame;
        core_log("options window: the picture under it is not put back: the game's picture changed (%d x %d, screen "
                 "0x%02x before; %d x %d, screen 0x%02x now)",
                 k.width, k.height, k.screen, f.width, f.height, f.screen);
    }
    DropUnder();
}

Window &Front()
{
    return g_readingOpen ? g_reading : g_keysOpen ? g_keys : g_window;
}

void SetWaiting(bool waiting, unsigned endedVk)
{
    if (waiting != g_waiting) {
        g_waiting = waiting;
        core::ui::SetOtherCapture(waiting, waiting ? 0 : endedVk);
        if (waiting) {
            core_log("options window: waiting for a key (our keys and the game's do nothing meanwhile)");
        }
        else {
            core_log("options window: the wait for a key ended (key 0x%x)", endedVk);
        }
    }
}

// Everything closed after an error: the window, a wait for a key (our keys work again), the pause menu under it.
void Reset()
{
    g_open = g_keysOpen = g_keysOnly = g_readingOpen = false;
    SetWaiting(false, 0);
    g_takeUnder = false;
    DropUnder(); // after an error nothing is put back: the game draws its screen again as it does
}

void Close(const char *why)
{
    if (!g_open) {
        return;
    }
    g_open = g_keysOpen = g_keysOnly = g_readingOpen = false;
    SetWaiting(false, 0);
    g_takeUnder = false;
    PutUnderBack();
    g_game->pause.redraw(); // the screen under the window is drawn again
    core_log("options window: closed (%s)", why);
}

void CloseKeys(const char *why)
{
    SetWaiting(false, g_keys.EndedWaitVk());
    if (g_keysOnly) {
        Close(why);
        return;
    }
    g_keysOpen = false;
    core_log("options window: Hotkeys closed (%s)", why);
}

// The front window wants to close: the one behind it is there again, or everything is closed.
void CloseFront(const char *why)
{
    if (g_readingOpen) {
        g_readingOpen = false;
        core_log("options window: the window over it closed (%s)", why);
    }
    else if (g_keysOpen) {
        CloseKeys(why);
    }
    else {
        Close(why);
    }
}

void Kept()
{
    cs::RequestSave(); // the setting that laid the screen out again is kept: now it goes into the file
    cs::RunPending();
    core_log("options window: the new setting kept");
}

void Prepare(Window &w, bool keys)
{
    Look look;
    look.title = Tr(g_game->title);
    look.hotkeysButton = g_game->keyPages != kNoHotkeys;
    if (keys) {
        look.title = Tr(mt::kHotkeysTitle);
        look.hotkeysButton = look.applyButton = false;
        look.plainHeaders = true; // Augustus's hotkey list: the section titles in gold at the left
        look.columnsAbove = true; // ... and "Hotkey" / "Alternative" above the list
    }
    w.SetLook(look);
    Texts t;
    t.pressKey = Tr(mt::kPressKey);
    t.notChanged = Tr(mt::kKeyNotChanged);
    t.notUsable = Tr(mt::kKeyNotUsable);
    t.inUse = Tr(mt::kKeyInUse);
    t.reserved = Tr(mt::kKeyReserved);
    t.clearHint = Tr(mt::kKeyClearHint);
    t.keyTip = Tr(mt::kKeyTip);
    t.keepTitle = Tr(mt::kKeepTitle);
    t.keepCountdown = Tr(mt::kKeepCountdown);
    t.keep = Tr(mt::kKeep);
    t.revert = Tr(mt::kRevert);
    t.defaults = Tr(mt::kButtonDefaults);
    t.cancel = Tr(mt::kButtonCancel);
    t.ok = Tr(mt::kButtonOk);
    t.apply = Tr(mt::kButtonApply);
    t.hotkeys = Tr(mt::kButtonHotkeys);
    t.automatic = Tr(mt::kAuto);
    w.SetTexts(t);
    // The game's keys are in the Hotkeys window's list: a key in use says which action has it (no game key note).
    w.SetReservedKey(g_game->reservedKey);
    w.SetOnKept(&Kept);
    w.SetOnApplied(&cs::SaveWaiting);
    w.SetRestartTip(Tr(mt::kRestartTip));
}

void OpenKeys(bool alone)
{
    Prepare(g_keys, true);
    if (alone) {
        sr::Clear(); // over the options window its rows still read and write their settings: theirs stay
    }
    g_keys.SetPages(g_game->keyPages());
    g_keys.Open(0, 0);
    g_keysOpen = true;
    g_keysOnly = alone;
    core_log("options window: Hotkeys opened%s", alone ? " (from the Options menu)" : "");
}

struct Where {
    int page, category;
    bool keys;        // the Hotkeys window alone
    const char *key; // the category by its name's key (nullptr: by number)
};

void OpenNow(void *p)
{
    const Where &w = *static_cast<const Where *>(p);
    DropUnder();
    g_takeUnder = true; // the picture as it is before the window's first drawing
    if (w.keys) {
        OpenKeys(true);
        g_open = true;
        return;
    }
    Prepare(g_window, false);
    sr::Clear();
    g_window.SetPages(g_game->pages());
    int category = w.category;
    if (w.key && w.page >= 0 && w.page < static_cast<int>(g_window.PageCount())) {
        const auto &cats = g_window.Categories(w.page);
        for (size_t k = 0; k < cats.size(); ++k) {
            if (cats[k].key == w.key) {
                category = static_cast<int>(k);
            }
        }
    }
    g_window.Open(w.page, category);
    g_open = true;
    g_keysOpen = g_keysOnly = false;
    core_log("options window: opened (page %d, category %d)", w.page, w.category);
}

bool g_attached = false;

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
    Window &w = Front();
    Action a = Action::None;
    switch (msg.m) {
    case WM_MOUSEMOVE: w.MouseMove(x, y); break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        g_game->pause.click(); // as the game: a click sound at every press, even on the panel
        a = w.MouseDown(x, y, GetTickCount());
        break;
    case WM_LBUTTONUP: a = w.MouseUp(x, y); break;
    case WM_RBUTTONUP: // the game closes its dialogs with a right click (not while a key is awaited); on a key box it
                       // removes that key
        if (w.RightClick(x, y)) {
            g_game->pause.click();
            break;
        }
        if (!w.WaitingForKey()) {
            w.Closing();
            w.Cancel();
            a = Action::Close;
        }
        break;
    case WM_MOUSEWHEEL: w.Wheel(GET_WHEEL_DELTA_WPARAM(msg.w) / WHEEL_DELTA); break;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: { // Alt combinations and F10 come as system keys
        auto held = [](int vk) { return (GetKeyState(vk) & 0x8000) != 0; };
        const unsigned mods = (held(VK_CONTROL) ? core::ui::kModCtrl : 0u) |
                              (held(VK_SHIFT) ? core::ui::kModShift : 0u) | (held(VK_MENU) ? core::ui::kModAlt : 0u);
        if (!w.WaitingForKey() && !w.Confirming() &&
            core::input::keys::IsOptionsKey(static_cast<unsigned>(msg.w), mods)) {
            a = w.Key(VK_ESCAPE, 0); // the key that opened the window closes it (as Esc: nothing kept)
        }
        else {
            a = w.Key(static_cast<int>(msg.w), mods);
        }
        break;
    }
    default: break;
    }
    SetWaiting(w.WaitingForKey(), w.EndedWaitVk());
    if (a == Action::Close) {
        CloseFront("OK or Cancel");
    }
    else if (a == Action::OpenHotkeys && g_game->keyPages != kNoHotkeys) {
        OpenKeys(false);
    }
}

// The options window, the pause menu under it or the save window (their input comes through here: one ModalInput
// slot). The save window opens from the pause menu's items only after the menu closed, so it is never under either.
bool Active()
{
    return g_open || pm::Active() || save_host::IsOpen();
}

void OnMessage(UINT m, WPARAM w, LPARAM l, int x, int y)
{
    if (save_host::IsOpen()) {
        save_host::HandleMessage(m, w, l, x, y); // it guards itself
        return;
    }
    if (!g_open) {
        pm::HandleMessage(m, w, l, x, y); // the pause menu alone (it guards itself)
        return;
    }
    Message msg{m, w, x, y};
    if (!core::diag::Guarded(g_feature, &HandleNow, &msg)) {
        Reset();
        pm::Close("an error in the options window");
        g_game->pause.redraw();
        core_log("options window: closed after an error; the game's own options stay");
    }
}

// The save window has the only box for typed text.
const core::input::ime::Box kText{&save_host::TextWanted, &save_host::Composing, &save_host::Typed, &save_host::ClickFinishes,
                                  &save_host::TextPlace};
const core::display::ModalInput kInput{&Active, &OnMessage, &kText};

void DrawNow(void *)
{
    if (g_takeUnder) {
        TakeUnder();
    }
    g_game->pause.beginDraw(); // the game's clip reset and the painter's origin
    Window &w = Front();
    w.Tick(GetTickCount());
    if (w.TakeCloseRequest()) { // OK, then "keep this setting?" answered or timed out
        CloseFront("OK");
        return;
    }
    Front().Draw(g_game->pause.painter); // the Hotkeys window covers the options window (the same size)
    g_game->pause.redraw(); // the next frame draws the screen under the window again (tooltips, the button under
                            // the mouse)
}

bool OpenAt(const Where &w, const char *failure)
{
    if (!Available()) {
        if (g_attached) { // switched off after an error (the pause menu's Options, a menu item, the key)
            core_log("options window: not available after an error; nothing opens");
        }
        return false;
    }
    if (g_open) {
        return true;
    }
    Where copy = w;
    if (!core::diag::Guarded(g_feature, &OpenNow, &copy)) {
        Reset();
        core_log("options window: %s", failure);
        return false;
    }
    return true;
}

// The debug panel leaves out what the windows list, except the settings to change there when something goes wrong.
void HideListed(const OptionsGame &game)
{
    sr::SetDry(true);
    game.pages();
    if (game.keyPages != kNoHotkeys) {
        game.keyPages();
    }
    sr::SetDry(false);
    sr::Clear();
    std::vector<int> hide;
    for (int i : sr::Listed()) {
        bool keep = false;
        for (int k = 0; k < game.emergencyCount; ++k) {
            keep = keep || i == cs::Find(game.emergency[k][0], game.emergency[k][1]);
        }
        if (!keep) {
            hide.push_back(i);
        }
    }
    core::ui::SetListedElsewhere(hide.data(), static_cast<int>(hide.size()));
    core_log("options window: the debug panel leaves out %d setting(s) listed here (\"Show all settings\" shows them)",
             static_cast<int>(hide.size()));
}

} // namespace

void Attach(const OptionsGame &game)
{
    g_game = &game;
    core::display::SetModalInput(&kInput); // the pause menu's input too (one slot)
    g_attached = true;
    pm::Attach(game.pause);
    core_log("options window: available (%s)", game.pause.logName);
    if (game.hideListed) {
        HideListed(game);
    }
    else {
        core_log("options window: the debug panel lists every setting (the game layer keeps them there for now)");
    }
}

bool Available()
{
    return g_attached && core::diag::Enabled(g_feature);
}

bool Open(int page, int category)
{
    return OpenAt(Where{page, category, false, nullptr}, "not available after an error (the game's own options stay)");
}

bool OpenCategory(int page, const core::lang::Str &category)
{
    return OpenAt(Where{page, 0, false, category.key}, "not available after an error (the game's own options stay)");
}

bool OpenHotkeys()
{
    if (g_game && g_game->keyPages == kNoHotkeys) {
        return false;
    }
    return OpenAt(Where{0, 0, true, nullptr}, "not available after an error");
}

void OpenOver(const core::lang::Str &title, std::vector<Page> (*pages)(Painter &p))
{
    if (!g_open || g_keysOpen) {
        return;
    }
    Prepare(g_reading, false);
    Look look;
    look.title = Tr(title);
    look.okOnly = look.plainHeaders = true;
    look.hotkeysButton = look.applyButton = false;
    g_reading.SetLook(look);
    g_reading.SetPages(pages(g_game->pause.painter));
    g_reading.Open(0, 0);
    g_readingOpen = true;
    core_log("options window: \"%s\" opened over it", title.english);
}

bool IsOpen()
{
    return g_open || pm::IsOpen() || save_host::IsOpen();
}

bool WindowOpen()
{
    return g_open;
}

namespace {

// False: nothing more to scroll in the front window.
bool ScrollForRun(Window &w)
{
    constexpr int kRows = 5; // fewer than are seen at once: no row is passed over
    if (w.FirstRow() >= w.MaxFirstRow()) {
        return false;
    }
    w.Wheel(-kRows);
    core_log("options window: automatic run: the rows from %d", w.FirstRow());
    return true;
}

// The button of the options window's row with this id, when it opens a window to read.
bool PressForRun(const char *id)
{
    for (int page = 0; page < static_cast<int>(g_window.PageCount()); ++page) {
        for (const Category &c : g_window.Categories(page)) {
            for (const Row &r : c.rows) {
                if (r.id == id && r.press) {
                    r.press();
                    return g_readingOpen;
                }
            }
        }
    }
    return false;
}

void NextNow(void *)
{
    if (g_open && ScrollForRun(Front())) {
        return;
    }
    if (g_keysOpen) {
        Close("automatic run: all shown");
        return;
    }
    if (g_open && (g_readingOpen || g_window.Confirming())) {
        g_window.Closing();
        if (!g_readingOpen && PressForRun("credits")) {
            return;
        }
        Close("automatic run");
        OpenHotkeys();
        return;
    }
    int page = 0, category = 0;
    if (g_open) {
        page = g_window.PageIndex();
        category = g_window.CategoryIndex() + 1;
        if (category >= static_cast<int>(g_window.Categories(page).size())) {
            ++page;
            category = 0;
        }
        if (page >= static_cast<int>(g_window.PageCount())) {
            g_window.AskForRun(GetTickCount());
            core_log("options window: automatic run: \"keep this setting?\"");
            return;
        }
        Close("automatic run");
    }
    Open(page, category);
}

} // namespace

bool NextForRun()
{
    return Available() && core::diag::Guarded(g_feature, &NextNow, nullptr);
}

void WhenIdle(bool (*due)(), void (*run)(Painter &painter, const MenuLook &pauseLook))
{
    g_idleDue = due;
    g_idleRun = run;
}

void EachWindow(void (*use)(void *ctx, Window &w, std::vector<Page> pages, const std::string &name), void *ctx)
{
    for (const bool keys : {false, true}) {
        const auto pages = keys ? g_game->keyPages : g_game->pages;
        if (keys && pages == kNoHotkeys) {
            continue;
        }
        Window w;
        Prepare(w, keys);
        use(ctx, w, pages(), Tr(keys ? mt::kHotkeysTitle : g_game->title));
    }
    sr::Clear(); // the rows of these pages: a window makes its own when it opens
}

bool PauseOptionsKey(unsigned vk, unsigned mods)
{
    if (!core::input::keys::IsOptionsKey(vk, mods)) {
        return false;
    }
    Open(0, 0); // over the pause menu; closing it shows the pause menu again
    return true;
}

void OnPresent(unsigned long caller)
{
    if (save_host::IsOpen()) {
        save_host::OnPresent(caller);
        return;
    }
    if (!g_open) {
        if (g_idleDue && Available() && !pm::IsOpen() && g_idleDue() && g_game->pause.canDraw(caller)) {
            g_idleRun(g_game->pause.painter, g_game->pause.look);
        }
        pm::OnPresent(caller); // the pause menu alone
        return;
    }
    if (!g_game->pause.canDraw(caller)) {
        return;
    }
    if (!core::diag::Guarded(g_feature, &DrawNow, nullptr)) {
        Reset();
        pm::Close("an error in the options window");
        g_game->pause.redraw();
        core_log("options window: closed after an error while drawing; the game's own options stay");
    }
}

} // namespace core::options::options_host
