// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...3c0e):
// - modal_dialog_run 0x5bfe60 (__cdecl(title, text, buttons), plain ret): game_screen is 0x54 while its own message
//   loop runs. The loop ends when a button was pressed or when GetMessage returns 0 (0x5bfead..0x5bfeb5, answer -1 or 0; it sets the quit flag itself, 0x5bff2d).
//   With the quit flag at 1 it posts WM_CLOSE itself (0x5bff00..0x5bff1c).
// - game_wndproc on screen 0x54 passes everything but a list of messages to DefWindowProc (0x476721..0x476783);
//   WM_CLOSE and WM_DESTROY (whose own case, 0x476955, calls PostQuitMessage) are not in the list.
// - Callers that take every answer but 7 (No) as Yes: 0x401b4b (a file overwritten), 0x4362c5.
// - The main loop sends WM_CLOSE when the quit flag 0x10c7205 is 1 (0x475a58..0x475a76).
#include "games/emperor/box_close.h"

#include "core/display/virtual_display.h"
#include "core/log.h"
#include "core/ui/box_close.h"
#include "games/emperor/site.h"

namespace emperor::box_close {
namespace {

const Site kBox{"modal_dialog_run", 0x5bfe60, {0x83, 0xec, 0x20, 0x53, 0x33, 0xc0, 0xa0, 0x45}};
core::ui::box_close::Box_fn o_Box = nullptr;
const Var<char> kQuit{0x10c7205}; // game_quit
const Var<int> kButtons{0x13f8098}; // modal_dialog_buttons: written by the box's drawing

const core::ui::box_close::Game kGame{[] { *kQuit = 1; }, [] { *kButtons = 0; }};

int __cdecl Box_detour(const char *title, const char *text, int buttons)
{
    return core::ui::box_close::Run(kGame, Original(o_Box, kBox), title, text, buttons);
}

} // namespace

bool Attach()
{
    if (!Matches(kBox) || !Install(kBox, &Box_detour, o_Box)) {
        core_log("close: %s at 0x%lx does not match or could not be hooked: closing the window while a message box is "
                 "open leaves the program running, as in the original game", kBox.name,
                 static_cast<unsigned long>(kBox.address));
        return false;
    }
    core::display::SetCloseHandler(&core::ui::box_close::OnClose);
    return true;
}

} // namespace emperor::box_close
