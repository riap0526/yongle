// See open_play.h. Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e, disassembled.
#include "games/emperor/open_play.h"

#include "core/log.h"
#include "core/save/replace.h"
#include "games/emperor/autosave.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace emperor::open_play {
namespace {

using core::site::At;

constexpr DWORD kOpenPlay = 0x12a7c18; // the object cOpenPlay
const Var<int> kSeed{kOpenPlay + 0x1c};
const Var<int> kState{kOpenPlay + 0x20}; // 3 after a start, 0 after one that gave up
const Var<int> kSettings{kOpenPlay + 0x24}; // the era, difficulty, density, relations, disasters
const Var<int> kCity{kOpenPlay + 0x38}, kPlace{kOpenPlay + 0x3c}, kGoods{kOpenPlay + 0x40};
constexpr DWORD kMap = kOpenPlay + 0xd4; // 0x104 bytes
constexpr std::size_t kMapRoom = 0x104;
const Var<int> kDrawn{kOpenPlay + 0x1d8};
const Var<int> kTable{0x85bfec};             // the monuments that can be drawn, nine
const Var<const char *> kEraNames{0x85c080}; // three, then 0
const Var<int> kRequest{0x13125ec};          // the autosave's: 0 the start of a mission, 1 done
constexpr int kEras = 3, kTableSize = 9;
constexpr int kMostChoice = 9; // no choice of the options window has more

// The start of an Open Play (cOpenPlay; era, difficulty, density, relations, disasters, seed, the map's name, three
// monuments): __thiscall, 10 stack arguments, ret 0x28. It clears the object's own copy of the name before it copies the
// argument, so that must be another one.
const Site kBegin{"open_play_begin", 0x5869e0, {0x55, 0x8b, 0xec, 0x6a, 0xff, 0x68, 0x60, 0x9c}};
using Begin_fn = void(__thiscall *)(void *, int, int, int, int, int, int, const char *, int, int, int);
// The new city written into the campaign's record: __thiscall (cOpenPlay), no stack arguments, ret. The start calls it
// from 0x5876f3 right after it has read a map; it reads two, the second one stays. When a map cannot be read, the start
// catches its own error, goes on without one and still says 3.
const Site kStoreCity{"open_play_store_city", 0x587b10, {0x56, 0x57, 0x8b, 0xf1, 0xe8, 0x47, 0xea, 0xea}};
using Store_fn = void(__fastcall *)(void *, void *);
constexpr DWORD kStoreReturn = 0x5876f8;
constexpr int kMapsRead = 2;
// The campaign menu, which leaves a city (__cdecl, no arguments, ret; hooked by games/emperor/save_svx), and the options
// window over it (no arguments; it ends in a jmp). The game's own replay calls one after the other.
const Site kCampaignMenu{"campaign_menu_open", 0x516660, {0x64, 0xa1, 0x00, 0x00, 0x00, 0x00, 0x6a, 0xff}};
const Site kOptionsOpen{"open_play_options_open", 0x516a10, {0xe8, 0x1b, 0xeb, 0x06, 0x00, 0x8b, 0xc8, 0xe9}};
// sim_after_tick (__cdecl, no arguments, ret; hooked by games/emperor/autosave).
constexpr DWORD kAfterTick = 0x535770;

using Void_fn = void(__cdecl *)();

Store_fn o_StoreCity = nullptr;
int g_mapsRead = 0;

void __fastcall StoreCity_detour(void *self, void *)
{
    if (GameAddress(__builtin_return_address(0)) == kStoreReturn) {
        ++g_mapsRead;
    }
    Original(o_StoreCity, kStoreCity)(self, nullptr);
}

// The game's draw (0x41faa0 on a state set by 0x41fa80), n numbers to choose from.
int Draw(std::uint32_t *state, int n)
{
    *state = *state * 0x19660d + 0x3c6ef35f;
    return static_cast<int>((*state >> 4) % static_cast<std::uint32_t>(n));
}

// The three slots filled as the game fills them (0x586950): a drawn one again while it is one of the others.
int Fill(int *slots, const Settings &s, const int *table)
{
    constexpr int kMost = 1000; // never near it with eight to choose from
    const int n = s.era == 2 ? 9 : 8;
    std::uint32_t state = static_cast<std::uint32_t>(s.seed);
    int draws = 0;
    for (int i = 0; i < kMonuments; ++i) {
        if (slots[i] != kRandom) {
            continue;
        }
        bool again = true;
        while (again && draws < kMost) {
            slots[i] = table[Draw(&state, n)];
            ++draws;
            again = false;
            for (int j = 0; j < kMonuments; ++j) {
                again = again || (j != i && slots[j] == slots[i]);
            }
        }
    }
    return draws;
}

std::string Text(const Guess &g)
{
    std::string t;
    for (const int m : g.monuments) {
        t += (t.empty() ? "" : ", ") + (m == kRandom ? std::string("Random") : m == kNone ? "None" : std::to_string(m));
    }
    return t;
}

// One start. True: a city came of it.
bool Begin(const Settings &s, const Guess &g)
{
    Function<Void_fn>(kCampaignMenu)();
    g_mapsRead = 0;
    emperor::autosave::Hold(true);
    const std::string map = s.map;
    Function<Begin_fn>(kBegin)(At<void>(kOpenPlay), s.era, s.difficulty, s.density, s.relations, s.disasters, s.seed,
                               map.c_str(), g.monuments[0], g.monuments[1], g.monuments[2]);
    return *kState == 3 && g_mapsRead == kMapsRead;
}

void Options()
{
    Function<Void_fn>(kCampaignMenu)();
    Function<Void_fn>(kOptionsOpen)();
}

} // namespace

