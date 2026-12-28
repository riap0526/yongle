// Where the game's own windows put their texts, for a language with fonts of its own (Chinese: letters as wide as they are
// high). The game's rows have room for such letters; what covers them is mostly the frame of a button, which is drawn
// over its text. The places that do not fit are here: numbers of the game's code and tables (core/hook/layout_table), the
// calls that draw the side panel, whose texts have smaller letters than the windows', and those that draw a date, for the
// language's order (core/lang/date_order).
//
// In English, and in every language the game's fonts can show, all of it is the game's own, byte for byte, but for the
// titles of the help pages and of the messages without a large picture, which the game puts right of the middle and close
// to the upper edge: every language gets them in it, and lower. Nothing is made smaller or cut: a text that is still too
// wide is one for the translation to shorten.
//
// Failure: a window whose code is not the known one stays as the game has it; so do the titles for the rest of the run
// after an error while one is placed.
//
// Threads: the game thread.
#pragma once

#include "core/hook/layout_table.h"

namespace emperor::text_layout {

// Makes the game's code what the language in use needs. At start-up once the fonts can be used, and after every change of
// language.
void Apply();

// The offline tests: as Apply for a language with fonts of its own (or for one without). The tables: what such a language
// gets, and what every language gets.
void ApplyForTest(bool ownFonts);
const core::layout::Table &TheTable();
const core::layout::Window *Windows(int *count);
const core::layout::Table &TableOfAll();
const core::layout::Window *WindowsOfAll(int *count);

} // namespace emperor::text_layout
