// Offline test of core/lang/font_text (no DLL, no game): texts in a language's own font through the game's two text
// functions. The game here is a small one of our own: a picture, the variables of its drawing, a font of rectangles in two
// colors; its functions are really hooked. The language's font is made in memory (made_font.h). Also a language folder
// with [fonts] in its pack.ini (core/lang/pack), how a text without blanks is broken and cut (core/options/fit.h), and
// the game's paragraphs (core/lang/text_lines) and cuts (core/lang/text_cut).
#include "core/lang/font_text.h"

#include "core/diag/guard.h"
#include "core/hook/hook.h"
#include "core/lang/cjk/utf8.h"
#include "core/lang/convert.h"
#include "core/lang/message_text.h"
#include "core/lang/name_text.h"
#include "core/lang/pack.h"
#include "core/lang/strings.h"
#include "core/lang/text_cut.h"
#include "core/lang/text_lines.h"
#include "core/log.h"
#include "core/options/fit.h"
#include "core/ui/side_rows.h"

#include "made_font.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// core/lang/glyphs links against it; no hook of the letters is installed here.
namespace core::exe {
bool Sha256File(const wchar_t *, char *, std::uint64_t *)
{
    return false;
}
} // namespace core::exe

namespace {

using namespace made_font;
using namespace core::lang;
using font_text::GameFont;
using font_text::Main;

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-90s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

int CountInLog(const char *what)
{
    int n = 0;
    if (std::FILE *f = std::fopen("test_font_text.log", "rb")) {
        char line[2048];
        while (std::fgets(line, sizeof(line), f)) {
            n += std::strstr(line, what) != nullptr;
        }
        std::fclose(f);
    }
    return n;
}

// ---- The game: its fonts are numbered from 100. A letter is 5 by 9 pixels in the main color with an edge of one pixel at
// the lower right (font 104: at the upper left), 6 to the next; a digit is one row lower and as high. Font 105 has a soft
// shadow: black in one pixel only, then dark, then two pixels of nearly the ground's color, the most frequent one.
// Fonts 106 (dark) and 107 (light) are large ones: most of their edge is in a mixed color, every fourth pixel in the edge's.
constexpr int kW = 300, kH = 100, kBack = 0x1234;
constexpr uint16_t kDark = 0x2104, kLight = 0xEF5D, kFade = 0x5982, kMixed = 0x9CD3;
constexpr int kFonts = 8;

struct State {
    int lineHeight;
    int plain, shadow, outline;
    int clip[4]; // bottom, top, right, left
    int pen, characters;
    int once[2]; // set to 0 at the end of every text
    int other[8];
} g_state;
uint16_t g_picture[kH][kW];
uint16_t *g_pixels = &g_picture[0][0];
int g_pitch = kW * 2, g_format = 2;

struct Call {
    std::string text;
    const char *pointer;
    int x, y, font, color;
};
std::vector<Call> g_draws, g_widths;
char g_faultAt = 0;
int g_moved = 0; // its fonts loaded again: other numbers
bool g_blind = false; // its letters have no pixels
constexpr int kLooks = 24 + 10 + 62 + 14; // what is drawn to look at a font: capitals, digits, every letter and sign

void Dot(int x, int y, uint16_t color)
{
    if (x >= g_state.clip[3] && x < g_state.clip[2] && y >= g_state.clip[1] && y < g_state.clip[0]) {
        g_picture[y][x] = color;
    }
}

// From a letter to the next: 7 in font 105, which is so not as wide as the language's own letters.
int Step(int font)
{
    return font - g_moved == 105 ? 7 : 6;
}

__attribute__((noinline)) int __cdecl GameDraw(const char *text, int x, int y, int font, int color, int)
{
    g_draws.push_back(Call{text, text, x, y, font, color});
    g_state.lineHeight = 10 + font - g_moved - 100;
    const int number = font - g_moved - 100;
    for (const char *c = text; *c; ++c) {
        if (*c == g_faultAt) {
            *reinterpret_cast<volatile int *>(16) = 1;
        }
        const int top = y + 2 + (*c >= '0' && *c <= '9' ? 1 : 0), side = number == 4 ? -1 : 1;
        const int first = *c == '%' ? 1 : 0; // a sign with a free column on its left
        if (*c != ' ' && !g_blind) {
            const uint16_t main = number == 0 ? static_cast<uint16_t>(color) : number == 1 || number == 6 ? kDark : kLight;
            const uint16_t edge = number == 1 || number == 6 ? kLight : kDark;
            for (int step = number == 5 ? 3 : 0; step > 1; --step) {
                for (int r = 0; r < 9; ++r) {
                    for (int k = first; k < 5; ++k) {
                        Dot(x + k + step, top + r + step, kFade);
                    }
                }
            }
            for (int pass = number == 0 ? 1 : 0; pass < 2; ++pass) {
                for (int r = 0; r < 9; ++r) {
                    for (int k = first; k < 5; ++k) {
                        Dot(x + k + (side < 0) + (pass ? 0 : side), top + r + (side < 0) + (pass ? 0 : side),
                            pass                         ? main
                            : number < 6 || (r + k) % 4 == 0 ? edge
                            : number == 6              ? kMixed
                                                       : kFade);
                    }
                }
            }
            if (number == 5) {
                Dot(x + 5, top + 5, 0);
            }
        }
        x += Step(font);
        g_state.pen += Step(font);
        ++g_state.characters;
    }
    g_state.pen += 3; // a blank after the last
    g_state.once[0] = g_state.once[1] = 0;
    return 0;
}

__attribute__((noinline)) int __cdecl GameWidth(const char *text, int font)
{
    g_widths.push_back(Call{text, text, 0, 0, font, 0});
    return (Step(font) + (font - g_moved == 106 || font - g_moved == 107 ? 1 : 0)) * static_cast<int>(std::strlen(text)); // as the games do
}

int Number(int font)
{
    font -= g_moved;
    return font >= 100 && font < 100 + kFonts ? font - 100 : -1;
}

constexpr GameFont kGameFonts[kFonts] = {
    {cjk::Level::Side, Main::Mask, 4, 2},      {cjk::Level::Side, Main::Darker, 6, 0},
    {cjk::Level::Side, Main::Lighter, 6, 0},   {cjk::Level::Normal, Main::Lighter, 9, 0},
    {cjk::Level::Side, Main::Lighter, 6, 0},   {cjk::Level::Side, Main::Soft, 6, 0},
    {cjk::Level::Title, Main::Darker, 8, 0, 1}, {cjk::Level::Title, Main::Lighter, 8, 0, 1},
};

// Volatile: so that the calls are made, through the hook.
int(__cdecl *volatile g_draw)(const char *, int, int, int, int, int) = &GameDraw;
int(__cdecl *volatile g_width)(const char *, int) = &GameWidth;

DWORD Address(const void *p)
{
    return reinterpret_cast<DWORD>(p);
}

core::site::Site SiteOf(const char *name, const void *function, bool wrong = false)
{
    core::site::Site s{name, Address(function), {0, 0, 0, 0, 0, 0, 0, 0}};
    BYTE b[8];
    std::memcpy(b, function, 8);
    b[7] = static_cast<BYTE>(b[7] ^ (wrong ? 1 : 0));
    std::memcpy(s.expect, b, 8);
    return s;
}

font_text::Game GameOf(const core::site::Site &draw, const core::site::Site &width)
{
    return font_text::Game(draw, width, &Number, kGameFonts, kFonts, Address(&g_state), sizeof(g_state),
                           Address(g_state.clip), Address(&g_pixels), Address(&g_pitch), Address(&g_format),
                           Address(&g_state.pen), Address(&g_state.characters), Address(&g_state.plain),
                           Address(&g_state.outline), Address(&g_state.shadow));
}

void Clear()
{
    std::fill_n(&g_picture[0][0], kW * kH, static_cast<uint16_t>(kBack));
    g_state = State{};
    g_state.clip[0] = kH;
    g_state.clip[2] = kW;
    for (int i = 0; i < 8; ++i) {
        g_state.other[i] = 1000 + i;
    }
    g_draws.clear();
    g_widths.clear();
}

struct Ink {
    int x0 = kW, y0 = kH, x1 = 0, y1 = 0;
    bool operator==(const Ink &) const = default;
};
Ink InkOf(int color = -1)
{
    Ink i;
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            if (color < 0 ? g_picture[y][x] != kBack : g_picture[y][x] == color) {
                i = Ink{std::min(i.x0, x), std::min(i.y0, y), std::max(i.x1, x + 1), std::max(i.y1, y + 1)};
            }
        }
    }
    return i;
}

const std::string kGuo = Utf8(0x570b), kZhong = Utf8(0x4e2d), kStop = Utf8(0x3002);

// ---- The game's paragraphs: text_draw_wrapped and the one with every line in the middle, which breaks at blanks only.

struct {
    int widest, height, insert;
    BYTE blanks, after;
} g_lines;
struct Paragraph {
    std::string text;
    const char *pointer;
    int x, y, width, font, color;
};
std::vector<Paragraph> g_paragraphs, g_middles;

__attribute__((noinline)) void __cdecl GameMiddle(const char *text, int x, int y, int width, int font, int color, int)
{
    g_middles.push_back(Paragraph{text, text, x, y, width, font, color});
    g_draw(text, x + (width - g_width(text, font)) / 2, y, font, color, 0);
}
void(__cdecl *volatile g_middle)(const char *, int, int, int, int, int, int) = &GameMiddle;

void GameLines(const char *text, int x, int y, int width, int font, int color, bool middle)
{
    g_paragraphs.push_back(Paragraph{text, text, x, y, width, font, color});
    std::string rest = text;
    for (int n = 0; n < 99; ++n) {
        std::string line;
        while (!rest.empty()) {
            const size_t end = std::min(rest.size(), rest.find(' ', 1));
            if (6 * static_cast<int>(line.size() + end) >= width) {
                break;
            }
            line += rest.substr(0, end);
            rest.erase(0, end);
        }
        g_lines.insert = 1;
        g_state.pen = 0;
        g_lines.blanks = 1;
        middle ? g_middle(line.c_str(), x, y, width, font, color, 0)
               : static_cast<void>(g_draw(line.c_str(), x, y, font, color, 0));
        g_lines.widest = std::max(g_lines.widest, g_state.pen);
        y += g_state.lineHeight + 5;
        g_lines.height += g_state.lineHeight + 5;
        if (rest.empty()) {
            break;
        }
    }
}
__attribute__((noinline)) void __cdecl GameWrapped(const char *text, int x, int y, int width, int font, int color)
{
    GameLines(text, x, y, width, font, color, false);
    g_lines.after = 1;
}
__attribute__((noinline)) void __cdecl GameWrappedMiddle(const char *text, int x, int y, int width, int font, int color)
{
    GameLines(text, x, y, width, font, color, true);
    g_lines.after = 2;
}
void(__cdecl *volatile g_wrapped)(const char *, int, int, int, int, int) = &GameWrapped;
void(__cdecl *volatile g_wrappedMiddle)(const char *, int, int, int, int, int) = &GameWrappedMiddle;

text_lines::Game LinesOf(const core::site::Site &wrapped, const core::site::Site &middle, const core::site::Site &draw,
                         const core::site::Site &drawMiddle)
{
    return text_lines::Game{wrapped, middle, draw, drawMiddle, Address(&g_state.lineHeight), Address(&g_state.pen),
                            Address(&g_lines.widest), Address(&g_lines.height), Address(&g_lines.insert),
                            Address(&g_lines.blanks)};
}

// ---- The two functions.

const Str kKeep{"test.keep", "Keep"};
void UseChinese();