std::vector<Guess> Guesses(const Settings &s, const int *table)
{
    std::vector<Guess> all;
    std::vector<int> randoms; // of each
    for (int pattern = 0; pattern < 1 << kMonuments; ++pattern) {
        Guess g{};
        int slots[kMonuments], count = 0;
        for (int i = 0; i < kMonuments; ++i) {
            const bool drawn = (pattern >> i & 1) != 0;
            count += drawn;
            g.monuments[i] = slots[i] = drawn ? kRandom : s.monuments[i];
        }
        g.draws = Fill(slots, s, table);
        if (!std::equal(slots, slots + kMonuments, s.monuments)) {
            continue;
        }
        std::size_t at = 0;
        while (at < all.size() && randoms[at] >= count) {
            ++at;
        }
        all.insert(all.begin() + static_cast<std::ptrdiff_t>(at), g);
        randoms.insert(randoms.begin() + static_cast<std::ptrdiff_t>(at), count);
    }
    std::vector<Guess> out;
    for (const Guess &g : all) {
        if (std::none_of(out.begin(), out.end(), [&](const Guess &o) { return o.draws == g.draws; })) {
            out.push_back(g);
        }
    }
    return out;
}

Settings Now()
{
    Settings s;
    const volatile int *v = kSettings.ptr();
    s.era = v[0];
    s.difficulty = v[1];
    s.density = v[2];
    s.relations = v[3];
    s.disasters = v[4];
    s.seed = *kSeed;
    const char *map = At<char>(kMap);
    s.map.assign(map, strnlen(map, kMapRoom));
    for (int i = 0; i < kMonuments; ++i) {
        s.monuments[i] = kDrawn.ptr()[i];
    }
    return s;
}

Outcome NowOutcome()
{
    Outcome o;
    o.city = *kCity;
    o.place = *kPlace;
    for (int i = 0; i < 36; ++i) {
        o.goods[i] = kGoods.ptr()[i];
    }
    return o;
}

