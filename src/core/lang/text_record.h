// For tests of the windows' layout: a file of where every text of the game stands, with the boxes and lines around it, so
// that a program can look for letters over each other, out of their button or not drawn at all instead of a person.
// Only when the environment variable IMPRESSIONS_TEXT_RECORD names a file (it may be padded with spaces); otherwise
// nothing is hooked and nothing is kept.
//
// The ink of a text is what its drawing changed in the game's picture: the same for the game's fonts, a language's own and
// both games. A text drawn over itself changes nothing and has no ink that time.
//
// The file, UTF-8, tabs between, a line each: frame, place in the frame, screen, kind, callers, font, x, y, width asked
// for (-1: none), the ink's left, top, right, bottom (the last two are past it; all 0: no ink), the text. Kinds: T a
// line, M a message's text as a whole; a shape has the letter the game layer gives it, and its own place for the ink.
// A frame like one before it is left out. Callers: up to six return addresses, the nearest first.
//
// Threads: the game thread.
#pragma once

#include "core/hook/site.h"

namespace core::lang::text_record {

// A function of the game's that draws a box or a line. The numbers count its arguments on the stack from 0.
struct Shape {
    const core::site::Site &draw;
    char kind;
    int x, y, width, height; // -1: a height of 1 pixel
    int unit;                // pixels in one of width and height
};
constexpr int kMostShapes = 6;

// At the start, after font_text::Offer. screen: the game's number of the screen it shows, a byte.
void Attach(const Shape *shapes, int count, DWORD screen);
bool On();
void FrameEnd();

// In a hook's function: its own return address on the stack.
#define CORE_TEXT_RECORD_CALLER (static_cast<const void *const *>(__builtin_frame_address(0)) + 1)

// Around the drawing of a text.
class Text {
public:
    // stack: where the game's return address is (CORE_TEXT_RECORD_CALLER), so that nothing left on the stack before is taken for one.
    Text(char kind, const char *text, int x, int y, int width, int font, const void *stack);
    ~Text();
    Text(const Text &) = delete;
    Text &operator=(const Text &) = delete;

private:
    bool on_;
};

} // namespace core::lang::text_record
