// Offline test of core/lang/cjk (no DLL, no game files, no font files): a language's own font. The font is one made
// here in memory (rectangles for letters), so every pixel is known; damaged ones are made from it.
//
// With arguments it works on real font files instead, for the checks and pictures that need them:
//   test_cjk glyphs <font> <level 0..3> <file with code points in hex>    every picture as text
//   test_cjk lines <font> <level> <room> <UTF-8 file, a text per line>    widths and line breaks
//   test_cjk every <font> <level>                                       every character it has: none refused
//   test_cjk damage <font> <level> <seed> <rounds>                        bytes changed at random, checksums put right
//   test_cjk sheet <out.bmp> <folder/> <side> <normal> <text> <title>    a picture of sample lines
//   test_cjk time <folder/> <side> <normal> <text> <title>             how long a page takes
#include "core/lang/cjk/draw.h"
#include "core/lang/cjk/face.h"
#include "core/lang/cjk/font_file.h"
#include "core/lang/cjk/font_set.h"
#include "core/lang/cjk/text.h"
#include "core/lang/cjk/utf8.h"

#include "core/diag/guard.h"
#include "core/log.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace {

using namespace core::lang::cjk;
using Bytes = std::vector<unsigned char>;

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-90s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

std::string S(const char8_t *s)
{
    return reinterpret_cast<const char *>(s);
}

std::string Utf8(char32_t c)
{
    std::string s;
    if (c < 0x80) {
        s += static_cast<char>(c);
    }
    else if (c < 0x800) {
        s += static_cast<char>(0xC0 | c >> 6);
        s += static_cast<char>(0x80 | (c & 63));
    }
    else if (c < 0x10000) {
        s += static_cast<char>(0xE0 | c >> 12);
        s += static_cast<char>(0x80 | (c >> 6 & 63));
        s += static_cast<char>(0x80 | (c & 63));
    }
    else {
        s += static_cast<char>(0xF0 | c >> 18);
        s += static_cast<char>(0x80 | (c >> 12 & 63));
        s += static_cast<char>(0x80 | (c >> 6 & 63));
        s += static_cast<char>(0x80 | (c & 63));
    }
    return s;
}

// ---- A font made here. 100 units are a pixel at 12 px. ----

void Put16(Bytes *b, unsigned v)
{
    b->push_back(static_cast<unsigned char>(v >> 8));
    b->push_back(static_cast<unsigned char>(v));
}
void Put32(Bytes *b, uint32_t v)
{
    Put16(b, v >> 16);
    Put16(b, v & 0xFFFF);
}
void Set16(Bytes *b, size_t at, unsigned v)
{
    (*b)[at] = static_cast<unsigned char>(v >> 8);
    (*b)[at + 1] = static_cast<unsigned char>(v);
}
void Set32(Bytes *b, size_t at, uint32_t v)
{
    Set16(b, at, v >> 16);
    Set16(b, at + 2, v & 0xFFFF);
}
uint32_t Get32(const Bytes &b, size_t at)
{
    return static_cast<uint32_t>(b[at]) << 24 | b[at + 1] << 16 | b[at + 2] << 8 | b[at + 3];
}

uint32_t Sum(const Bytes &b, size_t at, size_t size, bool head)
{
    uint32_t sum = 0;
    for (size_t k = 0; k < size; ++k) {
        if (!(head && k >= 8 && k < 12)) {
            sum += static_cast<uint32_t>(b[at + k]) << (24 - 8 * (k % 4));
        }
    }
    return sum;
}

// A rectangle, in font units, y up; more points than needed when extra is not 0.
Bytes Box(int x0, int y0, int x1, int y1)
{
    Bytes g;
    Put16(&g, 1);
    for (int v : {x0, y0, x1, y1}) {
        Put16(&g, static_cast<uint16_t>(v));
    }
    Put16(&g, 3); // the last point
    Put16(&g, 0); // no instructions
    for (int i = 0; i < 4; ++i) {
        g.push_back(1); // on the curve, both coordinates in two bytes
    }
    for (int v : {x0, 0, x1 - x0, 0}) {
        Put16(&g, static_cast<uint16_t>(v));
    }
    for (int v : {y0, y1 - y0, 0, y0 - y1}) {
        Put16(&g, static_cast<uint16_t>(v));
    }
    while (g.size() % 4) {
        g.push_back(0);
    }
    return g;
}

// A glyph made of others (at their own places).
Bytes Parts(const std::vector<int> &children, unsigned flags = 2)
{
    Bytes g;
    Put16(&g, 0xFFFF);
    Put32(&g, 0);
    Put32(&g, 1100 << 16 | 1000);
    for (size_t i = 0; i < children.size(); ++i) {
        Put16(&g, flags | (i + 1 < children.size() ? 0x20 : 0));
        Put16(&g, children[i]);
        g.push_back(0);
        g.push_back(0);
    }
    while (g.size() % 4) {
        g.push_back(0);
    }
    return g;
}

struct Made {
    std::vector<Bytes> glyphs;
    std::vector<int> advances;
    std::map<char32_t, int> map;
    int Add(Bytes g, int advance, char32_t c = 0)
    {
        glyphs.push_back(std::move(g));
        advances.push_back(advance);
        const int n = static_cast<int>(glyphs.size()) - 1;
        if (c) {
            map[c] = n;
        }
        return n;
    }
};

constexpr char32_t kHan[] = {0x570b, 0x4e2d, 0x4e8b, 0x5bb6, 0x6d77, 0x5e02, 0x795e, 0x5efa, 0x606f, 0x9078, 0x6613,
                             0x66f8, 0x3042, 0x30a2};
constexpr char32_t kSigns[] = {0xff0c, 0x3002, 0x3001, 0xff01, 0xff1f, 0xff1a, 0xff1b, 0xff09, 0x300d, 0x2026,
                               0xff08, 0x300c, 0x201c, 0x201d};
constexpr char32_t kLow = 0x4e00;       // a low, wide character ("one")
constexpr char32_t kPartsOf = 0x4e8c;   // made of two others
constexpr char32_t kSelf = 0x4e09;      // made of itself
constexpr char32_t kUnused = 0x9f98;    // not in the font
constexpr char32_t kHigh = 0x20001;     // beyond U+FFFF

Made MakeGlyphs()
{
    Made m;
    m.Add(Bytes{}, 1200); // glyph 0
    for (const char32_t c : kHan) {
        m.Add(Box(0, -100, 1100, 1000), 1200, c); // rows -10..1, 11 px wide
    }
    for (const char32_t c : kSigns) {
        m.Add(Box(400, 0, 600, 200), 1200, c);
    }
    m.Add(Box(0, 400, 1100, 500), 1200, kLow);
    const int left = m.Add(Box(0, 0, 200, 1000), 1200), right = m.Add(Box(800, 0, 1000, 1000), 1200);
    m.Add(Parts({left, right}), 1200, kPartsOf);
    m.Add(Parts({static_cast<int>(m.glyphs.size())}), 1200, kSelf);
    m.Add(Box(0, -100, 1100, 1000), 1200, kHigh);
    m.Add(Bytes{}, 600, ' ');
    for (char32_t c = '!'; c <= '~'; ++c) {
        m.Add(Box(0, 0, 500, 800), 600, c);
    }
    return m;
}

// The file. map12: the character map of format 12, else format 4 (without what is beyond U+FFFF).
Bytes MakeFile(const Made &m, bool map12 = true, std::map<std::string, Bytes> replace = {})
{
    std::map<std::string, Bytes> t;
    Bytes &glyf = t["glyf"], &loca = t["loca"], &hmtx = t["hmtx"];
    for (size_t i = 0; i < m.glyphs.size(); ++i) {
        Put32(&loca, static_cast<uint32_t>(glyf.size()));
        glyf.insert(glyf.end(), m.glyphs[i].begin(), m.glyphs[i].end());
        Put16(&hmtx, m.advances[i]);
        Put16(&hmtx, 0);
    }
    Put32(&loca, static_cast<uint32_t>(glyf.size()));
    Bytes &head = t["head"];
    head.resize(54);
    Set32(&head, 0, 0x00010000);
    Set32(&head, 12, 0x5F0F3CF5);
    Set16(&head, 18, 1200);
    Set16(&head, 50, 1); // loca in four bytes
    Bytes &hhea = t["hhea"];
    hhea.resize(36);
    Set32(&hhea, 0, 0x00010000);
    Set16(&hhea, 4, 1000);
    Set16(&hhea, 6, static_cast<uint16_t>(-200));
    Set16(&hhea, 34, static_cast<unsigned>(m.glyphs.size()));
    Bytes &maxp = t["maxp"];
    Put32(&maxp, 0x00010000);
    Put16(&maxp, static_cast<unsigned>(m.glyphs.size()));
    Bytes &cmap = t["cmap"];
    Put16(&cmap, 0);
    Put16(&cmap, 1);
    Put16(&cmap, 3);
    Put16(&cmap, map12 ? 10 : 1);
    Put32(&cmap, 12);
    if (map12) {
        Put16(&cmap, 12);
        Put16(&cmap, 0);
        Put32(&cmap, static_cast<uint32_t>(16 + 12 * m.map.size()));
        Put32(&cmap, 0);
        Put32(&cmap, static_cast<uint32_t>(m.map.size()));
        for (const auto &[c, g] : m.map) {
            Put32(&cmap, c);
            Put32(&cmap, c);
            Put32(&cmap, g);
        }
    }
    else {
        std::vector<std::pair<unsigned, int>> v;
        for (const auto &[c, g] : m.map) {
            if (c < 0xFFFF) {
                v.push_back({c, g});
            }
        }
        const unsigned segments = static_cast<unsigned>(v.size()) + 1;
        Put16(&cmap, 4);
        Put16(&cmap, 16 + 8 * segments);
        Put16(&cmap, 0);
        Put16(&cmap, 2 * segments);
        for (int i = 0; i < 3; ++i) {
            Put16(&cmap, 0); // the search helpers, not used here
        }
        for (const auto &[c, g] : v) {
            Put16(&cmap, c);
        }
        Put16(&cmap, 0xFFFF);
        Put16(&cmap, 0);
        for (const auto &[c, g] : v) {
            Put16(&cmap, c);
        }
        Put16(&cmap, 0xFFFF);
        for (const auto &[c, g] : v) {
            Put16(&cmap, (g - static_cast<int>(c)) & 0xFFFF);
        }
        Put16(&cmap, 1);
        for (unsigned i = 0; i < segments; ++i) {
            Put16(&cmap, 0);
        }
    }
    for (auto &[name, bytes] : replace) {
        t[name] = bytes;
    }
    Bytes f;
    Put32(&f, 0x00010000);
    Put16(&f, static_cast<unsigned>(t.size()));
    for (int i = 0; i < 3; ++i) {
        Put16(&f, 0);
    }
    size_t at = 12 + 16 * t.size();
    for (const auto &[name, bytes] : t) {
        f.insert(f.end(), name.begin(), name.end());
        Put32(&f, 0);
        Put32(&f, static_cast<uint32_t>(at));
        Put32(&f, static_cast<uint32_t>(bytes.size()));
        at += (bytes.size() + 3) / 4 * 4;
    }
    for (const auto &[name, bytes] : t) {
        f.insert(f.end(), bytes.begin(), bytes.end());
        f.resize((f.size() + 3) / 4 * 4);
    }
    return f;
}

