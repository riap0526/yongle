// Offline test of core/diag/background (the smoke test's background mode and the input kept from the game in every
// unattended run). Not the game.
//   Without a script nothing is on; IMPRESSIONS_BACKGROUND alone is not read; with both: on, its value with the
//   runner's padding read as written, another value refused.
//   Start refuses a game layer without support, another display back end, frames on the game thread.
//   The window subclass's decisions: key and real mouse messages dropped in every unattended run (the script's own
//   mouse not); in the background mode the messages of losing the activation or focus dropped, an activation, a
//   minimize and Windows' display change counted as problems; in front only recorded.
//   The window's state: never activated, lost, the counts and the trace's end record.
//   With the DLL (its path the first argument; a child process each, its log read): no variables, a window made: no
//   background hook and no "background:" line; both variables and a bad value: refused (exit code 3) before any
//   window; both and "on": refused before the window is shown (no master volume in this process, or a game without
//   support), the window never visible.
#include "core/diag/background.h"
#include "core/log.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace bg = core::diag::background;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-84s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

std::string g_refused;
void Refused(const char *why)
{
    g_refused = why;
}

void Env(const wchar_t *autorun, const wchar_t *background)
{
    SetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN", autorun);
    SetEnvironmentVariableW(L"IMPRESSIONS_BACKGROUND", background);
}

void TestEnvironment()
{
    bg::SetForTest(false, bg::How::Off, &Refused);
    Env(nullptr, nullptr);
    bg::ReadEnvironmentForTest();
    Check(!bg::Autorun() && !bg::On(), "no variables: no unattended run, no background mode");
    Env(nullptr, L"on");
    bg::ReadEnvironmentForTest();
    Check(!bg::Autorun() && !bg::On(), "IMPRESSIONS_BACKGROUND=on without a script: not read");
    Env(L"C:\\x\\script.txt", nullptr);
    bg::ReadEnvironmentForTest();
    Check(bg::Autorun() && !bg::On(), "a script without IMPRESSIONS_BACKGROUND: input kept, in front");
    Env(L"C:\\x\\script.txt", L"off                    ");
    bg::ReadEnvironmentForTest();
    Check(bg::Autorun() && !bg::On() && bg::Mode() == bg::How::Off, "\"off\" with the runner's padding: in front");
    Env(L"C:\\x\\script.txt", L"on                     ");
    bg::ReadEnvironmentForTest();
    Check(bg::On() && bg::Mode() == bg::How::Cloaked, "\"on\" with the padding: the background mode, cloaked");
    // As the runner gives it: "NAME=value" padded with spaces to 400 characters.
    std::wstring padded = L"on";
    padded.resize(400 - 22 - 1, L' ');
    Env(L"C:\\x\\script.txt", padded.c_str());
    bg::ReadEnvironmentForTest();
    Check(bg::On() && bg::Mode() == bg::How::Cloaked, "\"on\" padded as the runner does (377 characters): on");
    padded = L"off";
    padded.resize(400 - 22 - 1, L' ');
    Env(L"C:\\x\\script.txt", padded.c_str());
    bg::ReadEnvironmentForTest();
    Check(bg::Autorun() && !bg::On(), "\"off\" padded as the runner does: in front");
    Env(L"C:\\x\\script.txt", L"hidden ");
    bg::ReadEnvironmentForTest();
    Check(bg::On() && bg::Mode() == bg::How::Hidden, "\"hidden\": the background mode, never shown");
    Env(L"C:\\x\\script.txt", L"yes");
    bg::ReadEnvironmentForTest();
    g_refused.clear();
    bg::Start(true, true, true);
    Check(g_refused.find("\"yes\"") != std::string::npos && !bg::On(), "another value: refused (and off)");
    Env(nullptr, nullptr);
}

