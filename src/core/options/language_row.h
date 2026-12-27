// The options window's row for [ui] language (core/lang/setting.h): the languages by their own names, each with who
// translated it and which version it was made for.
//
// Threads: the game thread (the pages are built at each opening of the window).
#pragma once

#include "core/options/window.h"

#include <string>
#include <vector>

namespace core::options::language_row {

// The first of the two that the game's fonts can show, else "".
std::string Drawable(std::string own, std::string english);

// Whether there is a language to choose: without one the row is left out.
bool Offered();

// The last row, just made by setting_rows::Add for "ui", "language": its languages' names and tooltips. Nothing for
// another row, or in setting_rows' dry run.
void Names(std::vector<Row> &rows);

} // namespace core::options::language_row
