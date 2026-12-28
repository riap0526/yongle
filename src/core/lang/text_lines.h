// Paragraphs of the game's in a language's own font (core/lang/font_text.h): the game's functions that break a text into
// lines. They break at blanks only, so a Chinese paragraph, one word to them, would not be drawn at all. A text without a
// letter for the language's font goes to the game's function as it is.
//
// text_draw_wrapped and its twin that centers every line are the same code in both games: a line is drawn by text_draw
// or by the centering function, and after each the game counts how wide the widest was and how high all are together
// (whoever draws the next thing reads that). The lines here are drawn through the same two functions of the game.
//
// Failure: as in font_text.
//
// Threads: the game thread.
#pragma once

#include "core/hook/site.h"

#include <string>

namespace core::lang::text_lines {

// What the game layer gives. Addresses are the game's.
struct Game {
    Game(const core::site::Site &wrapped, const core::site::Site &wrappedCentered, const core::site::Site &draw,
         const core::site::Site &drawCentered, DWORD lineHeight, DWORD pen, DWORD widest, DWORD height, DWORD insert,
         DWORD blanks)
        : wrapped(wrapped), wrappedCentered(wrappedCentered), draw(draw), drawCentered(drawCentered),
          lineHeight(lineHeight), pen(pen), widest(widest), height(height), insert(insert), blanks(blanks)
    {
    }

    const core::site::Site &wrapped;         // text_draw_wrapped(text, x, y, width, font, color), __cdecl
    const core::site::Site &wrappedCentered; // the same with every line centered
    const core::site::Site &draw;            // text_draw(text, x, y, font, color, 0), __cdecl
    const core::site::Site &drawCentered;    // (text, x, y, width, font, color, 0), __cdecl
    DWORD lineHeight, pen;                   // as text_draw leaves them
    DWORD widest, height;                    // of the paragraphs since the caller set them to 0
    DWORD insert;                            // set to 1 before every line: '#' stands for another text
    DWORD blanks;                            // one byte, set to 1 before every line: two blanks stay two
};
constexpr int kBetween = 5; // from one line to the next: the line height and this
constexpr int kMostLines = 99;

// After font_text::Attach, when fonts can be used: the two hooks. False: one could not be installed (logged), and fonts
// cannot be used in this run, as paragraphs would not be drawn.
bool Attach(const Game &game);

// How many lines a text gets in that width and how far apart they are, as they are drawn now. 0: a text for the game's
// function, which has rules of its own.
int Count(const char *text, int width, int font, int lineHeight, int *pitch);

// What a function of the game's that breaks lines gets when the fonts cannot be used (any more): its loop goes on for all
// its lines, empty, at a word that is wider than the line, so of the characters it does not have only one '?' is left in a row.
std::string InsteadOf(const char *text);

// The offline tests: the detours, without a hook.
const core::site::Detour *Detours(const Game &game, int *count);

} // namespace core::lang::text_lines
