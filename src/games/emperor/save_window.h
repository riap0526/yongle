// Our save window in Yongle (core/options/save_host): the File menu's Load / Save / Delete game (also from our pause
// menu and the campaign menu's Load button) open it in place of the game's file dialog; the chosen name goes to the
// game's own dialog code.
#pragma once

#include "core/options/save_host.h"
#include "core/options/save_window.h"

#include <string>

namespace emperor::save_window {

// After the options window (its painter) and before the game menu. false: the game's own dialog stays.
bool Attach();

// The game's File menu functions are the ones this exe has (their first bytes; the pause menu calls them only then).
bool FileMenuMatches();

// The game's File menu functions, as the menus call them (through our hook when attached).
void MenuLoad();
void MenuSave();
void MenuDelete();

// For the offline test (src/games/emperor/test_restore.cpp): what the core's window is given (made at the first call,
// as Attach does), and the hand-over to the game's dialog code.
const core::options::save_host::SaveGame &GameForTest();
bool ConfirmForTest(core::options::SaveMode mode, const char *name);
bool RefusedForTest(std::string *why); // what the save window asks after it
void SetBoxForTest(bool box);          // as Attach found the game's box with OK
void ResumeForTest();                  // the hook of the campaign menu's "Resume Campaign" button

// The start of each game loop pass: a chosen name handed to the game; a save of the command line that was refused
// brings the reason in the game's box, then the main menu; a mission that did not start, because the city of an earlier
// one could not be read, the reason at the campaign menu.
void OnLoop();

} // namespace emperor::save_window
