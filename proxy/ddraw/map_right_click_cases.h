// The world map's right click in both games (core/ui/map_right_click), for each game's test_restore: the real detour of
// input_update_mouse and the real map layout on fakes of the game's own passes. Included once by each test, which
// gives its addresses and its map's points.
//
// A pass is written as the games': input_update_mouse clears both of the right button's edges and sets one when the
// button changed, then the dispatch of the screen open now runs: the map lets its selection go at the press; the city
// opens the information window at the release; a window over the map closes to the map, some at the press and some at
// the release (both are run for each).
#pragma once

#include "core/display/map_screen.h"
#include "core/hook/site.h"
#include "core/ui/map_right_click.h"

#include <cstdio>

namespace map_click {

using core::site::At;

struct Point {
    int x, y;
};

struct Host {
    DWORD screen, editor, pressed, released, selected, selected2, mouseX, mouseY, sidebarX, ddHeight;
    int topBarH;
    void (*input)();              // the detour of input_update_mouse
    bool (*escape)();             // Esc pressed
    void (*automatic)(bool on);   // autorun::Requested() from now on
    void (*ourWindow)(bool open); // one of our windows opened or closed, and a pass of the game's loop hook
    void (*check)(bool ok, const char *what);
    bool (*logContains)(const char *text);
    void (*fault)();
};

enum Spot { kBeside, kOnMap, kFrame, kSidebar, kTopBar, kSpots };
constexpr const char *kSpotNames[] = {"beside the map", "on the map", "on its frame", "on the sidebar", "on the top bar"};

inline const Host *g_h = nullptr;
inline Point g_points[kSpots] = {}; // of the layout shown now; the frame at 0, 0: the map has none here
inline int g_top = 0; // the map area's first row, when it is not the host's topBarH
inline bool g_held = false; // the right button as the window procedure keeps it
inline bool g_heldBefore = false;
inline bool g_closeAtPress = false;
inline bool g_toCityFaults = false;
inline int g_toCity = 0, g_infoWindows = 0;

// input_update_mouse: __cdecl, no arguments.
inline void __cdecl FakeInputMouse()
{
    At<char>(g_h->pressed)[0] = 0;
    At<char>(g_h->released)[0] = 0;
    if (g_held != g_heldBefore) {
        At<char>(g_held ? g_h->pressed : g_h->released)[0] = 1;
    }
    g_heldBefore = g_held;
}

// The sidebar's way back to the city: __cdecl, no arguments.
inline void __cdecl FakeToCity()
{
    At<unsigned char>(g_h->screen)[0] = 1;
    if (g_toCityFaults) {
        g_h->fault();
    }
    ++g_toCity;
}

inline unsigned char Screen()
{
    return At<unsigned char>(g_h->screen)[0];
}

inline void SetScreen(int s)
{
    At<unsigned char>(g_h->screen)[0] = static_cast<unsigned char>(s);
}

inline void Pass()
{
    g_h->input();
    const bool pressed = At<char>(g_h->pressed)[0] != 0, released = At<char>(g_h->released)[0] != 0;
    switch (Screen()) {
    case 0x01:
        g_infoWindows += released;
        break;
    case 0x14: case 0x15: case 0x34:
        if (pressed) {
            At<int>(g_h->selected)[0] = 0;
            At<int>(g_h->selected2)[0] = -1;
        }
        break;
    default: // a window over the map
        if (g_closeAtPress ? pressed : released) {
            SetScreen(0x14);
        }
        break;
    }
}

// The points of a layout; the sidebar's and the top bar's are the first pixels of theirs.
inline void Points(Point beside, Point onMap, Point frame)
{
    g_points[kBeside] = beside;
    g_points[kOnMap] = onMap;
    g_points[kFrame] = frame;
    g_points[kSidebar] = Point{At<int>(g_h->sidebarX)[0], beside.y};
    g_points[kTopBar] = Point{beside.x, (g_top ? g_top : g_h->topBarH) - 1};
}

inline void Mouse(int spot)
{
    const Point p = g_points[spot];
    At<int>(g_h->mouseX)[0] = p.x;
    At<int>(g_h->mouseY)[0] = p.y;
}

inline void Start(int screen, int selected, int selected2)
{
    g_held = g_heldBefore = false;
    g_toCity = g_infoWindows = 0;
    SetScreen(screen);
    At<int>(g_h->editor)[0] = 0;
    At<int>(g_h->selected)[0] = selected;
    At<int>(g_h->selected2)[0] = selected2;
    Mouse(kSidebar);
    Pass();
}

inline void Press(int spot, int passesHeld = 1)
{
    Mouse(spot);
    g_held = true;
    for (int i = 0; i < passesHeld; ++i) {
        Pass();
    }
}

inline void Release(int spot)
{
    Mouse(spot);
    g_held = false;
    Pass();
    Pass(); // and nothing more in the next one
}

// Left once, in the city, and the click opened nothing there; or not left at all.
inline bool Left()
{
    return g_toCity == 1 && Screen() == 1 && g_infoWindows == 0;
}

inline bool Stayed(int screen = 0x14)
{
    return g_toCity == 0 && Screen() == screen && g_infoWindows == 0;
}

inline void Say(bool ok, const char *what, const char *a = "", const char *b = "")
{
    char line[200];
    std::snprintf(line, sizeof(line), "%s%s%s", what, a, b);
    g_h->check(ok, line);
}

// What looks like the background around the map is what a right click leaves from, and nothing else is: the picture of
// one frame drawn on a buffer filled with `empty` (the top bar's fake draws nothing), w x h pixels, the framed map at
// `framed`. When the background starts at another row, the first rows here find the places that still have the old one.
inline void AroundIsWhatIsDrawn(const WORD *picture, int w, int h, WORD empty, const RECT &framed)
{
    int wrong = 0, around = 0, wx = 0, wy = 0;
    const auto background = [&](int x, int y) {
        const POINT p{x, y};
        return picture[static_cast<size_t>(y) * w + x] != empty && !PtInRect(&framed, p);
    };
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const bool want = background(x, y);
            around += want;
            if (core::display::map_screen::Beside(x, y) != want && wrong++ == 0) {
                wx = x;
                wy = y;
            }
        }
    }
    char line[160];
    std::snprintf(line, sizeof(line), "beside the map = the background drawn, every pixel (%d of it; %d wrong, first %d,%d)",
                  around, wrong, wx, wy);
    g_h->check(wrong == 0 && around > 0, line);

    const Point before = g_points[kBeside];
    wrong = 0;
    for (int y = 0; y < 64; ++y) { // a city selected: only a click beside the map leaves at once
        g_points[kBeside] = Point{1, y};
        Start(0x14, 5, -1);
        Press(kBeside);
        Release(kBeside);
        wrong += background(1, y) ? !Left() : !Stayed();
    }
    g_points[kBeside] = before;
    std::snprintf(line, sizeof(line), "a click on each of the first 64 rows leaves where the background is (%d wrong)", wrong);
    g_h->check(wrong == 0, line);
}

