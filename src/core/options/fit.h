// Our texts in the places the windows have for them. The English has its room everywhere, so without a language in use
// nothing is measured or changed here. In a language a button is made wider for its label, a row of buttons that no longer
// fits is made narrower again, and a text that has no room is cut with "...".
//
// Threads: the drawing thread (the game thread in the DLL).
#pragma once

#include "core/lang/cjk/utf8.h"
#include "core/lang/strings.h"
#include "core/options/window.h"

#include <algorithm>
#include <string>
#include <vector>

namespace core::options::fit {

constexpr int kLabelGap = 4;    // the least between a name and what stands at its right
constexpr int kButtonPad = 4;   // the least a button is wider than its label
constexpr int kGrowPad = 16;    // ... and how much wider one is made for its label
constexpr int kButtonTile = 16; // a button's width is whole tiles

inline bool On()
{
    return core::lang::g_lookup.load(std::memory_order_acquire) != nullptr ||
           core::lang::g_folder.load(std::memory_order_acquire);
}

// The text cut to a width with "...", measured by wide(text). oneByte: a file's name, one byte a letter; else UTF-8.
template <typename Wide> std::string Cut(const std::string &text, int width, const Wide &wide, bool oneByte = false)
{
    if (wide(text) <= width) {
        return text;
    }
    const auto start = [&](size_t bytes) { return text.substr(0, oneByte ? bytes : core::lang::cjk::CutAt(text, bytes)); };
    size_t fits = 0, over = text.size(); // halved between them: a language's text may be thousands of letters long
    while (over - fits > 1) {
        const size_t half = fits + (over - fits) / 2;
        (wide(start(half) + "...") > width ? over : fits) = half;
    }
    std::string s = start(fits);
    while (!s.empty() && s.back() == ' ') {
        s.pop_back();
    }
    return s + "...";
}

// One of our texts as it is drawn in a width.
inline std::string Text(Painter &p, const std::string &text, int width, Font f)
{
    if (!On()) {
        return text;
    }
    std::string shown = Cut(text, width, [&p, f](const std::string &s) { return p.TextWidth(s.c_str(), f); });
    if (shown != text) {
        p.WasCut(text, shown, width, f);
    }
    return shown;
}

// A button's width: as it is in English, or wider for its label.
inline int Button(Painter &p, const std::string &label, int now, Font f)
{
    return On() ? std::max(now, (p.TextWidth(label.c_str(), f) + kGrowPad + kButtonTile - 1) / kButtonTile * kButtonTile) : now;
}

// The widths of buttons side by side, made to fit in room together: the widest first (their labels are cut then).
inline void Row(std::vector<int> &widths, int room)
{
    int total = 0;
    for (const int w : widths) {
        total += w;
    }
    while (total > room) {
        const auto widest = std::max_element(widths.begin(), widths.end());
        if (widest == widths.end() || *widest <= 3 * kButtonTile) {
            return;
        }
        *widest -= kButtonTile;
        total -= kButtonTile;
    }
}

} // namespace core::options::fit
