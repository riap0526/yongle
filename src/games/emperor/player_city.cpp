// See player_city.h. Evidence: Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e; every address and calling convention
// read in the disassembly.
#include "games/emperor/player_city.h"

#include "core/diag/guard.h"
#include "core/log.h"
#include "games/emperor/site.h"

#include <cstdio>
#include <utility>

namespace emperor::player_city {
namespace {

// campaign_player_city_mark(campaign): __thiscall (ecx = the campaign record 0x9d09c0), one stack argument, ret 4.
// When the record's +0x258 is 1 it does nothing; when the open play object's +0x20 is 1 or 2 it starts an open play
// (0x586c70); when +0x20 is 3 and the byte 0x8d379c is 2 it copies the open play's city into the record's first slot
// (0x587b10, the marks untouched); otherwise it marks the city numbered record[+0x7dbf6 + campaign] as the player's:
// its +6 = 0 and player_city_index = its number, every other +6 that was 0 becomes 2 (0x43aba0..0x43abe2, nothing
// else written).
const Site kMark{"campaign_player_city_mark", 0x43ab50, {0x57, 0x8b, 0xf9, 0x83, 0xbf, 0x58, 0x02, 0x00}};
Mark_fn o_Mark;

// The calls that matter (return addresses): save_load_rebuild's call of the marking (0x534c10), and the three loads of a
// player's save: the load dialog (0x401aa3), the command line's /sg= (game_frame 0x536d37) and the campaign menu's
// Resume Campaign (0x516876, the last save). Every other load (a tutorial's own save, a multiplayer game) is left to the
// game.
constexpr DWORD kRebuildMarkReturn = 0x534c15;
constexpr DWORD kDialogLoadReturn = 0x401aa8;
constexpr DWORD kCommandLineLoadReturn = 0x536d3c;
constexpr DWORD kResumeLoadReturn = 0x51687b;

const Var<int> kPlayerCityIndex{0x1312498}; // player_city_index (0x130f960 + 0x2b38): city_is_player 0x443fc0 reads it
const Var<int> kMultiplayer{0x10bc348 + 0x10}; // not 0 in a multiplayer game (0x4fae50)
constexpr DWORD kCities = 0xc07b80;            // empire_cities: 22 of 0x3c00 bytes
constexpr int kCityStride = 0x3c00, kCityCount = 22;
constexpr int kCityUsedAt = 4, kCityKindAt = 6; // +4 not 0: in use; +6 == 0: the player's city
constexpr DWORD kRecordSlots = 0x7dbf6;          // the record's 10 slots: the city chosen per campaign entry
constexpr int kSlotCount = 10;

core::diag::Feature g_feature{"the player's city kept after a load (games/emperor/player_city)"};
bool g_playerLoad = false; // a load of a player's save is going on
bool g_ourLoad = false;    // OurLoad

volatile unsigned char *Kind(int city)
{
    return reinterpret_cast<volatile unsigned char *>(kCities + g_imageShift + static_cast<DWORD>(city) * kCityStride +
                                                      kCityKindAt);
}

bool Used(int city)
{
    return *reinterpret_cast<volatile unsigned char *>(kCities + g_imageShift + static_cast<DWORD>(city) * kCityStride +
                                                       kCityUsedAt) != 0;
}

// The marks as they are: each city's +6, player_city_index, the city marked (the one city in use with +6 == 0; -1
// none, -2 more than one) and the player's city (the marked one when it is also player_city_index; -1 otherwise).
struct Marks {
    unsigned char kind[kCityCount];
    int index;
    int marked;
    int player;
};

void Read(Marks *m)
{
    int marked = -1, count = 0;
    for (int i = 0; i < kCityCount; ++i) {
        m->kind[i] = *Kind(i);
        if (Used(i) && m->kind[i] == 0) {
            marked = i;
            ++count;
        }
    }
    m->index = *kPlayerCityIndex;
    m->marked = count == 1 ? marked : (count == 0 ? -1 : -2);
    m->player = (count == 1 && marked == m->index) ? marked : -1;
}

// "city 3", "no city", "several cities" for the log.
void Name(char *out, size_t size, int marked)
{
    if (marked >= 0) {
        std::snprintf(out, size, "city %d", marked);
    }
    else {
        std::snprintf(out, size, "%s", marked == -1 ? "no city" : "several cities");
    }
}

struct Call {
    Marks before;
    core::diag::Restore *undo;
    void *record;  // the campaign record (the marking's this)
    int campaign;  // its slot the marking used
};

void ReadBefore(void *v)
{
    Read(&static_cast<Call *>(v)->before);
}

// After the game's marking: the save's own marks back when the game changed them.
void PutBack(void *v)
{
    auto *c = static_cast<Call *>(v);
    const Marks &before = c->before;
    Marks after;
    Read(&after);
    char game[32];
    Name(game, sizeof(game), after.marked);
    if (before.player < 0) {
        char save[32];
        Name(save, sizeof(save), before.marked);
        core_log("player city: the save's marks do not agree (%s marked, player_city_index %d): the game's marking "
                 "is kept (%s)",
                 save, before.index, game);
        return;
    }
    // Cities in use whose +6 changed (the marking turns the save's city to 2 and its own to 0: two in practice), put
    // back through the undo list; cities not in use (their +6 is not the player's mark; 2 in every save seen) put
    // back first, directly.
    int used = 0, unused = 0;
    for (int i = 0; i < kCityCount; ++i) {
        if (after.kind[i] != before.kind[i]) {
            ++(Used(i) ? used : unused);
        }
    }
    if (used == 0 && unused == 0 && after.index == before.index) {
        core_log("player city: the game marked the save's own city %d after the load", before.player);
        return;
    }
    if (used + 2 > core::diag::Restore::kMax) {
        core_log("player city: the game changed %d cities' marks: too many to put back, the game's marking is kept "
                 "(%s; the save's is city %d)",
                 used, game, before.player);
        return;
    }
    for (int i = 0; i < kCityCount; ++i) {
        if (!Used(i) && after.kind[i] != before.kind[i]) {
            *Kind(i) = before.kind[i];
        }
    }
    for (int i = 0; i < kCityCount; ++i) {
        if (Used(i) && after.kind[i] != before.kind[i]) {
            c->undo->Set(Kind(i), before.kind[i]);
        }
    }
    c->undo->Set(kPlayerCityIndex.ptr(), before.index);
    // The record's slot names the save's city from now on, as the game itself does for an open play save (0x587b10
    // copies the save's city into the first slot): starting the map again (the mission start 0x42e99b marks the city
    // from this slot and opens its map) then keeps the save's city instead of one an earlier save left.
    if (c->campaign >= 0 && c->campaign < kSlotCount) {
        c->undo->Set(reinterpret_cast<volatile unsigned char *>(static_cast<BYTE *>(c->record) + kRecordSlots +
                                                                c->campaign),
                     static_cast<unsigned char>(before.player));
    }
    core_log("player city: the save's own city %d kept (the game had marked %s after the load; campaign slot %d now "
             "names it)",
             before.player, game, c->campaign);
}

void Mark(void *record, int campaign, DWORD caller, Mark_fn original)
{
    if (!g_playerLoad || caller != kRebuildMarkReturn || !core::diag::Enabled(g_feature)) {
        original(record, nullptr, campaign);
        return;
    }
    core::diag::Restore undo;
    Call call{{}, &undo, record, campaign};
    if (!core::diag::Guarded(g_feature, &ReadBefore, &call)) {
        original(record, nullptr, campaign); // logged by the guard; the feature is off
        return;
    }
    original(record, nullptr, campaign);
    // A fault while putting the marks back undoes what was put back through the list: the game's own marking stays.
    if (core::diag::Guarded(g_feature, &PutBack, &call, &undo)) {
        undo.Forget();
    }
}

void __fastcall Mark_detour(void *record, void *, int campaign)
{
    Mark(record, campaign, GameAddress(__builtin_return_address(0)), Original(o_Mark, kMark));
}

} // namespace

void OurLoad(bool on)
{
    g_ourLoad = on;
}

void BeforeLoad(DWORD caller)
{
    const bool ours = std::exchange(g_ourLoad, false);
    g_playerLoad = (caller == kDialogLoadReturn || caller == kCommandLineLoadReturn || caller == kResumeLoadReturn ||
                    ours) &&
                   *kMultiplayer == 0;
}

void AfterLoad()
{
    g_playerLoad = false;
}

void MarkForTest(void *record, int campaign, DWORD caller, Mark_fn original)
{
    Mark(record, campaign, caller, original);
}

bool Attach()
{
    if (!Matches(kMark) || !Install(kMark, &Mark_detour, o_Mark)) {
        core_log("player city: %s at 0x%lx not hooked: the game may mark another city as the player's after a load",
                 kMark.name, kMark.address);
        return false;
    }
    return true;
}

} // namespace emperor::player_city
