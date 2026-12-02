// The options window's "Updates" rows: our product and version, and a button that opens the page of the latest version
// (core/game.h latest_page) in the player's browser. The DLL itself never connects: it does not know whether there is
// a newer version; the player compares. Not a setting: nothing is saved, Apply and Restore defaults do not touch it.
//
// Threads: the rows, the button and the note on the game thread; Windows' answer comes from core/platform/shell_open's.
#pragma once

#include <vector>

#include "core/options/window.h"

namespace core::options::updates {

// A second press within this time is the same one (a double click opens one page).
constexpr unsigned kAgainMs = 2000;

// The section title and the row, appended to rows (the pages are built at each opening: a failure shown before is
// gone). Nothing when the game has no page or in setting_rows' dry run.
void Rows(std::vector<Row> &rows);

// For the offline test: what opens the page (core/platform ShellOpen's parameters) and the clock; nullptr: the real
// ones.
void SetForTest(bool (*open)(const wchar_t *, const char *, void (*)(bool, unsigned), unsigned),
                unsigned long (*clock)());

} // namespace core::options::updates
