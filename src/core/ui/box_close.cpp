#include "core/ui/box_close.h"

#include "core/diag/guard.h"
#include "core/log.h"

namespace core::ui::box_close {
namespace {

core::diag::Feature g_feature{"closing the window while a message box is open (core/ui/box_close)"};

// All on the game thread: its window procedure and its boxes.
int g_open = 0;       // boxes open now (one inside another: the window procedure can open one)
bool g_held = false;  // the innermost one's WM_CLOSE is held
DWORD g_heldSince = 0;

DWORD Now()
{
    return GetTickCount();
}

struct EndCall {
    const Game *game;
};

void EndBody(void *p)
{
    // The WM_QUIT is still there when the box was answered in the same moment: the main loop would end at once on it,
    // with the window still open.
    MSG m;
    PeekMessageA(&m, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE);
    static_cast<EndCall *>(p)->game->quit();
}

} // namespace

DWORD (*g_clock)() = &Now;

int SafeAnswer(int buttons)
{
    switch (buttons & 0xf) {
    case MB_OKCANCEL:
    case MB_YESNOCANCEL:
    case MB_RETRYCANCEL:
        return IDCANCEL;
    case MB_ABORTRETRYIGNORE:
        return IDABORT;
    case MB_YESNO:
        return IDNO;
    default:
        return IDOK; // the games draw one OK button
    }
}

int Run(const Game &game, Box_fn original, const char *title, const char *text, int buttons)
{
    game.noButtons();
    if (!core::diag::Enabled(g_feature)) {
        return original(title, text, buttons);
    }
    const int openBefore = g_open;
    const bool heldBefore = g_held;
    const DWORD sinceBefore = g_heldSince;
    g_open = openBefore + 1;
    g_held = false;
    const int answer = original(title, text, buttons);
    const bool held = g_held;
    g_open = openBefore;
    g_held = heldBefore;
    g_heldSince = sinceBefore;
    if (!held) {
        return answer;
    }
    const int safe = SafeAnswer(buttons);
    EndCall c{&game};
    const bool ok = core::diag::Guarded(g_feature, &EndBody, &c);
    core_log("close: the message box is left with answer %d (it gave %d)%s", safe, answer,
             ok ? "; the game ends its usual way" : "; the quit flag could not be set");
    return safe;
}

bool OnClose()
{
    if (g_open == 0 || !core::diag::Enabled(g_feature)) {
        return false;
    }
    const DWORD now = g_clock();
    if (!g_held) {
        g_held = true;
        g_heldSince = now;
        core_log("close: the window is closed while a message box is open: the box is left first");
    }
    else if (now - g_heldSince >= kGiveUpMs) {
        core_log("close: the message box is still open after %lu ms: the close goes to the game",
                 static_cast<unsigned long>(now - g_heldSince));
        return false;
    }
    PostQuitMessage(0); // ends the box's loop, also one that waits because the game is not in front
    return true;
}

void ResetForTest()
{
    g_open = 0;
    g_held = false;
    g_heldSince = 0;
    g_feature.off = false;
    g_clock = &Now;
}

} // namespace core::ui::box_close
