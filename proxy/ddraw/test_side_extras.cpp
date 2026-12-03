// Offline test of core/ui/side_extras (not the game): the game speed and the pause button below the side panel, on a fake
// game with a screen of its own and a painter that records what it draws.
//   layout     every screen height from 768 to 2160 at both games' widths: nothing on a low screen, then the arrows'
//              row alone, then "Game speed" above it; everything inside the panel, nothing over anything else; a point is
//              a button's exactly where it is drawn; a wide word moves the button to the line above or under the arrows
//   drawing    drawn after the space was drawn, again only when something changed (the rows under it put back first),
//              nothing of it on another screen; a screen of another size asks for a redraw, not for ever
//   input      pressed and let go on the same button; not when only one of the two was there; 10% and 100% are the ends;
//              the pause button as the P key, its word following the flag
//   window     another screen with the side panel: shown, nothing lights or is clicked, never drawn over (a window may lie
//              on it); a change there asks for a redraw, once
//   panel      the campaign map and the editors: the panel without the block; too low for the block: no panel of ours
//   values     a speed or a pause flag that makes no sense: not drawn, not clicked, one line in the log
//   setting    off and on again while playing: a redraw each time
//   automatic  an automatic run never shows it, unless its environment asks (padded too)
//   fault      a fault in a drawing: off, the game's values put back, a redraw, nothing of ours afterwards
// Writes test_side_extras.log.
#include "core/diag/guard.h"
#include "core/log.h"
#include "core/settings/settings.h"
#include "core/ui/side_extras.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// The settings registry and the smoke test's state: only what side_extras uses.
namespace core::settings {
namespace {
Apply g_apply = nullptr;
}
int Register(const Item &item)
{
    return std::strcmp(item.key, "side_extras") == 0 && std::strcmp(item.defaultValue, "on") == 0 ? 0 : -1;
}
void OnChange(int index, Apply apply)
{
    if (index == 0) {
        g_apply = apply;
    }
}
} // namespace core::settings

namespace core::diag::autorun {
bool g_automatic = false;
bool Requested()
{
    return g_automatic;
}
} // namespace core::diag::autorun

