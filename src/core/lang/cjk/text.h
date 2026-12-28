// How a string is laid out in a language's font: how far each character goes on, the width of a line, where lines break,
// which part belongs to a link.
//
// There is one place that says how far a character goes on (Walk). Measuring, breaking lines, shortening, the links
// and the drawing (draw.h) all read it, so a width that was measured is where the drawing's pen ends. As in every font, a
// few letters lean out of their own width ("f" and "j" of a title by two or three pixels): do not cut a drawing off
// exactly at its width.
//
// Lines break after any Chinese, Japanese or Korean character and at blanks, never inside a word of letters or digits,
// a link that fits on a line, or a UTF-8 character; closing signs do not start a line and opening ones do not end it.
// Only a piece wider than the whole line is broken where the line is full. A line always takes at least one character,
// so a caller's loop ends at any width.
//
// Nothing here knows a game.
#pragma once

#include "core/lang/cjk/face.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace core::lang::cjk {

// The games' signs in a string that are not drawn as they are.
enum class Codes {
    None,  // our own strings: every character is itself
    Plain, // the common text functions: '_' and '#' are blanks, '$' a place to break without a width, '@' a blank of
           // a width of its own (the games put one before a number)
    Rich,  // the messages: "@P" a new paragraph, "@L" a new line, "@G" and a number a picture, "@" and a number a link;
           // "@" and a letter of Format::marks: nothing drawn, for the caller to find (Item::Code, character: the letter)
};

constexpr int kNoLink = -1;

// The letters, digits and signs of ASCII as a game's font has them, for the ones that stand among the language's
// characters: how far each goes on. 0: not from there (the font has none, or the character is one of the games' codes).
struct LetterWidths {
    static constexpr char32_t kFirst = 0x21, kEnd = 0x7F;
    unsigned char of[kEnd - kFirst] = {};
    int Of(char32_t c) const { return c >= kFirst && c < kEnd ? of[c - kFirst] : 0; }
};

struct Format {
    Face *face;   // never nullptr
    Codes codes;
    int atWidth;  // Codes::Plain: the width of '@'
    int tail;     // what the drawing has right of the last character's advance: the heavier stroke and the edge
    const char *marks = ""; // Codes::Rich
    const LetterWidths *letters = nullptr; // nullptr: all from the language's font
    // edgeX: the edge's shift to the side (draw.h Style).
    Format(Face *face, Codes codes, int edgeX, int atWidth)
        : face(face), codes(codes), atWidth(atWidth), tail((face->GetLook().bold ? 1 : 0) + (edgeX ? 1 : 0))
    {
    }
    int Advance(char32_t c) const
    {
        const int game = letters ? letters->Of(c) : 0;
        return game ? game : face->Advance(c);
    }
};

struct Item {
    enum Type {
        Ink,       // a character with a picture (character may be kBadByte: a box)
        Blank,     // a width without a picture
        Code,      // nothing drawn; a width only before a link
        Break,     // nothing drawn, a line may break here ('$')
        NewLine,   // "\n", "@L"
        Paragraph, // "@P"
        Picture,   // "@G", number: which
    } type;
    char32_t character;
    size_t at;  // its first byte
    int bytes;
    int x, end; // the pen before and after it
    int link;   // the link it belongs to, or kNoLink
    int number;
};

// Goes through a text. x: the pen at its start; link: the link that a line before it left open (Line::linkAtStart).
class Walk {
public:
    Walk(std::string_view text, const Format &format, int x = 0, int link = kNoLink)
        : text_(text), format_(format), x_(x), link_(link)
    {
    }
    bool Next(Item *item);

private:
    std::string_view text_;
    const Format &format_;
    size_t at_ = 0;
    int x_;
    int link_;
    bool afterInk_ = false;
};

// The width of a text drawn on one line: where the drawing ends, its tail included. 0 for an empty one.
int Measure(std::string_view text, const Format &format, int link = kNoLink);

enum class Stop {
    End,       // of the text
    Full,      // the line
    NewLine,
    Paragraph, // the games start the next line kParagraphIndent to the right
    Picture,   // Line::picture
};
constexpr int kParagraphIndent = 50;

struct Line {
    size_t begin, end; // its bytes, without the blanks at the break
    size_t next;       // where the next line starts
    int width;         // as Measure gives it for those bytes
    int linkAtStart;   // to Measure, Links and the drawing of this line
    int linkAtNext;    // to the next NextLine
    Stop stop;
    int picture;
};

// The line that starts at text[at]. room: the width there is, the indent taken off it here.
Line NextLine(std::string_view text, size_t at, int room, int indent, const Format &format, int link = kNoLink);

// The links on a line, as wide as they are drawn; parts next to one another with the same number are one.
struct LinkSpan {
    int number;
    int x, end;
};
std::vector<LinkSpan> Links(std::string_view line, const Format &format, int link = kNoLink);

// text when it fits in room, else as many of its characters as fit with an ellipsis after them ("": not even that).
std::string Shorten(std::string_view text, int room, const Format &format);

// The text with the accented letters of Western Europe that the font does not have as their plain ones: a name in a
// Chinese sentence reads better so than with a box in it.
std::string WithPlainLetters(std::string_view text, const Face &face);

// Whether a line may break between two characters that stand next to each other (a ' ' counts as one).
bool MayBreak(char32_t before, char32_t after);

} // namespace core::lang::cjk
