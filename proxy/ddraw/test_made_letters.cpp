// Offline test of core/lang/made_letters (no game files): letters put together from a small font (letters_font.h), one for
// each kind of font, and what happens when an image is missing or is something else.
//
// With the player's own files: test_made_letters --make <pack.sg3> <fonts> <out> writes what is made for every font in
// <fonts> (a line each: font <group> light|dark|edged <short capitals> <character>=<number> ...), to be compared with the
// same rules written another way; the output has the game's pixels in it and is not kept.
#include "core/assets/sg3.h"
#include "core/lang/made_letters.h"
#include "letters_font.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

// The engine's log, left out.
extern "C" void core_log(const char *, ...) {}

namespace {

using core::lang::made_letters::Kind;
using core::lang::made_letters::kNone;
using core::lang::made_letters::Made;
using core::lang::made_letters::Own;
using core::lang::made_letters::Picture;
using core::lang::made_letters::Stroke;

int g_bad = 0;
void Check(bool ok, const char *what)
{
    if (!ok) {
        ++g_bad;
        std::printf("FAIL %s\n", what);
    }
}

int MakeAll(const wchar_t *pack, const wchar_t *given, const wchar_t *out)
{
    core::assets::Sg3Pack pak;
    std::ifstream in(given);
    std::FILE *file = _wfopen(out, L"w");
    if (!pak.Open(pack) || !in || !file) {
        std::printf("cannot read or write the files\n");
        return 1;
    }
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string word, stroke;
        int group = 0, shortCapitals = 0;
        words >> word >> group >> stroke >> shortCapitals;
        std::map<int, Picture> have;
        while (words >> word) {
            int c = 0, n = 0, w = 0, h = 0;
            std::vector<WORD> pixels;
            const int index = std::sscanf(word.c_str(), "%d=%d", &c, &n) == 2 ? pak.GroupFirst(group) + n - 1 : -1;
            if (pak.Size(index, &w, &h) && pak.Decode565(index, kNone, &pixels)) {
                Picture p(w, h);
                p.pixels.assign(pixels.begin(), pixels.end());
                have[c] = p;
            }
        }
        const Kind kind(stroke == "edged" ? Stroke::Edged : stroke == "dark" ? Stroke::Dark : Stroke::Light, shortCapitals != 0);
        const Own own = [&have](unsigned char c) -> const Picture * {
            const auto at = have.find(c);
            return at == have.end() ? nullptr : &at->second;
        };
        for (int c = 0x80; c < 0x100; ++c) {
            Made made;
            int up = 0;
            if (have.count(c)) {
                if (core::lang::made_letters::OwnUp(static_cast<unsigned char>(c), kind, own, &up)) {
                    std::fprintf(file, "%d %d %d 0 0\n", group, c, up);
                }
            }
            else if (core::lang::made_letters::Make(static_cast<unsigned char>(c), kind, own, &made)) {
                std::fprintf(file, "%d %d %d %d %d ", group, c, made.up, made.picture.width, made.picture.height);
                for (const uint16_t v : made.picture.pixels) {
                    std::fprintf(file, "%04x", v);
                }
                std::fprintf(file, "\n");
            }
        }
    }
    std::fclose(file);
    return 0;
}

Own From(const letters_font::Font &font, int without = -1)
{
    return [&font, without](unsigned char c) -> const Picture * {
        const auto at = font.find(c);
        return at == font.end() || c == without ? nullptr : &at->second;
    };
}

// Whether every pixel of p is in `in`, moved by x and y.
bool Holds(const Picture &in, const Picture &p, int x, int y, uint16_t only = kNone)
{
    for (int j = 0; j < p.height; ++j) {
        for (int i = 0; i < p.width; ++i) {
            const uint16_t c = p.At(i, j);
            if (c != kNone && (only == kNone || c == only) && (!in.Inside(i + x, j + y) || in.At(i + x, j + y) != c)) {
                return false;
            }
        }
    }
    return true;
}

bool HoldsSomewhere(const Picture &in, const Picture &p, int y, uint16_t only)
{
    for (int x = -4; x < in.width; ++x) {
        if (Holds(in, p, x, y, only)) {
            return true;
        }
    }
    return false;
}

