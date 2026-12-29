// The larger cities' save file: see svx.h.
#include "core/save/svx.h"

#include <cstring>

extern "C" {
#include "core/zip.h" // Julius's PKWARE DCL compressor and decompressor (third_party/julius)
}

namespace core::save::svx {
namespace {

void Put16(std::vector<unsigned char> &v, size_t at, uint32_t x)
{
    v[at] = static_cast<unsigned char>(x);
    v[at + 1] = static_cast<unsigned char>(x >> 8);
}

void Put32(std::vector<unsigned char> &v, size_t at, uint32_t x)
{
    for (int i = 0; i < 4; ++i) {
        v[at + i] = static_cast<unsigned char>(x >> (8 * i));
    }
}

uint32_t Get16(const unsigned char *p)
{
    return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8;
}

uint32_t Get32(const unsigned char *p)
{
    return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
           static_cast<uint32_t>(p[3]) << 24;
}

Check Damaged(std::string *why, const std::string &text)
{
    if (why) {
        *why = text;
    }
    return Check::Damaged;
}

// The most sections a file may have: far more than a game writes (one per 4000 records of five tables, two more).
constexpr uint32_t kMostSections = 4096;

} // namespace

uint32_t Crc32(const void *data, size_t size)
{
    static uint32_t table[256];
    static bool made = false; // the same values whichever thread makes them first
    if (!made) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
            }
            table[i] = c;
        }
        made = true;
    }
    uint32_t c = 0xffffffffu;
    const unsigned char *p = static_cast<const unsigned char *>(data);
    for (size_t i = 0; i < size; ++i) {
        c = table[(c ^ p[i]) & 0xff] ^ (c >> 8);
    }
    return c ^ 0xffffffffu;
}

bool Implode(const unsigned char *in, int inLength, unsigned char *out, int *outLength)
{
    return zip_compress(in, inLength, out, outLength) != 0;
}

Section Pack(Kind kind, uint32_t table, uint32_t recordSize, uint32_t first, const unsigned char *data, size_t size,
             Compress_fn compress)
{
    Section s;
    s.kind = kind;
    s.table = table;
    s.recordSize = recordSize;
    s.first = first;
    s.unpacked = static_cast<uint32_t>(size);
    if (compress && size > 0 && size < 0x7fffffff) {
        s.stored.resize(size);
        int length = static_cast<int>(size);
        if (compress(data, static_cast<int>(size), s.stored.data(), &length) && length > 0 &&
            static_cast<size_t>(length) < size) {
            s.stored.resize(static_cast<size_t>(length));
            s.packing = Packing::Implode;
            return s;
        }
    }
    s.packing = Packing::Raw;
    s.stored.assign(data, data + size);
    return s;
}

std::vector<unsigned char> Build(const char (&mark)[kMarkSize + 1], const Header &header,
                                 const std::vector<Section> &sections)
{
    const size_t headerLength = kFixedHeader + kSectionEntry * sections.size() + 4;
    size_t total = headerLength;
    for (const Section &s : sections) {
        total += s.stored.size();
    }
    std::vector<unsigned char> v(total, 0);
    Put32(v, 0, 0);
    std::memcpy(v.data() + 4, mark, kMarkSize);
    Put16(v, 12, kFormat);
    Put16(v, 14, kFormat);
    Put32(v, 16, static_cast<uint32_t>(headerLength));
    Put32(v, 20, header.flags);
    for (int i = 0; i < 3; ++i) {
        Put32(v, 24 + 4 * i, header.limits[i]);
        Put32(v, 36 + 4 * i, header.highest[i]);
    }
    Put32(v, 48, static_cast<uint32_t>(sections.size()));
    size_t at = headerLength;
    for (size_t i = 0; i < sections.size(); ++i) {
        const Section &s = sections[i];
        const size_t e = kFixedHeader + kSectionEntry * i;
        Put16(v, e, static_cast<uint32_t>(s.kind));
        Put16(v, e + 2, static_cast<uint32_t>(s.packing));
        Put32(v, e + 4, static_cast<uint32_t>(at));
        Put32(v, e + 8, static_cast<uint32_t>(s.stored.size()));
        Put32(v, e + 12, s.unpacked);
        Put32(v, e + 16, Crc32(s.stored.data(), s.stored.size()));
        Put32(v, e + 20, s.table);
        Put32(v, e + 24, s.recordSize);
        Put32(v, e + 28, s.first);
        if (!s.stored.empty()) {
            std::memcpy(v.data() + at, s.stored.data(), s.stored.size());
        }
        at += s.stored.size();
    }
    Put32(v, headerLength - 4, Crc32(v.data(), headerLength - 4));
    return v;
}

