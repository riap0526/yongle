// Unattended smoke test (autorun.h).
#include "core/diag/autorun.h"

#include "core/diag/background.h"
#include "core/diag/guard.h"
#include "core/diag/trace.h"
#include "core/display/virtual_display.h"
#include "core/log.h"
#include "core/output/sdl_output.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <cstring>

namespace core::diag::autorun {
namespace {

constexpr int kHoldFrames = 10;         // a screen counts once it stayed this many frames in a row
constexpr unsigned long kShotWaitMs = 15000; // a shot or report not saved by then fails the step

Game g_game{};
ScanHooks g_scanHooks{nullptr, nullptr, nullptr};
Script g_script;
Hooks g_hooks{};
bool g_on = false;
const char *g_state = "off";
std::size_t g_step = 0;
bool g_stepStarted = false;
long g_stepFrames = 0, g_stepTicks = 0, g_stepShots = 0;
int g_held = 0;
unsigned long g_startMs = 0, g_stepMs = 0;
long g_frames = 0;
bool g_quitAsked = false;
Feature g_feature{"autorun (core/diag)"};

// The mouse: held from the first frame (at the middle of the mode) until the script ends; a click's phase.
constexpr long kClickFrames = 3;            // frames between press and release, and after the release
constexpr unsigned long kClickMs = 100;     // and at least this long each
bool g_mouseHeld = false;
long g_mouseX = 0, g_mouseY = 0;
int g_clickPhase = 0; // 0 press, 1 release, 2 settle, 3 (a drag) the move before the release
long g_clickFrames = 0;
unsigned long g_clickMs = 0;

// The watchdog (Watch, on another thread): the game thread publishes these; the watchdog only reads them, and acts
// only when the game's frames have stopped (the game is in a loop of its own, e.g. a picture waiting for a click).
constexpr unsigned long kWatchGraceMs = 5000; // past the timeout by this much with no frame: the watchdog acts
std::atomic<bool> g_watchRunning{false};
std::atomic<unsigned long> g_watchStart{0}, g_watchLastFrame{0}, g_watchTimeoutMs{0};
std::atomic<int> g_watchStage{0}; // 0 watching, 1 shot asked, 2 done (quit asked)
unsigned long g_watchShotAsked = 0;
long g_watchShotsBefore = 0;

unsigned long RealNow()
{
    return GetTickCount();
}
void OutputShot()
{
    core::output::RequestScreenshot();
}
void OutputReport()
{
    core::output::RequestReport();
}
long OutputSaved()
{
    return core::output::ScreenshotsSaved();
}
bool OutputThreaded()
{
    return core::output::Threaded(); // known once the game made its first surface, before its first frame
}
void DisplayHold(bool on, long x, long y)
{
    core::display::HoldMouse(on, POINT{x, y});
}
bool DisplaySend(unsigned message, unsigned keys, long x, long y)
{
    return core::display::SendMouse(message, keys, POINT{x, y});
}
bool DisplayModeSize(long *w, long *h)
{
    const SIZE s = core::display::ModeSize();
    *w = s.cx;
    *h = s.cy;
    return s.cx > 0 && s.cy > 0;
}

void ReleaseMouse()
{
    if (g_mouseHeld && g_hooks.holdMouse) {
        g_hooks.holdMouse(false, 0, 0);
    }
    g_mouseHeld = false;
}

void LogGameState(const char *what)
{
    char state[200] = "";
    if (g_game.describe) {
        g_game.describe(state, sizeof(state));
    }
    core_log("AUTORUN: %s at mode (%ld,%ld)%s%s", what, g_mouseX, g_mouseY, state[0] ? "; " : "", state);
}
bool g_firstFrame = true;

std::string Trim(const std::string &s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) {
        ++a;
    }
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) {
        --b;
    }
    return s.substr(a, b - a);
}

bool Number(const std::string &s, long *out)
{
    if (s.empty()) {
        return false;
    }
    char *end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 0);
    if (*end != 0 || v < 0) {
        return false;
    }
    *out = v;
    return true;
}

