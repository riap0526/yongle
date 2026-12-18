// A trace of a deterministic run (deterministic.h), for finding where two runs of the same save part: only when the
// run is deterministic and its environment names a file in IMPRESSIONS_DETERMINISTIC_TRACE (a full path; a test
// runner pads it with spaces). Read-only towards the game: it hashes the figures and records, it changes nothing the
// game reads. Records (Record below), one after another, in the file:
//
//   kUpdate   each figure's own update in the tick (virtual +0x28): its slot, state, class (vtable), a hash of its
//             object before and after, and its dword at +8 after;
//   kEnter    a tick's start: the tick, the frames since the last tick, the hashes of the simulation's random state
//             and of every figure, the simulation's C runtime rand state;
//   kOutside  a figure that changed between the last tick's end and this tick's start (outside every tick): its
//             slot, the first and last offset that changed, how many bytes (a different object: offset 0xffffffff);
//   kLeave    a tick's end: the hashes of the random state and of every figure.
//
// A fault switches the trace off (logged); the run goes on. Game thread.
#pragma once

#include <windows.h>

namespace emperor::deterministic_trace {

enum Type : BYTE { kUpdate = 1, kEnter = 2, kOutside = 3, kLeave = 4 };

#pragma pack(push, 1)
struct Record {
    BYTE type;
    BYTE state;  // kUpdate: the figure's +0x12
    WORD slot;   // the figure's number (kEnter, kLeave: 0)
    DWORD tick;  // ticks run in the deterministic mode
    DWORD a, b, c, d;
};
#pragma pack(pop)
static_assert(sizeof(Record) == 24);

constexpr DWORD kObjectSize = 0x19c; // a Figure (the smallest figure class: new 0x19c in figure_create)

// From the deterministic mode's attach when it is on: reads the variable, opens the file, wraps the figures' update
// call. False: no trace (not asked, or it could not start: logged).
bool Attach();
bool On();
// The deterministic mode tells it: a frame (frame_timers_update), a tick's start after the random states are put in
// (random: the game's random state, crt: the simulation's rand state), a tick's end before they are taken out.
void Frame();
void Enter(DWORD tick, const BYTE *random, DWORD randomSize, unsigned crt);
void Leave(DWORD tick, const BYTE *random, DWORD randomSize, unsigned crt);
// The wrapped call's two halves (the offline tests call them as the game's code would).
void __cdecl Before(const BYTE *figure);
void __cdecl After(const BYTE *figure);
// For the offline tests: flush and close the file, forget everything.
void Close();

} // namespace emperor::deterministic_trace