// Puts every table's checksum right (tables that lie in the file).
void FixSums(Bytes *f)
{
    const unsigned count = (*f)[4] << 8 | (*f)[5];
    for (unsigned i = 0; i < count && 28 + 16 * i <= f->size(); ++i) {
        const size_t entry = 12 + 16 * i;
        const uint32_t at = Get32(*f, entry + 8), size = Get32(*f, entry + 12);
        if (at <= f->size() && size <= f->size() - at) {
            Set32(f, entry + 4, Sum(*f, at, size, std::memcmp(f->data() + entry, "head", 4) == 0));
        }
    }
}

size_t EntryOf(const Bytes &f, const char *tag)
{
    for (size_t e = 12;; e += 16) {
        if (std::memcmp(f.data() + e, tag, 4) == 0) {
            return e;
        }
    }
}

std::shared_ptr<const FontFile> Load(const Bytes &f, std::string *why = nullptr, bool sums = true)
{
    std::string own;
    return FontFile::FromMemory(f.data(), f.size(), why ? why : &own, sums);
}

std::unique_ptr<Face> MakeFace(int px = 12, bool bold = false, size_t cache = Face::kCacheBytes)
{
    Bytes f = MakeFile(MakeGlyphs());
    FixSums(&f);
    std::string why;
    auto face = Face::Make(Load(f), Look{px, false, bold}, &why, cache);
    if (!face) {
        std::printf("no face: %s\n", why.c_str());
        std::exit(1);
    }
    return face;
}

int CountInLog(const char *what)
{
    int n = 0;
    if (std::FILE *f = std::fopen("test_cjk.log", "rb")) {
        char line[2048];
        while (std::fgets(line, sizeof(line), f)) {
            n += std::strstr(line, what) != nullptr;
        }
        std::fclose(f);
    }
    return n;
}

// ---- The tests ----

void TestUtf8()
{
    std::string all;
    bool right = true;
    for (const char32_t c : {0x41u, 0x7Fu, 0x80u, 0x7FFu, 0x800u, 0x4E2Du, 0xD7FFu, 0xE000u, 0xFFFFu, 0x10000u,
                             0x10FFFFu}) {
        const std::string s = Utf8(c);
        const Decoded d = Decode(s, 0);
        right = right && d.character == c && d.bytes == static_cast<int>(s.size());
        for (size_t n = 1; n < s.size(); ++n) {
            const Decoded cut = Decode(std::string_view(s).substr(0, n), 0);
            right = right && cut.character == kCutOff && cut.bytes == static_cast<int>(n);
        }
        all += s;
    }
    Check(right, "utf8: characters of 1 to 4 bytes, and each one cut off");
    bool bad = true;
    for (const char *s : {"\x80", "\xBF", "\xC0\x80", "\xC1\xBF", "\xE0\x9F\xBF", "\xED\xA0\x80", "\xF0\x8F\xBF\xBF",
                          "\xF4\x90\x80\x80", "\xF5\x80\x80\x80", "\xFF", "\xE4\xB8" "A", "\xC3("}) {
        const Decoded d = Decode(s, 0);
        bad = bad && d.character == kBadByte && d.bytes == 1;
    }
    Check(bad, "utf8: too long forms, surrogates, above U+10FFFF, lone bytes: one bad byte each");
    const std::string han = S(u8"\u4e2d\u570b");
    Check(Classify("") == Kind::Plain && Classify("Zeus 100%") == Kind::Plain, "classify: ASCII");
    Check(Classify(S(u8"\u00e9t\u00e9 \u2014 \u20ac")) == Kind::Latin, "classify: letters Windows-1252 has");
    Check(Classify(han) == Kind::NeedsFont && Classify("a" + han) == Kind::NeedsFont, "classify: Chinese");
    Check(Classify("\xE9t\xE9") == Kind::OneByte && Classify("\xE9") == Kind::OneByte &&
              Classify(han + "\xE9 x") == Kind::OneByte,
          "classify: Windows-1252 bytes");
    Check(Classify(std::string_view(han).substr(0, 5)) == Kind::NeedsFont &&
              Classify(std::string_view(han).substr(0, 2)) == Kind::OneByte,
          "classify: the last character cut off");
    bool cuts = CutAt(han, 100) == 6 && CutAt("", 0) == 0;
    const size_t want[] = {0, 0, 0, 3, 3, 3, 6};
    for (size_t n = 0; n <= 6; ++n) {
        cuts = cuts && CutAt(han, n) == want[n];
    }
    cuts = cuts && CutAt(std::string_view(han).substr(0, 5), 5) == 3; // one the text itself ends in
    cuts = cuts && CutAt("Caf\xE9", 9) == 4 && CutAt("Caf\xE9 x", 4) == 4; // a name in Windows-1252
    Check(cuts, "utf8: cut to a number of bytes, never inside a character");
}

void TestNames()
{
    bool good = true, bad = true;
    for (const char *s : {"a.ttf", "fonts/Night 12.ttf", "fonts\\sub\\x.otf"}) {
        good = good && FontNameUsable(s);
    }
    for (const char *s : {"", "/a.ttf", "\\a.ttf", "..", "../a.ttf", "fonts/../../a.ttf", "fonts/.. /a.ttf", "C:a.ttf",
                          "C:\\a.ttf", "fonts//a.ttf", "fonts/", "a\nb.ttf", "a.ttf:x", "*.ttf", "./a.ttf"}) {
        bad = bad && !FontNameUsable(s);
    }
    Check(good && bad, "font names: files in the language's folder only");
}