// "trace <ticks> [k <n>] [seed <n>] [pages <n>] [delay <ms>] [snapshot <tick>... | end]" (core/diag/trace.h).
bool ParseTrace(const std::vector<std::string> &w, core::diag::trace::Config *c)
{
    long n = 0;
    if (!Number(w[1], &n) || n <= 0) {
        return false;
    }
    c->ticks = n;
    std::size_t i = 2;
    while (i < w.size()) {
        const std::string &key = w[i++];
        if (key == "snapshot") {
            bool any = false;
            while (i < w.size()) {
                if (w[i] == "end") {
                    c->snapshotEnd = true;
                }
                else if (Number(w[i], &n) && n < c->ticks) {
                    c->snapshots.push_back(n);
                }
                else {
                    break;
                }
                any = true;
                ++i;
            }
            if (!any) {
                return false;
            }
            continue;
        }
        if (i >= w.size() || !Number(w[i++], &n)) {
            return false;
        }
        if (key == "k" && n >= 1 && n <= 20) {
            c->perFrame = n;
        }
        else if (key == "seed") {
            c->seed = static_cast<unsigned long>(n);
        }
        else if (key == "pages" && n >= 1) {
            c->pagesEvery = n;
        }
        else if (key == "delay" && n <= 1000) {
            c->delayMs = n;
        }
        else {
            return false;
        }
    }
    c->on = true;
    return true;
}

void Quit(const char *why)
{
    if (g_quitAsked) {
        return;
    }
    g_quitAsked = true;
    core_log("AUTORUN: quit (%s)", why);
    if (g_game.quit) {
        g_game.quit();
    }
}

void Finish(const char *state, const char *why)
{
    g_state = state;
    g_watchRunning = false;
    ReleaseMouse();
    core_log("AUTORUN: %s: %s (step %u of %u, %ld frames, %lu ms)", state, why, static_cast<unsigned>(g_step + 1),
             static_cast<unsigned>(g_script.steps.size()), g_frames, g_hooks.nowMs() - g_startMs);
    core::diag::background::LogSummary(); // the input kept from the game, the window's state (and its problems)
}

// A click over several frames: press (with a move there first), release kClickFrames frames and kClickMs later, then
// as long again before the next step. A right click without a point (s.x < 0) stays where the mouse is. A drag is a left
// click whose mouse moves to the second point between the two, held there as long again.
bool RunClick(const Step &s, unsigned long now)
{
    const bool right = s.op == Op::RClick;
    if (g_clickPhase == 0) {
        long x = g_mouseX, y = g_mouseY;
        if (!right || s.x >= 0) {
            x = s.x;
            y = s.y;
            if (s.dialog) {
                if (!g_game.dialogOffset) {
                    Finish("error", "click dialog: the game layer gives no dialog offset");
                    Quit("error");
                    return false;
                }
                int dx = 0, dy = 0;
                g_game.dialogOffset(&dx, &dy);
                x += dx;
                y += dy;
            }
        }
        g_mouseX = x;
        g_mouseY = y;
        if (!g_hooks.sendMouse || !g_hooks.sendMouse(WM_MOUSEMOVE, 0, x, y) ||
            !g_hooks.sendMouse(right ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, right ? MK_RBUTTON : MK_LBUTTON, x, y)) {
            Finish("error", "the mouse message could not be sent (no display mode)");
            Quit("error");
            return false;
        }
        LogGameState(right ? "right button down" : "left button down");
        g_clickPhase = s.op == Op::Drag ? 3 : 1;
        g_clickFrames = 0;
        g_clickMs = now;
        return false;
    }
    ++g_clickFrames;
    if (g_clickFrames < kClickFrames || now - g_clickMs < kClickMs) {
        return false;
    }
    if (g_clickPhase == 3) {
        g_mouseX = s.toX;
        g_mouseY = s.toY;
        g_hooks.sendMouse(WM_MOUSEMOVE, MK_LBUTTON, g_mouseX, g_mouseY);
        g_clickPhase = 1;
        g_clickFrames = 0;
        g_clickMs = now;
        return false;
    }
    if (g_clickPhase == 1) {
        g_hooks.sendMouse(right ? WM_RBUTTONUP : WM_LBUTTONUP, 0, g_mouseX, g_mouseY);
        LogGameState(right ? "right button up" : "left button up");
        g_clickPhase = 2;
        g_clickFrames = 0;
        g_clickMs = now;
        return false;
    }
    return true;
}