void TestStart()
{
    struct Case {
        bool supports, emulated, thread;
        const char *refusal; // nullptr: not refused
        const char *what;
    } cases[] = {
        {true, true, true, nullptr, "a game with support, emulated, output thread: on"},
        {false, true, true, "does not support", "a game layer without support: refused"},
        {true, false, true, "back end", "the system back end: refused"},
        {true, true, false, "game thread", "frames on the game thread (present = original): refused"},
    };
    for (const Case &c : cases) {
        bg::SetForTest(true, bg::How::Cloaked, &Refused);
        g_refused.clear();
        bg::Start(c.supports, c.emulated, c.thread);
        const bool ok = c.refusal ? g_refused.find(c.refusal) != std::string::npos && !bg::On()
                                  : g_refused.empty() && bg::On();
        Check(ok, c.what);
    }
    bg::SetForTest(true, bg::How::Off, &Refused);
    g_refused.clear();
    bg::Start(false, false, false);
    bg::RefuseIfOn("a hook");
    Check(g_refused.empty(), "not asked for: never refused (whatever the game supports)");
    bg::SetForTest(true, bg::How::Cloaked, &Refused);
    bg::RefuseIfOn("the GetForegroundWindow hook is not installed");
    Check(g_refused.find("GetForegroundWindow") != std::string::npos && !bg::On(), "a background hook missing: refused");
}

