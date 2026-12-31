// Housing plots nobody has moved into yet: still plots after a saved city is loaded.
//
// After a load the game draws every building again (buildings_redraw_after_load 0x4bc220, called only by
// save_load_rebuild 0x534bf0 at 0x534e36). A house does that in 0x519f30, which takes every common house without
// residents for one its people have left: 0x519060 makes it kind 3 (the lowest house) and draws a hut. A plot that
// was only just placed (kind 2, Vacant House) is saved correctly, but looks lived in after the load, and is saved as
// kind 3 the next time.
//
// The fix hooks that redraw. Before it runs, the plots are noted: kind 2, no residents. After it, each of them that the
// game made an empty house of is drawn again with the picture it got when it was placed (group 0x47a, the call at
// 0x4b28d0) and is given its kind 2 back, so the city is what it was when it was saved. Everything else stays as the
// game made it: a house its people have left is kind 3 in the save already (0x4adf1d makes it so when the last one
// leaves), and a plot an earlier load turned into kind 3 cannot be told from it. The save's format and what is read
// from it are not touched.
//
// A plot with its kind back is again one the game removes when no way leads to it from the map's entrance (0x518a50),
// as in a city played on without loading; the load itself makes that check too (0x534ebf).
//
// When it is on: core/sim/people_room.h, the same choice as for the held figure records, so a run that is compared
// with the original game's has both or neither. Not in a multiplayer game (people_room::MayBeMultiplayer): the other
// player's game may be the original one. A fault (core/diag Guarded) switches the fix off, and the game's own redraw
// stays as it is. Log: "emperor: house plots: <on|original> (<why>)" once, and a line at a load that has such plots.
// Game thread.
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "games/emperor/site.h"

namespace emperor::house_plots {

void Attach(); // after people_room's

const Detour *Detours(int *count);

} // namespace emperor::house_plots
