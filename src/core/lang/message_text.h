// The body of a message, a help page or a tooltip in a language's own font (font_text.h): the game's function breaks it
// into lines at blanks, scrolls it, puts pictures between the lines ("@G" and a number) and keeps where the links are ("@"
// and a number); a Chinese paragraph is one word to it, wider than any line. A text of the language's is laid out and
// drawn here; the game's own go to the game's function as they are.
//
// Lines. In the windows' fonts a body has the larger letters (cjk::Level::Text), 20 pixels from a line to the next;
// in the small ones as many as the game: 16. The game and its scroll bar count in rows of 16 pixels, and so does what they
// are told here: the whole height in such rows. So the frames, what is seen of a text at once and how a window gets as low as its text
// need no change, and a step of the scroll bar stays 16 pixels. A line is drawn when all of it is in the part that is seen.
//
// Mode: 0 draws the part that is seen (from the first row the scroll bar says) and adds its links; another one only counts, and
// says how many rows the whole has. The game's function adds the links also while it counts; the callers clear them before
// they draw.
//
// A heading: the whole line has the font of its letter, and so have the lines it goes on in, up to the next code that ends a
// line. Its width is measured in that font (the game measures it in the text's).
//
// Failure: as in text_lines.h. A window that counted before an error and draws after it has another number of rows than
// its scroll bar thinks, until it is opened again.
//
// Threads: the game thread.
#pragma once

#include "core/hook/site.h"

namespace core::lang::message_text {

// What the game layer gives. Addresses are the game's; every variable is an int but blanks.
struct Game {
    const core::site::Site &draw; // rich_text(text, x, y, width, mode), __cdecl
    DWORD font, linkFont;         // the game's numbers for the fonts of the text and of its links
    DWORD first, visible;         // rows: the first that is seen, and how many are
    DWORD total;                  // rows of the whole text, set when it is counted
    DWORD columns;                // the frame's width in tiles of 16 pixels: pictures stand in its middle
    DWORD height;                 // grows by the pixels a text takes
    DWORD pen, insert, blanks;    // text_lines.h: set before every line; blanks is a byte
    DWORD linkCount, linkNext;    // links there are, and the place of the next one
    DWORD links;                  // for each: left, right, top, bottom, number
    bool (*pictureSize)(int number, int *width, int *height); // of "@G" and the number; false: there is none
    void (*drawPicture)(int number, int x, int y);
    // What only one of the games has.
    const char *headings = "";                    // "@" and one of these letters: the line is a heading; the strongest first
    int (*headingFont)(char letter) = nullptr;    // the game's number for its font
    bool (*twice)(int font) = nullptr;            // the game draws a line of this font once more, a pixel up and to the left
    DWORD pictureRows = 0;                        // what the scroll bar adds to total: what the game's own function left there
};
constexpr int kRow = 16;
constexpr int kMostLinks = 50;
constexpr int kMostLines = 999;
constexpr int kLinkFields = 5;

// After font_text::Attach, when fonts can be used: the hook. False: not installed (logged), and fonts cannot be used in this
// run.
bool Attach(const Game &game);

// The offline tests: the detour, without a hook.
const core::site::Detour *Detours(const Game &game, int *count);

} // namespace core::lang::message_text