void TestFile()
{
    const Made made = MakeGlyphs();
    std::string why;
    for (const bool map12 : {true, false}) {
        Bytes f = MakeFile(made, map12);
        FixSums(&f);
        const auto font = Load(f, &why);
        bool same = font != nullptr;
        for (const auto &[c, g] : made.map) {
            same = same && font->Glyph(c) == (map12 || c < 0x10000 ? g : 0) && font->Advance(g) == made.advances[g];
        }
        same = same && !font->Glyph(kUnused) && !font->Glyph(0) && !font->Glyph(0xFFFF) && !font->Glyph(0x10FFFF);
        Check(same, map12 ? "file: read, every character's glyph and advance (map of format 12)"
                          : "file: the same with a map of format 4");
    }

    Bytes whole = MakeFile(made);
    FixSums(&whole);
    bool refused = true;
    for (size_t n = 0; n < whole.size(); n += n < 400 ? 1 : 97) {
        refused = refused && !Load(Bytes(whole.begin(), whole.begin() + n), &why) && !why.empty();
    }
    // The last bytes are the padding of the last table: a file without them is whole.
    refused = refused && !Load(Bytes(whole.begin(), whole.end() - 4), &why);
    Check(refused, "file: cut off at any length: refused with a reason");
    bool flips = true;
    for (size_t at = 12 + 16 * 7; at < whole.size(); at += 101) {
        Bytes f = whole;
        f[at] ^= 0x10;
        // The sum of the whole file (in head) and the padding are in no table's checksum.
        const size_t head = Get32(whole, EntryOf(whole, "head") + 8);
        if ((at >= head + 8 && at < head + 12) || (at >= head + 54 && at < head + 56)) {
            continue;
        }
        const size_t maxp = Get32(whole, EntryOf(whole, "maxp") + 8);
        if (at >= maxp + 6 && at < maxp + 8) {
            continue;
        }
        flips = flips && !Load(f, &why);
    }
    Check(flips, "file: a changed byte in a table: refused (its checksum)");
    bool tables = true;
    for (const char *tag : {"cmap", "glyf", "head", "hhea", "hmtx", "loca", "maxp"}) {
        const size_t e = EntryOf(whole, tag);
        Bytes gone = whole, outside = whole, longer = whole, wraps = whole, shorter = whole;
        gone[e] = 'x';
        Set32(&outside, e + 8, static_cast<uint32_t>(whole.size()) + 1);
        Set32(&longer, e + 12, static_cast<uint32_t>(whole.size()));
        Set32(&wraps, e + 8, 0xFFFFFFF0);
        Set32(&shorter, e + 12, 5);
        for (Bytes *f : {&gone, &outside, &longer, &wraps}) {
            FixSums(f);
            tables = tables && !Load(*f, &why, false) && !why.empty();
        }
        if (std::strcmp(tag, "glyf") != 0) { // a short glyf is seen glyph by glyph
            tables = tables && !Load(shorter, &why, false);
        }
    }
    Check(tables, "file: each table missing, outside the file, too long or too short: refused");
    Bytes twice = whole;
    std::memcpy(&twice[EntryOf(whole, "hhea")], "head", 4);
    Bytes ttc = whole, other = whole;
    std::memcpy(&ttc[0], "ttcf", 4);
    std::memcpy(&other[0], "PNG!", 4);
    Bytes units = whole, count = whole, advances = whole, format = whole;
    Set16(&units, Get32(whole, EntryOf(whole, "head") + 8) + 18, 0);
    Set16(&count, Get32(whole, EntryOf(whole, "maxp") + 8) + 4, 0xFFFF);
    Set16(&advances, Get32(whole, EntryOf(whole, "hhea") + 8) + 34, 0);
    Set16(&format, Get32(whole, EntryOf(whole, "cmap") + 8) + 12, 2);
    bool all = true;
    for (const Bytes *f : {&twice, &ttc, &other, &units, &count, &advances, &format}) {
        all = all && !Load(*f, &why, false);
    }
    Check(all, "file: a table twice, a collection, another kind of file, sizes that do not fit: refused");
    Bytes groups = whole;
    Set32(&groups, Get32(whole, EntryOf(whole, "cmap") + 8) + 12 + 12, 0x20000000);
    Bytes segments = MakeFile(made, false);
    Set16(&segments, Get32(segments, EntryOf(segments, "cmap") + 8) + 12 + 6, 0xFFFE);
    Check(!Load(groups, &why, false) && !Load(segments, &why, false),
          "file: a character map longer than its table: refused");
    // Two of one name where the first is empty: whichever is used, it must be the one that was checked.
    Bytes emptyFirst = MakeFile(made, true, {{"glye", Bytes{}}});
    std::memcpy(&emptyFirst[EntryOf(emptyFirst, "glye")], "glyf", 4);
    Check(!Load(emptyFirst, &why, false) && why.find("twice") != std::string::npos,
          "file: a table twice, the first one empty: refused");
    {
        const auto font = Load(whole, &why);
        const unsigned char *end = font->Data() + font->Size();
        MEMORY_BASIC_INFORMATION m{};
        VirtualQuery(end, &m, sizeof(m));
        Check(reinterpret_cast<uintptr_t>(end) % 4096 == 0 && m.State == MEM_RESERVE,
              "file: the byte after its end in memory cannot be read");
    }
    Check(!FontFile::Read("test_cjk_no_such_file.ttf", &why) && why.find("missing") != std::string::npos,
          "file: no such file");
    {
        std::FILE *f = std::fopen("test_cjk_tmp.ttf", "wb");
        std::fclose(f);
        const bool empty = !FontFile::Read("test_cjk_tmp.ttf", &why);
        f = std::fopen("test_cjk_tmp.ttf", "wb");
        std::fseek(f, static_cast<long>(kMaxFontBytes), SEEK_SET);
        std::fputc(0, f);
        std::fclose(f);
        const bool large = !FontFile::Read("test_cjk_tmp.ttf", &why) && why.find("too large") != std::string::npos;
        std::remove("test_cjk_tmp.ttf");
        Check(empty && large, "file: an empty one and one over the limit: refused");
    }

    // Outlines, each on its own: the font is used, the glyph is not.
    const auto usable = [&](const Bytes &glyph) {
        Made m = made;
        const int n = m.Add(glyph, 1200);
        const auto font = Load(MakeFile(m), &why, false);
        return font && font->OutlineUsable(n);
    };
    const Bytes good = Box(0, 0, 100, 100);
    Check(usable(good) && usable(Bytes{}), "outline: a rectangle and a blank");
    Bytes points = good, order = good, instructions = good, repeat = good, cut(good.begin(), good.begin() + 20);
    Set16(&points, 10, 0xFFFE);
    Set16(&order, 0, 2);
    order.insert(order.begin() + 12, {0, 1}); // the second contour ends before the first; the rest fits
    Set16(&instructions, 12, 0xFFFF);
    repeat[14] = 9; // the flags again ...
    repeat[15] = 200; // ... 200 times, for four points
    Bytes contours = good;
    Set16(&contours, 0, 0x7FFF);
    bool bad = true;
    for (const Bytes &g : {points, order, instructions, repeat, cut, contours, Bytes(4, 0)}) {
        bad = bad && !usable(g);
    }
    Check(bad, "outline: too many points or contours, out of order, cut off: not usable");
    Bytes on;
    for (const int v : {1, 0, 0, 100, 100, 0, 0}) {
        Put16(&on, v);
    }
    on.insert(on.end(), {1, 0, 100, 0, 100, 0});
    Bytes off = on;
    off[14] = 0;
    Bytes both;
    for (const int v : {1, 0, 0, 100, 100, 1, 0, 0, 100, 0, 0, 100}) { // two points, both off it
        Put16(&both, v);
    }
    Check(usable(on) && !usable(off) && usable(both), "outline: a last contour of one point: on the curve only");
    Made deep = made;
    int n = deep.Add(good, 1200);
    const auto last = [&] { return static_cast<int>(deep.glyphs.size()) - 1; };
    for (int i = 0; i < 5; ++i) {
        n = deep.Add(Parts({n}), 1200);
    }
    const auto five = Load(MakeFile(deep), &why, false);
    const bool fiveOk = five && five->OutlineUsable(last());
    deep.Add(Parts({n}), 1200);
    const auto six = Load(MakeFile(deep), &why, false);
    Check(fiveOk && six && !six->OutlineUsable(last()), "outline: glyphs of glyphs, up to five deep");
    Check(!usable(Parts({static_cast<int>(made.glyphs.size())})) && !usable(Parts({60000})) &&
              !usable(Parts(std::vector<int>(100, 1))) && !usable(Parts({1}, 0)),
          "outline: made of itself, of no glyph, of too many, by points: not usable");
    Made many = made;
    int wide = 1;
    for (int i = 0; i < 4; ++i) {
        wide = many.Add(Parts(std::vector<int>(60, wide)), 1200);
    }
    const auto bomb = Load(MakeFile(many), &why, false);
    const DWORD t0 = GetTickCount();
    Check(bomb && !bomb->OutlineUsable(wide) && GetTickCount() - t0 < 1000,
          "outline: millions of points out of a few glyphs: given up at once");
    Made blanks = made;
    int parts = 0; // a blank
    for (int i = 0; i < 5; ++i) {
        parts = blanks.Add(Parts(std::vector<int>(60, parts)), 1200);
    }
    const auto nothing = Load(MakeFile(blanks), &why, false);
    const DWORD t1 = GetTickCount();
    Check(nothing && !nothing->OutlineUsable(parts) && GetTickCount() - t1 < 1000,
          "outline: millions of blank parts: given up at once");
}

void TestFace()
{
    auto face = MakeFace();
    Check(face->Rows().top == -10 && face->Rows().end == 1, "face: the rows of the full-size characters");
    const Glyph g = face->Get(0x4e2d);
    bool solid = g.x == 0 && g.y == -10 && g.width == 11 && g.height == 11 && g.advance == 12;
    for (int i = 0; solid && i < 121; ++i) {
        solid = g.mask[i] == 255;
    }
    Check(solid, "face: a character's place, size and every pixel");
    const Glyph two = face->Get(kPartsOf);
    bool parts = two.x == 0 && two.width == 10 && two.height == 10;
    for (int x = 0; parts && x < 10; ++x) {
        parts = two.mask[x] == (x < 2 || x >= 8 ? 255 : 0);
    }
    Check(parts, "face: a character made of two others");
    Check(face->Get(' ').width == 0 && face->Advance(' ') == 6 && face->Advance('A') == 6 && face->Get('A').width == 5,
          "face: a blank and a letter are half as wide");
    Check(face->Get(kHigh).width == 11, "face: a character beyond U+FFFF");
    const int made = face->Made();
    const unsigned char *kept = face->Get(0x4e2d).mask;
    for (int i = 0; i < 100; ++i) {
        face->Get(kHan[i % std::size(kHan)]);
    }
    Check(face->Get(0x4e2d).mask == kept && face->Made() < made + static_cast<int>(std::size(kHan)),
          "face: a picture is made once and stays where it is");

    auto bold = MakeFace(12, true);
    const Glyph b = bold->Get(0x4e2d);
    Check(b.width == 12 && b.height == 11 && b.x == 0 && b.advance == 12, "face: heavier by one pixel to the right");

    auto small = MakeFace(12, false, 200);
    bool same = true;
    for (int round = 0; round < 2; ++round) {
        for (const char32_t c : kHan) {
            const Glyph p = face->Get(c), q = small->Get(c);
            same = same && p.width == q.width && p.height == q.height && p.x == q.x && p.y == q.y &&
                   p.advance == q.advance && std::memcmp(p.mask, q.mask, p.width * p.height) == 0;
        }
    }
    Check(same && small->CachedBytes() <= 200 && small->Made() > static_cast<int>(std::size(kHan)),
          "face: with the cache full, the same pictures");

    const Glyph box = face->Get(kUnused);
    bool outline = box.advance == 12 && box.x == 1 && box.width == 10 && box.y == -10 && box.height == 11;
    for (int i = 0; outline && i < 110; ++i) {
        const int x = i % 10, y = i / 10;
        outline = (box.mask[i] != 0) == (x == 0 || x == 9 || y == 0 || y == 10);
    }
    Check(outline, "missing: a box, a full character wide");
    for (int i = 0; i < 50; ++i) {
        face->Get(kUnused);
        face->Get(kSelf);
    }
    Check(face->Get(kSelf).width == 10 && face->Advance(kSelf) == 12, "missing: a character made of itself is a box");
    Check(CountInLog("U+9F98") == 1 && CountInLog("U+4E09") == 1, "missing: one line in the log each");
    for (char32_t c = 0x5000; c < 0x5200; ++c) {
        face->Get(c);
    }
    Check(CountInLog("a box is drawn") == 100 && CountInLog("not logged") == 1, "missing: at most 100 lines in the log");
    Check(face->Get(kBadByte).width == 10 && face->Advance(kBadByte) == 12, "missing: a byte that is no character");

    Made few;
    few.Add(Bytes{}, 1200);
    few.Add(Box(0, 0, 500, 500), 600, 'A');
    std::string why;
    Check(!Face::Make(Load(MakeFile(few), &why, false), Look{12, false, false}, &why) && !why.empty(),
          "face: a font without Chinese, Japanese or Korean characters: refused");
    Made huge = MakeGlyphs();
    huge.Add(Box(-30000, -30000, 30000, 30000), 1200, kUnused);
    auto h = Face::Make(Load(MakeFile(huge), &why, false), Look{12, false, false}, &why);
    Check(h && h->Get(kUnused).width == 10, "face: a character far larger than the size: a box");
    bool away = true;
    for (const bool up : {false, true}) {
        Made m = MakeGlyphs();
        m.Add(up ? Box(0, 20000, 500, 20500) : Box(20000, 0, 20500, 500), 1200, kUnused);
        auto f = Face::Make(Load(MakeFile(m), &why, false), Look{12, false, false}, &why);
        away = away && f && f->Get(kUnused).width == 10;
    }
    Check(away, "face: a small character far from its place: a box");
    // What the file says of a character's size is not believed.
    bool own = true;
    for (const int said : {0, 300}) {
        Made m = MakeGlyphs();
        Bytes g2 = Box(0, -100, 1100, 1000);
        Set16(&g2, 6, said);
        m.Add(g2, 1200, kUnused);
        auto f = Face::Make(Load(MakeFile(m), &why, false), Look{12, false, false}, &why);
        own = own && f && f->Get(kUnused).width == 11;
    }
    Bytes wild;
    for (const int v : {1, 0, 0, 1200, 1200, FontFile::kMaxPoints - 1, 0}) {
        Put16(&wild, v);
    }
    wild.resize(wild.size() + FontFile::kMaxPoints); // all off the curve
    for (int i = 0; i < 2 * FontFile::kMaxPoints; ++i) {
        Put16(&wild, i % 2 ? 30000 : static_cast<uint16_t>(-30000));
    }
    Made slow = MakeGlyphs();
    for (int i = 0; i < 20; ++i) {
        slow.Add(wild, 1200, 0x5000 + i);
    }
    auto s = Face::Make(Load(MakeFile(slow), &why, false), Look{24, true, true}, &why);
    const DWORD t0 = GetTickCount();
    for (int i = 0; i < 20; ++i) {
        own = own && s && s->Get(0x5000 + i).width == 22;
    }
    Check(own && GetTickCount() - t0 < 500, "face: a size of its own that is wrong: drawn whole, or a box at once");
}

