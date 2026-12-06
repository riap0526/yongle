// The game's save_game_load, hooked once for every module that needs to know about a load (a hook site can be hooked
// only once): before the game reads the file, the player's city (games/emperor/player_city) learns who asked for it;
// after it, the zoom (games/emperor/zoom) goes back to its starting value.
#pragma once

namespace emperor::game_load {

// After the modules that use it attached. False (logged) when the site does not match.
bool Attach();

} // namespace emperor::game_load
