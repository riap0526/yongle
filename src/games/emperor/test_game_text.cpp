// Offline test of the texts in a language's own font next to the game's own code: games/emperor/language's addresses and
// core/lang's font_text, text_lines, message_text and text_cut on your own Emperor.exe 1.0.1.0 (--exe <path>, only read; its
// image lies at its own address in this program) and the messages of your own EmperorMM.eng (--messages <path>). The images
// are fake functions. No game, no DLL.
//
// The messages: the game's function lays each of its texts out, ours the same text with one Chinese character at the end;
// in letters that are as far apart as the game's (12 pixels), both have to say the same: how many rows, how high, which
// picture where, which links; and which lines are headings. Every link's letters are where a click on it counts. Then texts of Chinese characters made from the same
// messages, in the widths and heights of the game's windows: all of it can be scrolled to, and nothing leaves its width.
// And what the game writes in English: the same to the pixel before anything is hooked and after, whether the language has
// a font of its own or not.
#include "core/diag/guard.h"
#include "core/hook/hook.h"
#include "core/lang/cjk/utf8.h"
#include "core/lang/font_text.h"
#include "core/lang/glyphs.h"
#include "core/lang/hooks.h"
#include "core/lang/pack.h"
#include "core/lang/setting.h"
#include "core/log.h"
#include "games/emperor/language.h"
#include "games/emperor/test_exe_image.h"

#include "../proxy/ddraw/made_font.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

// Linked for language.cpp, never called by what is tested here.
namespace core::output {
void SetNoticeFromFirstFrame(const char *, unsigned) {}
} // namespace core::output
namespace core::lang {
bool g_failed = false;
bool FontsNamed() { return true; }
void FontsFailed() { g_failed = true; }
void UseLetters(const unsigned char *) {}
const std::string &Current()
{
    static const std::string none;
    return none;
}
namespace hooks {
void Attach(const core::site::Site &, const core::site::Site &, const GameFiles &) {}
const core::site::Detour *Detours(const core::site::Site &, const core::site::Site &, int *) { return nullptr; }
} // namespace hooks
namespace setting {
void Register(const GameFiles &) {}
const std::vector<Language> &Offered()
{
    static const std::vector<Language> none;
    return none;
}
} // namespace setting
} // namespace core::lang

