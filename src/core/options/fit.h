// Our texts in the places the windows have for them. The English has its room everywhere, so without a language in use
// nothing is measured or changed here. In a language a button is made wider for its label, a row of buttons that no longer
// fits is made narrower again, and a text that has no room is cut with "...".
//
// A text that needs a language's own font (cjk::Kind::NeedsFont) has no blanks to break at: it may break after nearly every
// character, and is cut with one sign for the three dots.
//
// Threads: the drawing thread (the game thread in the DLL).
#pragma once

#include "core/lang/cjk/text.h"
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

inline bool NeedsFont(const std::string &text)
{
    return core::lang::cjk::Classify(text) == core::lang::cjk::Kind::NeedsFont;
}

// A text with "..." after it, as its font has it.
inline std::string Dotted(const std::string &text)
{
    return text + (NeedsFont(text) ? "\u2026" : "...");
}

// A text that needs a language's own font, in lines no wider than width (at least one character each); "\n" ends a line,
// empty lines are left out. wide(text): its width as it is drawn. All lines are drawn in that font: one with letters of the
// game's fonts only has cjk::kOwnFontMark at its end.
template <typename Wide> std::vector<std::string> Lines(const std::string &text, int width, const Wide &wide)
{
    namespace cjk = core::lang::cjk;
    std::vector<std::string> lines;
    static_assert(cjk::kOwnFontMark == 0x200B);
    const auto own = [](std::string line) { return NeedsFont(line) ? line : line + "\u200b"; };
    const auto add = [&lines, &own](std::string line) {
        while (!line.empty() && line.back() == ' ') {
            line.pop_back();
        }
        if (!line.empty()) {
            lines.push_back(own(std::move(line)));
        }
    };
    size_t start = 0, breakAt = 0; // the line's first byte; where it may end (start: nowhere yet)
    char32_t before = 0;
    for (size_t at = 0; at < text.size();) {
        const cjk::Decoded d = cjk::Decode(text, at);
        const size_t next = at + static_cast<size_t>(d.bytes);
        if (d.character == '\n' || (d.character == ' ' && at == start)) {
            if (d.character == '\n') {
                add(text.substr(start, at - start));
            }
            start = breakAt = at = next;
            before = 0;
            continue;
        }
        if (before && cjk::MayBreak(before, d.character)) {
            breakAt = at;
        }
        if (at > start && d.character != ' ' && wide(own(text.substr(start, next - start))) > width) {
            const size_t end = breakAt > start ? breakAt : at;
            add(text.substr(start, end - start));
            start = breakAt = at = end; // from there again: what was after the break is measured anew
            before = 0;
            continue;
        }
        before = d.character;
        at = next;
    }
    add(text.substr(start));
    return lines;
}

// The text cut to a width with "...", measured by wide(text). name: a file's name,
// not a text of ours: its dots are always three, and nobody has to make it shorter.
template <typename Wide> std::string Cut(const std::string &text, int width, const Wide &wide, bool name = false)
{
    if (wide(text) <= width) {
        return text;
    }
    const auto start = [&](size_t bytes) { return text.substr(0, core::lang::cjk::CutAt(text, bytes)); };
    const auto dotted = [&](const std::string &s) { return name ? s + "..." : Dotted(s); };
    size_t fits = 0, over = text.size(); // halved between them: a language's text may be thousands of letters long
    while (over - fits > 1) {
        const size_t half = fits + (over - fits) / 2;
        (wide(dotted(start(half))) > width ? over : fits) = half;
    }
    std::string s = start(fits);
    while (!s.empty() && s.back() == ' ') {
        s.pop_back();
    }
    if (!name) {
        core::lang::NoteCut(text, width);
    }
    return dotted(s);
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
