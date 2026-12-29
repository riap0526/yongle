// The save file a city gets once it is larger than the game's own save file holds (".svx"): our header and table of
// sections, then the sections. Nothing here knows a game address; the game layer says what goes into the sections and
// gives the 8-byte name that marks the file as its own.
//
// Why a file of its own: the original game reads only "*.sav", and it reads a save whose tables have more records than
// its own by cutting them short, silently. A city with records past the game's counts must never reach it that way, so
// such a city is written under another extension and in a layout the game does not take for a save: the first DWORD,
// which the game reads as the save's version, is 0, below the oldest version it reads.
//
// Layout (little-endian):
//    0  4  0
//    4  8  the game layer's mark (e.g. "PERICLES")
//   12  2  format version of the writer
//   14  2  the oldest format version that can read the file (a reader older than that refuses it)
//   16  4  the header's length, the section table and the header's CRC32 included
//   20  4  flags (kStaysLarge, kHasParent)
//   24 12  the game's three record counts when written (the game layer says which three)
//   36 12  the highest record number in use of each (0: none past the game's own)
//   48  4  how many sections
//   52     the sections' table, 32 bytes each: kind (2), packing (2), offset (4), stored length (4), unpacked length
//          (4), CRC32 of the stored bytes (4), table (4: the game's own number for it), record size (4), first record
//          (4)
//  end  4  CRC32 of the header up to here
// The sections follow in the table's order.
//
// Threads: any (no globals).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace core::save::svx {

constexpr uint16_t kFormat = 1; // the version this code writes and the newest it reads
constexpr size_t kMarkSize = 8;
constexpr size_t kFixedHeader = 52, kSectionEntry = 32;

enum class Kind : uint16_t { Blocks = 1, Parent = 2, Records = 3 };
enum class Packing : uint16_t { Raw = 0, Implode = 1 }; // Implode: PKWARE DCL, as the game's own blocks

constexpr uint32_t kStaysLarge = 1; // the city is written in this format from now on
constexpr uint32_t kHasParent = 2;  // a section holds the parent city's file

struct Header {
    uint32_t flags = 0;
    uint32_t limits[3] = {0, 0, 0};
    uint32_t highest[3] = {0, 0, 0};
};

struct Section {
    Kind kind = Kind::Blocks;
    Packing packing = Packing::Raw;
    uint32_t table = 0, recordSize = 0, first = 0;
    uint32_t unpacked = 0;
    std::vector<unsigned char> stored;
};

// A section as read: its bytes point into the file's buffer.
struct SectionView {
    Kind kind = Kind::Blocks;
    Packing packing = Packing::Raw;
    uint32_t table = 0, recordSize = 0, first = 0;
    uint32_t unpacked = 0;
    const unsigned char *data = nullptr;
    uint32_t size = 0;
};

struct File {
    Header header;
    uint16_t format = 0, oldestReader = 0;
    std::vector<SectionView> sections;
};

// A compressor: false when it cannot (the output does not fit); outLength is the room in and the length out.
using Compress_fn = bool (*)(const unsigned char *in, int inLength, unsigned char *out, int *outLength);

// The game's own compression (PKWARE DCL implode with a 4 KB dictionary, as the game writes its blocks).
bool Implode(const unsigned char *in, int inLength, unsigned char *out, int *outLength);

// A section of data: compressed with compress when that is smaller, else stored as it is. compress may be null (stored
// as it is).
Section Pack(Kind kind, uint32_t table, uint32_t recordSize, uint32_t first, const unsigned char *data, size_t size,
             Compress_fn compress);

uint32_t Crc32(const void *data, size_t size);

// The whole file.
std::vector<unsigned char> Build(const char (&mark)[kMarkSize + 1], const Header &header,
                                 const std::vector<Section> &sections);

// Whether a file starting with these bytes is ours (the first 12 bytes: 0 and the mark). Says nothing of the rest.
bool IsOurs(const unsigned char *data, size_t size, const char (&mark)[kMarkSize + 1]);

enum class Check { Ok, NotOurs, Damaged, Newer };
// Every length, offset and CRC32 checked; nothing unpacked. why: what was wrong, for the log.
Check Parse(const unsigned char *data, size_t size, const char (&mark)[kMarkSize + 1], File *out, std::string *why);

// Only the header and the section table, from the file's first have bytes (all of the header) and its whole size:
// every length and offset and the header's CRC32 checked, the sections' bytes not (their views have no data). For a
// list of files, where reading each whole would be slow. sections: Parse's whole check (have is then the whole file).
Check ParseHeader(const unsigned char *data, size_t have, uint64_t fileSize, const char (&mark)[kMarkSize + 1],
                  File *out, std::string *why, bool sections = false);

// Far above what a save holds: every table of the larger limits, and a whole parent city, are a few megabytes. A made file
// may say anything, and memory that cannot be had ends the game.
constexpr uint32_t kMostUnpacked = 64u * 1024 * 1024;

// A section's bytes as they were packed; false when they do not unpack to exactly its length, or it is longer than that.
bool Unpack(const SectionView &s, std::vector<unsigned char> *out, std::string *why);

} // namespace core::save::svx
