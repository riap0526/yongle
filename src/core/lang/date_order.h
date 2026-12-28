// Dates a game puts together itself in the order of English ("Nov 524 BC", a month and a year drawn one after the other),
// for a language with fonts of its own: in the language's order, as in our own windows (save.date_before and
// save.date_after in its strings).
//
// Month, MonthPlaced and Year take the place of the functions the game calls; the game layer leads the calls to them while
// such a language is in use. In English, and in every language the game's fonts can show, none of them is called.
//
// Failure: an error in putting a date together leaves the dates in the game's order for the rest of the run.
//
// Threads: the game thread.
#pragma once

#include "core/hook/site.h"

#include <cstddef>
#include <string>

namespace core::lang::date_order {

// The game's functions, all __cdecl, the callers pop; nothing uses what the first four return.
struct Game {
    DWORD drawLang;   // (group, text, x, y, font, color): a text of the game's text file
    DWORD drawPlaced; // the same six, then two numbers for a list of moved texts, a tool of its makers
    DWORD draw;       // (text, x, y, font, color, flag)
    DWORD drawYear;   // (style, year, x, y, font, color): sets the pen to 0; a year below 0: the number, then "BC"
    DWORD lang;       // (group, text): the text
    DWORD width;      // (text, font): how wide it is
    DWORD pen;        // int: how far the texts drawn since it was 0 go
    int eraGroup, before, after; // the texts for "BC" and "AD"
    // A date in the language's order, of the month, the year and the two eras; no month: with blanks in its place.
    std::string (*date)(const std::string &month, int year, const std::string &before, const std::string &after);
};
// game stays where it is.
void Attach(const Game &game);

// The month of a date: kept until its year is drawn, which draws both where the month was to be.
int __cdecl Month(int group, int text, int x, int y, int font, int color);
int __cdecl MonthPlaced(int group, int text, int x, int y, int font, int color, int fromX, int fromY);
// The year after it, or a year alone. The pen is then as after the year alone, as seen from where that would have begun:
// what the game puts right of a date by the pen stands right of it.
int __cdecl Year(int style, int year, int x, int y, int font, int color);
// end: a month and a year that would go on further than there start so much earlier.
int YearUpTo(int end, int style, int year, int x, int y, int font, int color);

// The same as a text; month: as in the game's texts, nullptr: the year alone. False: not in this language, or an error;
// out is not a date then.
bool Text(const char *month, int year, char *out, size_t size);
// Whether era is the game's text for the years before 0.
bool Before(const char *era);

} // namespace core::lang::date_order
