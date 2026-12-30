// The options window in the game (Yongle and Pericles): core/options' window drawn with the game layer's Painter over
// the game's last frame while the game is paused, with its Hotkeys window and the pause menu under it. Nothing here
// knows a game address: the game layer gives its drawing, input origin, sounds and pause menu (the PauseGame), its
// window title, its pages, its Hotkeys page (or none) and the keys nobody may choose, in an OptionsGame (every field
// required).
//
// Input: core::display::SetModalInput has one slot; Attach registers it here for the window, the pause menu and the save
// window (core/options/save_host, which gets every message and the drawing while it is open; the
// pause menu's input goes to core/options/pause_menu while the window is not open).
//
// Failure: input, opening and drawing run under the guard "options window (core/options/options_host)"; when it
// trips the window and the pause menu close, a wait for a key ends, the screen is drawn again and the window stays
// unavailable (the game layer's menus fall back to the game's own dialogs).
//
// The picture under the window: many of the games' screens draw only their own dialog when the screen is drawn again
// (the city behind it is left as it was), so the picture the window was first drawn over is kept and put back when the
// window closes, before the game draws the screen again. It is put back only when the game's picture is still the
// same buffer, size and screen (not after a change of the resolution while the window was open).
//
// Threads: the game thread only (the window procedure, the game loop, screen_present).
#pragma once

#include <vector>

#include "core/lang/strings.h"
#include "core/options/pause_menu.h"
#include "core/options/window.h"

namespace core::options::options_host {

// The game's picture as it draws it: the pixels (16 bits each), the bytes of a row, the size in pixels and the screen
// it shows (the game's screen number).
struct GameFrame {
    unsigned char *pixels = nullptr;
    int pitch = 0, width = 0, height = 0, screen = 0;
};

struct OptionsGame {
    using Pages_fn = std::vector<Page> (*)();
    using Key_fn = bool (*)(unsigned vk, unsigned mods);
    using Frame_fn = bool (*)(GameFrame *out); // false: no picture now (the game makes its surfaces again)

    OptionsGame(const pause_menu::PauseGame &pause, const core::lang::Str &title, Pages_fn pages, Pages_fn keyPages,
                Key_fn reservedKey, const char *const (*emergency)[2], int emergencyCount, bool hideListed,
                Frame_fn frame)
        : pause(pause), title(title), pages(pages), keyPages(keyPages), reservedKey(reservedKey), emergency(emergency),
          emergencyCount(emergencyCount), hideListed(hideListed), frame(frame)
    {
    }

    const pause_menu::PauseGame &pause; // the painter, origin, drawing, redraw, sounds and the pause menu's items
    core::lang::Str title;              // the window's title (e.g. "Yongle options")
    Pages_fn pages;                     // the options window's pages (core/options/setting_rows; rebuilt at each opening)
    Pages_fn keyPages;                  // the Hotkeys window's page, or kNoHotkeys (no Hotkeys button)
    Key_fn reservedKey;                 // a key nobody may choose (the game's own, ours that stay fixed)
    const char *const (*emergency)[2];  // hideListed: the settings ({section, key}) the debug panel keeps all the
    int emergencyCount;                 // same (to change when something goes wrong)
    bool hideListed;                    // the debug panel leaves out what the windows list ("Show all settings")
    Frame_fn frame;                     // the game's picture (the one under the window is kept and put back)
};

// A game with no Hotkeys page yet.
constexpr OptionsGame::Pages_fn kNoHotkeys = nullptr;

// Game layer, once, after its Painter's art is checked: also attaches the pause menu and registers the modal input.
void Attach(const OptionsGame &game);
bool Available(); // attached and not switched off after an error

// Game thread: opens the window at a page and category (0-based; a category by its name: the page's first when none
// has it), or the Hotkeys window alone. false: not available (the caller falls back to the game's own dialog).
bool Open(int page, int category);
bool OpenCategory(int page, const core::lang::Str &category);
bool OpenHotkeys();

// Over the open options window: a window to read, with this title, only an OK button and the page that pages makes (p: to break
// its lines). Closing it shows the options window again. From a Button row's press.
void OpenOver(const core::lang::Str &title, std::vector<Page> (*pages)(Painter &p));

bool IsOpen();       // the window, the pause menu or the save window: the game is paused and draws frames only
bool WindowOpen();   // the window (or the Hotkeys window) itself

// For an automatic run that looks at the windows, in screen_present: each call shows the next part, every category of the
// options window (scrolled through), "keep this setting?", the Hotkeys window (scrolled through), and then closes it; the
// log says what is shown. False: not available.
bool NextForRun();

// For the check of a language (core/options/language_check.h). One job, asked for before each frame in which a window could be
// drawn and neither the options window nor the save window is open. The pause menu may be: a language is changed from there,
// and whoever makes it goes to look at the check without closing the menu. When due says so, run is called (it guards
// itself, and draws nothing) with what the windows are drawn with.
void WhenIdle(bool (*due)(), void (*run)(Painter &painter, const MenuLook &pauseLook));
// In such a run: the options window and the Hotkeys window with their texts and pages, neither open; name: the title.
void EachWindow(void (*use)(void *ctx, Window &w, std::vector<Page> pages, const std::string &name), void *ctx);

// For the pause menu (PauseGame::optionsKey): the options key opens the window over the menu (General).
bool PauseOptionsKey(unsigned vk, unsigned mods);

// Game thread, before the game's frame is presented: draws the window (or the pause menu) over it. caller: the game
// address screen_present returns to (PauseGame::canDraw decides where nothing is drawn).
void OnPresent(unsigned long caller);

} // namespace core::options::options_host
