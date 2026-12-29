// Offline test of core/diag/autorun (not the game): the script is read as written, its steps run in order on a fake
// game (screen, ticks, quit) and a fake clock, shots wait until they are saved, the timeout ends the game, a bad
// script changes nothing, and without the environment variable nothing runs at all.
#include "core/diag/autorun.h"
#include "core/log.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

// (core::diag::autorun::Watch is called directly below, as core/output's thread would.)
// core/output's side, which this test does not link (autorun.cpp calls these only through Start).
namespace core::output {
void RequestScreenshot() {}
void RequestReport() {}
long ScreenshotsSaved()
{
    return 0;
}
bool Threaded()
{
    return true;
}
void SetNoticeFromFirstFrame(const char *, unsigned) {} // core/platform/exe_identity (linked for core/diag/trace)
} // namespace core::output

// core/display's side (the real hooks of Start; the runs below use fakes through StartWith).
namespace core::display {
void HoldMouse(bool, POINT) {}
bool SendMouse(UINT, WPARAM, POINT)
{
    return false;
}
SIZE ModeSize()
{
    return SIZE{0, 0};
}
} // namespace core::display

namespace ar = core::diag::autorun;

namespace {

int g_failures = 0;
void Check(bool ok, const char *what)
{
    std::printf("  %-70s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

int g_screen = 0x44;
long g_ticks = 1000;
int g_quits = 0;
unsigned long g_now = 0;
int g_shotRequests = 0, g_reportRequests = 0;
long g_saved = 0;
bool g_saveAtOnce = true;

int Screen()
{
    return g_screen;
}
long Ticks()
{
    return g_ticks;
}
void Quit()
{
    ++g_quits;
}
unsigned long Now()
{
    return g_now;
}
void Shot()
{
    ++g_shotRequests;
    if (g_saveAtOnce) {
        ++g_saved;
    }
}
void Report()
{
    ++g_reportRequests;
    if (g_saveAtOnce) {
        ++g_saved;
    }
}
long Saved()
{
    return g_saved;
}

const ar::Game kGame{&Screen, 0x00, 0x01, &Ticks, &Quit};
bool g_canShoot = true;
bool CanShoot()
{
    return g_canShoot;
}

const ar::Hooks kHooks{&Now, &Shot, &Report, &Saved, &CanShoot};

// The mouse and the game layer's actions.
struct MouseEvent {
    unsigned message, keys;
    long x, y;
    unsigned long at;
};
std::vector<MouseEvent> g_mouse;
bool g_held = false;
long g_heldX = -1, g_heldY = -1;
bool g_modeKnown = true;
void Hold(bool on, long x, long y)
{
    g_held = on;
    if (on) {
        g_heldX = x, g_heldY = y;
    }
}
bool Send(unsigned message, unsigned keys, long x, long y)
{
    if (!g_modeKnown) {
        return false;
    }
    g_mouse.push_back({message, keys, x, y, g_now});
    return true;
}
bool ModeSize(long *w, long *h)
{
    *w = 1024, *h = 768;
    return g_modeKnown;
}
std::string g_actionsDone;
bool g_actionOk = true, g_actionFrames = false;
bool Action(const char *name, char *why, int size)
{
    if (!g_actionOk) {
        std::snprintf(why, size, "not on the city screen");
        return false;
    }
    g_actionsDone += std::string(name) + ";";
    if (g_actionFrames) { // a message box of the game: its own loop draws frames until it is left
        for (int i = 0; i < 5; ++i) {
            ar::Frame();
        }
    }
    return true;
}
void DialogOffset(int *x, int *y)
{
    *x = 192, *y = 144;
}
const ar::Game kGameWithActions{&Screen, 0x00, 0x01, &Ticks, &Quit, nullptr, "win lose", &Action, &DialogOffset};
// The game layer's conditions ("wait game saved"): g_waitResult is what it answers.
int g_waitResult = 0;
int g_waitAsked = 0;
int Wait(const char *name, char *why, int size)
{
    ++g_waitAsked;
    if (std::strcmp(name, "saved") != 0 || g_waitResult < 0) {
        std::snprintf(why, size, "test: never");
        return -1;
    }
    return g_waitResult;
}
const ar::Game kGameWithWaits{&Screen, 0x00, 0x01, &Ticks, &Quit, nullptr, "win lose", &Action, &DialogOffset, "saved",
                              &Wait};
// The game layer's point on a message with buttons: g_messagePoint says whether it has one.
bool g_messagePoint = false;
bool MessageClick(long *x, long *y)
{
    if (!g_messagePoint) {
        return false;
    }
    *x = 700, *y = 900;
    return true;
}
const ar::Game kGameWithMessage{&Screen, 0x00, 0x01, &Ticks, &Quit, nullptr, "win lose", &Action, &DialogOffset,
                                "saved", &Wait, &MessageClick};
const ar::Hooks kMouseHooks{&Now, &Shot, &Report, &Saved, &CanShoot, &Hold, &Send, &ModeSize};

void Reset()
{
    g_screen = 0x44, g_ticks = 1000, g_quits = 0, g_now = 0, g_shotRequests = 0, g_reportRequests = 0, g_saved = 0;
    g_saveAtOnce = true;
    g_canShoot = true;
    g_mouse.clear();
    g_held = false, g_heldX = g_heldY = -1, g_modeKnown = true;
    g_actionsDone.clear();
    g_actionOk = true;
    g_waitResult = 0, g_waitAsked = 0;
    g_messagePoint = false;
}

void Frames(int n)
{
    for (int i = 0; i < n; ++i) {
        g_now += 16;
        ar::Frame();
    }
}

} // namespace

int main()
{
    char dir[MAX_PATH];
    GetModuleFileNameA(nullptr, dir, MAX_PATH);
    {
        char old[MAX_PATH];
        std::snprintf(old, sizeof(old), "%s", dir);
        if (char *slash = std::strrchr(old, '\\')) {
            std::snprintf(slash + 1, sizeof(old) - (slash + 1 - old), "test_autorun.log");
            DeleteFileA(old); // this run's lines only (the end of the test counts them)
        }
    }
    core_log_open(nullptr, "test_autorun.log");
    std::printf("test_autorun: core/diag/autorun\n");

    // --- the script
    {
        ar::Script s;
        std::string e;
        const bool ok = ar::Parse("; a comment\n\nwait main_menu\nwait screen 0x20 ; inline\nwait frames 5\r\n"
                                  "wait ticks 300\nshot\nreport\nwait city\ntimeout 90\nquit\n",
                                  0x00, 0x01, &s, &e);
        Check(ok && s.steps.size() == 8, "a script of 8 steps is read (comments, blank lines, CRLF)");
        Check(ok && s.steps[0].op == ar::Op::WaitScreen && s.steps[0].value == 0x00, "wait main_menu = screen 0");
        Check(ok && s.steps[1].value == 0x20, "wait screen 0x20 (hex)");
        Check(ok && s.steps[3].op == ar::Op::WaitTicks && s.steps[3].value == 300, "wait ticks 300");
        Check(ok && s.steps[6].op == ar::Op::WaitScreen && s.steps[6].value == 0x01, "wait city = screen 1");
        Check(ok && s.timeoutSeconds == 90, "timeout 90 (not a step)");
        Check(!ar::Parse("wait sometimes\n", 0, 1, &s, &e) && e.find("line 1") != std::string::npos,
              "an unknown line is refused, with its number");
        Check(!ar::Parse("wait ticks -3\n", 0, 1, &s, &e), "a negative count is refused");
        Check(!ar::Parse("; nothing\n", 0, 1, &s, &e), "a script without steps is refused");
    }

    // --- the tick trace's lines (core/diag/trace.h)
    {
        ar::Script s;
        std::string e;
        bool ok = ar::Parse("timeout 600\ntrace 10000 k 2 seed 7 pages 50 delay 5 snapshot 1000 4000 end\n"
                            "trace poke 1000 0xfa05c0 1\ntrace poke 4000 0xf137e4 0x80\nwait city\nwait trace\nquit\n",
                            0x00, 0x01, &s, &e);
        const auto &t = s.trace;
        Check(ok && s.steps.size() == 3 && s.steps[1].op == ar::Op::WaitTrace, "trace lines are settings; wait trace a step");
        Check(ok && t.on && t.ticks == 10000 && t.perFrame == 2 && t.seed == 7 && t.pagesEvery == 50 && t.delayMs == 5,
              "trace: ticks, k, seed, pages, delay");
        Check(ok && t.snapshots.size() == 2 && t.snapshots[0] == 1000 && t.snapshots[1] == 4000 && t.snapshotEnd,
              "trace: snapshot 1000 4000 end");
        Check(ok && t.pokes.size() == 2 && t.pokes[0].tick == 1000 && t.pokes[0].address == 0xfa05c0 &&
                  t.pokes[0].value == 1 && t.pokes[1].value == 0x80,
              "trace poke: tick, address, xor");
        ok = ar::Parse("trace 100\nquit\n", 0, 1, &s, &e);
        Check(ok && s.trace.on && s.trace.perFrame == 1 && s.trace.seed == 1 && s.trace.pagesEvery == 100 &&
                  s.trace.delayMs == 0 && s.trace.snapshots.empty() && !s.trace.snapshotEnd,
              "trace <ticks> alone: the defaults (k 1, seed 1, pages 100, no delay, no snapshot)");
        Check(ar::Parse("quit\n", 0, 1, &s, &e) && !s.trace.on, "no trace line: no trace");
        Check(!ar::Parse("trace 100\ntrace 200\nquit\n", 0, 1, &s, &e), "two trace lines are refused");
        Check(!ar::Parse("trace poke 10 0x600000 1\nquit\n", 0, 1, &s, &e), "trace poke without a trace line is refused");
        Check(ar::Parse("trace 100\ntrace click 397 1415\nquit\n", 0, 1, &s, &e) && s.traceClick &&
                  s.traceClickX == 397 && s.traceClickY == 1415,
              "trace click <x> <y>");
        Check(!ar::Parse("trace click 1 2\nquit\n", 0, 1, &s, &e), "trace click without a trace line is refused");
        Check(ar::Parse("trace 100\ntrace click game\nquit\n", 0, 1, &s, &e) && s.traceClickGame && !s.traceClick,
              "trace click game");
        Check(ar::Parse("trace 100\nquit\n", 0, 1, &s, &e) && !s.traceClickGame && !s.traceClick,
              "no trace click line: neither form");
        Check(!ar::Parse("trace click game\nquit\n", 0, 1, &s, &e), "trace click game without a trace line is refused");
        Check(!ar::Parse("trace 100\ntrace click game\ntrace click 1 2\nquit\n", 0, 1, &s, &e) &&
                  !ar::Parse("trace 100\ntrace click 1 2\ntrace click game\nquit\n", 0, 1, &s, &e) &&
                  !ar::Parse("trace 100\ntrace click game\ntrace click game\nquit\n", 0, 1, &s, &e),
              "both forms, or one twice, are refused");
        Check(!ar::Parse("trace 100\ntrace click games\nquit\n", 0, 1, &s, &e) &&
                  !ar::Parse("trace 100\ntrace click game 1\nquit\n", 0, 1, &s, &e) &&
                  !ar::Parse("trace 100\ntrace click\nquit\n", 0, 1, &s, &e),
              "another word, a word more or none: refused");
        Check(!ar::StartWith(kGame, "trace 100\ntrace click game\nwait trace\nquit\n", kHooks) && !ar::Active() &&
                  std::string(ar::State()) == "error" && !core::diag::trace::Requested(),
              "trace click game with a game layer that gives no point: an error, no trace asked for");
        Check(!ar::Parse("trace 100\ntrace poke 10 0x600000 256\nquit\n", 0, 1, &s, &e), "a poke's xor above 255 is refused");
        Check(!ar::Parse("trace 100\ntrace poke 10 0x600000 0\nquit\n", 0, 1, &s, &e), "a poke's xor of 0 is refused");
        Check(!ar::Parse("trace 100 snapshot 100\nquit\n", 0, 1, &s, &e), "a snapshot past the last tick is refused");
        Check(!ar::Parse("trace 100 k 0\nquit\n", 0, 1, &s, &e), "k 0 is refused");
        Check(!ar::Parse("trace 100 speed 3\nquit\n", 0, 1, &s, &e), "an unknown trace option is refused");
        Check(!ar::Parse("trace 0\nquit\n", 0, 1, &s, &e), "trace 0 is refused");
        Check(!ar::Parse("trace 100 snapshot\nquit\n", 0, 1, &s, &e), "snapshot without a tick is refused");
    }

    // --- a run: main menu held, shot, quit
    {
        Reset();
        Check(ar::StartWith(kGame, "wait main_menu\nshot\nquit\n", kHooks), "the script starts");
        Frames(20);
        Check(g_quits == 0 && g_shotRequests == 0, "nothing happens before the main menu");
        g_screen = 0x00;
        Frames(5);
        Check(g_shotRequests == 0, "the main menu must be held for a few frames");
        g_screen = 0x44;
        Frames(3);
        g_screen = 0x00;
        Frames(9);
        Check(g_shotRequests == 0, "a screen that went away starts the count again");
        Frames(2);
        Check(g_shotRequests == 1 && g_quits == 1, "held 10 frames: shot, then quit at once (saved)");
        Check(std::string(ar::State()) == "done", "the state is done");
        Frames(5);
        Check(g_quits == 1 && g_shotRequests == 1, "nothing more after the script");
    }

    // --- ticks, a shot saved later, a report
    {
        Reset();
        g_saveAtOnce = false;
        ar::StartWith(kGame, "wait city\nwait ticks 30\nshot\nreport\nquit\n", kHooks);
        g_screen = 0x01;
        Frames(10);
        Frames(1); // the tick count starts with the step's first frame
        g_ticks += 29;
        Frames(1);
        Check(g_shotRequests == 0, "29 of 30 ticks: still waiting");
        g_ticks += 1;
        Frames(1);
        Check(g_shotRequests == 0, "30 ticks: the wait is done (the next step starts with the next frame)");
        Frames(1);
        Check(g_shotRequests == 1, "  then the shot is asked for");
        Frames(10);
        Check(g_quits == 0 && g_reportRequests == 0, "the next step waits until the shot is saved");
        ++g_saved;
        Frames(1);
        Check(g_reportRequests == 1 && g_quits == 0, "saved: the report is asked for");
        ++g_saved;
        Frames(1);
        Check(g_quits == 1 && std::string(ar::State()) == "done", "the report saved: quit");
    }

    // --- a shot never saved, the timeout
    {
        Reset();
        g_saveAtOnce = false;
        ar::StartWith(kGame, "shot\nquit\n", kHooks);
        Frames(1);
        g_now += 16000;
        Frames(1);
        Check(g_quits == 1 && std::string(ar::State()) == "error", "a shot not saved in 15 s: error, the game is ended");

        Reset();
        ar::StartWith(kGame, "timeout 5\nwait city\nquit\n", kHooks);
        g_now += 130000; // an intro movie before the first game frame: not counted
        Frames(1);
        Check(g_quits == 0 && std::string(ar::State()) == "running",
              "the time before the first game frame does not count");
        Frames(10);
        Check(g_quits == 0, "within the timeout: still waiting");
        g_now += 6000;
        Frames(1);
        Check(g_quits == 1 && std::string(ar::State()) == "timeout", "past the timeout: the game is ended");
    }

    // --- the watchdog: the game's frames stop (a loop of its own); past the timeout: a shot, then quit
    {
        Reset();
        g_saveAtOnce = false;
        ar::StartWith(kGame, "timeout 10\nwait main_menu\nquit\n", kHooks);
        ar::Watch();
        Check(g_shotRequests == 0, "watchdog: nothing before the first frame");
        Frames(3); // then the game stops calling Frame
        g_now += 9000;
        ar::Watch();
        Check(g_shotRequests == 0 && g_quits == 0, "watchdog: within the timeout, nothing");
        g_now += 7000; // 16 s: past the timeout and the grace, no frame for 16 s
        ar::Watch();
        Check(g_shotRequests == 1 && g_quits == 0, "watchdog: past the timeout with no frame: a shot is asked for");
        ar::Watch();
        Check(g_quits == 0, "  and it waits for the shot to be saved");
        ++g_saved;
        ar::Watch();
        Check(g_quits == 1, "  saved: the game is ended");
        ar::Watch();
        Check(g_quits == 1 && g_shotRequests == 1, "  only once");
        Frames(1);
        Check(std::string(ar::State()) == "timeout", "  a frame after it: the state is timeout");

        Reset();
        ar::StartWith(kGame, "timeout 10\nwait main_menu\nquit\n", kHooks);
        for (int i = 0; i < 1500; ++i) { // 24 s of frames that never reach the main menu
            Frames(1);
            ar::Watch();
        }
        Check(g_quits == 1 && g_shotRequests == 0, "watchdog: while frames run, the script's own timeout ends it");
    }

    // --- wait ms
    {
        Reset();
        ar::StartWith(kGame, "wait ms 500\nquit\n", kHooks);
        Frames(30); // 480 ms
        Check(g_quits == 0, "wait ms 500: not after 480 ms");
        Frames(3); // 528 ms: 512 ms since the step's first frame
        Check(g_quits == 0, "  done after 500 ms (the next step starts with the next frame)");
        Frames(1);
        Check(g_quits == 1, "  then quit");
    }

    // --- whether shots can be taken is asked when the shot step starts, not on the first frame
    {
        Reset();
        g_canShoot = false; // e.g. a loading picture presented before the output thread exists
        ar::StartWith(kGame, "wait frames 3\nshot\nquit\n", kHooks);
        Frames(2);
        g_canShoot = true;
        Frames(5);
        Check(g_shotRequests == 1 && g_quits == 1, "no output thread on the first frames, there by the shot: taken");
    }

    // --- no output thread: a shot cannot be taken, the script ends with an error instead of waiting
    {
        Reset();
        g_canShoot = false;
        ar::StartWith(kGame, "shot\nquit\n", kHooks);
        Frames(1);
        Check(g_shotRequests == 0, "no output thread: the shot is not asked for");
        g_now += 16000;
        Frames(1);
        Check(g_quits == 1 && std::string(ar::State()) == "error", "  and the step fails after its wait, the game ends");
    }

    // --- The game layer's actions and clicks, read
    {
        ar::Script s;
        std::string e;
        const bool ok = ar::Parse("game win\ngame lose\nclick 10 20\nclick dialog 217 496\nrclick\nquit\n", 0, 1, &s,
                                  &e, "win lose");
        Check(ok && s.steps.size() == 6, "game, click, click dialog, rclick are read");
        Check(ok && s.steps[0].op == ar::Op::Action && s.steps[0].name == "win" && s.steps[1].name == "lose",
              "game win / game lose");
        Check(ok && s.steps[2].op == ar::Op::Click && s.steps[2].x == 10 && s.steps[2].y == 20 && !s.steps[2].dialog,
              "click 10 20 (mode)");
        Check(ok && s.steps[3].op == ar::Op::Click && s.steps[3].x == 217 && s.steps[3].y == 496 && s.steps[3].dialog,
              "click dialog 217 496");
        Check(ok && s.steps[4].op == ar::Op::RClick && s.steps[4].x < 0, "rclick");
        ar::Script at;
        Check(ar::Parse("rclick 30 40\nquit\n", 0, 1, &at, &e) && at.steps[0].op == ar::Op::RClick &&
                  at.steps[0].x == 30 && at.steps[0].y == 40 && !ar::Parse("rclick 30\nquit\n", 0, 1, &at, &e),
              "rclick at a point; not with one number");
        Check(!ar::Parse("game jump\n", 0, 1, &s, &e, "win lose"), "an action the game layer does not have: refused");
        Check(!ar::Parse("game win\n", 0, 1, &s, &e), "game win with no actions: refused");
        Check(!ar::Parse("click 10\n", 0, 1, &s, &e, "win"), "click with one number: refused");
    }

    // --- A run with an action and two clicks; the mouse held meanwhile
    {
        Reset();
        Check(ar::StartWith(kGameWithActions, "wait city\ngame win\nclick dialog 217 496\nrclick\nquit\n",
                            kMouseHooks),
              "a script with an action and clicks starts");
        Frames(1);
        Check(g_held && g_heldX == 512 && g_heldY == 384, "the first frame: the mouse held at the middle of the mode");
        g_screen = 0x01;
        Frames(12);
        Check(g_actionsDone == "win;", "in the city: game win done once");
        Frames(60);
        const bool six = g_mouse.size() == 6;
        Check(six, "six mouse messages (move, down, up; move, down, up)");
        if (six) {
            Check(g_mouse[0].message == WM_MOUSEMOVE && g_mouse[1].message == WM_LBUTTONDOWN &&
                      g_mouse[1].keys == MK_LBUTTON && g_mouse[1].x == 409 && g_mouse[1].y == 640 &&
                      g_mouse[2].message == WM_LBUTTONUP && g_mouse[2].x == 409,
                  "click dialog 217 496 with the offset (192,144): pressed and released at mode (409,640)");
            Check(g_mouse[2].at - g_mouse[1].at >= 100, "  released at least 100 ms after the press");
            Check(g_mouse[4].message == WM_RBUTTONDOWN && g_mouse[4].keys == MK_RBUTTON && g_mouse[4].x == 409 &&
                      g_mouse[5].message == WM_RBUTTONUP && g_mouse[4].at - g_mouse[2].at >= 100,
                  "rclick where the mouse is, at least 100 ms after the click before");
        }
        Check(g_quits == 1 && std::string(ar::State()) == "done" && !g_held, "done: quit, the mouse let go");
    }

    // --- A drag: pressed at the first point, moved to the second, released there
    {
        ar::Script s;
        std::string e;
        Check(ar::Parse("drag 10 20 300 400\nquit\n", 0, 1, &s, &e) && s.steps[0].op == ar::Op::Drag && s.steps[0].x == 10 &&
                  s.steps[0].y == 20 && s.steps[0].toX == 300 && s.steps[0].toY == 400 &&
                  !ar::Parse("drag 10 20 300\nquit\n", 0, 1, &s, &e),
              "drag <x1> <y1> <x2> <y2>; not with three numbers");
        Reset();
        ar::StartWith(kGameWithActions, "drag 10 20 300 400\nquit\n", kMouseHooks);
        Frames(80);
        const bool four = g_mouse.size() == 4;
        Check(four && g_mouse[0].message == WM_MOUSEMOVE && g_mouse[1].message == WM_LBUTTONDOWN && g_mouse[1].x == 10 &&
                  g_mouse[1].y == 20 && g_mouse[2].message == WM_MOUSEMOVE && g_mouse[2].keys == MK_LBUTTON &&
                  g_mouse[2].x == 300 && g_mouse[2].y == 400 && g_mouse[3].message == WM_LBUTTONUP && g_mouse[3].x == 300 &&
                  g_mouse[3].y == 400,
              "a drag: pressed, moved with the button down, released at the second point");
        Check(four && g_mouse[2].at - g_mouse[1].at >= 100 && g_mouse[3].at - g_mouse[2].at >= 100,
              "  at least 100 ms before the move and before the release");
    }

    // --- An action that opens a loop with frames of its own
    {
        Reset();
        g_screen = 1;
        g_actionFrames = true;
        ar::StartWith(kGameWithActions, "game win\ngame lose\nquit\n", kMouseHooks);
        for (int i = 0; i < 20; ++i) {
            ar::Frame();
        }
        Check(g_actionsDone == "win;lose;", "an action whose loop draws frames: each action done once");
        g_actionFrames = false;
    }

    // --- An action that cannot be done; a click with no display mode
    {
        Reset();
        g_actionOk = false;
        ar::StartWith(kGameWithActions, "game win\nwait ticks 10\nquit\n", kMouseHooks);
        Frames(2);
        Check(g_quits == 1 && std::string(ar::State()) == "error" && !g_held,
              "an action refused: error at once, the game ended, the mouse let go");

        Reset();
        ar::StartWith(kGameWithActions, "click 10 20\nquit\n", kMouseHooks);
        g_modeKnown = false;
        Frames(2);
        Check(g_quits == 1 && std::string(ar::State()) == "error" && g_mouse.empty(),
              "a click with no display mode: error, nothing sent");
    }

    // --- wait game <name>: the game layer's condition; while it waits, a message for 30 frames gets a right click
    {
        ar::Script s;
        std::string e;
        Check(ar::Parse("wait game saved\n", 0, 1, &s, &e, "win", "saved") && s.steps.size() == 1 &&
                  s.steps[0].op == ar::Op::WaitGame && s.steps[0].name == "saved",
              "wait game saved: a condition the game layer has");
        Check(!ar::Parse("wait game later\n", 0, 1, &s, &e, "win", "saved"), "wait game with an unknown name: refused");
        Check(!ar::Parse("wait game saved\n", 0, 1, &s, &e, "win"), "wait game with no conditions: refused");
        Check(!ar::Parse("game saved\n", 0, 1, &s, &e, "win", "saved"), "a condition is not an action");

        Reset();
        Check(ar::StartWith(kGameWithWaits, "wait city\nwait game saved\nquit\n", kMouseHooks), "a wait game script");
        g_screen = 0x05;
        Frames(40);
        Check(g_mouse.empty() && g_waitAsked == 0, "before the city: no click, the condition not asked yet");
        g_screen = 0x01;
        Frames(12);
        Check(g_waitAsked > 0 && std::string(ar::State()) == "running", "in the city: the condition asked, waiting");
        g_screen = 0x05; // a city message
        Frames(29);
        Check(g_mouse.empty(), "wait game: a message for 29 frames: no click yet");
        Frames(1);
        Check(g_mouse.size() == 1 && g_mouse[0].message == WM_RBUTTONDOWN, "wait game: the 30th frame: right button down");
        Frames(6);
        Check(g_mouse.size() == 1, "wait game: not released before 100 ms (6 frames of 16 ms)");
        Frames(1);
        Check(g_mouse.size() == 2 && g_mouse[1].message == WM_RBUTTONUP, "wait game: released at 112 ms (7 frames)");
        g_waitResult = 1;
        Frames(40);
        Check(g_mouse.size() == 2 && std::string(ar::State()) == "done" && g_quits == 1,
              "after the wait: no more clicks (screen still not the city), quit");

        Reset();
        ar::StartWith(kGameWithWaits, "wait game saved\nquit\n", kMouseHooks);
        g_waitResult = -1;
        Frames(3);
        Check(g_quits == 1 && std::string(ar::State()) == "error", "a condition that never holds: error, game ended");

        // a message two right clicks do not close: a left click at the game layer's point, then right clicks again
        Reset();
        ar::StartWith(kGameWithMessage, "wait city\nwait game saved\nquit\n", kMouseHooks);
        g_screen = 0x01;
        Frames(12);
        g_screen = 0x05;
        g_messagePoint = true;
        Frames(2 * 37); // two right clicks, each 30 frames off the city and 7 (100 ms) to release
        Check(g_mouse.size() == 4 && g_mouse[0].message == WM_RBUTTONDOWN && g_mouse[2].message == WM_RBUTTONDOWN,
              "wait game: a message stays: two right clicks first");
        Frames(30);
        Check(g_mouse.size() == 6 && g_mouse[4].message == WM_MOUSEMOVE && g_mouse[5].message == WM_LBUTTONDOWN &&
                  g_mouse[5].x == 700 && g_mouse[5].y == 900,
              "wait game: then a left button down at the game layer's point");
        Frames(7);
        Check(g_mouse.size() == 7 && g_mouse[6].message == WM_LBUTTONUP && g_mouse[6].x == 700 && g_mouse[6].y == 900,
              "wait game: released there 100 ms later");
        Frames(7);
        Check(g_mouse.size() == 8 && g_mouse[7].message == WM_MOUSEMOVE, "wait game: the mouse back where it is held");
        g_screen = 0x01;
        g_waitResult = 1;
        Frames(5);
        Check(std::string(ar::State()) == "done", "wait game: the message closed, the wait done");

        // no point to left-click: the wait gives up after 20 clicks instead of waiting for the timeout
        Reset();
        ar::StartWith(kGameWithMessage, "wait city\nwait game saved\nquit\n", kMouseHooks);
        g_screen = 0x01;
        Frames(12);
        g_screen = 0x05;
        Frames(20 * 37);
        Check(std::string(ar::State()) == "running" && g_quits == 0, "wait game: 20 clicks and no point: waiting");
        Frames(30); // the next one would be the 21st
        Check(std::string(ar::State()) == "error" && g_quits == 1,
              "wait game: instead of a 21st click: error, game ended");
    }

    // --- wait trace when the game layer never started the trace (no file, refused): an error, the game ended
    {
        Reset();
        ar::StartWith(kGame, "trace 100\nwait trace\nquit\n", kHooks);
        Check(std::string(core::diag::trace::State()) == "waiting" && core::diag::trace::Requested(),
              "a trace line: the trace asked for, waiting for the game layer");
        Frames(3);
        Check(std::string(ar::State()) == "running" && g_quits == 0, "wait trace: waits while the trace is waiting");
        core::diag::trace::Refuse("test: the game layer cannot");
        Frames(2);
        Check(g_quits == 1 && std::string(ar::State()) == "error", "the trace refused: wait trace is an error, game ended");
        Reset();
        ar::StartWith(kGame, "wait trace\nquit\n", kHooks);
        Frames(2);
        Check(g_quits == 1 && std::string(ar::State()) == "error" && !core::diag::trace::Requested(),
              "wait trace without a trace line: an error");
    }

    // --- while a trace records: a screen other than the city for 30 frames gets a right click (frames only)
    {
        Reset();
        static unsigned char data[8192];
        auto blocks = [](core::diag::trace::Block *, int) { return 0; };
        auto frame = []() -> unsigned { return static_cast<unsigned>(g_now / 16); };
        auto speed = []() { return 90; };
        ar::StartWith(kGameWithActions, "trace 5\ntrace click 100 200\nwait trace\nquit\n", kMouseHooks);
        const core::diag::trace::Game tg{"test", "test", blocks, reinterpret_cast<unsigned long>(data), sizeof(data),
                                         &Ticks, &Screen, frame, speed, L"", {}};
        Check(core::diag::trace::AttachForTest(core::diag::trace::Settings(), tg, L"test_autorun_trace.trace"),
              "trace attached");
        g_screen = 0x05;
        Frames(40);
        Check(g_mouse.empty(), "before the first tick: no click (the game may still be loading)");
        g_screen = 0x01;
        Frames(2);
        core::diag::trace::Entry(1, 2);
        core::diag::trace::Exit(1, 2);
        Frames(5);
        g_screen = 0x05; // a city message
        Frames(29);
        Check(g_mouse.empty(), "a message for 29 frames: no click yet");
        Frames(1);
        Check(g_mouse.size() == 1 && g_mouse[0].message == WM_RBUTTONDOWN && g_mouse[0].x == 512 && g_mouse[0].y == 384,
              "the 30th frame: the right button down where the mouse is held");
        Frames(3);
        Check(g_mouse.size() == 2 && g_mouse[1].message == WM_RBUTTONUP && g_mouse[1].at - g_mouse[0].at < 100,
              "3 frames later it is released (frames only, less than 100 ms)");
        Frames(30);
        Check(g_mouse.size() == 3 && g_mouse[2].message == WM_RBUTTONDOWN, "still not the city: clicked again");
        Frames(3);
        Frames(30);
        Check(g_mouse.size() == 6 && g_mouse[4].message == WM_MOUSEMOVE && g_mouse[5].message == WM_LBUTTONDOWN &&
                  g_mouse[5].x == 100 && g_mouse[5].y == 200,
              "two right clicks did not close it: a left click at the script's point (trace click 100 200)");
        Frames(3);
        Check(g_mouse.size() == 7 && g_mouse[6].message == WM_LBUTTONUP && g_mouse[6].x == 100,
              "released 3 frames later where it was pressed");
        Frames(3);
        Check(g_mouse.size() == 8 && g_mouse[7].message == WM_MOUSEMOVE && g_mouse[7].x == 512 && g_mouse[7].y == 384,
              "3 frames after that the mouse is moved back where it is held");
        g_screen = 0x01;
        Frames(40);
        Check(g_mouse.size() == 8 && std::string(ar::State()) == "running", "back in the city: no more clicks");
        for (int i = 0; i < 4; ++i) {
            core::diag::trace::Entry(1, 2);
            core::diag::trace::Exit(1, 2);
        }
        Frames(2);
        Check(std::string(core::diag::trace::State()) == "done" && std::string(ar::State()) == "done" && g_quits == 1,
              "the trace done: wait trace done, quit");
        const std::string f = [] {
            std::string s;
            FILE *fp = _wfopen(L"test_autorun_trace.trace", L"rb");
            char buf[4096];
            size_t n;
            while (fp && (n = std::fread(buf, 1, sizeof(buf), fp)) > 0) {
                s.append(buf, n);
            }
            if (fp) {
                std::fclose(fp);
            }
            return s;
        }();
        int events = 0;
        for (size_t at = f.find("TEVT"); at != std::string::npos; at = f.find("TEVT", at + 4)) {
            ++events;
        }
        Check(events == 5, "5 events in the trace: left the city, right, right, left click, back in the city");
        DeleteFileW(L"test_autorun_trace.trace");
        core::diag::trace::ResetForTest();
    }

    // --- trace click game: the left click at the game layer's point of that frame; none: right clicks go on
    {
        Reset();
        static unsigned char data[8192];
        auto blocks = [](core::diag::trace::Block *, int) { return 0; };
        auto frame = []() -> unsigned { return static_cast<unsigned>(g_now / 16); };
        auto speed = []() { return 90; };
        Check(ar::StartWith(kGameWithMessage, "trace 5\ntrace click game\nwait trace\nquit\n", kMouseHooks),
              "trace click game with a game layer that gives a point: started");
        const core::diag::trace::Game tg{"test", "test", blocks, reinterpret_cast<unsigned long>(data), sizeof(data),
                                         &Ticks, &Screen, frame, speed, L"", {}};
        Check(core::diag::trace::AttachForTest(core::diag::trace::Settings(), tg, L"test_autorun_game.trace"),
              "trace attached");
        g_screen = 0x01;
        Frames(2);
        core::diag::trace::Entry(1, 2);
        core::diag::trace::Exit(1, 2);
        Frames(5);
        g_messagePoint = false; // a message the game layer knows no button of
        g_screen = 0x05;
        Frames(30 + 3 + 30 + 3 + 30 + 3);
        Check(g_mouse.size() == 6 && g_mouse[4].message == WM_RBUTTONDOWN && g_mouse[5].message == WM_RBUTTONUP,
              "no point from the game layer: a third right click, no left click");
        g_messagePoint = true;
        Frames(30);
        Check(g_mouse.size() == 8 && g_mouse[6].message == WM_MOUSEMOVE && g_mouse[7].message == WM_LBUTTONDOWN &&
                  g_mouse[7].x == 700 && g_mouse[7].y == 900,
              "a point from the game layer: the left click there (trace click game)");
        Frames(3);
        Check(g_mouse.size() == 9 && g_mouse[8].message == WM_LBUTTONUP && g_mouse[8].x == 700 && g_mouse[8].y == 900,
              "released 3 frames later where it was pressed (frames only)");
        Frames(3);
        Check(g_mouse.size() == 10 && g_mouse[9].message == WM_MOUSEMOVE && g_mouse[9].x == 512,
              "the mouse moved back where it is held");
        g_screen = 0x01;
        Frames(40);
        for (int i = 0; i < 4; ++i) {
            core::diag::trace::Entry(1, 2);
            core::diag::trace::Exit(1, 2);
        }
        Frames(2);
        Check(std::string(core::diag::trace::State()) == "done" && std::string(ar::State()) == "done" && g_quits == 1,
              "the trace done: wait trace done, quit");
        g_messagePoint = false;
        DeleteFileW(L"test_autorun_game.trace");
        core::diag::trace::ResetForTest();
    }

    // --- a bad script, and no environment variable
    {
        Reset();
        Check(!ar::StartWith(kGame, "jump\n", kHooks) && !ar::Active(), "a bad script: off");
        Frames(5);
        Check(g_quits == 0 && g_shotRequests == 0, "  and the game is left alone");
        SetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN", nullptr);
        Check(!ar::Start(kGame) && !ar::Active(), "without IMPRESSIONS_AUTORUN: not started");
        SetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN", L"C:\\no such folder\\script.txt");
        Check(!ar::Start(kGame) && !ar::Active(), "a script that cannot be opened: not started");
        Frames(5);
        Check(g_quits == 0, "  and the game is left alone");
        SetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN", std::wstring(380, L' ').c_str());
        Check(!ar::Start(kGame) && !ar::Active(), "a path of only spaces: not started");
    }

    // --- a trace run's script path, padded with trailing spaces to one length (trace.h, PaddedEnvPath)
    {
        Reset();
        wchar_t script[MAX_PATH];
        GetModuleFileNameW(nullptr, script, MAX_PATH);
        if (wchar_t *slash = std::wcsrchr(script, L'\\')) {
            std::swprintf(slash + 1, MAX_PATH - (slash + 1 - script), L"test_autorun_padded.txt");
        }
        if (FILE *fp = _wfopen(script, L"wb")) {
            std::fputs("quit\n", fp);
            std::fclose(fp);
        }
        std::wstring padded = script;
        padded.append(400 - std::wcslen(L"IMPRESSIONS_AUTORUN=") - padded.size(), L' ');
        SetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN", padded.c_str());
        Check(ar::Start(kGame) && ar::Active(), "a script path padded to 400 characters: read and started");
        Frames(5);
        Check(g_quits == 1 && !ar::Active(), "  and its steps run (quit)");
        SetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN", nullptr);
        DeleteFileW(script);
    }

    // --- the end of a script, done or not: the input kept from the game and the window's state (background.h)
    {
        core_log_close();
        std::string text;
        char path[MAX_PATH];
        std::snprintf(path, sizeof(path), "%s", dir);
        if (char *slash = std::strrchr(path, '\\')) {
            std::snprintf(slash + 1, sizeof(path) - (slash + 1 - path), "test_autorun.log");
        }
        if (FILE *fp = std::fopen(path, "rb")) {
            char buf[4096];
            size_t n;
            while ((n = std::fread(buf, 1, sizeof(buf), fp)) > 0) {
                text.append(buf, n);
            }
            std::fclose(fp);
        }
        const auto count = [&](const char *what) {
            int c = 0;
            for (std::size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) {
                ++c;
            }
            return c;
        };
        // A script that never started (not read, not opened: "the game runs as without it") has no end.
        const int done = count("AUTORUN: done: all"),
                  ended = count("AUTORUN: error:") - count("; the game runs as without it") + count("AUTORUN: timeout:");
        Check(done > 0 && count("AUTORUN: blocked:") >= done + ended && count("AUTORUN: window:") >= done + ended,
              "every script's end (done, error, timeout) logs the input kept and the window's state");
    }

    std::printf("  RESULT: %s (%d failure(s))\n", g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
