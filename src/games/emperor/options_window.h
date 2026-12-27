// The options window in the game: core/options' window drawn with the
// game's own drawing functions and art, over the game's last frame, while the game is paused.
#pragma once

#include "core/options/options_host.h"
#include "core/options/pause_menu.h"
#include "core/options/window.h"

#include <vector>

namespace emperor::options_window {

bool Attach();   // after resolution's hooks (image_draw); false: not available (the game's own options stay)
bool IsOpen();   // game thread: the game is paused and draws frames only (games/emperor/emperor.cpp)
bool Available(); // attached and not switched off after an error
// Game thread: opens the window at a page and category (0-based). false: not available (the caller falls back to
// the game's own dialog).
bool Open(int page, int category);
bool OpenHotkeys(); // the Hotkeys window alone (the game's Options menu); false: not available
// The pause menu: Continue, Replay map, Load / Save / Delete game, Options, Exit to
// main menu, Exit game; the game is paused while it is open. false: not available.
bool OpenPause();
// Another language: the pause menu's texts again, open or not.
void TextsChanged();
// At the category of that name (its first when none has it).
bool OpenCategory(int page, const core::lang::Str &category);
// The pages and categories the menus open (BuildPages' order).
constexpr int kPageGeneral = 0, kPageVideo = 1, kPageAudio = 2;
// Game thread, before the game's frame is presented: draws the window over it. caller: the game address screen_present
// returns to (nothing is drawn on the WM_PAINT frames of a display change).
void OnPresent(unsigned long caller);

// The window's painter for drawing at screen places: the game's clip reset to the screen, the origin at 0, 0. Only
// when attached (HasPainter). Game thread.
bool HasPainter();
core::options::Painter *OnScreen();

// For the save window (games/emperor/save_window): the pause menu's game (painter, origin, drawing, sounds) and the
// game's picture. Only when attached (HasPainter).
const core::options::pause_menu::PauseGame &PauseGame();
bool Frame(core::options::options_host::GameFrame *out);

// For the offline test (src/games/emperor/test_restore.cpp): the Hotkeys window's page as it would be built now.
std::vector<core::options::Page> PagesForTest();
std::vector<core::options::Page> KeyPagesForTest();

} // namespace emperor::options_window
