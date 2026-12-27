// The language changed while the game runs (core/lang/change.h): where Emperor keeps its texts, when they can be changed,
// and what is made again afterwards.
#pragma once

#include "core/lang/change.h"
#include "games/emperor/site.h"

namespace emperor::language_change {

// At the exe's entry point, after language::Attach.
void Attach();

// For the offline tests.
const core::lang::change::Game &TheGame();
const Detour *Detours(int *count);

} // namespace emperor::language_change
