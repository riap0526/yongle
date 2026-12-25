// A TrueType or OpenType font file of a language, read into memory and checked before anything draws with it.
//
// The glyphs are drawn by stb_truetype (face.cpp), which trusts the file: an offset out of the file is read, a glyph
// made of itself never ends. So the file is refused here, with a reason for the log, unless its table directory, its
// tables' checksums (a damaged or half downloaded file fails there) and the sizes of the tables the glyphs are looked
// up in are right, and each glyph's outline is walked once before stb_truetype sees it. stb_truetype gets the places of
// the tables found here and does not look for them itself. The copy in memory ends at a page that cannot be read, so
// that a read just past the end that was missed is an exception (core/diag/guard), not other memory.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace core::lang::cjk {

constexpr size_t kMaxFontBytes = 32u * 1024 * 1024;

// Whether name can be a font of a language folder: a relative path in it, without "..", a drive or an empty part.
bool FontNameUsable(std::string_view name);

class FontFile {
public:
    // Reads and checks a file; nullptr with the reason in why. UTF-8 or ANSI path as given to the C runtime.
    static std::shared_ptr<const FontFile> Read(const std::string &path, std::string *why);
    // The same for a font in memory (copied). checksums false leaves out the tables' checksums, for the tests of the
    // checks behind them.
    static std::shared_ptr<const FontFile> FromMemory(const unsigned char *data, size_t size, std::string *why,
                                                      bool checksums = true);
    ~FontFile();
    FontFile(const FontFile &) = delete;
    FontFile &operator=(const FontFile &) = delete;

    const unsigned char *Data() const { return data_; }
    size_t Size() const { return size_; }
    // The glyph of a character; 0: the font does not have it.
    int Glyph(char32_t c) const;
    int GlyphCount() const { return glyphCount_; }
    int UnitsPerEm() const { return unitsPerEm_; }
    // A glyph's advance in font units.
    int Advance(int glyph) const;
    // The most a glyph's outline may have, so that a damaged font cannot take seconds or all the memory for one: fonts
    // with every Chinese character stay far below.
    static constexpr int kMaxPoints = 5000;
    static constexpr int kMaxParts = 64; // glyphs a glyph is made of, the parts' parts included
    // Whether the outline of a glyph can be given to stb_truetype. TrueType outlines are walked here; the other kind
    // (CFF) is a small program that face.cpp walks.
    bool OutlineUsable(int glyph) const;
    struct Table {
        uint32_t offset = 0, size = 0;
    };
    const Table &CffTable() const { return cff_; } // size 0: TrueType outlines, in the next two
    const Table &GlyfTable() const { return glyf_; }
    const Table &LocaTable() const { return loca_; }
    bool LongLoca() const { return longLoca_; } // the entries of loca take four bytes

private:
    FontFile() = default;
    bool Check(std::string *why, bool checksums);
    bool FindTables(std::string *why, bool checksums);
    bool ChooseMap();
    bool GlyphData(int glyph, uint32_t *offset, uint32_t *size) const;
    struct Total {
        int points = 0, parts = 0;
    };
    bool WalkOutline(int glyph, int depth, Total *total) const;
    uint32_t U16(size_t at) const { return at + 2 <= size_ ? data_[at] << 8 | data_[at + 1] : 0; }
    uint32_t U32(size_t at) const { return U16(at) << 16 | U16(at + 2); }

    unsigned char *region_ = nullptr; // the reserved memory (VirtualAlloc)
    unsigned char *data_ = nullptr;   // the file in it, its last byte next to the page that cannot be read
    size_t size_ = 0;
    int glyphCount_ = 0;
    int unitsPerEm_ = 0;
    int advances_ = 0; // entries of hmtx with an advance
    bool longLoca_ = false;
    Table cff_, glyf_, loca_, hmtx_, head_, hhea_, maxp_, cmap_;
    size_t map_ = 0; // the chosen subtable of cmap
    int mapFormat_ = 0;
};

} // namespace core::lang::cjk
