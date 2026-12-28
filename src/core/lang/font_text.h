// Texts with letters the game's fonts do not have (Chinese, Japanese, Korean), drawn in the language's own font wherever
// the game or we draw a text of ours: everything goes through two of the game's functions, text_draw and text_get_width,
// and both take UTF-8 here. A text without such a letter goes to the game's function as it is, so English and the
// languages the game's fonts can show look as without this; and with no such language in the languages folder nothing is
// hooked.
//
// The place and the colors come from the game's font that is asked for: at its first use its capitals and digits are
// drawn by the game itself into a corner of its picture, looked at, and the corner is put back. A letter there has a main
// color and an edge on one side; which of the two is the main one, and the size of ours, the game layer says per font.
// After drawing, the game's function is called with an empty text: what it leaves for the next one (the line height, how
// far the pen came) is then as after a text of its own that wide.
//
// The game's texts have signs that are not drawn as they are ('_', '#', '@', '$': cjk::Codes::Plain), ours have not:
// whoever draws one of ours says so right before (OursNext). Those of ours that the game keeps and draws itself later (a
// notice, a question, a menu's words) are the game's here, as their English is. Paragraphs: text_lines.h.
//
// Failure: an error in here or in the fonts switches this off. A text is then shown in English where that is known, else
// with '?', until the language can be changed to English (core/lang/change.cpp).
//
// Threads: the game thread.
#pragma once

#include "core/diag/guard.h"
#include "core/hook/site.h"
#include "core/lang/cjk/draw.h"
#include "core/lang/cjk/font_set.h"

#include <optional>
#include <string>
#include <string_view>

namespace core::lang::font_text {

// Which pixels of a font's letters are the letter itself.
enum class Main {
    Mask,    // one color, given by the caller; no edge
    Darker,  // made for a light ground: a light edge
    Lighter, // made for a dark ground: a dark edge
    Soft,    // the same with a shadow of two pixels or more that ends in the ground's color
};

struct GameFont {
    cjk::Level level;
    Main main;
    int blank; // how far text_draw goes on at a sign without an image, '@' before a number for one
    int more;  // text_lines.h: how much further apart the language's lines are than the game's (its small letters)
    int over;  // how much wider than it draws it the game measures every letter
    constexpr GameFont(cjk::Level level, Main main, int blank, int more, int over = 0)
        : level(level), main(main), blank(blank), more(more), over(over)
    {
    }
};

// What the game layer gives. Addresses are the game's.
struct Game {
    using Number_fn = int (*)(int font);

    Game(const core::site::Site &draw, const core::site::Site &width, Number_fn number, const GameFont *fonts, int count,
         DWORD state, DWORD stateSize, DWORD clip, DWORD pixels, DWORD pitch, DWORD format, DWORD pen, DWORD characters,
         DWORD plain, DWORD outline, DWORD shadow)
        : draw(draw), width(width), number(number), fonts(fonts), count(count), state(state), stateSize(stateSize),
          clip(clip), pixels(pixels), pitch(pitch), format(format), pen(pen), characters(characters), plain(plain),
          outline(outline), shadow(shadow)
    {
    }

