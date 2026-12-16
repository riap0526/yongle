// The save window's preview in Yongle (core/options/save_host's PreviewGame): the reader (save_preview, save_walk), the
// minimap's pictures from the game's interface pack, the city's name and the date in the game's own words, and the
// icons the game's top panel shows beside the funds and the population.
#pragma once

namespace emperor::save_preview_host {

// Game thread, after save_window::Attach (only when the save window is available).
void Attach();

} // namespace emperor::save_preview_host