// ---- The same font with outlines of the other kind (CFF) ----

Bytes Index(const std::vector<Bytes> &items)
{
    Bytes b;
    Put16(&b, static_cast<unsigned>(items.size()));
    if (!items.empty()) {
        b.push_back(4);
        uint32_t at = 1;
        Put32(&b, at);
        for (const Bytes &i : items) {
            Put32(&b, at += static_cast<uint32_t>(i.size()));
        }
        for (const Bytes &i : items) {
            b.insert(b.end(), i.begin(), i.end());
        }
    }
    return b;
}

void Number(Bytes *b, int v)
{
    b->push_back(28);
    Put16(b, static_cast<uint16_t>(v));
}

// The rectangle a glyph of the other kind has (of one made of others, around them), as a program.
Bytes Program(const Bytes &glyph)
{
    Bytes p;
    if (!glyph.empty()) {
        const auto at = [&](int i) { return static_cast<int16_t>(glyph[i] << 8 | glyph[i + 1]); };
        Number(&p, at(2));
        Number(&p, at(4));
        p.push_back(0x15);
        Number(&p, at(6) - at(2));
        Number(&p, at(8) - at(4));
        Number(&p, at(2) - at(6));
        p.push_back(0x06);
    }
    p.push_back(0x0E);
    return p;
}

Bytes MakeCff(const Made &m, const std::map<int, Bytes> &programs = {}, const std::vector<Bytes> &shared = {})
{
    std::vector<Bytes> all;
    for (size_t i = 0; i < m.glyphs.size(); ++i) {
        const auto own = programs.find(static_cast<int>(i));
        all.push_back(own != programs.end() ? own->second : Program(m.glyphs[i]));
    }
    const Bytes names = Index({{'A'}}), strings = Index({}), parts = Index(shared), glyphs = Index(all);
    const auto top = [&](uint32_t at) {
        Bytes d{29};
        Put32(&d, at);
        d.push_back(17);
        return Index({d});
    };
    const size_t at = 4 + names.size() + top(0).size() + strings.size() + parts.size();
    Bytes cff{1, 0, 4, 4};
    for (const Bytes &b : {names, top(static_cast<uint32_t>(at)), strings, parts, glyphs}) {
        cff.insert(cff.end(), b.begin(), b.end());
    }
    return MakeFile(m, true, {{"CFF ", cff}, {"glyf", Bytes{}}});
}

// The font as two in one (CID): all glyphs in the first, the last glyph in the second, whose part 0 does nothing; the
// first one's never ends. format: of the table that says which, -1: there is none.
Bytes MakeTwoFonts(const Made &m, const std::map<int, Bytes> &programs, int format)
{
    const auto five = [](Bytes *b, size_t v) {
        b->push_back(29);
        Put32(b, static_cast<uint32_t>(v));
    };
    std::vector<Bytes> all;
    for (size_t i = 0; i < m.glyphs.size(); ++i) {
        const auto own = programs.find(static_cast<int>(i));
        all.push_back(own != programs.end() ? own->second : Program(m.glyphs[i]));
    }
    const unsigned last = static_cast<unsigned>(all.size()) - 1;
    Bytes select{static_cast<unsigned char>(std::max(format, 0))};
    if (format == 3) {
        Put16(&select, 2);
        Put16(&select, 0);
        select.push_back(0);
        Put16(&select, last);
        select.push_back(1);
        Put16(&select, last + 1);
    }
    else {
        select.resize(1 + last);
        select.push_back(1);
    }
    const Bytes names = Index({{'A'}}), none = Index({}), glyphs = Index(all);
    const auto top = [&](size_t glyphsAt, size_t fontsAt, size_t selectAt) {
        Bytes d;
        five(&d, glyphsAt);
        d.push_back(17);
        five(&d, fontsAt);
        d.insert(d.end(), {12, 36});
        if (format >= 0) {
            five(&d, selectAt);
            d.insert(d.end(), {12, 37});
        }
        return Index({d});
    };
    Bytes own; // of each font: where its parts are, from here
    five(&own, 6);
    own.push_back(19);
    const Bytes parts[2] = {Index({{0x1D}}), Index({{0x0B}})};
    const size_t glyphsAt = 4 + names.size() + top(0, 0, 0).size() + 2 * none.size();
    const size_t selectAt = glyphsAt + glyphs.size(), first = selectAt + select.size();
    const size_t second = first + own.size() + parts[0].size(), fontsAt = second + own.size() + parts[1].size();
    std::vector<Bytes> fonts(2);
    for (int i = 0; i < 2; ++i) {
        five(&fonts[i], own.size());
        five(&fonts[i], i ? second : first);
        fonts[i].push_back(18);
    }
    Bytes cff{1, 0, 4, 4};
    for (const Bytes &b : {names, top(glyphsAt, fontsAt, selectAt), none, none, glyphs, select, own, parts[0], own, parts[1],
                           Index(fonts)}) {
        cff.insert(cff.end(), b.begin(), b.end());
    }
    return MakeFile(m, true, {{"CFF ", cff}, {"glyf", Bytes{}}});
}

void TestPrograms()
{
    std::string why;
    const auto make = [&](const Bytes &f, int px = 12) {
        return Face::Make(Load(f, &why, false), Look{px, false, false}, &why);
    };
    Made made = MakeGlyphs();
    const int own = made.Add(Bytes{}, 1200, kUnused);
    auto face = MakeFace();
    auto cff = make(MakeCff(made));
    bool same = cff != nullptr;
    for (const char32_t c : kHan) {
        const Glyph a = face->Get(c), b = same ? cff->Get(c) : Glyph{};
        same = same && a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height &&
               a.advance == b.advance && std::memcmp(a.mask, b.mask, a.width * a.height) == 0;
    }
    Check(same && cff->Get(kUnused).width == 0, "program: the same pictures as from the other kind of outline");

    // Glyphs that call shared parts. Part n is called by the number n - 107.
    const auto call = [](Bytes *b, int n) {
        Number(b, n - 107);
        b->push_back(0x1D);
    };
    const Bytes box = Program(Box(0, -100, 1100, 1000));
    Bytes calls;
    call(&calls, 0);
    auto shared = make(MakeCff(made, {{own, calls}}, {box}));
    Check(shared && shared->Get(kUnused).width == 11, "program: a part of the font that glyphs share");
    std::vector<Bytes> levels(9), lines(9);
    for (int i = 0; i < 9; ++i) {
        for (int k = 0; k < 100; ++k) {
            if (i < 8) {
                call(&levels[i], i + 1);
                call(&lines[i], i + 1);
            }
            else {
                Number(&lines[i], 1);
                lines[i].push_back(0x06);
            }
        }
        levels[i].push_back(0x0B);
        lines[i].push_back(0x0B);
    }
    calls.push_back(0x0E);
    const Bytes unknown{2, 0x0E}, few{0x15, 0x0E}, open(box.begin(), box.end() - 1), back{0x0B, 0x0E};
    Bytes itself, many, distant, dense; // dense: a small square, drawn over and over
    call(&itself, 0);
    for (int i = 0; i < 49; ++i) {
        Number(&many, 1);
    }
    many.push_back(0x0E);
    for (const int v : {32000, 32000, -32000}) {
        Number(&distant, v);
    }
    distant.insert(distant.end(), {0x06, 0x0E});
    for (int i = 0; i < 150; ++i) {
        for (int k = 0; k < 40; ++k) {
            Number(&dense, k % 4 < 2 ? 500 : -500);
        }
        dense.push_back(0x06);
    }
    dense.push_back(0x0E);
    const DWORD t0 = GetTickCount();
    bool boxes = true;
    const struct {
        const Bytes &program;
        std::vector<Bytes> parts;
    } bad[] = {{unknown, {}}, {few, {}}, {open, {}}, {back, {}}, {Bytes{}, {}}, {many, {}}, {distant, {}}, {dense, {}}, {calls, {}},
               {calls, {itself}}, {calls, levels}, {calls, lines}};
    for (const auto &b : bad) {
        auto f = make(MakeCff(made, {{own, b.program}}, b.parts));
        const bool isBox = f && f->Get(kUnused).width == 10 && f->Get(0x4e2d).width == 11;
        if (!isBox) {
            std::printf("    program %d\n", static_cast<int>(&b - bad));
        }
        boxes = boxes && isBox;
    }
    Check(boxes, "program: unknown, without an end, calling itself or parts without end, too far, too much: a box");
    Check(GetTickCount() - t0 < 3000 && core::diag::Enabled(FontFeature()), "program: all of that at once, no exception");

    // Two fonts in one: each glyph names its own, and that one's shared parts. The rarer signs are in it too.
    for (const int format : {0, 3}) {
        Bytes p{255};
        Put32(&p, static_cast<uint32_t>(-107) << 16); // a number with a fraction: part 0
        p.push_back(0x0A);
        for (int i = 0; i < 16; ++i) {
            Number(&p, 10);
        }
        p.push_back(0x12); // eight hints, and one more without its sign: nine bits
        for (const int v : {10, 10}) {
            Number(&p, v);
        }
        p.insert(p.end(), {0x13, 0x0B, 0x0B});
        for (const int v : {0, -100}) {
            Number(&p, v);
        }
        p.push_back(0x15);
        for (int i = 0; i < 7; ++i) {
            Number(&p, 0);
        }
        p.insert(p.end(), {0x0C, 0x22});
        for (int i = 0; i < 48; ++i) {
            Number(&p, i % 4 < 2 ? 1100 : -1100);
        }
        p.insert(p.end(), {0x06, 0x0E});
        auto two = make(MakeTwoFonts(made, {{own, p}}, format));
        Check(two && two->Get(kUnused).width == 11 && two->Get(kUnused).height == 11 && two->Get(0x4e2d).width == 11,
              format ? "program: two fonts in one, by ranges" : "program: two fonts in one, by glyph");
    }
    Check(!make(MakeTwoFonts(made, {}, -1)), "program: two fonts without saying which is whose: refused");

    // What lies in the file but not in the table is not read.
    Bytes cut = MakeCff(made);
    const size_t size = EntryOf(cut, "CFF ") + 12;
    Set32(&cut, size, Get32(cut, size) - 40);
    auto shorter = make(cut);
    Check(shorter && shorter->Get('~').width == 10 && shorter->Get('A').width == 5,
          "program: glyphs cut off by the table's end are boxes, though the file goes on");
}

