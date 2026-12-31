// The held figure records freed when a city is loaded (people_room.h).
#include "games/emperor/people_room.h"

#include "core/diag/autorun.h"
#include "core/diag/guard.h"
#include "core/log.h"
#include "core/sim/people_room.h"
#include "games/emperor/larger_tables.h"

namespace emperor::people_room {
namespace {

using core::site::At;

// figure_free_queue_rebuild (Emperor.exe 1.0.1.0): push esi; mov ecx, 0x1032678 (the queue); call 0x4ebbf0.
const Site kRebuild{"figure_free_queue_rebuild", 0x4e9fe0, {0x56, 0xb9, 0x78, 0x26, 0x03, 0x01, 0xe8, 0x05}};

constexpr DWORD kFigureList = 0x10315d8;  // figure_list; its vector's begin and end:
constexpr DWORD kBegin = 8, kEnd = 0xc;   // (larger_tables.cpp reads the same two)
constexpr int kKind = 0x12, kState = 0x16; // bytes of a figure; state 0 free, 1 in use, 2 to be removed
// The multiplayer object's flags (0x10bc348, returned by 0x408ac0): not 0 in a multiplayer game (0x4fae50 tests it;
// save_load_rebuild itself reads it at 0x534c83 just before the rebuild; games/emperor/player_city reads it too).
const Var<int> kMultiplayer{0x10bc348 + 0x10};

// The multiplayer game's start (__thiscall on the multiplayer object 0x10bc348, one argument, ret 4; returns a byte in
// al, 0 at 0x4fb590 and 1 at 0x4fb8b0, that the detour hands on; it loads the
// saved game at 0x4fb73a or starts the map at 0x4fb6ca). It clears the flags above on its way in (0x4fb548 -> 0x5004f0
// -> 0x4fca20) before it loads, so while it runs the flags alone may not tell a multiplayer load. None of the single
// player's loads goes through it (the load dialog 0x401aa3, /sg= 0x536d37 and a mission's start 0x42e8aa call
// save_game_load or save_load_rebuild directly). Its callers: 0x42f611, only when the flags are not 0 (0x42f5f4),
// 0x4493b5 and 0x4ec30d (the main menu's Multiplayer).
const Site kMultiplayerStart{"multiplayer_game_start", 0x4fb530, {0x81, 0xec, 0x0c, 0x01, 0x00, 0x00, 0x53, 0x55}};

core::diag::Feature g_feature{"room for people (games/emperor/people_room)"};

void(__cdecl *o_Rebuild)() = nullptr;
char(__fastcall *o_MultiplayerStart)(void *, void *, int) = nullptr;
// Inside the multiplayer start (a depth: it is not known to nest). A C++ exception of the game's unwinding through it
// leaves this above 0, so the figures are only counted from then on: the original game's behavior.
int g_multiplayerStart = 0;
bool g_startHooked = false;
bool g_installed = false;
bool g_reclaim = false;
const char *g_why = "not attached";

bool Held(const BYTE *figure)
{
    return figure[kState] == 2 && figure[kKind] == 0;
}

struct Pass {
    bool free;
    int records;
};

void Body(void *p)
{
    Pass &pass = *static_cast<Pass *>(p);
    const DWORD begin = *At<volatile DWORD>(kFigureList + kBegin);
    const DWORD end = *At<volatile DWORD>(kFigureList + kEnd);
    const int count = begin && end > begin ? static_cast<int>((end - begin) / 4) : 0;
    pass.records = FreeHeld(reinterpret_cast<const DWORD *>(begin), count, pass.free);
}

void __cdecl Rebuild_detour()
{
    if (core::diag::Enabled(g_feature)) {
        const char *kept = !g_reclaim             ? "original"
                           : g_multiplayerStart > 0 ? "a multiplayer game's start: only counted"
                           : *kMultiplayer != 0     ? "a multiplayer game: only counted"
                                                    : nullptr;
        Pass pass{kept == nullptr, 0};
        if (core::diag::Guarded(g_feature, &Body, &pass)) {
            if (pass.free) {
                core_log("emperor: people room: %d held figure records freed", pass.records);
            }
            else {
                core_log("emperor: people room: %d held figure records kept (%s)", pass.records, kept);
            }
        }
        else {
            core_log("emperor: people room: the held figure records were not freed (a fault): the game's own rebuild");
        }
    }
    Original(o_Rebuild, kRebuild)();
    emperor::larger_tables::AfterRebuild();
}

char __fastcall MultiplayerStart_detour(void *self, void *, int a)
{
    ++g_multiplayerStart;
    const char result = Original(o_MultiplayerStart, kMultiplayerStart)(self, nullptr, a);
    --g_multiplayerStart;
    return result;
}

void Choose(bool automatic)
{
    const core::sim::people_room::Choice c = core::sim::people_room::Choose(automatic);
    g_reclaim = c.reclaim;
    g_why = c.why;
}

} // namespace

int FreeHeld(const DWORD *slots, int count, bool free)
{
    int records = 0;
    for (int n = 1; n < count; ++n) {
        BYTE *figure = reinterpret_cast<BYTE *>(slots[n]);
        if (figure && Held(figure)) {
            ++records;
            if (free) {
                figure[kState] = 0;
            }
        }
    }
    return records;
}

bool ChooseForTest(bool automatic)
{
    Choose(automatic);
    return g_reclaim;
}

void Attach()
{
    Choose(core::diag::autorun::Requested());
    if (!Matches(kRebuild) || !Install(kRebuild, &Rebuild_detour, o_Rebuild)) {
        core::diag::Disable(g_feature, "figure_free_queue_rebuild does not match or could not be hooked");
        g_reclaim = false;
        core_log("emperor: people room: original (not installed: figure_free_queue_rebuild does not match the known "
                 "Emperor.exe or could not be hooked)");
        emperor::larger_tables::RebuildNotHooked();
        return;
    }
    g_installed = true;
    g_startHooked = g_reclaim && Matches(kMultiplayerStart) &&
                    Install(kMultiplayerStart, &MultiplayerStart_detour, o_MultiplayerStart);
    if (g_reclaim && !g_startHooked) {
        // Without it a multiplayer load could be freed on one computer only: the fix only counts everywhere.
        g_reclaim = false;
        g_why = "the multiplayer game's start could not be hooked";
    }
    core_log("emperor: people room: %s (%s)", g_reclaim ? "reclaim" : "original", g_why);
}

bool Installed()
{
    return g_installed;
}

bool Reclaims()
{
    return g_reclaim && core::diag::Enabled(g_feature);
}

bool MayBeMultiplayer()
{
    return !g_startHooked || g_multiplayerStart > 0 || *kMultiplayer != 0;
}

void StartHookedForTest(bool hooked)
{
    g_startHooked = hooked;
}

const Detour *Detours(int *count)
{
    static const Detour kDetours[] = {
        {&kRebuild, reinterpret_cast<void *>(&Rebuild_detour)},
        {&kMultiplayerStart, reinterpret_cast<void *>(&MultiplayerStart_detour)},
    };
    *count = static_cast<int>(sizeof(kDetours) / sizeof(kDetours[0]));
    return kDetours;
}

} // namespace emperor::people_room
