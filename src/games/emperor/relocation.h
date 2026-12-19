// Yongle's larger tables (relocation.cpp; the mechanism is core/hook/relocate.h).
#pragma once

#include "core/hook/relocate.h"

namespace emperor::relocation {

// The list: the two route tables, every field of the code that names them, the variable after them that stays, the
// numbers of the code that are a count, a loop's bound or a clear's length.
const core::relocate::Plan &Plan();

// What the environment asks for (IMPRESSIONS_LIMIT_TABLES): the core's modes, and enlarged_capped (the larger counts
// with numbers given only within the game's own: *capped is then true and the mode is kEnlarged). A mode Yongle does
// not support is kOff (logged).
core::relocate::Mode Requested(bool *capped);

} // namespace emperor::relocation

extern "C" void emperor_before_hooks(int at_exe_entry);
