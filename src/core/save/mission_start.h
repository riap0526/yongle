// The save of a mission's start, for Replay map. The games keep one such save, autosave_replay, of the mission begun
// last; a player who loads another game needs another one. Here: a copy of the start of every mission that goes on from
// an earlier city, kept beside the saves, and the start of a given mission looked for in all of them. What a mission is
// and when two are the same is the game layer's; nothing here knows a game address. The paths are the game's (ANSI).
#pragma once

#include "core/lang/strings.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace core::save::mission_start {

// A save as the game layer's reader of saves sees it, checked to its end.
struct File {
    std::vector<unsigned char> bytes;
    std::vector<unsigned char> mission; // what says whose it is; empty: it could not be read that far
    bool ours = false;                  // our format, not the game's own
    const core::lang::Str *refusal = nullptr; // why it cannot be read now, a sentence for the player; nullptr: it can
};
// False: no such file.
using Read_fn = bool (*)(const std::string &path, File *out);

struct Found {
    bool found = false;
    std::string path;
    File file;
    bool current = false;          // the very file the game's own replay reads
    bool kept = false;             // the copy we keep of this mission's start
    const core::lang::Str *refusal = nullptr; // not found, but there is a file of it that cannot be read: why
};

struct Wanted {
    using Same_fn = std::function<bool(const std::vector<unsigned char> &mission)>;

    // folder: the player's saves, with the '\' at the end; replay: the game's own name of the start's save
    // ("autosave_replay.sav"); kept: the name of our copy (KeptName), "" when none is kept of this mission; same: whether
    // a save's File::mission is a start of the mission looked for.
    Wanted(std::string folder, std::string replay, std::string kept, Same_fn same, Read_fn read)
        : folder(std::move(folder)), replay(std::move(replay)), kept(std::move(kept)), same(std::move(same)), read(read)
    {
    }

    std::string folder, replay, kept;
    Same_fn same;
    Read_fn read;
};

// In this order: the game's own file, our copy, the older ones ("autosave_replay-old1" and so on).
Found Find(const Wanted &w);

// The two files a name of the game's can be (its own format and ours), the one the game would read first.
std::vector<std::string> Both(const std::string &game);

// The name of our copy: "start_", the campaign's letters and digits, numbers ("_2") and a checksum of the campaign's
// whole name. What is in the file decides whose it is; the name is for a person who looks into the folder.
std::string KeptName(const std::string &campaign, const std::string &numbers);

// Keeps file as folder + name (a newer one of the same name replaces it). False: why.
bool Keep(const std::string &folder, const std::string &name, const File &file, std::string *why);

} // namespace core::save::mission_start