// One frame of the current step; true when it is done.
bool RunStep(const Step &s)
{
    const unsigned long now = g_hooks.nowMs();
    if (!g_stepStarted) {
        g_stepStarted = true;
        g_stepFrames = 0;
        g_stepTicks = g_game.ticks ? g_game.ticks() : 0;
        g_stepShots = g_hooks.savedShots ? g_hooks.savedShots() : 0;
        g_held = 0;
        g_stepMs = now;
        g_clickPhase = 0;
        // Asked here, not earlier: a game may present (a loading picture) before the output thread exists.
        if ((s.op == Op::Shot || s.op == Op::Report) && g_hooks.canShoot && !g_hooks.canShoot()) {
            core_log("AUTORUN: note: present is not display or cap60 (no output thread): %s cannot be taken",
                     s.op == Op::Shot ? "a shot" : "a report");
            g_hooks.requestShot = nullptr;
            g_hooks.requestReport = nullptr;
        }
        if (s.op == Op::Shot && g_hooks.requestShot) {
            g_hooks.requestShot();
        }
        if (s.op == Op::Report && g_hooks.requestReport) {
            g_hooks.requestReport();
        }
    }
    ++g_stepFrames;
    switch (s.op) {
    case Op::WaitScreen:
        g_held = g_game.screen && g_game.screen() == s.value ? g_held + 1 : 0;
        return g_held >= kHoldFrames;
    case Op::WaitFrames:
        return g_stepFrames > s.value;
    case Op::WaitMs:
        return now - g_stepMs >= static_cast<unsigned long>(s.value);
    case Op::WaitTicks:
        return g_game.ticks && g_game.ticks() - g_stepTicks >= s.value;
    case Op::Shot:
    case Op::Report:
        if (g_hooks.savedShots && g_hooks.savedShots() > g_stepShots) {
            return true;
        }
        if (now - g_stepMs > kShotWaitMs) {
            Finish("error", "the picture was not saved in time");
            Quit("error");
        }
        return false;
    case Op::Quit:
        Quit("script");
        return true;
    case Op::Action: {
        char why[200] = "the game layer has no actions";
        if (!g_game.action || !g_game.action(s.name.c_str(), why, sizeof(why))) {
            char buf[260];
            std::snprintf(buf, sizeof(buf), "game %s cannot be done: %s", s.name.c_str(), why);
            Finish("error", buf);
            Quit("error");
            return false;
        }
        return true;
    }
    case Op::Click:
    case Op::RClick:
    case Op::Drag:
        return RunClick(s, now);
    case Op::ReimplScan: {
        std::vector<std::string> words;
        std::size_t i = 0;
        while (i < s.name.size()) {
            const std::size_t e = s.name.find(' ', i);
            const std::string w = s.name.substr(i, e == std::string::npos ? std::string::npos : e - i);
            if (!w.empty()) {
                words.push_back(w);
            }
            i = e == std::string::npos ? s.name.size() : e + 1;
        }
        std::string why = "this build has no replaced functions";
        if (!g_scanHooks.start || !g_scanHooks.start(words, &why)) {
            Finish("error", ("reimpl scan cannot be started: " + why).c_str());
            Quit("error");
            return false;
        }
        return true;
    }
    case Op::WaitScan: {
        const char *state = g_scanHooks.state ? g_scanHooks.state() : "off";
        if (std::strcmp(state, "running") == 0) {
            g_scanHooks.step(20);
            state = g_scanHooks.state();
        }
        if (std::strcmp(state, "done") == 0) {
            return true;
        }
        if (std::strcmp(state, "running") != 0) {
            char buf[120];
            std::snprintf(buf, sizeof(buf), "wait scan: the scan is %s", state);
            Finish("error", buf);
            Quit("error");
        }
        return false;
    }
    case Op::WaitTrace: {
        const char *state = core::diag::trace::State();
        if (std::strcmp(state, "done") == 0) {
            return true;
        }
        if (std::strcmp(state, "waiting") != 0 && std::strcmp(state, "recording") != 0) {
            char buf[120];
            std::snprintf(buf, sizeof(buf), "wait trace: the trace is %s", state);
            Finish("error", buf);
            Quit("error");
        }
        return false;
    }
    case Op::WaitGame: {
        char why[200] = "the game layer has no conditions";
        const int r = g_game.wait ? g_game.wait(s.name.c_str(), why, sizeof(why)) : -1;
        if (r > 0) {
            return true;
        }
        if (r < 0) {
            char buf[260];
            std::snprintf(buf, sizeof(buf), "wait game %s: never: %s", s.name.c_str(), why);
            Finish("error", buf);
            Quit("error");
        }
        return false;
    }
    }
    return true;
}