namespace {

using namespace exe_image;
using made_font::S;
using made_font::Utf8;
namespace font_text = core::lang::font_text;
namespace cjk = core::lang::cjk;

int g_failures = 0;
void Check(bool ok, const char *what)
{
    if (!ok) {
        ++g_failures;
    }
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

// ---- the images ----

constexpr int kWide = 1000, kHigh = 24000;
constexpr uint16_t kGround = 0x0400, kDark = 0x0821;
std::vector<uint16_t> g_picture(static_cast<size_t>(kWide) * kHigh, kGround);
constexpr int kFontIds = 100000, kPictureIds = 900000; // a font's first image: kFontIds + 1000 * its number

// Every font's letters have a color of their own, light on a dark edge.
uint16_t ColorOf(int font)
{
    return static_cast<uint16_t>(0xF800 | (32 + font) << 5 | font);
}
int FontId(int number)
{
    return kFontIds + 1000 * number;
}
int PictureHeight(int number)
{
    return 16 + number * 37 % 300; // the game leaves one that is lower than a row out
}

int __fastcall ImageGetId(void *, int, int group)
{
    return group > 0x1e00 && group <= 0x1e1d ? FontId(group - 0x1e00) : group == 0xa ? kPictureIds : 1;
}
unsigned char *__fastcall ImageGet(void *, int, int image)
{
    static unsigned char entry[72];
    const bool picture = image >= kPictureIds;
    *reinterpret_cast<short *>(entry + 0x14) = static_cast<short>(picture ? 100 : 7);
    *reinterpret_cast<short *>(entry + 0x16) = static_cast<short>(picture ? PictureHeight(image - kPictureIds + 1) : 10);
    return entry;
}

struct Picture {
    int id, x, y;
    bool operator==(const Picture &) const = default;
};
std::vector<Picture> g_pictures;
std::map<int, std::set<int>> g_rows; // a line of the game's letters: its y, the fonts in it

void Dot(int x, int y, uint16_t color)
{
    const int *clip = &G<int>(0x10c7318); // bottom, top, right, left
    if (x >= clip[3] && x < clip[2] && y >= clip[1] && y < clip[0] && x < kWide && y < kHigh) {
        g_picture[static_cast<size_t>(y) * kWide + x] = color;
    }
}
void __cdecl ImageDraw(int id, int x, int y, int, int, int)
{
    if (id >= kPictureIds) {
        g_pictures.push_back({id, x, y});
        return;
    }
    const int font = (id - kFontIds) / 1000;
    g_rows[y].insert(font);
    for (int pass = 0; pass < 2; ++pass) {
        for (int dy = 0; dy < 9; ++dy) {
            for (int dx = 0; dx < 6; ++dx) {
                Dot(x + dx + 1 - pass, y + dy + 1 - pass, pass ? ColorOf(font) : kDark);
            }
        }
    }
}
int __fastcall Nothing(void *, int)
{
    return 0;
}

void Images()
{
    Fake(0x408170, &ImageGetId);
    Fake(0x408100, &ImageGet);
    Fake(0x413960, &ImageDraw);
    Fake(0x4df630, &Nothing); // text_draw asks for a field that is typed in: none
    G<uint16_t *>(0x1156df8) = g_picture.data();
    G<int>(0x10de000) = kWide * 2;
    G<int>(0x1156ddc) = 2;
    int *clip = &G<int>(0x10c7318);
    clip[0] = kHigh;
    clip[1] = 0;
    clip[2] = kWide;
    clip[3] = 0;
}

// ---- the messages ----

using Message_fn = void(__cdecl *)(const char *text, int x, int y, int width, int mode);
const Message_fn g_message = reinterpret_cast<Message_fn>(0x50e1c0);
constexpr int kX = 40, kY = 32, kColumns = 30;
constexpr int kNoEnd = 100000000; // a width no line fills
constexpr int kLinkWidth = 440;   // for the links: the game takes some of a much longer line's twice

struct Link {
    int number, top, bottom;
    bool operator==(const Link &) const = default;
};
struct Shown {
    int height = 0;
    std::vector<Picture> pictures;
    std::vector<Link> links;
};

void Ready(int body, int link)
{
    G<int>(0x10bf554) = FontId(body);
    G<int>(0x10bf550) = FontId(link);
    G<int>(0x10bf52c) = kColumns;
}
void NoLinks()
{
    reinterpret_cast<void(__cdecl *)()>(0x50e190)();
}

int Count(const std::string &text, int width)
{
    NoLinks();
    G<int>(0x10c73d4) = 0;
    G<int>(0x10bf518) = 777;
    g_message(text.c_str(), kX, kY, width, 1);
    return G<int>(0x10bf518);
}

int g_inkEnd = 0; // rows of the picture that may have something

Shown Draw(const std::string &text, int width, int first, int visible)
{
    std::fill_n(g_picture.begin(), static_cast<size_t>(g_inkEnd) * kWide, kGround);
    g_inkEnd = std::min(kHigh, kY + visible * 16 + 64);
    g_pictures.clear();
    g_rows.clear();
    NoLinks();
    G<int>(0x10c73d4) = 0;
    G<int>(0x10bf510) = first;
    G<int>(0x10bf51c) = visible;
    g_message(text.c_str(), kX, kY, width, 0);
    Shown out;
    out.height = G<int>(0x10c73d4);
    out.pictures = g_pictures;
    const int *l = &G<int>(0x10bead8);
    for (int i = 0; i < G<int>(0x10beacc); ++i, l += 5) {
        out.links.push_back({l[4], l[2], l[3]});
    }
    return out;
}

// All of a text; the game counts too few rows for some.
Shown DrawAll(const std::string &text, int width)
{
    return Draw(text, width, 0, Count(text, width) + 40);
}

// What stands in the picture: the lines (rows with something in them one after another) and the fonts by their colors.
struct Line {
    int top, end;
    std::set<int> fonts;
};
std::vector<Line> Lines(int *left, int *right)
{
    std::vector<Line> out;
    *left = kWide;
    *right = 0;
    bool open = false;
    for (int y = 0; y < g_inkEnd; ++y) {
        const uint16_t *row = &g_picture[static_cast<size_t>(y) * kWide];
        bool any = false;
        for (int x = 0; x < kWide; ++x) {
            if (row[x] == kGround) {
                continue;
            }
            *left = std::min(*left, x);
            *right = std::max(*right, x + 1);
            if (!any && !open) {
                out.push_back({y, y, {}});
            }
            any = open = true;
            const int font = row[x] & 31;
            if (font && row[x] == ColorOf(font)) {
                out.back().fonts.insert(font);
            }
        }
        if (any) {
            out.back().end = y + 1;
        }
        open = any;
    }
    return out;
}

std::vector<std::string> g_texts;

bool ReadMessages(const char *path)
{
    std::vector<BYTE> f;
    if (!ReadAll(path, &f) || f.size() < 0x13898) {
        return false;
    }
    for (int i = 0; i < 1000; ++i) {
        int offset;
        std::memcpy(&offset, &f[0x18 + static_cast<size_t>(i) * 80 + 0x4c], 4);
        const size_t at = 0x13898 + static_cast<size_t>(offset);
        if (offset <= 0 || at >= f.size()) {
            continue;
        }
        const void *end = std::memchr(&f[at], 0, f.size() - at);
        if (end) {
            const std::string s(reinterpret_cast<const char *>(&f[at]), static_cast<const char *>(end));
            if (!s.empty()) {
                g_texts.push_back(s);
            }
        }
    }
    return true;
}

// The game draws an empty line above a picture, but does not count it (0x50e37d): its window cannot be scrolled to the last
// row of such a text.
int NotCounted(const std::string &text)
{
    int rows = 0;
    bool any = false;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '@' && i + 1 < text.size() && std::strchr("PLGHB", text[i + 1])) {
            const bool picture = text[++i] == 'G';
            rows += picture && !any && i > 1;
            any = any && (text[i] == 'H' || text[i] == 'B');
            while (picture && i + 1 < text.size() && text[i + 1] >= '0' && text[i + 1] <= '9') {
                ++i;
            }
            if (picture && i + 1 < text.size()) {
                ++i; // the character after the number is taken away
            }
            continue;
        }
        any = any || text[i] != ' ';
    }
    return rows;
}

const std::string kHan = Utf8(0x570b); // a character of the made font