void TestAttach()
{
    const std::string both = kGuo + kZhong;
    Check(font_text::WhyNot() != nullptr && !font_text::Attach(true), "attach: no game: not possible");
    static const core::site::Site badDraw = SiteOf("draw", reinterpret_cast<void *>(&GameDraw), true);
    static const core::site::Site draw = SiteOf("draw", reinterpret_cast<void *>(&GameDraw));
    static const core::site::Site width = SiteOf("width", reinterpret_cast<void *>(&GameWidth));
    static const font_text::Game bad = GameOf(badDraw, width), game = GameOf(draw, width);
    font_text::Offer(bad);
    Check(font_text::WhyNot() && !font_text::Attach(true) && !core_hook_is_installed(reinterpret_cast<void *>(&GameDraw)) &&
              !core_hook_is_installed(reinterpret_cast<void *>(&GameWidth)),
          "attach: other bytes: nothing hooked");
    font_text::Offer(game);
    Check(!font_text::WhyNot(), "attach: the bytes are right: possible");
    Check(font_text::Attach(false) && font_text::WhyNot() && !core_hook_is_installed(reinterpret_cast<void *>(&GameDraw)),
          "attach: no language with fonts: nothing hooked, and none can be used in this run");
    Check(font_text::CanDrawIn(), "attach: ... a file's name can still be drawn in a given font");
    font_text::Offer(game);
    Check(ForGame(both.c_str()).Get() == std::string("??"), "attach: before it: '?' for the game");
    Check(font_text::Attach(true) && core_hook_is_installed(reinterpret_cast<void *>(&GameDraw)) &&
              core_hook_is_installed(reinterpret_cast<void *>(&GameWidth)),
          "attach: both hooked");
    Check(ForGame(both.c_str()).Get() == std::string("??") && !font_text::CanShow(both), "attach: no fonts yet: still '?'");
    Clear();
    g_draw(both.c_str(), 20, 20, 101, 0, 0);
    Check(g_draws.size() == 1 && g_draws[0].pointer == both.c_str() && g_width(both.c_str(), 101) == 36,
          "no fonts: such bytes are the player's: to the game as they are");
}

const cjk::FontSet *Fonts()
{
    static const cjk::FontSet *fonts = cjk::LoadFonts("test_font_text_tmp\\", {"a.ttf", "", "a.ttf", "a.ttf"});
    return fonts;
}

void TestDraw()
{
    font_text::Use(Fonts());
    const std::string both = kGuo + kZhong, mixed = "Zoom " + kGuo + " 5%";
    Check(ForGame(both.c_str()).Get() == both.c_str() && font_text::CanShow(both) &&
              !font_text::CanShow(both + Utf8(kUnused)) && !font_text::CanShow("Zoom"),
          "fonts: the text itself for the game; what can be shown");

    // Without such a letter: the game's own.
    Clear();
    const char *latin = "Zoom 5%";
    const int returned = g_draw(latin, 20, 20, 102, 7, 0);
    Check(returned == 0 && g_draws.size() == 1 && g_draws[0].pointer == latin && g_draws[0].color == 7 &&
              g_state.pen == 45 && g_width(latin, 102) == 42 && g_widths.size() == 1 && g_widths[0].pointer == latin,
          "a text the game's font has: the game's functions, nothing else");
    Clear();
    g_draw("Fran\xe7" "ais", 20, 20, 102, 0, 0);
    Check(g_draws.size() == 1 && g_draws[0].text == "Fran\xe7" "ais", "the game's own accented bytes: the same");

    // The first use looks at the game's font; afterwards only an empty text goes to the game.
    Clear();
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            g_picture[y][x] = static_cast<uint16_t>(y * 64 + x);
        }
    }
    g_state.clip[0] = 40;
    g_state.clip[1] = 5;
    g_state.outline = 1;
    g_state.shadow = 1;
    g_state.once[0] = g_state.once[1] = 1;
    g_state.pen = 11;
    g_state.characters = 2;
    g_draw(both.c_str(), 200, 20, 101, 7, 0);
    bool same = true;
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            same = same && g_picture[y][x] == y * 64 + x;
        }
    }
    Check(same && g_draws.size() == kLooks + 1, "first use: the corner it looked at the letters in is as before");
    Check(g_state.clip[0] == 40 && g_state.clip[1] == 5 && g_state.clip[2] == kW && g_state.clip[3] == 0 &&
              g_state.other[7] == 1007 && g_state.plain == 0,
          "first use: the clip and the variables are as before");
    const Call &last = g_draws.back();
    Check(last.text.empty() && last.x == 200 && last.y == 20 && last.font == 101 && last.color == 7 &&
              g_state.lineHeight == 11 && g_state.outline == 1 && g_state.shadow == 1 && g_state.once[0] == 0 &&
              g_state.once[1] == 0,
          "after the text: the game's function with nothing, so its line height and switches are its own");
    const int width = g_width(both.c_str(), 101);
    Check(width == 25 && g_state.pen == 11 + width + 3 && g_state.characters == 2 + 6,
          "how far the pen went: the width that is measured, and the game's blank");
    const font_text::Look *look = font_text::LookOf(1);
    Check(look && look->rows.capitalsTop == 2 && look->rows.capitalsEnd == 12 && look->rows.digitsTop == 3 &&
              look->rows.digitsEnd == 13 && look->style.main == kDark && look->style.edge == kLight &&
              look->style.edgeX == 1 && look->style.edgeY == 1,
          "first use: the rows, the colors and the side of the edge");

    // The place: 11 rows and the edge, their middle on that of the game's letters (7) and digits (8), a half down.
    Clear();
    g_draw(both.c_str(), 200, 20, 101, 0, 0);
    Check(g_draws.size() == 1 && g_draws[0].text.empty(), "later: the game's font is not looked at again");
    Check(InkOf() == (Ink{200, 22, 224, 34}) && InkOf(kDark) == (Ink{200, 22, 223, 33}) &&
              g_picture[33][211] == kLight && g_picture[33][200] == kBack,
          "drawn: where it is asked for, in the font's two colors, on its line");

    g_moved = 50;
    Clear();
    g_draw(both.c_str(), 200, 20, 151, 0, 0);
    g_moved = 0;
    Check(g_draws.size() == kLooks + 1 && InkOf() == (Ink{200, 22, 224, 34}),
          "... unless the game loaded its fonts again: another number");

    Clear();
    g_draw(both.c_str(), 200, 20, 104, 0, 0);
    look = font_text::LookOf(4);
    Check(look && look->style.edgeX == -1 && look->style.edgeY == -1 && look->style.main == kLight &&
              look->style.edge == kDark && InkOf().x0 == 200 && g_picture[InkOf().y0][200] == kDark,
          "an edge at the upper left: the letters one pixel right and down, the whole at the same place");

    // A soft shadow: dark beside the letters, its end one pixel further; the same place and width as without.
    Clear();
    g_draw(both.c_str(), 200, 20, 105, 0, 0);
    look = font_text::LookOf(5);
    Check(look && look->style.main == kLight && look->style.edge == kDark && look->style.fades &&
              look->style.fade == kFade && look->style.edgeX == 1 && look->style.edgeY == 1,
          "a soft shadow: as dark as the game's beside the letters, not its most frequent color");
    const Ink letters = InkOf(kLight);
    int beside = 0, further = 0, wrong = 0;
    const auto light = [&](int x, int y) { return g_picture[y][x] == kLight; };
    for (int y = letters.y0; y < letters.y1 + 2; ++y) {
        for (int x = letters.x0; x < letters.x1 + 2; ++x) {
            const int expected = light(x, y) ? kLight : light(x - 1, y - 1) ? kDark : light(x - 2, y - 2) ? kFade : kBack;
            wrong += g_picture[y][x] != expected;
            beside += expected == kDark;
            further += expected == kFade;
        }
    }
    Check(beside > 20 && further > 5 && wrong == 0 && InkOf() == (Ink{letters.x0, letters.y0, letters.x1 + 2, letters.y1 + 2}),
          "... every letter's pixel has it at the lower right, and nothing is drawn over a letter");
    Check(g_width(both.c_str(), 105) == g_width(both.c_str(), 101) && letters.x0 == 200, "... no wider, at the same place");
    Check(!font_text::LookOf(1)->style.fades && !font_text::LookOf(4)->style.fades, "... the other fonts have none");

    // The large fonts' edges: the color furthest from the letter's, not the mixed one there is most of.
    const auto large = [&](int number, uint16_t main, uint16_t edge) {
        g_draw(both.c_str(), 100, 20, 100 + number, 0, 0);
        const font_text::Look *l = font_text::LookOf(number);
        return l && l->style.main == main && l->style.edge == edge && l->style.edgeX == 1 && l->style.edgeY == 1 &&
               !l->style.fades && InkOf(edge).x1 > 0;
    };
    Clear();
    Check(large(6, kDark, kLight), "a large dark font: its light edge is as light as the game's");
    Clear();
    Check(large(7, kLight, kDark), "a large light font: its dark edge is as dark as the game's");

    Clear();
    g_draw(mixed.c_str(), 100, 20, 103, 0, 0);
    Check(g_state.pen == g_width(mixed.c_str(), 103) + 3 && g_draws.back().text.empty() && InkOf().x0 == 100 &&
              InkOf().x1 <= 100 + g_width(mixed.c_str(), 103),
          "letters and digits among them: as wide as measured");
    // They are the game's own, 6 wide here, where the game draws them: next to a number the game draws they look the same.
    for (int font : {100, 101, 102, 103, 104, 105, 106, 107}) {
        const auto picture = [&](const std::string &t, int x) {
            Clear();
            g_draw(t.c_str(), x, 20, font, 0xF800, 0);
            return std::vector<uint16_t>(&g_picture[0][0], &g_picture[0][0] + kW * kH);
        };
        const std::vector<uint16_t> ours = picture(kGuo + "A7%", 60), kanji = picture(kGuo, 60);
        const int guo = g_width((kGuo + "A7%").c_str(), font) - 3 * Step(font) - (font == 100 ? 0 : font < 106 ? 1 : 2); // the edge, the heavier stroke
        const std::vector<uint16_t> games = picture("A7%", 60 + guo);
        bool same = games != kanji;
        for (size_t i = 0; i < ours.size(); ++i) {
            same = same && ours[i] == (games[i] != kBack ? games[i] : kanji[i]);
        }
        char what[96];
        std::snprintf(what, sizeof(what), "... the game's font %d: its own letters, pixel for pixel, as far apart", font - 100);
        Check(same, what);
    }
    g_moved = 60;
    Clear();
    g_draw((kGuo + "~<&_#$@").c_str(), 100, 20, 163, 0, 0);
    g_moved = 0;
    Check(std::none_of(g_draws.begin(), g_draws.end(), [](const Call &c) { return c.text.find_first_of("~<&_#$@") != c.text.npos; }) &&
              std::none_of(g_widths.begin(), g_widths.end(), [](const Call &c) { return c.text.find_first_of("~<&_#$@") != c.text.npos; }) &&
              g_widths.size() == 62 + 14,
          "... a sign the game may not have: the language's font");

    // Accented letters the font does not have (it has none).
    const auto drawn = [&](const std::string &text) {
        Clear();
        g_draw(text.c_str(), 100, 20, 103, 0, 0);
        return std::vector<uint16_t>(&g_picture[0][0], &g_picture[0][0] + kW * kH);
    };
    const std::string named = kGuo + "K" + Utf8(0xf6) + "nig" + Utf8(0xdf) + Utf8(0x152) + kGuo, simple = kGuo + "KonigssOE" + kGuo;
    Check(drawn(named) == drawn(simple) && g_width(named.c_str(), 103) == g_width(simple.c_str(), 103),
          "accented letters the font does not have: the plain ones, drawn and measured");
    Check(drawn(kGuo + Utf8(0xd7)) != drawn(kGuo) && drawn(kGuo + Utf8(kUnused)) != drawn(kGuo),
          "... a sign that is no letter: a box, as for any other character");
    Check(drawn("Zoom" + Utf8(cjk::kOwnFontMark)) == drawn("Zoom") &&
              g_width(("Zoom" + Utf8(cjk::kOwnFontMark)).c_str(), 103) == g_width(("Zoom" + kGuo).c_str(), 103) - 12,
          "the mark: a text of the game's letters: the same letters, no wider");

    // The part that is drawn to, and places outside the picture.
    Clear();
    g_state.clip[0] = 30;
    g_state.clip[1] = 25;
    g_state.clip[2] = 215;
    g_state.clip[3] = 205;
    g_draw(both.c_str(), 200, 20, 101, 0, 0);
    Check(InkOf() == (Ink{205, 25, 215, 30}), "the clip: nothing outside");
    Clear();
    g_draw(both.c_str(), -8, 20, 101, 0, 0);
    g_draw(both.c_str(), kW - 5, kH - 6, 101, 0, 0);
    g_draw(both.c_str(), 5000, -5000, 101, 0, 0);
    Check(InkOf().x0 == 0 && InkOf().x1 == kW && InkOf().y1 == kH, "over the picture's edges");

    // The game's letters among them, cut at every side: what is inside is as it is without.
    {
        const std::string letters = kGuo + "A%7A" + kGuo;
        bool same = true;
        for (int font : {100, 101, 104}) {
            Clear();
            g_draw(letters.c_str(), 60, 20, font, 0xF800, 0);
            const std::vector<uint16_t> whole(&g_picture[0][0], &g_picture[0][0] + kW * kH);
            const int at = 60 + g_width(kGuo.c_str(), font);
            Clear();
            g_state.clip[0] = 29;
            g_state.clip[1] = 25;
            g_state.clip[2] = at + 21;
            g_state.clip[3] = at + 3;
            g_draw(letters.c_str(), 60, 20, font, 0xF800, 0);
            int ink = 0;
            for (int y = 0; y < kH; ++y) {
                for (int x = 0; x < kW; ++x) {
                    const bool inside = y >= 25 && y < 29 && x >= at + 3 && x < at + 21;
                    same = same && g_picture[y][x] == (inside ? whole[static_cast<size_t>(y * kW + x)] : kBack);
                    ink += g_picture[y][x] != kBack;
                }
            }
            same = same && ink > 30;
            Clear();
            g_draw(letters.c_str(), 60 - at - 3, kH - 9, font, 0xF800, 0); // over the left and lower edge
            for (int y = kH - 9; y < kH; ++y) {
                for (int x = 0; x < 100; ++x) {
                    same = same && g_picture[y][x] == whole[static_cast<size_t>((y - (kH - 9) + 20) * kW + x + at + 3)];
                }
            }
        }
        Check(same, "the clip and the picture's edges: the game's letters too");
    }

    // A font that is a mask: the caller's color, and the game's three ways to put black around it.
    Clear();
    g_draw(both.c_str(), 200, 20, 100, 0xF800, 0);
    const Ink plain = InkOf();
    Check(InkOf(0xF800) == plain && plain.x0 == 200 && plain.x1 == 223 && plain.y0 == 22 && plain.y1 == 33 &&
              g_width(both.c_str(), 100) == 24,
          "a mask font: the caller's color, no edge, no row for one");
    Clear();
    g_state.outline = 1;
    g_draw(both.c_str(), 200, 20, 100, 0xF800, 0);
    Check(InkOf(0xF800) == plain && InkOf() == (Ink{200, plain.y0 - 1, 223, plain.y1 + 1}) &&
              g_picture[plain.y0 - 1][200] == 0,
          "... black above and below");
    Clear();
    g_state.shadow = 1;
    g_draw(both.c_str(), 200, 20, 100, 0xF800, 0);
    Check(InkOf(0xF800) == (Ink{199, plain.y0, 222, plain.y1}) && InkOf() == (Ink{199, plain.y0, 224, plain.y1 + 1}) &&
              g_state.pen == 24 + 3,
          "... black at the lower right, as far as without");
    Clear();
    g_state.outline = g_state.shadow = g_state.plain = 1;
    g_draw(both.c_str(), 200, 20, 100, 0xF800, 0);
    Check(InkOf() == plain, "... neither when it is to be plain");
}

