#include "core/options/save_minimap.h"

#include <algorithm>

namespace core::options::save_minimap {
namespace {

namespace sp = core::options::save_preview;

class Canvas {
public:
    explicit Canvas(std::vector<uint16_t> *px) : px_(*px) { px_.assign(static_cast<size_t>(kCanvas) * kCanvas, kTransparent); }

    void Put(int x, int y, uint16_t v, bool tint)
    {
        if (v != kTransparent && x >= 0 && y >= 0 && x < kCanvas && y < kCanvas) {
            px_[static_cast<size_t>(y) * kCanvas + x] = tint ? static_cast<uint16_t>(v & kTint) : v;
        }
    }

    // A tile: the picture's first two pixels (as the games copy one DWORD from it).
    void Two(const Picture &p, int x, int y, bool tint)
    {
        if (p.px && p.w >= 2 && p.h >= 1) {
            Put(x, y, p.px[0], tint);
            Put(x + 1, y, p.px[1], tint);
        }
    }

    // A whole picture with its top left at (x, y).
    void Whole(const Picture &p, int x, int y, bool tint)
    {
        if (!p.px) {
            return;
        }
        for (int j = 0; j < p.h; ++j) {
            for (int i = 0; i < p.w; ++i) {
                Put(x + i, y + j, p.px[static_cast<size_t>(j) * p.w + i], tint);
            }
        }
    }

private:
    std::vector<uint16_t> &px_;
};

// Grid tile (x, y) on the canvas.
void Place(int x, int y, int *px, int *py)
{
    *px = x - y + kGrid - 1;
    *py = x + y;
}

void Building(Canvas &c, Art &art, const sp::Tile &t, int x, int y, unsigned gameFlags)
{
    // The warning colour: the picture's pixels ANDed with it, as the games' picture drawing does; a building of one tile
    // is two pixels copied, not drawn as a picture, so it keeps its colours.
    const bool tint = (t.flags & sp::Tile::Tint) != 0 && t.size > 0;
    // Size 0: one tile; 1..4: picture n drawn n higher; 5: picture 2 four times around it.
    const int add = t.size == 5 ? 2 : t.size;
    Picture p;
    const Art::Found f = t.size <= 5 ? art.Building(t.value, add, gameFlags, &p) : Art::Found::Elsewhere;
    if (f == Art::Found::None) {
        Picture q;
        if (art.Group(art.NoPictureGroup(), (t.flags & sp::Tile::NoPicture) ? 0x37 : 0x3c, &q)) {
            c.Two(q, x, y, false);
        }
        return;
    }
    if (f != Art::Found::Picture) {
        return;
    }
    if (t.size == 0) {
        c.Two(p, x, y, tint);
    }
    else if (t.size <= 4) {
        c.Whole(p, x, y - t.size, tint);
    }
    else {
        static const int kAround[4][2] = {{3, -5}, {3, 1}, {0, -2}, {6, -2}};
        for (const auto &d : kAround) {
            c.Whole(p, x + d[0], y + d[1], tint);
        }
    }
}

// The grid tile seen at (vx, vy) of the view turned to `rotation` (the games' 0, 2, 4, 6).
void FromView(int rotation, int vx, int vy, int *x, int *y)
{
    switch (rotation) {
    case 2: *x = kGrid - 1 - vy, *y = vx; break;
    case 4: *x = kGrid - 1 - vx, *y = kGrid - 1 - vy; break;
    case 6: *x = vy, *y = kGrid - 1 - vx; break;
    default: *x = vx, *y = vy; break;
    }
}

} // namespace

void Render(const sp::Preview &p, Art &art, std::vector<uint16_t> *canvas)
{
    Canvas c(canvas);
    const int w = p.mapWidth, h = p.mapHeight;
    if (w <= 0 || h <= 0 || w > kGrid || h > kGrid || p.tiles.size() != static_cast<size_t>(w) * h) {
        return;
    }
    const int ox = (kGrid - w) / 2, oy = (kGrid - h) / 2;
    // In the games' order: the view's rows from the top (vx + vy), each from the left (vx); a building's larger picture
    // covers what was drawn before it and is covered by what comes after.
    for (int s = 0; s <= 2 * (kGrid - 1); ++s) {
        for (int vx = std::max(0, s - (kGrid - 1)); vx <= std::min(kGrid - 1, s); ++vx) {
            const int vy = s - vx;
            int gx, gy;
            FromView(p.rotation, vx, vy, &gx, &gy);
            const int i = gx - ox, j = gy - oy;
            if (i < 0 || j < 0 || i >= w || j >= h) {
                continue;
            }
            const sp::Tile &t = p.tiles[static_cast<size_t>(j) * w + i];
            int x, y;
            Place(vx, vy, &x, &y);
            if (t.kind == sp::Tile::Group) {
                Picture q;
                if (art.Group(t.value, t.add, &q)) {
                    c.Two(q, x, y, false);
                }
            }
            else if (t.kind == sp::Tile::Building) {
                Building(c, art, t, x, y, p.gameFlags);
            }
        }
    }
}


Rect Inside(const sp::Preview &p)
{
    const int w = p.mapWidth, h = p.mapHeight;
    if (w <= 0 || h <= 0 || w > kGrid || h > kGrid || p.tiles.size() != static_cast<size_t>(w) * h) {
        return Rect{};
    }
    // The map's tiles make a diamond (w + h tiles across); the part inside its edge is the rectangle in the middle, half
    // as wide and as high: a square map of s tiles shows s + 2 x s + 1 pixels from (kGrid - 1 - s / 2) on both axes.
    const int ox = (kGrid - w) / 2, oy = (kGrid - h) / 2, half = (w + h) / 2;
    Rect r;
    r.w = half + 2;
    r.h = half + 1;
    r.x = (kGrid - 1) + (ox - oy) + (w - h) / 2 + 1 - r.w / 2;
    r.y = ox + oy + half - 1 - (r.h - 1) / 2;
    return r;
}

namespace {

uint16_t ToScreen(uint16_t v, bool rgb565)
{
    return rgb565 ? v : static_cast<uint16_t>(((v >> 11) << 10) | (((v >> 6) & 31) << 5) | (v & 31));
}

} // namespace

void Blit(unsigned char *dest, int pitch, int destW, int destH, bool rgb565, int x, int y, const uint16_t *px, int w,
          int h, int stride)
{
    if (!dest || !px || pitch < destW * 2) {
        return;
    }
    for (int j = std::max(0, -y); j < h && y + j < destH; ++j) {
        auto *row = reinterpret_cast<uint16_t *>(dest + static_cast<size_t>(pitch) * (y + j));
        for (int i = std::max(0, -x); i < w && x + i < destW; ++i) {
            const uint16_t v = px[static_cast<size_t>(j) * stride + i];
            if (v != kTransparent) {
                row[x + i] = ToScreen(v, rgb565);
            }
        }
    }
}

void Fill(unsigned char *dest, int pitch, int destW, int destH, bool rgb565, int x, int y, int w, int h,
          uint16_t colour)
{
    if (!dest || pitch < destW * 2) {
        return;
    }
    const uint16_t c = ToScreen(colour, rgb565);
    for (int j = std::max(0, -y); j < h && y + j < destH; ++j) {
        auto *row = reinterpret_cast<uint16_t *>(dest + static_cast<size_t>(pitch) * (y + j));
        for (int i = std::max(0, -x); i < w && x + i < destW; ++i) {
            row[x + i] = c;
        }
    }
}

void Crop(const std::vector<uint16_t> &canvas, const Rect &r, std::vector<uint16_t> *out)
{
    out->assign(static_cast<size_t>(std::max(0, r.w)) * std::max(0, r.h), kTransparent);
    for (int j = 0; j < r.h; ++j) {
        for (int i = 0; i < r.w; ++i) {
            const int x = r.x + i, y = r.y + j;
            if (x >= 0 && y >= 0 && x < kCanvas && y < kCanvas &&
                canvas.size() == static_cast<size_t>(kCanvas) * kCanvas) {
                (*out)[static_cast<size_t>(j) * r.w + i] = canvas[static_cast<size_t>(y) * kCanvas + x];
            }
        }
    }
}

} // namespace core::options::save_minimap
