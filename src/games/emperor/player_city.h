// The player's city after loading a saved game. After reading a save the game marks the player's city again from
// its campaign record, a record that is not in the save: the game first reads it from the campaign's file in
// Campaigns\, and when that file is not there the record keeps what it had (zero at start, or what an earlier save
// left). A save can then come up with another city marked as the player's -- on the empire map, in the objectives,
// in trade -- even right after starting the game. When the player loads a save (the game's load dialog or the
// command line), the city the save itself marks is put back right after that marking, before the rest of the load
// uses it, and the campaign record's slot is set to that city (as the game does for an open play save), so starting
// the map again keeps it too. Nothing is written to the save; starting a mission or the next one from the campaign
// map, replaying a map and multiplayer games keep the game's own marking (there it applies the record's choice).
#pragma once

#include <windows.h>

namespace emperor::player_city {

// After the game's other hooks: the marking's hook. False (logged) when the site does not match.
bool Attach();

// From games/emperor/game_load's save_game_load hook: before the game reads the file (caller: the call's return
// address as the game's own address) and after the load.
void BeforeLoad(DWORD caller);
void AfterLoad();
// The next load is a player's save although our own code asks for it (Replay map: the save of a mission's start). false:
// after it, for one that was refused before it began.
void OurLoad(bool on);

// Offline test: the marking hook's work with the given original, as when save_load_rebuild calls it (caller: the
// return address as the game's own address).
using Mark_fn = void(__fastcall *)(void *record, void *edx, int campaign); // __thiscall: ecx = the campaign record
void MarkForTest(void *record, int campaign, DWORD caller, Mark_fn original);

} // namespace emperor::player_city
