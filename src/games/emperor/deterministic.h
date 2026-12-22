// A deterministic run (an unattended test only): the same saved game run twice gives the same simulation, so two
// saves made at the same day can be compared byte for byte. The run's environment asks for
// IMPRESSIONS_DETERMINISTIC="1" ("0": off, the twin with the same environment layout); without it, or in a run
// nobody started for a test (core/diag/autorun Requested() false), nothing here runs and the game is as without it.
// Four measures, each only while it is on:
//
//   D1  every frame runs one tick when the game would run any (sim_tick_due's real-time test always passed, its
//       other conditions -- the pause, a message, the screen -- kept), and the pace runs no extra ticks;
//   D2  the game's random state belongs to the simulation: put in when a tick starts (sim_tick), taken out when it
//       ends (sim_after_tick), so the drawing, the sounds and everything else between two ticks cannot move it;
//   D3  the same for the C runtime's rand on the game thread, the simulation's sequence starting from a fixed seed;
//   D4  the frame timers (the building animations' clock) count game time, not real time: one tick is kTickMs.
//
// The simulation's copies start when a saved game has been loaded. A fault switches the mode off (logged) and the
// game goes on; the run is then not deterministic, and the comparison says so. Game thread.
#pragma once

namespace emperor::deterministic {

// From the game layer's attach. timersHooked: the hook on frame_timers_update (games/emperor/uptime), which calls
// Timers, is installed.
void Attach(bool timersHooked);
bool On();

// sim_tick_due's detour for game_frame's own call (D1): the number of ticks to run, given the game's function.
int Due(int (*original)());
// sim_tick's detour for game_frame's own call, before the game's function (D2, D3).
void TickEnter();
// sim_after_tick's detour, after the game's function and everything else in it (D2, D3).
void TickLeave();
// save_game_load's detour, after the game's function: the simulation's copies start from the loaded game.
void AfterLoad();

constexpr int kTickMs = 20; // game time per tick for the frame timers (D4)
// The frame timers' call with game time (D4): called by the hook on frame_timers_update; when
// the mode is off, only original().
void Timers(void (*original)());

// ---- For the offline tests. ----
// Where the game thread's C runtime keeps rand's state (nullptr: not there yet); replaced in the offline tests.
void SetCrtState(unsigned *(*where)());
// Read the variable again (the offline tests set it between runs).
void Reset();

} // namespace emperor::deterministic
