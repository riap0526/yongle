// The world map closed with a right click (both games), as the games' other windows close. The original reads a right
// click there only when the button goes down, to let the selected city go; the way back is the sidebar's button.
//
// A click counts when the button goes down on the map screen and is let go there: the city screen opens the information
// of the building under the mouse when the right button is let go, so leaving at the press would open it with the same
// click. When the map is left, the release is taken from the pass (the game's dispatch, later in that pass, already
// runs for the city). A click that closes a window over the map does not leave it: every such window is a screen of
// its own, so the button did not go down on the map screen.
//
// Where the button goes down (core/display/map_screen: Beside):
//   beside the map       (the city or the blurred map around it): back to the city, whatever is selected;
//   on the map           with a selection: the game lets it go, nothing more; without one: back to the city. A map that
//                        fills its area, and one the game draws its own way, is all map;
//   anywhere else        (the sidebar, the top bar): nothing.
// The button may be let go anywhere on or beside the map; on it only while nothing is selected. A release can get lost
// (one of our windows took it, or the mouse was outside the window): the game then sees no press at the next click, so
// that click could still go by the old one. So the opening of one of our windows ends the click (the map stays the open
// screen under it), and a selection on the map is looked at again at the release.
//
// Nothing here knows a game address: the game layer gives its variables (read at each use) and its way back to the city
// (what the sidebar's button calls), and calls AfterMouse right after the game's input_update_mouse. An automatic run
// has it off unless it asks for it (kRunVariable), so that its clicks do what they do in the original.
//
// Failure: one guard of its own. After an error the right click is the game's again (Esc and the rest stay on).
//
// Threads: the game thread only.
#pragma once

#include "core/diag/guard.h"
#include "core/hook/site.h"

namespace core::ui::map_right_click {

// The variable an automatic run asks with ("on").
constexpr wchar_t kRunVariable[] = L"IMPRESSIONS_MAP_RIGHT_CLICK";

enum class Place { Elsewhere, OnMap, BesideMap };

// One input pass, as the game's input_update_mouse left it.
struct Pass {
    bool mapScreen; // the world map is the screen open (not the editor's)
    bool pressed;   // the right button went down in this pass
    bool released;  // ... was let go in this pass
    bool selected;  // a city is selected on the map (before the game lets it go in this pass)
    Place place;    // where the mouse is
};

// The rule alone.
class Click {
public:
    // True: back to the city now (and the release is not for the game).
    bool Step(const Pass &p)
    {
        if (!p.mapScreen) {
            held_ = false;
            return false;
        }
        if (p.pressed) {
            held_ = Counts(p);
            return false;
        }
        if (!p.released) {
            return false;
        }
        const bool leave = held_ && Counts(p);
        held_ = false;
        return leave;
    }
    void Forget() { held_ = false; }

private:
    static bool Counts(const Pass &p)
    {
        return p.place == Place::BesideMap || (p.place == Place::OnMap && !p.selected);
    }

    bool held_ = false; // the button went down on the map, where letting it go leaves
};

// What the game gives. Every field is required (the constructor takes them all).
struct Game {
    using Leave_fn = void (*)();

    Game(const char *log, core::site::Var<unsigned char> screen, unsigned char mapScreen, core::site::Var<int> editor,
         core::site::Var<char> rightPressed, core::site::Var<char> rightReleased, core::site::Var<int> selected,
         core::site::Var<int> selected2, core::site::Var<int> mouseX, core::site::Var<int> mouseY,
         core::site::Var<int> sidebarX, core::site::Var<int> ddHeight, int topBarH, Leave_fn toCity)
        : log(log), screen(screen), mapScreen(mapScreen), editor(editor), rightPressed(rightPressed),
          rightReleased(rightReleased), selected(selected), selected2(selected2), mouseX(mouseX), mouseY(mouseY),
          sidebarX(sidebarX), ddHeight(ddHeight), topBarH(topBarH), toCity(toCity)
    {
    }

    const char *log;                              // the log lines' prefix: "zeus" or "emperor"
    core::site::Var<unsigned char> screen;        // game_screen
    unsigned char mapScreen;                      // its value on the world map
    core::site::Var<int> editor;                  // editor_mode: 1 in the editors
    core::site::Var<char> rightPressed, rightReleased; // the right button's edges in this pass
    core::site::Var<int> selected, selected2;     // the map's selection (0: none) and its second one (-1: none)
    core::site::Var<int> mouseX, mouseY;          // game pixels
    core::site::Var<int> sidebarX, ddHeight;      // the map area: left of the sidebar, down to the screen's height
    int topBarH; // ... and below the top bar: where the game draws its map from (the one we show: ShownTop)
    Leave_fn toCity;                              // the sidebar's "return to the city"
};

// At attach, once the hook of input_update_mouse is in. Reads whether this is an automatic run and what it asks for.
void Attach(const Game &game);

// Right after the game's input_update_mouse, in every pass (before the draw and the dispatch of that pass).
void AfterMouse();

// One of our own windows opened over the game (the game layer's pause for it): a right button held then is not the
// map's any more.
void WindowOpened();

// The offline tests: attached and on, whatever the environment; the feature on again after a fault.
void AttachForTest(const Game &game);
bool On();

} // namespace core::ui::map_right_click