// While a tick trace records, or a "wait game" step waits: a screen other than the city (a city message stops the
// ticks) gets a right click once it has stayed kTraceOffCityFrames frames, held kClickFrames frames. Counted in frames
// only (never in ms), so that two runs click at the same frame; with a trace each step is an event in the trace.
constexpr long kTraceOffCityFrames = 30;
long g_offCity = 0;
int g_traceClick = 0; // 0 none, 1 right button pressed, 2 left button pressed (trace click), 3 left released
int g_rightThisTime = 0; // right clicks since the screen left the city (or since the last left click)
int g_clicksThisTime = 0; // all clicks since the screen left the city
long g_traceClickFrames = 0;
unsigned long g_traceClickMs = 0; // when the step of the click under way began (a wait only: see below)
long g_traceClicks = 0;
bool g_wasInCity = false;
long g_leftX = 0, g_leftY = 0; // where the left click under way was pressed
constexpr int kWaitClicks = 20; // a "wait game" step gives up when a screen stays after this many clicks

void TraceMessages()
{
    namespace tr = core::diag::trace;
    if (!g_game.screen) {
        return;
    }
    const bool city = g_game.screen() == g_game.cityScreen;
    const bool tracing = tr::Recording() && std::strcmp(tr::State(), "recording") == 0;
    const bool waiting = g_step < g_script.steps.size() && g_script.steps[g_step].op == Op::WaitGame;
    if (!tracing && !waiting && g_traceClick == 0) { // a click under way is finished first (its button released)
        g_wasInCity = city; // from the first tick recorded on, or the wait's start (not while the game loads)
        g_offCity = 0;
        return;
    }
    if (city != g_wasInCity && tracing) {
        tr::Note(city ? tr::Event::BackInCity : tr::Event::LeftCity);
    }
    g_wasInCity = city;
    if (g_traceClick != 0) { // a click under way: released kClickFrames frames after it was pressed
        // A trace counts frames only; a wait also lets kClickMs pass, as a click step does: while a message is open
        // the frames can come so fast that the game would not see the button held.
        if (++g_traceClickFrames >= kClickFrames && (tracing || g_hooks.nowMs() - g_traceClickMs >= kClickMs)) {
            g_traceClickFrames = 0;
            g_traceClickMs = g_hooks.nowMs();
            if (g_traceClick == 3) { // the left button released kClickFrames frames ago, where it was pressed (the
                                     // game sees a click by comparing frames): the mouse back where it is held
                if (g_hooks.sendMouse) {
                    g_hooks.sendMouse(WM_MOUSEMOVE, 0, g_mouseX, g_mouseY);
                }
                g_traceClick = 0;
            }
            else if (g_traceClick == 2) {
                if (g_hooks.sendMouse) {
                    g_hooks.sendMouse(WM_LBUTTONUP, 0, g_leftX, g_leftY);
                }
                g_traceClick = 3;
            }
            else {
                if (g_hooks.sendMouse) {
                    g_hooks.sendMouse(WM_RBUTTONUP, 0, g_mouseX, g_mouseY);
                }
                g_traceClick = 0;
            }
            g_offCity = 0;
        }
        return;
    }
    if (!tracing && !waiting) { // the click that was under way is done
        g_offCity = 0;
        return;
    }
    if (city) {
        g_offCity = 0;
        g_rightThisTime = 0;
        g_clicksThisTime = 0;
        return;
    }
    if (++g_offCity < kTraceOffCityFrames) {
        return;
    }
    ++g_traceClicks;
    bool left = false; // two right clicks did not close it: a left click at the script's or the game layer's point
    if (g_rightThisTime >= 2) {
        if (tracing && g_script.traceClick) {
            left = true;
            g_leftX = g_script.traceClickX;
            g_leftY = g_script.traceClickY;
        }
        else if (tracing && g_script.traceClickGame && g_game.messageClick) {
            // The game layer reads the button from the game's memory at this frame: the same state gives the same
            // point in two runs. None for this screen: the right clicks go on.
            left = g_game.messageClick(&g_leftX, &g_leftY);
        }
        else if (!tracing && g_game.messageClick) {
            left = g_game.messageClick(&g_leftX, &g_leftY);
        }
    }
    if (!tracing && g_clicksThisTime >= kWaitClicks) { // nothing closes it: no use waiting for the timeout
        char why[160];
        std::snprintf(why, sizeof(why), "wait game: screen 0x%02x stayed after %d clicks (%s)", g_game.screen(),
                      g_clicksThisTime, g_game.messageClick ? "right, and left where the game layer had a point" :
                                                              "right; the game layer gives no point to left-click");
        LogGameState(why);
        Finish("error", why);
        Quit("error");
        return;
    }
    if (g_traceClicks <= 20 || g_traceClicks % 100 == 0) {
        char what[200];
        char at[64] = "";
        if (left) {
            std::snprintf(at, sizeof(at), " at the %s point (%ld, %ld)",
                          tracing && g_script.traceClick ? "script's" : "game's", g_leftX, g_leftY);
        }
        std::snprintf(what, sizeof(what), "%s: %s click%s (screen 0x%02x for %ld frames)", tracing ? "trace" : "wait game",
                      left ? "left" : "right", at, g_game.screen(), g_offCity);
        LogGameState(what);
    }
    if (tracing) {
        tr::Note(left ? tr::Event::LeftClick : tr::Event::RightClick);
    }
    if (g_hooks.sendMouse) {
        if (left) {
            g_hooks.sendMouse(WM_MOUSEMOVE, 0, g_leftX, g_leftY);
            g_hooks.sendMouse(WM_LBUTTONDOWN, MK_LBUTTON, g_leftX, g_leftY);
        }
        else {
            g_hooks.sendMouse(WM_RBUTTONDOWN, MK_RBUTTON, g_mouseX, g_mouseY);
        }
    }
    g_rightThisTime = left ? 0 : g_rightThisTime + 1;
    ++g_clicksThisTime;
    g_traceClick = left ? 2 : 1;
    g_traceClickFrames = 0;
    g_traceClickMs = g_hooks.nowMs();
}

