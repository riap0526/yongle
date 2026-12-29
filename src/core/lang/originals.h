// The game's texts that are names to it, in every language the English ones. It makes file and folder names of some of its
// texts, and a translated one may not be a name Windows can write (another code page), or is another name than the last
// time (an autosave that is not replaced any more, a player's saves not found). By others it finds something (a field in an
// adventure's or a campaign's text file, its own window, the end of a list), which it does not find by a translated one.
//
// - Those the game layer lists (Names; e.g. the autosaves' file names and the name a new player starts with): put back into
//   the texts the game has loaded, right after it loaded a language's file.
// - A name the game copies for a player (one clicked in a list of names, the one a new player's box starts with) and the
//   names of the cities: asked for with Text.
//
// The English ones come from the player's own text file, whatever language it is in.
//
// Threads: the game thread.
#pragma once

#include "core/hook/site.h"

#include <string>

namespace core::lang::originals {

// One of these texts; index -1: every text of the group.
struct NameText {
    int group, index;
};
struct Names {
    const NameText *list;
    int count;
};

// file: the game's text file, as the game opens it; text: where the game keeps the pointer to its texts; index: ... and
// each group's offset in them (8 bytes a group). names: the texts Keep puts back. base: the folder ("" in the game).
void Attach(const char *file, unsigned long text, unsigned long index, const Names &names, const std::string &base);

// The text of the English file, found as the game's lang_get_string finds it; nullptr: the file cannot be read or has
// no such text. Valid until the program ends.
const char *Text(int group, int index);

// The game has just loaded a language's text file in place of this one.
void Keep(const char *english);

// call: where the game fetches a name for a player, by (group, index), into the pointer at selected, to copy it from
// there. From now on that pointer is the English text. A game can have several, all of the same function and pointer.
// False: the call is not the one known (logged).
bool AttachName(const core::site::Site &call, unsigned long selected);
// Told each English name the game takes so; nullptr: nobody.
inline void (*g_taken)(const char *english) = nullptr;

} // namespace core::lang::originals