bool IsOurs(const unsigned char *data, size_t size, const char (&mark)[kMarkSize + 1])
{
    return data && size >= 4 + kMarkSize && Get32(data) == 0 && std::memcmp(data + 4, mark, kMarkSize) == 0;
}

Check Parse(const unsigned char *data, size_t size, const char (&mark)[kMarkSize + 1], File *out, std::string *why)
{
    return ParseHeader(data, size, size, mark, out, why, true);
}

Check ParseHeader(const unsigned char *data, size_t have, uint64_t fileSize, const char (&mark)[kMarkSize + 1],
                  File *out, std::string *why, bool sections)
{
    const size_t size = have;
    if (!IsOurs(data, size, mark)) {
        if (why) {
            *why = "not this format";
        }
        return Check::NotOurs;
    }
    if (size < kFixedHeader + 4) {
        return Damaged(why, "shorter than the header");
    }
    File f;
    f.format = static_cast<uint16_t>(Get16(data + 12));
    f.oldestReader = static_cast<uint16_t>(Get16(data + 14));
    const uint32_t headerLength = Get32(data + 16), count = Get32(data + 48);
    if (count > kMostSections || headerLength != kFixedHeader + kSectionEntry * count + 4 || headerLength > size) {
        return Damaged(why, "the header's length does not match its sections or the file");
    }
    if (Get32(data + headerLength - 4) != Crc32(data, headerLength - 4)) {
        return Damaged(why, "the header's CRC32 does not match");
    }
    if (f.oldestReader > kFormat) {
        if (why) {
            *why = "format " + std::to_string(f.format) + " needs a reader of format " + std::to_string(f.oldestReader) +
                   " or newer (this one reads " + std::to_string(kFormat) + ")";
        }
        return Check::Newer;
    }
    f.header.flags = Get32(data + 20);
    for (int i = 0; i < 3; ++i) {
        f.header.limits[i] = Get32(data + 24 + 4 * i);
        f.header.highest[i] = Get32(data + 36 + 4 * i);
    }
    uint64_t next = headerLength;
    for (uint32_t i = 0; i < count; ++i) {
        const unsigned char *e = data + kFixedHeader + kSectionEntry * i;
        SectionView s;
        s.kind = static_cast<Kind>(Get16(e));
        s.packing = static_cast<Packing>(Get16(e + 2));
        const uint32_t offset = Get32(e + 4);
        s.size = Get32(e + 8);
        s.unpacked = Get32(e + 12);
        const uint32_t crc = Get32(e + 16);
        s.table = Get32(e + 20);
        s.recordSize = Get32(e + 24);
        s.first = Get32(e + 28);
        const std::string which = "section " + std::to_string(i);
        if (offset != next || static_cast<uint64_t>(offset) + s.size > fileSize) {
            return Damaged(why, which + " is not where the table says, or the file is cut short");
        }
        if (s.packing != Packing::Raw && s.packing != Packing::Implode) {
            return Damaged(why, which + " has an unknown packing");
        }
        if (s.packing == Packing::Raw && s.size != s.unpacked) {
            return Damaged(why, which + " is stored as it is but its two lengths differ");
        }
        if (s.kind == Kind::Records && (s.recordSize == 0 || s.unpacked % s.recordSize != 0)) {
            return Damaged(why, which + " is not a whole number of records");
        }
        s.data = sections ? data + offset : nullptr;
        if (sections && Crc32(s.data, s.size) != crc) {
            return Damaged(why, which + "'s CRC32 does not match");
        }
        next = static_cast<uint64_t>(offset) + s.size;
        f.sections.push_back(s);
    }
    if (next != fileSize || (sections && fileSize != size)) {
        return Damaged(why, "the file is longer than its sections");
    }
    if (out) {
        *out = std::move(f);
    }
    return Check::Ok;
}

bool Unpack(const SectionView &s, std::vector<unsigned char> *out, std::string *why)
{
    out->clear();
    if (s.unpacked > kMostUnpacked || (s.packing == Packing::Raw ? s.size != s.unpacked : s.unpacked == 0) ||
        s.size > 0x7fffffff) {
        if (why) {
            *why = "a section of an impossible length";
        }
        return false;
    }
    out->assign(s.unpacked, 0);
    if (s.packing == Packing::Raw) {
        if (s.size) {
            std::memcpy(out->data(), s.data, s.size);
        }
        return true;
    }
    int got = static_cast<int>(s.unpacked);
    if (!zip_decompress(s.data, static_cast<int>(s.size), out->data(), &got) || got != static_cast<int>(s.unpacked)) {
        if (why) {
            *why = "a packed section does not unpack to its length";
        }
        return false;
    }
    return true;
}

} // namespace core::save::svx
