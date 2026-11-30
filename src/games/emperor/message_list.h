// [gameplay] message_list_full in Emperor: the hook on message_slot_take and Emperor's message list for the core's rule
// (core/sim/message_list.h).
#pragma once

#include "games/emperor/site.h"

namespace emperor::message_list {

void RegisterSettings(); // [gameplay] message_list_full (the core's)
void Attach();
void LogState(); // the smoke test's action: the list's counts in the log

const Detour *Detours(int *count);

} // namespace emperor::message_list