__attribute__((noinline)) void SideAgain()
{
    const font_text::OnSide again;
    g_width("x", 103);
}

// As an error does that jumps out of the function: nobody takes it back.
__attribute__((noinline)) void SideLeft()
{
    alignas(font_text::OnSide) unsigned char room[sizeof(font_text::OnSide)];
    new (room) font_text::OnSide;
    g_width("x", 103);
}

__attribute__((noinline)) void SizeLeft()
{
    alignas(font_text::InSize) unsigned char room[sizeof(font_text::InSize)];
    new (room) font_text::InSize(cjk::Level::Title);
    g_width("x", 103);
    std::memset(room, 0x55, sizeof(room)); // the stack is another's by then
}

void TestCodes()
{
    const auto width = [](const std::string &t, int font, bool ours = false) {
        if (ours) {
            font_text::OursNext();
        }
        return g_width(t.c_str(), font);
    };
    const std::string two = kGuo + kZhong;
    const int blank = width(kGuo + " " + kZhong, 103) - width(two, 103);
    Check(blank > 0 && width(kGuo + "_" + kZhong, 103) == width(two, 103) + blank &&
              width(kGuo + "#" + kZhong, 103) == width(two, 103) + blank,
          "the game's texts: '_' and '#' are blanks");
    Check(width(kGuo + "$" + kZhong, 103) == width(two, 103), "... '$' has no width");
    Check(width("@" + two, 103) == width(two, 103) + 9 && width("@" + two, 100) == width(two, 100) + 4,
          "... '@' has the width of the font's sign without an image");
    Clear();
    g_draw((kGuo + "_#$@").c_str(), 20, 20, 103, 0, 0);
    const Ink signs = InkOf();
    Clear();
    g_draw(kGuo.c_str(), 20, 20, 103, 0, 0);
    Check(InkOf() == signs, "... none of them is drawn");

    const int ours = width(kGuo + "$" + kZhong, 103, true);
    Check(ours > width(two, 103), "ours: every character is itself, measured");
    Check(width(kGuo + "$" + kZhong, 103) == width(two, 103), "... only the one it was said for");
    Clear();
    font_text::OursNext();
    g_draw((kGuo + "$").c_str(), 20, 20, 103, 0, 0);
    const Ink dollar = InkOf();
    g_draw((kGuo + "$").c_str(), 20, 50, 103, 0, 0);
    Check(dollar.x1 > signs.x1 && InkOf().x1 == dollar.x1, "... and drawn");
    font_text::OursNext();
    g_width("Zoom", 103);
    Check(width(kGuo + "$" + kZhong, 103) == width(two, 103), "... also when that one was the game font's");

    // A name in the game's own bytes in a sentence.
    Check(width(kGuo + "Ren\xe9 X" + kGuo, 103) == width(kGuo + "Rene X" + kGuo, 103), "a name's accented byte: its letter");
    Clear();
    const char *name = "Ren\xe9";
    g_draw(name, 20, 20, 103, 0, 0);
    Check(g_draws.size() == 1 && g_draws[0].pointer == name, "... the name alone: the game's font");

    // A text of the language's that has none of its letters, only an accent.
    const int calls = static_cast<int>(g_draws.size());
    g_draw(("Caf" + Utf8(0xe9)).c_str(), 20, 10, 101, 0, 0);
    Check(static_cast<int>(g_draws.size()) == calls + 1 && g_draws.back().text.empty(),
          "a text of the language's with an accent only: in its font too");

    // A word of the game's in one of our sentences.
    Check(FromGameFile(kGuo) == kGuo && FromGameFile("Caf\xe9") == Utf8('C') + "af" + Utf8(0xe9) && FromGameFile("Zoom") == "Zoom" &&
              FromGame(kGuo) != kGuo,
          "a text out of the game's files: UTF-8 as it is, the game's bytes made UTF-8");
    font_text::Use(nullptr);
    Check(FromGameFile(kGuo) == FromGame(kGuo), "... with no such language in use: always the game's bytes");
    font_text::Use(Fonts());

    // The side panel.
    static const cjk::FontSet *four = cjk::LoadFonts("test_font_text_tmp\\", {"a.ttf", "a.ttf", "a.ttf", "a.ttf"});
    font_text::Use(four);
    const int normal = width(two, 103), small = width(two, 101);
    {
        const font_text::OnSide side;
        Check(normal > small && width(two, 103) == small && width(two, 106) > normal,
              "on the side panel: the windows' font has the side's size, a title its own");
        SideAgain();
        Check(width(two, 103) == small, "... also after one inside another");
    }
    Check(width(two, 103) == normal, "... only while it is drawn");
    {
        const int title = width(two, 106);
        const font_text::OnSide side;
        {
            const font_text::InSize size(cjk::Level::Title);
            Check(title > normal && width(two, 101) == title && width(two, 103) == title,
                  "in one size: every font of the game, also on the side panel");
        }
        const bool sideAgain = width(two, 103) == small;
        const font_text::InSize size(cjk::Level::Normal);
        Check(sideAgain && width(two, 101) == normal && width(two, 106) == normal, "... only that text; smaller too");
    }
    Check(width(two, 101) == small && width(two, 103) == normal, "... and as before afterwards");
    SideLeft();
    {
        const font_text::OnSide side;
    }
    Check(width(two, 103) == normal, "... one that an error left behind is forgotten by the next");
    {
        const font_text::OnSide side;
        SizeLeft();
        side.AfterError();
        const bool again = width(two, 103) == small && width(two, 106) == g_width(two.c_str(), 107);
        SizeLeft();
        const bool safe = width(two, 103) > 0;
        Check(again && safe, "... or by the one outside it, after the error; what is on the stack since does not matter");
    }
    Check(width(two, 103) == normal, "... and as before after that one");
    font_text::Use(Fonts());

    // Where: only the outermost place counts.
    {
        const font_text::Place place(5, 6, 7, nullptr);
        const font_text::Place inner(50, 60, -1, nullptr);
        Check(place.x == 5 && place.y == 6 && place.width == 7 && inner.x == 50 && inner.y == 60 && inner.width == -1,
              "a place: as it is given");
    }
}