void TestClassify()
{
    struct Case {
        unsigned m;
        unsigned long w;
        bool autorun, on, ours;
        bg::Pass pass;
        bool lost, gained, problem;
        bg::Input blocked;
        const char *what;
    } cases[] = {
        {WM_KEYDOWN, VK_LEFT, false, false, false, bg::Pass::Deliver, false, false, false, bg::Input::Count,
         "a player's run: a key message goes to the game"},
        {WM_KILLFOCUS, 0, false, false, false, bg::Pass::Deliver, false, false, false, bg::Input::Count,
         "a player's run: WM_KILLFOCUS goes to the game, nothing recorded"},
        {WM_KEYDOWN, VK_LEFT, true, false, false, bg::Pass::Drop, false, false, false, bg::Input::KeyMessages,
         "unattended, in front: WM_KEYDOWN dropped"},
        {WM_SYSKEYDOWN, VK_MENU, true, false, false, bg::Pass::Drop, false, false, false, bg::Input::KeyMessages,
         "unattended: WM_SYSKEYDOWN (Alt) dropped"},
        {WM_CHAR, 'r', true, true, false, bg::Pass::Drop, false, false, false, bg::Input::KeyMessages,
         "background: WM_CHAR dropped"},
        {WM_MOUSEMOVE, 0, true, false, false, bg::Pass::Drop, false, false, false, bg::Input::MouseMessages,
         "unattended: a real WM_MOUSEMOVE dropped"},
        {WM_MBUTTONDOWN, 0, true, false, false, bg::Pass::Drop, false, false, false, bg::Input::MouseMessages,
         "unattended: the middle button dropped"},
        {WM_MOUSEWHEEL, 0, true, true, false, bg::Pass::Drop, false, false, false, bg::Input::MouseMessages,
         "background: the wheel dropped"},
        {WM_LBUTTONDOWN, 0, true, true, true, bg::Pass::Deliver, false, false, false, bg::Input::Count,
         "the script's own click: delivered"},
        {WM_KILLFOCUS, 0, true, false, false, bg::Pass::Deliver, true, false, false, bg::Input::Count,
         "in front: WM_KILLFOCUS delivered, recorded as lost"},
        {WM_ACTIVATEAPP, 1, true, false, false, bg::Pass::Deliver, false, true, false, bg::Input::Count,
         "in front: WM_ACTIVATEAPP(TRUE) delivered, recorded as gained"},
        {WM_KILLFOCUS, 0, true, true, false, bg::Pass::Drop, true, false, false, bg::Input::Count,
         "background: WM_KILLFOCUS kept from the game"},
        {WM_ACTIVATEAPP, 0, true, true, false, bg::Pass::Drop, true, false, false, bg::Input::Count,
         "background: WM_ACTIVATEAPP(FALSE) kept from the game"},
        {WM_ACTIVATE, WA_INACTIVE, true, true, false, bg::Pass::Drop, true, false, false, bg::Input::Count,
         "background: WM_ACTIVATE(WA_INACTIVE) kept from the game"},
        {WM_ACTIVATE, MAKEWPARAM(WA_ACTIVE, 1), true, true, false, bg::Pass::Drop, true, false, false,
         bg::Input::Count, "background: WM_ACTIVATE minimized kept from the game"},
        {WM_ACTIVATE, WA_ACTIVE, true, true, false, bg::Pass::Deliver, false, true, true, bg::Input::Count,
         "background: WM_ACTIVATE(WA_ACTIVE) delivered, a problem"},
        {WM_ACTIVATEAPP, 1, true, true, false, bg::Pass::Deliver, false, true, true, bg::Input::Count,
         "background: WM_ACTIVATEAPP(TRUE) delivered, a problem"},
        {WM_SETFOCUS, 0, true, true, false, bg::Pass::Deliver, false, true, true, bg::Input::Count,
         "background: WM_SETFOCUS delivered, a problem"},
        {WM_SIZE, SIZE_MINIMIZED, true, true, false, bg::Pass::Deliver, true, false, true, bg::Input::Count,
         "background: minimized (WM_SIZE) delivered, a problem"},
        {WM_DISPLAYCHANGE, 32, true, true, false, bg::Pass::Deliver, false, false, true, bg::Input::Count,
         "background: Windows' WM_DISPLAYCHANGE delivered, a problem"},
        {WM_DISPLAYCHANGE, 16, true, true, true, bg::Pass::Deliver, false, false, false, bg::Input::Count,
         "background: our own WM_DISPLAYCHANGE (the emulated mode): no problem"},
        {WM_DISPLAYCHANGE, 32, true, false, false, bg::Pass::Deliver, false, false, false, bg::Input::Count,
         "in front: Windows' WM_DISPLAYCHANGE as always"},
        {WM_PAINT, 0, true, true, false, bg::Pass::Deliver, false, false, false, bg::Input::Count,
         "background: WM_PAINT delivered"},
    };
    for (const Case &c : cases) {
        const bg::Decision d = bg::Classify(c.m, c.w, 0, c.autorun, c.on, c.ours);
        Check(d.pass == c.pass && d.lost == c.lost && d.gained == c.gained && d.problem == c.problem &&
                  d.blocked == c.blocked,
              c.what);
    }
}

