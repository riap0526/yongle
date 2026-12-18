// See game_load.h. Evidence: Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e.
#include "games/emperor/game_load.h"

#include "core/log.h"
#include "games/emperor/deterministic.h"
#include "games/emperor/player_city.h"
#include "games/emperor/site.h"
#include "games/emperor/zoom.h"

namespace emperor::game_load {
namespace {

// save_game_load(path, 1): __cdecl, 2 arguments (the callers push 2 and pop 8), ret; game_frame 0x536d37 (/sg=), the
// file dialog 0x401aa3, starting a mission 0x516876 and two more call it (Zeus's save_game_load 0x50e610).
const Site kSaveGameLoad{"save_game_load", 0x534a30, {0x64, 0xa1, 0x00, 0x00, 0x00, 0x00, 0x6a, 0xff}};

using SaveGameLoad_fn = int(__cdecl *)(int, int);
SaveGameLoad_fn o_SaveGameLoad;

int __cdecl SaveGameLoad_detour(int path, int flag)
{
    emperor::player_city::BeforeLoad(GameAddress(__builtin_return_address(0)));
    const int r = Original(o_SaveGameLoad, kSaveGameLoad)(path, flag);
    emperor::player_city::AfterLoad();
    emperor::zoom::OnGameLoaded();
    emperor::deterministic::AfterLoad(); // a deterministic run: the simulation's random states start here
    return r;
}

} // namespace

bool Attach()
{
    if (!Matches(kSaveGameLoad) || !Install(kSaveGameLoad, &SaveGameLoad_detour, o_SaveGameLoad)) {
        core_log("game load: %s not hooked: a loaded game keeps the zoom it had, and the game may mark another city "
                 "as the player's after a load",
                 kSaveGameLoad.name);
        return false;
    }
    return true;
}

} // namespace emperor::game_load
