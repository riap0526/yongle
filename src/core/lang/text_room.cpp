// See text_room.h.
#include "core/lang/text_room.h"

#include <algorithm>
#include <map>

namespace core::lang::text_room {
namespace {

constexpr size_t kNone = static_cast<size_t>(-1);

// Two bytes a letter and a long language make about three times the English; a short text can grow more.
constexpr size_t kFarTimes = 8, kFarLeast = 200;

} // namespace

bool Far(size_t english, size_t bytes)
{
    return bytes > std::max(kFarLeast, kFarTimes * english);
}

std::vector<TooLong> Check(const Rooms &rooms, const std::vector<Text> &texts, bool editor)
{
    std::vector<TooLong> out;
    std::vector<size_t> now(texts.size()); // the lengths with what is in English by then
    std::map<int, std::vector<size_t>> groups;
    for (size_t i = 0; i < texts.size(); ++i) {
        now[i] = texts[i].bytes;
        groups[texts[i].group].push_back(i);
    }
    const auto toEnglish = [&](size_t i, size_t bytes, size_t most) {
        if (now[i] <= texts[i].english) {
            return false;
        }
        out.push_back(TooLong{i, bytes, most});
        now[i] = texts[i].english;
        return true;
    };
    for (size_t i = 0; i < texts.size(); ++i) {
        if (Far(texts[i].english, texts[i].bytes)) {
            toEnglish(i, texts[i].bytes, std::max(kFarLeast, kFarTimes * texts[i].english));
        }
    }
    const auto longest = [&](const Part &p, size_t best) {
        const auto g = groups.find(p.group);
        if (g != groups.end()) {
            for (const size_t i : g->second) {
                if (texts[i].index >= p.first && texts[i].index <= p.last && (best == kNone || now[i] > now[best])) {
                    best = i;
                }
            }
        }
        return best;
    };
    for (int r = 0; r < rooms.count; ++r) {
        const Row &row = rooms.rows[r];
        if (row.editorOnly && !editor) {
            continue;
        }
        const size_t most = row.bytes > row.other ? static_cast<size_t>(row.bytes - row.other) : 0;
        for (bool again = true; again;) {
            size_t sum = 0;
            std::vector<size_t> together;
            for (int p = 0; p < kMostParts && row.parts[p].group >= 0;) {
                size_t best = longest(row.parts[p], kNone);
                const size_t times = static_cast<size_t>(row.parts[p].times);
                for (++p; p < kMostParts && row.parts[p].group >= 0 && row.parts[p].or_; ++p) {
                    best = longest(row.parts[p], best);
                }
                if (best != kNone) {
                    sum += times * now[best];
                    together.push_back(best);
                }
            }
            again = false;
            if (sum > most) {
                for (const size_t i : together) {
                    again = toEnglish(i, sum, most) || again;
                }
            }
        }
    }
    return out;
}

size_t TitleTooLong(const Rooms &rooms, int message, size_t english, size_t bytes)
{
    for (int i = 0; i < rooms.titleCount; ++i) {
        const Titles &t = rooms.titles[i];
        if (message >= t.first && message <= t.last && (message - t.first) % t.step == 0) {
            const size_t most = static_cast<size_t>(t.bytes) - 1; // and the zero
            return bytes > most && bytes > english ? most : 0;
        }
    }
    return 0;
}

std::string Tell(const Text &text, const TooLong &tooLong)
{
    return std::to_string(text.group) + "." + std::to_string(text.index) + ": " + std::to_string(tooLong.bytes) +
           " bytes with the texts next to it, the game has room for " + std::to_string(tooLong.most);
}

} // namespace core::lang::text_room
