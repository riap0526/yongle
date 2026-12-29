// The game's window closed (Alt+F4, the taskbar, the X of a window) while one of the game's message boxes is open.
//
// Both games run a message box in a message loop of its own, and while it is open their window procedure leaves
// WM_CLOSE and WM_DESTROY to Windows: the window is gone, nobody posts WM_QUIT, and the box's loop waits for good in a
// program without a window. The same happens when the game's quit flag is set while a box is open: the box's loop
// posts the WM_CLOSE itself.
//
// Here: a WM_CLOSE that comes while a box is open is held, and the box's loop is ended by a WM_QUIT, which it knows (it
// takes the message and leaves). The box is then answered as if its safe button had been pressed (some callers take
// everything but No as Yes, a file overwritten, for example), and the game's quit flag is set: the game's main loop
// sends WM_CLOSE itself, no box is open any more, and the game ends its usual way.
//
// Without the hook on the box, or after an error here, nothing is held: the game's own way. Nothing here knows a game.
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace core::ui::box_close {

// The game's box: (title, text, buttons), its answer the button's number; buttons and answers as Windows' MessageBox.
using Box_fn = int(__cdecl *)(const char *title, const char *text, int buttons);

struct Game {
    void (*quit)(); // sets the game's quit flag, which makes its main loop send WM_CLOSE
    // Sets the number of buttons the open box has to 0, which our Esc reads (it presses the last one). The game writes it
    // only when it draws a box, so until then it is the last box's: Esc before a question was drawn, after a box with
    // one OK button, pressed the question's first button, Yes.
    void (*noButtons)();
};

// The answer that changes nothing: Cancel where the box has one, No for Yes / No, Abort for Abort / Retry / Ignore, OK
// for a box with one button. buttons: the low four bits, as the games read them.
int SafeAnswer(int buttons);

// The hook on the game's box: runs it (with no buttons until it is drawn), and answers for it when the window was closed meanwhile.
int Run(const Game &game, Box_fn original, const char *title, const char *text, int buttons);

// WM_CLOSE of the game's window, before the game sees it: true when a box is open and the message is held (the caller
// returns 0 for it). A box that is still open kGiveUpMs after the first one is not held on to: the game's own way.
constexpr DWORD kGiveUpMs = 5000;
bool OnClose();

// ---- For the offline test. ----
void ResetForTest();
extern DWORD (*g_clock)(); // GetTickCount

} // namespace core::ui::box_close
