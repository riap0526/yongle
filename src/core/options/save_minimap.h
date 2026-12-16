// The minimap of a save's preview (core/options/save_preview), drawn as the games' own minimap draws the city: each
// tile 2 x 1 pixels, every other row one pixel over (the diamond map drawn slanted), a building's larger picture over
// the tiles before it. Nothing here knows a game: the pictures come through an Art the game layer gives (its minimap
// picture groups and its table of a building type's picture), so the same drawing runs in the game, on a thread of
// ours, and in the offline test.
//
// The picture is RGB565; kTransparent where nothing is drawn.
#pragma once

#include <cstdint>
#include <vector>

#include "core/options/save_preview.h"

namespace core::options::save_minimap {

constexpr int kGrid = 228;           // the games' map grid, kGrid x kGrid tiles
constexpr int kCanvas = 2 * kGrid;   // the drawing's size (every tile of the grid fits)
constexpr uint16_t kTransparent = 0xf81f; // never a picture's colour (it is magenta in 555, the packs' transparent)
constexpr uint16_t kTint = 0xf863;   // ANDed with a building's pixels when its tint flag is set (a dark red)

struct Picture {
    const uint16_t *px = nullptr; // w x h, kTransparent where the picture has nothing
    int w = 0, h = 0;
};

// The pictures, as the game's minimap finds them.
class Art {
public:
    virtual ~Art() = default;
    // The picture `add` after the first of the game's minimap picture group `group` (in the game's interface pack; a
    // group of another pack as pack << 9 | group); false when there is none.
    virtual bool Group(int group, int add, Picture *out) = 0;
    enum class Found { Picture, None, Elsewhere };
    // The picture `add` after the first of building type `type`'s group (gameFlags: the preview's, for a game whose
    // table changes with the map). None: the game's table has no picture for the type (the "no picture" tile is
    // drawn); Elsewhere: in a pack this Art does not read (nothing drawn).
    virtual Found Building(int type, int add, unsigned gameFlags, Picture *out) = 0;
    // The group whose pictures + 0x37 / + 0x3c stand for a building without a picture.
    virtual int NoPictureGroup() const = 0;
};

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
};

// Draws the preview's tiles into kCanvas x kCanvas pixels (cleared to kTransparent first), turned as the view was
// when saved, in the games' order (the view's rows from the top, each from the left). Grid tile (x, y) of the north
// view is at (x - y + kGrid - 1, x + y); a turned view turns the grid first.
void Render(const save_preview::Preview &p, Art &art, std::vector<uint16_t> *canvas);

// The part the save window shows: the rectangle inside the map's edge (the game's own minimap shows that part), by the
// map's size alone (some maps' edge tiles are not a clean diamond; the window's room is sized for the largest map:
// 228 x 227 pixels). Empty when the preview has no map.
Rect Inside(const save_preview::Preview &p);

// RGB565 pixels (w x h, a row every `stride`; kTransparent left out) put on a 16-bit picture (rows `pitch` bytes apart,
// destW x destH, RGB565 or else 555) with their top left at (x, y), clipped to it. The painters' Pixels.
void Blit(unsigned char *dest, int pitch, int destW, int destH, bool rgb565, int x, int y, const uint16_t *px, int w,
          int h, int stride);
// A rectangle filled with an RGB565 colour, clipped the same way.
void Fill(unsigned char *dest, int pitch, int destW, int destH, bool rgb565, int x, int y, int w, int h,
          uint16_t colour);
constexpr uint16_t kSelectionColour = 0x2a32; // the highlight behind selected text (a mid blue)

// The part r of the canvas (out of the canvas: kTransparent).
void Crop(const std::vector<uint16_t> &canvas, const Rect &r, std::vector<uint16_t> *out);

} // namespace core::options::save_minimap