struct Seen { // a text by the game's function, for every part of it that is looked at
    int total;
    std::vector<Shown> parts;
    std::vector<Link> links;
    std::vector<int> headings;
};
constexpr int kParts = 4;
std::vector<Seen> g_game;

struct Part {
    int first, visible;
};
Part PartOf(int k, int total)
{
    switch (k) {
    case 0: return {0, total + 40};
    case 1: return {total / 3, 7};
    case 2: return {total / 2, 12};
    default: return {total > 9 ? total - 9 : 0, 9};
    }
}

// The fonts of a line but the links': 0 when it has only a link.
int HeadingOf(const std::set<int> &fonts, int link)
{
    for (const int f : fonts) {
        if (f != link) {
            return f;
        }
    }
    return 0;
}

constexpr int kSmall = 0x17, kSmallLink = 0x19, kBody = 0x14, kBodyLink = 0x18;

void ByTheGame()
{
    for (const std::string &t : g_texts) {
        const std::string text = t + "x";
        Seen s;
        Ready(kSmall, kSmallLink);
        s.total = Count(text, kNoEnd);
        for (int k = 0; k < kParts; ++k) {
            const Part p = PartOf(k, s.total);
            s.parts.push_back(Draw(text, kNoEnd, p.first, p.visible));
        }
        s.links = DrawAll(text, kLinkWidth).links;
        Ready(kBody, kBodyLink);
        DrawAll(text, kNoEnd);
        for (const auto &[y, fonts] : g_rows) {
            s.headings.push_back(HeadingOf(fonts, kBodyLink));
        }
        g_game.push_back(std::move(s));
    }
}

void Told(int *told, size_t i, const char *what, long a, long b)
{
    if (++*told <= 8) {
        std::printf("  text %d: %s: the game's %ld, ours %ld: %.70s\n", static_cast<int>(i), what, a, b, g_texts[i].c_str());
    }
}

// After a whole text is drawn: the letters in the links' color are inside the links' fields (the made font's letters are a
// little higher than those of a real one), and in each there are some. A page of more links than the game has room for: only
// the ones it has.
bool LinksWhereTheyShow()
{
    const uint16_t color = ColorOf(kSmallLink);
    const int count = G<int>(0x10beacc), *fields = &G<int>(0x10bead8);
    std::vector<int> found(static_cast<size_t>(count));
    int outside = 0;
    for (int y = 0; y < g_inkEnd; ++y) {
        for (int x = 0; x < kWide; ++x) {
            if (g_picture[static_cast<size_t>(y) * kWide + x] != color) {
                continue;
            }
            bool in = false;
            for (int i = 0; i < count; ++i) {
                const int *f = fields + i * 5;
                if (x >= f[0] && x < f[1] && y >= f[2] - 2 && y < f[3]) {
                    in = true;
                    ++found[static_cast<size_t>(i)];
                }
            }
            outside += !in;
        }
    }
    return (outside == 0 || count == 50) && std::find(found.begin(), found.end(), 0) == found.end();
}

