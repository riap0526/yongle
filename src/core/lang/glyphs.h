// The right letter images for the accented letters (Windows-1252) in every font.
//
// The games look a character up in one table (character - 0x20 -> the number of its image in a font, 0: none) for
// every font, but their fonts do not all order the accented images the same way: in some the grave and circumflex
// images of a pair come the other way round (lower case a/e/i/o/u as one switch, capital E and capital O as two
// more), so one table draws a wrong letter in those fonts. Zeus's table also sends seven letters to wrong images in
// every font. The game layer tells which fonts swap which pairs and what its table needs fixed; around each call of
// the game's functions that take a font and read the table, the table holds that font's values, and the game's own
// again when the call returns (outside those calls the game's memory is as the game has it).
//
// Only the letters' entries change, never which characters have an image: the functions that only ask whether a
// character has one (drawing a string, before it calls the per-letter function) get the same answer for every font.
#pragma once

#include "core/hook/site.h"

namespace core::lang::glyphs {

// The switches of a font: which pairs its images have the other way round from the table.
constexpr unsigned kLower = 1;    // à/â, è/ê, ì/î, ò/ô, ù/û
constexpr unsigned kCapitalE = 2; // È/Ê
constexpr unsigned kCapitalO = 4; // Ò/Ô

// A table entry the game has wrong in every font: the character and its image's number.
struct Fix {
    unsigned char character;
    unsigned char glyph;
};

// One change of the table: its index (character - 0x20) and the value.
struct Change {
    unsigned char index;
    unsigned char value;
};
constexpr int kMaxChanges = 32;

// The changes for a font, given the game's table (224 entries, character - 0x20): the fixes, then each switched
// pair's two (fixed) values exchanged. Returns the count (at most kMaxChanges); entries that would not change are
// left out.
int Changes(const unsigned char *table, const Fix *fixes, int fixCount, unsigned switches, Change *out);

// The height of an accented letter. The games draw a glyph from the top, a plain letter at y - 3 (rich text: at y),
// and every image of a font as tall as the others, so the letters stand on one line; an accented image is taller by
// its accent. For characters from 0x80 the games move the image up by its height minus the line height (at least 0;
// 0 for c-cedilla; Zeus: 2 for a list of 18 characters, the Windows-1250 Polish letters), which is not the accent's
// height: in Windows-1252 text such letters stand a few pixels too high or too low (and with rich text's short line
// every character from 0x80, accented or not, too high). The draw detours move the letters whose accent is above
// (PlainLetter) to stand on the line of their plain letter (lifted by the accented image's height minus the plain
// letter's), and every other character from 0x80 to where a plain letter stands (not lifted: its image starts on
// the plain letters' top row).
//
// The plain letter of an accented Windows-1252 letter whose accent or mark is above it (à -> a, Ê -> E, æ -> a,
// Œ -> O); 0 for any other character (c-cedilla, ¿ and the others whose mark goes below, signs, letters without an
// accent above).
unsigned char PlainLetter(unsigned char character);

// The pixels the game moves an image up (as described above): the image's height and the line height the function
// uses, and the characters it always moves up 2 (none: nullptr, 0).
int GameLift(unsigned char character, int height, int lineHeight, const unsigned char *fixedTwo, int fixedTwoCount);

// What the game layer gives for the heights: the height of an image (by its number, as the draw functions read it;
// below 0 when it cannot tell), the line height draw_glyph uses at the time of a call, rich_draw_glyph's (a constant
// in both games) and the characters both always move up 2.
struct Heights {
    int (*imageHeight)(int image);
    int (*drawLineHeight)();
    int richLineHeight;
    const unsigned char *fixedTwo;
    int fixedTwoCount;
    Heights(int (*imageHeight)(int image), int (*drawLineHeight)(), int richLineHeight,
            const unsigned char *fixedTwo, int fixedTwoCount)
        : imageHeight(imageHeight), drawLineHeight(drawLineHeight), richLineHeight(richLineHeight),
          fixedTwo(fixedTwo), fixedTwoCount(fixedTwoCount)
    {
    }
};

// The English edition, which the fixes, the switches and the lifts are made for. Other editions can run the same exe
// with their own font files (their images in another order, made for the same table: the fixes and the lifts would
// draw their letters wrong) or with their own table; then nothing here is installed and every letter is drawn as
// the game draws it. A font file of the game's folder and its SHA-256 (64 lowercase digits).
struct FontFile {
    const wchar_t *path; // in the game's folder, e.g. DATA\x.sg3
    const char *sha256;
};
constexpr int kMaxFontFiles = 4;
struct English {
    const FontFile *files; // at most kMaxFontFiles
    int fileCount;
    const unsigned char *table; // the English exe's 224 table entries (character - 0x20)
    English(const FontFile *files, int fileCount, const unsigned char *table)
        : files(files), fileCount(fileCount), table(table)
    {
    }
};

// Whether the table and the fonts are the English edition's: the game's table (224 entries) and each font file's
// SHA-256 (in English::files' order; nullptr when the file cannot be read).
enum class Edition { English, OtherTable, OtherFonts };
Edition CheckEdition(const English &english, const unsigned char *table, const char *const *fontSha256);

// What the game layer gives: the table's game address (character - 0x20), the table's fixes (none: nullptr, 0), the
// switches of the font a function was given (the first image of the font, as the game passes it; 0 for a font that
// is not known or swaps nothing), the heights and the English edition.
struct Game {
    DWORD table;
    const Fix *fixes;
    int fixCount;
    unsigned (*switches)(int font);
    Heights heights;
    English english;
    Game(DWORD table, const Fix *fixes, int fixCount, unsigned (*switches)(int font), const Heights &heights,
         const English &english)
        : table(table), fixes(fixes), fixCount(fixCount), switches(switches), heights(heights), english(english)
    {
    }
};

// The four functions that take a font and read the table, all __cdecl as the games have them:
//   draw_glyph(font, character - 0x20, x, y) and rich_draw_glyph(font, character - 0x20, x, y, measure only:
//   not 0 = nothing drawn);
//   text_width(text, font) and char_width(character, font).
struct Sites {
    const core::site::Site &drawGlyph;
    const core::site::Site &richDrawGlyph;
    const core::site::Site &textWidth;
    const core::site::Site &charWidth;
    Sites(const core::site::Site &drawGlyph, const core::site::Site &richDrawGlyph, const core::site::Site &textWidth,
          const core::site::Site &charWidth)
        : drawGlyph(drawGlyph), richDrawGlyph(richDrawGlyph), textWidth(textWidth), charWidth(charWidth)
    {
    }
};

// After every module that checks these functions' first bytes (the hooks change them): checks the four sites and
// installs the hooks. A site that does not match is left as the game has it (its letters as before), logged; when
// the table or the fonts are not the English edition's (CheckEdition), no hook is installed, logged.
void Attach(const Sites &sites, const Game &game);

// The offline tests: the four detours (draw_glyph's, rich_draw_glyph's, text_width's, char_width's), for these
// sites and this game (no hook installed: each calls the function at its site's address).
const core::site::Detour *Detours(const Sites &sites, const Game &game, int *count);

} // namespace core::lang::glyphs