// The accents of a and b, all above the letters' `rows` rows, the letters on the same place: the same pixels of the letter's
// color, a's moved by dx and dy.
bool Alike(const Picture &a, const Picture &b, int rows, uint16_t color, int dx, int dy)
{
    const auto at = [color, rows](const Picture &p, int x, int above) {
        const int y = p.height - rows - 1 - above;
        return above >= 0 && p.Inside(x, y) && p.At(x, y) == color;
    };
    for (int y = -1; y <= std::max(a.height, b.height); ++y) {
        for (int x = -1; x <= std::max(a.width, b.width); ++x) {
            if (at(a, x - dx, y - dy) != at(b, x, y)) {
                return false;
            }
        }
    }
    return true;
}

constexpr int kKnown = 11 + 4 + 5 + 4 + 6 + 6; // accents, carons, C-cedilla and the Icelandic ones, and three rows of signs

void Letters(Stroke stroke, uint16_t color, uint32_t expected, const char *name)
{
    using namespace core::lang::made_letters;
    std::printf("%s\n", name);
    const letters_font::Font font = letters_font::Make(stroke);
    const Kind kind(stroke, false);
    const Own own = From(font);
    std::map<int, Made> all;
    int known = 0;
    for (int c = 0; c < 0x100; ++c) {
        const unsigned char ch = static_cast<unsigned char>(c);
        known += Known(ch) ? 1 : 0;
        Made m;
        if (Make(ch, kind, own, &m)) {
            all[c] = m;
        }
    }
    Check(known == kKnown && static_cast<int>(all.size()) == kKnown, "every one of them is made, and nothing else");
    const auto plainIn = [&](int c, char plain) {
        const Made &m = all[c];
        return m.picture.height == font.at(plain).height + m.up && HoldsSomewhere(m.picture, font.at(plain), m.up, color);
    };
    Check(plainIn(0xcb, 'E') && plainIn(0xc8, 'E') && plainIn(0xcf, 'I') && plainIn(0xc3, 'A') && plainIn(0xd5, 'O') &&
              plainIn(0xdd, 'Y') && plainIn(0x9f, 'Y') && plainIn(0x8a, 'S') && plainIn(0x8e, 'Z') && all[0xcb].up > 0,
          "capitals with an accent: the plain letter under it, `up` rows down");
    Check(plainIn(0xe3, 'a') && plainIn(0xf5, 'o') && plainIn(0xfd, 'y') && plainIn(0xff, 'y') && plainIn(0x9a, 's') &&
              plainIn(0x9e, 'z'),
          "small letters with an accent: the same");
    const letters_font::Font drawn = letters_font::Make(stroke, true);
    const auto accentAs = [&](int c, int side, int up) { // at most so many columns to a side and rows up from the font's own way
        const int rows = c >= 0xe0 || c == 0x9a || c == 0x9e ? 7 + (stroke == Stroke::Edged) : 10 + (stroke == Stroke::Edged);
        for (int dx = -side; dx <= side; ++dx) {
            for (int dy = 0; dy <= up; ++dy) {
                if (Alike(all[c].picture, drawn.at(c), rows, color, dx, dy)) {
                    return true;
                }
            }
        }
        return false;
    };
    for (const int c : {0xe3, 0xf5, 0xff, 0xc3, 0xd5, 0xcb}) {
        Check(accentAs(c, 0, 0), "an accent as high and as far to the side as the font's own");
    }
    for (const int c : {0xfd, 0xdd, 0x9f}) {
        Check(accentAs(c, 1, 0), "... not more than a column to a side");
    }
    for (const int c : {0x9a, 0x9e, 0x8a, 0x8e}) {
        Check(accentAs(c, 1, 1), "a caron is the circumflex upside down, a row lower at most");
    }
    Check(HoldsSomewhere(all[0xc7].picture, font.at('C'), 0, color) && all[0xc7].up == 0 && all[0xc7].picture.height > font.at('C').height, "C-cedilla: C, longer below");
    int lowest = 0;
    for (int y = 0; y < all[0xc7].picture.height; ++y) {
        for (int x = 0; x < all[0xc7].picture.width; ++x) {
            lowest = all[0xc7].picture.At(x, y) == color ? y : lowest;
        }
    }
    Check(lowest == 8 + 3 + (stroke == Stroke::Edged), "... its hook as many rows below the stroke as c-cedilla's: three");
    const auto same = [&](int a, int b) { return all[a].picture.pixels == all[b].picture.pixels; };
    Check(!same(0xcb, 0xc8) && !same(0x91, 0x92) && !same(0x93, 0x94) && !same(0xab, 0xbb) && !same(0x8b, 0x9b) && !same(0x82, 0x92) &&
              !same(0xfd, 0xff) && !same(0xaa, 0xba),
          "no two of a pair are the same picture");
    Check(all[0x97].picture.width > all[0x96].picture.width && all[0x96].picture.width > font.at('-').width,
          "the dashes: a hyphen, a longer and the longest");
    // Every pixel of them all, also for a font whose capitals are short: as it was when the letters were looked at.
    uint32_t sum = 2166136261u;
    const auto add = [&sum](int v) { sum = (sum ^ static_cast<uint32_t>(v)) * 16777619u; };
    for (const bool shortCapitals : {false, true}) {
        for (const auto &m : all) {
            Made made;
            Make(static_cast<unsigned char>(m.first), Kind(stroke, shortCapitals), own, &made);
            add(m.first);
            add(made.up);
            add(made.picture.width);
            add(made.picture.height);
            for (const uint16_t pixel : made.picture.pixels) {
                add(pixel);
            }
        }
    }
    if (sum != expected) {
        std::printf("  now 0x%08lx\n", static_cast<unsigned long>(sum));
        Check(false, "not the same pictures as before: look at them, then change the number");
    }
    // The font's own: how far the letter in them is from the plain one's place.
    int up = 99;
    Check(OwnUp(0xe7, kind, own, &up) && up == -3, "c-cedilla's image starts on its own first row: three down");
    Check(OwnUp(0xf8, kind, own, &up) && OwnUp(0xd8, kind, own, &up) && up == 0 && OwnUp(0xdf, kind, own, &up) && up == 1 &&
              !OwnUp('a', kind, own, &up) && !OwnUp(0xe9, kind, own, &up),
          "o and O with stroke, sharp s; no other letter");
    // Without one of the images: what needs it is not made, the rest is the same.
    bool rest = true;
    int fewer = 0;
    for (const auto &image : font) {
        const Own less = From(font, image.first);
        for (const auto &m : all) {
            Made again;
            if (Make(static_cast<unsigned char>(m.first), kind, less, &again)) {
                rest = rest && again.picture.width > 0 && again.picture.height > 0;
            }
            else {
                ++fewer;
            }
        }
    }
    Check(rest && fewer > kKnown, "an image missing: some are not made");
    Made none;
    Check(!Make(0xc7, kind, [](unsigned char) -> const Picture * { return nullptr; }, &none), "no images at all: none is made");
    Check(!OwnUp(0xe7, kind, From(font, 'c'), &up) && !OwnUp(0xdf, kind, From(font, 'b'), &up), "... nor is one of the font's own moved");
}

