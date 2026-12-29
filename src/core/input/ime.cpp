#include "core/input/ime.h"

#include "core/diag/guard.h"
#include "core/log.h"

#include <algorithm>
#include <cwchar>

namespace core::input::ime {
namespace {

enum class State { Windows, Off, On }; // Windows: as Windows has it, not touched (or given back)

core::diag::Feature g_feature{"typing with an input method (core/input/ime)"};
Api g_api{};
bool g_loaded = false, g_none = false; // the functions are there; they are not
State g_state = State::Windows;
HWND g_hwnd = nullptr;
bool g_composing = false; // the box shows text being composed
bool g_started = false;   // a composition is going on, with text or not yet
bool g_dropping = false;  // Drop: what Windows sends meanwhile goes nowhere
std::wstring g_shown;     // the text being composed, as the box has it
std::wstring g_finished;  // the finished text since BeforeClick began
bool g_took = false;      // ... and the box took all of it
int g_logs = 0;
constexpr int kLogs = 300; // the first messages, for a report

template <typename T> bool Get(HMODULE dll, const char *name, T *out)
{
    *out = reinterpret_cast<T>(reinterpret_cast<void *>(GetProcAddress(dll, name)));
    return *out != nullptr;
}

bool Load()
{
    if (g_loaded || g_none) {
        return g_loaded;
    }
    const HMODULE dll = LoadLibraryExW(L"imm32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    g_loaded = dll && Get(dll, "ImmGetContext", &g_api.getContext) &&
               Get(dll, "ImmReleaseContext", &g_api.releaseContext) &&
               Get(dll, "ImmAssociateContextEx", &g_api.associate) &&
               Get(dll, "ImmGetCompositionStringW", &g_api.compositionString) &&
               Get(dll, "ImmNotifyIME", &g_api.notify) &&
               Get(dll, "ImmSetCompositionWindow", &g_api.setCompositionWindow) &&
               Get(dll, "ImmSetCandidateWindow", &g_api.setCandidateWindow);
    g_api.defWindowProc = &DefWindowProcA;
    g_none = !g_loaded;
    if (g_none) {
        core_log("input method: imm32.dll could not be used (error %lu): it stays as Windows has it", GetLastError());
    }
    return g_loaded;
}

// As Windows has it: at an error, or when no box can take text any more.
void GiveBack()
{
    if (g_state != State::Windows) {
        g_state = State::Windows;
        g_api.associate(g_hwnd, nullptr, IACE_DEFAULT);
    }
    g_composing = g_started = false;
}

struct Call {
    HWND hwnd;
    LPARAM l;
    const Box &box;
};

void Shown(const Box &box, const std::wstring &text, size_t cursor)
{
    g_composing = !text.empty();
    g_shown = text;
    box.composing(text, cursor);
}

void Finished(const Box &box, const std::wstring &text)
{
    g_finished += text;
    g_took = box.typed(text) && g_took;
}

// What WM_IME_CHAR holds: one or two bytes (the first one high) of the code page of the keyboard layout.
std::wstring FromImeChar(WPARAM w)
{
    wchar_t page[8] = L"";
    const LCID language = MAKELCID(LOWORD(reinterpret_cast<ULONG_PTR>(GetKeyboardLayout(0))), SORT_DEFAULT);
    GetLocaleInfoW(language, LOCALE_IDEFAULTANSICODEPAGE, page, 8);
    const char bytes[2] = {static_cast<char>(HIBYTE(w)), static_cast<char>(LOBYTE(w))};
    const int from = bytes[0] ? 0 : 1;
    wchar_t out[4];
    const int n = MultiByteToWideChar(static_cast<UINT>(_wtoi(page)), MB_ERR_INVALID_CHARS, bytes + from, 2 - from, out, 4);
    return std::wstring(out, n > 0 ? static_cast<size_t>(n) : 0);
}

std::wstring Read(HIMC context, DWORD what)
{
    const LONG bytes = g_api.compositionString(context, what, nullptr, 0);
    if (bytes <= 0) { // also its error codes
        return std::wstring();
    }
    std::wstring text(static_cast<size_t>(bytes) / sizeof(wchar_t), L'\0');
    const LONG got = g_api.compositionString(context, what, text.data(), static_cast<DWORD>(text.size() * sizeof(wchar_t)));
    text.resize(got > 0 ? std::min(text.size(), static_cast<size_t>(got) / sizeof(wchar_t)) : 0);
    return text;
}

// The candidates beside the box, not over it.
void Place(HIMC context, const Box &box)
{
    RECT r{};
    if (!box.place(&r)) {
        return;
    }
    COMPOSITIONFORM c{};
    c.dwStyle = CFS_POINT;
    c.ptCurrentPos = POINT{r.left, r.top};
    g_api.setCompositionWindow(context, &c);
    CANDIDATEFORM f{};
    f.dwIndex = 0;
    f.dwStyle = CFS_EXCLUDE;
    f.ptCurrentPos = POINT{r.left, r.bottom};
    f.rcArea = r;
    g_api.setCandidateWindow(context, &f);
}

void PlaceNow(void *p)
{
    const Call &call = *static_cast<const Call *>(p);
    if (const HIMC context = g_api.getContext(call.hwnd)) {
        Place(context, call.box);
        g_api.releaseContext(call.hwnd, context);
    }
}

void CompositionNow(void *p)
{
    const Call &call = *static_cast<const Call *>(p);
    std::wstring result, text;
    size_t cursor = 0;
    const HIMC context = g_api.getContext(call.hwnd);
    if (context) {
        if (call.l & GCS_RESULTSTR) {
            result = Read(context, GCS_RESULTSTR);
        }
        if (call.l & (GCS_COMPSTR | GCS_CURSORPOS)) {
            text = Read(context, GCS_COMPSTR);
            const LONG at = call.l & GCS_CURSORPOS ? g_api.compositionString(context, GCS_CURSORPOS, nullptr, 0) : -1;
            cursor = at < 0 ? text.size() : std::min(text.size(), static_cast<size_t>(at));
        }
    }
    if (g_logs < kLogs) {
        ++g_logs;
        core_log("input method: text (%08lx): %d finished, %d composed, cursor %d", static_cast<unsigned long>(call.l),
                 static_cast<int>(result.size()), static_cast<int>(text.size()), static_cast<int>(cursor));
    }
    // One message may hold the end of one composition and the start of the next: the finished text first.
    if ((call.l & (GCS_RESULTSTR | GCS_COMPSTR | GCS_CURSORPOS)) || call.l == 0) { // (0: the composition was dropped)
        Shown(call.box, std::wstring(), 0);
        if (!result.empty()) {
            Finished(call.box, result);
        }
        if (!text.empty()) {
            Shown(call.box, text, cursor);
        }
    }
    if (context) {
        if (g_composing) {
            Place(context, call.box);
        }
        g_api.releaseContext(call.hwnd, context);
    }
}

void CharNow(void *p)
{
    const Call &call = *static_cast<const Call *>(p);
    const std::wstring text = FromImeChar(static_cast<WPARAM>(call.l));
    if (!text.empty()) {
        Finished(call.box, text);
    }
}

void EndNow(void *p)
{
    Shown(static_cast<const Call *>(p)->box, std::wstring(), 0);
}

// false: switched off after an error, the input method as Windows has it.
bool Run(void (*fn)(void *), HWND hwnd, LPARAM l, const Box &box)
{
    Call call{hwnd, l, box};
    if (core::diag::Guarded(g_feature, fn, &call)) {
        return true;
    }
    if (g_state != State::Windows) { // (not again for a call around the one that failed)
        core_log("input method: off for the save window after an error; it stays as Windows has it");
        const bool shown = g_composing;
        GiveBack();
        if (shown) { // the box must not show what will never be its text
            box.composing(std::wstring(), 0);
        }
    }
    return false;
}

void NotifyNow(void *p)
{
    const Call &call = *static_cast<const Call *>(p);
    if (const HIMC context = g_api.getContext(call.hwnd)) {
        g_api.notify(context, NI_COMPOSITIONSTR, static_cast<DWORD>(call.l), 0); // its messages come before it returns
        g_api.releaseContext(call.hwnd, context);
    }
}

void AssociateNow(void *p)
{
    const Call &call = *static_cast<const Call *>(p);
    if (!g_api.associate(call.hwnd, nullptr, static_cast<DWORD>(call.l)) && g_logs < kLogs) {
        ++g_logs;
        core_log("input method: Windows did not switch it (%lx)", static_cast<unsigned long>(call.l));
    }
}

void Drop(HWND hwnd, const Box &box)
{
    if (g_dropping || (!g_composing && !g_started)) {
        return;
    }
    g_dropping = true;
    Run(&NotifyNow, hwnd, CPS_CANCEL, box);
    g_dropping = g_started = false;
    if (g_composing) {
        Run(&EndNow, hwnd, 0, box);
    }
}

bool Ours(UINT m)
{
    return (m >= WM_IME_STARTCOMPOSITION && m <= WM_IME_COMPOSITION) || (m >= WM_IME_SETCONTEXT && m <= WM_IME_REQUEST);
}

void LogClick(size_t composed, const char *what)
{
    if (g_logs < kLogs) {
        ++g_logs;
        core_log("input method: a click with %d composed: %s", static_cast<int>(composed), what);
    }
}

} // namespace

void Sync(HWND hwnd, const Box &box)
{
    if (!hwnd || g_none || !core::diag::Enabled(g_feature)) {
        return;
    }
    const Wanted wanted = box.wanted();
    const State want = wanted == Wanted::Never ? State::Windows : wanted == Wanted::Yes ? State::On : State::Off;
    if (want == g_state && (hwnd == g_hwnd || want == State::Windows)) {
        return;
    }
    if (GetWindowThreadProcessId(hwnd, nullptr) != GetCurrentThreadId() || !Load()) {
        return;
    }
    g_dropping = false; // (an error of the input method's own may have left it on)
    if (g_state == State::On) {
        Drop(g_hwnd, box);
        if (!core::diag::Enabled(g_feature)) {
            return;
        }
    }
    if (want == State::Windows) {
        GiveBack();
        return;
    }
    // The new state first: Windows sends the window WM_IME_SETCONTEXT before the call returns.
    g_state = want;
    g_hwnd = hwnd;
    if (Run(&AssociateNow, hwnd, want == State::On ? IACE_DEFAULT : 0, box) && g_logs < kLogs) {
        ++g_logs;
        core_log("input method: %s (keyboard layout %08lx)", want == State::On ? "on for the save window's box" : "off",
                 static_cast<unsigned long>(reinterpret_cast<ULONG_PTR>(GetKeyboardLayout(0))));
    }
}

bool Message(HWND hwnd, UINT m, WPARAM w, LPARAM l, const Box &box, LRESULT *result)
{
    if (!Ours(m) || g_state != State::On || hwnd != g_hwnd) {
        return false;
    }
    *result = 0;
    const bool toWindows = m == WM_IME_SETCONTEXT || m == WM_IME_NOTIFY || m == WM_IME_ENDCOMPOSITION;
    if (g_dropping) {
        return !toWindows;
    }
    if (box.wanted() != Wanted::Yes) { // the box went since the last frame: what is left of the text goes nowhere
        Sync(hwnd, box);
        return !toWindows;
    }
    switch (m) {
    case WM_IME_SETCONTEXT:
        if (!w) { // the window loses the keyboard
            Drop(hwnd, box);
        }
        // The box draws the text being composed: without Windows' own window for it.
        *result = g_api.defWindowProc(hwnd, m, w, l & ~static_cast<LPARAM>(ISC_SHOWUICOMPOSITIONWINDOW));
        return true;
    case WM_IME_STARTCOMPOSITION:
        g_started = true;
        Run(&PlaceNow, hwnd, l, box);
        return true;
    case WM_IME_COMPOSITION: Run(&CompositionNow, hwnd, l, box); return true;
    case WM_IME_ENDCOMPOSITION:
        g_started = false;
        Run(&EndNow, hwnd, l, box);
        return false; // (Windows closes its windows)
    case WM_IME_CHAR: // from an input method that gives its text this way alone (Windows makes none of ours: see above)
        if (g_logs < kLogs) {
            ++g_logs;
            core_log("input method: a character by WM_IME_CHAR (%04lx)", static_cast<unsigned long>(w));
        }
        Run(&CharNow, hwnd, static_cast<LPARAM>(w), box);
        return true;
    case WM_IME_NOTIFY:
        if (w == IMN_OPENCANDIDATE) {
            Run(&PlaceNow, hwnd, l, box);
        }
        return false; // Windows shows the candidates
    default: return false;
    }
}

bool BeforeClick(HWND hwnd, const Box &box, bool left, int x, int y)
{
    if (g_state != State::On || hwnd != g_hwnd || !g_composing) {
        return false;
    }
    const std::wstring seen = g_shown;
    if (!left || !box.finishes(x, y)) {
        LogClick(seen.size(), "dropped");
        Drop(hwnd, box);
        return false;
    }
    g_finished.clear();
    g_took = true;
    const bool done = Run(&NotifyNow, hwnd, CPS_COMPLETE, box) && g_state == State::On && !g_composing;
    if (done && g_took && g_finished == seen) {
        LogClick(seen.size(), "finished first");
        return false;
    }
    LogClick(seen.size(), !done ? "not finished, the click does nothing" : "finished as other text, the click does nothing");
    Drop(hwnd, box);
    return true;
}

void ResetForTest(const Api *api, bool missing)
{
    g_api = api ? *api : Api{};
    g_loaded = api != nullptr;
    g_none = missing;
    g_state = State::Windows;
    g_hwnd = nullptr;
    g_composing = g_started = g_dropping = false;
    g_shown.clear();
    g_logs = 0;
    g_feature.off = false;
}

} // namespace core::input::ime