void TestParagraphs()
{
    static const core::site::Site wrapped = SiteOf("wrapped", reinterpret_cast<void *>(&GameWrapped));
    static const core::site::Site middle = SiteOf("middle", reinterpret_cast<void *>(&GameWrappedMiddle));
    static const core::site::Site wrong = SiteOf("wrong", reinterpret_cast<void *>(&GameWrappedMiddle), true);
    static const core::site::Site drawMiddle = SiteOf("drawMiddle", reinterpret_cast<void *>(&GameMiddle));
    static const core::site::Site draw = SiteOf("draw", reinterpret_cast<void *>(&GameDraw));
    static const core::site::Site width = SiteOf("width", reinterpret_cast<void *>(&GameWidth));
    static const font_text::Game game = GameOf(draw, width);
    static const text_lines::Game bad = LinesOf(wrapped, wrong, draw, drawMiddle);
    static const text_lines::Game lines = LinesOf(wrapped, middle, draw, drawMiddle);
    Check(text_lines::Count(kGuo.c_str(), 100, 101, 11, nullptr) == 0, "paragraphs: not there: not counted");
    Check(!text_lines::Attach(bad) && font_text::WhyNot() && !core_hook_is_installed(reinterpret_cast<void *>(&GameWrapped)),
          "paragraphs: other bytes: nothing hooked, fonts cannot be used");
    font_text::AttachForTest(&game);
    Check(text_lines::Attach(lines) && !font_text::WhyNot() &&
              core_hook_is_installed(reinterpret_cast<void *>(&GameWrapped)) &&
              core_hook_is_installed(reinterpret_cast<void *>(&GameWrappedMiddle)),
          "paragraphs: both hooked");
    const auto clear = [] {
        Clear();
        g_paragraphs.clear();
        g_middles.clear();
        g_lines = {};
    };
    int pitch = 0;

    // The game's font: as without.
    clear();
    const char *english = "Zoom out now";
    g_wrapped(english, 20, 10, 40, 101, 3);
    Check(g_paragraphs.size() == 1 && g_paragraphs[0].pointer == english && g_paragraphs[0].x == 20 &&
              g_paragraphs[0].y == 10 && g_paragraphs[0].width == 40 && g_paragraphs[0].font == 101 &&
              g_paragraphs[0].color == 3 && g_lines.after == 1 && g_draws.size() == 3 && g_lines.height == 3 * 16,
          "paragraphs: English: the game's function with what it was given");
    g_wrappedMiddle(english, 20, 10, 40, 101, 3);
    Check(g_paragraphs.size() == 2 && g_paragraphs[1].pointer == english && g_lines.after == 2, "... the other one too");
    g_wrapped("", 20, 10, 40, 101, 3);
    Check(g_paragraphs.size() == 3 && text_lines::Count(english, 40, 101, 11, &pitch) == 0 &&
              text_lines::Count("", 40, 101, 11, &pitch) == 0 && text_lines::Count(nullptr, 40, 101, 11, &pitch) == 0,
          "... an empty text as well; not counted");

    // The language's: its lines, and what the game's function leaves. The two fonts are looked at before.
    g_draw(kGuo.c_str(), 20, 10, 100, 0, 0);
    g_draw(kGuo.c_str(), 20, 10, 101, 0, 0);
    const std::string four = kGuo + kZhong + kGuo + kStop + kZhong;
    const int two = g_width((kGuo + kZhong).c_str(), 101);
    clear();
    g_lines.height = 100;
    g_lines.widest = 7;
    g_wrapped(four.c_str(), 20, 10, two, 101, 3);
    Check(g_paragraphs.empty() && g_draws.size() == 3 && g_draws[0].y == 10 && g_draws[1].y == 26 && g_draws[2].y == 42 &&
              g_draws[0].x == 20 && g_draws[2].x == 20 && g_draws[1].font == 101 && g_draws[1].color == 3,
          "paragraphs: broken where the language may, 16 apart");
    Check(g_lines.height == 100 + 3 * 16 && g_lines.widest == two + 3 && g_lines.insert == 1 && g_lines.blanks == 1 &&
              g_lines.after == 0 && g_state.pen == g_width(kZhong.c_str(), 101) + 3,
          "... the height added, the widest line, the pen of the last one");
    Check(text_lines::Count(four.c_str(), two, 101, 11, &pitch) == 3 && pitch == 16, "... counted as drawn");
    clear();
    g_lines.widest = 500;
    g_wrapped(four.c_str(), 20, 10, two - 1, 101, 3);
    Check(g_draws.size() == 5 && g_lines.widest == 500 && text_lines::Count(four.c_str(), two - 1, 101, 11, &pitch) == 5,
          "... a pixel less: one character a line; a wider one before stays the widest");
    clear();
    g_wrapped(four.c_str(), 20, 10, 30, 100, 3);
    Check(g_draws.size() == 3 && g_draws[1].y == 10 + 10 + 5 + 2 && g_lines.height == 3 * 17 &&
              text_lines::Count(four.c_str(), 30, 100, 10, &pitch) == 3 && pitch == 17,
          "... the small letters' lines further apart");

    clear();
    g_wrapped((kGuo + kZhong + " Zoom " + kGuo).c_str(), 20, 10, two + 2, 101, 3);
    bool own = g_draws.size() >= 3;
    for (const Call &c : g_draws) {
        own = own && c.text.empty();
    }
    Check(own, "... a line of letters only: in the same font");

    clear();
    g_wrapped((kGuo + "$" + "Zoom" + "$" + "Zoom").c_str(), 20, 10, g_width((kGuo + "Zoom").c_str(), 101), 101, 3);
    Check(g_draws.size() == 2, "... '$': where a word may be parted");

    clear();
    std::string many;
    for (int i = 0; i < 130; ++i) {
        many += kGuo;
    }
    g_wrapped(many.c_str(), 20, 10, 5, 101, 3);
    Check(g_draws.size() == 99 && text_lines::Count(many.c_str(), 5, 101, 11, &pitch) == 99, "... at most 99 lines");

    // In the middle.
    clear();
    g_wrappedMiddle(four.c_str(), 20, 10, two + 10, 101, 3);
    Check(g_middles.size() == 3 && g_middles[0].x == 20 && g_middles[0].width == two + 10 && g_middles[1].y == 26 &&
              g_draws.size() == 3 && g_draws[0].x == 25 && g_draws[2].x > 25 && g_lines.height == 48,
          "paragraphs: every line in the middle");

    // The game's font is not known, and an error: the game's function, and it comes to an end.
    clear();
    g_wrapped((kGuo + " x").c_str(), 20, 10, 40, 555, 3);
    Check(g_paragraphs.size() == 1 && g_paragraphs[0].text == "? x" && text_lines::Count(four.c_str(), 40, 555, 11, &pitch) == 0,
          "paragraphs: a font that is not known: the game's function with '?'");
    core::diag::Disable(font_text::Feature(), "a test");
    clear();
    g_wrapped((four + "x " + many).c_str(), 20, 10, 40, 101, 3);
    Check(g_paragraphs.size() == 1 && g_paragraphs[0].text == "?x ?" && g_draws.size() == 1 &&
              text_lines::Count(four.c_str(), 40, 101, 11, &pitch) == 0,
          "... switched off: one '?' for many, no word wider than the line");
    UseChinese();
    clear();
    g_wrapped(Tr(kKeep), 20, 10, 40, 101, 3);
    Check(g_paragraphs.size() == 1 && g_paragraphs[0].text == "Keep", "... the English where it is known");
    UseEnglish();
    font_text::AttachForTest(&game);
}

// ---- The messages' text. The game here has pictures of 40 by 31 pixels, and one (number 9) that is not there.

struct {
    int font, linkFont, first, visible, total, columns;
    int count, next, links[message_text::kMostLinks + 1][message_text::kLinkFields];
} g_message;
struct Body {
    std::string text;
    const char *pointer;
    int x, y, width, mode;
};
std::vector<Body> g_bodies;
int *volatile g_nowhere = nullptr;
__attribute__((noinline)) void __cdecl GameMessage(const char *text, int x, int y, int width, int mode)
{
    g_bodies.push_back(Body{text, text, x, y, width, mode});
}
void(__cdecl *volatile g_body)(const char *, int, int, int, int) = &GameMessage;
struct Shown {
    int number, x, y;
    bool operator==(const Shown &) const = default;
};
std::vector<Shown> g_shown;