namespace {

namespace se = core::ui::side_extras;
namespace co = core::options;
using se::Box;
using se::Part;

int g_failures = 0;

void Check(bool ok, const char *what)
{
    if (!ok) {
        std::printf("  FAIL: %s\n", what);
        ++g_failures;
    }
}

int LogCount(const char *text)
{
    FILE *f = std::fopen("test_side_extras.log", "rb");
    if (!f) {
        return 0;
    }
    std::string all;
    char buf[4096];
    for (size_t n; (n = std::fread(buf, 1, sizeof(buf), f)) > 0;) {
        all.append(buf, n);
    }
    std::fclose(f);
    int count = 0;
    for (size_t at = all.find(text); at != std::string::npos; at = all.find(text, at + 1)) {
        ++count;
    }
    return count;
}

// ---- the fake game ----

constexpr int kW = 1920;
int g_h = 1080;
std::vector<unsigned short> g_screen;
bool g_city = true, g_window = false; // g_window: a window over the city
int g_speed = 90, g_paused = 0, g_toggles = 0, g_redraws = 0, g_sets = 0;
int g_clip = 5; // a value of the game's that drawing changes
int g_labelW = 80, g_valueW = 31, g_wordW = 42;
bool g_fault = false;
se::Mouse g_mouse;

constexpr unsigned short kSpace = 0x1111, kInk = 0x7777;

struct Fake : co::Painter {
    int texts = 0, arrows = 0, bars = 0, insets = 0;
    int hoverBars = 0;
    std::vector<std::string> words;
    std::vector<co::ArrowState> states;
    std::vector<Box> arrowAt, barAt;
    void Clear() { *this = Fake(); }
    void Fill(int x, int y, int w, int h)
    {
        for (int yy = y; yy < y + h; ++yy) {
            for (int xx = x; xx < x + w; ++xx) {
                g_screen[static_cast<size_t>(yy) * kW + xx] = kInk;
            }
        }
    }
    void Panel(int, int, int, int) override {}
    void Inset(int, int, int, int) override { ++insets; }
    void ButtonBar(int x, int y, int w, int style) override
    {
        ++bars;
        hoverBars += style;
        barAt.push_back(Box{x, y, w, 25});
        Fill(x, y, w, 25);
    }
    void Frame(int, int, int, int) override {}
    void Strip(int, int, int) override {}
    void Check(int, int, bool) override {}
    void ArrowButton(int x, int y, co::Arrow, co::ArrowState s) override
    {
        ++arrows;
        states.push_back(s);
        arrowAt.push_back(Box{x, y, 24, 24});
        Fill(x, y, 24, 24);
    }
    void Knob(int, int) override {}
    void Thumb(int, int) override {}
    void Line(int, int, int) override {}
    void Text(const char *t, int x, int y, co::Font f) override
    {
        ++texts;
        words.push_back(t);
        Fill(x, y, TextWidth(t, f), 12);
        if (g_fault) {
            *reinterpret_cast<volatile int *>(0x10) = 1;
        }
    }
    int TextWidth(const char *, co::Font f) override
    {
        return f == co::Font::SideLabel ? g_labelW : f == co::Font::SideValue ? g_valueW : g_wordW;
    }
    void TipBox(int, int, int, int) override {}
};
Fake g_painter;

core::diag::Feature g_feature{"side panel extras (test)"};
const se::Look kZeus(se::Pads(10, 10, 8, 8, 8, 8), -3, 14, 5, 5, 0, 32);
const se::Look kEmperor(se::Pads(17, 18, 14, 15, 10, 11), 0, 24, 6, 5, 48, 80);
const se::Look &kLook = kZeus;
int g_panels = 0; // the game's panel drawn

bool ShownNow() { return g_city; }
bool City() { return g_city && !g_window; }
bool Canvas(se::Canvas *c)
{
    *c = se::Canvas{g_screen.data(), kW, kW, g_h};
    return true;
}
Box Panel() { return Box{kW - 175, 768, 172, g_h - 768}; }
void DrawPanel(const Box &) { ++g_panels; }
se::Mouse Mouse() { return g_mouse; }
int Speed() { return g_speed; }
void SetSpeed(int v)
{
    g_speed = v;
    ++g_sets;
}
int Paused() { return g_paused; }
void Toggle()
{
    g_paused = g_paused ? 0 : 1;
    ++g_toggles;
}
std::string Label() { return "Game speed"; }
co::Painter &Begin(core::diag::Restore &keep)
{
    keep.Set(static_cast<volatile int *>(&g_clip), 99);
    return g_painter;
}
void Redraw() { ++g_redraws; }

const se::Game kGame("test", g_feature, kLook, &ShownNow, &City, &Canvas, &DrawPanel, &Mouse, &Speed, &SetSpeed, &Paused, &Toggle, &Label,
                     &Begin, &Redraw);

void NewScreen(int h)
{
    g_h = h;
    g_screen.assign(static_cast<size_t>(kW) * h, kSpace);
}

void SpaceDrawn(bool controls = true) // the game draws its background, then we are told
{
    std::fill(g_screen.begin(), g_screen.end(), kSpace);
    g_painter.Clear();
    g_panels = 0;
    se::SpaceDrawn(Panel(), controls);
}

bool Ink()
{
    return std::find(g_screen.begin(), g_screen.end(), kInk) != g_screen.end();
}

se::Layout Now()
{
    return se::LayOut(Panel(), kLook, g_labelW, g_valueW, g_wordW);
}

void At(const Box &b, bool pressed, bool released, bool held)
{
    g_mouse = se::Mouse{b.x + b.w / 2, b.y + b.h / 2, pressed, released, held};
}

// One frame of the game: its drawing, then its input (both with this frame's mouse), as both games have it.
bool Step(const Box &b, bool pressed, bool released, bool held)
{
    At(b, pressed, released, held);
    se::EveryDraw();
    return se::Input();
}

bool Click(const Box &b)
{
    const bool early = Step(b, true, false, true);
    const bool used = Step(b, false, true, false);
    g_mouse.released = false;
    se::EveryDraw(); // what it changed is drawn on the next frame
    Check(!early, "a press alone does nothing");
    return used;
}

// ---- the tests ----

bool Within(const Box &in, const Box &out)
{
    return in.x >= out.x && in.y >= out.y && in.x + in.w <= out.x + out.w && in.y + in.h <= out.y + out.h;
}
bool Apart(const Box &a, const Box &b)
{
    return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
}

void Layouts()
{
    struct GameSize {
        const char *name;
        const se::Look &look;
        int x, top, w, bottom, labelW, valueW, wordW;
        int firstRow, firstLabel; // the first heights that show the arrows' row, then the words above it
        int buttonW;
    };
    // Zeus's own side panel has its panel from row 600 to the picture, 168 above the bottom: as high as Pericles's.
    const GameSize games[] = {{"emperor", kEmperor, 1703, 773, 217, 4, 76, 25, 49, 822, 854, 80},
                              {"zeus, pericles", kZeus, 1745, 768, 172, 0, 66, 31, 42, 808, 822, 64},
                              {"zeus, original", kZeus, 1745, 600, 175, 168, 66, 31, 42, 808, 822, 64}};
    for (const GameSize &g : games) {
        for (int h = 768; h <= 2160; ++h) {
            const Box panel{g.x, g.top, g.w, h - g.top - g.bottom};
            const se::Layout l = se::LayOut(panel, g.look, g.labelW, g.valueW, g.wordW);
            if (l.shown != (h >= g.firstRow) || l.labelled != (h >= g.firstLabel)) {
                std::printf("  FAIL: %s at %d rows: shown %d, with its words %d\n", g.name, h, l.shown, l.labelled);
                ++g_failures;
                continue;
            }
            if (!l.shown) {
                Check(l.At(panel.x + 20, panel.y + 12) == Part::None, "nothing shown: nothing to click");
                continue;
            }
            bool ok = l.slower.w == 24 && l.slower.h == 24 && l.faster.w == 24 && l.faster.h == 24 && l.pause.h == 25 &&
                      l.pause.w == g.buttonW && l.pause.w >= g.wordW && l.pause.x > l.faster.x; // beside the arrows in both games
            ok = ok && Within(l.slower, l.area) && Within(l.faster, l.area) && Within(l.pause, l.area) &&
                 Within(l.area, panel) && Apart(l.slower, l.faster) && Apart(l.faster, l.pause) && (!l.labelled || l.labelY >= l.area.y) &&
                 l.valueX >= l.slower.x + 24 && l.valueX + l.valueW <= l.faster.x;
            for (int y = panel.y; ok && y < std::min(panel.y + 80, panel.y + panel.h); ++y) {
                for (int x = panel.x - 2; x < panel.x + panel.w + 2; ++x) {
                    const Part want = l.slower.Has(x, y)   ? Part::Slower
                                      : l.faster.Has(x, y) ? Part::Faster
                                      : l.pause.Has(x, y)  ? Part::Pause
                                                           : Part::None;
                    ok = ok && l.At(x, y) == want;
                }
            }
            if (!ok) {
                std::printf("  FAIL: %s at %d rows: the block's places\n", g.name, h);
                ++g_failures;
            }
        }
    }
    const se::Layout e = se::LayOut(Box{1703, 773, 217, 303}, kEmperor, 76, 25, 49);
    Check(e.labelX == 1720 && e.labelY == 787 && e.slower == Box{1720, 811, 24, 24} && e.valueW == 48 &&
              e.faster == Box{1792, 811, 24, 24} && e.pause == Box{1822, 810, 80, 25},
          "emperor at 1080 rows: the approved places");
    const Box panel{0, 768, 172, 312};
    se::Layout l = se::LayOut(panel, kLook, 40, 31, 70); // a longer word: a button 96 wide
    Check(l.shown && l.pause.w == 96 && l.pause.y == 776 && l.slower.y == 776 + 27 && l.pause.x == 10 + 152 - 96,
          "a button too wide for the arrows' row: at the end of the words' line");
    l = se::LayOut(panel, kLook, 90, 31, 70);
    Check(l.shown && l.pause.x == 10 && l.pause.y == l.slower.y + 26 && l.slower.y == 776 + 14,
          "nor there: under the arrows");
    l = se::LayOut(panel, kLook, 90, 31, 400);
    Check(!l.shown, "a word wider than the panel: nothing");
    l = se::LayOut(panel, kLook, 0, 31, 42);
    Check(l.shown && !l.labelled && l.slower.y == 776, "no words from the game: the arrows' row alone");
}

void Drawing()
{
    NewScreen(1080);
    g_mouse = se::Mouse{};
    SpaceDrawn();
    Check(g_painter.arrows == 2 && g_painter.bars == 1 && g_painter.texts == 3 && g_painter.words[0] == "Game speed" &&
              g_painter.words[1] == "90%" && g_painter.words[2] == "Pause" && g_painter.insets == 0,
          "drawn after the space was drawn");
    Check(g_panels == 1, "the game's panel first, once");
    Check(g_clip == 5, "the game's value put back after drawing");
    const se::Layout l = Now();
    Check(g_painter.arrowAt[0] == l.slower && g_painter.arrowAt[1] == l.faster && g_painter.barAt[0] == l.pause,
          "drawn exactly where it is clicked");
    const std::vector<unsigned short> before = g_screen;
    for (int y = 0; y < g_h; ++y) {
        for (int x = 0; x < kW; ++x) {
            if (g_screen[static_cast<size_t>(y) * kW + x] != kSpace && !l.area.Has(x, y)) {
                Check(false, "something drawn outside the block's area");
                y = g_h;
                break;
            }
        }
    }
    g_painter.Clear();
    for (int i = 0; i < 50; ++i) {
        se::EveryDraw();
    }
    Check(g_painter.arrows == 0 && g_painter.texts == 0 && g_redraws == 0, "nothing changed: nothing drawn");
    g_speed = 100;
    se::EveryDraw();
    Check(g_painter.arrows == 2 && g_painter.words[1] == "100%" && g_screen == before, "the speed changed: drawn again");
    g_valueW = 9; // a narrower number: nothing of the wider one may stay
    g_speed = 10;
    se::EveryDraw();
    Check(g_screen[static_cast<size_t>(l.valueY + 2) * kW + l.valueX + 3] == kSpace, "the rows under it put back first");
    g_valueW = 31;
    g_speed = 90;
    se::EveryDraw();

    g_painter.Clear();
    At(l.faster, false, false, false);
    se::EveryDraw();
    Check(g_painter.states.size() == 2 && g_painter.states[0] == co::ArrowState::Normal &&
              g_painter.states[1] == co::ArrowState::Hover,
          "the arrow under the mouse lights");
    g_painter.Clear();
    At(l.pause, false, false, false);
    se::EveryDraw();
    Check(g_painter.hoverBars == 1, "the button under the mouse: the darker bar");
    g_painter.Clear();
    At(l.slower, true, false, true);
    se::Input();
    se::EveryDraw();
    Check(!g_painter.states.empty() && g_painter.states[0] == co::ArrowState::Pressed, "held: pressed");
    g_mouse = se::Mouse{};
    se::EveryDraw();

    g_city = false; // no city in progress
    SpaceDrawn();
    se::EveryDraw();
    Check(!Ink() && !se::Input() && g_panels == 1, "no city in progress: the panel without the block");
    g_city = true;
    SpaceDrawn();
    Check(Ink() && g_redraws == 0, "a city again: drawn with the space");

    NewScreen(1440);
    g_redraws = 0;
    for (int i = 0; i < 40; ++i) {
        se::EveryDraw();
    }
    Check(g_redraws == 8 && !Ink() && LogCount("not seen being drawn") == 1, "another size: asked for, not for ever");
    SpaceDrawn();
    Check(Ink(), "drawn for the new size");
    NewScreen(768);
    g_redraws = 0;
    SpaceDrawn();
    se::EveryDraw();
    Check(!Ink() && g_redraws == 0 && !se::Input(), "768 rows: nothing, and nothing asked for");
    NewScreen(800);
    SpaceDrawn();
    for (int i = 0; i < 20; ++i) {
        se::EveryDraw();
        se::EveryLoop();
    }
    Check(!Ink() && g_redraws == 0 && g_panels == 0, "800 rows: nothing, not even the panel, and nothing asked for");
    NewScreen(1080);
    std::fill(g_screen.begin(), g_screen.end(), kSpace);
    g_panels = 0;
    se::SpaceDrawn(Box{}, true);
    se::EveryDraw();
    Check(!Ink() && g_panels == 0 && g_redraws == 0, "no such space on this screen: nothing, and nothing asked for");
}

void InputTest()
{
    NewScreen(1080);
    g_speed = 90;
    SpaceDrawn();
    const se::Layout l = Now();
    Check(Click(l.slower) && g_speed == 80, "slower");
    Check(Click(l.faster) && Click(l.faster) && g_speed == 100, "faster, twice");
    g_sets = 0;
    Check(Click(l.faster) && g_speed == 100 && g_sets == 0, "100% is the end: the click is used, nothing is set");
    g_speed = 10;
    Check(Click(l.slower) && g_speed == 10 && g_sets == 0, "10% is the end");
    g_painter.Clear();
    Check(Click(l.pause) && g_paused == 1 && g_toggles == 1 && g_painter.words.back() == "Resume", "pause: Resume shown");
    g_painter.Clear();
    Check(Click(l.pause) && g_paused == 0 && g_toggles == 2 && g_painter.words.back() == "Pause", "resume: Pause shown");
    const Box city{100, 100, 10, 10};
    g_sets = 0;
    Step(city, true, false, true);
    Check(!Step(l.faster, false, true, false) && g_sets == 0, "pressed on the city, let go on a button: nothing");
    Step(l.faster, true, false, true);
    Check(!Step(city, false, true, false) && g_sets == 0, "pressed on a button, let go on the city: nothing");
    Step(l.faster, true, false, true);
    Check(!Step(l.slower, false, true, false) && g_sets == 0, "pressed on one, let go on another: nothing");
    Step(l.faster, true, false, true);
    g_mouse = se::Mouse{100, 100, false, false, false}; // let go while the game did not ask us
    se::EveryDraw();
    Check(!Step(l.faster, false, true, false) && g_sets == 0, "a press whose end was not seen is forgotten");
    Check(!Click(city), "elsewhere: the game's");
    g_city = false;
    Check(!Click(l.faster) && g_sets == 0, "no city in progress: not clicked");
    g_city = true;
    SpaceDrawn();
}

void WindowOver()
{
    NewScreen(1080);
    g_speed = 90;
    const se::Layout l = Now();
    g_window = true;
    At(l.faster, false, false, false);
    SpaceDrawn();
    Check(Ink() && g_painter.states[1] == co::ArrowState::Normal, "a window over the city: shown, nothing lights");
    g_sets = g_toggles = 0;
    Check(!Click(l.faster) && !Click(l.pause) && g_sets == 0 && g_toggles == 0, "a window over the city: not clicked");
    // Something changes while the window is open: never drawn (the window may lie on it), one redraw asked for.
    const std::vector<unsigned short> before = g_screen;
    g_redraws = 0;
    se::EveryLoop();
    Check(g_redraws == 0, "another screen, nothing changed: nothing asked for");
    g_paused = 1; // the P key in front of the troops
    for (int i = 0; i < 20; ++i) {
        se::EveryLoop();
        se::EveryDraw();
    }
    Check(g_redraws == 1 && g_screen == before, "another screen, a change: one redraw asked for, nothing drawn over it");
    SpaceDrawn();
    Check(g_painter.words.back() == "Resume", "... and the new word comes with it");
    g_paused = 0;
    se::EveryLoop();
    g_paused = 1;
    se::EveryLoop();
    g_paused = 0;
    se::EveryLoop();
    Check(g_redraws == 3, "changed, back before the redraw, changed again: asked for again");
    SpaceDrawn();
    SpaceDrawn(false);
    Check(!Ink() && g_panels == 1, "the campaign map, an editor: the panel without the block");
    g_redraws = 0;
    g_paused = 1;
    se::EveryLoop();
    se::EveryDraw();
    Check(g_redraws == 0 && !Ink(), "... where a change is nothing");
    g_paused = 0;
    g_window = false;
    SpaceDrawn();
    Step(l.pause, true, false, true);
    g_window = true; // a window opens while the button is held
    Step(l.pause, false, false, true);
    g_window = false;
    Check(!Step(l.pause, false, true, false) && g_toggles == 0, "a press from before a window: forgotten");
    Check(Click(l.faster) && g_speed == 100, "the window closed: clicked again");
}

void Values()
{
    NewScreen(1080);
    g_mouse = se::Mouse{};
    g_speed = 95;
    SpaceDrawn();
    const se::Layout l = Now();
    g_sets = 0;
    Check(!Ink() && !Click(l.faster) && g_sets == 0, "a speed of 95: not shown, not clicked");
    g_speed = 90;
    se::EveryDraw();
    Check(Ink(), "a speed of the game's again: shown");
    g_paused = 7;
    se::EveryDraw();
    Check(!Ink() && LogCount("are not values the game uses") == 1, "a pause flag of 7: taken away; one line in the log");
    g_paused = 0;
    g_speed = 0;
    se::EveryDraw();
    Check(!Ink(), "a speed of 0: not shown");
    g_speed = 90;
    se::EveryDraw();
}

void Setting()
{
    g_redraws = 0;
    core::settings::g_apply(0, "off", false);
    Check(g_redraws == 1 && !se::On(), "off: the space drawn again");
    SpaceDrawn();
    se::EveryDraw();
    const se::Layout l = Now();
    Check(!Ink() && !Click(l.pause) && g_panels == 0, "off: nothing there, no panel, nothing clicked");
    core::settings::g_apply(0, "off", false);
    Check(g_redraws == 1, "off again: no change");
    core::settings::g_apply(0, "on", false);
    Check(g_redraws == 2 && se::On(), "on: the space drawn again");
    SpaceDrawn();
    Check(Ink(), "on: there");
}

void Automatic()
{
    core::diag::autorun::g_automatic = true;
    SetEnvironmentVariableW(se::kRunVariable, nullptr);
    se::Attach(kGame, true, nullptr);
    Check(!se::On() && LogCount("test: side extras: off (an automatic run: always off unless the run asks)") == 1,
          "an automatic run: off");
    SpaceDrawn();
    se::EveryDraw();
    Check(!Ink(), "an automatic run: nothing drawn");
    SetEnvironmentVariableW(se::kRunVariable, L"off");
    se::Attach(kGame, true, nullptr);
    Check(!se::On(), "another value: off");
    SetEnvironmentVariableW(se::kRunVariable, L"on   ");
    se::Attach(kGame, true, nullptr);
    Check(se::On() && LogCount("test: side extras: on (an automatic run that asks for it)") == 1, "one that asks: on");
    core::settings::g_apply(0, "off", true);
    Check(!se::On(), "one that asks, the setting off: off");
    core::settings::g_apply(0, "on", true);
    core::diag::autorun::g_automatic = false;
    SetEnvironmentVariableW(se::kRunVariable, nullptr);
    se::Attach(kGame, false, "a test");
    Check(!se::On() && LogCount("test: side extras: off (not installed: a test)") == 1, "not installed: off");
    se::Attach(kGame, true, nullptr);
    Check(se::On(), "a player's start: on");
}

void Fault()
{
    SpaceDrawn();
    g_redraws = 0;
    g_fault = true;
    g_speed = 50;
    se::EveryDraw();
    g_fault = false;
    Check(!core::diag::Enabled(g_feature) && !se::On() && g_redraws == 1 && g_clip == 5 &&
              LogCount("side extras: off after an error") == 1,
          "a fault: off, the game's value put back, the space drawn again");
    SpaceDrawn();
    se::EveryDraw();
    const se::Layout l = Now();
    g_sets = 0;
    Check(!Ink() && !Click(l.faster) && g_sets == 0, "afterwards: nothing of ours");
}

} // namespace

int main()
{
    DeleteFileA("test_side_extras.log");
    core_log_open(GetModuleHandleW(nullptr), "test_side_extras.log");
    core::diag::InstallExceptionLog();
    se::RegisterSettings();
    core::settings::g_apply(0, "on", true);
    se::Attach(kGame, true, nullptr);
    Layouts();
    Drawing();
    InputTest();
    WindowOver();
    Values();
    Setting();
    Automatic();
    Fault();
    std::printf("RESULT: %s (%d failure(s))\n", g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
