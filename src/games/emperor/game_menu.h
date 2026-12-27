// Esc and the pause menu (0.2.0): Esc closes any window as a right click
// does; on the city screen with no window it opens our pause menu (games/emperor/options_window); the game's
// confirmation boxes take Esc as their last button (No / Cancel). The File menu's Replay map, Exit to main menu and
// Exit game, and the pause menu's items, go through here. The hook of input_update_mouse also gives the China map its
// right click back to the city (core/ui/map_right_click).
//
// Threads: the game thread (the window procedure and the game loop).
#pragma once

#include <windows.h>

#include "core/options/replay.h"

namespace emperor::game_menu {

bool Attach();    // after options_window, before options_entry (its File menu asks Available)
bool Available(); // the confirmations and the game's functions are there (bytes checked)

// The game's own box (modal_dialog_run) with one OK button, laid out as our confirmations; whatever the state of Esc
// and the pause menu above (games/emperor/mp_entry). OkBoxMatches: the box's and the measuring functions' bytes are
// the expected ones. OkBox returns when OK (or Esc) is pressed. The game draws the text on one line, however wide; with
// AttachLines each '\n' starts another line, without it only what stands before the first is shown.
bool OkBoxMatches();
bool AttachLines();
void OkBox(const char *title, const char *text);
// The same for a sentence with a file's name in it, cut when the screen is too narrow for it. False: not available.
bool ShowMessage(const char *title, const core::options::NamedText &text);
// What Replay map asks before its question (games/emperor/replay); nullptr: nothing, the game's own way.
void SetReplayCheck(core::options::replay::ReplayGame::Check_fn check);
void SetLinesForTest(bool on);
// What the box's calls run: to draw it (0x5bfe2d), in that its panel (0x5bfac4) and its text (0x5bfc4f).
int __cdecl BoxDraw(const char *title, const char *text, int buttons);
void __cdecl BoxPanel(int x, int y, int columns, int rows, int offsetX, int offsetY);
void __cdecl BoxText(const char *text, int x, int y, int width, int font, int color, int flag);

// The game's own question before saving over a file ("File Exists", its texts and its box; game thread, outside the
// input pass: the box runs a loop of its own). True only for Yes. AskSaveOverMatches: the box's bytes are the expected
// ones (whatever the state of the above).
bool AskSaveOverMatches();
bool AskSaveOver();

// The keys translator's Esc (a WM_KEYDOWN of VK_ESCAPE): true when handled here (the game does not get it).
bool Escape(LPARAM lparam);

// The game loop, before each pass while nothing of ours pauses it: a pending pause menu item. true: one was carried
// out (the caller checks whether the pause menu is open again).
bool OnLoop();

enum class Item { Replay, Load, Save, Delete, MainMenu, Exit };
// From the pause menu, which has closed: carried out at the next OnLoop; a confirmation answered No (or Esc) opens
// the pause menu again.
void Request(Item item);

// The File menu's items (called by the game's drop-down, in the game's input pass).
void __cdecl MenuReplay();
void __cdecl MenuMainMenu();
void __cdecl MenuExit();

// Offline tests only (src/games/emperor/test_restore.cpp): Esc and the China map's right click without the byte checks
// and the hook (the fakes are thunks at the game's addresses), and input_update_mouse's detour.
void AttachMouseForTest();
void InputMouseForTest();

} // namespace emperor::game_menu