void NextToTheGame()
{
    int told = 0, rows = 0, height = 0, pictures = 0, links = 0, astray = 0, headings = 0, manyPictures = 0, manyLinks = 0, titles = 0;
    for (size_t i = 0; i < g_texts.size(); ++i) {
        const std::string text = g_texts[i] + kHan;
        const Seen &game = g_game[i];
        Ready(kSmall, kSmallLink);
        G<int>(0x10bf578) = 333;
        const int total = Count(text, kNoEnd), expected = game.total + NotCounted(g_texts[i]);
        if (total != expected || G<int>(0x10bf578) != 0) {
            ++rows;
            Told(&told, i, "rows", expected, total);
        }
        for (int k = 0; k < kParts; ++k) {
            const Part p = PartOf(k, game.total);
            const Shown own = Draw(text, kNoEnd, p.first, p.visible);
            const Shown &g = game.parts[static_cast<size_t>(k)];
            if (own.height != g.height) {
                ++height;
                Told(&told, i, "height", g.height, own.height);
            }
            std::vector<Picture> seen; // the game draws one that is wholly above the part as well: nothing of it shows
            for (const Picture &q : g.pictures) {
                if (q.y + (PictureHeight(q.id - kPictureIds + 1) / 16 + 1) * 16 > kY) {
                    seen.push_back(q);
                }
            }
            if (own.pictures != seen) {
                ++pictures;
                Told(&told, i, "pictures", static_cast<long>(seen.size()), static_cast<long>(own.pictures.size()));
            }
            manyPictures += static_cast<int>(seen.size());
        }
        // The game leaves room for the blank after a line's last word as well, so its lines may be a word shorter (which row a
        // link is in is looked at by its letters, below); and it breaks
        // a link of several words where ours goes to the next line as a whole. An "@" without a number, a slip in one of the
        // texts, is a link to 0 there and nothing here.
        const auto wholes = [](std::vector<Link> links) {
            std::erase_if(links, [](const Link &l) { return l.number == 0; });
            links.erase(std::unique(links.begin(), links.end(), [](const Link &a, const Link &b) { return a.number == b.number; }),
                        links.end());
            return links;
        };
        const std::vector<Link> drawn = DrawAll(text, kLinkWidth).links;
        if (!LinksWhereTheyShow()) {
            ++astray;
            Told(&told, i, "a link's letters, not where the link is", static_cast<long>(drawn.size()), 0);
        }
        const std::vector<Link> own = wholes(drawn), theirs = wholes(game.links);
        const bool same = std::equal(own.begin(), own.end(), theirs.begin(), theirs.end(), [](const Link &a, const Link &b) {
            return a.number == b.number && a.bottom - a.top == b.bottom - b.top;
        });
        if (!same) {
            ++links;
            Told(&told, i, "links", static_cast<long>(game.links.size()), static_cast<long>(own.size()));
        }
        manyLinks += static_cast<int>(own.size());
        Ready(kBody, kBodyLink);
        DrawAll(text, kNoEnd);
        int left, right;
        std::vector<int> heads;
        for (const Line &l : Lines(&left, &right)) {
            heads.push_back(HeadingOf(l.fonts, kBodyLink));
        }
        titles += static_cast<int>(std::count_if(heads.begin(), heads.end(), [](int f) { return f != 0 && f != kBody; }));
        if (heads != game.headings) {
            ++headings;
            Told(&told, i, "lines", static_cast<long>(game.headings.size()), static_cast<long>(heads.size()));
        }
    }
    // In one line: which link and where it begins, to the pixel; the rest but for the two fonts' sizes.
    for (const char *t : {"a @12link b", "a @12two&words\x0e.", "@7one @8two, c"}) {
        std::vector<int> fields[2];
        for (int own = 0; own < 2; ++own) {
            Draw(t + (own ? " " + kHan : std::string(" x")), kLinkWidth, 0, 9);
            fields[own].assign(&G<int>(0x10bead8), &G<int>(0x10bead8) + 5 * G<int>(0x10beacc));
        }
        bool same = !fields[0].empty() && fields[0].size() == fields[1].size();
        for (size_t f = 0; same && f < fields[0].size(); ++f) {
            same = std::abs(fields[0][f] - fields[1][f]) <= (f % 5 == 2 || f % 5 == 4 ? 0 : 4); // left, right, top, bottom, number
        }
        if (!same) {
            ++links;
            std::printf("  %s: %d and %d links\n", t, static_cast<int>(fields[0].size() / 5), static_cast<int>(fields[1].size() / 5));
            for (size_t f = 0; f < fields[0].size() && f < fields[1].size(); ++f) {
                std::printf(" %d/%d", fields[0][f], fields[1][f]);
            }
            std::printf("\n");
        }
    }
    // Both letters at once: "@B" is the stronger one, in either order.
    for (const char *t : {"@H@Babc", "@B@Habc"}) {
        int font[2] = {};
        for (int own = 0; own < 2; ++own) {
            DrawAll(t + (own ? kHan : std::string("x")), kNoEnd);
            int left, right;
            const std::vector<Line> lines = Lines(&left, &right);
            font[own] = lines.empty() ? 0 : HeadingOf(lines[0].fonts, kBodyLink);
        }
        headings += font[0] != 0x1c || font[1] != font[0];
    }
    // A heading that is wider than the window goes on as one in the next line, until the line's end.
    {
        const std::string text = "@Habcdefgh abcdefgh abcdefgh abcdefgh abcdefgh@Labc ";
        for (int own = 0; own < 2; ++own) {
            DrawAll(text + (own ? kHan : std::string("x")), 200);
            int left, right;
            const std::vector<Line> lines = Lines(&left, &right);
            const auto heads = std::count_if(lines.begin(), lines.end(), [](const Line &l) { return HeadingOf(l.fonts, kBodyLink) == 0x15; });
            headings += lines.size() < 3 || heads != static_cast<int>(lines.size()) - 1 || HeadingOf(lines.back().fonts, kBodyLink) != kBody;
        }
    }
    std::printf("  %d texts, %d links, %d pictures in %d parts of each, %d headings\n", static_cast<int>(g_texts.size()),
                manyLinks, manyPictures, kParts, titles);
    Check(g_texts.size() > 300 && manyPictures > 50 && manyLinks > 500 && titles > 100, "the messages: enough of everything");
    Check(rows == 0, "... as many rows as the game draws, and none left over for the scroll bar");
    Check(height == 0, "... as high as the game's in every part");
    Check(pictures == 0, "... the pictures where the game has them");
    Check(links == 0, "... the game's links, in its order");
    Check(astray == 0, "... each of them where its letters are");
    Check(headings == 0, "... the same lines are headings, in the game's fonts for them");
}

// A Chinese text of a message: for every three letters a character, a word's blank gone, the codes as they are.
std::string Chinese(const std::string &text)
{
    std::string out;
    int letters = 0, n = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '@') {
            out += text[i];
            while (i + 1 < text.size() && (std::strchr("PLGHB", text[i + 1]) || (text[i + 1] >= '0' && text[i + 1] <= '9'))) {
                const bool letter = text[i + 1] >= 'A';
                out += text[++i];
                if (letter && text[i] != 'G') {
                    break;
                }
            }
        }
        else if (c >= '0' && c <= '9') {
            out += text[i];
        }
        else if (c == '.' || c == ',') {
            out += Utf8(c == '.' ? 0x3002 : 0xff0c);
        }
        else if (c > ' ' && ++letters % 3 == 0) {
            out += Utf8(made_font::kHan[n++ % 11]);
        }
    }
    return out + kHan;
}

