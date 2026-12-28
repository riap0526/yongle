// See glyphs.h.
#include "core/lang/glyphs.h"

#include "core/assets/sg3.h"
#include "core/diag/guard.h"
#include "core/log.h"
#include "core/platform/exe_identity.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace core::lang::glyphs {
namespace {

namespace made = core::lang::made_letters;
using core::site::Original;
using core::site::Site;

constexpr int kEntries = 224; // characters 0x20 .. 0xff

struct Pair {
    unsigned char a, b; // two Windows-1252 characters
    unsigned switchBit;
};
const Pair kPairs[] = {
    {0xe0, 0xe2, kLower},    {0xe8, 0xea, kLower},    {0xec, 0xee, kLower}, {0xf2, 0xf4, kLower},
    {0xf9, 0xfb, kLower},    {0xc8, 0xca, kCapitalE},
};

// Every font's own letters from 0x80 (È only without kCapitalE).
constexpr unsigned char kOwn[] = {
    0xe0, 0xe1, 0xe2, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xeb, 0xec, 0xed, 0xee, 0xef, 0xf1, // à .. ñ without ã, ð
    0xf2, 0xf3, 0xf4, 0xf6, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0x9c, 0xdf,                               // ò .. ü, œ, ß
    0xc0, 0xc1, 0xc2, 0xc4, 0xc5, 0xc6, 0xc8, 0xc9, 0xca, 0xcc, 0xcd, 0xce, 0xd1,                   // À .. Ñ without Ã, Ç, Ë, Ï, Ð
    0xd2, 0xd3, 0xd4, 0xd6, 0xd8, 0xd9, 0xda, 0xdb, 0xdc, 0x8c, 0xa1, 0xbf, 0xb0,                   // Ò .. Ü, Œ, ¡ ¿ °
};
constexpr unsigned char kNoBreakSpace = 0xa0;
constexpr unsigned char kStandIn = 'n'; // the letter whose image is another for the length of a call

// An image's entry, the same in both games: 72 bytes, where its pixels are (a pointer the game takes for none from 2 GB up),
// its width and height (16 bits each) and whether the pixels are packed (byte 0xff, n: n transparent; another byte n:
// n pixels follow; the font of one color is drawn by a function that knows no more than 16 at a time).
constexpr int kLongestRun = 15;
constexpr size_t kEntrySize = 72, kEntryPixels = 0, kEntryWidth = 0x14, kEntryHeight = 0x16, kEntryPacked = 0x33;

using DrawGlyph_fn = int(__cdecl *)(int font, int character, int x, int y);
using RichDrawGlyph_fn = int(__cdecl *)(int font, int character, int x, int y, int measure);
using CharWidth_fn = int(__cdecl *)(int character, int font);

DrawGlyph_fn o_drawGlyph = nullptr;
RichDrawGlyph_fn o_richDrawGlyph = nullptr;
TextWidth_fn o_textWidth = nullptr;
CharWidth_fn o_charWidth = nullptr;
WidthFirst_fn g_widthFirst = nullptr;
const Site *g_drawGlyph = nullptr, *g_richDrawGlyph = nullptr, *g_textWidth = nullptr, *g_charWidth = nullptr;
Game g_game{0, nullptr, 0, Fonts{nullptr, 0, nullptr}, Heights{nullptr, nullptr, 0, nullptr, 0}, English{nullptr, 0, nullptr}};
core::diag::Feature g_feature{"accented letters (core/lang/glyphs)"};

// --- the letters we make ---

bool g_making = false;            // the table has our numbers, letters are made
unsigned char g_own[kEntries];    // the game's own table, as it was before
unsigned char g_shown[kEntries];  // Prepare's answer
enum class Asked { NotYet, English, Other };
Asked g_edition = Asked::NotYet;
ReadImage g_read = nullptr;
std::wstring g_fontFile;

// Prepare's answer: the fonts' own letters, those we make only while they are made. (Known to be the English edition.)
void Show(const unsigned char *table, bool made)
{
    for (int c = 0x20; c < 0x100; ++c) {
        const unsigned char ch = static_cast<unsigned char>(c);
        const bool there = HasImage(ch, 0) || (made && (ch == kNoBreakSpace || made::Known(ch)));
        g_shown[c - 0x20] = c < 0x80 ? table[c - 0x20] : there ? 1 : 0;
    }
}

struct LetterPicture { // one character from 0x80 of a font
    bool tried = false, there = false;
    made::Made made;            // of a letter we make; of the font's own only `up`
    std::vector<BYTE> packed;   // as the game's images are
};
struct FontLetters {
    unsigned char numbers[kEntries]; // the table with this font's changes
    std::map<int, made::Picture> images; // no size: cannot be read
    LetterPicture letters[128];
};
FontLetters *g_letters[kMaxFonts] = {};

unsigned SwitchesOf(int group)
{
    return group > 0 && group < g_game.fonts.count ? g_game.fonts.switches[group] : 0;
}

int GroupOf(int font)
{
    const int group = g_game.fonts.groupOf ? g_game.fonts.groupOf(font) : 0;
    return group > 0 && group < g_game.fonts.count && group < kMaxFonts ? group : 0;
}

bool ReadFromFile(int group, int number, made::Picture *out)
{
    static core::assets::Sg3Pack pack;
    static const bool open = pack.Open(g_fontFile.c_str());
    if (!open) {
        return false;
    }
    const int index = pack.GroupFirst(group) + number - 1;
    int w = 0, h = 0;
    std::vector<WORD> pixels;
    if (index < 0 || !pack.Size(index, &w, &h) || w > 128 || h > 128 || !pack.Decode565(index, made::kNone, &pixels)) {
        return false;
    }
    *out = made::Picture(w, h);
    out->pixels.assign(pixels.begin(), pixels.end());
    return true;
}

FontLetters &LettersOf(int group)
{
    if (!g_letters[group]) {
        FontLetters *f = new FontLetters;
        std::memcpy(f->numbers, g_own, kEntries);
        Change changes[kMaxChanges];
        const int n = Changes(g_own, g_game.fixes, g_game.fixCount, SwitchesOf(group), changes);
        for (int i = 0; i < n; ++i) {
            f->numbers[changes[i].index] = changes[i].value;
        }
        g_letters[group] = f;
    }
    return *g_letters[group];
}

const made::Picture *ImageOf(int group, unsigned char c)
{
    FontLetters &f = LettersOf(group);
    const int number = c < 0x20 || (c >= 0x80 && !HasImage(c, SwitchesOf(group))) ? 0 : f.numbers[c - 0x20];
    if (number == 0) {
        return nullptr;
    }
    auto at = f.images.find(number);
    if (at == f.images.end()) {
        made::Picture p;
        if (!g_read(group, number, &p)) {
            p = made::Picture();
        }
        at = f.images.emplace(number, std::move(p)).first;
    }
    return at->second.width > 0 ? &at->second : nullptr;
}

std::vector<BYTE> Packed(const made::Picture &p)
{
    std::vector<BYTE> out;
    for (int y = 0; y < p.height; ++y) {
        for (int x = 0; x < p.width;) {
            const bool none = p.At(x, y) == made::kNone;
            int n = 1;
            while (x + n < p.width && n < kLongestRun && (p.At(x + n, y) == made::kNone) == none) {
                ++n;
            }
            if (none) {
                out.push_back(0xff);
            }
            out.push_back(static_cast<BYTE>(n));
            for (int i = 0; !none && i < n; ++i) {
                out.push_back(static_cast<BYTE>(p.At(x + i, y) & 0xff));
                out.push_back(static_cast<BYTE>(p.At(x + i, y) >> 8));
            }
            x += n;
        }
    }
    return out;
}

// A character from 0x80 in a font: one we make (packed not empty), or one of the font's own that starts higher than a
// plain letter by an amount only its image tells; nullptr: neither.
const LetterPicture *Find(int group, unsigned char c)
{
    if (!g_making || group == 0 || c < 0x80) {
        return nullptr;
    }
    LetterPicture &l = LettersOf(group).letters[c - 0x80];
    if (!l.tried) {
        l.tried = true;
        const unsigned s = SwitchesOf(group);
        const made::Kind kind(s & kEdged ? made::Stroke::Edged : s & kDark ? made::Stroke::Dark : made::Stroke::Light,
                              (s & kShortCapitals) != 0);
        const made::Own own = [group](unsigned char of) { return ImageOf(group, of); };
        if (IsMade(c, s)) {
            l.there = made::Make(c, kind, own, &l.made);
            if (l.there) {
                l.packed = Packed(l.made.picture);
                l.there = reinterpret_cast<INT_PTR>(l.packed.data()) > 0;
            }
            if (!l.there) {
                core_log("accented letters: 0x%02x cannot be made in font %d; left to the game", c, group);
            }
        }
        else {
            l.there = made::OwnUp(c, kind, own, &l.made.up);
        }
    }
    return l.there ? &l : nullptr;
}

// The table outside the calls: every letter we make in some font has a number, the no-break space none.
void UseOurTable()
{
    unsigned char *table = core::site::At<unsigned char>(g_game.table);
    std::memcpy(g_own, table, kEntries);
    g_making = true;
    for (int c = 0x80; c < 0x100; ++c) {
        if (table[c - 0x20] == 0 && made::Known(static_cast<unsigned char>(c))) {
            table[c - 0x20] = table[kStandIn - 0x20];
        }
    }
    table[kNoBreakSpace - 0x20] = 0;
}

void UseGamesTable()
{
    if (g_making) {
        g_making = false;
        std::memcpy(core::site::At<unsigned char>(g_game.table), g_own, kEntries);
        Show(g_own, false); // the texts asked about from now on
    }
}

// The changes made around one call, with what was there before. There is one set: none of the four functions calls another
// of them. A call that did not come back (an error in the game's drawing, for which the module that drew left it) has its
// changes still here at the next one.
constexpr int kMaxApplied = kMaxChanges + 128;
struct Applied {
    int count = 0;
    Change change[kMaxApplied];
    unsigned char before[kMaxApplied];
    unsigned char *entry = nullptr; // the stand-in's, and what was in it
    unsigned char entryBefore[kEntrySize];
};
Applied g_applied;

struct ApplyCall {
    int font;
    int character;    // the one drawn or measured; -1: a text
    const char *text; // the text measured
    Applied *applied;
    int wider = 0;    // what the game does not count in it
};

void Set(Applied *a, unsigned char c, unsigned char value)
{
    unsigned char *table = core::site::At<unsigned char>(g_game.table);
    if (table[c - 0x20] != value && a->count < kMaxApplied) {
        a->change[a->count] = Change{static_cast<unsigned char>(c - 0x20), value};
        a->before[a->count] = table[c - 0x20];
        table[c - 0x20] = value;
        ++a->count;
    }
}

short WidthIn(const unsigned char *entry)
{
    short w;
    std::memcpy(&w, entry + kEntryWidth, sizeof(w));
    return w;
}

unsigned char *StandInEntry(int font)
{
    const int number = core::site::At<unsigned char>(g_game.table)[kStandIn - 0x20];
    return number != 0 && g_game.heights.imageEntry ? g_game.heights.imageEntry(font + number - 1) : nullptr;
}

// One letter we make: the stand-in's number and, in its entry, our picture. One that cannot be made: the game's number.
void ApplyLetter(int font, int group, unsigned char c, Applied *a)
{
    const LetterPicture *l = IsMade(c, SwitchesOf(group)) ? Find(group, c) : nullptr;
    unsigned char *entry = l ? StandInEntry(font) : nullptr;
    if (!entry) {
        if (made::Known(c) && !(group != 0 && HasImage(c, SwitchesOf(group)))) {
            Set(a, c, g_own[c - 0x20]);
        }
        return;
    }
    std::memcpy(a->entryBefore, entry, kEntrySize);
    a->entry = entry;
    const BYTE *const pixels = l->packed.data();
    const short w = static_cast<short>(l->made.picture.width), h = static_cast<short>(l->made.picture.height);
    std::memcpy(entry + kEntryPixels, &pixels, sizeof(pixels));
    std::memcpy(entry + kEntryWidth, &w, sizeof(w));
    std::memcpy(entry + kEntryHeight, &h, sizeof(h));
    entry[kEntryPacked] = 1;
    Set(a, c, core::site::At<unsigned char>(g_game.table)[kStandIn - 0x20]);
}

// A text to measure: the letters we make count nothing for the game (no number) and are added here, each as wide as the
// game would count it; a no-break space as a space.
void ApplyText(ApplyCall *c, int group)
{
    constexpr int kLongest = 10000; // as the game: no more characters are looked at
    int counts[128] = {}, any = 0;
    for (int i = 0; i < kLongest && c->text[i]; ++i) {
        const unsigned char ch = static_cast<unsigned char>(c->text[i]);
        if (ch >= 0x80 && (ch == kNoBreakSpace || made::Known(ch))) {
            ++counts[ch - 0x80];
            ++any;
        }
    }
    if (any == 0) {
        return;
    }
    const TextWidth_fn width = Original(o_textWidth, *g_textWidth);
    const char plain[] = {static_cast<char>(kStandIn), 0};
    const unsigned char *const entry = StandInEntry(c->font);
    const int apart = entry ? width(plain, c->font) - WidthIn(entry) : 0; // the space after each letter
    c->wider += counts[kNoBreakSpace - 0x80] > 0 ? counts[kNoBreakSpace - 0x80] * width(" ", c->font) : 0;
    for (int i = 0; i < 128; ++i) {
        const unsigned char ch = static_cast<unsigned char>(i + 0x80);
        if (counts[i] == 0 || ch == kNoBreakSpace || (group != 0 && HasImage(ch, SwitchesOf(group)))) {
            continue;
        }
        const LetterPicture *l = entry && IsMade(ch, SwitchesOf(group)) ? Find(group, ch) : nullptr;
        Set(c->applied, ch, l ? 0 : g_own[ch - 0x20]);
        c->wider += l ? counts[i] * (l->made.picture.width + apart) : 0;
    }
}

void ApplyNow(void *p)
{
    ApplyCall &c = *static_cast<ApplyCall *>(p);
    Change changes[kMaxChanges];
    const int group = GroupOf(c.font);
    const int n = Changes(core::site::At<unsigned char>(g_game.table), g_game.fixes, g_game.fixCount, SwitchesOf(group), changes);
    for (int i = 0; i < n; ++i) {
        Set(c.applied, static_cast<unsigned char>(changes[i].index + 0x20), changes[i].value);
    }
    if (g_making && c.text) {
        ApplyText(&c, group);
    }
    else if (g_making && c.character >= 0x80) {
        ApplyLetter(c.font, group, static_cast<unsigned char>(c.character), c.applied);
    }
}

void UndoNow(void *p)
{
    Applied &a = *static_cast<Applied *>(p);
    if (a.entry) {
        std::memcpy(a.entry, a.entryBefore, kEntrySize);
        a.entry = nullptr;
    }
    unsigned char *table = core::site::At<unsigned char>(g_game.table);
    for (int i = a.count - 1; i >= 0; --i) {
        table[a.change[i].index] = a.before[i];
    }
    a.count = 0;
}

// The font's table in place: nothing when the feature is off; on an error the game's own table (logged once by the
// guard) and the feature off. Returns what the game does not count of the text's width.
int Apply(int font, int character, const char *text)
{
    Applied *const a = &g_applied;
    if (a->count > 0 || a->entry) {
        UndoNow(a);
        core_log("accented letters: a call before this one did not come back; the letter table and image put back");
    }
    if (!core::diag::Enabled(g_feature)) {
        UseGamesTable(); // switched off since: before the game reads it
        return 0;
    }
    ApplyCall c{font, character, text, a};
    if (!core::diag::Guarded(g_feature, &ApplyNow, &c)) {
        UndoNow(a);
        UseGamesTable();
        core_log("accented letters: the game's own letter table from now on (an error)");
        return 0;
    }
    return c.wider;
}

void Undo()
{
    Applied *const a = &g_applied;
    if (a->count > 0 || a->entry) {
        if (!core::diag::Enabled(g_feature)) {
            UndoNow(a); // switched off during the call: the game's table back all the same
        }
        else if (!core::diag::Guarded(g_feature, &UndoNow, a)) {
            core_log("accented letters: the letter table could not be put back (an error)");
        }
    }
    if (!core::diag::Enabled(g_feature)) {
        UseGamesTable();
    }
}

int HeightOf(int image)
{
    const unsigned char *entry = g_game.heights.imageEntry(image);
    short h = -1;
    if (entry) {
        std::memcpy(&h, entry + kEntryHeight, sizeof(h));
    }
    return h;
}

struct ShiftCall {
    int font;
    int character; // as the functions take it: character - 0x20, its low byte used
    bool rich;
    int dy;
};

// With the font's table in place: how far down to move the y the game is given (the game's own lift added back, ours
// taken off): a letter with an accent above is lifted by its accent (its image's height above its plain letter's),
// one we make by what was made above the plain letter's rows, ç, ø, Ø and ß by what puts the letter in them on the line,
// any other character from 0x80 not at all, as the plain letters (its image starts on their top row: the marks of
// the inverted question mark hang below the line, other signs are as tall as the letters).
void ShiftNow(void *p)
{
    ShiftCall &s = *static_cast<ShiftCall *>(p);
    s.dy = 0;
    const unsigned char c = static_cast<unsigned char>((s.character & 0xff) + 0x20);
    const Heights &h = g_game.heights;
    if (c < 0x80 || !h.imageEntry || (!s.rich && !h.drawLineHeight)) {
        return; // the game lifts nothing below 0x80
    }
    const unsigned char *table = core::site::At<unsigned char>(g_game.table);
    const int glyph = table[c - 0x20];
    if (glyph == 0) {
        return;
    }
    const int height = HeightOf(s.font + glyph - 1);
    if (height < 0) {
        return;
    }
    int ours = 0;
    const unsigned char plain = PlainLetter(c);
    if (const LetterPicture *l = Find(GroupOf(s.font), c)) {
        ours = l->made.up;
    }
    else if (plain != 0) {
        const int plainGlyph = table[plain - 0x20];
        const int plainHeight = plainGlyph != 0 ? HeightOf(s.font + plainGlyph - 1) : -1;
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
    Apply(font, (character & 0xff) + 0x20, nullptr);
    const int r = Original(o_drawGlyph, *g_drawGlyph)(font, character, x, Shifted(font, character, false, y));
    Undo();
    return r;
}

int __cdecl RichDrawGlyph_detour(int font, int character, int x, int y, int measure)
{
    Apply(font, (character & 0xff) + 0x20, nullptr);
    const int y2 = measure == 0 ? Shifted(font, character, true, y) : y;
    const int r = Original(o_richDrawGlyph, *g_richDrawGlyph)(font, character, x, y2, measure);
    Undo();
    return r;
}

int __cdecl TextWidth_detour(const char *text, int font)
{
    int width = 0;
    if (g_widthFirst && g_widthFirst(text, font, &width)) {
        return width;
    }
    const int wider = Apply(font, -1, text);
    const int r = Original(o_textWidth, *g_textWidth)(text, font);
    Undo();
    return r + wider;
}

int __cdecl CharWidth_detour(int character, int font)
{
    Apply(font, character & 0xff, nullptr);
    const bool space = g_making && (character & 0xff) == kNoBreakSpace;
    const int r = Original(o_charWidth, *g_charWidth)(space ? ' ' : character, font);
    Undo();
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
            std::swap(value[p.a - 0x20], value[p.b - 0x20]);
        }
    }
    if (switches & kPlainE) {
        value[0xc9 - 0x20] = value[0xc8 - 0x20]; // É: with kCapitalE that is the image before Ê's
    }
    if (switches & kCapitalO) {
        const unsigned char first = value[0xd3 - 0x20]; // the four in the table's order: Ó Ô Ò Ö
        value[0xd3 - 0x20] = value[0xd4 - 0x20];
        value[0xd4 - 0x20] = value[0xd2 - 0x20];
        value[0xd2 - 0x20] = value[0xd6 - 0x20];
        value[0xd6 - 0x20] = first;
    }
    int n = 0;
    for (int i = 0; i < kEntries && n < kMaxChanges; ++i) {
        if (value[i] != table[i]) {
            out[n++] = Change{static_cast<unsigned char>(i), value[i]};
        }
    }
    return n;
}