std::string EraName(int era)
{
    const char *name = era >= 0 && era < kEras ? kEraNames.ptr()[era] : nullptr;
    return name ? name : "";
}

bool Known(const Settings &s, std::string *why)
{
    if (EraName(s.era).empty()) {
        *why = "era " + std::to_string(s.era);
        return false;
    }
    for (const int v : {s.difficulty, s.density, s.relations, s.disasters}) {
        if (v < 0 || v > kMostChoice) {
            *why = "a choice is " + std::to_string(v);
            return false;
        }
    }
    const int *table = At<int>(kTable.address);
    for (const int m : s.monuments) {
        if (m != kNone && std::find(table, table + kTableSize, m) == table + kTableSize) {
            *why = "monument " + std::to_string(m);
            return false;
        }
    }
    return true;
}

bool Reopen(const Settings &s, const Outcome &before)
{
    std::vector<Guess> guesses = Guesses(s, At<int>(kTable.address));
    core_log("replay: Open Play: era %d, difficulty %d, density %d, relations %d, disasters %d, seed %d, map \"%s\", "
             "monuments %d, %d, %d: %u way(s) they can have come out so",
             s.era, s.difficulty, s.density, s.relations, s.disasters, s.seed, s.map.c_str(), s.monuments[0],
             s.monuments[1], s.monuments[2], static_cast<unsigned>(guesses.size()));
    const bool held = emperor::autosave::Hold(false);
    if (!held && guesses.size() > 1) { // every city tried would be saved
        guesses.resize(1);
    }
    const double start = core::save::replace::Now();
    bool city = false, same = false;
    for (std::size_t i = 0; i < guesses.size() && !same; ++i) {
        const double at = core::save::replace::Now();
        city = Begin(s, guesses[i]);
        const Outcome now = NowOutcome();
        same = city && now == before;
        core_log("replay: way %u (%s; %d drawn): %s; %.0f ms", static_cast<unsigned>(i + 1), Text(guesses[i]).c_str(),
                 guesses[i].draws,
                 !city  ? "no city"
                 : same ? "as the city was"
                        : ("another one: city " + std::to_string(now.city) + ", was " + std::to_string(before.city) +
                           "; place " + std::to_string(now.place) + ", was " + std::to_string(before.place))
                              .c_str(),
                 core::save::replace::Now() - at);
        if (!city) {
            break; // the maps do not depend on the monuments: the others would not either
        }
    }
    if (city && !same && guesses.size() > 1) {
        city = Begin(s, guesses[0]);
    }
    emperor::autosave::Hold(false);
    core_log("replay: Open Play started again in %.0f ms: %s", core::save::replace::Now() - start,
             !city  ? "NO city: the options window"
             : same ? "as the city was (which map was drawn is not in a save)"
                    : "NOT as the city was");
    if (!city) {
        *kRequest = 1; // no autosave of it
        Options();
        return false;
    }
    if (held) {
        *kRequest = 0;
        reinterpret_cast<Void_fn>(kAfterTick + g_imageShift)(); // the start's autosave, of the city that stays
    }
    return true;
}

void AfterError()
{
    emperor::autosave::Hold(false);
    *kRequest = 1;
    *kState = 0; // as after a start that gave up; with 1 or 2 the next mission of a campaign would be begun as Open Play
}

bool SitesMatch()
{
    for (const Site *s : {&kBegin, &kStoreCity, &kOptionsOpen}) {
        if (!Matches(*s)) {
            core_log("replay: %s at 0x%lx does not match", s->name, static_cast<unsigned long>(s->address));
            return false;
        }
    }
    return true;
}

bool Attach()
{
    return Install(kStoreCity, &StoreCity_detour, o_StoreCity);
}

const Detour *Detours(int *count)
{
    static const Detour kDetours[] = {{&kStoreCity, reinterpret_cast<void *>(&StoreCity_detour)}};
    *count = 1;
    return kDetours;
}

} // namespace emperor::open_play
