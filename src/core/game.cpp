// The game's info for the core (core/game.h).
#include "core/game.h"

namespace {

// Neutral values until the entry point sets the game's (the offline tests that do not set one).
const core_game_info kNoGame = {"engine", "Engine", "dev", L"Engine", L"engine.ini", "engine.ini", 1024, 768,
                                nullptr, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr,
                                0, nullptr};
const core_game_info *g_game = &kNoGame;
bool g_noLowScreens = false;

} // namespace

extern "C" void core_game_set(const core_game_info *info)
{
    g_game = info ? info : &kNoGame;
}

extern "C" const core_game_info *core_game(void)
{
    return g_game;
}

extern "C" int core_game_min_height(void)
{
    return !g_noLowScreens && g_game->min_height > 0 && g_game->min_height < g_game->native_height
               ? g_game->min_height
               : g_game->native_height;
}

extern "C" void core_game_no_low_screens(void)
{
    g_noLowScreens = true;
}