void FrameGuarded(void *)
{
    ++g_frames;
    if (std::strcmp(g_state, "running") != 0) {
        return;
    }
    if (g_watchStage.load() != 0) { // the watchdog took over while the game was in a loop of its own
        g_state = "timeout";
        return;
    }
    g_watchLastFrame = g_hooks.nowMs();
    if (g_firstFrame) {
        g_firstFrame = false;
        const unsigned long now = g_hooks.nowMs();
        core_log("AUTORUN: first game frame, %lu ms after the start; the timeout counts from here", now - g_startMs);
        g_startMs = now;
        g_watchStart = now;
        g_watchTimeoutMs = static_cast<unsigned long>(g_script.timeoutSeconds) * 1000ul;
        g_watchRunning = true;
        long w = 0, h = 0;
        if (g_hooks.holdMouse && g_hooks.modeSize && g_hooks.modeSize(&w, &h)) {
            g_mouseX = w / 2;
            g_mouseY = h / 2;
            g_hooks.holdMouse(true, g_mouseX, g_mouseY);
            g_mouseHeld = true;
            core_log("AUTORUN: the mouse is held at mode (%ld,%ld) of %ldx%ld; the real mouse does not reach the game "
                     "until the script ends",
                     g_mouseX, g_mouseY, w, h);
        }
    }
    if (g_hooks.nowMs() - g_startMs > static_cast<unsigned long>(g_script.timeoutSeconds) * 1000ul) {
        Finish("timeout", "the script took longer than its timeout");
        Quit("timeout");
        return;
    }
    TraceMessages();
    while (g_step < g_script.steps.size()) {
        const Step &s = g_script.steps[g_step];
        if (!RunStep(s)) {
            return;
        }
        if (std::strcmp(g_state, "running") != 0) {
            return;
        }
        core_log("AUTORUN: step %u of %u done: %s (frame %ld, %lu ms)", static_cast<unsigned>(g_step + 1),
                 static_cast<unsigned>(g_script.steps.size()), s.text.c_str(), g_frames, g_hooks.nowMs() - g_startMs);
        ++g_step;
        g_stepStarted = false;
        if (s.op != Op::Shot && s.op != Op::Report && s.op != Op::Quit) {
            return; // the next wait starts with the next frame
        }
    }
    g_state = "done";
    g_watchRunning = false;
    ReleaseMouse();
    core_log("AUTORUN: done: all %u steps (%ld frames, %lu ms)", static_cast<unsigned>(g_script.steps.size()), g_frames,
             g_hooks.nowMs() - g_startMs);
    core::diag::background::LogSummary();
}

} // namespace

