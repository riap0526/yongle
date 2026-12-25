// See font_file.h.
#include "core/lang/cjk/font_file.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <iterator>

namespace core::lang::cjk {
namespace {

constexpr int kMaxTables = 64;
constexpr int kMaxPartDepth = 5; // a glyph made of glyphs made of glyphs ...

std::string Text(const char *format, unsigned long a = 0, unsigned long b = 0)
{
    char buffer[200];
    std::snprintf(buffer, sizeof(buffer), format, a, b);
    return buffer;
}

} // namespace

bool FontNameUsable(std::string_view name)
{
    if (name.empty() || name.size() > 200) {
        return false;
    }
    size_t start = 0;
    for (size_t i = 0; i <= name.size(); ++i) {
        const char c = i < name.size() ? name[i] : '/';
        if (c == '/' || c == '\\') {
            const std::string_view part = name.substr(start, i - start);
            // A part that ends in a dot or a space is another name for Windows (".. " is ".."); this also keeps out
            // "." and "..".
            if (part.empty() || part.back() == '.' || part.back() == ' ') {
                return false;
            }
            start = i + 1;
        }
        else if (static_cast<unsigned char>(c) < 0x20 || std::strchr(":*?\"<>|", c)) {
            return false;
        }
    }
    return true;
}

FontFile::~FontFile()
{
    if (region_) {
        VirtualFree(region_, 0, MEM_RELEASE);
    }
}

std::shared_ptr<const FontFile> FontFile::Read(const std::string &path, std::string *why)
{
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) {
        *why = "the file is missing or cannot be opened";
        return nullptr;
    }
    std::shared_ptr<const FontFile> font;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size <= 0) {
        *why = "the file is empty";
    }
    else if (static_cast<size_t>(size) > kMaxFontBytes) {
        *why = Text("the file is too large (%lu bytes, at most %lu)", size, kMaxFontBytes);
    }
    else {
        const std::unique_ptr<unsigned char[]> bytes(new (std::nothrow) unsigned char[size]);
        if (!bytes) {
            *why = "not enough memory";
        }
        else if (std::fread(bytes.get(), 1, size, f) != static_cast<size_t>(size)) {
            *why = "the file cannot be read to its end";
        }
        else {
            font = FromMemory(bytes.get(), size, why);
        }
    }
    std::fclose(f);
    return font;
}

std::shared_ptr<const FontFile> FontFile::FromMemory(const unsigned char *data, size_t size, std::string *why,
                                                     bool checksums)
{
    if (size == 0 || size > kMaxFontBytes) {
        *why = "the file is empty or too large";
        return nullptr;
    }
    const std::shared_ptr<FontFile> font(new (std::nothrow) FontFile);
    if (!font) {
        *why = "not enough memory";
        return nullptr;
    }
    constexpr size_t kPage = 4096;
    const size_t room = (size + kPage - 1) / kPage * kPage;
    font->region_ = static_cast<unsigned char *>(VirtualAlloc(nullptr, room + kPage, MEM_RESERVE, PAGE_NOACCESS));
    if (!font->region_ || !VirtualAlloc(font->region_, room, MEM_COMMIT, PAGE_READWRITE)) {
        *why = "not enough memory";
        return nullptr;
    }
    font->data_ = font->region_ + room - size;
    font->size_ = size;
    std::memcpy(font->data_, data, size);
    DWORD old;
    VirtualProtect(font->region_, room, PAGE_READONLY, &old);
    if (!font->Check(why, checksums)) {
        return nullptr;
    }
    return font;
}

bool FontFile::FindTables(std::string *why, bool checksums)
{
    const uint32_t version = U32(0);
    if (size_ < 12 || (version != 0x00010000 && version != 0x4F54544F /* OTTO */ && version != 0x74727565 /* true */)) {
        *why = version == 0x74746366 /* ttcf */ ? "a font collection (.ttc); a single font is needed"
                                                : "not a TrueType or OpenType font";
        return false;
    }
    const unsigned count = U16(4);
    if (count == 0 || count > kMaxTables || 12 + 16 * count > size_) {
        *why = "its table directory is damaged";
        return false;
    }
    unsigned seen = 0; // which of the wanted ones
    for (unsigned i = 0; i < count; ++i) {
        const size_t entry = 12 + 16 * i;
        const uint32_t tag = U32(entry);
        const Table t{U32(entry + 8), U32(entry + 12)};
        if (t.offset > size_ || t.size > size_ - t.offset) {
            *why = Text("the file is cut off or damaged (table %lu of %lu is outside it)", i + 1, count);
            return false;
        }
        if (checksums) {
            uint32_t sum = 0;
            for (uint32_t k = 0; k < t.size; k += 4) {
                for (uint32_t b = 0; b < 4; ++b) {
                    sum += k + b < t.size ? static_cast<uint32_t>(data_[t.offset + k + b]) << (24 - 8 * b) : 0;
                }
            }
            if (tag == 0x68656164 /* head */) {
                sum -= t.size >= 12 ? U32(t.offset + 8) : 0; // the whole file's sum is not part of the table's
            }
            if (sum != U32(entry + 4)) {
                *why = Text("the file is damaged (the checksum of table %lu of %lu is wrong)", i + 1, count);
                return false;
            }
        }
        const struct {
            uint32_t tag;
            Table *to;
        } wanted[] = {{0x43464620, &cff_}, {0x676C7966, &glyf_}, {0x6C6F6361, &loca_}, {0x686D7478, &hmtx_},
                      {0x68656164, &head_}, {0x68686561, &hhea_}, {0x6D617870, &maxp_}, {0x636D6170, &cmap_}};
        for (unsigned w = 0; w < std::size(wanted); ++w) {
            if (wanted[w].tag == tag) {
                if (seen >> w & 1) {
                    *why = "its table directory is damaged (a table twice)";
                    return false;
                }
                seen |= 1u << w;
                *wanted[w].to = t;
            }
        }
    }
    return true;
}

