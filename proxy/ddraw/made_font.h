// For the offline tests: a TrueType font made in memory (rectangles for letters), so that every pixel is known.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace made_font {

using Bytes = std::vector<unsigned char>;

inline std::string S(const char8_t *s)
{
    return reinterpret_cast<const char *>(s);
}

inline std::string Utf8(char32_t c)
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

inline void Put16(Bytes *b, unsigned v)
{
    b->push_back(static_cast<unsigned char>(v >> 8));
    b->push_back(static_cast<unsigned char>(v));
}
inline void Put32(Bytes *b, uint32_t v)
{
    Put16(b, v >> 16);
    Put16(b, v & 0xFFFF);
}
inline void Set16(Bytes *b, size_t at, unsigned v)
{
    (*b)[at] = static_cast<unsigned char>(v >> 8);
    (*b)[at + 1] = static_cast<unsigned char>(v);
}
inline void Set32(Bytes *b, size_t at, uint32_t v)
{
    Set16(b, at, v >> 16);
    Set16(b, at + 2, v & 0xFFFF);
}
inline uint32_t Get32(const Bytes &b, size_t at)
{
    return static_cast<uint32_t>(b[at]) << 24 | b[at + 1] << 16 | b[at + 2] << 8 | b[at + 3];
}

inline uint32_t Sum(const Bytes &b, size_t at, size_t size, bool head)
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
inline Bytes Box(int x0, int y0, int x1, int y1)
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
inline Bytes Parts(const std::vector<int> &children, unsigned flags = 2)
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

inline Made MakeGlyphs()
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
inline Bytes MakeFile(const Made &m, bool map12 = true, std::map<std::string, Bytes> replace = {})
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
inline void FixSums(Bytes *f)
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

inline size_t EntryOf(const Bytes &f, const char *tag)
{
    for (size_t e = 12;; e += 16) {
        if (std::memcmp(f.data() + e, tag, 4) == 0) {
            return e;
        }
    }
}

inline void WriteFont(const char *name, const Bytes &f)
{
    if (std::FILE *o = std::fopen(name, "wb")) {
        std::fwrite(f.data(), 1, f.size(), o);
        std::fclose(o);
    }
}

} // namespace made_font
