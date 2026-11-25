// Unattended runs that do not take the desktop (background.h).
#include "core/diag/background.h"

#include "core/log.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace core::diag::background {
namespace {

bool g_read = false;
bool g_autorun = false;
How g_how = How::Off;
std::atomic<bool> g_on{false};
char g_badValue[48] = ""; // IMPRESSIONS_BACKGROUND's value when it is none of off, on, hidden
void (*g_refuse)(const char *why) = nullptr; // the offline test's (nullptr: end the process)

std::atomic<HWND> g_window{nullptr};
std::atomic<bool> g_silenced{false};

std::atomic<long> g_polls[static_cast<int>(Input::Count)];
std::atomic<long> g_blocked[static_cast<int>(Input::Count)];
std::atomic<long> g_problems[static_cast<int>(Problem::Count)];
std::atomic<long> g_problemLogs{0};
constexpr long kProblemLogs = 20;

const char *const kInputNames[] = {"exe keys", "arrow keys", "shot keys", "middle button", "other keys",
                                   "key state", "key messages", "mouse messages"};
const char *const kInputIds[] = {"exe_keys", "arrow_keys", "shot_keys", "middle_button", "other_keys",
                                 "key_state", "key_messages", "mouse_messages"};
const char *const kProblemNames[] = {"window activated", "display changed", "device lost", "window made early",
                                     "window visible"};

// The window's state (every unattended run). -1: not known yet.
std::atomic<int> g_createdInFront{-1}, g_attachedInFront{-1}, g_firstTickInFront{-1};
std::atomic<bool> g_everGained{false}, g_lost{false};
char g_lostWhat[64] = "";
std::atomic<long> g_lossDropped{0}; // background: messages of losing the focus kept from the game

void Refuse(const char *why)
{
    core_log("background: REFUSED: %s (the game is ended before its window is made; nothing runs in front)", why);
    if (g_refuse) {
        g_on = false;
        g_refuse(why);
        return;
    }
    core_log_close();
    ExitProcess(3);
}

void TrimInto(const wchar_t *v, char *out, std::size_t size)
{
    std::size_t n = std::wcslen(v);
    while (n > 0 && (v[n - 1] == L' ' || v[n - 1] == L'\t')) {
        --n;
    }
    std::size_t i = 0;
    for (; i < n && i + 1 < size; ++i) {
        out[i] = v[i] < 0x80 ? static_cast<char>(v[i]) : '?';
    }
    out[i] = 0;
}

// Power throttling (EcoQoS) and the timer resolution Windows may ignore for a process with no visible window: both
// off for this process. Only its speed depends on them (the trace's ticks follow frames, not time).
void NoThrottling()
{
    struct PowerThrottling { // PROCESS_POWER_THROTTLING_STATE
        ULONG version, controlMask, stateMask;
    };
    constexpr int kProcessPowerThrottling = 4;                        // PROCESS_INFORMATION_CLASS
    constexpr ULONG kExecutionSpeed = 0x1, kIgnoreTimerResolution = 0x4; // PROCESS_POWER_THROTTLING_*
    using Set_fn = BOOL(WINAPI *)(HANDLE, int, LPVOID, DWORD);
    auto set = reinterpret_cast<Set_fn>(
        reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetProcessInformation")));
    if (!set) {
        core_log("background: Windows has no SetProcessInformation: power throttling left to Windows");
        return;
    }
    PowerThrottling s{1, kExecutionSpeed | kIgnoreTimerResolution, 0};
    if (set(GetCurrentProcess(), kProcessPowerThrottling, &s, sizeof(s))) {
        core_log("background: power throttling and the ignored timer resolution off for this process");
        return;
    }
    const DWORD err = GetLastError();
    s.controlMask = kExecutionSpeed; // Windows 10 knows only this one
    const bool ok = set(GetCurrentProcess(), kProcessPowerThrottling, &s, sizeof(s)) != 0;
    core_log("background: power throttling off for this process: %s (both: error %lu)", ok ? "speed only" : "failed",
             err);
}

} // namespace

void ReadEnvironment()
{
    if (g_read) {
        return;
    }
    g_read = true;
    g_autorun = GetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN", nullptr, 0) != 0;
    if (!g_autorun) {
        return; // a player's run: nothing of this is read
    }
    // The runner pads every variable of a trace run to one length (hundreds of characters): the buffer is as large as
    // the trace's own.
    constexpr DWORD kChars = 1024;
    static wchar_t v[kChars];
    v[0] = 0;
    const DWORD n = GetEnvironmentVariableW(L"IMPRESSIONS_BACKGROUND", v, kChars);
    if (n == 0) {
        return; // not asked for (a run in front without the variable)
    }
    char value[48];
    if (n >= kChars) {
        std::snprintf(value, sizeof(value), "(longer than %lu characters)", static_cast<unsigned long>(kChars - 1));
    }
    else {
        TrimInto(v, value, sizeof(value));
    }
    if (std::strcmp(value, "off") == 0) {
        return;
    }
    if (std::strcmp(value, "on") == 0) {
        g_how = How::Cloaked;
    }
    else if (std::strcmp(value, "hidden") == 0) {
        g_how = How::Hidden;
    }
    else {
        std::snprintf(g_badValue, sizeof(g_badValue), "%s", value);
        g_how = How::Cloaked; // refused in Start
    }
    g_on = true;
}

bool Autorun()
{
    return g_autorun;
}

bool On()
{
    return g_on.load(std::memory_order_relaxed);
}

How Mode()
{
    return On() ? g_how : How::Off;
}

void Start(bool gameSupports, bool emulatedBackend, bool outputThread)
{
    if (!On()) {
        return;
    }
    char why[160];
    if (g_badValue[0]) {
        std::snprintf(why, sizeof(why), "IMPRESSIONS_BACKGROUND is \"%s\" (off, on or hidden)", g_badValue);
        Refuse(why);
        return;
    }
    if (!gameSupports) {
        Refuse("this game does not support the background mode");
        return;
    }
    if (!emulatedBackend) {
        Refuse("the display back end is not the emulated one ([video] backend)");
        return;
    }
    if (!outputThread) {
        Refuse("frames are drawn on the game thread ([video] present = original), not on our output thread");
        return;
    }
    core_log("background: on (the window %s, never activated; sound at volume 0; the keyboard and mouse kept from "
             "the game)", g_how == How::Hidden ? "never shown" : "cloaked");
    NoThrottling();
}

void RefuseIfOn(const char *why)
{
    if (On()) {
        Refuse(why);
    }
}

void NoteSilenced()
{
    g_silenced = true;
}

bool Silenced()
{
    return g_silenced.load();
}

void SetGameWindow(HWND hwnd)
{
    g_window = hwnd;
}

HWND GameWindow()
{
    return g_window.load();
}

void NotePoll(Input kind)
{
    g_polls[static_cast<int>(kind)].fetch_add(1, std::memory_order_relaxed);
}

void NoteBlocked(Input kind)
{
    g_blocked[static_cast<int>(kind)].fetch_add(1, std::memory_order_relaxed);
}

long Blocked(Input kind)
{
    return g_blocked[static_cast<int>(kind)].load();
}

Input KindOfPoll(bool fromExe, int vk)
{
    if (fromExe) {
        return Input::ExeKeys;
    }
    if (vk >= VK_LEFT && vk <= VK_DOWN) {
        return Input::ArrowKeys;
    }
    if (vk == VK_F11 || vk == VK_F12) {
        return Input::ShotKeys;
    }
    if (vk == VK_MBUTTON) {
        return Input::MiddleButton;
    }
    return Input::OtherKeys;
}

void NoteProblem(Problem p, const char *detail)
{
    g_problems[static_cast<int>(p)].fetch_add(1);
    if (g_problemLogs.fetch_add(1) < kProblemLogs) {
        core_log("background: problem: %s%s%s (this run is not used for a comparison)",
                 kProblemNames[static_cast<int>(p)], detail && detail[0] ? ": " : "", detail ? detail : "");
    }
}

long Problems()
{
    long n = 0;
    for (const auto &p : g_problems) {
        n += p.load();
    }
    return n;
}

Decision Classify(unsigned m, unsigned long w, long, bool autorun, bool on, bool sentByUs)
{
    Decision d;
    if (!autorun) {
        return d;
    }
    const bool key = (m >= WM_KEYFIRST && m <= WM_KEYLAST) || m == WM_HOTKEY;
    const bool mouse = (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) || m == WM_MOUSEHWHEEL;
    if (key && !sentByUs) {
        d.pass = Pass::Drop;
        d.blocked = Input::KeyMessages;
        return d;
    }
    if (mouse && !sentByUs) {
        d.pass = Pass::Drop;
        d.blocked = Input::MouseMessages;
        return d;
    }
    switch (m) {
    case WM_ACTIVATEAPP:
        (w != 0 ? d.gained : d.lost) = true;
        break;
    case WM_ACTIVATE:
        (LOWORD(w) == WA_INACTIVE || HIWORD(w) != 0 ? d.lost : d.gained) = true;
        break;
    case WM_KILLFOCUS:
        d.lost = true;
        break;
    case WM_SETFOCUS:
        d.gained = true;
        break;
    case WM_SIZE:
        d.lost = w == SIZE_MINIMIZED;
        break;
    default:
        break;
    }
    if (!on) {
        return d;
    }
    if (d.lost && m != WM_SIZE) {
        d.pass = Pass::Drop; // the game stops when it loses the activation or the focus: it never learns of it
    }
    else if (d.lost || d.gained) {
        d.problem = true; // minimized, or activated: Windows showed or let someone reach the window
    }
    else if (m == WM_DISPLAYCHANGE && !sentByUs) {
        d.problem = true;
    }
    return d;
}

void NoteCreated(bool inFront)
{
    g_createdInFront = inFront ? 1 : 0;
}

void NoteAttached(bool inFront)
{
    g_attachedInFront = inFront ? 1 : 0;
}

void NoteMessage(const Decision &d, unsigned message)
{
    if (d.gained) {
        g_everGained = true;
    }
    if (d.lost) {
        if (!g_lost.exchange(true)) {
            std::snprintf(g_lostWhat, sizeof(g_lostWhat), "%s",
                          message == WM_ACTIVATEAPP ? "WM_ACTIVATEAPP (deactivated)"
                          : message == WM_ACTIVATE  ? "WM_ACTIVATE (inactive or minimized)"
                          : message == WM_KILLFOCUS ? "WM_KILLFOCUS"
                                                    : "minimized");
        }
        if (d.pass == Pass::Drop) {
            g_lossDropped.fetch_add(1);
        }
    }
    if (d.problem) {
        char what[48];
        std::snprintf(what, sizeof(what), "message 0x%04x", message);
        NoteProblem(message == WM_DISPLAYCHANGE ? Problem::DisplayChange : Problem::Activated, what);
    }
}

std::atomic<int> g_inFrontForTest{-1}; // the offline test's answer (-1: Windows')

bool InFront()
{
    if (g_inFrontForTest.load() >= 0) {
        return g_inFrontForTest.load() == 1;
    }
    const HWND w = g_window.load();
    return w && GetForegroundWindow() == w && !IsIconic(w);
}

void NoteFirstTick()
{
    if (g_firstTickInFront.load() < 0) {
        g_firstTickInFront = InFront() ? 1 : 0;
    }
}

bool ForegroundVerified()
{
    // A run without a trace has no first tick (-1): the window's creation, the subclass and the end decide then. A
    // trace's first tick, once noted, must have been in front.
    return !On() && g_createdInFront.load() == 1 && g_attachedInFront.load() == 1 && g_firstTickInFront.load() != 0 &&
           !g_lost.load() && InFront();
}

std::string WindowState()
{
    char s[200];
    if (g_createdInFront.load() < 0) {
        return "no game window seen";
    }
    if (ForegroundVerified()) {
        return "in front all the time (foreground verified)";
    }
    if (g_lost.load()) {
        std::snprintf(s, sizeof(s), "lost the focus (first: %s)%s", g_lostWhat,
                      g_createdInFront.load() == 1 ? "; in front when it was made" : "");
        return s;
    }
    if (!g_everGained.load() && g_createdInFront.load() == 0 && !InFront()) {
        return "never activated";
    }
    std::snprintf(s, sizeof(s), "not verified in front: when made %s, at the subclass %s, at the first tick %s, now %s",
                  g_createdInFront.load() == 1 ? "yes" : "no", g_attachedInFront.load() == 1 ? "yes" : "no",
                  g_firstTickInFront.load() == 1 ? "yes" : g_firstTickInFront.load() == 0 ? "no" : "-",
                  InFront() ? "yes" : "no");
    return s;
}

std::string TailJson()
{
    std::string s = std::string("{\"window\":\"") + (On() ? "background" : "foreground") + "\"";
    s += ",\"background_problems\":" + std::to_string(Problems()) + ",\"background_blocked\":{";
    for (int i = 0; i < static_cast<int>(Input::Count); ++i) {
        s += std::string(i ? "," : "") + "\"" + kInputIds[i] + "\":" + std::to_string(g_blocked[i].load());
    }
    s += std::string("},\"foreground_verified\":") + (ForegroundVerified() ? "true" : "false") + "}";
    return s;
}

void LogSummary()
{
    const char *prefix = On() ? "background" : "AUTORUN";
    char line[600];
    int at = std::snprintf(line, sizeof(line), "%s: blocked:", prefix);
    for (int i = 0; i < static_cast<int>(Input::Count) && at < static_cast<int>(sizeof(line)); ++i) {
        at += std::snprintf(line + at, sizeof(line) - at, "%s %s %ld (polls %ld)", i ? "," : "", kInputNames[i],
                            g_blocked[i].load(), g_polls[i].load());
    }
    core_log("%s", line);
    core_log("%s: window: %s", prefix, WindowState().c_str());
    if (On()) {
        core_log("background: problems: %ld; messages of losing the focus kept from the game: %ld", Problems(),
                 g_lossDropped.load());
    }
}

void SetForTest(bool autorun, How how, void (*refuse)(const char *why))
{
    g_read = true;
    g_autorun = autorun;
    g_how = how;
    g_on = autorun && how != How::Off;
    g_badValue[0] = 0;
    g_refuse = refuse;
    for (auto &p : g_polls) {
        p = 0;
    }
    for (auto &b : g_blocked) {
        b = 0;
    }
    for (auto &p : g_problems) {
        p = 0;
    }
    g_createdInFront = -1;
    g_attachedInFront = -1;
    g_firstTickInFront = -1;
    g_everGained = false;
    g_lost = false;
    g_lostWhat[0] = 0;
    g_lossDropped = 0;
    g_silenced = false;
    g_window = nullptr;
    g_inFrontForTest = -1;
}

void SetInFrontForTest(int inFront)
{
    g_inFrontForTest = inFront;
}

void ReadEnvironmentForTest()
{
    g_read = false;
    g_autorun = false;
    g_how = How::Off;
    g_on = false;
    g_badValue[0] = 0;
    ReadEnvironment();
}

} // namespace core::diag::background