bool FontFile::Check(std::string *why, bool checksums)
{
    if (!FindTables(why, checksums)) {
        return false;
    }
    if (head_.size < 54 || hhea_.size < 36 || maxp_.size < 6 || !hmtx_.size || !cmap_.size ||
        !(cff_.size || (glyf_.size && loca_.size))) {
        *why = "a table is missing or too short";
        return false;
    }
    if (glyf_.size) {
        cff_ = Table{}; // both: one is enough
    }
    glyphCount_ = static_cast<int>(U16(maxp_.offset + 4));
    unitsPerEm_ = static_cast<int>(U16(head_.offset + 18));
    advances_ = static_cast<int>(U16(hhea_.offset + 34));
    const uint32_t locaFormat = U16(head_.offset + 50);
    longLoca_ = locaFormat == 1;
    if (glyphCount_ < 1 || unitsPerEm_ < 16 || unitsPerEm_ > 16384 || advances_ < 1 || advances_ > glyphCount_ ||
        hmtx_.size < 4u * advances_ + 2u * (glyphCount_ - advances_)) {
        *why = "its sizes do not fit together";
        return false;
    }
    if (!cff_.size && (locaFormat > 1 || loca_.size < (glyphCount_ + 1u) * (longLoca_ ? 4 : 2))) {
        *why = "its glyph index is damaged";
        return false;
    }
    if (!ChooseMap()) {
        *why = "it has no Unicode character map of a known kind";
        return false;
    }
    return true;
}

// The character map: format 12 (every plane) when there is one, else format 4 (up to U+FFFF).
bool FontFile::ChooseMap()
{
    const unsigned count = U16(cmap_.offset + 2);
    const size_t end = static_cast<size_t>(cmap_.offset) + cmap_.size;
    for (unsigned i = 0; i < count && cmap_.offset + 4 + 8 * (i + 1) <= end; ++i) {
        const size_t record = cmap_.offset + 4 + 8 * i;
        const uint32_t platform = U16(record), encoding = U16(record + 2), offset = U32(record + 4);
        const bool unicode = (platform == 3 && (encoding == 1 || encoding == 10)) || (platform == 0 && encoding != 5);
        if (!unicode || offset >= cmap_.size || cmap_.size - offset < 16) {
            continue;
        }
        const size_t at = cmap_.offset + offset;
        const int format = static_cast<int>(U16(at));
        if (format == 12 && U32(at + 12) <= (end - at - 16) / 12) {
            map_ = at;
            mapFormat_ = 12;
        }
        else if (format == 4 && mapFormat_ != 12 && 16 + 4 * static_cast<size_t>(U16(at + 6)) <= end - at) {
            map_ = at;
            mapFormat_ = 4;
        }
    }
    return mapFormat_ != 0;
}

