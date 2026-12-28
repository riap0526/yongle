// The names of cities, leaders and adventures, and the texts of adventures with a text file of their own, in the language in
// use. They are the player's (or an adventure's author's), not the game's: they are stored in maps and saves, and an
// adventure's name is the name of its files. So they are looked up where they are shown, and what is stored stays as it is.
//
//   names.txt                    city.<fingerprint>, leader.<fingerprint>, adventure.<fingerprint>: the name's own
//                                fingerprint is the key, so that no English is needed to find it
//   adventures\<adventure>.txt   the fields of the adventure's text file (Adventure_Title, ...)
//
// The format is core/lang/strings.h's; what does not fit is not used, as in core/lang/game_texts.h.
//
// Threads: the game thread.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace core::lang::names {

enum class Kind { City, Leader, Adventure };

// The name to show for one the game has (its bytes, without a mark at the start), or nullptr: that one. Of cities and leaders
// at most kLongest bytes, cut at a whole character: the game copies them into places of 32. As the game draws a text: UTF-8 in
// a language with fonts, else its bytes. Valid until the program ends.
constexpr size_t kLongest = 31;
const char *Shown(Kind kind, std::string_view name);

// One field of an adventure's text file, whose text is english: the text to show, or nullptr. Valid until the program ends.
const char *AdventureText(std::string_view adventure, std::string_view field, std::string_view english);

} // namespace core::lang::names
