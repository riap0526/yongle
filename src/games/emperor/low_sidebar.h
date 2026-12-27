// The sidebar of the city, the China map and the campaign map on a screen of 720 to 767 rows (see low_sidebar.cpp).
#pragma once

namespace emperor::low_sidebar {

constexpr int kLowerPanelY = 458; // where the game draws the lower panel's picture
// The rows left out of that picture start at this one: the frame repeats itself there, and the two sides of the cut
// match best.
constexpr int kSeamRow = 90;

// Checks the game's values the sidebar's lower half is laid out with. False (logged) when one is not as expected: then
// none is ever changed. Start-up.
bool Attach();

// Lays the lower half out cut rows shorter (core/display/city_layout RowsShort; 0: as the game has it). All of the
// values or none: false (logged) when one could not be written, and the game's own are back. Game thread.
bool Set(int cut);

// The cut in use.
int Cut();

} // namespace emperor::low_sidebar
