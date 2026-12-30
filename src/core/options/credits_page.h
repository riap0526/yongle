// The options window's "Credits": a button under the version, and the window it opens: who translated the languages that are
// installed ([credits] in each one's pack.ini, so a new language brings its own names) and who reported problems or suggested
// improvements (the game layer's list). With no name at all there is no button; the game layer's list alone is enough for one.
//
// Threads: the game thread.
#pragma once

#include "core/lang/pack.h"
#include "core/options/window.h"

#include <vector>

namespace core::options::credits {

// The button's row, appended to rows, when there is a name to show; helpers: a line of names each, in Latin letters; ends with
// nullptr. Nothing in setting_rows' dry run.
void Rows(std::vector<Row> &rows, const char *const *helpers);

// The window's page: its lines already broken to the width of a page without a list, as p measures them.
std::vector<Page> Pages(Painter &p);

// The offline tests: these languages instead of the installed ones (nullptr: those).
void SetLanguagesForTest(const std::vector<core::lang::Language> *languages);

} // namespace core::options::credits