// Every press and release: with a city, an army (the second selection) or nothing selected. hasBeside: the map leaves
// room around it, so the first point is beside it; otherwise that point is on the map like any other.
inline void Clicks(bool hasBeside)
{
    struct Selection {
        int first, second;
        const char *name;
    };
    for (const Selection &s : {Selection{0, -1, "nothing selected"}, Selection{5, -1, "a city selected"},
                               Selection{0, 3, "the second selection only"}}) {
        for (int down = 0; down < kSpots; ++down) {
            for (int up = 0; up < kSpots; ++up) {
                if ((down == kFrame || up == kFrame) && g_points[kFrame].x == 0) {
                    continue;
                }
                const bool selected = s.first != 0 || s.second != -1;
                const bool offDown = down == kSidebar || down == kTopBar, offUp = up == kSidebar || up == kTopBar;
                const bool leave = !offDown && !offUp && ((down == kBeside && hasBeside) || !selected);
                Start(0x14, s.first, s.second);
                Press(down, 1 + (down + up) % 3);
                const bool waits = g_toCity == 0 && Screen() == 0x14 && At<int>(g_h->selected)[0] == 0 &&
                                   At<int>(g_h->selected2)[0] == -1;
                Release(up);
                char where[96];
                std::snprintf(where, sizeof(where), "%s: down %s, up %s: ", s.name, kSpotNames[down], kSpotNames[up]);
                Say(waits && (leave ? Left() : Stayed()), where, leave ? "back to the city" : "stays");
                if (selected && !leave && !offDown && !offUp) { // the selection is gone now: the next click leaves
                    Press(down);
                    Release(up);
                    Say(Left(), where, "... the next click back to the city");
                }
            }
        }
    }
}

