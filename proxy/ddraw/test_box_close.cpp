// Offline test of core/ui/box_close (no game, no DLL): a hidden window whose procedure, message box loop and main loop
// are written as the games' (Zeus game_wndproc 0x5c4a90, modal_dialog_run 0x5a0980, game_main 0x5c3bc7; Emperor 0x4766c0,
// 0x5bfe60, 0x475986), closed in every way. A loop that would wait for good is seen by a time limit on its wait.
//
//     test_box_close
//
// The original's behaviour is run too (nothing held): the program has to stay, or the test proves nothing.
#include "core/ui/box_close.h"

#include <cstdio>

namespace {

namespace bc = core::ui::box_close;

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("  %-96s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

constexpr DWORD kStuckMs = 300;         // a wait this long without a message: the program would stay

struct State {
    HWND hwnd = nullptr;      // the game's window variable, 0 after WM_DESTROY's own case
    char screen = 1;          // 0x54 while a box is open
    char quit = 0;            // the quit flag
    int active = 1;           // app_active
    bool hold = true;         // our handler asked for WM_CLOSE
    bool stuck = false;       // a loop waited for good
    bool emperor = false;     // the box's loop sets the quit flag when it took WM_QUIT
    bool answerInStep = false; // the box's step takes a sent WM_CLOSE and is answered Yes in the same step
    int boxFrames = 0, answers = 0, lastAnswer = 99, destroyed = 0, normalQuit = 0;
    int nextBoxes = 0;        // boxes the game opens one after another
    int buttons = 4;
    int closeAt = 0;          // the box frame that posts WM_CLOSE (0: none; -1: closed while it waits, not in front)
    int closes = 1;           // how many at once
    bool sent = false;        // SendMessage instead of PostMessage
    bool quitFlagInBox = false; // the quit flag set while the box is open (the game's own request)
    bool useHook = true;
} s;

HWND g_window = nullptr;

LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_CLOSE && s.hold && bc::OnClose()) {
        return 0;
    }
    if (s.screen == 0x54 && m != WM_ACTIVATEAPP && m != WM_PAINT) {
        return DefWindowProcA(h, m, w, l); // the game's list of messages, WM_CLOSE and WM_DESTROY not among them
    }
    if (m == WM_CLOSE) {
        s.quit = 3;
    }
    if (m == WM_DESTROY) {
        s.hwnd = nullptr;
        ++s.normalQuit;
        PostQuitMessage(0);
    }
    return DefWindowProcA(h, m, w, l);
}

LRESULT CALLBACK CountingProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_DESTROY) {
        ++s.destroyed;
    }
    return Proc(h, m, w, l);
}

// WaitMessage, but a wait that would not end is seen.
bool Wait()
{
    if (MsgWaitForMultipleObjectsEx(0, nullptr, kStuckMs, QS_ALLINPUT, 0) == WAIT_TIMEOUT) {
        s.stuck = true;
        return false;
    }
    return true;
}

void CloseNow()
{
    for (int i = 0; i < s.closes; ++i) {
        s.sent ? SendMessageA(g_window, WM_CLOSE, 0, 0) : PostMessageA(g_window, WM_CLOSE, 0, 0);
    }
}

int BoxStep()
{
    ++s.boxFrames;
    if (s.closeAt && s.boxFrames == s.closeAt) {
        if (s.quitFlagInBox) {
            s.quit = 1;
        }
        else {
            CloseNow();
        }
        if (s.answerInStep) {
            return 6;
        }
    }
    return -1;
}