bool Parse(const char *text, int mainMenuScreen, int cityScreen, Script *out, std::string *error, const char *actions,
           const char *waits)
{
    auto listed = [](const char *names, const std::string &name) {
        const std::string list = std::string(" ") + (names ? names : "") + " ";
        return list.find(" " + name + " ") != std::string::npos;
    };
    auto known = [&](const std::string &name) { return listed(actions, name); };
    out->steps.clear();
    out->timeoutSeconds = 120;
    out->trace = core::diag::trace::Config{};
    out->traceClick = false;
    out->traceClickX = out->traceClickY = 0;
    out->traceClickGame = false;
    int lineNo = 0;
    const char *p = text;
    while (*p) {
        const char *e = std::strchr(p, '\n');
        std::string line = e ? std::string(p, e) : std::string(p);
        p = e ? e + 1 : p + line.size();
        ++lineNo;
        const std::size_t c = line.find(';');
        if (c != std::string::npos) {
            line.resize(c);
        }
        line = Trim(line);
        if (line.empty()) {
            continue;
        }
        std::vector<std::string> w;
        std::size_t i = 0;
        while (i < line.size()) {
            while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) {
                ++i;
            }
            const std::size_t b = i;
            while (i < line.size() && line[i] != ' ' && line[i] != '\t') {
                ++i;
            }
            if (i > b) {
                w.push_back(line.substr(b, i - b));
            }
        }
        Step s{Op::Quit, 0, line};
        long n = 0;
        bool ok = true;
        if (w[0] == "wait" && w.size() == 2 && w[1] == "main_menu") {
            s.op = Op::WaitScreen, s.value = mainMenuScreen;
        }
        else if (w[0] == "wait" && w.size() == 2 && w[1] == "city") {
            s.op = Op::WaitScreen, s.value = cityScreen;
        }
        else if (w[0] == "wait" && w.size() == 3 && w[1] == "screen" && Number(w[2], &n)) {
            s.op = Op::WaitScreen, s.value = n;
        }
        else if (w[0] == "wait" && w.size() == 3 && w[1] == "frames" && Number(w[2], &n)) {
            s.op = Op::WaitFrames, s.value = n;
        }
        else if (w[0] == "wait" && w.size() == 3 && w[1] == "ms" && Number(w[2], &n)) {
            s.op = Op::WaitMs, s.value = n;
        }
        else if (w[0] == "wait" && w.size() == 3 && w[1] == "ticks" && Number(w[2], &n)) {
            s.op = Op::WaitTicks, s.value = n;
        }
        else if (w[0] == "shot" && w.size() == 1) {
            s.op = Op::Shot;
        }
        else if (w[0] == "report" && w.size() == 1) {
            s.op = Op::Report;
        }
        else if (w[0] == "quit" && w.size() == 1) {
            s.op = Op::Quit;
        }
        else if (w[0] == "game" && w.size() == 2 && known(w[1])) {
            s.op = Op::Action, s.name = w[1];
        }
        else if (w[0] == "click" && w.size() == 3 && Number(w[1], &s.x) && Number(w[2], &s.y)) {
            s.op = Op::Click;
        }
        else if (w[0] == "click" && w.size() == 4 && w[1] == "dialog" && Number(w[2], &s.x) && Number(w[3], &s.y)) {
            s.op = Op::Click, s.dialog = true;
        }
        else if (w[0] == "drag" && w.size() == 5 && Number(w[1], &s.x) && Number(w[2], &s.y) && Number(w[3], &s.toX) &&
                 Number(w[4], &s.toY)) {
            s.op = Op::Drag;
        }
        else if (w[0] == "rclick" && w.size() == 1) {
            s.op = Op::RClick, s.x = -1;
        }
        else if (w[0] == "rclick" && w.size() == 3 && Number(w[1], &s.x) && Number(w[2], &s.y)) {
            s.op = Op::RClick;
        }
        else if (w[0] == "timeout" && w.size() == 2 && Number(w[1], &n) && n > 0) {
            out->timeoutSeconds = n;
            continue;
        }
        else if (w[0] == "wait" && w.size() == 2 && w[1] == "trace") {
            s.op = Op::WaitTrace;
        }
        else if (w[0] == "wait" && w.size() == 2 && w[1] == "scan") {
            s.op = Op::WaitScan;
        }
        else if (w[0] == "wait" && w.size() == 3 && w[1] == "game" && listed(waits, w[2])) {
            s.op = Op::WaitGame, s.name = w[2];
        }
        else if (w[0] == "reimpl" && w.size() >= 3 && w[1] == "scan") {
            s.op = Op::ReimplScan;
            for (std::size_t k = 2; k < w.size(); ++k) {
                s.name += (k > 2 ? " " : "") + w[k];
            }
        }
        else if (w[0] == "trace" && w.size() == 4 && w[1] == "click" && !out->traceClick && !out->traceClickGame &&
                 Number(w[2], &out->traceClickX) && Number(w[3], &out->traceClickY)) {
            out->traceClick = true;
            continue;
        }
        else if (w[0] == "trace" && w.size() == 3 && w[1] == "click" && w[2] == "game" && !out->traceClick &&
                 !out->traceClickGame) {
            out->traceClickGame = true;
            continue;
        }
        else if (w[0] == "trace" && w.size() == 5 && w[1] == "poke") {
            core::diag::trace::Poke k{};
            long tick = 0, address = 0, value = 0;
            ok = Number(w[2], &tick) && Number(w[3], &address) && Number(w[4], &value) && value >= 1 && value <= 255;
            if (ok) {
                k.tick = tick;
                k.address = static_cast<unsigned long>(address);
                k.value = static_cast<unsigned>(value);
                out->trace.pokes.push_back(k);
                continue;
            }
        }
        else if (w[0] == "trace" && w.size() >= 2 && !out->trace.on) {
            ok = ParseTrace(w, &out->trace);
            if (ok) {
                continue;
            }
        }
        else {
            ok = false;
        }
        if (!ok) {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "line %d not understood: %s", lineNo, line.c_str());
            *error = buf;
            return false;
        }
        out->steps.push_back(s);
    }
    if (out->steps.empty()) {
        *error = "no steps";
        return false;
    }
    if ((!out->trace.pokes.empty() || out->traceClick || out->traceClickGame) && !out->trace.on) {
        *error = "trace poke or trace click without a trace line";
        return false;
    }
    return true;
}

