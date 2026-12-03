// [ui] side_extras: the game's speed and a pause button in the empty space below the side panel, on screens taller than
// the games' own 768 rows. The order and the rule for what fits follow Augustus's extra sidebar information (a block is
// placed whole or not at all).
//
// The block: the game's own words "Game speed", under them the speed in percent between two round arrows (10% to 100%
// in steps of 10, as the games' own Speed options) and a button that pauses the game and lets it go on (as the P key).
// When the panel is too low for both lines, the words go first; lower still: no block. Widths are measured, never
// fixed: a pause button that does not fit beside the arrows goes to the right end of the words' line, or under the
// arrows. The distances are each game's own (Look), and so are the panel behind the block and its place: the game layer
// hands over where it is every time the game has drawn that space (SpaceDrawn).
//
// Under the block: rows of information (core/ui/side_rows: the unemployed, the enemy's army, heroes or gods), where there is
// room for them. The game layer reads them from the game's memory only, at most every kRowsEvery milliseconds; they are
// drawn again, over their own rows kept, only when one of them changed. A change of theirs never asks for the game's
// background: the numbers change every day. They are a feature of their own: after a fault in them the panel, the speed and
// the pause button stay.
//
// Shown and clicked are two things. Every screen of a city being played with a side panel shows the block (the city, the
// windows and reports over it, troops, ships, the world map); only the city's own screen lets it be clicked, and only
// there something on it lights. Screens without a city in progress (the campaign map, the editors) have the panel
// without the block.
//
// Drawing: when the game has just drawn the space, the rows under the block are kept and the block is drawn. On the
// city's screen it is drawn again, over the rows kept, only when something in it changed (EveryDraw). On the other
// screens a window may lie over it, so a change there only asks for the game's background again (EveryLoop), once for
// each change. What is drawn and what is clicked is one layout.
//
// Input: a button acts when the left button is pressed and let go on it, as the games' own buttons. Only then is the
// click kept from the game; everything else is the game's as before.
//
// Automatic runs (core/diag/autorun Requested()) never show it, whatever the settings file says: their pictures and
// traces are compared with the original game's. Only a run that asks for it in its environment
// (IMPRESSIONS_SIDE_EXTRAS=on) does. The state is logged at Attach and on every change.
//
// Failure: values that make no sense (a speed outside 10..100 or not a multiple of 10, a pause flag that is not 0 or 1):
// the block is not drawn and one line is logged. A fault: the feature is off for the rest of the run and the game
// draws its space again.
//
// Game thread. Nothing here knows a game: the game layer gives its values and functions in a Game.
#pragma once

#include "core/diag/guard.h"
#include "core/options/window.h"
#include "core/ui/side_rows.h"

#include <string>

namespace core::ui::side_extras {

// The variable an automatic run asks with ("on").
constexpr wchar_t kRunVariable[] = L"IMPRESSIONS_SIDE_EXTRAS";

struct Box {
    int x = 0, y = 0, w = 0, h = 0;
    bool Has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    bool operator==(const Box &o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
};

// The distances inside a game's panel (pixels): they follow its fonts and its own side panel.
struct Pads {
    Pads(int left, int right, int top, int bottom, int lowTop, int lowBottom)
        : left(left), right(right), top(top), bottom(bottom), lowTop(lowTop), lowBottom(lowBottom)
    {
    }
    int left, right;
    int top, bottom;       // with the words
    int lowTop, lowBottom; // the arrows' row alone
};
struct Look {
    Look(const Pads &pads, int labelDown, int labelStep, int valueDown, int buttonTextDown, int valueMin, int buttonMin)
        : pads(pads), labelDown(labelDown), labelStep(labelStep), valueDown(valueDown), buttonTextDown(buttonTextDown),
          valueMin(valueMin), buttonMin(buttonMin)
    {
    }
    Pads pads;
    int labelDown;      // the letters of "Game speed" below the top of its line (some letters' images start lower)
    int labelStep;      // from that line's top to the arrows' row
    int valueDown;      // the percent's letters below the arrows' top
    int buttonTextDown; // the button's letters below its top
    int valueMin;       // the least room between the arrows
    int buttonMin;      // the pause button's least width
};

constexpr int kArrowSize = 24, kButtonH = 25;
constexpr unsigned kRowsEvery = 250; // milliseconds

enum class Part { None, Slower, Faster, Pause };

struct Layout {
    bool shown = false;
    bool labelled = false;
    int labelX = 0, labelY = 0;
    Box slower, faster, pause;
    int valueX = 0, valueY = 0, valueW = 0; // the percent, centred
    Box area;                               // every pixel the block may touch
    Part At(int x, int y) const;
};

// The least height of a panel that has room for the arrows' row.
inline int LowestPanel(const Look &look)
{
    return look.pads.lowTop + kArrowSize + look.pads.lowBottom;
}

// panel: where it is; the widths: of "Game speed", of "100%", and of the longer of the pause button's two words.
Layout LayOut(const Box &panel, const Look &look, int labelW, int valueW, int wordW);

// The game's drawing buffer (RGB565).
struct Canvas {
    unsigned short *px = nullptr;
    int pitch = 0; // pixels a row
    int w = 0, h = 0;
};

struct Mouse {
    int x = 0, y = 0;
    bool pressed = false, released = false, held = false; // the left button: just now, just now, still
};

struct Game {
    using City_fn = bool (*)();
    using Canvas_fn = bool (*)(Canvas *out);
    using Frame_fn = void (*)(const Box &panel);
    using Mouse_fn = Mouse (*)();
    using Int_fn = int (*)();
    using Set_fn = void (*)(int value);
    using Void_fn = void (*)();
    using Text_fn = std::string (*)();
    using Begin_fn = core::options::Painter &(*)(core::diag::Restore &keep);
    using Rows_fn = void (*)(side_rows::Data *out);

