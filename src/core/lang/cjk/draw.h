// Draws a line of text in a language's font into 16-bit pixels, in the colors of an original font: every character's
// edge first (its shape moved by one pixel, in the edge color), then the characters.
#pragma once

#include "core/lang/cjk/text.h"

#include <cstdint>
#include <string_view>

namespace core::lang::cjk {

// RGB565 pixels and the part of them that may be drawn to. Drawing outside it (or outside the pixels) does nothing.
struct Canvas {
    uint16_t *pixels;
    int pitch; // pixels from a row to the next
    int width, height;
    int left, top, right, bottom; // the part: right and bottom are after the last pixel
    Canvas(uint16_t *pixels, int pitch, int width, int height)
        : pixels(pixels), pitch(pitch), width(width), height(height), left(0), top(0), right(width), bottom(height)
    {
    }
};

// The colors, as the game's letter images have them: a main color and an edge on one side. edgeX, edgeY: where the edge
// is from the main color, -1, 0 or 1 each; both 0: no edge.
struct Style {
    uint16_t main;
    uint16_t edge;
    int edgeX, edgeY;
    bool HasEdge() const { return edgeX || edgeY; }
};

// Draws a line (no line ends in it) with the pen at x on a baseline (Baseline in font_set.h). The whole letter, edge
// included, starts at x and takes the rows Baseline counted: with the edge on the left or above, the main color
// moves one pixel right or down, as in the original images. links: the style of the links' text, nullptr: the same.
// Returns the x where the pen ends: x + Measure. When an error switched the font off (FontOf gives nullptr then),
// nothing of the line is drawn and the return is x: the caller draws it the game's way.
int DrawLine(const Canvas &canvas, std::string_view text, int x, int baseline, const Format &format, const Style &style,
             const Style *links = nullptr, int link = kNoLink);

} // namespace core::lang::cjk
