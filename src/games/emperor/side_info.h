// The rows of information below the side panel (core/ui/side_extras, core/ui/side_rows) from Emperor's memory: the
// unemployed or the workers needed, the enemy's army, the heroes' moods. Only reads; calls none of the game's functions but
// the one that gives its texts.
#pragma once

#include "core/ui/side_rows.h"

namespace emperor::side_info {

void Read(core::ui::side_rows::Data *out);

} // namespace emperor::side_info
