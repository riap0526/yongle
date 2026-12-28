// The right letter images for the accented letters (Windows-1252) in every font.
//
// The games look a character up in one table (character - 0x20 -> the number of its image in a font, 0: none) for
// every font, but their fonts do not all order the accented images the same way: in some the grave and circumflex
// images of a pair come the other way round (lower case a/e/i/o/u as one switch, capital E and capital O as two
// more), so one table draws a wrong letter in those fonts. Zeus's table also sends seven letters to wrong images in
// every font. The game layer tells which fonts swap which pairs and what its table needs fixed; around each call of
// the game's functions that take a font and read the table, the table holds that font's values, and the game's own
// again when the call returns.
//
// The letters and signs a font has no image of (core/lang/made_letters.h: Ç, Ë, õ, quotation marks and dashes) are put
// together from its own images the first time they are needed. The game draws and measures them itself: for the length of one
// call one plain letter's image is another picture (its 72-byte entry in the game's list of images: where the pixels are, how
// wide and how high) and the character is given that letter's number. So the game's own clipping, colors and outlines apply,
// and its memory is as it was when the call returns.
//
// The functions that only ask whether a character has an image (drawing a string, before it calls the per-letter
// function) read the table outside those calls: there a letter we make has a number for good, and the no-break space, which
// some tables give a letter's image, has none (a space). Nothing else of the game's memory is changed outside the calls,
// and the table is the game's again when something goes wrong.
#pragma once

#include "core/hook/site.h"
#include "core/lang/made_letters.h"

namespace core::lang::glyphs {

// The switches of a font: which of its images are not in the order the table has them in, and what its letters are like.
constexpr unsigned kLower = 1;         // à/â, è/ê, ì/î, ò/ô, ù/û the other way round
constexpr unsigned kCapitalE = 2;      // 115 and 116 are É once more and Ê, not Ê and È: no image of È
constexpr unsigned kCapitalO = 4;      // 120 .. 123 are Ö Ó Ô Ò, not Ó Ô Ò Ö
constexpr unsigned kPlainE = 8;        // 106 is E without its accent, not É: that is 115
constexpr unsigned kDark = 16;         // dark letters with a light shadow (made_letters.h Stroke; without either: Light)
constexpr unsigned kEdged = 32;        // light letters with a dark edge
constexpr unsigned kShortCapitals = 64; // made_letters.h Kind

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

// The changes for a font, given the game's table (224 entries, character - 0x20): the fixes, then what its switches
// say, on the fixed values. Returns the count (at most kMaxChanges); entries that would not change are left out.
int Changes(const unsigned char *table, const Fix *fixes, int fixCount, unsigned switches, Change *out);

// Whether the images of a font with these switches are right for a character from 0x80 (its changes made).
bool HasImage(unsigned char character, unsigned switches);
// Whether it is one that is put together in such a font.
bool IsMade(unsigned char character, unsigned switches);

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

// What the game layer gives for the heights: an image's 72-byte entry (by its number, as the draw functions find it;
// nullptr when it cannot tell), the line height draw_glyph uses at the time of a call, rich_draw_glyph's (a constant
// in both games) and the characters both always move up 2.
struct Heights {
    unsigned char *(*imageEntry)(int image);
    int (*drawLineHeight)();
    int richLineHeight;
    const unsigned char *fixedTwo;
    int fixedTwoCount;
    Heights(unsigned char *(*imageEntry)(int image), int (*drawLineHeight)(), int richLineHeight,
            const unsigned char *fixedTwo, int fixedTwoCount)
        : imageEntry(imageEntry), drawLineHeight(drawLineHeight), richLineHeight(richLineHeight),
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

// The fonts: one group of images each in the first of English::files, group 1 to `count` - 1 (at most kMaxFonts - 1),
// switches[group] what that font is like, and the group of the font a function was given (the first image of the
// font, as the game passes it; 0 for one that is not known).
constexpr int kMaxFonts = 32;
struct Fonts {
    const unsigned *switches;
    int count;
    int (*groupOf)(int font);
    Fonts(const unsigned *switches, int count, int (*groupOf)(int font)) : switches(switches), count(count), groupOf(groupOf) {}
};

// What the game layer gives: the table's game address (character - 0x20), the table's fixes (none: nullptr, 0), the
// fonts, the heights and the English edition.
struct Game {
    DWORD table;
    const Fix *fixes;
    int fixCount;
    Fonts fonts;
    Heights heights;
    English english;
    Game(DWORD table, const Fix *fixes, int fixCount, const Fonts &fonts, const Heights &heights, const English &english)
        : table(table), fixes(fixes), fixCount(fixCount), fonts(fonts), heights(heights), english(english)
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

// Before anything is read that the fonts have to show: looks whether the table, the fonts and the four functions are the
// English edition's (CheckEdition), logged. Returns which characters the fonts can show then (224 entries, character -
// 0x20, 0: not; for core/lang/pack.h UseLetters; without the ones we make as soon as it turns out that they cannot be made);
// nullptr: another edition, only the game's table tells.
const unsigned char *Prepare(const Sites &sites, const Game &game);

// After every module that checks these functions' first bytes (the hooks change them): installs the hooks. A site that
// does not match is left as the game has it (its letters as before), logged; for another edition no hook is installed.
// Letters are only made when all four are.
void Attach(const Sites &sites, const Game &game);

// A character from 0x80 in a font as the game draws it from now on, for a module that draws the game's texts itself: its
// picture (false: none, or nothing of this is in use) and how many rows it starts above a plain letter's.
bool Letter(int group, unsigned char character, core::lang::made_letters::Picture *out, int *up);
// ... and one it has not: the number the game itself has for a character. now: what is in the game's table, where a letter
// we make has another one's.
int GamesNumber(unsigned char character, int now);
// Asked before text_width's detour does anything: true, and the width, for a text that is not drawn in the game's fonts
// (core/lang/font_text). Returns the game's own function behind the hook; nullptr: text_width is not hooked here.
using WidthFirst_fn = bool (*)(const char *text, int font, int *width);
using TextWidth_fn = int(__cdecl *)(const char *text, int font);
TextWidth_fn AskWidthFirst(WidthFirst_fn first);

// The offline tests: the four detours (draw_glyph's, rich_draw_glyph's, text_width's, char_width's), for these
// sites and this game (no hook installed: each calls the function at its site's address).
const core::site::Detour *Detours(const Sites &sites, const Game &game, int *count);
// ... and letters made from these images (group, number from 1) instead of the font file's; nullptr: none made, the table back.
using ReadImage = bool (*)(int group, int number, core::lang::made_letters::Picture *out);
void MakeForTest(ReadImage read);

} // namespace core::lang::glyphs
