// A language's font at one size: how far each character goes on, its picture, and the rows its characters fill.
//
// Pictures are made the first time a character is drawn and kept. When they take kCacheBytes, the ones kept stay and a
// further character is made again each time it is drawn (slower, the same picture), so a picture once handed out from
// the cache never goes away. A picture has no color: the color and the edge are the drawing's (draw.h).
//
// Game thread only. Nothing here knows a game.
#pragma once

#include "core/lang/cjk/font_file.h"

#include <cstdint>
#include <memory>
#include <string>

namespace core::diag {
struct Feature;
}

namespace core::lang::cjk {

// Drawing a language's own font. Switched off (core/diag/guard) after an exception in here; then nothing is drawn
// and the caller draws the game's way.
core::diag::Feature &FontFeature();

// Coverage (0..255) from which a pixel is ink in a font drawn without shades, and counts as ink for the rows.
constexpr int kInk = 96;

struct Look {
    int px;      // the size: the em square in pixels
    bool smooth; // shades of coverage; false: every pixel is ink or not (the small bitmap-like fonts)
    bool bold;   // the ink copied one pixel to the right (the titles)
};

struct Glyph {
    int advance = 0;                     // pixels to the next character
    int x = 0, y = 0;                    // the picture's top left corner from the pen and the baseline (up is below 0)
    int width = 0, height = 0;           // 0: no ink
    const unsigned char *mask = nullptr; // width * height, 0..255
};

// The rows the font's full-size characters fill, from the baseline: the first one and the one after the last.
struct Band {
    int top = 0, end = 0;
};

class Face {
public:
    static constexpr size_t kCacheBytes = 4u * 1024 * 1024;

    // nullptr with the reason in why: the font cannot be used at this size (none of the characters its rows are
    // measured by, or an exception, after which FontFeature is off).
    static std::unique_ptr<Face> Make(std::shared_ptr<const FontFile> file, const Look &look, std::string *why,
                                      size_t cacheBytes = kCacheBytes);
    // One that has no characters: a box for each. nullptr: not enough memory.
    static std::unique_ptr<Face> Boxes(const Look &look);
    ~Face();
    Face(const Face &) = delete;
    Face &operator=(const Face &) = delete;

    const Look &GetLook() const { return look_; }
    const Band &Rows() const { return band_; }
    // A character's advance; a character the font does not have goes on by px, as wide as its box.
    int Advance(char32_t c);
    // A character's picture; a box for one the font does not have (logged once each). The picture stays as it is at
    // least until the next call.
    Glyph Get(char32_t c);
    bool Has(char32_t c) const;

    // For the log and the tests: pictures made, and the bytes kept.
    int Made() const { return made_; }
    size_t CachedBytes() const { return cached_; }

private:
    struct Entry;
    struct Outline; // stb_truetype's font
    struct Job;
    Face() = default;
    static void MakeNow(void *job);
    static void RenderNow(void *job);
    bool MeasureRows();
    Entry *Find(char32_t c);
    int GlyphOf(char32_t c) const { return file_ ? file_->Glyph(c) : 0; }
    bool Render(int glyph, Glyph *out);
    void MakeBox();
    unsigned char *Keep(size_t bytes);

    std::shared_ptr<const FontFile> file_; // nullptr: boxes only
    std::unique_ptr<Outline> outline_;
    Look look_{};
    float scale_ = 0;
    Band band_;
    static constexpr int kPages = 0x110000 / 256;
    std::unique_ptr<Entry[]> pages_[kPages];
    std::unique_ptr<unsigned char[]> scratch_; // one picture of the largest size
    std::unique_ptr<unsigned char[]> boxMask_;
    Glyph box_;
    struct Block {
        std::unique_ptr<Block> before;
        std::unique_ptr<unsigned char[]> bytes;
        size_t used = 0;
    };
    std::unique_ptr<Block> block_;
    size_t cached_ = 0, cacheBytes_ = 0;
    bool full_ = false;
    int made_ = 0;
};

} // namespace core::lang::cjk