    const core::site::Site &draw;  // text_draw(text, x, y, font, color, 0), __cdecl
    const core::site::Site &width; // text_get_width(text, font), __cdecl
    Number_fn number;              // which of fonts the game's number for a font is, or -1
    const GameFont *fonts;
    int count;
    DWORD state, stateSize; // the variables of the game's text and image functions, put back after looking at a font
    DWORD clip;             // the part that is drawn to: bottom, top, right, left (bottom and right after the last pixel)
    DWORD pixels, pitch, format; // its picture: the pointer, bytes from a row to the next, 2 for RGB565
    DWORD pen, characters;       // text_draw adds to these: how far it went, how many bytes it drew
    DWORD plain, outline, shadow; // text_draw's way to draw a Main::Mask font: plain not 0: no black around it; else
                                  // outline not 0: black above and below; else shadow not 0: black at the lower right
};

// Before anything hooks the two functions: keeps the game and checks them. Hooks nothing.
void Offer(const Game &game);
// Why fonts cannot be used in this run (nullptr: they can).
const char *WhyNot();
// After every module that checks the two functions' first bytes, core/lang/glyphs too (its hook on text_get_width is
// shared): the hooks. False: not hooked, fonts cannot be used.
// needed: a language in the folder has fonts of its own. Without one nothing is hooked, and fonts cannot be used until
// the game is started again.
bool Attach(bool needed);
// Another part that a language's fonts need is not there (why): they cannot be used in this run.
void Refuse(const char *why);

// The fonts in use from now on (nullptr: none), and those used while there are none (cjk/font_set.h).
void Use(const cjk::FontSet *fonts);
void Spare(const cjk::FontSet *fonts);
// Not switched off after an error.
bool Works();
// Whether a text that needs a language's font has all its characters in the one there is now.
bool CanShow(std::string_view text);

// Whether a text is one for the language's font: it has a letter the game's fonts do not have, or, in a language with
// fonts, a sign that is two bytes or more in UTF-8.
bool Takes(std::string_view text);
// Whether a hook draws the text, or gives the game's function something in its place: no fonts at all, and such bytes
// are the player's.
bool Ours(const char *text);
// The next text drawn or measured is one of ours: every character is itself.
void OursNext();

// For name_text.h: a text in a given font of a language, in the colors and on the line of the game's font (its number),
// whatever language is in use and without a hook. The text has none of the game's codes, and all of it is drawn in face.
bool CanDrawIn(); // false: not now, or not after an error
int WidthIn(cjk::Face *face, std::string_view text);
bool DrawIn(cjk::Face *face, std::string_view text, int x, int y, int font); // false: nothing was drawn

// While one of these is there, what is drawn is on the side panel: the fonts of windows (cjk::Level::Normal) are the side
// panel's size, as its rows are 12 to 14 pixels apart. One that an error jumped out of counts until the next one is made,
// or until AfterError() of one outside it: for the code that goes on after the error.
class OnSide {
public:
    OnSide();
    ~OnSide();
    void AfterError() const;
    OnSide(const OnSide &) = delete;
    OnSide &operator=(const OnSide &) = delete;

protected:
    explicit OnSide(cjk::Level all); // every font
};

// While one of these is there, every font of the game is drawn in this size of the language's.
class InSize : public OnSide {
public:
    explicit InSize(cjk::Level level) : OnSide(level)
    {
    }
};

// Where the game draws a text: every hook that draws one takes its place from the game through here. The outermost of
// them counts, a paragraph for all its lines; the text functions it calls get what it made of the place.
class Place {
public:
    int x, y, width; // width -1: none was given
    // caller: where the game goes on after the call.
    Place(int x, int y, int width, const void *caller);
    ~Place();
    Place(const Place &) = delete;
    Place &operator=(const Place &) = delete;

private:
    const Place *before_;
};

// For text_lines.cpp: how a text of the game's is drawn in one of its fonts now. None: it cannot be (the font is not
// known, there is no picture, the fonts are switched off); the game's function gets Instead(text) then.
struct Drawing {
    cjk::Format format;
    cjk::Style style;
    int baseline; // of a text drawn at y 0
    int more;     // GameFont::more
};
std::optional<Drawing> FormatFor(int font, cjk::Codes codes, bool body); // body: a message's text, larger; no style, baseline 0
std::optional<Drawing> DrawingFor(int font, cjk::Codes codes, bool body);
// The part of the picture the game draws to.
bool CanvasNow(cjk::Canvas *out);
// The text with the player's one-byte letters in it as UTF-8, and the accented ones the font does not have as plain ones.
std::string Whole(std::string_view text, const cjk::Face &face);
std::string Instead(const char *text);
core::diag::Feature &Feature();

// The offline tests: the two detours, without a hook; Offer's and Attach's outcome set.
const core::site::Detour *Detours(int *count);
void AttachForTest(const Game *game);

// How a font of the game is drawn in ours (nullptr: not known yet), for the tests.
struct Look {
    cjk::OriginalRows rows;
    cjk::Style style;
};
const Look *LookOf(int number);

} // namespace core::lang::font_text
