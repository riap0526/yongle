// The files of our own save format (core/save/svx) beside the game's own: which of the two of a name is read, the
// game's looks for a file by its own name answered for ours too, our files in a folder that is being deleted, and the
// game's own save inside a file of ours. Nothing here knows a game address: the game layer gives its extensions, its
// mark, its own file functions and the walk through its own save format.
//
// Nothing is logged here (the game layer says what happened, in its own lines). Paths are the game's (ANSI,
// core/save/file_names).
//
// Threads: any (no globals).
#pragma once

#include "core/save/svx.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace core::save::svx_files {

// The extensions of our format, the same in every game: a save the player sees in the save window, and a city a game
// keeps for a later mission or a colony, which no list of saves shows.
constexpr char kSave[] = ".svx", kLinkedCity[] = ".svc";

// The game's extension of a kind of file and ours, with their dots: a file is "<name><game>" or "<name><ours>".
struct Pair {
    Pair(const char *game, const char *ours) : game(game), ours(ours)
    {
    }

    const char *game;
    const char *ours;
};

bool EndsWith(const std::string &s, const char *tail); // letter case ignored
// "<name><game>" -> "<name><ours>"; any other path as it is.
std::string OursName(const std::string &path, const Pair &ext);
// The path without either extension; any other path as it is.
std::string Stem(const std::string &path, const Pair &ext);

// Whether the file is there and starts as a file of ours with this mark (its name does not say).
bool IsOurs(const std::string &path, const char (&mark)[svx::kMarkSize + 1]);

// Whether the file is one to check as ours, never one for the game: it is ours, or it has an extension of ours and
// does not start as the game's own saves do (its start is damaged, or another program has the file). The game does not
// check what it reads: it clears its city and ends, or takes the file for a very old save.
// The extension alone is not enough: a city kept under it is as it came, which may be the game's own format.
// gamesOwn: whether a save of the game's own can start with these four bytes.
using GamesOwn_fn = bool (*)(uint32_t first);
bool MayBeOurs(const std::string &path, const char (&mark)[svx::kMarkSize + 1], GamesOwn_fn gamesOwn);

// The file to read when the game asks for path. chosen (a full path; empty: none), the player's choice, when it is of
// the same name. Else for "<name><game>": ours when the game's own is not there, or ours is as new or newer (whole
// seconds: a FAT drive keeps two; of the same second ours is the one, an export gives the game's own file its time).
// Any other path as it is.
// Also while our reader is off: the game layer then refuses ours, and never gives the game the other file of the name in
// its place, which is another city, nor a name with no file, for which the game would give up its city.
std::string Pick(const std::string &path, const std::string &chosen, const Pair &ext);
// After ours was written and the game's own of the name is still there: Pick must give ours. It has the later time, unless
// the clock was put back since the other was written: then ours gets the other's time. False: that could not be done.
bool MakeNewer(const std::string &ours, const std::string &games);

// The game's own look for a file: its answer, and when there is none, ours of the same name, or the file a name of ours
// stands for (core/save/file_names). exists and open are the game's own functions (a file it opens, it closes itself
// with its own C library; of a name that stands for a file it gets the null device: it only wants to know that there is
// one).
using Exists_fn = int(__cdecl *)(const char *path);
using Open_fn = void *(__cdecl *)(const char *path, const char *mode);
int ExistsEither(const char *path, Exists_fn exists, const Pair &ext);
void *OpenEither(const char *path, const char *mode, Open_fn open, const Pair &ext);
// The game's own look at a file's extension (_stricmp with its own: 0 when it is that one): 0 for ours too.
int CompareEither(const char *extension, const char *wanted, const Pair &ext);

// Whether the folder (its path with the '\' at the end) has any file with this extension.
bool AnyWith(const std::string &folder, const char *extension);

// Deletes for good the files of a player's folder whose names end with one of these: ours, when the game deletes a
// player's own saves and then the folder. folder: as the game has it, "save\<name>". With no player chosen in its list it
// deletes "save\", the folder of all of them: nothing is deleted then.
struct Removed {
    int deleted = 0;
    int kept = 0; // could not be deleted
};
Removed RemoveOurs(const std::string &folder, const std::vector<const char *> &endings);

// What the game layer knows of its own save format, for the game's save inside a file of ours.
struct GameFormat {
    // Where the game's own save that starts at data ends, every length in it checked against size on the way; false
    // with why when it does not check out.
    using End_fn = bool (*)(const unsigned char *data, size_t size, size_t *end, std::string *why);

    GameFormat(const char (&mark)[svx::kMarkSize + 1], uint32_t count0, uint32_t count1, uint32_t count2, End_fn end)
        : mark(mark), counts{count0, count1, count2}, end(end)
    {
    }

    const char (&mark)[svx::kMarkSize + 1];
    uint32_t counts[3]; // the original game's record counts, in the order of svx::Header::highest
    End_fn end;
};

enum class Contents {
    GameSave, // the original game's own save of that city, whole
    Damaged,  // it does not check out
    WentPast, // the city ever had more than the original game's counts
};

struct GameSave {
    const unsigned char *data = nullptr; // into the file's bytes
    size_t size = 0;
    bool hasParent = false; // the file carries the parent city's
};

// The original game's save in a file of ours, or in one of the game's own (then the file itself), when the game could
// have written it for that city: not marked as past the game's counts, no records past them, the highest numbers
// within them, and its one section of the game's blocks ends exactly where the section does. parent (nullptr: not
// wanted) gets the parent city's file. why, for the log, when it is not Contents::GameSave.
Contents FindGameSave(const GameFormat &format, const unsigned char *data, size_t size, GameSave *out,
                      std::vector<unsigned char> *parent, std::string *why);

} // namespace core::save::svx_files