void InWindows()
{
    // The width of the text, the rows that are seen, the fonts: the messages, the help, the goals, the briefing, a tooltip.
    struct Window {
        int width, visible, body, link;
    };
    constexpr Window kWindows[] = {{416, 18, kBody, kBodyLink}, {592, 22, kBody, kBodyLink}, {448, 9, 0x15, 0x19},
                                   {200, 30, 0x16, 0x17},       {300, 13, kSmall, kSmallLink}};
    int lost = 0, wide = 0, uneven = 0, told = 0;
    for (const Window &w : kWindows) {
        Ready(w.body, w.link);
        for (size_t i = 0; i < g_texts.size(); i += 3) {
            const std::string text = Chinese(g_texts[i]);
            const int total = Count(text, w.width);
            const int counted = G<int>(0x10c73d4);
            int left, right;
            const Shown all = DrawAll(text, w.width);
            const std::vector<Line> lines = Lines(&left, &right);
            const int foot = lines.empty() ? 0 : lines.back().end;
            if (all.height != counted || total != (counted + 15) / 16) {
                ++uneven;
                Told(&told, i, "height drawn", counted, all.height);
            }
            if (lines.empty() || left < kX - 1 || right > kX + w.width) {
                ++wide;
                Told(&told, i, "right edge", kX + w.width, right);
            }
            const int first = total > w.visible ? total - w.visible : 0;
            Draw(text, w.width, first, w.visible);
            const std::vector<Line> end = Lines(&left, &right);
            if (end.empty() || end.back().end != foot - first * 16 || end.back().end > kY + w.visible * 16) {
                ++lost;
                Told(&told, i, "the last line's foot", foot - first * 16, end.empty() ? 0 : end.back().end);
            }
        }
    }
    Check(uneven == 0, "Chinese in the game's windows: drawn as high as counted");
    Check(wide == 0, "... inside the width of the text");
    Check(lost == 0, "... scrolled to the end, the last line is there as a whole");
}

// The windows' titles are larger than their text, and in the font of the largest letters; a heading in a message is as
// large as the message's text, whose lines have no room for more.
void Titles()
{
    const auto look = [](int font, bool body) {
        const auto f = font_text::FormatFor(FontId(font), cjk::Codes::Rich, body);
        return f && f->format.face ? f->format.face->GetLook() : cjk::Look{0, false, false};
    };
    bool right = true;
    for (const int font : {0x1c, 0x1d}) {
        const cjk::Look title = look(font, false), heading = look(font, true);
        right = right && title.px == 20 && title.smooth && title.bold && heading.px == 16 && !heading.smooth;
    }
    Check(right, "a window's title in 20 px, a message's heading in 16");
    Check(look(kBody, false).px == 14 && look(kBody, true).px == 16, "... the text of a window in 14 px, of a message in 16");
    const font_text::OnSide side;
    Check(look(0x1c, false).px == 20 && look(0x1d, false).px == 20 && look(kBody, false).px == 12,
          "... on the side panel its title in 20 px too, the text in 12");
}

// The small letters of a tooltip: the game draws a line twice, and so do we.
void Twice()
{
    int left, right;
    Ready(kSmall, kSmallLink);
    Draw(kHan, 200, 0, 5);
    const std::vector<Line> once = Lines(&left, &right);
    const int from = left;
    Ready(0x16, 0x17);
    const Shown s = Draw("@7" + kHan, 200, 0, 5);
    const std::vector<Line> twice = Lines(&left, &right);
    Check(once.size() == 1 && twice.size() == 1 && twice[0].top == once[0].top - 1 && twice[0].end == once[0].end && left == from - 1,
          "a tooltip's line: once more, a pixel up and to the left");
    Check(s.links.size() == 1, "... its link only once");
    // In the small letters' rows of 16 there is no room for a heading's.
    Ready(kSmall, kSmallLink);
    DrawAll("@H" + kHan + "@L" + kHan, 200);
    const std::vector<Line> small = Lines(&left, &right);
    Check(small.size() == 2 && HeadingOf(small[0].fonts, kSmallLink) == kSmall && small[0].end - small[0].top == small[1].end - small[1].top,
          "... a heading among small letters: as small as they are");
}

// The game's letters and signs among the language's: as far apart as the game draws them, in every font.
void Letters()
{
    using Draw_fn = int(__cdecl *)(const char *, int, int, int, int, int);
    int wrong = 0, looked = 0;
    const auto pen = [](const char *text, int font) {
        G<BYTE>(0x10c73f9) = 1; // blanks count
        G<int>(0x10c73d8) = 0;
        reinterpret_cast<Draw_fn>(0x528430)(text, kX, kY, FontId(font), 0, 0);
        return G<int>(0x10c73d8);
    };
    for (int font = 1; font <= 0x1d; ++font) {
        const auto f = font_text::FormatFor(FontId(font), cjk::Codes::Plain, false);
        if (!f || !f->format.letters) {
            ++wrong;
            continue;
        }
        for (char c = '!'; c < 0x7f; ++c) {
            if (const int width = f->format.letters->Of(static_cast<char32_t>(c))) {
                const char one[2] = {c, 0}, two[3] = {c, c, 0}; // the game goes on by a blank after a text
                ++looked;
                wrong += width != pen(two, font) - pen(one, font);
            }
        }
        const int blank = pen("a a", font) - pen("aa", font);
        if (f->format.atWidth != blank) {
            ++wrong;
            std::printf("  font 0x%x: a blank of %d, ours %d\n", font, blank, f->format.atWidth);
        }
    }
    Check(wrong == 0 && looked > 1500, "the game's letters among Chinese: as far apart as the game draws them, in every font");
    // A tooltip's: the game's function puts them one pixel further apart. The columns with something in the letters' color.
    std::vector<bool> columns[2];
    for (int own = 0; own < 2; ++own) {
        Ready(0x16, 0x17);
        DrawAll(own ? "1046" + kHan : std::string("1046"), kNoEnd);
        for (int x = kX - 4; x < kX + 4 * 8 - 1; ++x) {
            bool any = false;
            for (int y = 0; y < g_inkEnd; ++y) {
                any = any || g_picture[static_cast<size_t>(y) * kWide + x] == ColorOf(0x16);
            }
            columns[own].push_back(any);
        }
    }
    Check(columns[0] == columns[1] && std::count(columns[0].begin(), columns[0].end(), true) > 20, "... a tooltip's a pixel further");
}

