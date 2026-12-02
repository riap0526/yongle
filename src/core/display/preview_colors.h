// [video] colorblind_mode: other colors for the building preview (the picture of a building, and the marked tiles, under
// the cursor while the player places a building). The games of this family (Emperor, Zeus) draw the preview in its own
// colors and then AND its pixels with a 16-bit mask that keeps some of the color channels: green (can be built), yellow
// (can be built, but the feng shui is poor; Emperor only), red (can't be built). With a red-green color blindness these
// are hard to tell apart or look the same. On, each pixel takes a color of ours instead, as light as the game's own pixel
// was: light blue, orange with dark stripes, dark gray (and darker blue and light gray for the marked tiles). Only pixels of the game's own picture change; no picture is added.
//
// How: hooks on the game's drawing functions that know the mask (four that draw a picture, one that only
// tints what is drawn already), the two functions that draw the preview and the one that draws the city before them. Only inside those two, and only for the masks
// above, a picture is drawn in two steps:
//   1. the game's function with no mask: the picture in its own colors, kept in a buffer of ours (the tint-only function
//      has no such step: what is on the screen already is kept);
//   2. the picture's surroundings filled with white and the game's function again with the mask 1: a pixel of 0 or 1 is
//      one the game tints;
// and then the pixels are written: ours where the game tints, the kept ones everywhere else. So every way the game draws
// (clipped, mirrored, packed, tile by tile) keeps its own shape, and none of those is written again here. A picture the
// game draws without tinting it stays as it is.
//
// The game's own colors stay in everything else that uses the same masks (the boxes of its windows, a building about to be
// cleared). A fault in our part is guarded: the game's values are put back, the feature is switched off and the picture
// is drawn by the game's own function. Nothing of the game's state changes, so saved games do not either. Game thread.
// Nothing here knows a game's addresses: a game layer gives a Layout.
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "core/diag/guard.h"
#include "core/hook/site.h"

namespace core::display::preview_colors {

enum class State {
    None,    // no mask, or one we do not know: the game's own drawing
    Good,    // can be built here / this tile is fine
    Poor,    // can be built, but the feng shui is poor
    Blocked, // can't be built here
    GoodMarked,    // a tile of a large monument that the game marks (darker green), the monument can be built here
    BlockedMarked, // the same (darker red), it can't be built here
};

// The games' masks (565).
constexpr WORD kMaskGreen = 0x1fe3, kMaskGreen2 = 0x07e0, kMaskYellow = 0xff63, kMaskRed = 0xf863,
               kMaskDarkGreen = 0x01e0, kMaskDarkRed = 0x3800; // the marked tiles of Emperor's large monuments (0x5645e0)
State StateOf(WORD mask);

// Our color for the game's pixel (565) at (x, y) of the drawing buffer. Poor has diagonal stripes, kStripe pixels from one
// to the next along a row, half of that at half the brightness.
constexpr int kStripe = 16;
WORD Recolor(WORD pixel, State state, int x, int y);

// The part of the buffer that a picture of w x h drawn at (x, y) may reach, inside the clip (right and bottom exclusive;
// empty when there is none). Generous: a building's ground is drawn from its topmost tile downwards and to both sides, its
// upper part above that.
RECT Reach(int x, int y, int w, int h, const RECT &clip);

// What the game layer gives: the functions, the game's variables and its log prefix. Every field is given (the
// constructor takes them all). The drawing functions are all called on the image manager in ecx (__thiscall) and their
// arguments start with (image, x, y); each game layer has checked its own.
struct Layout {
    const char *log;              // the log lines' prefix, e.g. "zeus"
    core::diag::Feature *feature; // the game layer's (its name says which game); switched off on a fault
    core::site::Site preview;     // draws the building preview: __cdecl, no arguments
    core::site::Site markers;     // marks the tiles of the editor's area tools: the same
    core::site::Site ground;      // draws the city's ground and buildings, before those two: __cdecl, 1 argument
    core::site::Site draw;            // a picture: 6 arguments, ret 0x18
    core::site::Site drawTop;         // the upper part of a building: 3 arguments, ret 0xc
    core::site::Site drawTopMirrored; // the same, mirrored
    core::site::Site drawMirrored;    // a picture, mirrored: 3 arguments, ret 0xc
    core::site::Site tint;            // only tints what is drawn already: 4 arguments (the last one the mask), ret 0x10
    core::site::Site imageSize;       // (image, int *w, int *h), ret 0xc; called, not hooked
    DWORD imageManager;
    core::site::Var<WORD> mask;     // the tint mask the drawing functions read (0: none)
    core::site::Var<BYTE *> buffer; // draw_buffer: the pixel (0, 0)
    core::site::Var<int> pitch;     // bytes per row
    core::site::Var<int> clipLeft, clipTop, clipRight, clipBottom; // the drawing clip (right and bottom exclusive)
    core::site::Var<short> imageWidth, imageHeight; // of the picture drawn last (as the drawing left them)
    // What the game itself makes of a green mask before it draws, with its function's site (checked, not hooked);
    // nullptr, nullptr: nothing.
    const core::site::Site *resolveSite;
    WORD (*resolve)(WORD mask);

    constexpr Layout(const char *log_, core::diag::Feature *feature_, core::site::Site preview_,
                     core::site::Site markers_, core::site::Site ground_, core::site::Site draw_, core::site::Site drawTop_,
                     core::site::Site drawTopMirrored_, core::site::Site drawMirrored_, core::site::Site tint_,
                     core::site::Site imageSize_, DWORD imageManager_, core::site::Var<WORD> mask_,
                     core::site::Var<BYTE *> buffer_, core::site::Var<int> pitch_, core::site::Var<int> clipLeft_,
                     core::site::Var<int> clipTop_, core::site::Var<int> clipRight_, core::site::Var<int> clipBottom_,
                     core::site::Var<short> imageWidth_, core::site::Var<short> imageHeight_,
                     const core::site::Site *resolveSite_, WORD (*resolve_)(WORD))
        : log(log_), feature(feature_), preview(preview_), markers(markers_), ground(ground_), draw(draw_), drawTop(drawTop_),
          drawTopMirrored(drawTopMirrored_), drawMirrored(drawMirrored_), tint(tint_), imageSize(imageSize_),
          imageManager(imageManager_), mask(mask_), buffer(buffer_), pitch(pitch_), clipLeft(clipLeft_),
          clipTop(clipTop_), clipRight(clipRight_), clipBottom(clipBottom_), imageWidth(imageWidth_),
          imageHeight(imageHeight_), resolveSite(resolveSite_), resolve(resolve_)
    {
    }
};

// From the game layer's register_settings: [video] colorblind_mode (default off). help: the debug panel's description,
// the game layer's own because only Emperor has a feng shui.
void RegisterSettings(const char *help);

// From the game layer's attach, after every module that checks the first bytes of these functions: checks every site, then
// installs all the hooks; otherwise (logged) the preview keeps the game's own colors.
void Attach(const Layout &l);

} // namespace core::display::preview_colors
