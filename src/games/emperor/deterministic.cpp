// A deterministic run for comparing automatic runs (deterministic.h).
//
// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...3c0e):
// - game_frame 0x536b20 calls frame_timers_update 0x418aa0 first, then sim_tick_due 0x53a130; each tick it runs is
//   tick_counter 0x115f550 + 1, sim_tick 0x5371a0, (with 0x10de3f4 set) PeekMessage clearing mouse and key messages,
//   then sim_after_tick 0x535770 (0x536bba..0x536c6b). So a tick lies between sim_tick's start and
//   sim_after_tick's end.
// - sim_tick_due: 0 when the speed index is 10 or more, the game is paused (0x10de0d0), or the screen does not run
//   ticks; otherwise it compares timeGetTime with sim_last_tick_time 0x115f540 (a negative difference counts as
//   10000 ms).
// - The game's random state: 0x10c6f8c..0x10c714f (the pool's index, the pool of 100, the values it splits off,
//   random_iv2 0x10c7148, random_iv1 0x10c714c). Only random_generate_next 0x4189b0 writes random_iv1 (0x418a30)
//   besides the start (0x52b5f8) and the save's load and store (no inlined copies).
// - The C runtime's rand 0x7665fd: per thread, its state at +0x14 of the thread's data (_getptd 0x76c863:
//   TlsGetValue([0x88b280]), made on first use); srand(time(0)) at 0x62759a. game_frame calls rand once a frame on
//   the city screen (0x536f92), so the simulation's rand values follow the frames run.
// - frame_timers_update: clears the 51 flags at 0x8901cc, then sets flag i when frame_time 0x1156dec >= its last
//   time (0x890100 + 4 i) + 20 i ms, and stores frame_time there. frame_time comes from the real time.
#include "games/emperor/deterministic.h"

#include "games/emperor/deterministic_trace.h"

#include "core/diag/autorun.h"
#include "core/diag/guard.h"
#include "core/log.h"
#include "games/emperor/site.h"

#include <cstring>
#include <cwchar>