// The windows over the map, each closing at the press or at the release: that click never leaves the map; the next one
// beside the map does, though the city is still selected (as after donating to it).
inline void Windows()
{
    for (const int s : {0x1a, 0x21, 0x05, 0x0f, 0x03, 0x16, 0x1e, 0x54}) {
        for (const bool atPress : {false, true}) {
            for (const int spot : {kBeside, kOnMap}) {
                g_closeAtPress = atPress;
                Start(s, 5, -1);
                Press(spot, 2);
                Release(spot);
                char what[128];
                std::snprintf(what, sizeof(what), "window 0x%02x closing at the %s, a click %s: closed, ", s,
                              atPress ? "press" : "release", kSpotNames[spot]);
                Say(Stayed() && At<int>(g_h->selected)[0] == 5, what, "the map stays, the city still selected");
                Press(kBeside);
                Release(kBeside);
                Say(Left(), what, "the next click beside the map goes back to the city");
            }
        }
        // A window that opens while the button is held on the map: closed by that release at the most.
        g_closeAtPress = false;
        Start(0x14, 0, -1);
        Press(kBeside);
        SetScreen(s);
        Release(kBeside);
        char what[96];
        std::snprintf(what, sizeof(what), "window 0x%02x opened while the button is held: ", s);
        Say(Stayed(), what, "the map stays");
        // ... or opened and closed again under the held button.
        Start(0x14, 0, -1);
        Press(kBeside);
        SetScreen(s);
        Pass();
        SetScreen(0x14);
        Release(kBeside);
        Say(Stayed(), what, "and closed before it is let go: the map stays");
    }
}

// Our own windows open over the map without another screen, and take the button's release from the game; the mouse can
// also be let go outside the window. The game then keeps the button as held, and sees no press at the next click.
inline void LostRelease()
{
    Start(0x14, 0, -1);
    Press(kBeside);
    g_h->ourWindow(true);
    g_h->ourWindow(false);
    Release(kBeside);
    Say(Stayed(), "one of our windows opened and closed while the button is held: the map stays");
    Press(kBeside);
    Release(kBeside);
    Say(Left(), "... the next click back to the city");
    for (const bool window : {true, false}) {
        for (const int down : {kBeside, kOnMap}) {
            for (const int up : {kBeside, kOnMap}) {
                Start(0x14, 0, -1);
                Press(down);
                if (window) {
                    g_h->ourWindow(true); // ... and let go on it
                    g_h->ourWindow(false);
                }
                At<int>(g_h->selected)[0] = 5; // a city clicked
                Mouse(up);
                Pass(); // the next click: the game sees no press
                Release(up);
                const bool leaves = !window && up == kBeside;
                char what[160];
                std::snprintf(what, sizeof(what), "a press %s whose release is lost (%s), a city selected, a click %s: %s",
                              kSpotNames[down], window ? "on our window" : "outside the window", kSpotNames[up],
                              leaves ? "back to the city" : "the map stays");
                Say(leaves ? Left() : Stayed() && At<int>(g_h->selected)[0] == 5, what);
            }
        }
    }
}

