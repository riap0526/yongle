// The fonts of the language in use: one for each kind of place text is drawn in, and the line they stand on.
//
// Fonts once loaded are kept to the end: switching back to a language uses them again, and what still holds one (a
// width, a wrapped line) stays valid. Changes() goes up with every switch, for what was measured with the old one.
//
// Game thread only. Nothing here knows a game.
#pragma once

#include "core/lang/cjk/face.h"

#include <string>

namespace core::lang::cjk {

enum class Level {
    Side,   // 12 px: the side panel and other narrow places
    Normal, // 14 px: windows, reports, buttons (12 px in a language without a 14 px font)
    Text,   // 16 px: the text of messages
    Title,  // 24 px
};
constexpr int kLevels = 4;

// How a level is drawn: 12, 14 and 16 px without shades; 24 px with shades and one pixel heavier.
Look LevelLook(Level level);

// A language's font files, relative to its folder ("fonts/x.ttf"); normal may be empty (the side font is used).
struct FontNames {
    std::string side, normal, text, title;
};

// Loads a language's fonts and uses them from now on. folder: the language's folder with the separator at its end.
// False (logged, with the reason and the file): the fonts in use stay as they are, none or another language's.
bool UseFonts(const std::string &folder, const FontNames &names);
// No language's fonts from now on (the game's own language).
void UseNoFonts();

// The font of a level, or nullptr: none in use, or switched off after an error. Asked again for every string.
Face *FontOf(Level level);
// Goes up whenever the fonts in use change.
unsigned Changes();

// The rows of an original font's letters, from the y its text is drawn at (the first inked row and the one after the
// last): capitals and digits.
struct OriginalRows {
    int capitalsTop, capitalsEnd;
    int digitsTop, digitsEnd;
};

// The baseline (from the same y) that puts a font's characters on an original font's line: the middle of their rows,
// one more for the edge, on the middle between the capitals' and the digits' middles; a half goes down. One shift for a
// whole line, so that low signs stay low. Numbers next to the text keep the original digits, and this gives their rows.
int Baseline(const OriginalRows &rows, const Band &band, bool edge);

} // namespace core::lang::cjk
