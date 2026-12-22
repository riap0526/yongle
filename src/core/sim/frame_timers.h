// The games' frame timers on a computer that has been on for more than about 24.8 days.
//
// Both games keep a table of timers on the milliseconds since Windows started: once per frame timer i fires (its flag
// is set, its last time becomes now) when now >= last[i] + i * step, compared as signed numbers. From 2^31 ms on, now
// is negative, so with the last times still 0 -- the game started after that point -- no timer ever fires and the
// animations that wait for the flags stand still. With the game open across that point, only timer 0 stops.
//
// The game's own function always runs first, unchanged; below 2^31 nothing here does anything. From 2^31 on FireMissed
// fires the timers it missed, by the unsigned time passed since they last fired.
//
// Nothing here knows a game address; the game layers give the places.
#pragma once

#include <cstdint>

namespace core::sim::frame_timers {

constexpr std::uint32_t kHigh = 0x80000000u; // from here on the games' signed compare goes wrong
// A last time up to this far ahead of now was set there on purpose, to hold the timer: it waits, as it does in the
// game. (0 is never that: it is a timer that has not fired yet.)
constexpr std::uint32_t kHoldMs = 60 * 60 * 1000;

inline bool Held(std::uint32_t now, std::uint32_t last)
{
    const std::uint32_t ahead = last - now;
    return last != 0 && ahead != 0 && ahead <= kHoldMs;
}

// After the game's own function in the same frame: fires the timers it missed.
inline void FireMissed(std::uint32_t now, volatile std::uint32_t *last, volatile unsigned char *due, int count,
                       std::uint32_t stepMs)
{
    if (now < kHigh) {
        return;
    }
    for (int i = 0; i < count; ++i) {
        if (!due[i] && !Held(now, last[i]) && now - last[i] >= static_cast<std::uint32_t>(i) * stepMs) {
            due[i] = 1;
            last[i] = now;
        }
    }
}

// A single last time of the game that starts at 0 and is written only when `now - last >= interval` (signed) holds:
// from 2^31 on the difference is negative and it never does. The last time is put behindMs in the past, so the game's
// own next test passes.
inline void Unstick(std::uint32_t now, volatile std::uint32_t &last, std::uint32_t behindMs)
{
    const std::uint32_t was = last;
    if (now >= kHigh && static_cast<std::int32_t>(now - was) < 0 && !Held(now, was)) {
        last = now - behindMs;
    }
}

} // namespace core::sim::frame_timers
