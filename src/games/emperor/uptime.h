// The game's animations on a computer that has been on for more than about 24.8 days (core/sim/frame_timers.h).
#pragma once

namespace emperor::uptime {

// From the game layer's attach: the hook on the game's frame timers (not installed: the game's own way). True when it
// is installed; the deterministic run's timers go through the same hook.
bool Attach();

// ---- For the offline tests. ----
void __cdecl TimersDetour();

} // namespace emperor::uptime
