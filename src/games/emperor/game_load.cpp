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

// save_game_load opens the file (0x447c90, a CFile) with mode 0, for itself alone (0x77c239): while anyone else reads it,
// our own preview in the save window too, that fails, and the game has emptied the city by then. The mode's
// shareDenyWrite (0x20) goes into the push at 0x534a9d: others may read, nobody writes a file the game is halfway through.
// 0x447c90 looks at the two lowest bits only for what the file is opened for.
const Site kOpenSave{"save_game_load: the open of its file", 0x534a9b, {0x6a, 0x00, 0x6a, 0x00, 0x50, 0x8d, 0x4c, 0x24}};
constexpr DWORD kOpenMode = 0x534a9e;
constexpr BYTE kShareRead = 0x20;

LoadGame_fn o_SaveGameLoad;
bool g_hooked = false, g_told = false, g_shares = false;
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
    core_log("game load: the game's reading returned %d (%s)", r, r == 0 ? "read" : "it could not open the file");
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

void ShareSaves()
{
    g_shares = false;
    auto open = kOpenSave;
    open.address += g_imageShift;
    if (!Matches(open)) {
        core_log("game load: %s at 0x%lx does not match: the game opens a save for itself alone", kOpenSave.name,
                 static_cast<unsigned long>(kOpenSave.address));
        return;
    }
    g_shares = PatchCode(kOpenMode + g_imageShift, &kShareRead, 1);
}

} // namespace

bool HookLoading()
{
    if (g_hooked) {
        return true;
    }
    g_hooked = Matches(kSaveGameLoad) && Install(kSaveGameLoad, &SaveGameLoad_detour, o_SaveGameLoad);
    if (g_hooked) {
        ShareSaves();
    }
    return g_hooked;
}

bool SharesSaves()
{
    return g_shares;
}

bool ShareSavesForTest()
{
    ShareSaves();
    return SharesSaves();
}

void SetSharesForTest(bool shares)
{
    g_shares = shares;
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