// Pictures of anything: no crash, and what comes out is a picture.
void Anything()
{
    using namespace core::lang::made_letters;
    std::mt19937 random(1);
    bool sane = true;
    for (int round = 0; round < 300; ++round) {
        letters_font::Font font;
        for (int c = 0x21; c < 0x100; ++c) {
            Picture p(static_cast<int>(random() % 14), static_cast<int>(random() % 16));
            const unsigned full = random() % 5;
            for (uint16_t &pixel : p.pixels) {
                pixel = random() % 4 < full ? static_cast<uint16_t>(random()) : kNone;
            }
            font[c] = p;
        }
        const Kind kind(static_cast<Stroke>(round % 3), round % 2 != 0);
        const Own own = From(font);
        for (int c = 0; c < 0x100; ++c) {
            Made m;
            int up = 0;
            if (Make(static_cast<unsigned char>(c), kind, own, &m)) {
                sane = sane && m.picture.width > 0 && m.picture.width < 200 && m.picture.height > 0 && m.picture.height < 200 &&
                       m.picture.pixels.size() == static_cast<size_t>(m.picture.width) * static_cast<size_t>(m.picture.height);
            }
            OwnUp(static_cast<unsigned char>(c), kind, own, &up);
        }
    }
    Check(sane, "images of anything at all: pictures of a sensible size");
}

} // namespace

int wmain(int argc, wchar_t **argv)
{
    if (argc == 5 && std::wcscmp(argv[1], L"--make") == 0) {
        return MakeAll(argv[2], argv[3], argv[4]);
    }
    Letters(Stroke::Light, 0xffff, 0x68af9a35u, "light letters with a shadow");
    Letters(Stroke::Dark, 0x0010, 0x5c33f525u, "dark letters with a light shadow");
    Letters(Stroke::Edged, 0xffff, 0xa8bc69e9u, "light letters with an edge");
    Anything();
    std::printf(g_bad ? "%d checks failed\n" : "all checks passed\n", g_bad);
    return g_bad ? 1 : 0;
}