bool HasImage(unsigned char c, unsigned switches)
{
    return !(c == 0xc8 && (switches & kCapitalE)) && std::find(std::begin(kOwn), std::end(kOwn), c) != std::end(kOwn);
}

bool IsMade(unsigned char c, unsigned switches)
{
    return made::Known(c) && !HasImage(c, switches);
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

const unsigned char *Prepare(const Sites &sites, const Game &game)
{
    Keep(sites, game);
    g_edition = Asked::Other;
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
    const unsigned char *const table = core::site::At<unsigned char>(game.table);
    const Edition edition =
        game.english.fileCount > kMaxFontFiles ? Edition::OtherFonts : CheckEdition(game.english, table, sha);
    if (edition != Edition::English) {
        core_log("accented letters: the %s not the English edition's; every letter as the game draws it",
                 edition == Edition::OtherTable ? "game's letter table is" : "font files are");
        return nullptr;
    }
    g_edition = Asked::English;
    g_fontFile = files > 0 ? folder + game.english.files[0].path : std::wstring();
    for (const Site *site : {&sites.drawGlyph, &sites.richDrawGlyph, &sites.textWidth, &sites.charWidth}) {
        if (!core::site::Matches(*site)) {
            return nullptr; // Attach says which
        }
    }
    Show(table, true);
    return g_shown;
}

void Attach(const Sites &sites, const Game &game)
{
    if (g_edition == Asked::NotYet) {
        Prepare(sites, game);
    }
    if (g_edition != Asked::English) {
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
    if (installed == 4) {
        g_read = &ReadFromFile;
        UseOurTable();
    }
    else {
        Show(core::site::At<unsigned char>(game.table), false);
    }
    core_log("accented letters: each font's own letter images (%d of 4 functions)%s", installed,
             g_making ? "; those a font does not have are put together from its own" : "");
}

bool Letter(int group, unsigned char c, made::Picture *out, int *up)
{
    struct Call {
        int group;
        unsigned char c;
        made::Picture *out;
        int *up;
        bool there;
    } call{group, c, out, up, false};
    if (!g_making || !core::diag::Enabled(g_feature) || group <= 0 || group >= g_game.fonts.count || group >= kMaxFonts) {
        return false;
    }
    const auto look = [](void *p) {
        Call &call = *static_cast<Call *>(p);
        const LetterPicture *l = Find(call.group, call.c);
        const made::Picture *image = l && !l->packed.empty() ? &l->made.picture : ImageOf(call.group, call.c);
        if (!image) {
            return;
        }
        *call.out = *image;
        const unsigned char plain = PlainLetter(call.c);
        const made::Picture *under = !l && plain != 0 ? ImageOf(call.group, plain) : nullptr;
        *call.up = l ? l->made.up : under ? image->height - under->height : 0;
        call.there = true;
    };
    if (!core::diag::Guarded(g_feature, look, &call)) {
        UseGamesTable();
        core_log("accented letters: the game's own letter table from now on (an error)");
        return false;
    }
    return call.there;
}

int GamesNumber(unsigned char character, int now)
{
    return g_making && character >= 0x20 ? g_own[character - 0x20] : now;
}

void MakeForTest(ReadImage read)
{
    UseGamesTable();
    for (FontLetters *&f : g_letters) {
        delete f;
        f = nullptr;
    }
    g_read = read;
    if (read) {
        UseOurTable();
    }
}

TextWidth_fn AskWidthFirst(WidthFirst_fn first)
{
    if (o_textWidth) {
        g_widthFirst = first;
    }
    return o_textWidth;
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
