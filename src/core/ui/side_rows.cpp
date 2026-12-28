// The rows of information below the side panel's speed and pause (side_rows.h).
#include "core/ui/side_rows.h"

#include "core/lang/cjk/font_set.h"
#include "core/options/fit.h"
#include "core/options/menu_text.h"

#include <algorithm>
#include <utility>

namespace core::ui::side_rows {
namespace {

namespace mt = core::options::menu_text;
using core::lang::Tr;

constexpr int kMostMonths = 600;

using Items = std::vector<Item>;

Item Space(int h)
{
    return Item{Kind::Gap, {}, 1, h};
}

struct Part {
    const std::string *title;
    const std::vector<Row> *rows;
};

// The unemployed (or not), the army and one more row like them (or not).
Items Top(const Data &d, bool unemployed, const Row *more)
{
    Items out{Space(kTopGap)};
    for (const Row *r : {unemployed ? &d.unemployed : nullptr, &d.army, more}) {
        if (!r || r->name.empty()) {
            continue;
        }
        if (out.size() > 1) {
            out.push_back(Space(kItemGap));
        }
        out.push_back(Item{Kind::Row, *r, 1, 0});
    }
    if (out.size() == 1) {
        out.clear();
    }
    return out;
}

Items Build(const Data &d, const std::vector<Part> &parts, bool titles, bool lines, bool unemployed)
{
    Items out = Top(d, unemployed, nullptr);
    for (const Part &p : parts) {
        out.push_back(lines ? Item{Kind::Line, {}, 1, 0} : Space(kBlockGap));
        if (titles) {
            out.push_back(Item{Kind::Title, Row{*p.title, {}}, 1, 0});
            out.push_back(Space(kTitleGap));
        }
        for (const Row &r : *p.rows) {
            out.push_back(Item{Kind::Row, r, 1, 0});
        }
    }
    return out;
}

// In a language in use a text without the room is cut with "..."; the English always has it, else its step does not fit.
void CutTo(std::string *text, int width, Letters l, const Measure &measure)
{
    if (core::options::fit::On()) {
        *text = core::options::fit::Cut(*text, width, [&](const std::string &s) { return measure(s, l); });
    }
}

bool Fits(Items *items, const Look &look, int pitch, int width, int room, const Measure &measure, int *height)
{
    *height = 0;
    for (Item &i : *items) {
        switch (i.kind) {
        case Kind::Row: {
            const Letters names = i.row.warnName ? Letters::Warning : Letters::Name;
            const Letters values = i.row.warnValue ? Letters::Warning : Letters::Value;
            CutTo(&i.row.name, width, names, measure);
            CutTo(&i.row.value, width, values, measure);
            const int name = measure(i.row.name, names);
            const int value = i.row.value.empty() ? 0 : measure(i.row.value, values);
            if (name > width || value > width) {
                return false;
            }
            i.lines = !i.row.value.empty() && name + kValueSpace + value > width ? 2 : 1;
            i.h = i.lines * pitch;
            break;
        }
        case Kind::Title:
            CutTo(&i.row.name, width, Letters::Title, measure);
            if (measure(i.row.name, Letters::Title) > width) {
                return false;
            }
            i.h = look.titleH;
            break;
        case Kind::Line:
            i.h = kLineH + 2 * kLineAround;
            break;
        case Kind::Gap:
            break;
        }
        *height += i.h;
    }
    return *height <= room;
}

} // namespace

Layout Choose(const Data &data, const Look &look, int width, int room, const Measure &measure)
{
    std::vector<const Block *> blocks;
    for (const Block &b : data.blocks) {
        if (!b.rows.empty()) {
            blocks.push_back(&b);
        }
    }
    std::vector<Items> steps;
    const auto four = [&](const std::vector<const Block *> &shown) {
        std::vector<Part> parts;
        for (const Block *b : shown) {
            parts.push_back(Part{&b->title, &b->rows});
        }
        steps.push_back(Build(data, parts, true, true, true));
        steps.push_back(Build(data, parts, false, true, true));
        steps.push_back(Build(data, parts, false, false, true));
        steps.push_back(Build(data, parts, false, false, false));
    };
    if (!blocks.empty()) {
        four(blocks);
    }
    if (blocks.size() > 1) {
        four({blocks.front()});
        four({blocks.back()});
    }
    for (const Block *b : blocks) {
        if (!b->counted.empty()) {
            const std::vector<Part> part{Part{&b->title, &b->counted}};
            steps.push_back(Build(data, part, true, true, true));
            steps.push_back(Build(data, part, true, false, true));
            steps.push_back(Build(data, part, true, false, false));
        }
    }
    for (const Block *b : blocks) {
        if (!b->upset.name.empty()) {
            steps.push_back(Top(data, true, &b->upset));
            steps.push_back(Top(data, false, &b->upset));
        }
    }
    steps.push_back(Top(data, true, nullptr));
    steps.push_back(Top(data, false, nullptr));
    const int high = core::lang::cjk::LanguageHasFonts() ? std::max(look.pitch, kOwnFontPitch) : look.pitch;
    for (Items &s : steps) {
        for (const int pitch : {high, look.lowPitch}) {
            int height = 0;
            if (!s.empty() && Fits(&s, look, pitch, width, room, measure, &height)) {
                return Layout{s, pitch, height};
            }
        }
    }
    return Layout{};
}

Row Named(std::string name, const core::lang::Str &word)
{
    std::string english = name + "=" + word.english;
    return Row{std::move(name), Tr(word), false, false, std::move(english)};
}

namespace {

// Name and value both ours; pattern: the value's, with its numbers.
template <typename... Values> Row Ours(const core::lang::Str &name, const core::lang::Str &pattern, const Values &...values)
{
    return Row{Tr(name), core::lang::Format(pattern, values...), false, false,
               std::string(name.english) + "=" + core::lang::FormatPattern(pattern.english, values...)};
}

} // namespace

bool Unemployed(int unemployed, int percent, int needed, Row *out)
{
    *out = Row{};
    if (unemployed < 0 || percent < 0 || percent > 100 || needed < 0) {
        return false;
    }
    if (needed > 0) { // the games never have both
        *out = Row{Tr(mt::kSideWorkersNeeded), std::to_string(needed), false, false,
                   std::string(mt::kSideWorkersNeeded.english) + "=" + std::to_string(needed)};
        return true;
    }
    *out = Ours(mt::kSideUnemployed, mt::kSideUnemployedValue, unemployed, percent);
    return true;
}

bool Army(int attackers, int months, Row *out)
{
    *out = Row{};
    if (attackers < 0 || months < 0 || months > kMostMonths) {
        return false;
    }
    if (attackers > 0) {
        *out = Row{Tr(mt::kSideEnemiesAttacking), {}, true, false, mt::kSideEnemiesAttacking.english};
    }
    else if (months > 0) {
        *out = months == 1 ? Ours(mt::kSideEnemyArmy, mt::kSideOneMonth) : Ours(mt::kSideEnemyArmy, mt::kSideMonths, months);
    }
    else {
        *out = Row{Tr(mt::kSideNoThreats), {}, false, false, mt::kSideNoThreats.english};
    }
    return true;
}

} // namespace core::ui::side_rows