void TestShades()
{
    Made made = MakeGlyphs();
    made.Add(Box(0, 0, 1125, 1000), 1200, kUnused); // 22.5 pixels wide at 24
    std::string why;
    for (const bool smooth : {false, true}) {
        auto face = Face::Make(Load(MakeFile(made), &why, false), Look{24, smooth, false}, &why);
        const Glyph g = face->Get(kUnused);
        const int last = g.width == 23 ? g.mask[22] : -1;
        Check(smooth ? last > 100 && last < 155 : last == 255,
              smooth ? "face: with shades, half a pixel is half covered" : "face: without shades, it is ink");
    }
}

void TestBaseline()
{
    // Zeus's fonts (rows from the y of text_draw) and the rows of a 12, 14, 16 and 24 px font.
    const OriginalRows common{-3, 11, -1, 11}, title{-2, 24, 1, 25}, small{-2, 7, -1, 7}, mask{-2, 6, -2, 6},
        box{-3, 5, -2, 5};
    const Band b12{-10, 1}, b16{-14, 1}, b24{-20, 2};
    const auto rows = [](const OriginalRows &r, const Band &b, bool edge) {
        const int base = Baseline(r, b, edge);
        return std::pair<int, int>{base + b.top, base + b.end + (edge ? 1 : 0)};
    };
    using R = std::pair<int, int>;
    Check(rows(common, b12, true) == R{-1, 11} && rows(common, b16, true) == R{-3, 13} &&
              rows(title, b24, true) == R{1, 24} && rows(small, b12, true) == R{-3, 9} &&
              rows(mask, b12, false) == R{-3, 8} && rows(box, b12, true) == R{-4, 8},
          "baseline: the rows of Chinese in every kind of original font");
    // The formula against its description, for every combination of small numbers.
    bool right = true;
    for (int a = -5; a < 6; ++a) {
        for (int b = 1; b < 9; ++b) {
            for (int t = -14; t < -4; ++t) {
                const OriginalRows r{a, a + b, a + 1, a + b};
                const Band band{t, 2};
                const double want = (a + a + b + a + 1 + a + b) / 4.0;
                const double got = Baseline(r, band, true) + (t + 3) / 2.0;
                right = right && got - want >= 0 && got - want < 1;
            }
        }
    }
    Check(right, "baseline: the middles meet, a half goes down");
}

struct Pixels {
    static constexpr int kW = 400, kH = 60, kAround = 16;
    std::vector<uint16_t> p;
    Canvas canvas;
    Pixels() : p((kW + 2 * kAround) * (kH + 2 * kAround), 0x1234), canvas(nullptr, kW + 2 * kAround, kW, kH)
    {
        canvas.pixels = &p[kAround * (kW + 2 * kAround) + kAround];
    }
    uint16_t At(int x, int y) const { return canvas.pixels[y * canvas.pitch + x]; }
    // Whether the pixels around the canvas are untouched.
    bool Untouched() const
    {
        for (int y = -kAround; y < kH + kAround; ++y) {
            for (int x = -kAround; x < kW + kAround; ++x) {
                if ((x < canvas.left || x >= canvas.right || y < canvas.top || y >= canvas.bottom) &&
                    At(x, y) != 0x1234) {
                    return false;
                }
            }
        }
        return true;
    }
    // The drawn columns and rows: first, one after the last.
    bool Ink(int *x0, int *y0, int *x1, int *y1) const
    {
        *x0 = kW, *y0 = kH, *x1 = *y1 = 0;
        for (int y = 0; y < kH; ++y) {
            for (int x = 0; x < kW; ++x) {
                if (At(x, y) != 0x1234) {
                    *x0 = std::min(*x0, x), *x1 = std::max(*x1, x + 1);
                    *y0 = std::min(*y0, y), *y1 = std::max(*y1, y + 1);
                }
            }
        }
        return *x1 > 0;
    }
};

void TestDraw()
{
    auto face = MakeFace();
    auto bold = MakeFace(12, true);
    const std::string seven = S(u8"\u4e2d\u570b\u4e8b\u5bb6\u6d77\u5e02\u795e");
    Check(Measure(seven, Format(face.get(), Codes::None, 1, 0)) == 85, "width: seven characters and the edge are 85");
    bool ends = true, inside = true, rows = true, around = true;
    for (const std::string &text :
         {seven, std::string("Zeus"), S(u8"\u4e2d A, \u570b\u3002"), std::string("@123"), std::string("a_b#c$d"),
          S(u8"\u4e2d@17\u570b\u4e8b x@5\u4e8b"), std::string("\xE4\xB8"), S(u8"\u4e2d") + "\xFF" + "z",
          S(u8"\u9f98\u4e2d"), std::string(), std::string("  ")}) {
        for (Face *f : {face.get(), bold.get()}) {
            for (const Codes codes : {Codes::None, Codes::Plain, Codes::Rich}) {
                for (int ex = -1; ex <= 1; ++ex) {
                    for (int ey = -1; ey <= 1; ++ey) {
                        Pixels p;
                        const Format format(f, codes, ex, 6);
                        const Style style{0xFFFF, 0x0841, ex, ey};
                        const int end = DrawLine(p.canvas, text, 20, 30, format, style);
                        ends = ends && end == 20 + Measure(text, format);
                        int x0, y0, x1, y1;
                        if (p.Ink(&x0, &y0, &x1, &y1)) {
                            inside = inside && x0 >= 20 && x1 <= end;
                            rows = rows && y0 >= 20 && y1 <= 31 + (style.HasEdge() ? 1 : 0);
                        }
                        around = around && p.Untouched();
                    }
                }
            }
        }
    }
    Check(ends, "width: what was measured is where the drawing ends (every text, sign and edge)");
    Check(inside, "drawing: all of it between the pen's start and that end");
    Check(rows, "drawing: in the characters' rows and one more for the edge, on every side");
    Check(around, "drawing: nothing outside the pixels");

    Pixels p;
    const Style shadow{0xFFFF, 0x0841, -1, -1};
    const Format format(face.get(), Codes::None, -1, 0);
    DrawLine(p.canvas, seven, 20, 30, format, shadow);
    Check(p.At(20, 20) == 0x0841 && p.At(21, 21) == 0xFFFF && p.At(31, 31) == 0xFFFF && p.At(32, 20) == 0x0841 &&
              p.At(33, 21) == 0xFFFF && p.At(32, 32) == 0x1234,
          "drawing: the edge up and to the left, the main color over it");
    bool clipped = true;
    for (int i = -40; i < 60; i += 3) {
        Pixels c, full;
        c.canvas.left = 37, c.canvas.right = 61, c.canvas.top = 23, c.canvas.bottom = 29;
        DrawLine(c.canvas, seven, i, 5 + i, format, shadow);
        DrawLine(full.canvas, seven, i, 5 + i, format, shadow);
        clipped = clipped && c.Untouched();
        for (int y = 23; y < 29; ++y) {
            for (int x = 37; x < 61; ++x) {
                clipped = clipped && c.At(x, y) == full.At(x, y);
            }
        }
    }
    Check(clipped, "drawing: in a part of the pixels the same, nothing outside it");
    {
        // An error in the second character (its font cannot be read any more), with the first one in memory.
        Bytes f = MakeFile(MakeGlyphs());
        std::string why;
        const auto file = Load(f, &why, false);
        auto broken = Face::Make(file, Look{12, false, false}, &why);
        const std::string two = S(u8"\u4e2d\u570b");
        const Format own(broken.get(), Codes::None, 1, 0);
        broken->Get(0x4e2d);
        Measure(two, own);
        DWORD old;
        VirtualProtect(const_cast<unsigned char *>(file->Data()), file->Size(), PAGE_NOACCESS, &old);
        Pixels half;
        const int end = DrawLine(half.canvas, two, 20, 30, own, {0xFFFF, 0, 1, 1});
        int x0, y0, x1, y1;
        Check(end == 20 && !half.Ink(&x0, &y0, &x1, &y1) && !core::diag::Enabled(FontFeature()),
              "drawing: an error in one character: nothing of the line");
        FontFeature().off = false; // for the tests after this one
    }
    Pixels links;
    const Style blue{0x001F, 0, 0, 0}, white{0xFFFF, 0, 0, 0};
    DrawLine(links.canvas, S(u8"\u4e2d @17\u570b\u4e8b\u3002\u4e2d"), 0, 30, Format(face.get(), Codes::Rich, 0, 0), white,
             &blue);
    Check(links.At(3, 25) == 0xFFFF && links.At(20, 25) == 0x001F && links.At(33, 25) == 0x001F &&
              links.At(46, 29) == 0xFFFF && links.At(57, 25) == 0xFFFF,
          "drawing: a link in its own color, up to the end of the sentence");
}

std::vector<std::string> Lines(const std::string &text, int room, const Format &format, std::vector<Line> *all = nullptr)
{
    std::vector<std::string> out;
    size_t at = 0;
    int link = kNoLink;
    for (int i = 0; i < 200000; ++i) {
        const Line line = NextLine(text, at, room, 0, format, link);
        out.push_back(text.substr(line.begin, line.end - line.begin));
        if (all) {
            all->push_back(line);
        }
        if (line.stop == Stop::End) {
            return out;
        }
        if (line.next <= at) {
            std::printf("a line that does not go on\n");
            std::exit(1);
        }
        at = line.next;
        link = line.linkAtNext;
    }
    return out;
}

