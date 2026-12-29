// See language.h. The two functions are the same code in Zeus.exe (core/lang/hooks.h has their conventions, checked
// by disassembly: lang_load's callers add esp, 8; keyed_text_load ends in ret 8 and returns ecx).
#include "games/emperor/language.h"

#include "core/lang/font_text.h"
#include "core/lang/glyphs.h"
#include "core/lang/hooks.h"
#include "core/lang/pack.h"
#include "core/lang/setting.h"
#include "core/lang/text_record.h"
#include "games/emperor/text_rooms.h"

#include <iterator>

namespace emperor::language {
namespace {

// lang_load(text, messages): the text file's name is always EmperorText.eng (0x503cf0); the messages file is
// EmperorMM.eng at the start and otherwise an address that is not a file name (0x503d00), which fails to open and
// keeps the loaded messages.
const Site kLangLoad{"lang_load", 0x52a930, {0x8b, 0x44, 0x24, 0x04, 0x56, 0x57, 0x68, 0x00}};
// keyed_text_load(this = 0xc7f698, "Model\EmperorEventmsg.txt", the names at 0x82d020), from the C runtime's start.
const Site kKeyedLoad{"keyed_text_load", 0x526430, {0x8b, 0x44, 0x24, 0x08, 0x83, 0xec, 0x0c, 0x53}};

using core::lang::FileKind;
using core::lang::GameFile;
const GameFile kFiles[] = {
    {"EmperorText.eng", FileKind::Text},
    {"EmperorMM.eng", FileKind::Messages},
    {"Model\\EmperorEventmsg.txt", FileKind::Keyed},
};
constexpr DWORD kGlyphMap = 0x8549cc; // the letter table (below)
const core::lang::GameFiles kGameFiles{"emperor", kFiles, static_cast<int>(sizeof(kFiles) / sizeof(kFiles[0])),
                                       kGlyphMap, true, &kTextRooms};

// The accented letters (core/lang/glyphs.h). The four functions, __cdecl, the font being its first image's number
// (a letter's image = font + table value - 1): text_draw_glyph(font, character - 0x20, x, y) and the rich text's
// draw_glyph(font, character - 0x20, x, y, measure only), the callers add esp, 0x10 / 0x14; text_get_width(text,
// font) and text_char_width(character, font), add esp, 8.
const Site kDrawGlyph{"text_draw_glyph", 0x5287c0, {0x53, 0x8b, 0x5c, 0x24, 0x0c, 0x8b, 0xc3, 0x33}};
const Site kRichDrawGlyph{"rich_text_draw_glyph", 0x50e8b0, {0x53, 0x8b, 0x5c, 0x24, 0x0c, 0x8b, 0xc3, 0x33}};
const Site kTextWidth{"text_get_width", 0x527a80, {0x51, 0x53, 0x55, 0x56, 0x57, 0x68, 0x1c, 0x1e}};
const Site kCharWidth{"text_char_width", 0x527b90, {0x8b, 0x44, 0x24, 0x04, 0x84, 0xc0, 0x75, 0x03}};
const core::lang::glyphs::Sites kGlyphSites{kDrawGlyph, kRichDrawGlyph, kTextWidth, kCharWidth};

// font_char_map as the code reads it: 0x8549cc (character - 0x20). Its letters are right for the fonts' common
// order; only the fonts' switches.

// The fonts: China_Fonts groups 1 .. 0x1d, a font's number being image_get_id(0x1e00 + group) (__thiscall, this =
// the image manager 0x1c42130, ret 4; the game's own calls for its fonts, e.g. 0x1e1c). Which images each has in
// another order, judged by looking at every one of them and by the accents' pixels.
constexpr DWORD kImageGetId = 0x408170, kImages = 0x1c42130;
using ImageGetId_fn = int(__thiscall *)(void *images, int id);
constexpr int kGroups = 0x1d;
constexpr unsigned L = core::lang::glyphs::kLower, E = core::lang::glyphs::kCapitalE, O = core::lang::glyphs::kCapitalO,
                   P = core::lang::glyphs::kPlainE, D = core::lang::glyphs::kDark,
                   B = core::lang::glyphs::kEdged, S = core::lang::glyphs::kShortCapitals;
constexpr unsigned kFontSwitches[kGroups + 1] = {
    0,                                                                   // 0: not a font
    L | E, D, L | E, 0, L, D, L | E | D, L | E, L | E | D, L, L | E | D, // 1 .. 0xb
    L | E | O, L | E | O, L | E | O, L | E | O, 0, L | E | O | P,        // 0xc .. 0x11
    L | O | B, L | O | B, L | O | B | S, L | O | B | S, L | O | B, L | O | B, // 0x12 .. 0x17
    L | O | B | S, L | O | B | S, L | O | B, L | O | B, L | O | B, L | O | B, // 0x18 .. 0x1d
};

// Which group a font is, -1: none.
int FontNumber(int font)
{
    static int ids[kGroups + 1] = {};
    static bool haveIds = false;
    static int lastFont = -1, last = -1;
    if (font == lastFont && haveIds) {
        return last;
    }
    if (!haveIds) {
        for (int g = 1; g <= kGroups; ++g) {
            ids[g] = Function<ImageGetId_fn>(Site{"image_get_id", kImageGetId, {}})(
                core::site::At<void>(kImages), 0x1e00 + g);
        }
        haveIds = ids[1] > 0;
    }
    int number = -1;
    for (int g = 1; g <= kGroups; ++g) {
        if (ids[g] == font) {
            number = g;
            break;
        }
    }
    lastFont = font;
    last = number;
    return number;
}

// ... as core/lang/glyphs.h counts them: 0: none.
int FontGroup(int font)
{
    const int g = FontNumber(font);
    return g < 0 ? 0 : g;
}

// The heights, as text_draw_glyph and rich_text_draw_glyph read them (disassembly 0x5287e1 .. 0x528828 and
// 0x50e8d1 .. 0x50e915): image_get 0x408100 (__thiscall, this = the image manager 0x1c42130, the image's number;
// ret 4) gives the image's entry, its height a 16-bit value at +0x16. text_draw_glyph's line height is
// text_line_height 0x10c72c8 (text_draw sets it for the font), rich_text_draw_glyph's 11; no characters with a
// fixed lift.
constexpr DWORD kImageGet = 0x408100;
using ImageGet_fn = unsigned char *(__thiscall *)(void *images, int image);
const Var<int> kLineHeight{0x10c72c8};

unsigned char *ImageEntry(int image)
{
    return Function<ImageGet_fn>(Site{"image_get", kImageGet, {}})(core::site::At<void>(kImages), image);
}

int DrawLineHeight()
{
    return *kLineHeight;
}

// The English edition (core/lang/glyphs.h English): the table as the English Emperor.exe (SHA-256 6373328b...) has it at
// kGlyphMap, and its font files (the same in every English release). The Polish edition has its own table and China_Fonts; the French one the English fonts with ten table entries changed.
constexpr unsigned char kEnglishTable[224] = {
    0x00, 0x3f, 0x40, 0x00, 0x00, 0x41, 0x00, 0x4a, 0x43, 0x44, 0x42, 0x46, 0x4e, 0x45, 0x4f, 0x4d,
    0x3e, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x48, 0x49, 0x00, 0x47, 0x00, 0x4b,
    0x00, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29,
    0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x00, 0x63, 0x00, 0x00, 0x50,
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x65, 0x61, 0x56, 0x54, 0x51, 0x53, 0x01, 0x67, 0x81, 0x55, 0x57, 0x59, 0x6e, 0x5d, 0x69, 0x1b,
    0x6a, 0x67, 0x6d, 0x60, 0x5d, 0x5f, 0x64, 0x63, 0x19, 0x7b, 0x6b, 0x00, 0x6f, 0x00, 0x00, 0x00,
    0x52, 0x7f, 0x5e, 0x62, 0x66, 0x6c, 0x01, 0x0f, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x82, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80,
    0x72, 0x70, 0x71, 0x71, 0x69, 0x83, 0x6d, 0x65, 0x74, 0x6a, 0x73, 0x73, 0x77, 0x75, 0x76, 0x76,
    0x00, 0x6c, 0x7a, 0x78, 0x79, 0x79, 0x7b, 0x00, 0x84, 0x7e, 0x7c, 0x7d, 0x6b, 0x33, 0x00, 0x68,
    0x53, 0x52, 0x54, 0x51, 0x51, 0x85, 0x67, 0x65, 0x57, 0x56, 0x58, 0x55, 0x5b, 0x5a, 0x5c, 0x59,
    0x00, 0x66, 0x5f, 0x5e, 0x60, 0x60, 0x5d, 0x00, 0x86, 0x63, 0x62, 0x64, 0x61, 0x19, 0x00, 0x19,
};
const core::lang::glyphs::FontFile kEnglishFonts[] = {
    {L"DATA\\China_Fonts.sg3", "73c54a5f5f11cd09e0bdf28e1ff186fd926dd3cbec886fd1a902959f0ef23379"},
    {L"DATA\\China_Fonts.555", "b0e51fc5bde93350066a56fefceb98d9f6d54b66273b69da0e61b08bc6aeec48"},
};

const core::lang::glyphs::Game kGlyphGame{
    kGlyphMap, nullptr, 0, core::lang::glyphs::Fonts{kFontSwitches, kGroups + 1, &FontGroup},
    core::lang::glyphs::Heights{&ImageEntry, &DrawLineHeight, 11, nullptr, 0},
    core::lang::glyphs::English{kEnglishFonts, static_cast<int>(sizeof(kEnglishFonts) / sizeof(kEnglishFonts[0])),
                                kEnglishTable}};

// The fonts for texts in a language's own font (core/lang/font_text.h). 1 .. 0x11 are Zeus's (1: a mask in the caller's
// color; dark letters with a light edge: 2, 6, 7, 9, 0xb); the game's own from 0x12 are light with a soft shadow. The side
// panel's titles 0x1c and 0x1d are between the others and the large ones; text_get_width takes every letter of theirs as a
// pixel wider (0x527aae, 0x527ad0) than text_draw goes on (0x528513), whose blank is 8 there (0x528464, 0x528492).
using core::lang::cjk::Level;
using core::lang::font_text::GameFont;
using core::lang::font_text::Main;
constexpr GameFont kFonts[kGroups + 1] = {
    {Level::Normal, Main::Lighter, 6, 0}, {Level::Side, Main::Mask, 4, 0}, {Level::Normal, Main::Darker, 6, 0}, // 0
    {Level::Normal, Main::Lighter, 6, 0}, {Level::Normal, Main::Lighter, 6, 0}, {Level::Normal, Main::Lighter, 6, 0}, // 3
    {Level::Normal, Main::Darker, 6, 0}, {Level::Title, Main::Darker, 6, 0}, {Level::Title, Main::Lighter, 6, 0}, // 6
    {Level::Side, Main::Darker, 6, 0}, {Level::Normal, Main::Lighter, 6, 0}, {Level::Side, Main::Darker, 6, 0}, // 9
    {Level::Side, Main::Lighter, 6, 0}, {Level::Side, Main::Lighter, 6, 0}, {Level::Side, Main::Lighter, 6, 0}, // 0xc
    {Level::Side, Main::Lighter, 6, 0}, {Level::Normal, Main::Lighter, 6, 0}, {Level::Side, Main::Lighter, 4, 2}, // 0xf
    {Level::Title, Main::Soft, 6, 0}, {Level::Title, Main::Soft, 6, 0}, {Level::Normal, Main::Soft, 6, 0}, // 0x12
    {Level::Normal, Main::Soft, 6, 0}, {Level::Side, Main::Soft, 6, 0}, {Level::Side, Main::Soft, 6, 0}, // 0x15
    {Level::Normal, Main::Soft, 6, 0}, {Level::Normal, Main::Soft, 6, 0}, {Level::Side, Main::Soft, 6, 0}, // 0x18
    {Level::Side, Main::Soft, 6, 0}, {Level::Heading, Main::Soft, 8, 0, 1}, {Level::Heading, Main::Soft, 8, 0, 1}, // 0x1b
};
// text_draw 0x528430, __cdecl (text, x, y, font, color, flag): returns 0; a flag that is not 0 only calls a function that
// does nothing (0x40fc20). Its variables and those of the letters' drawing: 0x10c72c8 .. 0x10c7400 (the clip at
// 0x10c7318; the pen 0x10c73d8, the characters 0x10c73e4; how a mask is drawn 0x10c72d8, 0x10c72e0, 0x10c72dc).
const Site kTextDraw{"text_draw", 0x528430, {0x51, 0x8a, 0x44, 0x24, 0x1c, 0x84, 0xc0, 0x74}};
const core::lang::font_text::Game kFontGame{kTextDraw, kTextWidth, &FontNumber, kFonts,    kGroups + 1,
                                            0x10c72c8, 0x138,      0x10c7318,   0x1156df8, 0x10de000,   0x1156ddc,
                                            0x10c73d8, 0x10c73e4,  0x10c72d8,   0x10c72e0, 0x10c72dc};

// The paragraphs (core/lang/text_lines.h), checked by disassembly: text_draw_wrapped 0x528d40 (text, x, y, width, font,
// color) and 0x528310, the same code with every line drawn by text_draw_centered_str 0x5282a0 (text, x, y, width, font,
// color, flag) instead of text_draw; all __cdecl, nothing returned is used. Before every line they set 0x10c73e0 = 1,
// 0x10c73d8 = 0 and the byte 0x10c73f9 = 1; after it 0x10c73cc = the larger of it and 0x10c73d8, and 0x10c73d4 and y go on
// by 0x10c72c8 + 5.
const Site kWrapped{"text_draw_wrapped", 0x528d40, {0x51, 0x53, 0x8b, 0x5c, 0x24, 0x14, 0x55, 0x8b}};
const Site kWrappedCentered{"text_draw_wrapped_centered", 0x528310, {0x51, 0x8b, 0x44, 0x24, 0x10, 0x53, 0x8b, 0x5c}};
const Site kDrawCentered{"text_draw_centered_str", 0x5282a0, {0x8a, 0x44, 0x24, 0x1c, 0x84, 0xc0, 0x74, 0x12}};
const core::lang::text_lines::Game kLinesGame{kWrapped, kWrappedCentered, kTextDraw, kDrawCentered, 0x10c72c8,
                                              0x10c73d8, 0x10c73cc,       0x10c73d4, 0x10c73e0,     0x10c73f9};

// The messages' text (core/lang/message_text.h), checked by disassembly: 0x50e1c0 (text, x, y, width, mode; __cdecl, its
// callers add esp, 0x14). Mode 1 sets the count of rows 0x10bf518 to 0 and adds one per line (0x50e20a, 0x50e658); mode 0
// draws those from 0x10bf510 on, 0x10bf51c of them (0x50e431 .. 0x50e44c), 16 pixels each. The fonts of the text and of a
// link: 0x10bf554, 0x10bf550 (0x50e83c, 0x50e82f). A link: 0x50e120, five numbers from 0x10bead8 on, at most 50. A picture
// (0x50e3ad .. 0x50e62a): the group 0xa and the number less 1; in the middle of the 0x10bf52c tiles of the frame.
//
// "@H" and "@B" (0x50e301, 0x50e305): the line is drawn in the font 0x1e15 or 0x1e1c, the latter when it has both
// (0x50e462 .. 0x50e4e1). A line of the font 0x1e16 is drawn once more, a pixel up and to the left (0x50e501 .. 0x50e560).
// 0x10bf578 grows by the pictures' rows once a help page was open (0x50e5b9), and the scroll bar counts it, divided by 16, on
// top of the rows (0x50b310).
const Site kMessage{"rich_text", 0x50e1c0, {0x83, 0xec, 0x30, 0x8b, 0x4c, 0x24, 0x3c, 0x33}};
const Site kImageDraw{"image_draw", 0x413960, {0x8b, 0x44, 0x24, 0x18, 0x8b, 0x4c, 0x24, 0x14}};
using ImageDraw_fn = void(__cdecl *)(int id, int x, int y, int a, int b, int c);

int IdOf(int group) // a group of the packs: its first image's number
{
    return Function<ImageGetId_fn>(Site{"image_get_id", kImageGetId, {}})(core::site::At<void>(kImages), group);
}

bool MessagePictureSize(int number, int *width, int *height)
{
    const int first = number > 0 ? IdOf(0xa) : 0;
    const unsigned char *entry =
        first > 0 ? Function<ImageGet_fn>(Site{"image_get", kImageGet, {}})(core::site::At<void>(kImages), first + number - 1)
                  : nullptr;
    if (!entry) {
        return false;
    }
    *width = *reinterpret_cast<const short *>(entry + 0x14);
    *height = *reinterpret_cast<const short *>(entry + 0x16);
    return *width > 0 && *height > 0;
}

void DrawMessagePicture(int number, int x, int y)
{
    Function<ImageDraw_fn>(kImageDraw)(IdOf(0xa) + number - 1, x, y, 0, 0, 0);
}

int HeadingFont(char letter)
{
    return IdOf(letter == 'B' ? 0x1e1c : 0x1e15);
}

bool DrawnTwice(int font)
{
    return FontNumber(font) == 0x16;
}

const core::lang::message_text::Game kMessageGame{
    kMessage,   0x10bf554, 0x10bf550, 0x10bf510, 0x10bf51c, 0x10bf518, 0x10bf52c,           0x10c73d4,
    0x10c73d8,  0x10c73e0, 0x10c73f9, 0x10beacc, 0x10bead0, 0x10bead8, &MessagePictureSize, &DrawMessagePicture,
    "BH",       &HeadingFont, &DrawnTwice, 0x10bf578};

// Where a text is cut at a number of bytes (core/lang/text_cut.h), checked by disassembly. text_length 0x527b70 (text;
// __cdecl): the two that make a notice call it (0x547deb, 0x547f63), and copy that many bytes into one of 0x78 bytes whose
// text starts at +0x12, after setting its first 100 bytes to 0; the first cuts the text at 99 bytes itself (0x547d80).
// keyed_text_expand 0x526350 (this 0xc7f6ac; sentence, buffer, size; ret 0xc): as Zeus's. city_name_get 0x4451e0 (this: the
// city; font, width; ret 8): a city whose byte +7 is 0xfe has its own name at +8, cut for any width below 0; it comes back
// at 0xa4f538, of which it clears 32 bytes.
const Site kTextLength{"text_length", 0x527b70, {0x56, 0x8b, 0x74, 0x24, 0x08, 0xba, 0x10, 0x27}};
const Site kExpand{"keyed_text_expand", 0x526350, {0x51, 0x53, 0x55, 0x56, 0x57, 0x8b, 0x7c, 0x24}};
const Site kCityName{"city_name_get", 0x4451e0, {0x56, 0x8b, 0xf1, 0x57, 0xb9, 0x08, 0x00, 0x00}};
const core::lang::text_cut::Game kCutGame{kTextLength, 99, kExpand, kTextWidth, &kCityName, 7, 8, 0xa4f538, nullptr,
                                         0xfe, true};

// Boxes and lines, for the tests' record (core/lang/text_record.h), by disassembly; the same arguments as Zeus's: a button
// 0x5bf360 (a number, x, y, width, height, a number); a dialog's ground 0x5bed30 and a sunken panel 0x5bf080 (x, y, width,
// height) and a line 0x5bf250 (x, y, width) in tiles of 16 pixels; a frame 0x529440 (x, y, width, height, color).
const Site kButtonDraw{"button_frame_draw", 0x5bf360, {0x53, 0x55, 0x56, 0x8b, 0x74, 0x24, 0x1c, 0x8b}};
const Site kDialogDraw{"panel_draw_tiles", 0x5bed30, {0x83, 0xec, 0x08, 0x8b, 0x4c, 0x24, 0x18, 0x55}};
const Site kSunkenDraw{"inset_panel_draw_tiles", 0x5bf080, {0x83, 0xec, 0x08, 0x8b, 0x4c, 0x24, 0x18, 0x55}};
const Site kLineDraw{"hline_draw", 0x5bf250, {0x8b, 0x44, 0x24, 0x08, 0x56, 0x57, 0x8b, 0x7c}};
const Site kFrameRect{"rect_outline", 0x529440, {0x53, 0x55, 0x56, 0x57, 0x8b, 0x7c, 0x24, 0x14}};
const core::lang::text_record::Shape kShapes[] = {
    {kButtonDraw, 'B', 1, 2, 3, 4, 1}, {kDialogDraw, 'P', 0, 1, 2, 3, 16}, {kSunkenDraw, 'P', 0, 1, 2, 3, 16},
    {kLineDraw, 'L', 0, 1, 2, -1, 16}, {kFrameRect, 'R', 0, 1, 2, 3, 1}};

// The texts that are names to the game: 9: its window's title, by which it finds itself already running, the name a new
// player starts with (a folder's name later), names of files, web addresses; 53: the autosaves; 95: the fields of a
// campaign's text file (0x438d40); 96: the file a new one is copied from; 197: the end of the list of names.
constexpr core::lang::originals::NameText kNames[] = {{9, 0},  {9, 5},  {9, 7},  {9, 10},  {9, 11},  {9, 12}, {9, 13},
                                                      {9, 14}, {9, 15}, {9, 16}, {53, -1}, {95, -1}, {96, 0}, {197, 21}};

} // namespace

void RegisterSettings()
{
    core::lang::setting::Register(kGameFiles);
}

void Attach()
{
    core::lang::UseLetters(core::lang::glyphs::Prepare(kGlyphSites, kGlyphGame));
    core::lang::font_text::Offer(kFontGame); // before a language with fonts of its own is read
    core::lang::hooks::Attach(kLangLoad, kKeyedLoad, kGameFiles);
}

void AttachGlyphs()
{
    core::lang::glyphs::Attach(kGlyphSites, kGlyphGame);
    namespace font = core::lang::font_text;
    bool all = font::Attach(core::lang::FontsNamed());
    const bool fonts = all && !font::WhyNot();
    all = (!fonts || (core::lang::text_lines::Attach(kLinesGame) && core::lang::message_text::Attach(kMessageGame))) && all;
    if (!core::lang::text_cut::Attach(kCutGame, fonts && all, !core::lang::setting::Offered().empty())) {
        font::Refuse("the game's functions that cut a text could not be hooked");
        all = false;
    }
    if (!all) {
        core::lang::FontsFailed();
    }
    core::lang::text_record::Attach(kShapes, static_cast<int>(std::size(kShapes)), 0x10de045);
}

const core::lang::text_lines::Game &LinesGame()
{
    return kLinesGame;
}

const core::lang::message_text::Game &MessageGame()
{
    return kMessageGame;
}

const core::lang::text_cut::Game &CutGame()
{
    return kCutGame;
}

const core::lang::font_text::Game &FontGame()
{
    return kFontGame;
}

const core::lang::glyphs::English &GlyphEnglish()
{
    return kGlyphGame.english;
}

const Detour *GlyphDetours(int *count)
{
    return core::lang::glyphs::Detours(kGlyphSites, kGlyphGame, count);
}

const Detour *Detours(int *count)
{
    return core::lang::hooks::Detours(kLangLoad, kKeyedLoad, count);
}

const core::lang::GameFiles &Files()
{
    return kGameFiles;
}

core::lang::originals::Names Names()
{
    return {kNames, static_cast<int>(sizeof(kNames) / sizeof(kNames[0]))};
}

} // namespace emperor::language
