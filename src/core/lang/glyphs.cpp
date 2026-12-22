// See glyphs.h.
#include "core/lang/glyphs.h"

#include "core/diag/guard.h"
#include "core/log.h"
#include "core/platform/exe_identity.h"

#include <cstring>
#include <string>

namespace core::lang::glyphs {
namespace {

using core::site::Original;
using core::site::Site;

constexpr int kEntries = 224; // characters 0x20 .. 0xff

struct Pair {
    unsigned char a, b; // two Windows-1252 characters
    unsigned switchBit;
};
const Pair kPairs[] = {
    {0xe0, 0xe2, kLower},    {0xe8, 0xea, kLower},    {0xec, 0xee, kLower}, {0xf2, 0xf4, kLower},
    {0xf9, 0xfb, kLower},    {0xc8, 0xca, kCapitalE}, {0xd2, 0xd4, kCapitalO},
};

using DrawGlyph_fn = int(__cdecl *)(int font, int character, int x, int y);
using RichDrawGlyph_fn = int(__cdecl *)(int font, int character, int x, int y, int measure);
using TextWidth_fn = int(__cdecl *)(const char *text, int font);
using CharWidth_fn = int(__cdecl *)(int character, int font);

DrawGlyph_fn o_drawGlyph = nullptr;
RichDrawGlyph_fn o_richDrawGlyph = nullptr;
TextWidth_fn o_textWidth = nullptr;
CharWidth_fn o_charWidth = nullptr;
const Site *g_drawGlyph = nullptr, *g_richDrawGlyph = nullptr, *g_textWidth = nullptr, *g_charWidth = nullptr;
Game g_game{0, nullptr, 0, nullptr, Heights{nullptr, nullptr, 0, nullptr, 0}, English{nullptr, 0, nullptr}};
core::diag::Feature g_feature{"accented letters (core/lang/glyphs)"};

// The changes made around one call, with what was there before (nested calls put back their own).
struct Applied {
    int count = 0;
    Change change[kMaxChanges];
    unsigned char before[kMaxChanges];
};

struct ApplyCall {
    int font;
    Applied *applied;
};

void ApplyNow(void *p)
{
    ApplyCall &c = *static_cast<ApplyCall *>(p);
    unsigned char *table = core::site::At<unsigned char>(g_game.table);
    Change changes[kMaxChanges];
    const unsigned switches = g_game.switches ? g_game.switches(c.font) : 0;
    const int n = Changes(table, g_game.fixes, g_game.fixCount, switches, changes);
    Applied &a = *c.applied;
    for (int i = 0; i < n; ++i) {
        a.change[i] = changes[i];
        a.before[i] = table[changes[i].index];
        table[changes[i].index] = changes[i].value;
        a.count = i + 1;
    }
}

void UndoNow(void *p)
{
    const Applied &a = *static_cast<const Applied *>(p);
    unsigned char *table = core::site::At<unsigned char>(g_game.table);
    for (int i = a.count - 1; i >= 0; --i) {
        table[a.change[i].index] = a.before[i];
    }
}

// The font's table in place: nothing when the feature is off; on an error the game's own table (logged once by the
// guard) and the feature off.
void Apply(int font, Applied *a)
{
    if (!core::diag::Enabled(g_feature)) {
        return;
    }
    ApplyCall c{font, a};
    if (!core::diag::Guarded(g_feature, &ApplyNow, &c)) {
        UndoNow(a);
        a->count = 0;
        core_log("accented letters: the game's own letter table from now on (an error)");
    }
}

void Undo(Applied *a)
{
    if (a->count == 0) {
        return;
    }
    if (!core::diag::Enabled(g_feature)) {
        UndoNow(a); // switched off during the call (a nested call's error): the game's table back all the same
    }
    else if (!core::diag::Guarded(g_feature, &UndoNow, a)) {
        core_log("accented letters: the letter table could not be put back (an error)");
    }
    a->count = 0;
}

struct ShiftCall {
    int font;
    int character; // as the functions take it: character - 0x20, its low byte used
    bool rich;
    int dy;
};

// With the font's table in place: how far down to move the y the game is given (the game's own lift added back, ours
// taken off): a letter with an accent above is lifted by its accent (its image's height above its plain letter's),
// any other character from 0x80 not at all, as the plain letters (its image starts on their top row: the marks of
// c-cedilla or the inverted question mark hang below the line, other signs are as tall as the letters).
void ShiftNow(void *p)
{
    ShiftCall &s = *static_cast<ShiftCall *>(p);
    s.dy = 0;
    const unsigned char c = static_cast<unsigned char>((s.character & 0xff) + 0x20);
    const Heights &h = g_game.heights;
    if (c < 0x80 || !h.imageHeight || (!s.rich && !h.drawLineHeight)) {
        return; // the game lifts nothing below 0x80
    }
    const unsigned char *table = core::site::At<unsigned char>(g_game.table);
    const int glyph = table[c - 0x20];
    if (glyph == 0) {
        return;
    }
    const int height = h.imageHeight(s.font + glyph - 1);
    if (height < 0) {
        return;
    }
    int ours = 0;
    const unsigned char plain = PlainLetter(c);
    if (plain != 0) {
        const int plainGlyph = table[plain - 0x20];
        const int plainHeight = plainGlyph != 0 ? h.imageHeight(s.font + plainGlyph - 1) : -1;
        if (plainHeight < 0) {
            return;
        }
        ours = height - plainHeight;
    }
    const int line = s.rich ? h.richLineHeight : h.drawLineHeight();
    s.dy = GameLift(c, height, line, h.fixedTwo, h.fixedTwoCount) - ours;
}

// The y to give the game: as it is when the feature is off; on an error as it is (logged once by the guard) and the
// feature off.
int Shifted(int font, int character, bool rich, int y)
{
    if (!core::diag::Enabled(g_feature)) {
        return y;
    }
    ShiftCall s{font, character, rich, 0};
    if (!core::diag::Guarded(g_feature, &ShiftNow, &s)) {
        core_log("accented letters: the game's own letter heights from now on (an error)");
        return y;
    }
    return y + s.dy;
}

int __cdecl DrawGlyph_detour(int font, int character, int x, int y)
{
    Applied a;
    Apply(font, &a);
    const int r = Original(o_drawGlyph, *g_drawGlyph)(font, character, x, Shifted(font, character, false, y));
    Undo(&a);
    return r;
}

int __cdecl RichDrawGlyph_detour(int font, int character, int x, int y, int measure)
{
    Applied a;
    Apply(font, &a);
    const int y2 = measure == 0 ? Shifted(font, character, true, y) : y;
    const int r = Original(o_richDrawGlyph, *g_richDrawGlyph)(font, character, x, y2, measure);
    Undo(&a);
    return r;
}

int __cdecl TextWidth_detour(const char *text, int font)
{
    Applied a;
    Apply(font, &a);
    const int r = Original(o_textWidth, *g_textWidth)(text, font);
    Undo(&a);
    return r;
}

int __cdecl CharWidth_detour(int character, int font)
{
    Applied a;
    Apply(font, &a);
    const int r = Original(o_charWidth, *g_charWidth)(character, font);
    Undo(&a);
    return r;
}

void Keep(const Sites &sites, const Game &game)
{
    g_drawGlyph = &sites.drawGlyph;
    g_richDrawGlyph = &sites.richDrawGlyph;
    g_textWidth = &sites.textWidth;
    g_charWidth = &sites.charWidth;
    g_game = game;
}

} // namespace

int Changes(const unsigned char *table, const Fix *fixes, int fixCount, unsigned switches, Change *out)
{
    unsigned char value[kEntries];
    for (int i = 0; i < kEntries; ++i) {
        value[i] = table[i];
    }
    for (int i = 0; i < fixCount; ++i) {
        if (fixes[i].character >= 0x20) {
            value[fixes[i].character - 0x20] = fixes[i].glyph;
        }
    }
    for (const Pair &p : kPairs) {
        if (switches & p.switchBit) {
            const unsigned char t = value[p.a - 0x20];
            value[p.a - 0x20] = value[p.b - 0x20];
            value[p.b - 0x20] = t;
        }
    }
    int n = 0;
    for (int i = 0; i < kEntries && n < kMaxChanges; ++i) {
        if (value[i] != table[i]) {
            out[n++] = Change{static_cast<unsigned char>(i), value[i]};
        }
    }
    return n;
}

unsigned char PlainLetter(unsigned char c)
{
    if (c >= 0xe0 && c <= 0xe6) {
        return 'a'; // à á â ã ä å æ
    }
    if (c >= 0xe8 && c <= 0xeb) {
        return 'e';
    }
    if (c >= 0xec && c <= 0xef) {
        return 'i';
    }
    if (c >= 0xf2 && c <= 0xf6) {
        return 'o';
    }
    if (c >= 0xf9 && c <= 0xfc) {
        return 'u';
    }
    if (c >= 0xc0 && c <= 0xc6) {
        return 'A'; // À Á Â Ã Ä Å Æ
    }
    if (c >= 0xc8 && c <= 0xcb) {
        return 'E';
    }
    if (c >= 0xcc && c <= 0xcf) {
        return 'I';
    }
    if (c >= 0xd2 && c <= 0xd6) {
        return 'O';
    }
    if (c >= 0xd9 && c <= 0xdc) {
        return 'U';
    }
    switch (c) {
    case 0xf1: return 'n';
    case 0xd1: return 'N';
    case 0xfd:
    case 0xff: return 'y';
    case 0xdd:
    case 0x9f: return 'Y';
    case 0x9a: return 's';
    case 0x8a: return 'S';
    case 0x9e: return 'z';
    case 0x8e: return 'Z';
    case 0x9c: return 'o'; // œ
    case 0x8c: return 'O'; // Œ
    default: return 0;
    }
}

int GameLift(unsigned char character, int height, int lineHeight, const unsigned char *fixedTwo, int fixedTwoCount)
{
    int lift = height - lineHeight > 0 ? height - lineHeight : 0;
    if (character < 0x80 || character == 0xe7) {
        lift = 0;
    }
    for (int i = 0; i < fixedTwoCount; ++i) {
        if (fixedTwo[i] == character) {
            lift = 2;
        }
    }
    return lift;
}

Edition CheckEdition(const English &english, const unsigned char *table, const char *const *fontSha256)
{
    for (int i = 0; i < kEntries; ++i) {
        if (table[i] != english.table[i]) {
            return Edition::OtherTable;
        }
    }
    for (int i = 0; i < english.fileCount; ++i) {
        if (!fontSha256[i] || std::strcmp(fontSha256[i], english.files[i].sha256) != 0) {
            return Edition::OtherFonts;
        }
    }
    return Edition::English;
}

void Attach(const Sites &sites, const Game &game)
{
    Keep(sites, game);
    // The edition: the game's table as it is before anything here changes it, and the font files' SHA-256.
    wchar_t exe[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring folder = n > 0 && n < MAX_PATH ? std::wstring(exe, n) : std::wstring();
    folder.resize(folder.find_last_of(L'\\') == std::wstring::npos ? 0 : folder.find_last_of(L'\\') + 1);
    char hex[kMaxFontFiles][65];
    const char *sha[kMaxFontFiles] = {};
    const int files = game.english.fileCount < kMaxFontFiles ? game.english.fileCount : kMaxFontFiles;
    for (int i = 0; i < files; ++i) {
        const std::wstring path = folder + game.english.files[i].path;
        if (!folder.empty() && core::exe::Sha256File(path.c_str(), hex[i], nullptr)) {
            sha[i] = hex[i];
        }
        core_log("accented letters: %ls: %s", game.english.files[i].path, sha[i] ? sha[i] : "cannot be read");
    }
    const Edition edition = game.english.fileCount > kMaxFontFiles
                                ? Edition::OtherFonts
                                : CheckEdition(game.english, core::site::At<unsigned char>(game.table), sha);
    if (edition != Edition::English) {
        core_log("accented letters: the %s not the English edition's; every letter as the game draws it",
                 edition == Edition::OtherTable ? "game's letter table is" : "font files are");
        return;
    }
    struct One {
        const Site *site;
        void *detour;
        void **original;
    } ones[] = {
        {&sites.drawGlyph, reinterpret_cast<void *>(&DrawGlyph_detour), reinterpret_cast<void **>(&o_drawGlyph)},
        {&sites.richDrawGlyph, reinterpret_cast<void *>(&RichDrawGlyph_detour),
         reinterpret_cast<void **>(&o_richDrawGlyph)},
        {&sites.textWidth, reinterpret_cast<void *>(&TextWidth_detour), reinterpret_cast<void **>(&o_textWidth)},
        {&sites.charWidth, reinterpret_cast<void *>(&CharWidth_detour), reinterpret_cast<void **>(&o_charWidth)},
    };
    int installed = 0;
    for (const One &o : ones) {
        if (!core::site::Matches(*o.site)) {
            core_log("accented letters: %s at 0x%lx does not match; its letters as the game draws them", o.site->name,
                     static_cast<unsigned long>(o.site->address));
            continue;
        }
        if (!core_hook_install(o.site->name, reinterpret_cast<void *>(o.site->address), o.detour, o.original)) {
            core_log("accented letters: %s could not be hooked; its letters as the game draws them", o.site->name);
            continue;
        }
        ++installed;
    }
    core_log("accented letters: each font's own letter images (%d of 4 functions)", installed);
}

const core::site::Detour *Detours(const Sites &sites, const Game &game, int *count)
{
    Keep(sites, game);
    static core::site::Detour detours[4];
    detours[0] = core::site::Detour{&sites.drawGlyph, reinterpret_cast<void *>(&DrawGlyph_detour)};
    detours[1] = core::site::Detour{&sites.richDrawGlyph, reinterpret_cast<void *>(&RichDrawGlyph_detour)};
    detours[2] = core::site::Detour{&sites.textWidth, reinterpret_cast<void *>(&TextWidth_detour)};
    detours[3] = core::site::Detour{&sites.charWidth, reinterpret_cast<void *>(&CharWidth_detour)};
    *count = 4;
    return detours;
}

} // namespace core::lang::glyphs