void TestMessages()
{
    using V = std::vector<Shown>;
    static const core::site::Site body = SiteOf("body", reinterpret_cast<void *>(&GameMessage));
    static const core::site::Site wrong = SiteOf("wrong", reinterpret_cast<void *>(&GameMessage), true);
    static const core::site::Site draw = SiteOf("draw", reinterpret_cast<void *>(&GameDraw));
    static const core::site::Site width = SiteOf("width", reinterpret_cast<void *>(&GameWidth));
    static const font_text::Game game = GameOf(draw, width);
    const auto gameOf = [](const core::site::Site &site) {
        return message_text::Game{site,
                                  Address(&g_message.font),
                                  Address(&g_message.linkFont),
                                  Address(&g_message.first),
                                  Address(&g_message.visible),
                                  Address(&g_message.total),
                                  Address(&g_message.columns),
                                  Address(&g_lines.height),
                                  Address(&g_state.pen),
                                  Address(&g_lines.insert),
                                  Address(&g_lines.blanks),
                                  Address(&g_message.count),
                                  Address(&g_message.next),
                                  Address(&g_message.links[0][0]),
                                  [](int number, int *w, int *h) {
                                      *w = 40;
                                      *h = 31;
                                      return number != 9;
                                  },
                                  [](int number, int x, int y) {
                                      if (number == 8) { // an error half way
                                          *g_nowhere = 1;
                                      }
                                      g_shown.push_back(Shown{number, x, y});
                                  }};
    };
    static const message_text::Game bad = gameOf(wrong), messages = gameOf(body);
    static const cjk::FontSet *fonts = cjk::LoadFonts("test_font_text_tmp\\", {"a.ttf", "a.ttf", "a.ttf", "a.ttf"});
    font_text::Use(fonts);
    Check(!message_text::Attach(bad) && font_text::WhyNot() && !core_hook_is_installed(reinterpret_cast<void *>(&GameMessage)),
          "messages: other bytes: not hooked, fonts cannot be used");
    font_text::AttachForTest(&game);
    Check(message_text::Attach(messages) && !font_text::WhyNot() && core_hook_is_installed(reinterpret_cast<void *>(&GameMessage)),
          "messages: hooked");
    const auto clear = [](int font, int first = 0, int visible = 30) {
        Clear();
        g_bodies.clear();
        g_shown.clear();
        g_lines = {};
        g_message = {};
        g_message.font = font;
        g_message.linkFont = 102;
        g_message.first = first;
        g_message.visible = visible;
        g_message.columns = 10;
        g_message.total = 77;
    };
    const auto say = [](const std::string &text, int width, int mode) { g_body(text.c_str(), 20, 10, width, mode); };
    // What an earlier use of the fonts would change: they are looked at now.
    g_draw(kGuo.c_str(), 20, 10, 101, 0, 0);
    g_draw(kGuo.c_str(), 20, 10, 102, 0, 0);
    g_draw(kGuo.c_str(), 20, 10, 103, 0, 0);

    clear(103);
    const char *english = "@PZoom @5out@L";
    g_body(english, 20, 10, 40, 1);
    Check(g_bodies.size() == 1 && g_bodies[0].pointer == english && g_bodies[0].x == 20 && g_bodies[0].y == 10 &&
              g_bodies[0].width == 40 && g_bodies[0].mode == 1 && g_message.total == 77 && g_lines.height == 0,
          "messages: English: the game's function with what it was given");

    // The small letters: the game's own rows.
    const std::string three = kGuo + "@L" + kZhong + "@L" + kGuo;
    clear(101);
    say(three, 100, 1);
    Check(g_message.total == 3 && g_lines.height == 48 && g_bodies.empty() && InkOf().x1 == 0, "messages: small letters counted: a row a line, nothing drawn");
    say(three, 100, 0);
    const Ink small = InkOf();
    Check(small.x0 == 20 && g_message.total == 3 && g_lines.height == 96, "... drawn: in those rows, not counted again");
    Clear();
    g_draw(kGuo.c_str(), 20, 10, 101, 0, 0);
    const Ink alone = InkOf();
    Check(small.y0 == alone.y0 + 3 && small.y1 == alone.y1 + 3 + 32, "... three rows lower than text_draw, as the game's");

    // The windows' letters are larger here, 20 rows a line, and the rows are still 16.
    clear(103);
    say(three, 100, 1);
    Check(g_message.total == 4 && g_lines.height == 60, "messages: the windows' font: the height in the game's rows, rounded up");
    say(kGuo, 100, 0);
    const Ink large = InkOf();
    clear(103);
    g_draw(kGuo.c_str(), 20, 10, 103, 0, 0);
    Check(large.x1 - large.x0 > InkOf().x1 - InkOf().x0 && large.y0 >= 10 && large.y1 <= 30, "... larger letters than elsewhere, inside their line");

    // Scrolled: only whole lines, at the place of the rows seen.
    std::string ten = kGuo;
    for (int i = 0; i < 9; ++i) {
        ten += "@L" + kGuo;
    }
    clear(103, 0, 4); // rows 0..64: lines at 0, 20, 40
    say(ten, 100, 0);
    const Ink top = InkOf();
    Check(top.y0 == large.y0 && top.y1 == large.y1 + 40 && g_lines.height == 64, "messages: the part that is seen: the lines that are whole in it");
    clear(103, 1, 4); // 16..80: lines at 20, 40, 60
    say(ten, 100, 0);
    Check(InkOf().y0 == large.y0 + 4 && InkOf().y1 == large.y1 + 44, "... a row further: 16 pixels up");
    clear(103);
    say(ten, 100, 1);
    const int rows = g_message.total;
    clear(103, rows - 4, 4);
    say(ten, 100, 0);
    Check(rows == 13 && InkOf().y1 > 10 + 64 - 20 && InkOf().y1 <= 10 + 64, "... at the end: the last line is there");
    clear(103, 0, 1);
    say(ten, 100, 0);
    Check(InkOf().y0 == large.y0 && InkOf().y1 == large.y1, "... a part lower than a line: its first line all the same");
    clear(103, 40, 4);
    say(ten, 100, 0);
    Check(InkOf().x1 == 0 && g_lines.height == 0, "... past the end: nothing");

    // A new paragraph is further right, as is its width.
    clear(101);
    say(kGuo + "@P" + kGuo + kGuo, 50 + 25, 1);
    Check(g_message.total == 2, "messages: a paragraph: its first line starts 50 further right ...");
    say(kGuo + "@P" + kGuo + kGuo + kGuo, 50 + 25, 1);
    Check(g_message.total == 3, "... and has that much less room");
    clear(101, 1, 1);
    say(kGuo + "@P" + kGuo, 200, 0);
    Check(InkOf().x0 == 70, "... drawn there");

    // Pictures: the frame is 160 wide, so one of 40 stands at (160 - 40 - 4) / 2 - 4.
    clear(101);
    say(kGuo + "@G7" + kZhong, 100, 1);
    Check(g_message.total == 1 + 2 + 1 && g_shown.empty(), "messages: a picture: as many rows as the game leaves for it");
    say(kGuo + "@G7" + kZhong, 100, 0);
    Check(g_shown == (V{{7, 20 + 54, 10 + 16}}) && InkOf().y1 > 10 + 48, "... under its line, in the middle; the text goes on below");
    clear(101);
    say("@G7" + kZhong, 100, 0);
    Check(g_shown == (V{{7, 74, 10}}), "... first of all: at the top");
    clear(101);
    say("@P@G7" + kZhong, 100, 1);
    Check(g_message.total == 1 + 1 + 2 + 1, "... after an empty line: under it");
    clear(101, 2, 2);
    say(kGuo + "@G7" + kZhong, 100, 0);
    Check(g_shown == (V{{7, 74, 10 - 16}}), "... scrolled half out: still drawn, higher");
    clear(101, 3, 2);
    say(kGuo + "@G7" + kZhong, 100, 0);
    Check(g_shown.empty(), "... scrolled out: not");
    clear(101, 0, 1);
    say(kGuo + "@G7" + kZhong, 100, 0);
    Check(g_shown.empty(), "... not reached: not");
    clear(101);
    say(kGuo + "@G7\t" + kZhong, 100, 0);
    const Ink tab = InkOf();
    clear(101);
    say(kGuo + "@G7" + kZhong, 100, 0);
    Check(tab.x0 == InkOf().x0 && tab.x1 == InkOf().x1, "... a tab after its number is not shown");
    clear(101);
    say(kGuo + "@G9" + kZhong, 100, 1);
    Check(g_message.total == 2, "... one that is not there: no room for it");

    // Links.
    const std::string linked = kGuo + " @12" + kZhong + kZhong + " " + kGuo;
    clear(101);
    say(linked, 200, 1);
    Check(g_message.count == 0, "messages: links: none while it is counted");
    say(linked, 200, 0);
    const int at = 20 + g_width((kGuo + " ").c_str(), 101);
    const int *link = g_message.links[0];
    Check(g_message.count == 1 && g_message.next == 1 && link[4] == 12 && link[0] >= at - 6 && link[0] <= at && link[1] > link[0] + 24 &&
              link[1] <= link[0] + 32 && link[2] == 9 && link[3] == 23,
          "... drawn: its number, its place as large as the game's");
    const auto lightLetters = [] { // the letters' own color has more pixels than their edge
        int light = 0, dark = 0;
        for (const auto &row : g_picture) {
            light += static_cast<int>(std::count(std::begin(row), std::end(row), kLight));
            dark += static_cast<int>(std::count(std::begin(row), std::end(row), kDark));
        }
        return light > dark;
    };
    clear(101);
    say(kZhong + kZhong, 200, 0);
    const bool darkText = !lightLetters();
    clear(101);
    say("@12" + kZhong + kZhong, 200, 0);
    Check(darkText && lightLetters(), "... the link in its own font's colors");
    clear(103);
    say(linked, 200, 0);
    Check(link[2] == 9 && link[3] == 27, "... larger letters: a larger place");
    clear(103);
    say(kGuo + " @12" + kZhong + kZhong + kZhong + kZhong, 40, 0);
    Check(g_message.count >= 2 && g_message.links[0][4] == 12 && g_message.links[1][4] == 12 && g_message.links[1][0] == 18 &&
              g_message.links[1][2] == g_message.links[0][2] + 20,
          "... in two lines: two places");
    std::string many;
    for (int i = 0; i < 60; ++i) {
        many += "@7" + kGuo + " ";
    }
    clear(101, 0, 1000);
    say(many, 100, 0);
    Check(g_message.count == 50 && g_message.next == 50 && g_message.links[50][4] == 0, "... at most 50");

    // What only one of the games has: headings, a line drawn twice, rows left over for the scroll bar.
    static int left = 0;
    static message_text::Game more = messages;
    more.headings = "BH";
    more.headingFont = [](char letter) { return letter == 'B' ? 102 : 101; }; // small light letters, small dark ones
    more.twice = [](int font) { return font == 102; };
    more.pictureRows = Address(&left);
    int hooks = 0;
    const auto rowsOf = [](int from, int to) { // in these rows of the text: how wide, and whether its letters are dark
        int end = 0, dark = 0, light = 0;
        for (int y = 10 + from; y < 10 + to; ++y) {
            for (int x = 0; x < kW; ++x) {
                end = g_picture[y][x] != kBack ? std::max(end, x + 1) : end;
                dark += g_picture[y][x] == kDark;
                light += g_picture[y][x] == kLight;
            }
        }
        return std::pair<int, bool>(end - 20, dark > light);
    };
    clear(103);
    say("@H" + kGuo, 200, 0);
    const auto letterH = rowsOf(0, 20);
    clear(103);
    say(kGuo, 200, 0);
    const auto plain = rowsOf(0, 20);
    Check(letterH.first > plain.first && !letterH.second, "messages: a game without headings: \"@H\" is no code");
    message_text::Detours(more, &hooks);
    clear(103);
    left = 50;
    say("@H" + kGuo + "@L" + kGuo, 200, 0);
    const auto title = rowsOf(0, 20), after = rowsOf(20, 40);
    Check(title.second && title.first < plain.first && title.first > 5 && after == plain && left == 0,
          "messages: a heading: its line in the heading's font, the next one in the text's; no rows left for the scroll bar");
    clear(103);
    say("@H@B" + kGuo, 200, 0);
    const auto both = rowsOf(0, 20);
    clear(103);
    say("@B" + kGuo + "@H" + kGuo, 200, 0);
    const auto turned = rowsOf(0, 20);
    Check(!both.second && both.first == title.first && !turned.second && turned.first > both.first,
          "... with two marks: the stronger one's, whichever is first and wherever in the line");
    std::string row;
    for (int i = 0; i < 6; ++i) {
        row += kGuo;
    }
    clear(103);
    say("@H" + row + "@L" + kGuo, 40, 0); // three small characters a line, two of the text's
    const bool goesOn = rowsOf(0, 20).second && rowsOf(20, 40) == rowsOf(0, 20) && rowsOf(40, 60) == plain && rowsOf(60, 80).first < 0;
    clear(103);
    say("@H" + row + "@L" + kGuo, 40, 1);
    Check(goesOn && g_message.total == 4, "... longer than its line: all its lines, broken by its own font's width");
    clear(103);
    say("@H" + kGuo + "@P" + kGuo, 200, 0);
    Check(rowsOf(0, 20) == title && !rowsOf(20, 40).second, "... a paragraph ends it");
    clear(102);
    g_draw(kGuo.c_str(), 20, 13, 102, 0, 0);
    const Ink one = InkOf();
    clear(102);
    say("@4" + kGuo, 200, 0);
    const Ink two = InkOf();
    Check(two.x0 == one.x0 - 1 && two.y0 == one.y0 - 1 && two.x1 == one.x1 && two.y1 == one.y1 && g_message.count == 1,
          "messages: a font the game draws twice: once more, a pixel up and to the left, its link once");
    message_text::Detours(messages, &hooks);

    // Not possible: the game's function.
    clear(555);
    say(kGuo + kGuo + "@L" + kGuo, 100, 0);
    Check(g_bodies.size() == 1 && g_bodies[0].text == "?@L?", "messages: a font that is not known: the game's function with '?'");
    core::diag::Disable(font_text::Feature(), "a test");
    clear(101);
    say(three, 100, 1);
    Check(g_bodies.size() == 1 && g_bodies[0].mode == 1 && g_bodies[0].text == "?@L?@L?", "... switched off: the same");
    font_text::AttachForTest(&game);
    clear(101);
    g_pixels = nullptr;
    say(three, 100, 1);
    const bool counted = g_bodies.empty() && g_message.total == 3;
    say(three, 100, 0);
    g_pixels = &g_picture[0][0];
    Check(counted && g_bodies.size() == 1, "... no picture to draw to: counted all the same, drawn by the game");
    clear(101);
    g_lines.height = 5;
    say("@12" + kGuo + "@G8" + kGuo, 100, 0);
    Check(g_bodies.size() == 1 && g_shown.empty() && g_lines.height == 5 && g_message.count == 0 && g_message.next == 0,
          "... an error half way: drawn by the game, which adds its rows and links to what was there before");
    font_text::AttachForTest(&game);
    font_text::Use(Fonts());
}

// ---- Cutting: the game's three functions.

__attribute__((noinline)) int __cdecl GameLength(const char *text)
{
    int n = 0;
    while (text[n] && n < 10000) {
        ++n;
    }
    return n;
}
int(__cdecl *volatile g_length)(const char *) = &GameLength;

int g_expands = 0;
const char *g_expandedInto = nullptr;
// "[" and one letter and "]" for a name; full: no end and 0, as in the game. '!' in place of the letter: no such tag.
__attribute__((noinline)) unsigned char __thiscall GameExpand(void *self, const char *sentence, char *buffer, int size)
{
    g_expands += self == &g_expands;
    g_expandedInto = buffer;
    int n = 0;
    for (const char *c = sentence;; ++c) {
        if (*c == '[') {
            if (c[1] == '!') {
                return 0;
            }
            for (const char *k = "\xe4\xb8\xad\xe5\x9c\x8b"; *k; ++k) {
                if (n >= size) {
                    return 0;
                }
                buffer[n++] = *k;
            }
            c += 2;
            continue;
        }
        if (n >= size) {
            return 0;
        }
        buffer[n++] = *c;
        if (!*c) {
            return 1;
        }
    }
}
unsigned char(__thiscall *volatile g_expand)(void *, const char *, char *, int) = &GameExpand;

struct City {
    BYTE other[3], kind;
    char rest[5], name[text_cut::kNameSize];
} g_city;
char g_nameBuffer[text_cut::kNameSize + 4];
int g_names = 0;
__attribute__((noinline)) const char *__thiscall GameCityName(void *city, int font, int width)
{
    ++g_names;
    std::snprintf(g_nameBuffer, sizeof(g_nameBuffer), "game%d,%d", font, width);
    return city == &g_city ? g_nameBuffer : nullptr;
}
const char *(__thiscall *volatile g_cityName)(void *, int, int) = &GameCityName;

