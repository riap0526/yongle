// Offline test of core/sim/frame_timers: the games' frame timers after a long uptime (no game, no DLL). The game's own
// function is written here as its code compares (signed); the fix runs after it, as in the game layers. The same
// checks are run on broken rules too, which must fail them.
#include "core/sim/frame_timers.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

namespace ft = core::sim::frame_timers;
using U32 = std::uint32_t;

constexpr int kCount = 51;
constexpr U32 kStep = 20;
int g_failed = 0;

void Check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) {
        ++g_failed;
    }
}

struct Timers {
    U32 last[kCount] = {};
    unsigned char due[kCount] = {};
};

void Game(U32 now, Timers &t) // cmp now, last + 20 i; jl
{
    std::memset(t.due, 0, sizeof(t.due));
    for (int i = 0; i < kCount; ++i) {
        if (static_cast<std::int32_t>(now) >= static_cast<std::int32_t>(t.last[i] + i * kStep)) {
            t.due[i] = 1;
            t.last[i] = now;
        }
    }
}

using Rule = void (*)(U32 now, Timers &t);
void Fixed(U32 now, Timers &t)
{
    Game(now, t);
    ft::FireMissed(now, t.last, t.due, kCount, kStep);
}
void NotFixed(U32 now, Timers &t)
{
    Game(now, t);
}
void NoHold(U32 now, Timers &t) // fires a timer that was set ahead to hold it
{
    Game(now, t);
    for (int i = 0; i < kCount && now >= ft::kHigh; ++i) {
        if (!t.due[i] && now - t.last[i] >= i * kStep) {
            t.due[i] = 1;
            t.last[i] = now;
        }
    }
}
void AtOnce(U32 now, Timers &t) // fires without waiting for the interval
{
    Game(now, t);
    for (int i = 0; i < kCount && now >= ft::kHigh; ++i) {
        t.due[i] = 1;
        t.last[i] = now;
    }
}

// Frames of uneven length, the same sequence every time.
U32 FrameMs(U32 &seed)
{
    seed = seed * 1103515245u + 12345u;
    const U32 r = (seed >> 16) & 0x7fff;
    return r % 97 == 0 ? 400 + r % 900 : r % 23;
}

// ms from start on, from last times of 0 (a new start) or as after a run up to start: every timer must fire as it
// would by the exact time passed (64 bits, no wrap).
bool Right(Rule rule, U32 start, U32 ms, bool fresh)
{
    Timers t;
    std::uint64_t now = (1ull << 32) + start, exact[kCount] = {};
    for (int i = 0; i < kCount; ++i) {
        exact[i] = fresh ? 1ull << 32 : now;
        t.last[i] = fresh ? 0 : start;
    }
    U32 seed = 7;
    const std::uint64_t end = now + ms;
    while (now < end) {
        rule(static_cast<U32>(now), t);
        for (int i = 0; i < kCount; ++i) {
            const bool due = now - exact[i] >= i * kStep;
            if (due) {
                exact[i] = now;
            }
            if (t.due[i] != (due ? 1 : 0)) {
                return false;
            }
        }
        now += FrameMs(seed);
    }
    return true;
}

// Frame by frame the same flags and last times as the game's own function.
bool SameAsGame(U32 start, U32 ms, bool fresh)
{
    Timers a, b;
    for (int i = 0; i < kCount && !fresh; ++i) {
        a.last[i] = b.last[i] = start;
    }
    U32 seed = 99;
    for (U32 passed = 0; passed < ms;) {
        Game(start + passed, a);
        Fixed(start + passed, b);
        if (std::memcmp(a.last, b.last, sizeof(a.last)) != 0 || std::memcmp(a.due, b.due, sizeof(a.due)) != 0) {
            return false;
        }
        passed += FrameMs(seed);
    }
    return true;
}

// Timers set ten minutes ahead fire neither now nor before that.
bool Holds(Rule rule, U32 now)
{
    Timers t;
    for (U32 &last : t.last) {
        last = now + 600000;
    }
    for (U32 k = 0; k < 600000; k += 5000) {
        rule(now + k, t);
        for (unsigned char due : t.due) {
            if (due) {
                return false;
            }
        }
    }
    return true;
}

