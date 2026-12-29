// The game's save_game_load, hooked once for every module that needs to know about a load (a hook site can be hooked
// only once): before the game reads the file, the player's city (games/emperor/player_city) learns who asked for it;
// after it, the zoom (games/emperor/zoom) goes back to its starting value. In a run with our own save format, that
// module (games/emperor/save_svx) is asked first which file the game reads, and may refuse it: then no other module is
// told and the game's function is not called.
#pragma once

#include "core/lang/strings.h"

namespace emperor::game_load {

// After the modules that use it attached. False (logged) when the site does not match.
bool Attach();

// Only the hook, before the modules it tells attached (they are told from Attach on). False when the site does not
// match or the hook could not be installed.
bool HookLoading();

// The game opens a save so that others may read it meanwhile (a patch of HookLoading's); false: for itself
// alone, as the original does, which fails while anyone else has it open.
bool SharesSaves();

// The save given on the command line (/sg=, read by game_frame at 0x536d37) was refused: true once, with the reason
// for the player. The game goes on to the city with none read; the caller brings the main menu.
bool StartRefused(const core::lang::Str **why);

// ---- The offline test ----
using LoadGame_fn = int(__cdecl *)(const char *, int);
void SetSharesForTest(bool shares);
bool ShareSavesForTest(); // only the patch
// The detour's body with the game's function; told: as after Attach.
int LoadForTest(const char *path, int flag, LoadGame_fn game, bool told, unsigned long caller = 0);

} // namespace emperor::game_load