// ---- paragraphs, notices, names ----

void Paragraphs()
{
    using Wrapped_fn = void(__cdecl *)(const char *, int, int, int, int, int);
    std::string text;
    for (int i = 0; i < 37; ++i) {
        text += Utf8(made_font::kHan[i % 11]);
    }
    for (const DWORD address : {0x528d40u, 0x528310u}) {
        std::fill_n(g_picture.begin(), static_cast<size_t>(400) * kWide, kGround);
        g_inkEnd = 400;
        G<int>(0x10c73d4) = G<int>(0x10c73cc) = 0;
        reinterpret_cast<Wrapped_fn>(address)(text.c_str(), kX, kY, 150, FontId(kBody), 0);
        int left, right, pitch = 0;
        const std::vector<Line> lines = Lines(&left, &right);
        const int n = core::lang::text_lines::Count(text.c_str(), 150, FontId(kBody), 11, &pitch);
        // The last line is a short one: at the left, or in the middle.
        int from = kWide, to = 0;
        for (int y = lines.empty() ? 400 : lines.back().top; y < 400; ++y) {
            for (int x = 0; x < kWide; ++x) {
                if (g_picture[static_cast<size_t>(y) * kWide + x] != kGround) {
                    from = std::min(from, x);
                    to = std::max(to, x + 1);
                }
            }
        }
        const bool place = to - from < 110 && (address == 0x528d40u ? from <= kX + 4 : std::abs(from + to - 2 * kX - 150) <= 6);
        Check(n > 3 && place && static_cast<int>(lines.size()) == n && G<int>(0x10c73d4) == n * pitch && left >= kX && right <= kX + 150 &&
                  G<int>(0x10c73cc) > 100 && G<int>(0x10c73cc) <= 150,
              address == 0x528d40u ? "a paragraph through the game's function: all its lines, its height and width told"
                                   : "... and one with every line in the middle");
    }
}

bool Whole(const char *text)
{
    const size_t n = std::strlen(text);
    return cjk::Classify(text) == cjk::Kind::NeedsFont && cjk::CutAt(text, n) == n;
}

int __cdecl Copied(const char *from, char *to, int size) // the tags of a notice: none here
{
    std::snprintf(to, static_cast<size_t>(size), "%s", from);
    return 1;
}

void Notices()
{
    using Say_fn = void(__cdecl *)(char *text, int city);
    using Warn_fn = void(__cdecl *)(int number);
    constexpr DWORD kNotice = 0x1192778, kSize = 0x78, kTextAt = 0x12;
    Fake(0x498770, &Copied);
    G<char>(0x10de131) = 1;
    G<BYTE>(0x10de045) = 1;
    G<int>(0x88ec38) = 0;
    bool good = true;
    int longest = 0;
    for (int characters = 1; characters < 60; ++characters) {
        for (int before = 0; before < 3; ++before) { // where in a character the 99th byte falls
            std::string text(static_cast<size_t>(before), 'a');
            for (int i = 0; i < characters; ++i) {
                text += Utf8(made_font::kHan[i % 11]);
            }
            for (int which = 0; which < 2; ++which) {
                std::memset(&G<BYTE>(kNotice), 0, kSize * 5);
                std::memset(&G<BYTE>(kNotice + kSize), 0xAB, kSize);
                char own[300];
                std::snprintf(own, sizeof(own), "%s", text.c_str());
                if (which == 0) {
                    reinterpret_cast<Say_fn>(0x547d30)(own, 0);
                }
                else {
                    std::snprintf(&G<char>(0xc7f5cc), 220, "%s", text.c_str());
                    reinterpret_cast<Warn_fn>(0x547e60)(0x3e8);
                }
                const char *out = &G<char>(kNotice + kTextAt);
                const size_t n = strnlen(out, kSize);
                const bool cut = text.size() > 99;
                longest = std::max(longest, static_cast<int>(n));
                good = good && n <= 99 && Whole(out) && text.compare(0, n, out) == 0 && (cut ? n > 96 : n == text.size()) &&
                       G<BYTE>(kNotice + kSize) == 0xAB;
            }
        }
    }
    Check(good && longest == 99, "the two kinds of notices: cut at a whole character, the next one untouched");
}

