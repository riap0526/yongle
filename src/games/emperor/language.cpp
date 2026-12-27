// See language.h. The two functions are the same code in Zeus.exe (core/lang/hooks.h has their conventions, checked
// by disassembly: lang_load's callers add esp, 8; keyed_text_load ends in ret 8 and returns ecx).
#include "games/emperor/language.h"

#include "core/lang/glyphs.h"
#include "core/lang/hooks.h"
#include "core/lang/setting.h"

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
                                       kGlyphMap};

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
// the image manager 0x1c42130, ret 4; the game's own calls for its fonts, e.g. 0x1e1c). Which pairs each has the
// other way round, judged by the accents' shapes: the circumflex is the image whose accent rises to a point in the
// middle. In the small groups (9, 0xb, 0xc, 0xe, 0x11) and the ones whose accents are thick (0x16 .. 0x1d) the
// accents are read pixel by pixel; groups 0xb and 0x11 have their lower case from one pair or by the same reading.
constexpr DWORD kImageGetId = 0x408170, kImages = 0x1c42130;
using ImageGetId_fn = int(__thiscall *)(void *images, int id);
using core::lang::glyphs::kCapitalE;
using core::lang::glyphs::kCapitalO;
using core::lang::glyphs::kLower;
constexpr int kGroups = 0x1d;
constexpr unsigned L = kLower, E = kCapitalE, O = kCapitalO;
constexpr unsigned kFontSwitches[kGroups + 1] = {
    0,         // 0: not a font
    L | E, 0, L | E, 0, L, 0, L | E, L | E, L | E, L, L | E, L | E | O, L | E | O, L | E | O, L | E | O, // 1 .. 0xf
    0, L, L | O, L | O, L | O, L | O, L | O, L | O, L | O, L | O, L | O, L | O, L | O, L | O,             // 0x10 .. 0x1d
};

unsigned FontSwitches(int font)
{
    static int ids[kGroups + 1] = {};
    static bool haveIds = false;
    static int lastFont = -1;
    static unsigned last = 0;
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
    unsigned s = 0;
    for (int g = 1; g <= kGroups; ++g) {
        if (ids[g] == font) {
            s = kFontSwitches[g];
            break;
        }
    }
    lastFont = font;
    last = s;
    return s;
}

// The heights, as text_draw_glyph and rich_text_draw_glyph read them (disassembly 0x5287e1 .. 0x528828 and
// 0x50e8d1 .. 0x50e915): image_get 0x408100 (__thiscall, this = the image manager 0x1c42130, the image's number;
// ret 4) gives the image's entry, its height a 16-bit value at +0x16. text_draw_glyph's line height is
// text_line_height 0x10c72c8 (text_draw sets it for the font), rich_text_draw_glyph's 11; no characters with a
// fixed lift.
constexpr DWORD kImageGet = 0x408100;
using ImageGet_fn = const unsigned char *(__thiscall *)(void *images, int image);
const Var<int> kLineHeight{0x10c72c8};

int ImageHeight(int image)
{
    const unsigned char *entry =
        Function<ImageGet_fn>(Site{"image_get", kImageGet, {}})(core::site::At<void>(kImages), image);
    return entry ? *reinterpret_cast<const short *>(entry + 0x16) : -1;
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
    kGlyphMap, nullptr, 0, &FontSwitches,
    core::lang::glyphs::Heights{&ImageHeight, &DrawLineHeight, 11, nullptr, 0},
    core::lang::glyphs::English{kEnglishFonts, static_cast<int>(sizeof(kEnglishFonts) / sizeof(kEnglishFonts[0])),
                                kEnglishTable}};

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
    core::lang::hooks::Attach(kLangLoad, kKeyedLoad, kGameFiles);
}

void AttachGlyphs()
{
    core::lang::glyphs::Attach(kGlyphSites, kGlyphGame);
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
