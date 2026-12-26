// For the offline tests: writes down every text a test's fake game is given to draw or to measure, so that two builds
// can be compared line by line (a change that must not change what the player sees). Only with the environment
// variable DRAW_RECORD set, to the file to append to; the bytes are written as they came, escaped.
#pragma once

#include "draw_accents.h"

#include <cstdio>
#include <cstdlib>

inline void RecordDraw(const char *kind, const char *text, int x = 0, int y = 0, int width = 0, int font = 0)
{
    accents::See(kind, text);
    static const char *const path = std::getenv("DRAW_RECORD");
    if (!path || !*path) {
        return;
    }
    static std::FILE *const file = std::fopen(path, "ab");
    if (!file) {
        return;
    }
    std::fprintf(file, "%s x %d y %d width %d font %d \"", kind, x, y, width, font);
    for (const char *p = text ? text : "(none)"; *p; ++p) {
        const unsigned char c = static_cast<unsigned char>(*p);
        if (c < 0x20 || c > 0x7E || c == '"' || c == '\\') {
            std::fprintf(file, "\\x%02x", c);
        }
        else {
            std::fputc(c, file);
        }
    }
    std::fputs("\"\n", file);
    std::fflush(file); // a test may end in a fault it makes itself
}
