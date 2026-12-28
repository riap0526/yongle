// See draw.h.
#include "core/lang/cjk/draw.h"

#include "core/diag/guard.h"

#include <algorithm>
#include <vector>

namespace core::lang::cjk {
namespace {

uint16_t Blend(uint16_t under, uint16_t color, unsigned coverage)
{
    const auto mix = [&](int shift, unsigned most) {
        const unsigned a = (under >> shift) & most, b = (color >> shift) & most;
        return ((a * (255 - coverage) + b * coverage + 127) / 255) << shift;
    };
    return static_cast<uint16_t>(mix(11, 31) | mix(5, 63) | mix(0, 31));
}

void Paint(const Canvas &c, const Glyph &g, int x, int y, uint16_t color)
{
    const int left = std::max({x, c.left, 0}), right = std::min({x + g.width, c.right, c.width});
    const int top = std::max({y, c.top, 0}), bottom = std::min({y + g.height, c.bottom, c.height});
    for (int py = top; py < bottom; ++py) {
        const unsigned char *mask = g.mask + (py - y) * g.width - x;
        uint16_t *row = c.pixels + static_cast<ptrdiff_t>(py) * c.pitch;
        for (int px = left; px < right; ++px) {
            const unsigned coverage = mask[px];
            if (coverage == 255) {
                row[px] = color;
            }
            else if (coverage) {
                row[px] = Blend(row[px], color, coverage);
            }
        }
    }
}

// A letter of the game's font; false: it has no picture there.
bool PaintLetter(const Canvas &c, const Style &s, char32_t character, int x, int baseline)
{
    const LetterPictures::Picture &p = s.letters->of[character - LetterWidths::kFirst];
    if (!p.pixels) {
        return false;
    }
    x += p.x;
    const int y = baseline - s.letterLine + p.y;
    const int left = std::max({x, c.left, 0}), right = std::min({x + p.width, c.right, c.width});
    const int top = std::max({y, c.top, 0}), bottom = std::min({y + p.height, c.bottom, c.height});
    for (int py = top; py < bottom; ++py) {
        const uint16_t *from = p.pixels + static_cast<ptrdiff_t>(py - y) * p.width - x;
        uint16_t *row = c.pixels + static_cast<ptrdiff_t>(py) * c.pitch;
        for (int px = left; px < right; ++px) {
            if (from[px] != LetterPictures::kEmpty) {
                row[px] = s.letters->mask ? s.main : from[px];
            }
        }
    }
    return true;
}

// The games draw some texts in every frame without what is under them. Shades would add up then, until every pixel a
// letter only touches is as dark as the letter. So what a line in shades covered is kept, and where that line is still
// there it is taken away before one is drawn in the same place: the pixels are as if only the last had been drawn.
struct Box {
    int left, top, right, bottom;
    bool operator==(const Box &) const = default;
    int Width() const { return right - left; }
    int Pixels() const { return right > left && bottom > top ? Width() * (bottom - top) : 0; }
};
struct Kept {
    const uint16_t *pixels = nullptr; // the picture it is in
    int pitch = 0;
    Box box{0, 0, 0, 0};
    std::vector<uint16_t> under, drawn; // of the box: before and after
};
constexpr size_t kMostKept = 32;       // lines in shades that one screen has at a time, and more
constexpr int kMostPixels = 256 * 1024; // a line across the widest screen
std::vector<Kept> g_kept; // the one drawn last at the end

void Copy(const Canvas &c, const Box &b, std::vector<uint16_t> *to)
{
    to->clear();
    for (int y = b.top; y < b.bottom; ++y) {
        const uint16_t *row = c.pixels + static_cast<ptrdiff_t>(y) * c.pitch;
        to->insert(to->end(), row + b.left, row + b.right);
    }
}

// Before a line is drawn: takes away what is left of the one in its place, and keeps what is there then.
Kept *TakeAway(const Canvas &c, const Box &box)
{
    if (box.Pixels() == 0 || box.Pixels() > kMostPixels) {
        return nullptr;
    }
    auto k = std::find_if(g_kept.begin(), g_kept.end(),
                          [&](const Kept &o) { return o.pixels == c.pixels && o.pitch == c.pitch && o.box == box; });
    if (k != g_kept.end()) {
        size_t i = 0;
        for (int y = box.top; y < box.bottom; ++y) {
            uint16_t *row = c.pixels + static_cast<ptrdiff_t>(y) * c.pitch;
            for (int px = box.left; px < box.right; ++px, ++i) {
                if (i < k->drawn.size() && row[px] == k->drawn[i]) {
                    row[px] = k->under[i];
                }
            }
        }
    }
    else {
        if (g_kept.size() < kMostKept) {
            g_kept.emplace_back();
            k = g_kept.end() - 1;
        }
        else {
            k = g_kept.begin(); // not drawn for the longest time
        }
        k->pixels = c.pixels, k->pitch = c.pitch, k->box = box;
    }
    k->drawn.clear();
    Copy(c, box, &k->under);
    std::rotate(k, k + 1, g_kept.end());
    return &g_kept.back();
}

} // namespace

int DrawLine(const Canvas &canvas, std::string_view text, int x, int baseline, const Format &format, const Style &style,
             const Style *links, int link)
{
    // Every picture first, so that an error in one leaves no half a line.
    constexpr int kAround = 3; // the edge and where the shadow ends, on any side
    Box box{canvas.width, canvas.height, 0, 0};
    Walk first(text, format, x, link);
    for (Item i; first.Next(&i);) {
        if (i.type == Item::Ink) {
            const Glyph g = format.face->Get(i.character);
            box.left = std::min(box.left, i.x + g.x - kAround);
            box.top = std::min(box.top, baseline + g.y - kAround);
            box.right = std::max(box.right, i.x + g.x + g.width + kAround);
            box.bottom = std::max(box.bottom, baseline + g.y + g.height + kAround);
        }
    }
    if (!core::diag::Enabled(FontFeature())) {
        return x;
    }
    Kept *kept = nullptr;
    if (format.face->GetLook().smooth) {
        box = {std::max({box.left, canvas.left, 0}), std::max({box.top, canvas.top, 0}),
               std::min({box.right, canvas.right, canvas.width}), std::min({box.bottom, canvas.bottom, canvas.height})};
        kept = TakeAway(canvas, box);
    }
    for (const int step : {2, 1, 0}) { // from the main color: where the shadow ends, the edge, the letters
        Walk walk(text, format, x, link);
        Item i;
        while (walk.Next(&i)) {
            if (i.type != Item::Ink) {
                continue;
            }
            const Style &s = links && i.link != kNoLink ? *links : style;
            if (s.letters && format.letters && format.letters->Of(i.character)) {
                if (step != 0 ? s.letters->of[i.character - LetterWidths::kFirst].pixels != nullptr
                              : PaintLetter(canvas, s, i.character, i.x, baseline)) {
                    continue;
                }
            }
            if (step == 2 ? !s.fades : step == 1 && !s.HasEdge()) {
                continue;
            }
            const Glyph g = format.face->Get(i.character);
            if (!g.mask) {
                continue;
            }
            const int px = i.x + g.x + (s.edgeX < 0 ? 1 : 0) + step * s.edgeX;
            const int py = baseline + g.y + (s.edgeY < 0 ? 1 : 0) + step * s.edgeY;
            Paint(canvas, g, px, py, step == 2 ? s.fade : step == 1 ? s.edge : s.main);
        }
    }
    if (kept) {
        Copy(canvas, box, &kept->drawn);
    }
    return x + Measure(text, format, link);
}

} // namespace core::lang::cjk
