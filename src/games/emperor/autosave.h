// Autosaves in Emperor: the hook on sim_after_tick and Emperor's addresses for the core's rules
// (core/save/autosave.h). Emperor's own compression (zlib) is quick enough: its saves are not changed.
#pragma once

#include "games/emperor/site.h"

namespace emperor::autosave {

void RegisterSettings(); // [gameplay] autosave_interval, autosave_count (the core's)
// After emperor_attach checked sim_after_tick's first bytes, which our hook changes.
void Attach();

const Detour *Detours(int *count);

} // namespace emperor::autosave