void TestState()
{
    bg::SetForTest(true, bg::How::Off, &Refused);
    Check(bg::WindowState() == "no game window seen", "in front, no window yet: said so");
    bg::NoteCreated(false);
    bg::NoteAttached(false);
    bg::NoteFirstTick();
    Check(bg::WindowState() == "never activated" && !bg::ForegroundVerified(), "never in front: never activated");
    Check(bg::TailJson().find("\"foreground_verified\":false") != std::string::npos &&
              bg::TailJson().find("\"window\":\"foreground\"") != std::string::npos,
          "... the trace's end: foreground, not verified");
    bg::NoteMessage(bg::Classify(WM_KILLFOCUS, 0, 0, true, false, false), WM_KILLFOCUS);
    Check(bg::WindowState().find("lost the focus (first: WM_KILLFOCUS)") == 0, "a WM_KILLFOCUS: lost the focus");
    // In front all the time: without a trace (no first tick) and with one (its first tick in front).
    bg::SetForTest(true, bg::How::Off, &Refused);
    bg::SetInFrontForTest(1);
    bg::NoteCreated(true);
    bg::NoteAttached(true);
    Check(bg::ForegroundVerified() && bg::WindowState().find("in front all the time") == 0,
          "in front at creation, subclass and end, no trace: in front all the time");
    bg::NoteFirstTick();
    Check(bg::ForegroundVerified() && bg::TailJson().find("\"foreground_verified\":true") != std::string::npos,
          "... with a trace whose first tick was in front: verified (the end record says so)");
    bg::NoteMessage(bg::Classify(WM_ACTIVATEAPP, 0, 0, true, false, false), WM_ACTIVATEAPP);
    Check(!bg::ForegroundVerified(), "... then deactivated: not verified");
    bg::SetForTest(true, bg::How::Off, &Refused);
    bg::SetInFrontForTest(0);
    bg::NoteCreated(true);
    bg::NoteAttached(true);
    bg::NoteFirstTick(); // not in front when the trace starts
    bg::SetInFrontForTest(1);
    Check(!bg::ForegroundVerified() && bg::TailJson().find("\"foreground_verified\":false") != std::string::npos,
          "a trace whose first tick was not in front: not verified, even in front again at the end");
    bg::SetForTest(true, bg::How::Cloaked, &Refused);
    bg::SetInFrontForTest(1);
    bg::NoteCreated(true);
    bg::NoteAttached(true);
    Check(!bg::ForegroundVerified(), "the background mode: never verified in front");
    bg::SetForTest(true, bg::How::Cloaked, &Refused);
    bg::NoteCreated(false);
    bg::NoteBlocked(bg::Input::ExeKeys);
    bg::NoteBlocked(bg::Input::ExeKeys);
    bg::NoteBlocked(bg::Input::ShotKeys);
    bg::NoteMessage(bg::Classify(WM_ACTIVATEAPP, 1, 0, true, true, false), WM_ACTIVATEAPP);
    const std::string t = bg::TailJson();
    Check(t.find("\"window\":\"background\"") != std::string::npos && t.find("\"background_problems\":1") != std::string::npos &&
              t.find("\"exe_keys\":2") != std::string::npos && t.find("\"shot_keys\":1") != std::string::npos &&
              t.find("\"foreground_verified\":false") != std::string::npos,
          "background: the end record (problems 1, the keys kept, never verified in front)");
    Check(bg::Blocked(bg::Input::ExeKeys) == 2 && bg::Problems() == 1, "... the counts");
    Check(bg::KindOfPoll(true, 'R') == bg::Input::ExeKeys && bg::KindOfPoll(false, VK_UP) == bg::Input::ArrowKeys &&
              bg::KindOfPoll(false, VK_F12) == bg::Input::ShotKeys &&
              bg::KindOfPoll(false, VK_MBUTTON) == bg::Input::MiddleButton &&
              bg::KindOfPoll(false, VK_CONTROL) == bg::Input::OtherKeys,
          "the kinds of key polls: the exe's, arrows, F11/F12, middle button, others");
    bg::SetForTest(false, bg::How::Off, nullptr);
}

// ---------------------------------------------------------------------------------------------
// With the DLL, in a child process.

std::string ReadFrom(const char *path, long from)
{
    std::string s;
    FILE *f = std::fopen(path, "rb");
    if (!f) {
        return s;
    }
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, from <= size ? from : 0, SEEK_SET);
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        s.append(buf, n);
    }
    std::fclose(f);
    return s;
}

long SizeOf(const char *path)
{
    WIN32_FILE_ATTRIBUTE_DATA a{};
    return GetFileAttributesExA(path, GetFileExInfoStandard, &a) ? static_cast<long>(a.nFileSizeLow) : 0;
}

