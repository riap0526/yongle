// Open Play started again with the settings of the city in memory, for Replay map (games/emperor/replay). The game only
// opens the options window again, with its own defaults; the city's settings are all in the save (cOpenPlay 0x12a7c18):
// the era and the four other choices, the city's map, the number seed, and the three monuments as they came out. Not in it
// is which of the monuments the player left to chance: each of those takes numbers from the same generator as the map and
// the player's place, so a wrong guess gives another city. What the save does have tells the guesses apart: they are
// tried until the new city's place and goods are those of the save.
//
// Emperor.exe 1.0.1.0 (SHA256 6373328b...53c0e). Game thread.
#pragma once

#include "games/emperor/site.h"

#include <string>
#include <vector>

namespace emperor::open_play {

constexpr int kMonuments = 3;
constexpr int kNone = -2, kRandom = -1; // a monument's slot: none, drawn

struct Settings {
    int era = 0, difficulty = 0, density = 0, relations = 0, disasters = 0; // as chosen in the options window
    int seed = 0;
    std::string map; // of the Cities folder, without ".map"; "": Random City
    int monuments[kMonuments] = {}; // as they came out
};

// What the start of an Open Play works out with its generator, and the save keeps: compared after a new start. Not the
// map drawn for a Random City: that is not in a save, and with other maps in the folder another one can come out.
struct Outcome {
    int city = 0, place = 0; // cOpenPlay +0x38, +0x3c
    int goods[36] = {};      // +0x40

    bool operator==(const Outcome &) const = default;
};

// One guess: the monuments as the options window would have given them (kRandom: drawn), and how many numbers they take.
struct Guess {
    int monuments[kMonuments];
    int draws;
};

// table: the monuments that can be drawn (0x85bfec, nine). Every way in which the monuments come out as in s, those that
// take the same count of numbers once (they give the same city: only the result and the generator's state go on), the
// ones with the most Random slots first: that a drawn monument is the one of the save by accident is unlikely.
std::vector<Guess> Guesses(const Settings &s, const int *table);

// The settings and the outcome of the city in memory.
Settings Now();
Outcome NowOutcome();
// The era's campaign ("Bronze Age"), "" for a number the game has no name for.
std::string EraName(int era);
// The settings are ones the options window can give; false: *why.
bool Known(const Settings &s, std::string *why);

// Open Play started again: every guess until the outcome is the one before, else the first one. False: no city came of it
// (a map file that cannot be read, no map for a Random City); the options window is open then, as by the game's own
// replay. The autosaves wait meanwhile, and the city that stays is saved once.
bool Reopen(const Settings &s, const Outcome &before);
// After an error in Reopen: the autosaves go on, an unfinished city is not saved, and no start is under way.
void AfterError();

bool SitesMatch();
// The hook that counts the maps read (after SitesMatch). False: it could not be installed.
bool Attach();
const Detour *Detours(int *count);

} // namespace emperor::open_play
