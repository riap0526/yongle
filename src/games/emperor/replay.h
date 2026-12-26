// Replay map starts the mission of the city in memory again, or says what is missing and leaves the player where they
// are; the game itself leaves the city first and then goes on with an empty one when the campaign's file is not there.
//
// - A mission of a campaign with a map of its own: the campaign's file has to be there and hold that map; the game's own
//   way then (the briefing, then the map).
// - One that goes on with the city of an earlier mission: the save of its start (core/save/mission_start: autosave_replay,
//   the copy we keep of the start of each such mission, or an older autosave_replay). Without one, the city kept for it,
//   but only when that is the city of the mission before it: the game keeps one file for all missions of a city and
//   writes it again when the mission being replayed is won, which would bring back the finished city.
// - Open Play: started again with the city's own settings (games/emperor/open_play); the game opens the options window.
// - A city from a map file, a multiplayer game, any other kind: as the game does it, a map file only looked for first.
//
// Three hooks: the replay itself (0x42f500: the File menu, our pause menu and the button after a lost mission), the
// question whether that button is there (0x42f3a0: always, so that it can say why not), and the button (0x591e70, which
// fades the music out before the replay: not when there will be none).
//
// Failures: an error while looking leaves the game's own replay; one while an Open Play is started leaves the player at
// the campaign menu. Either way the feature is off for the rest of the run. Emperor.exe 1.0.1.0 (SHA256
// 6373328b...53c0e). Game thread.
#pragma once

#include "games/emperor/site.h"

namespace emperor::replay {

// After game_menu (its box, and its check of 0x42f500's first bytes), autosave and save_svx.
void Attach();

const Detour *Detours(int *count);

// For the offline test: attached on the test's fake functions, and what the autosave calls after a mission's start.
void AttachForTest();
void MissionSavedForTest();

} // namespace emperor::replay
