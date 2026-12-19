// A save at a chosen day, for comparing two automatic runs of the same city (an unattended test only): the run's
// environment asks for IMPRESSIONS_SAVE_AT="<days>" and the game saves the city by itself once that many days have
// passed since the first tick it ran, at the end of that tick, as compare.sav in the player's save folder. The save
// goes through the game's own autosave (its request word and its file name text), so it is written where and how the
// game writes its own: the moment is a tick, not a frame or a time, and two runs save at the same tick.
//
//   off             the variable is there and nothing is done (the twin of a run that saves, with the same
//                   environment layout)
//   <days>          save once <days> days (1..100000) have passed
//   <days>,break    the same, and at half the days the bound of the figures' tick loop (the list's size, 2,000) is lowered to
//                   1,000: the figures from 1,000 on stop moving, as a missed constant would leave them. A run that
//                   must compare DIFFERENT (it proves the comparison sees such a fault).
//   <days>,uncut    the same save, with the larger tables written whole (16,000 buildings, 8,000 figures: the
//                   comparison then sees what the slots past the game's counts hold); only this file, never a
//                   player's save
//
// With the variable set (off too), the game's "no free building, figure or route number" is logged each time
// (games/emperor/larger_tables). A save the larger tables refuse (the city is larger than the save file holds): logged,
// nothing saved, and "saved" fails with that reason.
//
// Without the variable, or in a run nobody started for a test (core/diag/autorun Requested() false), nothing here
// runs. Any other value, a site that does not match or a fault: logged, nothing saved, and the script's "wait game
// saved" fails at once (the run is not taken for a comparison). Game thread.
#pragma once

namespace emperor::save_at {

// From the game layer's attach, after autosave's (its hooks call in here).
void Attach();

// sim_after_tick's detour, before the game's function: true when the game is to save now (the request is set).
void BeforeTick();
// After it: logs the save.
void AfterTick();

// The game's text select (group, index, the text the game goes on with): the file name while the save is under way.
const char *Text(int group, int index, const char *text);

// The script's condition (core/diag/autorun.h Game::waits): "saved".
extern const char kWaits[];
int Wait(const char *name, char *why, int size);

// ---- The rules alone (no game memory), for the offline tests. ----
struct Asked {
    bool on = false;    // a save asked for ("off": false)
    long days = 0;
    bool brk = false;   // ",break"
    bool uncut = false; // ",uncut"
};
// The variable's value (trailing spaces dropped): false when it is not one of the forms above.
bool Parse(const wchar_t *value, Asked *out);

} // namespace emperor::save_at
