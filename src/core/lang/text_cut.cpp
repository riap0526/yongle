// See text_cut.h.
#include "core/lang/text_cut.h"

#include "core/diag/guard.h"
#include "core/lang/cjk/font_set.h"
#include "core/lang/cjk/utf8.h"
#include "core/lang/font_text.h"
#include "core/lang/pack.h"
#include "core/log.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace core::lang::text_cut {
namespace {

using core::site::At;
using core::site::Function;
using core::site::Original;

using Length_fn = int(__cdecl *)(const char *text);
using Expand_fn = unsigned char(__thiscall *)(void *self, const char *sentence, char *buffer, int size);
using Name_fn = const char *(__thiscall *)(void *city, int font, int width);
using Width_fn = int(__cdecl *)(const char *text, int font);

core::diag::Feature g_feature{"cutting the game's texts (core/lang/text_cut)"};
const Game *g_game = nullptr;
Length_fn o_length = nullptr;
Expand_fn o_expand = nullptr;
Name_fn o_name = nullptr;
bool g_loggedNotice = false, g_loggedSentence = false;

int __cdecl Length_detour(const char *text)
{
    const int length = Original(o_length, g_game->length)(text);
    if (length < g_game->most) {
        return length;
    }
    if (length == g_game->most) {
        return cjk::LanguageHasFonts() ? static_cast<int>(cjk::CutAt(text, static_cast<size_t>(length))) : length;
    }
    if (!g_loggedNotice) {
        g_loggedNotice = true;
        core_log("a notice of %d bytes is cut: the game has room for %d", length, g_game->most);
    }
    return static_cast<int>(cjk::CutAt(std::string_view(text, static_cast<size_t>(length)), static_cast<size_t>(g_game->most)));
}

// Into a buffer of our own first: what the game leaves in it when it is full has no end, and nothing says how much it is.
unsigned char __fastcall Expand_detour(void *self, void *, const char *sentence, char *buffer, int size)
{
    const auto original = Original(o_expand, g_game->expand);
    if (size <= 0 || !(cjk::LanguageHasFonts() || !Current().empty())) {
        return original(self, sentence, buffer, size);
    }
    std::vector<char> own(static_cast<size_t>(size) + 1, '\0');
    const unsigned char all = original(self, sentence, own.data(), size);
    const std::string_view text(own.data());
    size_t end = text.size();
    if (!all) {
        end = cjk::CutAt(text, static_cast<size_t>(size) - 1);
        if (text.size() >= static_cast<size_t>(size) && !g_loggedSentence) {
            g_loggedSentence = true;
            core_log("a sentence of the game's is cut at %d bytes: \"%.60s\"", static_cast<int>(end), sentence);
        }
    }
    std::memcpy(buffer, own.data(), end);
    buffer[end] = '\0';
    return all;
}

struct NameJob {
    const BYTE *city;
    int font, width;
    const char *name;
};

void NameNow(void *p)
{
    NameJob &job = *static_cast<NameJob *>(p);
    if (job.city[g_game->nameKind] != g_game->nameOwn) {
        return; // one of the game's own names
    }
    const char *at = reinterpret_cast<const char *>(job.city + g_game->nameAt);
    std::string name(at, strnlen(at, kNameSize - 1));
    const char *shown = g_game->shown ? g_game->shown(name.c_str()) : nullptr;
    if (shown) {
        name = shown;
    }
    else if (!cjk::LanguageHasFonts() || !font_text::Takes(name)) {
        return;
    }
    const bool always = g_game->nameBelowZero ? job.width < 0 : job.font == kAlwaysShort || job.width == kAlwaysShort;
    const bool shorter = always || (job.font > 0 && job.width > 0 &&
                                    Function<Width_fn>(g_game->width)(name.c_str(), job.font) >= job.width);
    const std::string out = shorter ? ShortName(name) : name.substr(0, cjk::CutAt(name, kNameSize - 1));
    char *buffer = At<char>(g_game->nameBuffer);
    std::memcpy(buffer, out.c_str(), out.size() + 1);
    job.name = buffer;
}

const char *__fastcall Name_detour(void *city, void *, int font, int width)
{
    NameJob job{static_cast<const BYTE *>(city), font, width, nullptr};
    if ((g_game->shown || cjk::LanguageHasFonts()) && core::diag::Enabled(g_feature)) {
        core::diag::Guarded(g_feature, &NameNow, &job);
    }
    return job.name ? job.name : Original(o_name, *g_game->cityName)(city, font, width);
}

} // namespace

std::string ShortName(std::string_view name)
{
    int room = 4;
    size_t at = 0;
    while (at < name.size()) {
        const cjk::Decoded d = cjk::Decode(name, at);
        room -= d.character < 0x80 || cjk::InWindows1252(d.character) || d.character >= cjk::kCutOff ? 1 : 2;
        if (room < 0) {
            break;
        }
        at += static_cast<size_t>(d.bytes);
    }
    return std::string(name.substr(0, at));
}

bool Attach(const Game &game, bool fonts, bool language)
{
    g_game = &game;
    if (!core::site::Matches(game.length) || !core::site::Install(game.length, &Length_detour, o_length)) {
        core_log("%s at 0x%lx could not be hooked: a long notice may run into the next one", game.length.name,
                 static_cast<unsigned long>(game.length.address));
    }
    const auto name = [&game] {
        return core::site::Install(*game.cityName, reinterpret_cast<Name_fn>(reinterpret_cast<void *>(&Name_detour)), o_name);
    };
    const auto expand = [&game] {
        return core::site::Install(game.expand, reinterpret_cast<Expand_fn>(reinterpret_cast<void *>(&Expand_detour)), o_expand);
    };
    if (!fonts) {
        if (language && !(core::site::Matches(game.expand) && expand())) {
            core_log("language: %s at 0x%lx could not be hooked: a long event message may run into the next one", game.expand.name,
                     static_cast<unsigned long>(game.expand.address));
        }
        if (language && game.cityName && game.shown && !(core::site::Matches(*game.cityName) && name())) {
            core_log("language: %s at 0x%lx could not be hooked: the cities' own names stay as they are", game.cityName->name,
                     static_cast<unsigned long>(game.cityName->address));
        }
        return true;
    }
    for (const core::site::Site *s : {&game.expand, game.cityName}) {
        if (s && !core::site::Matches(*s)) {
            core_log("language font: %s at 0x%lx does not match", s->name, static_cast<unsigned long>(s->address));
            return false;
        }
    }
    return expand() && (!game.cityName || name());
}

const core::site::Detour *Detours(const Game &game, int *count)
{
    g_game = &game;
    static core::site::Detour detours[3];
    detours[0] = core::site::Detour{&game.length, reinterpret_cast<void *>(&Length_detour)};
    detours[1] = core::site::Detour{&game.expand, reinterpret_cast<void *>(&Expand_detour)};
    if (game.cityName) {
        detours[2] = core::site::Detour{game.cityName, reinterpret_cast<void *>(&Name_detour)};
    }
    *count = game.cityName ? 3 : 2;
    return detours;
}

} // namespace core::lang::text_cut