void SetScanHooks(const ScanHooks &hooks)
{
    g_scanHooks = hooks;
}

bool StartWith(const Game &game, const char *scriptText, const Hooks &hooks)
{
    g_game = game;
    g_hooks = hooks;
    if (!g_hooks.nowMs) {
        g_hooks.nowMs = &RealNow;
    }
    std::string error;
    g_step = 0;
    g_stepStarted = false;
    g_frames = 0;
    g_quitAsked = false;
    g_firstFrame = true;
    g_watchRunning = false;
    g_watchStage = 0;
    g_watchLastFrame = 0;
    g_mouseHeld = false;
    g_mouseX = g_mouseY = 0;
    g_clickPhase = 0;
    g_offCity = 0;
    g_traceClick = 0;
    g_traceClicks = 0;
    g_rightThisTime = 0;
    g_clicksThisTime = 0;
    g_wasInCity = false;
    if (!Parse(scriptText, game.mainMenuScreen, game.cityScreen, &g_script, &error, game.actions, game.waits)) {
        g_on = false;
        g_state = "error";
        core_log("AUTORUN: error: the script: %s; the game runs as without it", error.c_str());
        return false;
    }
    if (g_script.traceClickGame && !game.messageClick) {
        g_on = false;
        g_state = "error";
        core_log("AUTORUN: error: the script: trace click game, but the game layer gives no message point; the game "
                 "runs as without it");
        return false;
    }
    g_on = true;
    g_state = "running";
    g_startMs = g_hooks.nowMs();
    core_log("AUTORUN: start: %u steps, timeout %ld s%s", static_cast<unsigned>(g_script.steps.size()),
             g_script.timeoutSeconds, g_script.trace.on ? "; a tick trace" : "");
    core::diag::trace::Configure(g_script.trace); // before the game layer's attach goes on (trace mode from frame 1)
    return true;
}

