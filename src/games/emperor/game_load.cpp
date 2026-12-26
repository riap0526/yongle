// See game_load.h. Evidence: Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e.
#include "games/emperor/game_load.h"

#include "core/log.h"
#include "games/emperor/deterministic.h"
#include "games/emperor/player_city.h"
#include "games/emperor/save_svx.h"
#include "games/emperor/site.h"
#include "games/emperor/zoom.h"

namespace emperor::game_load {
namespace {

// save_game_load(path, 1): __cdecl, 2 arguments (the callers push 2 and pop 8), ret; game_frame 0x536d37 (/sg=), the
// file dialog 0x401aa3, starting a mission 0x516876 and two more call it (Zeus's save_game_load 0x50e610).
const Site kSaveGameLoad{"save_game_load", 0x534a30, {0x64, 0xa1, 0x00, 0x00, 0x00, 0x00, 0x6a, 0xff}};

LoadGame_fn o_SaveGameLoad;
bool g_hooked = false, g_told = false;
constexpr DWORD kStartRead = 0x536d3c; // where game_frame's read of the command line's save returns
const core::lang::Str *g_startRefused = nullptr;

int Read(const char *path, int flag, LoadGame_fn game, DWORD caller)
{
    const char *use = emperor::save_svx::BeginLoad(path);
    if (!use && path) {
        return 1; // refused, before anything of the city changed: as the game when it cannot open the file
    }
    if (g_told) {
        emperor::player_city::BeforeLoad(caller);
    }
    const int r = game(use, flag);
    emperor::save_svx::EndLoad(r);
    if (g_told) {
        emperor::player_city::AfterLoad();
        emperor::zoom::OnGameLoaded();
        emperor::deterministic::AfterLoad(); // a deterministic run: the simulation's random states start here
    }
    return r;
}

int Load(const char *path, int flag, LoadGame_fn game, DWORD caller)
{
    if (caller != kStartRead) {
        return Read(path, flag, game, caller);
    }
    emperor::save_svx::HoldRefusal();
    const int r = Read(path, flag, game, caller);
    emperor::save_svx::RefusedSave refused;
    if (emperor::save_svx::TakeRefusal(&refused)) {
        g_startRefused = refused.why;
    }
    return r;
}

int __cdecl SaveGameLoad_detour(const char *path, int flag)
{
    return Load(path, flag, Original(o_SaveGameLoad, kSaveGameLoad), GameAddress(__builtin_return_address(0)));
}

} // namespace

bool HookLoading()
{
    g_hooked = g_hooked ||
               (Matches(kSaveGameLoad) && Install(kSaveGameLoad, &SaveGameLoad_detour, o_SaveGameLoad));
    return g_hooked;
}

bool StartRefused(const core::lang::Str **why)
{
    *why = g_startRefused;
    g_startRefused = nullptr;
    return *why != nullptr;
}

int LoadForTest(const char *path, int flag, LoadGame_fn game, bool told, DWORD caller)
{
    g_told = told;
    return Load(path, flag, game, caller);
}

bool Attach()
{
    g_told = true;
    if (!HookLoading()) {
        core_log("game load: %s not hooked: a loaded game keeps the zoom it had, and the game may mark another city "
                 "as the player's after a load",
                 kSaveGameLoad.name);
        return false;
    }
    return true;
}

} // namespace emperor::game_load