void Names()
{
    using Name_fn = const char *(__fastcall *)(void *city, int, int font, int width);
    const Name_fn name = reinterpret_cast<Name_fn>(0x4451e0);
    BYTE city[64] = {};
    city[7] = 0xfe;
    std::string four;
    for (int i = 0; i < 4; ++i) {
        four += Utf8(made_font::kHan[i]);
    }
    std::strcpy(reinterpret_cast<char *>(city + 8), four.c_str());
    const std::string two = four.substr(0, 6);
    Check(name(city, 0, FontId(kBody), 200) == four && name(city, 0, FontId(kBody), 30) == two && name(city, 0, FontId(kBody), -1) == two &&
              name(city, 0, FontId(kBody), -100) == two,
          "a city's own name: whole, or its first two characters where there is no room or the short one is asked for");
    std::strcpy(reinterpret_cast<char *>(city + 8), "Banpo Village");
    Check(std::strcmp(name(city, 0, FontId(kBody), 400), "Banpo Village") == 0 && std::strcmp(name(city, 0, FontId(kBody), -1), "Banp") == 0,
          "... in English as the game does it");
}

// ---- English ----

uint64_t Mix(uint64_t h, const void *p, size_t size)
{
    const BYTE *b = static_cast<const BYTE *>(p);
    for (; size >= 8; size -= 8, b += 8) {
        uint64_t v;
        std::memcpy(&v, b, 8);
        h = (h ^ v) * 0x100000001b3ull;
        h ^= h >> 29;
    }
    for (; size > 0; --size, ++b) {
        h = (h ^ *b) * 0x100000001b3ull;
    }
    return h;
}

// What stands in the picture, and where the game's variables of its text functions are now.
uint64_t Seal(uint64_t h, int rows)
{
    h = Mix(h, g_picture.data(), static_cast<size_t>(rows) * kWide * sizeof(uint16_t));
    h = Mix(h, &G<BYTE>(0x10c72c8), 0x138); // all of the text functions'
    for (const DWORD v : {0x10bf518u, 0x10bf578u, 0x10beaccu}) {
        h = Mix(h, &G<int>(v), 4);
    }
    return Mix(h, &G<int>(0x10bead8), static_cast<size_t>(G<int>(0x10beacc)) * 20);
}

// One number for each text and function: messages, paragraphs, single lines, notices, cities' names.
std::vector<uint64_t> English()
{
    using Wrapped_fn = void(__cdecl *)(const char *, int, int, int, int, int);
    using Draw_fn = int(__cdecl *)(const char *, int, int, int, int, int);
    using Width_fn = int(__cdecl *)(const char *, int);
    using Say_fn = void(__cdecl *)(char *text, int city);
    using Name_fn = const char *(__fastcall *)(void *city, int, int font, int width);
    using Warn_fn = void(__cdecl *)(int number);
    std::vector<uint64_t> out;
    const uint64_t start = 0xcbf29ce484222325ull;
    std::vector<std::string> texts = g_texts;
    for (const char *t : {"Caf\xe9 \xe0 la fran\xe7" "aise, d\xe9j\xe0 vu: 1 234 \xab pi\xe8" "ces \xbb", "\xc0 @12l'\xc9tat@Lm\xfcsse \xdf"}) {
        for (int i = 0; i < 5; ++i) { // every fifth is a paragraph and a line as well
            texts.push_back(t);
        }
    }
    std::memset(&G<BYTE>(0x10c72c8), 0, 0x50); // up to the clip
    std::memset(&G<BYTE>(0x10c7328), 0, 0x10c7400 - 0x10c7328);
    for (const std::string &text : texts) {
        G<int>(0x10bf57c) = static_cast<int>(out.size()) % 2; // the help was opened
        uint64_t h = start;
        for (const int font : {kBody, 0x16}) {
            Ready(font, font == kBody ? kBodyLink : 0x17);
            G<int>(0x10c73d8) = G<int>(0x10c73cc) = G<int>(0x10bf578) = 0;
            const int total = Count(text, 416);
            for (const int first : {0, total / 2}) {
                const Shown s = Draw(text, 416, first, 22);
                h = Seal(Mix(h, &total, 4), g_inkEnd);
                for (const Picture &p : s.pictures) {
                    h = Mix(h, &p, sizeof(p));
                }
            }
        }
        out.push_back(h);
    }
    constexpr int kRows = 500;
    const auto clean = [] { std::fill_n(g_picture.begin(), static_cast<size_t>(kRows) * kWide, kGround); };
    G<int>(0x10bf57c) = 0;
    for (size_t i = 0; i < texts.size(); i += 5) {
        uint64_t h = start;
        for (const DWORD address : {0x528d40u, 0x528310u}) {
            clean();
            G<int>(0x10c73d8) = G<int>(0x10c73d4) = G<int>(0x10c73cc) = 0;
            reinterpret_cast<Wrapped_fn>(address)(texts[i].substr(0, 400).c_str(), kX, kY, 180, FontId(kBody), 0);
            h = Seal(h, kRows);
        }
        for (const int font : {0x01, 0x07, 0x0c, 0x10, 0x14, 0x1c}) {
            const std::string line = texts[i].substr(0, 60);
            clean();
            const int width = reinterpret_cast<Width_fn>(0x527a80)(line.c_str(), FontId(font));
            G<int>(0x10c73d8) = 0;
            const int drawn = reinterpret_cast<Draw_fn>(0x528430)(line.c_str(), kX, kY, FontId(font), 0, 0);
            h = Seal(Mix(Mix(h, &width, 4), &drawn, 4), 60);
        }
        out.push_back(h);
    }
    Fake(0x498770, &Copied);
    G<char>(0x10de131) = 1;
    G<BYTE>(0x10de045) = 1;
    G<int>(0x88ec38) = 0;
    // Not 100 bytes: the game's room is then full to the last byte, without the text's end; core/lang/text_cut cuts it.
    for (int length = 1; length < 200; length += length < 90 || length > 110 ? 7 : length == 99 ? 2 : 1) {
        char own[300];
        std::snprintf(own, sizeof(own), "%s", g_texts[7].substr(0, static_cast<size_t>(length)).c_str());
        std::memset(&G<BYTE>(0x1192778), 0, 0x78 * 5);
        reinterpret_cast<Say_fn>(0x547d30)(own, 0);
        out.push_back(Mix(Mix(start, &G<BYTE>(0x1192778), 0x78 * 5), own, std::strlen(own)));
        if (length < 100) { // the other kind is not cut by the game: a longer one goes on into the next notice
            std::memset(&G<BYTE>(0x1192778), 0, 0x78 * 5);
            std::snprintf(&G<char>(0xc7f5cc), 220, "%s", own);
            reinterpret_cast<Warn_fn>(0x547e60)(0x3e8);
            out.push_back(Mix(start, &G<BYTE>(0x1192778), 0x78 * 5));
        }
    }
    for (int width = -120; width < 160; width += 9) {
        BYTE city[64] = {};
        city[7] = 0xfe;
        std::strcpy(reinterpret_cast<char *>(city + 8), "Banpo Village");
        const char *name = reinterpret_cast<Name_fn>(0x4451e0)(city, 0, FontId(kBody), width);
        out.push_back(Mix(start, name, std::strlen(name)));
    }
    return out;
}