bool All(Rule rule)
{
    const U32 minute = 60000;
    return Right(rule, 0x80000000u, minute, true) && Right(rule, 0x80000001u, minute, true) &&
           Right(rule, 0xc0000000u, minute, true) && Right(rule, 0xffff0000u, 2 * minute, true) &&
           Right(rule, 0xffff0000u, 2 * minute, false) && Holds(rule, 5000) && Holds(rule, 0x90000000u);
}

} // namespace

int main()
{
    const U32 minute = 60000;
    Check(SameAsGame(0, 10 * minute, true), "from Windows' start on: every frame the same as the game's own function");
    Check(SameAsGame(3 * 3600 * 1000, 10 * minute, true), "started after 3 hours: the same");
    Check(SameAsGame(20u * 24 * 3600 * 1000, 10 * minute, true), "started after 20 days: the same");
    Check(SameAsGame(0x7fffffffu - 11 * minute, 10 * minute, true), "up to a minute before 2^31: the same");
    Check(Right(&NotFixed, 5000, 10 * minute, true), "the game's own rule is right on a usual start (the check itself)");

    Check(Right(&Fixed, 0x80000000u, minute, true), "started exactly at 2^31");
    Check(Right(&Fixed, 0x80000001u, minute, true), "started just after 2^31");
    Check(Right(&Fixed, 0xc0000000u, minute, true), "started after about 37 days");
    Check(Right(&Fixed, 0xffff0000u, 2 * minute, true), "started just before the clock wraps, open across it");
    Check(Right(&Fixed, 0xffff0000u, 2 * minute, false), "open for a while, across the wrap");
    {
        // Across 2^31 the game fires a timer early once (its last + interval turns negative first); the fix does not
        // change that, and from 2^31 + 1 s on every timer is right again.
        Timers t;
        const U32 start = 0x7fff0000u;
        for (U32 &last : t.last) {
            last = start;
        }
        U32 seed = 3;
        bool ok = true;
        for (U32 now = start; now < 0x80010000u; now += FrameMs(seed)) {
            const Timers before = t;
            Fixed(now, t);
            for (int i = 0; i < kCount && now >= 0x80000000u + 1000; ++i) {
                ok = ok && t.due[i] == (now - before.last[i] >= i * kStep ? 1 : 0);
            }
        }
        Check(ok, "open across 2^31: every timer goes on");
    }
    Check(Holds(&Fixed, 5000) && Holds(&Fixed, 0x90000000u), "timers set ten minutes ahead wait, before and after 2^31");

    Check(All(&Fixed), "all of these together");
    Check(!All(&NotFixed) && !Right(&NotFixed, 0x80000001u, minute, true), "broken: without the fix the checks fail");
    Check(!Holds(&NoHold, 0x90000000u), "broken: held timers fired at once: seen");
    Check(!Right(&AtOnce, 0x80000001u, minute, true), "broken: firing without the interval: seen");

    auto unstick = [](U32 now, U32 last) {
        volatile U32 v = last;
        ft::Unstick(now, v, 1000);
        return static_cast<U32>(v);
    };
    Check(unstick(5000, 0) == 0 && unstick(0x7fffffffu, 0) == 0 && unstick(5000, 9000) == 9000,
          "a single last time below 2^31: never written");
    Check(unstick(0x80000001u, 0) == 0x80000001u - 1000 && unstick(0xc0000000u, 0) == 0xc0000000u - 1000,
          "a single last time still 0 from 2^31 on: one second in the past");
    Check(unstick(0x80000010u, 0x7ffffff0u) == 0x7ffffff0u && unstick(0x90000000u, 0x90000000u - 50) == 0x90000000u - 50,
          "a single last time in use: kept");

    std::printf("RESULT: %s\n", g_failed ? "FAIL" : "PASS");
    return g_failed ? 1 : 0;
}
