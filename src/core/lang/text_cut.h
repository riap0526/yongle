// Where the games cut a text at a number of bytes, or do not cut it although the place it goes to is small. In UTF-8 a cut
// may fall inside a character, and the same sentence has more bytes than in English.
//
// - The city's notices: the game copies as many bytes as text_length says into a place of a fixed size and never compares
//   the two. For every language (a long sentence of any runs into the next notice's), English too: what is longer than the
//   place is cut at a whole character, and every shorter text is as without this. One that the game itself has cut to the
//   place's size before it asks ends at a whole character too, in a language with fonts of its own.
// - A sentence with [tags] put into a buffer: the game stops when it is full and leaves it without an end. Only while a
//   language with fonts of its own is in use: cut at a whole character, with its end.
// - A city's own name, in the language in use when that has it (Game::shown); what is stored stays. One that is too wide for
//   its column: the game takes the first 4 bytes. A name with letters the game's
//   fonts do not have: the first two Chinese characters; a letter counts half as much, so it is 4 letters or one and two.
//
// Failure: an error switches this off, and the game's functions go on as they are.
//
// Threads: the game thread.
#pragma once

#include "core/hook/site.h"

#include <string>
#include <string_view>

namespace core::lang::text_cut {

struct Game {
    const core::site::Site &length; // text_length(text), __cdecl: only the notices' copying asks it
    int most;                       // the bytes a notice has room for, its end not counted
    const core::site::Site &expand; // keyed_text_expand(sentence, buffer, size), __thiscall: al = 1 when all of it is there
    const core::site::Site &width;     // text_get_width(text, font), __cdecl
    const core::site::Site *cityName; // city_name_get(font, width), __thiscall (this: the city); nullptr: the game has none
    DWORD nameKind, nameAt;           // in the city: a byte that says it has a name of its own, and that name
    DWORD nameBuffer;                 // where the game puts what it returns
    // The name to show for one a city has of its own, at most kNameSize - 1 bytes; nullptr: that one, or no such names.
    const char *(*shown)(const char *name) = nullptr;
    BYTE nameOwn = 0xff;              // the byte at nameKind that says so
    bool nameBelowZero = false;       // any width below 0 asks for the short name, not only kAlwaysShort
};
constexpr int kNameSize = 32;     // the name's place in the city, and the buffer
constexpr int kAlwaysShort = -100; // city_name_get's font or width: the short name whatever room there is

// The hook for the notices, and with fonts (they can be used in this run) the other two; language (there is one to choose):
// those also without fonts, as far as they can be installed. False: with fonts, one of the two could not be installed, or does
// not match (logged).
bool Attach(const Game &game, bool fonts, bool language);

// The short name of a city, at most 4 letters wide (a character the game's fonts do not have counts as two).
std::string ShortName(std::string_view name);

// The offline tests: the detours, without a hook.
const core::site::Detour *Detours(const Game &game, int *count);

} // namespace core::lang::text_cut
