// [ui] side_extras in Emperor: the game speed and a pause button in a carved panel on the leather below the side panel
// (core/ui/side_extras is the rule; here are Emperor's addresses, its panel and two hooks). On every screen with a city's
// side panel; clicked on the city screen only. The campaign map has the panel without the block.
#pragma once

#include "games/emperor/site.h"

namespace emperor::side_extras {

// Start-up, after resolution, the options window (its painter) and options_original (the game speed, the texts).
// resolution: it is in (the leather below the side panel is its).
void Attach(bool resolution);

// The panel's row y of h: a row of China_Interface entry 1656 (h at least its two edges, 17).
int FrameRow(int y, int h);

// Offline tests: the detours by name; attached without looking at the game's bytes and without hooks.
const Detour *Detours(int *count);
void AttachForTest();

} // namespace emperor::side_extras
