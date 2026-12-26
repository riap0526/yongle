// A campaign's file (Campaigns\<name>.pak, or Campaigns\<name>\<name>.pak for one with files of its own) read by itself:
// whether the game can read it, and what it says of one mission. No game address and nothing of the game touched; the
// names and paths are the game's (ANSI), relative to the current folder as the game's.
//
// The file (Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e; read by 0x432e40): the game's zlib container, the campaign
// first and then each mission's map, and after the last block 15 numbers: 0xaaabcdef, 0x3c, the ends of the first two
// parts, where the 2nd to the 10th mission's map begins, the number of missions, 0xaaabcdef (then 4 and 0xaaaabbcc,
// not looked at). The first mission's map begins where the second part ends. One for several players has no map in it (the game takes one of the Cities folder
// then, 0x43ad2b). The campaign, unpacked: a word (its version), 16 bytes, one byte (1: the file belongs
// in a folder of its own), 4 bytes (its number, negative for none); further on ten missions of 0x164 bytes, laid out as
// at 0x9d0c30 in memory.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace emperor::campaign_file {

inline constexpr char kBase[] = "Campaigns\\";
constexpr int kMissions = 10;
constexpr std::size_t kMissionSize = 0x164;

// How a mission's city begins (its record's +0x58).
constexpr int kOwnMap = 0, kEarlierCity = 2;

enum class State {
    Ok,
    Missing,
    Damaged, // cannot be opened, cut short, a block does not unpack; or not where the file itself says it belongs
    Unknown, // whole, but not laid out as known: nothing said about it
};

struct Mission {
    int number = 0;  // from 1
    int next = 0;    // +0x54: 3 in the last one
    int opening = 0; // kOwnMap, kEarlierCity
    std::string title;
    bool map = false; // its own map is in the file (false in a multiplayer campaign too)
};

struct Campaign {
    State state = State::Missing;
    std::string path;      // the file read
    bool inFolder = false; // it is in a folder of its own
    int last = -1;         // the last mission, from 0
    Mission missions[kMissions];
    std::string why; // for the log, when not Ok
};

// inFolderFirst: where the game looks at the moment (it keeps what the campaign read last said). The file taken is one
// that is where it says it belongs: the game reads the map again from there.
Campaign Read(const std::string &base, const std::string &name, bool inFolderFirst);

// Whether there is such a file in either place.
bool Exists(const std::string &base, const std::string &name);

// A mission's record from memory or from a file (kMissionSize bytes; the title of a saved game's is the campaign's name).
Mission ReadMission(const unsigned char *record);

// Whether the ten records in memory (0x9d0c30) are this campaign's.
bool SameMissions(const Campaign &c, const unsigned char *records);

// The mission whose map mission k (from 0) is played on, as the game finds the name of a kept city's file (0x43b500);
// -1: none. ownMap, from: ten bytes; names: ten of 260.
int CityOf(const unsigned char *ownMap, const char (*names)[260], const unsigned char *from, int k);

// Whether every block of a file in the game's container unpacks (a map of the Cities folder).
bool Unpacks(const std::string &path, std::string *why);

} // namespace emperor::campaign_file
