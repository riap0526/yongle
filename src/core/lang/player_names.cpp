// See player_names.h.
#include "core/lang/player_names.h"

#include "core/diag/guard.h"
#include "core/lang/originals.h"
#include "core/lang/pack.h"
#include "core/log.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace core::lang::player_names {
namespace {

core::diag::Feature g_feature{"the players' names in the language (core/lang/player_names)"};
const Game *g_game = nullptr;
std::string g_taken; // the English name last taken from a list, while the box still has it

struct Asked {
    std::string_view name;
    std::string shown = {};
};

// Calls each(group, index) for every name of the lists until one gives true.
template <typename Each> bool AnyName(const Each &each)
{
    for (int l = 0; l < g_game->count; ++l) {
        const List &list = g_game->lists[l];
        for (int i = list.first; i <= list.last; ++i) {
            if (each(list.group, i)) {
                return true;
            }
        }
    }
    return false;
}

// Nothing is kept of the language's: its texts are gone when another one is loaded.
void ShownNow(void *p)
{
    Asked &a = *static_cast<Asked *>(p);
    int group = -1, index = -1;
    if (!AnyName([&](int g, int i) {
            const char *const english = originals::Text(g, i);
            group = g;
            index = i;
            return english && a.name == english;
        })) {
        return;
    }
    const char *const text = g_game->text(group, index);
    if (!text || a.name == text) {
        return;
    }
    const std::string shown = text;
    if (AnyName([&](int g, int i) {
            const char *const other = g == group && i == index ? nullptr : g_game->text(g, i);
            return other && shown == other;
        })) {
        static bool s_logged = false;
        if (!s_logged) {
            s_logged = true;
            core_log("language: two of the names a player can take are \"%s\": they stay English", shown.c_str());
        }
        return;
    }
    a.shown = shown;
}

void Taken(const char *english)
{
    g_taken = english;
}

} // namespace

void Attach(const Game &game)
{
    g_game = &game;
    originals::g_taken = &Taken;
}

bool Shown(std::string_view name, std::string *shown)
{
    if (!g_game || name.empty() || Current().empty() || !core::diag::Enabled(g_feature)) {
        return false;
    }
    Asked a{name};
    if (!core::diag::Guarded(g_feature, &ShownNow, &a) || a.shown.empty()) {
        return false;
    }
    *shown = std::move(a.shown);
    return true;
}

bool InBox(const Box &box, std::string *shown)
{
    if (g_taken.empty()) {
        return false;
    }
    const std::string_view text(box.text, strnlen(box.text, box.size - 1));
    if (!Shown(g_taken, shown)) { // English is in use, or the language does not have it: letters like any others
        g_taken.clear();
        return false;
    }
    if (text == g_taken) {
        *box.cursor = *box.length = static_cast<int>(text.size());
        return true;
    }
    // More than one key can come between two pictures, and move the cursor first: what is left of the name can be on both
    // sides of what was typed.
    const auto [from, left] = std::mismatch(text.begin(), text.end(), g_taken.begin(), g_taken.end());
    const auto to = std::mismatch(std::make_reverse_iterator(text.end()), std::make_reverse_iterator(from),
                                  std::make_reverse_iterator(g_taken.end()), std::make_reverse_iterator(left))
                        .first.base();
    const std::string typed(from, to);
    std::memset(box.text, 0, box.size);
    typed.copy(box.text, box.size - 1);
    *box.cursor = *box.length = static_cast<int>(typed.size());
    g_taken.clear();
    return false;
}

} // namespace core::lang::player_names