bool SameEnglish(const std::vector<uint64_t> &before, const char *when)
{
    const std::vector<uint64_t> now = English();
    int other = 0, first = -1;
    for (size_t i = 0; i < now.size(); ++i) {
        if (now[i] != before[i]) {
            first = other++ ? first : static_cast<int>(i);
        }
    }
    if (other) {
        std::printf("  %s: %d of %d are not the same, the first is %d\n", when, other, static_cast<int>(now.size()), first);
    }
    return other == 0;
}

} // namespace

int main(int argc, char **argv)
{
    const char *exe = nullptr, *messages = nullptr;
    bool child = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--exe") == 0 && i + 1 < argc) {
            exe = argv[++i];
        }
        else if (std::strcmp(argv[i], "--messages") == 0 && i + 1 < argc) {
            messages = argv[++i];
        }
        else if (std::strcmp(argv[i], "--child") == 0) {
            child = true;
        }
    }
    if (!exe || !messages) {
        std::printf("test_game_text --exe <Emperor.exe> --messages <EmperorMM.eng>\n");
        return 2;
    }
    if (!child) {
        return StartAgain();
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    core_log_close();
    std::remove("test_game_text.log");
    core_log_open(GetModuleHandleW(nullptr), "test_game_text.log");
    core::diag::InstallExceptionLog();
    if (!Load(exe) || !ReadMessages(messages)) {
        Check(false, "Emperor.exe 1.0.1.0 and its messages read");
        return 1;
    }
    Images();
    ByTheGame();
    const std::vector<uint64_t> english = English();
    Check(std::set<uint64_t>(english.begin(), english.end()).size() > g_texts.size() && SameEnglish(english, "twice by the game"),
          "English by the game alone: the same every time");

    CreateDirectoryA("test_game_text_tmp", nullptr);
    made_font::Bytes f = made_font::MakeFile(made_font::MakeGlyphs());
    made_font::FixSums(&f);
    made_font::WriteFont("test_game_text_tmp\\a.ttf", f);
    const cjk::FontSet *fonts = cjk::LoadFonts("test_game_text_tmp\\", {"a.ttf", "a.ttf", "a.ttf", "a.ttf"});
    Check(fonts != nullptr, "the made font");
    emperor::language::Attach();
    font_text::Use(fonts);
    emperor::language::AttachGlyphs();
    Check(!core::lang::g_failed && !font_text::WhyNot(), "every function of the game's hooked, by the bytes it has");
    Check(SameEnglish(english, "beside Chinese"), "English beside a language with a font: the game's own, to the pixel");
    font_text::Use(nullptr);
    Check(SameEnglish(english, "chosen"), "... and with English chosen");
    font_text::Spare(fonts);
    Check(SameEnglish(english, "chosen, the fonts there for the names"), "... while another language's font shows the languages' names");
    font_text::Spare(nullptr);
    font_text::Use(fonts);
    NextToTheGame();
    InWindows();
    Titles();
    Twice();
    Letters();
    Paragraphs();
    Notices();
    Names();
    Check(font_text::Works() && !font_text::WhyNot(), "no error on the way");
    core_hook_remove_all();
    DeleteFileA("test_game_text_tmp\\a.ttf");
    RemoveDirectoryA("test_game_text_tmp");
    core_log_close();
    std::printf("%s (%d failure(s))\n", g_failures ? "FAILED" : "PASSED", g_failures);
    return g_failures ? 1 : 0;
}
