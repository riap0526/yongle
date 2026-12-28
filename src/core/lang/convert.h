// Between our texts (UTF-8) and the game's (one byte a character, Windows-1252): the game's are converted where they come
// in, ours where they are handed to the game's functions. In between a text can be put together from both.
//
// Coming in and going out again gives the bytes the game had, whatever they were: the five bytes Windows-1252 leaves
// undefined keep their number. File names go the same way when they are part of a text, though Windows may have written
// them in another code page: the game shows their bytes in its fonts as they are.
#pragma once

#include <atomic>
#include <string>
#include <string_view>

namespace core::lang {

// A text of the game as UTF-8.
std::string FromGame(std::string_view game);
// The same for a text out of the game's own files (lang_get_string): in a language with fonts of its own those may be in
// UTF-8 already, and come out as they are. Not for a name the player typed.
std::string FromGameFile(std::string_view text);

// The game's byte for a character, -1 when it has none.
int GameByte(char32_t character);

// The game's functions that draw and measure a text take ours as it is when it needs a language's own font
// (core/lang/font_text.h, which sets this).
inline std::atomic<bool> g_drawnInOwnFont{false};

// A text as the game's bytes, '?' for what it has none for.
std::string GameBytes(std::string_view text);

// A text of ours for one of the game's functions, valid as long as this object. A text that is ASCII only is handed on
// as it is, the same pointer. So is one that is not UTF-8: a text of the game's that came in unconverted, and, while
// g_drawnInOwnFont is set, one with a character the game has no byte for. Without it such a character becomes '?', and a
// character cut off at the end is left out.
class ForGame {
public:
    explicit ForGame(const char *text);
    ForGame(const ForGame &) = delete;
    ForGame &operator=(const ForGame &) = delete;
    const char *Get() const { return given_ ? given_ : bytes_.c_str(); }

private:
    const char *given_; // nullptr: bytes_
    std::string bytes_;
};

// The same for a text the game holds on to (a menu's words, asked for by the game itself): valid until the program
// ends.
// text: one that stays valid as long, as core::lang::Tr's do; the same pointer gives the same answer. Any thread.
const char *KeptForGame(const char *text);

} // namespace core::lang