void TestCuts()
{
    static const core::site::Site length = SiteOf("length", reinterpret_cast<void *>(&GameLength));
    static const core::site::Site expand = SiteOf("expand", reinterpret_cast<void *>(&GameExpand));
    static const core::site::Site wrong = SiteOf("wrong", reinterpret_cast<void *>(&GameExpand), true);
    static const core::site::Site name = SiteOf("name", reinterpret_cast<void *>(&GameCityName));
    static const core::site::Site width = SiteOf("width", reinterpret_cast<void *>(&GameWidth));
    const auto gameOf = [](const core::site::Site &expanding, const char *(*shown)(const char *) = nullptr) {
        return text_cut::Game{length, 99, expanding, width, &name, offsetof(City, kind), offsetof(City, name), Address(g_nameBuffer), shown};
    };
    static const text_cut::Game bad = gameOf(wrong), game = gameOf(expand);
    // A language's names: one city's.
    static const std::string shownName = kGuo + kZhong + kGuo + kZhong;
    static const text_cut::Game withNames = gameOf(expand, [](const char *of) { return std::strcmp(of, "Athens") == 0 ? shownName.c_str() : nullptr; });

    Check(g_length(std::string(300, 'x').c_str()) == 300, "cuts: (the game's own: any length)");
    Check(!text_cut::Attach(bad, true, false) && core_hook_is_installed(reinterpret_cast<void *>(&GameLength)) &&
              !core_hook_is_installed(reinterpret_cast<void *>(&GameExpand)) &&
              !core_hook_is_installed(reinterpret_cast<void *>(&GameCityName)),
          "cuts: other bytes: only the notices' hook");

    font_text::Use(nullptr);
    const std::string ascii(99, 'x');
    Check(g_length("") == 0 && g_length("Zoom") == 4 && g_length(ascii.c_str()) == 99 && g_length((ascii + "yz").c_str()) == 99,
          "cuts: a notice in any language: at most its place, a shorter one as it is");
    std::string han;
    for (int i = 0; i < 40; ++i) {
        han += kGuo;
    }
    Check(g_length(han.c_str()) == 99 && g_length(("x" + han).c_str()) == 97 && g_length((han.substr(0, 90) + "Ren\xe9 " + han).c_str()) == 99,
          "cuts: ... at a whole character");
    const std::string inside = ("x" + han).substr(0, 99), oneByte = std::string(98, 'x') + "\xe9";
    Check(g_length(inside.c_str()) == 99, "cuts: ... one the game has cut itself, in English: as it is");
    font_text::Use(Fonts());
    Check(g_length(inside.c_str()) == 97 && g_length(han.substr(0, 99).c_str()) == 99 && g_length(oneByte.c_str()) == 99,
          "cuts: ... in a language with fonts: without the character it was cut in");
    font_text::Use(nullptr);
    Check(CountInLog("the game has room for 99") == 1, "cuts: ... the log says so once");

    // The other two are not there without a language.
    core_hook_remove_all();
    Check(text_cut::Attach(game, false, true) && core_hook_is_installed(reinterpret_cast<void *>(&GameLength)) &&
              core_hook_is_installed(reinterpret_cast<void *>(&GameExpand)) &&
              !core_hook_is_installed(reinterpret_cast<void *>(&GameCityName)),
          "cuts: a language and no fonts in this run: the notices and the sentences");
    core_hook_remove_all();
    Check(text_cut::Attach(bad, false, true) && !core_hook_is_installed(reinterpret_cast<void *>(&GameExpand)) &&
              CountInLog("a long event message may run into the next one") == 1,
          "cuts: ... other bytes: told, and the rest goes on");
    core_hook_remove_all();
    Check(text_cut::Attach(withNames, false, false) && !core_hook_is_installed(reinterpret_cast<void *>(&GameCityName)) &&
              !core_hook_is_installed(reinterpret_cast<void *>(&GameExpand)),
          "cuts: ... names, and no language to choose: the same");
    core_hook_remove_all();
    Check(text_cut::Attach(withNames, false, true) && core_hook_is_installed(reinterpret_cast<void *>(&GameCityName)),
          "cuts: ... names and a language: the cities' too");
    core_hook_remove_all();
    Check(text_cut::Attach(game, true, true) && core_hook_is_installed(reinterpret_cast<void *>(&GameExpand)) &&
              core_hook_is_installed(reinterpret_cast<void *>(&GameCityName)),
          "cuts: all three hooked");

    char buffer[64];
    const auto expanded = [&](const std::string &sentence, int size) {
        std::memset(buffer, 'z', sizeof(buffer));
        return g_expand(&g_expands, sentence.c_str(), buffer, size);
    };
    Check(expanded("Zoom [a] out", 8) == 0 && g_expandedInto == buffer && buffer[7] == '\xad' && buffer[8] == 'z',
          "cuts: a sentence without fonts in use: the game's function, into its buffer");
    font_text::Use(Fonts());
    g_expands = 0;
    Check(expanded("A [a]!", 20) == 1 && std::string(buffer) == "A " + kZhong + kGuo + "!" && buffer[10] == 'z' && g_expands == 1,
          "cuts: a sentence that fits: all of it, nothing after its end");
    Check(expanded("A [a]!", 10) == 1 && std::string(buffer) == "A " + kZhong + kGuo + "!", "cuts: ... just fits");
    Check(expanded("A [a]!", 9) == 0 && std::string(buffer) == "A " + kZhong + kGuo, "cuts: no room for the last sign and the end");
    Check(expanded("A [a]!", 7) == 0 && std::string(buffer) == "A " + kZhong && buffer[6] == 'z', "cuts: full inside a character: the whole ones");
    Check(expanded("A [!] b", 20) == 0 && std::string(buffer) == "A ", "cuts: an unknown tag: what is before it, with an end");
    Check(expanded("A", 0) == 0 && buffer[0] == 'z' && expanded("A", 1) == 0 && buffer[0] == '\0', "cuts: no room at all");

    Check(text_cut::ShortName(kGuo + kZhong + kGuo) == kGuo + kZhong && text_cut::ShortName("Athens") == "Athe" &&
              text_cut::ShortName("A" + kGuo + kZhong) == "A" + kGuo && text_cut::ShortName("AB" + kGuo + kZhong) == "AB" + kGuo &&
              text_cut::ShortName(kGuo) == kGuo && text_cut::ShortName("").empty() &&
              text_cut::ShortName(Utf8(0xe9) + "abcd") == Utf8(0xe9) + "abc",
          "cuts: a short name: two Chinese characters or four letters");
    const auto named = [&](const std::string &text, int font, int room, int kind = 0xff) {
        g_city.kind = static_cast<BYTE>(kind);
        std::memset(g_city.name, 0, sizeof(g_city.name));
        std::memcpy(g_city.name, text.data(), std::min(text.size(), sizeof(g_city.name)));
        g_names = 0;
        return std::string(g_cityName(&g_city, font, room));
    };
    const std::string three = kGuo + kZhong + kGuo;
    const int wide = g_width(three.c_str(), 101);
    Check(named("Athens", 101, 5) == "game101,5" && g_names == 1 && named(three, 101, 5, 3) == "game101,5",
          "cuts: a name in the game's letters, or one of the game's own: its function");
    Check(named(three, 101, wide + 1) == three && g_names == 0 && named(three, 101, wide) == kGuo + kZhong,
          "cuts: a Chinese name: whole when narrower than its column, else short");
    Check(named(three, 0, 5) == three && named(three, 101, -1) == three && named(three, -100, 500) == kGuo + kZhong &&
              named(three, 101, -100) == kGuo + kZhong && named(three, 101, 0) == three,
          "cuts: ... no column given: whole; asked for the short one: short");
    Check(named(han, 101, -1) == han.substr(0, 30), "cuts: ... a name without an end: not past its place");
    static text_cut::Game other = game;
    other.nameOwn = 0xfe;
    other.nameBelowZero = true;
    int hooks = 0;
    text_cut::Detours(other, &hooks);
    Check(named(three, 101, -1, 0xfe) == kGuo + kZhong && named(three, -100, wide + 1, 0xfe) == three &&
              named(three, 101, wide + 1, 0xfe) == three && named(three, 101, 5, 0xff) == "game101,5",
          "cuts: the other game's: its own mark, short for any width below 0");
    text_cut::Detours(game, &hooks);
    font_text::Use(nullptr);
    Check(named(three, 101, 5) == "game101,5", "cuts: no language with fonts in use: the game's function");
    font_text::Use(Fonts());
    core_hook_remove_all();
    Check(text_cut::Attach(withNames, true, true), "cuts: (with a language's names)");
    const int all = g_width(shownName.c_str(), 101);
    Check(named("Athens", 101, all + 1) == shownName && named("Athens", 101, all) == kGuo + kZhong && std::strcmp(g_city.name, "Athens") == 0,
          "cuts: a name the language has: whole where there is room, else its first two characters; what is stored stays");
    Check(named("Athens", -100, 500) == kGuo + kZhong && named("Athens", 101, -100) == kGuo + kZhong, "cuts: ... asked for the short one");
    Check(named("Sparta", 101, 5) == "game101,5" && named(three, 101, all) == three, "cuts: ... one it does not have: as before");
}

// What cannot be drawn: English where it is known.

void UseChinese()
{
    const std::string file = "test.keep - = " + kGuo + kZhong + "\n";
    UseStrings({{"test", file}}, nullptr);
    UseTable(ReadStrings({{"test", file}}, nullptr, true));
}

void TestNotDrawn()
{
    UseChinese();
    const char *shown = Tr(kKeep);
    Check(shown == kGuo + kZhong, "strings: accepted in a language with fonts");
    Clear();
    g_draw(shown, 20, 20, 555, 9, 0);
    Check(g_draws.size() == 1 && g_draws[0].text == "Keep" && g_draws[0].font == 555 && g_width(shown, 555) == 24,
          "a font of the game that is not known: the English");
    Clear();
    const std::string other = kZhong + "x";
    g_draw(other.c_str(), 20, 20, 555, 9, 0);
    Check(g_draws.size() == 1 && g_draws[0].text == "?x", "... '?' where no English is known");
    Clear();
    g_draw(shown, 20, 20, 101, 0, 0);
    Check(g_draws.size() == 1 && g_draws[0].text.empty(), "... and the known ones go on");

    static const core::site::Site draw = SiteOf("draw", reinterpret_cast<void *>(&GameDraw));
    static const core::site::Site width = SiteOf("width", reinterpret_cast<void *>(&GameWidth));
    static const font_text::Game game = GameOf(draw, width);

    // Another picture format, a picture that is not there or too small: not looked at, and tried again later.
    font_text::AttachForTest(&game);
    Clear();
    g_format = 1;
    g_draw(shown, 20, 20, 102, 0, 0);
    g_format = 2;
    g_pitch = 100;
    g_draw(shown, 20, 20, 102, 0, 0);
    g_pitch = kW * 2;
    uint16_t *pixels = g_pixels;
    g_pixels = nullptr;
    g_draw(shown, 20, 20, 102, 0, 0);
    g_pixels = pixels;
    Check(g_draws.size() == 3 && g_draws[0].text == "Keep" && g_draws[2].text == "Keep" && !font_text::LookOf(2) &&
              font_text::Works(),
          "a picture it cannot draw to: the English");
    Clear();
    g_draw(shown, 20, 20, 102, 0, 0);
    Check(font_text::LookOf(2) && g_draws.back().text.empty(), "... and drawn when there is one");
    Clear();
    g_pixels = nullptr;
    g_draw(shown, 20, 20, 102, 0, 0);
    g_pixels = pixels;
    g_format = 1;
    g_draw(shown, 20, 20, 102, 0, 0);
    g_format = 2;
    g_pitch = 100;
    g_draw(shown, 20, 20, 102, 0, 0);
    g_pitch = kW * 2;
    Check(g_draws.size() == 3 && g_draws[0].text == "Keep" && g_draws[1].text == "Keep" && g_draws[2].text == "Keep" &&
              font_text::Works(),
          "... none again, with a font it has looked at: the English, no error");
    font_text::AttachForTest(&game);
    Clear();
    g_blind = true;
    g_draw(shown, 20, 20, 102, 0, 0);
    g_blind = false;
    Check(!font_text::LookOf(2) && g_draws.back().text == "Keep" && InkOf(kBack).x0 == 0 && font_text::Works(),
          "a font without letters: the English");
    g_draw(shown, 20, 20, 102, 0, 0);
    Check(font_text::LookOf(2) && g_draws.back().text.empty(), "... looked at again the next time");
    font_text::AttachForTest(&game);
    Clear();
    g_blind = true;
    for (int i = 0; i < 19; ++i) {
        g_draw(shown, 20, 20, 102, 0, 0);
    }
    const bool before = font_text::Works();
    g_draw(shown, 20, 20, 102, 0, 0);
    g_blind = false;
    Check(before && !font_text::Works() && g_width(shown, 102) == 24,
          "... twenty times without: switched off, so that the language is left");

    // An error of the game's function while its letters are looked at.
    font_text::AttachForTest(&game);
    Clear();
    for (int x = 0; x < 64; ++x) {
        g_picture[20][x] = static_cast<uint16_t>(x);
    }
    g_state.pen = 5;
    g_faultAt = 'K';
    g_draw(kZhong.c_str(), 200, 20, 102, 0, 0);
    g_faultAt = 0;
    bool same = true;
    for (int x = 0; x < 64; ++x) {
        same = same && g_picture[20][x] == x;
    }
    Check(same && g_state.clip[0] == kH && g_state.clip[2] == kW && !font_text::Works() && g_draws.back().text == "?" &&
              g_state.pen == 5 + 6 + 3,
          "an error there: everything as before it, switched off, the text the game's way");
    Clear();
    g_draw(shown, 20, 20, 101, 0, 0);
    Check(g_draws.size() == 1 && g_draws[0].text == "Keep" && g_width(shown, 101) == 24,
          "... from then on English where it is known");
    Check(ForGame(shown).Get() == std::string("??") && !font_text::CanShow(shown), "... '?' for what is new");
    font_text::AttachForTest(&game);
    Check(font_text::CanShow(shown), "(on again for the rest)");
    UseEnglish();
}

