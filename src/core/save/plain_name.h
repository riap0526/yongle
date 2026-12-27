// A file name offered for a city: English letters, whatever the city is called, so that the file can be read on every
// Windows. The game layer gives the city's name: the English one for a city of the game (core/lang/originals), else what
// the player or an adventure's author wrote, as the game stores it.
//
// Threads: any (no globals).
#pragma once

#include <string>

namespace core::save::plain_name {

constexpr char kCity[] = "City"; // for a name that English letters cannot write

// The name in English letters: the European ones without their marks ("\u00e9" -> "e", "\u00df" -> "ss"). The bytes are
// the games' (Windows-1252; the Polish letters of Windows-1250, which one game's font has too, where a byte is only
// there one) or UTF-8. A name with anything else that is a letter or a sign of its own (Chinese in any encoding), or
// with no English letter or digit left, is kCity: half a name would mislead. "" stays "".
std::string Plain(const std::string &name);

} // namespace core::save::plain_name