// The child: loads the DLL, makes a top-level window (as the exe would), reports what it saw in its exit code:
// 10 + (visible ? 1 : 0) + (GetForegroundWindow says it ? 2 : 0) when it got that far.
int Child(const char *dll)
{
    HMODULE m = LoadLibraryA(dll);
    if (!m) {
        return 20;
    }
    WNDCLASSA wc{};
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "TestBackgroundClass";
    RegisterClassA(&wc);
    HWND w = CreateWindowExA(0, wc.lpszClassName, "test background", WS_POPUP | WS_VISIBLE, 0, 0, 64, 64, nullptr,
                             nullptr, wc.hInstance, nullptr);
    const int code = 10 + (w && IsWindowVisible(w) ? 1 : 0) + (w && GetForegroundWindow() == w ? 2 : 0);
    if (w) {
        DestroyWindow(w);
    }
    FreeLibrary(m);
    return code;
}

DWORD RunChild(const char *self, const char *dll, const wchar_t *autorun, const wchar_t *background)
{
    Env(autorun, background);
    char cmd[MAX_PATH * 3];
    std::snprintf(cmd, sizeof(cmd), "\"%s\" child \"%s\"", self, dll);
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    DWORD code = 99;
    if (CreateProcessA(nullptr, cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        if (WaitForSingleObject(pi.hProcess, 20000) == WAIT_TIMEOUT) {
            TerminateProcess(pi.hProcess, 98);
        }
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
    Env(nullptr, nullptr);
    return code;
}

void TestDll(const char *self, const char *dll)
{
    const char *log = "ddraw_proxy.log";
    long at = SizeOf(log);
    DWORD code = RunChild(self, dll, nullptr, nullptr);
    std::string text = ReadFrom(log, at);
    Check(code >= 10 && code <= 13, "DLL, no variables: the child ran to its end");
    Check(text.find("hook GetForegroundWindow") == std::string::npos && text.find("hook IsIconic") == std::string::npos &&
              text.find("hook SetFocus") == std::string::npos &&
              text.find("hook SetForegroundWindow") == std::string::npos,
          "DLL, no variables: none of the background mode's hooks installed");
    Check(text.find("background:") == std::string::npos, "DLL, no variables: no \"background:\" line");

    at = SizeOf(log);
    code = RunChild(self, dll, L"C:\\no\\script.txt", L"maybe      ");
    text = ReadFrom(log, at);
    Check(code == 3 && text.find("background: REFUSED: IMPRESSIONS_BACKGROUND is \"maybe\"") != std::string::npos,
          "DLL, a bad value: refused, the game ended (exit code 3) before any window");

    at = SizeOf(log);
    std::wstring on = L"on";
    on.resize(400 - 22 - 1, L' '); // as the runner pads it
    code = RunChild(self, dll, L"C:\\no\\script.txt", on.c_str());
    text = ReadFrom(log, at);
    // This process has no Miles: the master volume is not installed, so the window is never shown (or the game layer
    // has no background mode: refused at the start).
    const bool volume = text.find("background: REFUSED: the master volume is not installed") != std::string::npos;
    const bool game = text.find("background: REFUSED: this game does not support") != std::string::npos;
    Check(code == 3 && (volume || game), "DLL, \"on\" with a part missing: refused (exit code 3)");
    if (volume) {
        Check(text.find("background: on") != std::string::npos &&
                  text.find("hook GetForegroundWindow") != std::string::npos,
              "... after the background mode's start and its hooks (this game supports it)");
        Check(text.find("background: window") == std::string::npos, "... and before the window was cloaked and shown");
    }
    else {
        std::printf("    (this game layer has no background mode: refused at the start)\n");
    }
}

} // namespace

int main(int argc, char **argv)
{
    if (argc >= 3 && std::strcmp(argv[1], "child") == 0) {
        return Child(argv[2]);
    }
    core_log_open(nullptr, "test_background.log");
    TestEnvironment();
    TestStart();
    TestClassify();
    TestState();
    if (argc >= 2) {
        TestDll(argv[0], argv[1]);
    }
    else {
        std::printf("%-84s SKIPPED (no DLL given)\n", "with the DLL");
    }
    std::printf("RESULT: %s (%d failure(s))\n", g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