void TestLines()
{
    auto face = MakeFace();
    const Format f(face.get(), Codes::None, 1, 0);
    using V = std::vector<std::string>;
    const auto is = [](const std::vector<std::string> &got, const V &want, const char *what) {
        Check(got == want, what);
        if (got != want) {
            for (const std::string &s : got) {
                std::printf("    [%s]\n", s.c_str());
            }
        }
    };
    const std::string a = S(u8"\u4e2d"), b = S(u8"\u570b"), c = S(u8"\u4e8b"), d = S(u8"\u5bb6");
    const std::string comma = S(u8"\uff0c"), open = S(u8"\uff08"), close = S(u8"\uff09"), dots = S(u8"\u2026");
    is(Lines(a + b + c + d, 37, f), {a + b + c, d}, "lines: after any character; 3 characters and the edge fit in 37");
    is(Lines(a + b + c + d, 36, f), {a + b, c + d}, "lines: but not in 36");
    is(Lines(a + b + comma + c, 25, f), {a, b + comma, c}, "lines: a comma does not start a line");
    is(Lines(a + b + close + comma + c, 37, f), {a, b + close + comma, c}, "lines: nor do two closing signs");
    is(Lines(a + open + b + close, 25, f), {a, open + b, close}, "lines: an opening sign does not end a line");
    is(Lines(a + b + dots + dots, 37, f), {a, b + dots + dots}, "lines: an ellipsis stays whole");
    is(Lines(a + S(u8"\u201d\u201c") + b, 25, f), {a + S(u8"\u201d"), S(u8"\u201c") + b},
       "lines: between a closing and an opening quotation mark");
    is(Lines("Zeus " + a + b, 25, f), {"Zeus", a + b}, "lines: at a blank, which is on neither line");
    is(Lines(a + "Zeus" + b, 25, f), {a, "Zeus", b}, "lines: a word next to Chinese stays whole");
    is(Lines(a + "Poseidon", 40, f), {a, "Poseid", "on"}, "lines: a word wider than the line is broken where it is full");
    is(Lines("   Poseidon", 40, f), {"   Pos", "eidon"}, "lines: unless it is cut anyway");
    is(Lines("  " + a + "Poseidon", 40, f), {"  " + a, "Poseid", "on"}, "lines: a word that is cut starts on its own line");
    is(Lines("   Poseidon", 52, f), {"", "Poseidon"}, "lines: blanks at the start do not cut the first word");
    is(Lines(a + b + S(u8"\u00a0") + c, 37, f), {a, b + S(u8"\u00a0") + c}, "lines: not at a no-break space");
    is(Lines(a + b + S(u8"\u22ef") + c, 25, f), {a, b + S(u8"\u22ef"), c}, "lines: nor does the other ellipsis");
    is(Lines("a, b (c) 100%", 1000, f), {"a, b (c) 100%"}, "lines: English that fits");
    is(Lines(a + "\n\n" + b, 100, f), {a, "", b}, "lines: line ends in the text");
    is(Lines("", 100, f), {""}, "lines: an empty text is one empty line");
    is(Lines("   ", 100, f), {""}, "lines: only blanks");
    for (const int room : {0, -5, 1, 12}) {
        const auto v = Lines(a + b + c, room, f);
        Check(v == V({a, b, c}), "lines: a character wider than the line still goes on it");
    }
    std::string longText;
    for (int i = 0; i < 100000; ++i) {
        longText += a;
    }
    const DWORD t0 = GetTickCount();
    std::vector<Line> all;
    Lines(longText, 640, f, &all);
    std::printf("100,000 characters without a blank: %u lines, %lu ms\n", static_cast<unsigned>(all.size()),
                GetTickCount() - t0);
    Check(all.size() == 1887 && GetTickCount() - t0 < 3000, "lines: 100,000 characters without a blank");
    is(Lines(std::string(200, ','), 25, f), std::vector<std::string>(50, ",,,,"), "lines: only closing signs");

    // Random texts: nothing lost but blanks, every line as wide as measured, no line too wide that could be shorter.
    const char32_t pool[] = {0x4e2d, 0x570b, 0x4e8b, 0xff0c, 0x3002, 0xff08, 0xff09, 0x300c, 0x300d, 'a', 'b', '1',
                             ' ',    ' ',    ',',    '(',    0x2026, 0x9f98, '$',    '_',    '@',    '7', 'P', 'L',
                             '\n',   0x3000, 0xFE0F, 0x201c, 0x201d};
    unsigned seed = 12345;
    const auto next = [&](unsigned n) {
        seed = seed * 1103515245 + 12345;
        return (seed >> 16) % n;
    };
    bool whole = true, width = true, fits = true, starts = true;
    for (int round = 0; round < 4000; ++round) {
        std::string text;
        for (unsigned i = 0, n = next(40); i < n; ++i) {
            text += Utf8(pool[next(std::size(pool))]);
        }
        const Format format(face.get(), static_cast<Codes>(next(3)), static_cast<int>(next(3)) - 1, 6);
        const int room = static_cast<int>(next(150));
        std::vector<Line> lines;
        Lines(text, room, format, &lines);
        size_t at = 0;
        for (const Line &l : lines) {
            const std::string_view gap = std::string_view(text).substr(at, l.begin - at);
            whole = whole && l.begin >= at && gap.find_first_not_of(' ') == gap.npos;
            const std::string_view after = std::string_view(text).substr(l.end, l.next - l.end);
            for (size_t k = 0; k < after.size();) { // only blanks, line ends and codes go between two lines
                const Decoded dc = Decode(after, k);
                whole = whole && (dc.character < 0x80 || dc.character == 0xFE0F);
                k += dc.bytes;
            }
            const std::string_view own = std::string_view(text).substr(l.begin, l.end - l.begin);
            width = width && l.width == Measure(own, format, l.linkAtStart);
            if (l.width > room) { // then it is one character (with what cannot be parted from it: none)
                int ink = 0;
                Walk walk(own, format, 0, l.linkAtStart);
                Item i;
                while (walk.Next(&i)) {
                    ink += i.end > i.x && i.type != Item::Code && i.character != ' ';
                }
                fits = fits && ink == 1;
            }
            if (l.stop == Stop::Full) {
                starts = starts && l.next < text.size();
            }
            at = l.next;
        }
        whole = whole && at == text.size();
    }
    Check(whole, "lines: random texts: nothing but blanks and codes between two lines");
    Check(width, "lines: random texts: every line as wide as it is measured alone");
    Check(fits, "lines: random texts: only a single character is wider than the room");
    Check(starts, "lines: random texts: a full line has something after it");
}

void TestCodes()
{
    auto face = MakeFace();
    const std::string a = S(u8"\u4e2d"), b = S(u8"\u570b"), c = S(u8"\u4e8b"), d = S(u8"\u5bb6");
    const Format plain(face.get(), Codes::Plain, 0, 9), none(face.get(), Codes::None, 0, 9),
        rich(face.get(), Codes::Rich, 0, 0);
    Check(Measure("@12", plain) == 9 + 12 && Measure("@12", none) == 18, "codes: '@' before a number leaves its width");
    Check(Measure("a_b", plain) == 18 && Measure("a$b", plain) == 12 && Measure("a#b", plain) == 18,
          "codes: '_' and '#' are blanks, '$' has no width");
    Check(Lines("ab$cd", 13, plain) == std::vector<std::string>({"ab", "cd"}), "codes: a line may break at '$'");
    Check(Lines("  ab$cdefghij", 40, plain) == std::vector<std::string>({"  ab", "cdefgh", "ij"}),
          "codes: also when the line starts with blanks");
    std::string signs;
    for (int i = 0; i < 100000; ++i) {
        signs += S(u8" \uff0c$");
    }
    const DWORD t0 = GetTickCount();
    Check(Lines(signs, 40, plain).size() > 1000 && GetTickCount() - t0 < 3000, "codes: very many of them");
    std::vector<Line> v;
    Lines(a + "@P" + b + "@L" + c + "@G12" + d, 100, rich, &v);
    Check(v.size() == 4 && v[0].stop == Stop::Paragraph && v[1].stop == Stop::NewLine && v[2].stop == Stop::Picture &&
              v[2].picture == 12 && v[3].stop == Stop::End && v[3].width == 12,
          "codes: a paragraph, a line, a picture");
    // One link written before each character, and one before the whole name.
    const auto each = Links(a + "@86" + b + "@86" + c + "@86" + d + " " + a, rich);
    const auto once = Links(a + "@86" + b + c + d + " " + a, rich);
    Check(each.size() == 1 && each[0].number == 86 && each[0].x == 15 && each[0].end == 51 && once.size() == 1 &&
              once[0].x == 15 && once[0].end == 51,
          "links: both ways of writing one give the same place, with a little room before it");
    Check(Links("@1" + a + "@2" + b, rich).size() == 2 && Links(a, rich).empty() && Links("@1", rich).empty(),
          "links: two next to each other, none, one without text");
    const auto stops = Links("@1" + a + S(u8"\u3002") + b, rich);
    Check(stops.size() == 1 && stops[0].end == 12, "links: the end of a sentence ends one");
    Check(Measure("x @1" + a, rich) == 24 && Measure("@1" + a, rich) == 12 && Measure("x@1y", rich) == 12,
          "links: no room added after a blank, at the start of a line, or before a letter");
    Check(Lines(a + b + "@86" + c + "@86" + d, 40, rich) ==
              std::vector<std::string>({a + b, "@86" + c + "@86" + d}),
          "links: one is not broken when it fits on a line");
    v.clear();
    const std::string wide = "@86" + a + b + c + d;
    Lines(wide, 25, rich, &v);
    const auto rest = Links(std::string_view(wide).substr(v[1].begin), rich, v[1].linkAtStart);
    Check(v.size() == 2 && v[1].linkAtStart == 86 && rest.size() == 1 && rest[0].number == 86,
          "links: one wider than the line goes on as a link on the next");
    v.clear();
    Lines("@86" + a + b + S(u8"\u200b") + c + d, 25, rich, &v);
    Check(v.size() == 2 && v[1].linkAtStart == 86, "links: and with a character that cannot be seen at the break");
    Check(Measure("@", rich) == 0 && Measure("@-5" + a, rich) == Measure("-5" + a, rich) &&
              Measure("@99999999999999999999" + a, rich) == 12,
          "codes: '@' alone, before a minus, and before a very long number");
    const Line in = NextLine(a + b + c, 0, 50 + 24, kParagraphIndent, rich);
    Check(in.end == 6 && in.width == 24, "lines: an indent takes its room");

    Check(Shorten(a + b, 24, none) == a + b && Shorten(a + b + c, 35, none) == a + S(u8"\u2026") &&
              Shorten(a + b, 11, none).empty() && Shorten(a + b, 12, none) == S(u8"\u2026"),
          "shorten: an ellipsis where it does not fit");
    bool room = true;
    const std::string text = a + " Zeus " + b + c + S(u8"\u3002") + d;
    for (int w = 0; w < 140; ++w) {
        const std::string s = Shorten(text, w, none);
        room = room && Measure(s, none) <= w && Classify(s) != Kind::OneByte;
    }
    Check(room, "shorten: never wider than the room, never half a character");
}

