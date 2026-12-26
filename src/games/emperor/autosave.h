// Autosaves in Emperor: the hook on sim_after_tick and Emperor's addresses for the core's rules
// (core/save/autosave.h). Emperor's own compression (zlib) is quick enough: its saves are not changed.
#pragma once

#include "games/emperor/site.h"

namespace emperor::autosave {

void RegisterSettings(); // [gameplay] autosave_interval, autosave_count (the core's)
// After emperor_attach checked sim_after_tick's first bytes, which our hook changes.
void Attach();

// The next sim_after_tick does nothing: no autosave, and a request stays as it is (games/emperor/open_play starts
// several cities and keeps one; each start calls it once). Only the next one, so that a start left by an exception of
// the game's cannot leave the autosaves off. False: our hook is not in, the game saves as it does.
bool Hold(bool on);

// Called right after the start of a campaign's mission was saved as autosave_replay (not in the map editor).
using MissionSaved_fn = void (*)();
void OnMissionSaved(MissionSaved_fn fn);

const Detour *Detours(int *count);
void SetAttachedForTest(bool attached); // as Attach found it

} // namespace emperor::autosave
