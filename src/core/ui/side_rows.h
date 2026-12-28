// The rows of information below the side panel's speed and pause (core/ui/side_extras): which of them fit, and where.
//
// From top to bottom: the unemployed, the enemy's army, then one or two blocks (heroes, gods), each with a line before it
// and a title. What does not fit goes in a fixed order, so that the rest keeps its room: the titles, the lines, the row of
// the unemployed; then the second block (and the titles, lines and unemployed may come back), then the first instead of
// it; then, for a block that has one, its counted form (with its title: the numbers alone say nothing), then one row for
// those that are upset; then only the unemployed and the army, only the army, nothing. A step is taken whole or not at
// all. Where a game gives two row heights, each step is tried with the first before the second.
//
// Widths are measured with the game's letters, never fixed: a value that does not fit beside its name goes under it, at
// the right. A text wider than the panel makes a step not fit.
//
// Pure: no game, no drawing, no state. The game layer hands over the texts.
#pragma once

#include "core/lang/strings.h"

#include <functional>
#include <string>
#include <vector>

namespace core::ui::side_rows {

enum class Letters { Name, Value, Warning, Title };
using Measure = std::function<int(const std::string &, Letters)>;

struct Row {
    std::string name, value; // value "": the name alone; name "": no such row
    bool warnName = false, warnValue = false;
    std::string english{}; // for the log, "name=value" with our words in English; "": name and value as they are
    // The same on the screen.
    bool operator==(const Row &o) const
    {
        return name == o.name && value == o.value && warnName == o.warnName && warnValue == o.warnValue;
    }
};

// A row of something of the game's, by its name, with a word of ours beside it.
Row Named(std::string name, const core::lang::Str &word);

struct Block {
    std::string title;
    std::vector<Row> rows;
    std::vector<Row> counted; // how many of each kind, worst first (empty: the block has no such form)
    Row upset;                // one row instead of the block (name "": none)
    std::string englishTitle{}; // for the log; "": title
    bool operator==(const Block &) const = default;
};

struct Data {
    Row unemployed, army;
    std::vector<Block> blocks; // at most two, from the top; blocks without rows are left out
    bool operator==(const Data &) const = default;
};

// What differs between the games (pixels).
struct Look {
    Look(int pitch, int lowPitch, int titleH, int textDown, int lineDown, int bottom)
        : pitch(pitch), lowPitch(lowPitch), titleH(titleH), textDown(textDown), lineDown(lineDown), bottom(bottom)
    {
    }
    int pitch, lowPitch; // a row's height, and the one tried when a step does not fit with it (the same: only one)
    int titleH;
    int textDown; // the letters below the top of their row
    int lineDown; // a line below its place
    int bottom;   // kept free above the panel's bottom
};

constexpr int kTopGap = 8;     // above the first row
constexpr int kItemGap = 5;    // between the unemployed and the army
constexpr int kBlockGap = 8;   // between blocks without a line
constexpr int kTitleGap = 5;   // under a title
constexpr int kLineAround = 6; // above and below a line
constexpr int kLineH = 3;
constexpr int kValueSpace = 8; // the least between a name and its value
constexpr int kOwnFontPitch = 14; // tried first in a language with fonts of its own: its letters are 12 rows with their edge

enum class Kind { Row, Title, Line, Gap };
struct Item {
    Kind kind = Kind::Gap;
    Row row;       // Row; Title: its name
    int lines = 1; // Row: 2 with the value under the name
    int h = 0;
};

struct Layout {
    std::vector<Item> items; // empty: nothing fits
    int pitch = 0, height = 0;
};

Layout Choose(const Data &data, const Look &look, int width, int room, const Measure &measure);

// The rows both games have, in both games' words (core/options/menu_text). False: values that make no sense (out is left
// empty): a number below 0, a percentage outside 0..100, more than 600 months.
bool Unemployed(int unemployed, int percent, int needed, Row *out);
// months: until the nearest army the game has told of (0: none); attackers: the enemy's soldiers in the city.
bool Army(int attackers, int months, Row *out);

} // namespace core::ui::side_rows