void WriteFont(const char *name, const Bytes &f)
{
    if (std::FILE *o = std::fopen(name, "wb")) {
        std::fwrite(f.data(), 1, f.size(), o);
        std::fclose(o);
    }
}

void TestSet()
{
    CreateDirectoryA("test_cjk_tmp", nullptr);
    CreateDirectoryA("test_cjk_tmp\\fonts", nullptr);
    Bytes f = MakeFile(MakeGlyphs());
    FixSums(&f);
    WriteFont("test_cjk_tmp\\fonts\\a.ttf", f);
    WriteFont("test_cjk_tmp\\fonts\\b.ttf", f);
    const Bytes whole = f;
    f[f.size() / 2] ^= 1;
    WriteFont("test_cjk_tmp\\fonts\\bad.ttf", f);
    const std::string folder = "test_cjk_tmp\\";
    Check(!FontOf(Level::Side), "fonts: none before a language uses them");
    unsigned changes = Changes();
    Check(!UseFonts(folder, {"fonts/a.ttf", "", "fonts/bad.ttf", "fonts/b.ttf"}) && !FontOf(Level::Side) &&
              Changes() == changes && CountInLog("bad.ttf: the file is damaged") == 1,
          "fonts: one damaged file: none of the language's, one line in the log");
    Check(!UseFonts(folder, {"fonts/a.ttf", "", "", "fonts/b.ttf"}) &&
              !UseFonts(folder, {"fonts/none.ttf", "", "fonts/a.ttf", "fonts/b.ttf"}) &&
              !UseFonts(folder, {"../a.ttf", "", "fonts/a.ttf", "fonts/b.ttf"}),
          "fonts: one not named, not there, or outside the folder: none");
    Check(UseFonts(folder, {"fonts/a.ttf", "", "fonts/a.ttf", "fonts/b.ttf"}) && Changes() == changes + 1 &&
              FontOf(Level::Side) && FontOf(Level::Normal) == FontOf(Level::Side) &&
              FontOf(Level::Text)->GetLook().px == 16 && FontOf(Level::Title)->GetLook().bold &&
              FontOf(Level::Title)->GetLook().smooth,
          "fonts: the four sizes; without a 14 px font the 12 px one");
    Face *side = FontOf(Level::Side);
    const unsigned char *kept = side->Get(0x4e2d).mask;
    Check(!UseFonts(folder, {"fonts/bad.ttf", "", "fonts/a.ttf", "fonts/b.ttf"}) && FontOf(Level::Side) == side,
          "fonts: a language that cannot be used leaves the one in use");
    Check(UseFonts(folder, {"fonts/b.ttf", "fonts/a.ttf", "fonts/b.ttf", "fonts/b.ttf"}) &&
              FontOf(Level::Side) != side && FontOf(Level::Normal)->GetLook().px == 14,
          "fonts: another language's");
    UseNoFonts();
    Check(!FontOf(Level::Side) && side->Get(0x4e2d).mask == kept, "fonts: none again; what was drawn stays in memory");
    Check(UseFonts(folder, {"fonts/a.ttf", "", "fonts/a.ttf", "fonts/b.ttf"}) && FontOf(Level::Side) == side,
          "fonts: back to the first: the same ones, not loaded again");

    // Three files, each small enough, too large together.
    for (const char *n : {"1", "2", "3"}) {
        const std::string path = std::string("test_cjk_tmp\\fonts\\") + n + ".ttf";
        WriteFont(path.c_str(), whole);
        std::FILE *o = std::fopen(path.c_str(), "r+b");
        std::fseek(o, 22 * 1024 * 1024, SEEK_SET);
        std::fputc(0, o);
        std::fclose(o);
    }
    Check(!UseFonts(folder, {"fonts/1.ttf", "", "fonts/2.ttf", "fonts/3.ttf"}) && FontOf(Level::Side) == side &&
              CountInLog("too large together") == 1 &&
              UseFonts(folder, {"fonts/1.ttf", "", "fonts/2.ttf", "fonts/2.ttf"}),
          "fonts: the files of a language together over the limit: none");

    // A fault while drawing: the feature goes off, the call comes back, the fonts are gone for the callers.
    core::diag::Guarded(FontFeature(), [](void *) { *static_cast<volatile int *>(nullptr) = 1; }, nullptr);
    const Glyph g = side->Get(0x570b);
    Check(!FontOf(Level::Side) && !g.mask && g.advance == 12, "fonts: after an exception: off, nothing drawn");
    Pixels p;
    int x0, y0, x1, y1;
    Check(DrawLine(p.canvas, S(u8"\u4e2d\u570b"), 20, 30, Format(side, Codes::None, 1, 0), {0xFFFF, 0, 1, 1}) == 20 &&
              !p.Ink(&x0, &y0, &x1, &y1),
          "fonts: nor the characters of the line that are in memory");
    Check(!UseFonts(folder, {"fonts/a.ttf", "", "fonts/a.ttf", "fonts/b.ttf"}), "fonts: and not used again in this run");
    for (const char *n : {"a", "b", "bad", "1", "2", "3"}) {
        std::remove((std::string("test_cjk_tmp\\fonts\\") + n + ".ttf").c_str());
    }
    RemoveDirectoryA("test_cjk_tmp\\fonts");
    RemoveDirectoryA("test_cjk_tmp");
}

// ---- On real fonts ----

std::string ReadAll(const char *path)
{
    std::string s;
    if (std::FILE *f = std::fopen(path, "rb")) {
        char buffer[65536];
        size_t n;
        while ((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0) {
            s.append(buffer, n);
        }
        std::fclose(f);
    }
    return s;
}

std::unique_ptr<Face> OpenFace(const char *path, int level)
{
    std::string why;
    const auto file = FontFile::Read(path, &why);
    auto face = file ? Face::Make(file, LevelLook(static_cast<Level>(level)), &why) : nullptr;
    if (!face) {
        std::printf("%s: %s\n", path, why.c_str());
        std::exit(1);
    }
    return face;
}

double Now()
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return 1000.0 * static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
}

int Glyphs(char **a)
{
    auto face = OpenFace(a[0], std::atoi(a[1]));
    std::printf("rows %d %d\n", face->Rows().top, face->Rows().end);
    const std::string list = ReadAll(a[2]);
    for (char *p = const_cast<char *>(list.c_str()), *end; ; p = end) {
        const unsigned long c = std::strtoul(p, &end, 16);
        if (end == p) {
            return 0;
        }
        if (!face->Has(c)) {
            std::printf("%lx missing\n", c);
            continue;
        }
        const Glyph g = face->Get(c);
        std::printf("%lx %d %d %d %d %d ", c, g.advance, g.x, g.y, g.width, g.height);
        for (int i = 0; i < g.width * g.height; ++i) {
            std::printf("%02x", g.mask[i]);
        }
        std::printf("\n");
    }
}

int Every(char **a)
{
    auto face = OpenFace(a[0], std::atoi(a[1]));
    const unsigned char *box = face->Get(kBadByte).mask;
    int all = 0, refused = 0;
    double most = 0;
    const double t0 = Now();
    for (char32_t c = 1; c < 0x110000; ++c) {
        if (face->Has(c)) {
            const double t = Now();
            refused += face->Get(c).mask == box;
            most = std::max(most, Now() - t);
            ++all;
        }
    }
    std::printf("%d characters, %d refused; %.0f ms, the longest %.2f ms\n", all, refused, Now() - t0, most);
    return refused != 0;
}

int LinesOf(char **a)
{
    auto face = OpenFace(a[0], std::atoi(a[1]));
    const Format format(face.get(), Codes::None, 1, 0);
    const int room = std::atoi(a[2]);
    const std::string all = ReadAll(a[3]);
    for (size_t at = 0; at < all.size();) {
        const size_t end = std::min(all.find('\n', at), all.size());
        const std::string text = all.substr(at, end - at);
        at = end + 1;
        std::printf("%d", Measure(text, format));
        std::vector<Line> lines;
        Lines(text, room, format, &lines);
        for (const Line &l : lines) {
            std::printf(" %d", l.width);
        }
        std::printf("\n");
    }
    return 0;
}

// Changes bytes of a real font, in the tables that say where things are and in the outlines, puts the checksums right
// and draws with it. Passing: it comes back, whatever is drawn.
int Damage(char **a)
{
    const std::string file = ReadAll(a[0]);
    const Look look = LevelLook(static_cast<Level>(std::atoi(a[1])));
    unsigned seed = static_cast<unsigned>(std::atoi(a[2]));
    const int rounds = std::atoi(a[3]);
    const auto next = [&](unsigned n) {
        seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
        return seed % n;
    };
    const Bytes whole(file.begin(), file.end());
    const char *tags[] = {"cmap", "loca", "glyf", "CFF ", "hmtx", "head", "hhea", "maxp"};
    std::vector<size_t> entries;
    for (unsigned i = 0; i < static_cast<unsigned>(whole[4] << 8 | whole[5]); ++i) {
        for (const char *t : tags) {
            if (std::memcmp(whole.data() + 12 + 16 * i, t, 4) == 0) {
                entries.push_back(12 + 16 * i);
            }
        }
    }
    int refused = 0, noFace = 0, faults = 0, drawn = 0;
    double longest = 0;
    Bytes f = whole;
    for (int round = 0; round < rounds; ++round) {
        const size_t e = entries[next(static_cast<unsigned>(entries.size()))];
        const uint32_t at = Get32(whole, e + 8), size = Get32(whole, e + 12);
        std::vector<size_t> changed;
        for (unsigned i = 0, n = 1 + next(next(2) ? 4 : 2000); i < n; ++i) {
            // Half of them in the first bytes, where the counts and offsets are.
            const size_t where = at + next(next(2) ? std::min<uint32_t>(size, 200) : size);
            f[where] = static_cast<unsigned char>(next(3) == 0 ? 0xFF : next(256));
            changed.push_back(where);
        }
        const double t0 = Now();
        std::string why;
        // The checksums would refuse nearly every one: they are left out, for what is behind them.
        const auto font = FontFile::FromMemory(f.data(), f.size(), &why, false);
        FontFeature().off.store(false);
        auto face = font ? Face::Make(font, look, &why) : nullptr;
        if (!font) {
            ++refused;
        }
        else if (!face) {
            ++noFace;
        }
        else {
            for (int i = 0; i < 300 && !FontFeature().off.load(); ++i) {
                const char32_t c = i < 100 ? 0x20 + i : 0x4E00 + next(0x5000);
                const Glyph g = face->Get(c);
                drawn += g.width > 0;
                unsigned sum = 0;
                for (int k = 0; k < g.width * g.height; ++k) {
                    sum += g.mask[k];
                }
                if (g.width && (g.width > 5 * look.px || sum == 1)) {
                    std::printf("an impossible picture\n");
                    return 1;
                }
            }
        }
        faults += FontFeature().off.load();
        longest = std::max(longest, Now() - t0);
        for (const size_t c : changed) {
            f[c] = whole[c];
        }
    }
    std::printf("%d rounds: %d files refused, %d fonts refused, %d stopped by the guard, %d pictures drawn, longest "
                "round %.0f ms\n",
                rounds, refused, noFace, faults, drawn, longest);
    return 0;
}