// Where nothing changes: the campaign map, the editor, the city, a button that went down before the map was open.
inline void Elsewhere()
{
    for (const int s : {0x34, 0x15}) {
        Start(s, 0, -1);
        Press(kBeside);
        Release(kBeside);
        char what[64];
        std::snprintf(what, sizeof(what), "screen 0x%02x (not the world map of a game): stays", s);
        Say(Stayed(s), what);
    }
    Start(0x14, 0, -1);
    At<int>(g_h->editor)[0] = 1;
    Press(kBeside);
    Release(kBeside);
    Say(Stayed(), "the editor (editor_mode 1): stays");
    At<int>(g_h->editor)[0] = 0;
    Start(0x01, 0, -1);
    Press(kOnMap);
    Release(kOnMap);
    Say(g_toCity == 0 && Screen() == 1 && g_infoWindows == 1, "the city: its right click as before (the information)");
    Start(0x01, 0, -1);
    Press(kBeside);
    SetScreen(0x14);
    Release(kBeside);
    Say(Stayed(), "the button went down in the city, let go on the map: stays");
    // Esc closes a window with a right click of its own, a release without a press: the map stays, and only the next
    // Esc leaves it.
    g_closeAtPress = false;
    Start(0x1a, 0, -1);
    Mouse(kBeside);
    const bool taken = g_h->escape();
    Pass();
    Pass();
    Say(taken && Stayed(), "Esc over a window: closed, the map stays");
    g_h->escape();
    Say(g_toCity == 1 && Screen() == 1, "... the next Esc: back to the city, as before");
}

// Automatic runs: off, so that their clicks do what they do in the original, unless the run asks for it.
inline void Automatic(void (*attachAgain)())
{
    namespace mrc = core::ui::map_right_click;
    using core::site::Var;
    const mrc::Game game("test", Var<unsigned char>{g_h->screen}, 0x14, Var<int>{g_h->editor}, Var<char>{g_h->pressed},
                         Var<char>{g_h->released}, Var<int>{g_h->selected}, Var<int>{g_h->selected2},
                         Var<int>{g_h->mouseX}, Var<int>{g_h->mouseY}, Var<int>{g_h->sidebarX}, Var<int>{g_h->ddHeight},
                         g_h->topBarH, [] { FakeToCity(); });
    struct Case {
        bool automatic;
        const wchar_t *asks;
        bool on;
        const char *what;
    };
    for (const Case &c : {Case{true, nullptr, false, "an automatic run: off"},
                          Case{true, L"off", false, "an automatic run that asks for something else: off"},
                          Case{true, L"on", true, "an automatic run that asks for it: on"},
                          Case{true, L"on   ", true, "... with spaces after it: on"},
                          Case{false, nullptr, true, "a player's game: on"}}) {
        g_h->automatic(c.automatic);
        SetEnvironmentVariableW(mrc::kRunVariable, c.asks);
        mrc::Attach(game);
        Start(0x14, 0, -1);
        Press(kBeside);
        Release(kBeside);
        Say(mrc::On() == c.on && (c.on ? Left() : Stayed()), c.what);
    }
    g_h->automatic(false);
    SetEnvironmentVariableW(mrc::kRunVariable, nullptr);
    Say(g_h->logContains("test: map right click: off (an automatic run: always off unless the run asks)") &&
            g_h->logContains("test: map right click: on (an automatic run that asks for it)"),
        "log: on or off, and why");
    attachAgain();
}

// The way back faults: still the map, the release the game's; off from then on.
inline void Fault(void (*attachAgain)())
{
    Start(0x14, 0, -1);
    Press(kBeside);
    Mouse(kBeside);
    g_held = false;
    g_toCityFaults = true;
    g_h->input();
    g_toCityFaults = false;
    Say(Screen() == 0x14 && At<char>(g_h->released)[0] == 1 && g_toCity == 0,
        "a fault on the way back: still the map, the release not taken");
    Say(g_h->logContains("feature \"right click on the world map (core/ui/map_right_click)\" switched off") &&
            g_h->logContains("map right click: off after an error"),
        "... logged, switched off");
    Start(0x14, 5, -1);
    Press(kBeside);
    Release(kBeside);
    Say(Stayed() && At<int>(g_h->selected)[0] == 0, "... afterwards the game's own right click (the selection let go)");
    attachAgain();
    Start(0x14, 0, -1);
    Press(kBeside);
    Release(kBeside);
    Say(Left(), "... attached again: on");
}

} // namespace map_click
