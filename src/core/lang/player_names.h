// The names a player can take from the game's lists, shown in the language in use. A player's name is the name of a folder and
// of a file, so the game keeps the English one (core/lang/originals.h) and so do its files and saves: a name is only looked up
// where it is drawn. One that is, letter for letter, the English of a list's gets the language's of the same text, whether it
// was taken from the list or typed, now or years ago; any other is the player's own.
//
// Two names of the lists that are the same in the language both stay English: the player could not tell them apart.
//
// Threads: the game thread.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace core::lang::player_names {

// A list of names among the game's texts: a group and its texts from the first name to the last.
struct List {
    int group, first, last;
};
struct Game {
    const List *lists;
    int count;
    const char *(*text)(int group, int index); // the text the game has loaded now, in the language in use
    Game(const List *lists, int count, const char *(*text)(int group, int index)) : lists(lists), count(count), text(text) {}
};

// After core::lang::originals::Attach, which has the English texts.
void Attach(const Game &game);

// The name to show for the one the game has, in the letters the game draws its texts in. False: that one, also after an error.
bool Shown(std::string_view name, std::string *shown);

// The box in which the name of a new player is typed.
struct Box {
    char *text;   // what is typed, with room for size bytes; the player's name is made of it
    size_t size;
    int *cursor, *length; // in bytes
};
// Before each picture of the box. A name taken from the list is one thing in it: true: draw *shown in place of the text (the
// cursor is after its end), until something is typed. Then the English name goes as a whole: none of it is left when a letter
// was deleted, and only what was typed when something was added. False: the text itself, which may have changed.
bool InBox(const Box &box, std::string *shown);

} // namespace core::lang::player_names