bool Start(const Game &game)
{
    // A trace run's runner pads the path with trailing spaces to one fixed length (trace.h, PaddedEnvPath).
    std::wstring script;
    if (!core::diag::trace::PaddedEnvPath(L"IMPRESSIONS_AUTORUN", &script)) {
        return false; // the normal case: a player's start
    }
    const wchar_t *path = script.c_str();
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        core_log("AUTORUN: error: the script %ls cannot be opened (error %lu); the game runs as without it", path,
                 GetLastError());
        g_state = "error";
        return false;
    }
    std::string text;
    char buf[4096];
    DWORD got = 0;
    while (ReadFile(f, buf, sizeof(buf), &got, nullptr) && got > 0 && text.size() < 65536) {
        text.append(buf, got);
    }
    CloseHandle(f);
    core_log("AUTORUN: script %ls (%u bytes)", path, static_cast<unsigned>(text.size()));
    return StartWith(game, text.c_str(),
                     Hooks{&RealNow, &OutputShot, &OutputReport, &OutputSaved, &OutputThreaded, &DisplayHold,
                           &DisplaySend, &DisplayModeSize});
}

void Frame()
{
    // An action can open a loop of the game's own (a message box) whose frames come here again: the step is still being
    // done, and doing it again would open another box in every frame.
    static bool inFrame = false;
    if (!g_on || inFrame) {
        return;
    }
    inFrame = true;
    const bool ok = Guarded(g_feature, &FrameGuarded, nullptr);
    inFrame = false;
    if (!ok) {
        g_on = false;
        g_state = "error";
        ReleaseMouse();
        core_log("AUTORUN: error: a fault in the autorun; its steps stop, the game goes on");
    }
}

void Watch()
{
    if (!g_watchRunning.load()) {
        return;
    }
    const unsigned long now = g_hooks.nowMs();
    const int stage = g_watchStage.load();
    if (stage == 0) {
        const unsigned long timeout = g_watchTimeoutMs.load();
        if (now - g_watchStart.load() < timeout + kWatchGraceMs || now - g_watchLastFrame.load() < kWatchGraceMs) {
            return; // within the timeout, or the game's frames still run (Frame ends it then)
        }
        char state[200] = "";
        if (g_game.describe) {
            g_game.describe(state, sizeof(state));
        }
        core_log("AUTORUN: timeout (watchdog): no game frame for %lu ms; the game is in a loop of its own (%s). A "
                 "screenshot of where it stopped, then the game is ended",
                 now - g_watchLastFrame.load(), state[0] ? state : "no state from the game layer");
        g_watchShotAsked = now;
        g_watchShotsBefore = g_hooks.savedShots ? g_hooks.savedShots() : 0;
        if (g_hooks.requestShot) {
            g_hooks.requestShot();
        }
        g_watchStage = 1;
        return;
    }
    if (stage == 1) {
        const bool saved = g_hooks.savedShots && g_hooks.savedShots() > g_watchShotsBefore;
        if (!saved && now - g_watchShotAsked < kShotWaitMs) {
            return;
        }
        core_log("AUTORUN: quit (watchdog%s)", saved ? "" : "; the screenshot was not saved");
        g_watchStage = 2;
        g_watchRunning = false;
        if (g_game.quit) {
            g_game.quit(); // a flag the game's own loops read (its main loop and its dialog loop)
        }
    }
}

bool Active()
{
    return g_on && std::strcmp(g_state, "running") == 0;
}

bool Requested()
{
    return GetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN", nullptr, 0) != 0;
}

bool IntroRequested()
{
    wchar_t v[16];
    const DWORD n = GetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN_INTRO", v, 16);
    return n > 0 && n < 16 && _wcsicmp(v, L"play") == 0;
}

const char *State()
{
    return g_state;
}

} // namespace core::diag::autorun