void UseReal(char **a)
{
    if (!UseFonts(a[0], {a[1], a[2], a[3], a[4]})) {
        std::printf("the fonts cannot be used; see test_cjk.log\n");
        std::exit(1);
    }
}

// Sample sentences of our own.
const char8_t *kSampleTitle = u8"\u6d77\u6e2f\u8207\u795e\u6bbf 2467";
const char8_t *kSampleText =
    u8"\u4e00\u6574\u5e74\u7684\u8c50\u6536\u4e4b\u5f8c\uff0c\u5009\u5eab\u5df2\u7d93\u88dd\u4e0d\u4e0b\u4e86\u3002"
    u8"\u5e02\u6c11\u5e0c\u671b\u4f60\u84cb\u4e00\u5ea7 Athena \u7684\u795e\u6bbf\uff08\u81f3\u5c11 12 "
    u8"\u6839\u5713\u67f1\uff09\uff0c\u4e26\u6253\u901a\u5230\u6d77\u6e2f\u7684\u9053\u8def\uff1b\u8acb\u898b"
    u8"@17\u795e\u6bbf \u8207@20\u6d77@20\u6e2f \u3002@P\u300c\u98a8\u5411\u5c0d\u4e86\uff0c\u5c31\u51fa\u822a\uff01"
    u8"\u300d\u8239\u9577\u8aaa\u3002";
const char8_t *kSampleNormal = u8"\u8cbf\u6613\u7ad9\uff1a\u51fa\u53e3 13 \u5927\u7406\u77f3\uff0c100% \u901f\u5ea6";
const char8_t *kSampleSide = u8"\u4eba\u53e3 1,250\u3000\u5931\u696d 8%";
const char8_t *kSampleMissing = u8"\u6c92\u6709\u9019\u500b\u5b57\uff1a\U0001F600\u3002";

void WriteBmp(const char *path, const std::vector<uint16_t> &p, int w, int h, int scale)
{
    std::FILE *f = std::fopen(path, "wb");
    if (!f) {
        return;
    }
    const int stride = (w * scale * 3 + 3) / 4 * 4, size = stride * h * scale;
    BITMAPFILEHEADER fh{0x4D42, static_cast<DWORD>(54 + size), 0, 0, 54};
    BITMAPINFOHEADER ih{40, w * scale, h * scale, 1, 24, 0, static_cast<DWORD>(size), 0, 0, 0, 0};
    std::fwrite(&fh, 14, 1, f);
    std::fwrite(&ih, 40, 1, f);
    std::vector<unsigned char> row(stride);
    for (int y = h * scale - 1; y >= 0; --y) {
        for (int x = 0; x < w * scale; ++x) {
            const unsigned c = p[static_cast<size_t>(y / scale) * w + x / scale];
            row[3 * x] = static_cast<unsigned char>((c & 31) * 255 / 31);
            row[3 * x + 1] = static_cast<unsigned char>((c >> 5 & 63) * 255 / 63);
            row[3 * x + 2] = static_cast<unsigned char>((c >> 11) * 255 / 31);
        }
        std::fwrite(row.data(), 1, stride, f);
    }
    std::fclose(f);
}

uint16_t Rgb(int r, int g, int b)
{
    return static_cast<uint16_t>(r >> 3 << 11 | g >> 2 << 5 | b >> 3);
}

int Sheet(char **a)
{
    UseReal(a + 1);
    constexpr int kW = 420, kH = 246;
    std::vector<uint16_t> p(kW * kH, Rgb(30, 120, 165));
    Canvas canvas(p.data(), kW, kW, kH);
    const Style light{Rgb(197, 238, 255), Rgb(8, 32, 49), -1, -1}, link{Rgb(255, 230, 120), Rgb(8, 32, 49), -1, -1},
        dark{Rgb(16, 40, 74), Rgb(130, 200, 235), 1, 1};
    const OriginalRows common{-3, 11, -1, 11}, title{-2, 24, 1, 25};
    const auto line = [&](Level level, const std::string &text, int x, int y, const Style &s, const OriginalRows &r) {
        Face *face = FontOf(level);
        return DrawLine(canvas, text, x, y + Baseline(r, face->Rows(), s.HasEdge()), Format(face, Codes::None, s.edgeX, 6),
                        s);
    };
    line(Level::Title, S(kSampleTitle), 12, 10, dark, title);
    int y = 50;
    Face *face = FontOf(Level::Text);
    const Format format(face, Codes::Rich, light.edgeX, 6);
    const std::string text = S(kSampleText);
    int linkAt = kNoLink, indent = 0;
    for (size_t at = 0;; y += 20) {
        const Line l = NextLine(text, at, 390, indent, format, linkAt);
        DrawLine(canvas, std::string_view(text).substr(l.begin, l.end - l.begin), 12 + indent,
                 y + Baseline(common, face->Rows(), true), format, light, &link, l.linkAtStart);
        if (l.stop == Stop::End) {
            break;
        }
        at = l.next;
        linkAt = l.linkAtNext;
        indent = l.stop == Stop::Paragraph ? kParagraphIndent : 0;
    }
    y += 30;
    // A button around the text, its frame where the middle of the letters is.
    const int width = Measure(S(kSampleNormal), Format(FontOf(Level::Normal), Codes::None, dark.edgeX, 6));
    for (int by = y - 5; by < y + 15; ++by) {
        for (int bx = 12; bx < 12 + width + 20; ++bx) {
            p[by * kW + bx] = by == y - 5 || by == y + 14 ? Rgb(20, 70, 110) : Rgb(74, 160, 210);
        }
    }
    line(Level::Normal, S(kSampleNormal), 22, y, dark, common);
    y += 28;
    for (const Style &s : {light, dark}) {
        line(Level::Side, S(kSampleSide), 12, y, s, common);
        line(Level::Normal, S(kSampleSide), 220, y, s, common);
        y += 18;
    }
    line(Level::Normal, S(kSampleMissing), 12, y, light, common);
    y += 18;
    line(Level::Side, Shorten(S(kSampleText), 200, Format(FontOf(Level::Side), Codes::None, -1, 6)), 12, y, light, common);
    std::printf("the last line's y: %d of %d\n", y, kH);
    WriteBmp(a[0], p, kW, kH, 1);
    WriteBmp((std::string(a[0]) + "_3x.bmp").c_str(), p, kW, kH, 3);
    return 0;
}

int Time(char **a)
{
    double t = Now();
    UseReal(a);
    std::printf("the four fonts loaded: %.1f ms\n", Now() - t);
    std::string page; // 1,000 different characters, a full message window and more
    for (int i = 0; i < 1000; ++i) {
        page += Utf8(0x4E00 + i * 7);
        if (i % 20 == 19) {
            page += S(u8"\uff0c");
        }
    }
    std::vector<uint16_t> pixels(640 * 2000);
    const Canvas canvas(pixels.data(), 640, 640, 2000);
    for (int level = 0; level < kLevels; ++level) {
        Face *face = FontOf(static_cast<Level>(level));
        const Format format(face, Codes::Rich, 1, 6);
        double lay[2], draw[2];
        for (int round = 0; round < 2; ++round) {
            t = Now();
            std::vector<Line> lines;
            Lines(page, 448, format, &lines);
            lay[round] = Now() - t;
            t = Now();
            int y = 30;
            for (const Line &l : lines) {
                DrawLine(canvas, std::string_view(page).substr(l.begin, l.end - l.begin), 5, y, format,
                         {0xFFFF, 0, 1, 1});
                y += 20;
            }
            draw[round] = Now() - t;
        }
        std::printf("%d px, 1,000 characters: lines %.2f ms, again %.2f ms; drawn %.1f ms, again %.2f ms; %u KB kept\n",
                    face->GetLook().px, lay[0], lay[1], draw[0], draw[1],
                    static_cast<unsigned>(face->CachedBytes() / 1024));
    }
    return 0;
}

} // namespace

int main(int argc, char **argv)
{
    core_log_close();
    std::remove("test_cjk.log");
    core_log_open(GetModuleHandleW(nullptr), "test_cjk.log");
    core::diag::InstallExceptionLog();
    const std::string mode = argc > 1 ? argv[1] : "";
    const struct {
        const char *name;
        int arguments;
        int (*run)(char **);
    } modes[] = {{"glyphs", 3, &Glyphs}, {"lines", 4, &LinesOf}, {"every", 2, &Every}, {"damage", 4, &Damage}, {"sheet", 6, &Sheet},
                 {"time", 5, &Time}};
    for (const auto &m : modes) {
        if (mode == m.name && argc == 2 + m.arguments) {
            return m.run(argv + 2);
        }
    }
    if (argc > 1) {
        std::printf("unknown arguments\n");
        return 2;
    }
    TestUtf8();
    TestNames();
    TestFile();
    TestFace();
    TestPrograms();
    TestShades();
    TestBaseline();
    TestDraw();
    TestLines();
    TestCodes();
    TestSet(); // last: it switches the feature off
    std::printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