    Game(const char *log, core::diag::Feature &feature, const Look &look, City_fn shown, City_fn city,
         Canvas_fn canvas, Frame_fn frame, Mouse_fn mouse, Int_fn speed, Set_fn setSpeed, Int_fn paused,
         Void_fn togglePause, Text_fn speedLabel, Begin_fn begin, Void_fn redraw, core::diag::Feature &rowsFeature,
         const side_rows::Look &rowsLook, Rows_fn rows)
        : log(log), feature(&feature), look(look), shown(shown), city(city), canvas(canvas), frame(frame), mouse(mouse),
          speed(speed), setSpeed(setSpeed), paused(paused), togglePause(togglePause), speedLabel(speedLabel),
          begin(begin), redraw(redraw), rowsFeature(&rowsFeature), rowsLook(rowsLook), rows(rows)
    {
    }

    const char *log; // the log lines' prefix, e.g. "zeus"
    core::diag::Feature *feature;
    Look look;
    City_fn shown;       // a city being played (not an editor)
    City_fn city;        // ... on the city's own screen with its side panel: the only one where the block can be clicked
    Canvas_fn canvas;    // false: no buffer now
    Frame_fn frame;      // draws the panel behind the block; nullptr: it is there already
    Mouse_fn mouse;
    Int_fn speed;        // the game speed in percent
    Set_fn setSpeed;     // as the game's own Speed options change it
    Int_fn paused;       // the game's pause flag as it is (0 or 1)
    Void_fn togglePause; // as the P key on the city screen
    Text_fn speedLabel;  // the game's own "Game speed"
    Begin_fn begin;      // ready to draw at screen places; what it changes of the game's is put into keep first
    Void_fn redraw;      // the whole screen drawn again on the next frame
    core::diag::Feature *rowsFeature;
    side_rows::Look rowsLook;
    Rows_fn rows;        // the rows as they are now, read only; what makes no sense is left out (and logged once)
};

// Start-up, before the settings are loaded: [ui] side_extras.
void RegisterSettings();

// Start-up. installed false (with why): the space stays empty.
void Attach(const Game &game, bool installed, const char *why);

// Whether the panel is to be there now (the setting, an automatic run, an error).
bool On();

// The game has just drawn the space below its side panel. panel: where the panel is (its height 0 or less: there is no
// such space on this screen); controls: a city's side panel, not the campaign map's or an editor's.
void SpaceDrawn(const Box &panel, bool controls);

// On every frame that draws the city's side panel.
void EveryDraw();

// Once for each of the game's frames, before it, on every screen.
void EveryLoop();

// For an automatic run on any screen: the game paused, or let go on, as the pause button does it. False: not attached, or
// no city in progress.
bool PauseForRun();

// The clock of the rows (milliseconds), for the offline test.
void SetClockForTest(unsigned long long (*clock)());

// Where the game asks its side panel's buttons. True: a button of ours acted (the click is used up).
bool Input();

} // namespace core::ui::side_extras
