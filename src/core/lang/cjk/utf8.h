// Reading UTF-8 text one character at a time, and the questions the game's text hooks ask before they draw a string.
// Nothing here knows a game or a font.
#pragma once

#include <cstddef>
#include <string_view>

namespace core::lang::cjk {

// What a position of a text holds.
struct Decoded {
    char32_t character; // kBadByte: the byte belongs to no valid character; kCutOff: the text ends inside one
    int bytes;          // how far to go on (at least 1)
};
constexpr char32_t kBadByte = 0xFFFFFFFF;
constexpr char32_t kCutOff = 0xFFFFFFFE;

// The character at text[at] (at < text.size()). A bad byte is taken alone; the start of a character that the end of
// the text cuts off (a fixed buffer of the game was too small) is taken to the end.
Decoded Decode(std::string_view text, size_t at);

// A character without a picture or a width that Windows-1252 does not have: with it a text is drawn in the language's font
// though all its letters are in the game's.
constexpr char32_t kOwnFontMark = 0x200B;

// Which way to draw a string.
enum class Kind {
    Plain,     // ASCII only: the game's own way
    OneByte,   // not UTF-8: the game's own way (Windows-1252, a name typed by the player)
    Latin,     // UTF-8, and Windows-1252 has every character: the game's fonts have them
    NeedsFont, // UTF-8 with a character the game's fonts do not have: the language's font
};
// A character cut off at the end does not make a text with a complete one before it "not UTF-8".
Kind Classify(std::string_view text);

// Whether Windows-1252 has the character (its 0x80..0x9f are not the control characters of Unicode).
bool InWindows1252(char32_t c);

// The most bytes of text, at most maxBytes, that do not end inside a character. In a text that is not UTF-8
// (Kind::OneByte) every byte is one.
size_t CutAt(std::string_view text, size_t maxBytes);

} // namespace core::lang::cjk
