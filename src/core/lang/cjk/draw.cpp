// See draw.h.
#include "core/lang/cjk/draw.h"

#include "core/diag/guard.h"

#include <algorithm>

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

} // namespace

int DrawLine(const Canvas &canvas, std::string_view text, int x, int baseline, const Format &format, const Style &style,
             const Style *links, int link)
{
    // Every picture first, so that an error in one leaves no half a line.
    Walk first(text, format, x, link);
    for (Item i; first.Next(&i);) {
        if (i.type == Item::Ink) {
            format.face->Get(i.character);
        }
    }
    if (!core::diag::Enabled(FontFeature())) {
        return x;
    }
    for (const bool edge : {true, false}) {
        Walk walk(text, format, x, link);
        Item i;
        while (walk.Next(&i)) {
            if (i.type != Item::Ink) {
                continue;
            }
            const Style &s = links && i.link != kNoLink ? *links : style;
            if (edge && !s.HasEdge()) {
                continue;
            }
            const Glyph g = format.face->Get(i.character);
            if (!g.mask) {
                continue;
            }
            const int px = i.x + g.x + (s.edgeX < 0 ? 1 : 0) + (edge ? s.edgeX : 0);
            const int py = baseline + g.y + (s.edgeY < 0 ? 1 : 0) + (edge ? s.edgeY : 0);
            Paint(canvas, g, px, py, edge ? s.edge : s.main);
        }
    }
    return x + Measure(text, format, link);
}

} // namespace core::lang::cjk
