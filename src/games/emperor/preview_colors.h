// [video] colorblind_mode in Emperor: the hooks on the functions that draw the building preview and Emperor's addresses
// for the core's colors (core/display/preview_colors.h).
#pragma once

#include "games/emperor/site.h"

namespace emperor::preview_colors {

void RegisterSettings(); // [video] colorblind_mode (the core's)

// After every module that checks the first bytes of the drawing functions. All hooks or none.
void Attach();

} // namespace emperor::preview_colors
