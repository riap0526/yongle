// Room for people taken forever: the held figure records, freed when a city is loaded.
//
// Emperor.exe keeps its figures as objects in a list (figure_list 0x10315d8: the vector's begin and end at +8 and +0xc,
// 2,000 slots, number 0 never used). Some figures are left in a state the game never clears: the state (+0x16) is 2,
// "to be removed", and the kind (+0x12) is 0 -- a figure removed as usual (figure_clear 0x4c72b0 clears its fields) and
// then given a state again through an old number. figure_tick_all 0x4e27e0 sets a figure with a state and no kind to
// state 2 and skips it (0x4e283f..0x4e2848), and removes only state-2 figures of a kind (0x4e291b..0x4e292d); the free
// figure queue rebuilt after a load (figure_free_queue_rebuild 0x4e9fe0) skips state 2 (0x4ea013). So such a number is
// never handed out again, and a city played for long has fewer people than it could.
//
// The fix hooks that rebuild (__cdecl, no arguments, ret; called only by save_load_rebuild 0x534bf0 at 0x534d08, which
// every load of a saved game, a mission start and the next mission go through) and, before the game's own rebuild
// runs, writes 0 to the state of every such figure. Apart from that byte such a figure is like the empty ones (the
// same values in every field the save holds), so it is then an empty figure, and the game's rebuild puts its number
// back in the queue in its own order (from 1,999 down), the queue it makes for a save that never had those figures.
// Figures with a kind, and empty slots, are never touched. The save's format does not change; the original game reads a
// game saved after the fix as before.
//
// In a multiplayer game the figures are only counted: the other player's game may be the original one, which would
// hand out other numbers from then on. A multiplayer game is known by the multiplayer object's flags (0x10bc348 +
// 0x10, not 0) or by the rebuild running inside the multiplayer game's start (0x4fb530, hooked as well: it clears
// those flags before it loads). Without that second hook the fix stays off (only counts).
// games/emperor/house_plots, on in the same runs, asks the same question (MayBeMultiplayer).
//
// The larger tables (games/emperor/larger_tables.h) count the figures past the game's 2,000 after the same rebuild.
// A site can be hooked once, so this module owns the hook and calls larger_tables::AfterRebuild after the game's
// function; when the hook cannot be installed it tells larger_tables, which then saves no game in a run with the
// larger counts.
//
// When it is on: core/sim/people_room.h (as in Pericles). Log: "emperor: people room: <reclaim|original> (<why>)" once;
// at every rebuild "<n> held figure records freed", or "kept" with the reason. A fault while freeing (core/diag
// Guarded) switches the fix off and the game's rebuild runs as in the original; the figures freed before the fault
// stay freed (each is a complete empty figure either way). Game thread.
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "games/emperor/site.h"

namespace emperor::people_room {

// The held figures among count list slots (the figures' addresses, 0 for an empty slot; slot 0 not looked at): with
// free, their state is written 0; without, only counted. Returns how many.
int FreeHeld(const DWORD *slots, int count, bool free);

void Attach();
bool Installed(); // the hook is in (Attach)
bool Reclaims();  // the state Attach chose, and not switched off by a fault
// During a load: a multiplayer game's, or it cannot be told (the start is not hooked: also when Attach chose the
// original).
bool MayBeMultiplayer();

// The offline tests: Attach's choice (automatic run or not, the variable) without installing the hook.
bool ChooseForTest(bool automatic);
// The offline tests: as if the multiplayer game's start were hooked, or not.
void StartHookedForTest(bool hooked);

const Detour *Detours(int *count);

} // namespace emperor::people_room
