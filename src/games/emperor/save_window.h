// Our save window in Yongle (core/options/save_host): the File menu's Load / Save / Delete game (also from our pause
// menu and the campaign menu's Load button) open it in place of the game's file dialog; the chosen name goes to the
// game's own dialog code.
#pragma once

#include "core/options/save_window.h"

namespace emperor::save_window {

// After the options window (its painter) and before the game menu. false: the game's own dialog stays.
bool Attach();

// The game's File menu functions are the ones this exe has (their first bytes; the pause menu calls them only then).
bool FileMenuMatches();

// The game's File menu functions, as the menus call them (through our hook when attached).
void MenuLoad();
void MenuSave();
void MenuDelete();

// For the offline test (src/games/emperor/test_restore.cpp): the hand-over to the game's dialog code.
bool ConfirmForTest(core::options::SaveMode mode, const char *name);

// The start of each game loop pass: a chosen name handed to the game.
void OnLoop();

} // namespace emperor::save_window