// ASCII 6 wide, a Chinese character 12.
int Wide(const std::string &s)
{
    int w = 0;
    for (size_t at = 0; at < s.size();) {
        const cjk::Decoded d = cjk::Decode(s, at);
        w += d.character == cjk::kOwnFontMark ? 0 : d.character < 0x80 ? 6 : 12;
        at += static_cast<size_t>(d.bytes);
    }
    return w;
}

// ---- A language folder with fonts.

void Put(const std::string &path, const std::string &data)
{
    if (std::FILE *f = std::fopen(path.c_str(), "wb")) {
        std::fwrite(data.data(), 1, data.size(), f);
        std::fclose(f);
    }
}

// The side panel's rows: 14 apart in a language with fonts, where that has room.
void TestSideRows()
{
    namespace sr = core::ui::side_rows;
    sr::Data data;
    data.unemployed = sr::Row{"a", "1"};
    data.army = sr::Row{"b", ""};
    data.blocks.push_back(sr::Block{"t", {sr::Row{"c", "2"}, sr::Row{"d", "3"}}, {}, {}});
    const sr::Look look(13, 13, 13, 0, 0, 8);
    const auto pitch = [&](int room) {
        const sr::Layout l = sr::Choose(data, look, 160, room, [](const std::string &s, sr::Letters) { return Wide(s); });
        return l.items.empty() ? 0 : l.pitch * 100 + static_cast<int>(l.items.size());
    };
    font_text::Use(nullptr);
    font_text::Spare(Fonts());
    int room = 0;
    while (pitch(room) < pitch(1000)) { // the least room for all of it, 13 apart
        ++room;
    }
    Check(pitch(1000) / 100 == 13, "side rows: English: as they were, also when the fonts are there for the names");
    font_text::Spare(nullptr);
    font_text::Use(Fonts());
    Check(pitch(1000) == pitch(room) + 100 && pitch(1000) / 100 == 14, "side rows: a language with fonts: 14 apart");
    Check(pitch(room) / 100 == 13 && pitch(room + 4) / 100 == 14 && pitch(room + 3) / 100 == 13,
          "side rows: ... 13 where all of it does not fit otherwise");
    font_text::Use(nullptr);
}

void TestPack()
{
    const std::string base = "test_font_text_tmp\\", at = base + "languages\\zh\\";
    CreateDirectoryA((base + "languages").c_str(), nullptr);
    CreateDirectoryA((base + "languages\\zh").c_str(), nullptr);
    CopyFileA((base + "a.ttf").c_str(), (at + "a.ttf").c_str(), FALSE);
    const std::string head = "[pack]\nformat = 1\nname = " + kZhong + "\nname_en = Chinese\n";
    const std::string fonts = "[fonts]\nsmall = a.ttf\ntext = a.ttf\nlarge = a.ttf\n";
    Put(at + "common.txt", "test.keep - = " + kGuo + "\n");
    const GameFiles files("test", nullptr, 0, 0, true);
    font_text::Use(nullptr);
    const auto prepare = [&](const char *want = "zh") { return Prepare(files, base, want, "xx", nullptr, false); };

    Put(at + "pack.ini", head);
    const Prepared *without = prepare();
    Check(without && !FontsNamed(), "pack: without [fonts]");
    Use(without);
    Check(std::strcmp(Tr(kKeep), "Keep") == 0 && !FontsLost(), "pack: ... a text the game's fonts do not have: English");
    Use(nullptr);

    Put(at + "pack.ini", head + "[fonts]\nsmall = a.ttf\ntext = none.ttf\nlarge = a.ttf\n");
    Check(!prepare() && FontsNamed() && CountInLog("not used without its fonts") == 1,
          "pack: a font that is not there: the language is not used, the log says so");
    Put(at + "pack.ini", head + "[fonts]\nsmall = ..\\..\\a.ttf\ntext = a.ttf\nlarge = a.ttf\n");
    Check(!prepare(), "pack: a font outside the folder: the same");

    Put(at + "pack.ini", head + fonts);
    const PackInfo info = ReadPack(head + fonts, "test");
    Check(info.ok && info.hasFonts && info.fonts.side == "a.ttf" && info.fonts.normal.empty() && info.fonts.text == "a.ttf" &&
              info.fonts.title == "a.ttf",
          "pack: [fonts] read");
    Check(!ReadPack(head + "[fonts]\nsmall =\n", "test").hasFonts, "pack: [fonts] without a file: none");
    const Prepared *with = prepare();
    Check(with && FontsNamed() && !cjk::FontOf(cjk::Level::Side), "pack: its fonts loaded, not in use yet");
    std::string name = kZhong;
    Check(!ShowableNow(&name), "pack: its name cannot be shown yet");
    std::vector<Language> languages(1);
    languages[0].folder = "zh";
    languages[0].info = info;
    LoadFontsForNames(languages);
    Check(ShowableNow(&name) && name == kZhong && !FontsLost(), "pack: English in use: its fonts show its name in the list");
    std::string unknown = Utf8(kUnused);
    Check(!ShowableNow(&unknown), "pack: ... not one with a character they do not have");
    Clear();
    const char *german = "Spa\xdf\x85";
    g_draw(german, 20, 20, 101, 0, 0);
    Check(g_draws.size() == 1 && g_draws[0].pointer == german && g_width(german, 101) == 30,
          "names only: two one-byte letters that look like a character: the game's");
    const char *french = "caf\xe9\xa0\xbb"; // an e with an accent, a no-break space, a closing quotation mark
    g_draw(french, 20, 20, 101, 0, 0);
    Check(g_draws.size() == 2 && g_draws[1].pointer == french, "names only: ... three that look like a Chinese one: the game's");
    g_draw(kZhong.c_str(), 20, 20, 101, 0, 0);
    Check(g_draws.back().text.empty(), "names only: ... a single Chinese character with a byte no such text has: a name");
    g_draw((Utf8(0x738b) + Utf8(0x738b)).c_str(), 20, 20, 101, 0, 0);
    Check(g_draws.back().text.empty(), "names only: ... two without one: a name");
    g_draw((Utf8(0x416) + Utf8(0x416)).c_str(), 20, 20, 101, 0, 0);
    Check(g_draws.back().text.empty(), "names only: ... two such characters are a name");
    font_text::Spare(nullptr);
    Use(with);
    Check(cjk::FontOf(cjk::Level::Side) && Tr(kKeep) == kGuo && !FontsLost(), "pack: in use: its texts and its fonts at once");
    g_draw(Utf8(0x416).c_str(), 20, 20, 101, 0, 0);
    Check(g_draws.back().text.empty(), "pack: in use: a single character of two bytes is its own");
    Use(nullptr);
    Check(!cjk::FontOf(cjk::Level::Side) && std::strcmp(Tr(kKeep), "Keep") == 0, "pack: English again: neither");
    Use(with);
    FontsFailed();
    Check(Current().empty() && std::strcmp(Tr(kKeep), "Keep") == 0, "pack: the hooks failed: English");
    Use(with);
    static const core::site::Site draw = SiteOf("draw", reinterpret_cast<void *>(&GameDraw));
    static const core::site::Site width = SiteOf("width", reinterpret_cast<void *>(&GameWidth));
    static const font_text::Game game = GameOf(draw, width);
    font_text::AttachForTest(&game);
    g_faultAt = 'A';
    Clear();
    g_draw(Tr(kKeep), 20, 20, 101, 0, 0);
    g_faultAt = 0;
    Check(FontsLost() && g_draws.back().text == "Keep", "pack: an error in use: the fonts are lost, the text English");
    Use(nullptr);
    Check(!FontsLost(), "pack: ... not in English");
    Check(!prepare(), "pack: ... and the language cannot be chosen again");
    font_text::AttachForTest(nullptr);
    Check(!prepare(), "pack: fonts cannot be used in this run: neither can the language");
    TestSideRows();
    for (const char *n : {"pack.ini", "common.txt", "a.ttf"}) {
        DeleteFileA((at + n).c_str());
    }
    RemoveDirectoryA((base + "languages\\zh").c_str());
    RemoveDirectoryA((base + "languages").c_str());
}

// ---- The names of files (core/lang/name_text): letters the game's fonts have by the game, the others in one language's.