int __cdecl GameBox(const char *, const char *, int)
{
    const char was = s.screen;
    s.screen = 0x54;
    if (s.closeAt == -1) {
        s.active = 0;
    }
    int answer = 0;
    bool done = false;
    while (!done && !s.stuck) {
        MSG m;
        if (PeekMessageA(&m, nullptr, 0, 0, PM_NOREMOVE)) {
            if (!GetMessageA(&m, nullptr, 0, 0)) {
                if (s.emperor) {
                    s.quit = 1;
                }
                break;
            }
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
        else if (s.active) {
            answer = BoxStep();
            done = answer != -1;
            if (!done && s.boxFrames > 2000) {
                s.stuck = true; // the box stays open: nobody closed it
            }
        }
        else if (s.closeAt == -1) { // not in front: the close comes while the loop waits
            s.closeAt = 0;
            CloseNow();
        }
        else {
            Wait();
        }
        if (s.quit == 1) {
            PostMessageA(s.hwnd, WM_CLOSE, 0, 0);
            s.quit = 0;
        }
        if (s.hwnd && !IsWindow(s.hwnd)) {
            s.active = 0; // Windows' WM_ACTIVATEAPP of a window that is gone
        }
    }
    s.screen = was;
    return answer;
}

int g_buttons = 1; // the game's number of the open box's buttons, written when it draws one

const bc::Game kGame{[] { s.quit = 1; }, [] { g_buttons = 0; }};

int OpenBox()
{
    const int r = s.useHook ? bc::Run(kGame, &GameBox, "t", "x", s.buttons) : GameBox("t", "x", s.buttons);
    ++s.answers;
    s.lastAnswer = r;
    return r;
}

// The games' main loop: true when it ended by GetMessage's 0, as it does after the game's own exit.
bool MainLoop()
{
    for (;;) {
        MSG m;
        if (PeekMessageA(&m, nullptr, 0, 0, PM_NOREMOVE)) {
            if (!GetMessageA(&m, nullptr, 0, 0)) {
                return true;
            }
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
        else if (s.active) {
            if (s.nextBoxes > 0) {
                const int n = s.nextBoxes;
                s.nextBoxes = 0;
                for (int i = 0; i < n; ++i) {
                    OpenBox();
                }
            }
            else if (!Wait()) {
                return false;
            }
        }
        else if (!Wait()) {
            return false;
        }
        if (s.quit == 1) {
            PostMessageA(s.hwnd, WM_CLOSE, 0, 0);
            s.quit = 0;
        }
        if (s.stuck) {
            return false;
        }
    }
}

// Runs the "game" with the settings in s until it ends or is seen to stay.
bool RunGame()
{
    bc::ResetForTest();
    g_window = CreateWindowExA(0, "BoxCloseTest", "", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
    s.hwnd = g_window;
    const bool ended = MainLoop();
    if (IsWindow(g_window)) {
        DestroyWindow(g_window);
    }
    MSG m; // nothing of this run is left for the next one
    while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) {
    }
    return ended;
}

bool NormalEnd(int boxes = 1)
{
    return s.normalQuit == 1 && s.destroyed == 1 && s.quit == 3 && s.answers == boxes && s.screen == 1;
}

State Box(int closeAt)
{
    State n;
    n.nextBoxes = 1;
    n.closeAt = closeAt;
    return n;
}

DWORD g_now = 0;
DWORD FakeClock() { return g_now; }

} // namespace

int main()
{
    WNDCLASSA wc{};
    wc.lpfnWndProc = CountingProc;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "BoxCloseTest";
    RegisterClassA(&wc);

    std::printf("the answers\n");
    Check(bc::SafeAnswer(0) == 1 && bc::SafeAnswer(1) == 2 && bc::SafeAnswer(2) == 3 && bc::SafeAnswer(3) == 2 &&
              bc::SafeAnswer(4) == 7 && bc::SafeAnswer(5) == 2 && bc::SafeAnswer(6) == 1 && bc::SafeAnswer(0x24) == 7,
          "OK 1, OK/Cancel 2, Abort/Retry/Ignore 3, Yes/No/Cancel 2, Yes/No 7, Retry/Cancel 2; the low four bits");

    for (int emperor = 0; emperor < 2; ++emperor) {
        std::printf("%s\n", emperor ? "Emperor's box (sets the quit flag itself after WM_QUIT)" : "Zeus's box");
        s = Box(3);
        s.emperor = emperor;
        s.useHook = s.hold = false;
        Check(!RunGame() && s.stuck && s.destroyed == 1 && s.normalQuit == 0,
              "the original: the window is gone, the program stays (what is fixed)");
        s = Box(3);
        s.emperor = emperor;
        s.useHook = s.hold = false;
        s.quitFlagInBox = true;
        Check(!RunGame() && s.stuck && s.destroyed == 1, "the original: the same when the quit flag is set in a box");

        s = Box(3);
        s.emperor = emperor;
        Check(RunGame() && NormalEnd() && s.lastAnswer == 7, "closed (posted): No, then the game's usual end");
        s = Box(3);
        s.emperor = emperor;
        s.sent = true;
        Check(RunGame() && NormalEnd() && s.lastAnswer == 7, "closed (sent, as inside the box's own frame): the same");
        s = Box(3);
        s.emperor = emperor;
        s.sent = s.answerInStep = true;
        Check(RunGame() && NormalEnd() && s.lastAnswer == 7,
              "closed in the frame that is answered Yes: No all the same, no WM_QUIT left for the main loop");
        s = Box(3);
        s.emperor = emperor;
        s.closes = 3;
        Check(RunGame() && NormalEnd() && s.lastAnswer == 7, "closed three times at once: every one is held");
        s = Box(3);
        s.emperor = emperor;
        s.quitFlagInBox = true;
        Check(RunGame() && NormalEnd() && s.lastAnswer == 7, "the quit flag set while the box is open: the same");
        for (int sent = 0; sent < 2; ++sent) {
            s = Box(-1); // the game loses the front as the box opens: its loop only waits, and so does the main loop
            s.emperor = emperor;
            s.sent = sent != 0;
            s.buttons = 3;
            Check(RunGame() && NormalEnd() && s.lastAnswer == 2 && s.active == 0 && s.boxFrames == 0,
                  sent ? "not in front or minimized (sent): Cancel, then the usual end"
                       : "not in front or minimized (posted): Cancel, then the usual end");
        }
        s = Box(3);
        s.emperor = emperor;
        s.nextBoxes = 2;
        s.buttons = 0;
        Check(RunGame() && NormalEnd(2) && s.lastAnswer == 1, "two boxes one after another: both are left");
        s = Box(3);
        s.emperor = emperor;
        s.hold = false;
        Check(!RunGame() && s.stuck, "the box hooked, the close not held: as the original");
        s = Box(3);
        s.emperor = emperor;
        s.useHook = false;
        Check(!RunGame() && s.stuck && s.destroyed == 1, "the box not hooked: nothing is held, as the original");
    }

    std::printf("no box open\n");
    s = State{};
    bc::ResetForTest();
    Check(!bc::OnClose(), "a close without a box goes to the game");
    s = State{};
    s.hold = true;
    bc::ResetForTest();
    g_window = CreateWindowExA(0, "BoxCloseTest", "", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
    s.hwnd = g_window;
    PostMessageA(g_window, WM_CLOSE, 0, 0);
    Check(MainLoop() && NormalEnd(0), "the usual end is as before");
    s = State{};
    bc::ResetForTest();
    // Esc presses the last of the open box's buttons, of which the game keeps the number of the last box drawn: none until
    // this one is.
    g_buttons = 1;
    int seen = -1;
    static int *const at = &seen;
    bc::Run(kGame, [](const char *, const char *, int) { *at = g_buttons; g_buttons = 2; return 7; }, "t", "x", 4);
    Check(seen == 0 && g_buttons == 2, "a question after a box with one button: no buttons until it is drawn");
    const int plain = bc::Run(kGame, [](const char *, const char *, int) { return 6; }, "t", "x", 4);
    Check(plain == 6 && s.quit == 0 && !bc::OnClose(), "a box answered Yes: Yes, the quit flag untouched, none open after it");

    std::printf("a box that does not let go\n");
    s = State{};
    bc::ResetForTest();
    bc::g_clock = &FakeClock;
    g_now = 0xffffff00; // the clock wraps around
    static bool first, later, given;
    bc::Run(kGame, [](const char *, const char *, int) {
        first = bc::OnClose();
        g_now += bc::kGiveUpMs - 1;
        later = bc::OnClose();
        g_now += 1;
        given = !bc::OnClose();
        return -1;
    }, "t", "x", 4);
    Check(first && later && given, "held for 5 seconds, then the close goes to the game");
    MSG m;
    Check(!PeekMessageA(&m, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE) && s.quit == 1, "no WM_QUIT left, the quit flag set");

    std::printf("%s (%d failed)\n", g_failures ? "FAILED" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
