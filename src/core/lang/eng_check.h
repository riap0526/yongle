// Checks that a game text file of another language can stand in for the English one the game was made with.
//
// The game reads its texts by position and never checks them: lang_get_string(group, index) counts strings from the
// group's offset without looking at the group's string count, and an event message whose name is missing from the
// file is a null pointer. A file of another edition or version (other groups, other counts) would show the wrong
// sentence or read past its buffer. So a file is used only when it has the same layout as the player's English one
// (an event message that is only missing is taken from the English file: core/lang/hooks.h).
//
// Only bytes in, a verdict out: no files, no game (offline tests).
#pragma once

#include "core/lang/text_room.h"

#include <string>
#include <vector>

namespace core::lang {

struct Verdict {
    bool ok;
    std::string why; // empty when ok: what does not match, for the log
    std::vector<std::string> missing; // CheckKeyed, when ok: the names it has no sentence for (the English one is used)
};

// Interface texts (*Text.eng; both games): a 16-byte title, the group and string counts, 1000 index entries of
// (offset, count) up to 0x1f5c, then the strings. Same title and counts, the same count in every group, every offset
// inside the strings, and every group's strings ending inside the file.
Verdict CheckText(const std::string &lang, const std::string &english);

// A text file that passed CheckText: whether the codes for what the game puts into a text (%d, %s) take the same as the English
// ones, in the same order. The game gives such a text to sprintf as the format, and a code of another kind reads a number as the
// address of a text. Only texts with codes in English are looked at: no other text is used that way, and what stands in it is
// shown as it is. "%%" is free: it takes nothing. A width is, up to 20 characters. One wrong text is enough for the whole file not to be used, as with CheckRoom.
Verdict CheckCodes(const std::string &lang, const std::string &english);

// A text file that passed CheckText: whether the game has room for its texts (core/lang/text_room.h). One that is too long is
// enough for the whole file not to be used: the game reads it itself, no text of it can be left out. editor: it is the editors'.
Verdict CheckRoom(const std::string &lang, const std::string &english, const text_room::Rooms &rooms, bool editor);

// The same for a messages file that passed CheckMessages: its titles.
Verdict CheckTitles(const std::string &lang, const std::string &english, const text_room::Rooms &rooms);

// Messages (*MM.eng): a 16-byte title, two counts, 1000 entries of 80 bytes up to 0x13898, then the strings; each
// entry's title, subtitle and body offsets at +0x44, +0x48, +0x4c. Same title and counts, every offset inside the
// strings with a terminating 0 after it.
Verdict CheckMessages(const std::string &lang, const std::string &english);

// An event message file (NAME "sentence"), read as the game reads it (Zeus 0x505770, Emperor 0x526430, the same code):
// everything up to 0x20 is skipped; ';' where a word may start is a comment to the end of the line; a word is every
// character up to the next one at or below 0x20 (a '"' or ';' inside it belongs to it). A word that is not in the game's
// table of names is skipped, also one that starts with '"'. After a name of the table the next word has to start with
// '"': its sentence goes to the next '"'. So a '"' too many after a sentence is harmless, and only a '"' after a name
// starts a sentence.

// The player's English file, in its order: the words that a sentence follows (the file has other words between them) and that
// sentence. One of Zeus's, PHRASE_herems_help_fulfill_next_title, is not in the game's table: the game never shows it. The game keeps the last sentence of a name that comes again.
struct KeyedSentence {
    std::string name, sentence;
};
std::vector<KeyedSentence> KeyedSentences(const std::string &english);
// Their names alone, lower case.
std::vector<std::string> KeyedNames(const std::string &english);

// Event messages: what the game would make of the language file with these names. Not usable:
// - a name that something other than a sentence follows: the game stops there before it has kept anything;
// - a sentence without its closing '"': the game reads on past the end of the file;
// - a backslash in a sentence: the game then goes on at a place that has nothing to do with it (it counts from the
//   number of the name, not from the backslash);
// - none of the names.
Verdict CheckKeyed(const std::string &lang, const std::string &english);

// Where the strings start in the two kinds of file with an index.
constexpr unsigned kTextStrings = 0x1f5c, kMessageStrings = 0x13898;
// A file that is meant to be UTF-8, from byte `from` on: ok (the verdict it had) when every character is whole. One saved
// in another encoding would show as boxes all through the game.
Verdict CheckUtf8(const std::string &lang, unsigned from, Verdict ok);

} // namespace core::lang