namespace emperor::deterministic {
namespace {

constexpr const wchar_t *kVariable = L"IMPRESSIONS_DETERMINISTIC";

const Var<DWORD> kSimLastTick{0x115f540};
constexpr DWORD kRandom = 0x10c6f8c;
constexpr DWORD kRandomSize = 0x10c7150 - 0x10c6f8c;
const Var<DWORD> kCrtTlsIndex{0x88b280};
constexpr unsigned kCrtSeed = 1;
const Var<DWORD> kFrameTime{0x1156dec};
constexpr DWORD kTimerLast = 0x890100; // 51 dwords
constexpr int kTimers = 51;

const Site kTimersSite{"frame_timers_update", 0x418aa0, {0x56, 0x57, 0xb9, 0x0c, 0x00, 0x00, 0x00, 0x33}};
using Timers_fn = void(__cdecl *)();
Timers_fn o_Timers = nullptr;

core::diag::Feature g_feature{"deterministic run (games/emperor/deterministic)"};
bool g_on = false;
bool g_inTick = false;
bool g_haveSim = false;
BYTE g_simRandom[kRandomSize];
BYTE g_outRandom[kRandomSize];
unsigned g_simCrt = kCrtSeed;
unsigned g_outCrt = 0;
bool g_crtSwapped = false;
bool g_crtLogged = false;
long g_ticks = 0;          // ticks run in the mode (D4's clock)
bool g_timersStarted = false;
DWORD g_timeBase = 0;
long g_dueCalls = 0;

unsigned *TlsCrtState()
{
    void *ptd = TlsGetValue(*kCrtTlsIndex);
    return ptd ? reinterpret_cast<unsigned *>(static_cast<BYTE *>(ptd) + 0x14) : nullptr;
}
unsigned *(*g_crtState)() = &TlsCrtState;

BYTE *Random()
{
    return core::site::At<BYTE>(kRandom);
}

void Off(const char *why)
{
    g_on = false;
    core_log("emperor: deterministic run: %s; switched off (the run is not deterministic from here)", why);
}

void EnterBody(void *)
{
    if (g_inTick) {
        return; // a tick inside a tick: nothing to swap
    }
    if (!g_haveSim) { // no load seen: the simulation's copies start here
        std::memcpy(g_simRandom, Random(), kRandomSize);
        g_simCrt = kCrtSeed;
        g_haveSim = true;
        core_log("emperor: deterministic run: the simulation's random states start at the first tick (no load seen)");
    }
    std::memcpy(g_outRandom, Random(), kRandomSize);
    std::memcpy(Random(), g_simRandom, kRandomSize);
    if (unsigned *crt = g_crtState()) {
        g_outCrt = *crt;
        *crt = g_simCrt;
        g_crtSwapped = true;
    }
    if (!g_crtLogged) { // once: whether the C runtime's state was there to swap
        g_crtLogged = true;
        core_log("emperor: deterministic run: the first tick: the C runtime's rand state %s", g_crtSwapped ?
                 "found and swapped" : "not found (rand not used on this thread yet): not swapped");
    }
    g_inTick = true;
    ++g_ticks;
    deterministic_trace::Enter(static_cast<DWORD>(g_ticks), Random(), kRandomSize, g_simCrt);
}

void LeaveBody(void *)
{
    if (!g_inTick) {
        return;
    }
    if (deterministic_trace::On()) {
        const unsigned *crt = g_crtSwapped ? g_crtState() : nullptr;
        deterministic_trace::Leave(static_cast<DWORD>(g_ticks), Random(), kRandomSize, crt ? *crt : g_simCrt);
    }
    std::memcpy(g_simRandom, Random(), kRandomSize);
    std::memcpy(Random(), g_outRandom, kRandomSize);
    if (g_crtSwapped) {
        if (unsigned *crt = g_crtState()) {
            g_simCrt = *crt;
            *crt = g_outCrt;
        }
        g_crtSwapped = false;
    }
    g_inTick = false;
}

void LoadBody(void *)
{
    std::memcpy(g_simRandom, Random(), kRandomSize);
    g_simCrt = kCrtSeed;
    g_haveSim = true;
    g_inTick = false;
}

struct TimersCall {
    void (*original)();
    DWORD real;
};

void TimersBody(void *p)
{
    const TimersCall &c = *static_cast<TimersCall *>(p);
    const DWORD real = c.real;
    deterministic_trace::Frame();
    if (!g_timersStarted) { // every timer starts from now (game time), whatever the real times before
        g_timeBase = real - static_cast<DWORD>(g_ticks) * kTickMs;
        for (int i = 0; i < kTimers; ++i) {
            core::site::At<DWORD>(kTimerLast)[i] = real;
        }
        g_timersStarted = true;
    }
    *kFrameTime = g_timeBase + static_cast<DWORD>(g_ticks) * kTickMs;
    c.original();
    *kFrameTime = real;
}

void __cdecl Timers_detour()
{
    Timers(Original(o_Timers, kTimersSite));
}

} // namespace

void Reset()
{
    g_on = false;
    g_inTick = g_haveSim = g_crtSwapped = g_timersStarted = g_crtLogged = false;
    g_simCrt = kCrtSeed;
    g_ticks = 0;
    g_dueCalls = 0;
    if (!core::diag::autorun::Requested()) {
        return;
    }
    constexpr DWORD kChars = 1024; // a test runner pads its variables to one length
    static wchar_t v[kChars];
    const DWORD n = GetEnvironmentVariableW(kVariable, v, kChars);
    if (n == 0) {
        return;
    }
    if (n >= kChars) {
        core_log("emperor: deterministic run: %ls is too long; off", kVariable);
        return;
    }
    std::size_t len = std::wcslen(v);
    while (len > 0 && v[len - 1] == L' ') {
        v[--len] = 0;
    }
    if (std::wcscmp(v, L"0") == 0) {
        return; // the twin of a deterministic run, with the same environment layout
    }
    if (std::wcscmp(v, L"1") != 0) {
        core_log("emperor: deterministic run: %ls = \"%ls\" is not 1; off", kVariable, v);
        return;
    }
    g_on = true;
}

void Attach()
{
    Reset();
    if (!g_on) {
        return;
    }
    if (!Matches(kTimersSite) || !Install(kTimersSite, &Timers_detour, o_Timers)) {
        Off("frame_timers_update is not the known one");
        return;
    }
    core_log("emperor: deterministic run: on (one tick a frame; the game's random state and the C runtime's rand "
             "belong to the simulation, which starts rand from %u; the frame timers count %d ms a tick)",
             kCrtSeed, kTickMs);
    deterministic_trace::Attach(); // only when the run names a trace file
}

bool On()
{
    return g_on;
}

int Due(int (*original)())
{
    if (!g_on) {
        return original();
    }
    *kSimLastTick = GetTickCount() - 100000; // the real-time test always passes; the original's own write follows
    const int n = original();
    if (++g_dueCalls == 1) {
        core_log("emperor: deterministic run: the first frame that asks for ticks gets %d (at most 1)", n);
    }
    return n > 0 ? 1 : 0;
}

void TickEnter()
{
    if (g_on && !core::diag::Guarded(g_feature, &EnterBody, nullptr)) {
        Off("an error when a tick started");
    }
}

void TickLeave()
{
    if (g_on && !core::diag::Guarded(g_feature, &LeaveBody, nullptr)) {
        Off("an error when a tick ended");
    }
}

void AfterLoad()
{
    if (g_on && !core::diag::Guarded(g_feature, &LoadBody, nullptr)) {
        Off("an error after a load");
    }
}

void Timers(void (*original)())
{
    if (!g_on) {
        original();
        return;
    }
    TimersCall c{original, *kFrameTime};
    if (!core::diag::Guarded(g_feature, &TimersBody, &c)) {
        *kFrameTime = c.real; // the real time again, whatever the body had done
        Off("an error in the frame timers");
    }
}

void SetCrtState(unsigned *(*where)())
{
    g_crtState = where ? where : &TlsCrtState;
}

} // namespace emperor::deterministic