int FontFile::Glyph(char32_t c) const
{
    uint32_t glyph = 0;
    if (mapFormat_ == 12) {
        uint32_t low = 0, high = U32(map_ + 12);
        while (low < high) {
            const uint32_t middle = low + (high - low) / 2;
            const size_t group = map_ + 16 + 12 * static_cast<size_t>(middle);
            if (c < U32(group)) {
                high = middle;
            }
            else if (c > U32(group + 4)) {
                low = middle + 1;
            }
            else {
                glyph = U32(group + 8) + (c - U32(group));
                break;
            }
        }
    }
    else if (c <= 0xFFFF) {
        const uint32_t segments = U16(map_ + 6) / 2;
        const size_t ends = map_ + 14, starts = ends + 2 * segments + 2;
        uint32_t low = 0, high = segments;
        while (low < high) { // the first segment that ends at c or later
            const uint32_t middle = low + (high - low) / 2;
            if (U16(ends + 2 * middle) < c) {
                low = middle + 1;
            }
            else {
                high = middle;
            }
        }
        if (low < segments && U16(starts + 2 * low) <= c) {
            const uint32_t delta = U16(starts + 2 * segments + 2 * low);
            const size_t rangeAt = starts + 4 * static_cast<size_t>(segments) + 2 * low;
            const uint32_t range = U16(rangeAt);
            if (range == 0) {
                glyph = (c + delta) & 0xFFFF;
            }
            else {
                const size_t entry = rangeAt + range + 2 * (c - U16(starts + 2 * low));
                const uint32_t v = entry + 2 <= static_cast<size_t>(cmap_.offset) + cmap_.size ? U16(entry) : 0;
                glyph = v ? (v + delta) & 0xFFFF : 0;
            }
        }
    }
    return glyph < static_cast<uint32_t>(glyphCount_) ? static_cast<int>(glyph) : 0;
}

int FontFile::Advance(int glyph) const
{
    if (glyph < 0 || glyph >= glyphCount_) {
        return 0;
    }
    return static_cast<int>(U16(hmtx_.offset + 4u * (glyph < advances_ ? glyph : advances_ - 1)));
}

bool FontFile::GlyphData(int glyph, uint32_t *offset, uint32_t *size) const
{
    if (glyph < 0 || glyph >= glyphCount_) {
        return false;
    }
    const uint32_t from = longLoca_ ? U32(loca_.offset + 4u * glyph) : 2 * U16(loca_.offset + 2u * glyph);
    const uint32_t to = longLoca_ ? U32(loca_.offset + 4u * glyph + 4) : 2 * U16(loca_.offset + 2u * glyph + 2);
    if (from > to || to > glyf_.size) {
        return false;
    }
    *offset = glyf_.offset + from;
    *size = to - from;
    return true;
}

bool FontFile::OutlineUsable(int glyph) const
{
    if (glyph < 0 || glyph >= glyphCount_) {
        return false;
    }
    Total total;
    return cff_.size || WalkOutline(glyph, 0, &total);
}

// Reads a glyph's outline the way stb_truetype does, with every step inside the glyph's own bytes.
bool FontFile::WalkOutline(int glyph, int depth, Total *total) const
{
    uint32_t at, size;
    if (depth > kMaxPartDepth || !GlyphData(glyph, &at, &size)) {
        return false;
    }
    if (size == 0) {
        return true; // a blank
    }
    if (size < 10) {
        return false;
    }
    const uint32_t end = at + size;
    const int contours = static_cast<int16_t>(U16(at));
    uint32_t p = at + 10;
    if (contours >= 0) {
        if (contours == 0) {
            return true;
        }
        if (2u * contours + 2 > end - p) {
            return false;
        }
        int last = -1, before = -1; // the last point, and the one the contour before ends with
        for (int i = 0; i < contours; ++i, p += 2) {
            const int stop = static_cast<int>(U16(p));
            if (stop <= last) {
                return false;
            }
            before = last;
            last = stop;
        }
        const int count = last + 1;
        total->points += count;
        if (total->points > kMaxPoints) {
            return false;
        }
        p += 2 + U16(p); // the instructions
        uint32_t coordinates = 0;
        bool onCurve = true;
        for (int i = 0; i < count;) {
            if (p >= end) {
                return false;
            }
            const unsigned flags = data_[p++];
            int repeat = 1;
            if (flags & 8) {
                if (p >= end) {
                    return false;
                }
                repeat += data_[p++];
            }
            if (repeat > count - i) {
                return false;
            }
            onCurve = flags & 1;
            const uint32_t x = (flags & 2) ? 1 : (flags & 16) ? 0 : 2;
            const uint32_t y = (flags & 4) ? 1 : (flags & 32) ? 0 : 2;
            coordinates += repeat * (x + y);
            i += repeat;
        }
        // stb_truetype looks at the point after one off the curve that starts a contour, so it must not be the last.
        return p <= end && coordinates <= end - p && (onCurve || last - before > 1);
    }
    if (contours != -1) {
        return false;
    }
    while (++total->parts <= kMaxParts) {
        if (end - p < 4) {
            return false;
        }
        const uint32_t flags = U16(p), child = U16(p + 2);
        uint32_t need = 4 + ((flags & 1) ? 4 : 2);
        need += (flags & 8) ? 2 : (flags & 0x40) ? 4 : (flags & 0x80) ? 8 : 0;
        // Offsets by matching points (bit 1 clear) are not supported by stb_truetype.
        if (!(flags & 2) || need > end - p || !WalkOutline(static_cast<int>(child), depth + 1, total)) {
            return false;
        }
        p += need;
        if (!(flags & 0x20)) {
            return true;
        }
    }
    return false;
}

} // namespace core::lang::cjk