void TestNames()
{
    static const core::site::Site draw = SiteOf("draw", reinterpret_cast<void *>(&GameDraw));
    static const core::site::Site width = SiteOf("width", reinterpret_cast<void *>(&GameWidth));
    static const font_text::Game game = GameOf(draw, width);
    font_text::AttachForTest(&game);
    font_text::Use(nullptr);
    font_text::Spare(nullptr);
    // Another font: every character 9 pixels wide at 14 px, with kUnused, without kZhong.
    Made other;
    other.Add(Bytes{}, 1200);
    for (const char32_t c : kHan) {
        if (c != 0x4e2d) {
            other.Add(Box(0, 0, 700, 900), 800, c);
        }
    }
    other.Add(Box(0, 0, 700, 900), 800, kUnused);
    Bytes file = MakeFile(other);
    FixSums(&file);
    const std::string at = "test_font_text_tmp\\", unused = Utf8(kUnused);
    for (const char *folder : {"n1\\", "n2\\"}) {
        CreateDirectoryA((at + folder).c_str(), nullptr);
        CopyFileA((at + "a.ttf").c_str(), (at + folder + "f.ttf").c_str(), FALSE);
    }
    WriteFont((at + "n2\\f.ttf").c_str(), file);
    const cjk::FontNames names{"f.ttf", "f.ttf", "f.ttf", "f.ttf"};
    const name_text::Folder first{at + "n1\\", names}, second{at + "n2\\", names}, none{at + "n3\\", names};
    constexpr int kFont = 102, kY = 20, kA = 14, kB = 9, kLetter = 6; // how far a letter goes on in each
    const name_text::Own own{[](const char *t) { return g_width(t, kFont); },
                             [](const char *t, int x) { g_draw(t, x, kY, kFont, 0, 0); }};
    const auto wide = [&](const std::string &t) { return name_text::Width(t, t, own); };
    const auto drawn = [&](const std::string &t, const std::string &whole) {
        Clear();
        return name_text::Draw(t, whole, 100, kY, kFont, own) - 100;
    };
    const auto read = [] { return CountInLog("read, for names"); };

    name_text::SetFolders({first, second}, nullptr);
    const std::string latin = "Caf" + Utf8(0xe9) + "_1.svx";
    Check(drawn(latin, latin) == 10 * kLetter && g_draws.size() == 1 && g_draws[0].text == "Caf\xe9_1.svx" &&
              g_draws[0].x == 100 && wide(latin) == 10 * kLetter && read() == 0,
          "names: letters the game's fonts have: the game's functions, in one piece, and no font is read");
    Check(wide(kGuo) == kA && read() == 1, "names: another letter: the first language's font is read");
    const std::string mixed = "a" + kGuo + kZhong + "b";
    Check(drawn(mixed, mixed) == 2 * kLetter + 2 * kA && g_draws.front().text == "a" && g_draws.front().x == 100 &&
              g_draws.back().text == "b" && g_draws.back().x == 100 + kLetter + 2 * kA && read() == 1 &&
              InkOf(kLight).x1 == 100 + kLetter + 2 * kA + 5,
          "names: both kinds: each where the one before it ends");
    Check(name_text::Width("a" + kGuo, mixed, own) + name_text::Width(kZhong + "b", mixed, own) == wide(mixed),
          "names: two parts are as wide as both together");
    const font_text::Look *look = font_text::LookOf(2);
    drawn(kGuo, kGuo);
    Check(look && InkOf().x0 == 100 && InkOf(kLight).x1 > 100 && InkOf(kDark).x1 > 100 && InkOf() == (Ink{100, 21, 114, 35}),
          "names: in the colors and on the line of the game's font");
    Check(wide(kGuo + unused) == 2 * kB && read() == 2, "names: a font that lacks one: the next that has all, for the whole name");
    Check(name_text::Width(kGuo, kGuo + unused, own) == kB && name_text::Width(kGuo, kGuo, own) == kA,
          "names: a part of a name in the font of the whole");
    Check(wide(kZhong + unused) == 2 * kA, "names: no font has all, as many missing: the first");
    Check(wide(kZhong + unused + unused + Utf8(kHan[2])) == 3 * kB + kA && read() == 2,
          "names: ... the one with the fewest missing, a box for the letter it lacks");
    font_text::Use(Fonts());
    const cjk::Face *side = cjk::FontOf(cjk::Level::Side);
    name_text::SetFolders({second}, nullptr);
    Check(wide(kGuo) == 12 && wide(unused) == kB && cjk::FontOf(cjk::Level::Side) == side,
          "names: the language in use first (12 px where it has no 14 px font), else another one, and that stays in use");
    font_text::Use(nullptr);
    Check(wide(kGuo) == kB, "names: chosen anew when the language changes");
    Check(!cjk::FontOf(cjk::Level::Side) && ForGame(kGuo.c_str()).Get() == std::string("?"),
          "names: other texts are drawn as before");

    name_text::SetFolders({name_text::Folder{at + "n1\\.\\", {"f.ttf", "", "f.ttf", "f.ttf"}}}, nullptr);
    Check(wide(kGuo) == 12, "names: a language without a 14 px font: its 12 px one, as while it is in use");
    name_text::SetFolders({none}, nullptr);
    const int before = CountInLog("n3\\");
    Check(wide(kGuo) == kA && wide(kZhong) == kA && CountInLog("n3\\") == before + 1, "names: a font that is not there: tried once");
    name_text::SetFolders({}, nullptr);
    const std::string boxes = kGuo + "a" + Utf8(0x1f3db);
    Check(drawn(boxes, boxes) == 2 * kA + kLetter && wide(boxes) == 2 * kA + kLetter && g_draws.size() == 1 &&
              g_draws.back().text == "a",
          "names: no font at all: one box a letter, the game's letters between them");
    drawn(kGuo, kGuo);
    const Ink box = InkOf(kLight);
    bool frame = box.x1 - box.x0 == 12 && box.y1 - box.y0 == 13;
    for (int y = box.y0; y < box.y1; ++y) {
        for (int x = box.x0; x < box.x1; ++x) {
            const bool edge = y == box.y0 || y == box.y1 - 1 || x == box.x0 || x == box.x1 - 1;
            frame = frame && (g_picture[y][x] == kLight) == edge;
        }
    }
    Check(frame, "names: ... a frame, empty inside");

    // Signs the game's fonts have no picture for: the game's as ever in a name of its own letters, else a letter as the
    // others are.
    unsigned char letters[224];
    std::fill_n(letters, 224, static_cast<unsigned char>(1));
    letters['[' - 0x20] = letters[0] = letters[0xA0 - 0x20] = 0;
    name_text::SetFolders({first, second}, letters);
    Check(drawn("[1] a", "[1] a") == 5 * kLetter && g_draws.size() == 1 && g_draws[0].text == "[1] a",
          "names: a sign without a picture among the game's letters: the game's functions as ever");
    constexpr int kSign = 7; // '[' in that font
    const std::string signs = "[1]" + Utf8(0xa0) + kGuo;
    Check(drawn(signs, signs) == 3 * kLetter + kSign + kA && g_draws.size() == 1 && g_draws[0].text == "1] " &&
              g_draws[0].x == 100 + kSign && wide(signs) == 3 * kLetter + kSign + kA,
          "names: ... among others: in the language's font, and what follows is after it");
    Check(name_text::Width("[1", signs, own) == kSign + kLetter, "names: ... also in a part with only the game's letters");
    name_text::SetFolders({}, nullptr);

    g_format = 1;
    Check(drawn(boxes, boxes) == 3 * kLetter && g_draws.size() == 3 && g_draws[0].text == "?" && wide(boxes) == 3 * kLetter,
          "names: a picture of another kind: '?', as wide as measured");
    g_format = 2;
    font_text::AttachForTest(&game);
    g_faultAt = 'A';
    drawn(boxes, boxes);
    g_faultAt = 0;
    Check(g_draws.back().text == "?" && wide(boxes) == 3 * kLetter && !font_text::CanDrawIn(), "names: an error: '?' from then on");
    font_text::AttachForTest(&game);
    static const core::site::Site badDraw = SiteOf("draw", reinterpret_cast<void *>(&GameDraw), true);
    static const font_text::Game bad = GameOf(badDraw, width);
    font_text::Offer(bad);
    Check(!font_text::CanDrawIn() && drawn(boxes, boxes) == 3 * kLetter, "names: a game whose functions do not match: '?'");

    // Which folders: those with fonts, Windows' display language first.
    font_text::AttachForTest(&game);
    const std::string base = at, languages = at + "languages\\";
    CreateDirectoryA(languages.c_str(), nullptr);
    const std::string head = "[pack]\nformat = 1\nname = X\nname_en = X\n[fonts]\nsmall = f.ttf\nnormal = f.ttf\ntext = f.ttf\nlarge = f.ttf\n";
    for (const char *folder : {"aa", "ko"}) {
        CreateDirectoryA((languages + folder).c_str(), nullptr);
        CopyFileA((at + (folder[0] == 'k' ? "n2\\f.ttf" : "a.ttf")).c_str(), (languages + folder + "\\f.ttf").c_str(), FALSE);
        Put(languages + folder + "\\pack.ini", head);
        Put(languages + folder + "\\common.txt", "test.keep - = X\n");
    }
    const GameFiles files("test", nullptr, 0, 0, true);
    Prepare(files, base, "english", "xx", nullptr, false);
    const int byName = wide(kGuo);
    Prepare(files, base, "english", "ko-KR", nullptr, false);
    Check(byName == kA && wide(kGuo) == kB, "names: the languages by their folders' names, Windows' language before them");
    name_text::SetFolders({}, nullptr);
    for (const char *folder : {"aa", "ko"}) {
        for (const char *n : {"\\f.ttf", "\\pack.ini", "\\common.txt"}) {
            DeleteFileA((languages + folder + n).c_str());
        }
        RemoveDirectoryA((languages + folder).c_str());
    }
    RemoveDirectoryA(languages.c_str());
    for (const char *folder : {"n1\\", "n2\\"}) {
        DeleteFileA((at + folder + "f.ttf").c_str());
        RemoveDirectoryA((at + folder).c_str());
    }
    font_text::AttachForTest(nullptr);
}

// ---- Lines and cutting.

bool GoodUtf8(const std::string &s)
{
    for (size_t at = 0; at < s.size();) {
        const cjk::Decoded d = cjk::Decode(s, at);
        if (d.character == cjk::kBadByte || d.character == cjk::kCutOff) {
            return false;
        }
        at += static_cast<size_t>(d.bytes);
    }
    return true;
}

void TestLines()
{
    namespace fit = core::options::fit;
    const std::string g = kGuo, mark = Utf8(cjk::kOwnFontMark);
    const auto lines = [](const std::string &t, int width) { return fit::Lines(t, width, &Wide); };
    using V = std::vector<std::string>;
    Check(lines(g + g + g + g + g, 24) == (V{g + g, g + g, g}), "lines: after any Chinese character");
    Check(lines(g + g + kStop + g, 24) == (V{g, g + kStop, g}), "lines: a full stop does not start one");
    Check(lines(g + "Zoom" + g, 36) == (V{g + "Zoom", g}) && lines(g + "Zoom" + g, 30) == (V{g, "Zoom" + mark, g}),
          "lines: not inside a word");
    Check(lines(g + " Zoom out", 36) == (V{g, "Zoom" + mark, "out" + mark}), "lines: no blanks at their ends");
    Check(lines(g + "ab " + g, 24) == (V{g + "ab", g}), "lines: the blank after a full line does not count");
    Check(lines("  " + g + "  \n " + g, 100) == (V{g, g}), "lines: blanks before and after a line end");
    Check(lines(g + "\n\n" + g + g, 100) == (V{g, g + g}), "lines: a line end; an empty line is left out");
    Check(lines(g + g, 3) == (V{g, g}) && lines("Zoom" + g, 12) == (V{"Zo" + mark, "om" + mark, g}), "lines: narrower than a character or a word");
    Check(lines("", 10).empty() && lines("\n", 10).empty(), "lines: nothing");
    // The game's own letters half as wide: a line of letters only is still as wide as in the language's font.
    const auto narrower = [](const std::string &t) { return fit::NeedsFont(t) ? Wide(t) : Wide(t) / 2; };
    Check(fit::Lines("Zoom out" + g, 30, narrower) == (V{"Zoom" + mark, "out" + g}),
          "lines: measured in the font they are drawn in");
    bool whole = true;
    const std::string all = "50% " + g + g + kStop + " " + g + "x" + g + " end." + g + g;
    for (int width = 1; width < 140; ++width) {
        std::string joined;
        for (const std::string &l : lines(all, width)) {
            whole = whole && (Wide(l) <= width || cjk::Decode(l, 0).bytes + (l.ends_with(mark) ? 3 : 0) == static_cast<int>(l.size())) && GoodUtf8(l);
            joined += l;
            whole = whole && fit::NeedsFont(l);
        }
        for (size_t at; (at = joined.find(mark)) != std::string::npos;) {
            joined.erase(at, mark.size());
        }
        std::string blanks = all;
        std::erase(blanks, ' ');
        std::erase(joined, ' ');
        whole = whole && joined == blanks;
    }
    Check(whole, "lines: at every width: nothing lost, none too wide, no character split");

    Check(GameBytes("Zoom" + mark) == "Zoom", "lines: the mark is nothing for the game");

    const std::string dots = Utf8(0x2026);
    const auto cut = [](const std::string &t, int width) {
        return fit::Cut(t.c_str(), width, [](const std::string &s) { return Wide(s); });
    };
    Check(cut(g + g + g, 36) == g + g + g && cut(g + g + g + g, 36) == g + g + dots, "cut: one sign for the dots");
    Check(cut("Zoom out", 30) == "Zo...", "cut: three dots for the others");
    Check(CountInLog("too wide for its place") == 0, "cut: in English nothing is logged");
    UseChinese();
    cut(g + g + g + g, 36);
    cut(g + g + g + g, 36);
    cut(g + g, 36);
    Check(CountInLog("too wide for its place (36 pixels), cut") == 1, "cut: in a language each text is logged once");
    for (int i = 0; i < 200; ++i) {
        cut(g + g + g + std::to_string(i), 24);
    }
    Check(CountInLog("too wide for its place") == 100 && CountInLog("the last one logged") == 1, "cut: ... at most 100");
    UseEnglish();
}

} // namespace

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0); // what was checked is there after a crash as well
    core_log_close();
    std::remove("test_font_text.log");
    core_log_open(GetModuleHandleW(nullptr), "test_font_text.log");
    core::diag::InstallExceptionLog();
    CreateDirectoryA("test_font_text_tmp", nullptr);
    Bytes f = MakeFile(MakeGlyphs());
    FixSums(&f);
    WriteFont("test_font_text_tmp\\a.ttf", f);
    if (!Fonts()) {
        std::printf("the fonts could not be loaded\n");
        return 1;
    }
    TestAttach();
    TestDraw();
    TestCodes();
    TestNotDrawn();
    TestParagraphs();
    TestMessages();
    TestPack();
    TestNames();
    TestLines();
    TestCuts();
    DeleteFileA("test_font_text_tmp\\a.ttf");
    RemoveDirectoryA("test_font_text_tmp");
    core_hook_remove_all();
    std::printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
