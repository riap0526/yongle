// The fonts of the language in use: one for each kind of place text is drawn in, and the line they stand on.
//
// Fonts once loaded are kept to the end: switching back to a language uses them again, and what still holds one (a
// width, a wrapped line) stays valid. Changes() goes up with every switch, for what was measured with the old one.
//
// Game thread only. Nothing here knows a game.
#pragma once

#include "core/lang/cjk/face.h"

#include <string>
#include <string_view>

namespace core::lang::cjk {

enum class Level {
    Side,   // 12 px: the side panel and other narrow places
    Normal, // 14 px: windows, reports, buttons (12 px in a language without a 14 px font)
    Text,   // 16 px: the text of messages
    Title,  // 24 px
    Heading, // 20 px, from the same file as Title: the titles of a game whose own are between Text and Title
};
constexpr int kLevels = 5;

// How a level is drawn: 12, 14 and 16 px without shades; 20 and 24 px with shades and one pixel heavier.
Look LevelLook(Level level);

// A language's font files, relative to its folder ("fonts/x.ttf"); normal may be empty (the side font is used).
struct FontNames {
    std::string side, normal, text, title;
};

// A language's fonts, loaded; never freed.
struct FontSet;
// Loads them, without using them yet. folder: the language's folder with the separator at its end. nullptr (logged, with
// the reason and the file): they cannot be used.
const FontSet *LoadFonts(const std::string &folder, const FontNames &names);
// One level of a language's fonts only, for a use of its own: the fonts in use stay. The font stays valid; a file both
// use is read once. As in LoadFonts, Normal is the side font (12 px) when the language names none. nullptr (logged): it
// cannot be used.
Face *LoadFace(const std::string &folder, const FontNames &names, Level level);
// In use from now on; nullptr: no language's (the game's own language).
void UseSet(const FontSet *fonts);
// Used while no language's fonts are in use: the names of the languages in the list.
void UseSpare(const FontSet *fonts);
// Both at once. False: the fonts in use stay as they are, none or another language's.
bool UseFonts(const std::string &folder, const FontNames &names);
void UseNoFonts();

// The font of a level, or nullptr: none in use, or switched off after an error. Asked again for every string.
Face *FontOf(Level level);
// Whether the language in use has fonts of its own (those kept for the names in the list do not count).
bool LanguageHasFonts();
// Whether that font has every character of a text.
bool HasAll(Level level, std::string_view text);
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
