// The speed and the pause button below the side panel (side_extras.h).
#include "core/ui/side_extras.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "core/diag/autorun.h"
#include "core/diag/perf.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/options/fit.h"
#include "core/options/menu_text.h"
#include "core/settings/settings.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <vector>

namespace core::ui::side_extras {
namespace {

namespace co = core::options;

constexpr int kTile = 16;          // the button bar is made of tiles
constexpr int kWordMargin = 12;    // a button's width beyond its word's
constexpr int kMargin = 4;         // kept around the block: shadows, letters that start above their line
constexpr int kAskLimit = 8;       // redraws asked for in a row without the space being drawn

bool g_setting = true;
bool g_attached = false;
bool g_automatic = false, g_asked = false;
const Game *g_game = nullptr;
int g_phase = -1, g_phaseRows = -1;

// What the block was drawn from (a change: drawn again).
struct Shown {
    bool valid = false; // the values made sense
    int speed = 0, paused = 0;
    Part hover = Part::None, pressed = Part::None;
    bool operator==(const Shown &o) const
    {
        return valid == o.valid && speed == o.speed && paused == o.paused && hover == o.hover && pressed == o.pressed;
    }
};

// The space as last drawn by the game: the screen it was on, the block's place, the rows under it.
struct Space {
    bool known = false;
    int w = 0, h = 0, pitch = 0;
    Layout layout; // shown: the block is there
    std::vector<unsigned short> under; // layout.area
    std::string label;
    Shown shown;
} g_space;

// The rows of information under the block.
struct Rows {
    bool read = false;                // data is from g_readAt
    unsigned long long readAt = 0;
    int texts = 0;                    // core::lang::g_changes then
    side_rows::Data data;
    bool placed = false;              // the rest is of the space as last drawn by the game
    Box area;                         // what they may touch: from under the block to the panel's end
    int x = 0, w = 0, top = 0, room = 0;
    bool laidOut = false;             // layout is for data, laidW and laidRoom
    int laidW = 0, laidRoom = 0;
    side_rows::Layout layout;
    int drawnH = 0;                   // the rows of area drawn over
    std::vector<unsigned short> under;
} g_rows;
unsigned long long (*g_clock)() = nullptr;
int g_rowsLogged = 0, g_unemployedLogged = 0;
constexpr int kRowsLogLimit = 60, kUnemployedLogLimit = 10;

Part g_pressed = Part::None; // the button the left button went down on
int g_asks = 0;
int g_changesAsked = 0; // EveryLoop: the redraws asked for so far (the first few are logged)
Shown g_askedFor;      // EveryLoop: the change a redraw was asked for
bool g_loggedValues = false;

const char *Why()
{
    if (!g_automatic) {
        return "the setting";
    }
    return g_asked ? "an automatic run that asks for it" : "an automatic run: always off unless the run asks";
}

void LogState()
{
    core_log("%s: side extras: %s (%s)", g_game->log, On() ? "on" : "off", Why());
}

bool SameScreen(const Canvas &c)
{
    return g_space.known && g_space.w == c.w && g_space.h == c.h && g_space.pitch == c.pitch;
}

bool Inside(const Box &b, const Canvas &c)
{
    return b.x >= 0 && b.y >= 0 && b.w > 0 && b.h > 0 && b.x + b.w <= c.w && b.y + b.h <= c.h && c.w <= c.pitch;
}

void Copy(const Canvas &c, bool keep)
{
    const Box &a = g_space.layout.area;
    for (int y = 0; y < a.h; ++y) {
        unsigned short *screen = c.px + static_cast<size_t>(a.y + y) * c.pitch + a.x;
        unsigned short *kept = &g_space.under[static_cast<size_t>(y) * a.w];
        std::memcpy(keep ? kept : screen, keep ? screen : kept, a.w * sizeof(unsigned short));
    }
}

Shown Now()
{
    const Game &g = *g_game;
    Shown s;
    s.speed = g.speed();
    s.paused = g.paused();
    s.valid = s.speed >= 10 && s.speed <= 100 && s.speed % 10 == 0 && (s.paused == 0 || s.paused == 1);
    if (!s.valid) {
        if (!g_loggedValues) {
            g_loggedValues = true;
            core_log("%s: side extras: not shown: game speed %d, pause flag %d are not values the game uses", g.log,
                     s.speed, s.paused);
        }
        return s;
    }
    if (!g.city()) {
        g_pressed = Part::None; // a window is open over the city: shown only
        return s;
    }
    const Mouse m = g.mouse();
    // The games draw a frame before they ask for its input: on the frame of the release the press is still needed.
    if (!m.held && !m.released) {
        g_pressed = Part::None; // let go somewhere the game did not ask us
    }
    const Part at = g_space.layout.At(m.x, m.y);
    s.pressed = g_pressed != Part::None && at == g_pressed ? g_pressed : Part::None;
    s.hover = m.held && g_pressed == Part::None ? Part::None : at; // dragging something over it: nothing lights
    return s;
}

const char *PauseWord(int paused)
{
    return core::lang::Tr(paused ? co::menu_text::kSideResume : co::menu_text::kSidePause);
}

void DrawBlock(co::Painter &p, const Shown &s)
{
    const Layout &l = g_space.layout;
    const Look &look = g_game->look;
    if (l.labelled) {
        p.Text(g_space.label.c_str(), l.labelX, l.labelY, co::Font::SideLabel);
    }
    const auto state = [&s](Part part) {
        return s.pressed == part ? co::ArrowState::Pressed
                                 : s.hover == part ? co::ArrowState::Hover : co::ArrowState::Normal;
    };
    p.ArrowButton(l.slower.x, l.slower.y, co::Arrow::Left, state(Part::Slower));
    p.ArrowButton(l.faster.x, l.faster.y, co::Arrow::Right, state(Part::Faster));
    char value[16];
    std::snprintf(value, sizeof(value), "%d%%", s.speed);
    p.Text(value, l.valueX + (l.valueW - p.TextWidth(value, co::Font::SideValue)) / 2, l.valueY, co::Font::SideValue);
    p.ButtonBar(l.pause.x, l.pause.y, l.pause.w, s.hover == Part::Pause ? 1 : 0);
    const std::string word =
        co::fit::Text(p, PauseWord(s.paused), l.pause.w - co::fit::kButtonPad, co::Font::SideButton);
    p.Text(word.c_str(), l.pause.x + (l.pause.w - p.TextWidth(word.c_str(), co::Font::SideButton)) / 2,
           l.pause.y + look.buttonTextDown, co::Font::SideButton);
}

// ---- the rows under the block ----

unsigned long long Clock()
{
    return g_clock ? g_clock() : GetTickCount64();
}

bool RowsOn()
{
    return core::diag::Enabled(*g_game->rowsFeature);
}

// The numbers of the unemployed change every day: after the first few, only changes of the other rows are logged.
void LogRows(bool onlyUnemployed)
{
    int &logged = onlyUnemployed ? g_unemployedLogged : g_rowsLogged;
    if (logged >= (onlyUnemployed ? kUnemployedLogLimit : kRowsLogLimit)) {
        return;
    }
    ++logged;
    std::string line;
    const auto add = [&line](const side_rows::Row &r) {
        if (!r.name.empty()) {
            line += (line.empty() ? "" : "; ") +
                    (!r.english.empty() ? r.english : r.name + (r.value.empty() ? "" : "=" + r.value));
        }
    };
    add(g_rows.data.unemployed);
    add(g_rows.data.army);
    for (const side_rows::Block &b : g_rows.data.blocks) {
        line += "; [" + (b.englishTitle.empty() ? b.title : b.englishTitle) + "]";
        for (const side_rows::Row &r : b.rows) {
            add(r);
        }
    }
    core_log("%s: side extras: rows: %s%s", g_game->log, line.c_str(),
             !onlyUnemployed && g_rowsLogged == kRowsLogLimit ? " (later changes are not logged)" : "");
}

bool RowsDue(unsigned long long now)
{
    return !g_rows.read || now - g_rows.readAt >= kRowsEvery;
}

// Reads them when they are older than kRowsEvery. True: they changed.
bool ReadRows()
{
    const unsigned long long now = Clock();
    const int texts = core::lang::g_changes.load(std::memory_order_acquire);
    if (texts != g_rows.texts) { // another language: the same rows have other words
        g_rows.texts = texts;
        g_rows.read = false;
        g_rows.laidOut = false;
    }
    if (!RowsDue(now)) {
        return false;
    }
    side_rows::Data data;
    g_game->rows(&data);
    const bool changed = !g_rows.read || !(data == g_rows.data);
    g_rows.read = true;
    g_rows.readAt = now;
    if (changed) {
        const bool others = !g_rows.laidOut || !(data.army == g_rows.data.army) || !(data.blocks == g_rows.data.blocks);
        g_rows.data = std::move(data);
        g_rows.laidOut = false;
        LogRows(!others);
    }
    return changed;
}

void CopyRows(const Canvas &c, bool keep, int h)
{
    const Box &a = g_rows.area;
    for (int y = 0; y < h; ++y) {
        unsigned short *screen = c.px + static_cast<size_t>(a.y + y) * c.pitch + a.x;
        unsigned short *kept = &g_rows.under[static_cast<size_t>(y) * a.w];
        std::memcpy(keep ? kept : screen, keep ? screen : kept, a.w * sizeof(unsigned short));
    }
}

co::Font LettersFont(side_rows::Letters l)
{
    switch (l) {
    case side_rows::Letters::Value: return co::Font::SideRowValue;
    case side_rows::Letters::Warning: return co::Font::SideRowWarning;
    case side_rows::Letters::Title: return co::Font::SideLabel;
    default: return co::Font::SideRowName;
    }
}

void LayOutRows(co::Painter &p)
{
    if (g_rows.laidOut && g_rows.laidW == g_rows.w && g_rows.laidRoom == g_rows.room) {
        return; // some screens have the space drawn on every frame
    }
    g_rows.laidOut = true;
    g_rows.laidW = g_rows.w;
    g_rows.laidRoom = g_rows.room;
    g_rows.layout = side_rows::Choose(g_rows.data, g_game->rowsLook, g_rows.w, g_rows.room,
                                      [&p](const std::string &t, side_rows::Letters l) {
                                          return p.TextWidth(t.c_str(), LettersFont(l));
                                      });
}

void DrawRows(co::Painter &p)
{
    using side_rows::Kind;
    using side_rows::Letters;
    const side_rows::Look &look = g_game->rowsLook;
    int y = g_rows.top;
    g_rows.drawnH = g_rows.layout.items.empty() ? 0 : std::min(g_rows.area.h, y + g_rows.layout.height + kMargin - g_rows.area.y);
    for (const side_rows::Item &i : g_rows.layout.items) {
        if (i.kind == Kind::Row) {
            const co::Font name = LettersFont(i.row.warnName ? Letters::Warning : Letters::Name);
            const co::Font value = LettersFont(i.row.warnValue ? Letters::Warning : Letters::Value);
            p.Text(i.row.name.c_str(), g_rows.x, y + look.textDown, name);
            if (!i.row.value.empty()) {
                p.Text(i.row.value.c_str(), g_rows.x + g_rows.w - p.TextWidth(i.row.value.c_str(), value),
                       y + (i.lines - 1) * g_rows.layout.pitch + look.textDown, value);
            }
        }
        else if (i.kind == Kind::Title) {
            p.Text(i.row.name.c_str(), g_rows.x, y + look.textDown, LettersFont(Letters::Title));
        }
        else if (i.kind == Kind::Line) {
            p.Line(g_rows.x, y + side_rows::kLineAround + look.lineDown, g_rows.w);
        }
        y += i.h;
    }
}

struct RowsCall {
    Box panel;
    core::diag::Restore keep;
};

// The space has just been drawn, and the block on it: the rows under it.
void RowsDrawnNow(void *arg)
{
    RowsCall &call = *static_cast<RowsCall *>(arg);
    Canvas c;
    const Layout &l = g_space.layout;
    if (!g_game->canvas(&c) || !l.shown || !l.labelled) { // the arrows alone: no room under them
        return;
    }
    const int under = l.area.y + l.area.h; // kMargin below the block
    const int end = call.panel.y + call.panel.h - g_game->rowsLook.bottom;
    g_rows.area = Box{l.area.x, under, l.area.w, std::min(end + kMargin, call.panel.y + call.panel.h) - under};
    g_rows.x = l.area.x + kMargin;
    g_rows.w = l.area.w - 2 * kMargin;
    g_rows.top = under - kMargin;
    g_rows.room = end - g_rows.top;
    if (!Inside(g_rows.area, c)) {
        return;
    }
    ReadRows();
    g_rows.under.resize(static_cast<size_t>(g_rows.area.w) * g_rows.area.h);
    CopyRows(c, true, g_rows.area.h);
    co::Painter &p = g_game->begin(call.keep);
    LayOutRows(p);
    DrawRows(p);
    call.keep.Undo();
    g_rows.placed = true;
}

// The city's screen: the rows drawn again where something in them changed.
void RowsFrameNow(void *arg)
{
    RowsCall &call = *static_cast<RowsCall *>(arg);
    Canvas c;
    if (!g_game->canvas(&c) || !SameScreen(c) || !ReadRows()) {
        return;
    }
    CopyRows(c, false, g_rows.drawnH);
    co::Painter &p = g_game->begin(call.keep);
    LayOutRows(p);
    DrawRows(p);
    call.keep.Undo();
}

// After a fault in the rows: they are off; the game draws its space again, with the panel and the block.
void RowsFailed()
{
    g_rows.placed = false;
    g_game->redraw();
    core_log("%s: side extras: no rows of information after an error; the speed and the pause button stay", g_game->log);
}

struct DrawnCall {
    Box panel;
    bool controls;
    core::diag::Restore keep;
};

// The space has just been drawn: the panel, then the block laid out for this screen, what is under it kept.
void DrawnNow(void *arg)
{
    DrawnCall &call = *static_cast<DrawnCall *>(arg);
    const Game &g = *g_game;
    const Box &panel = call.panel;
    Canvas c;
    if (!g.canvas(&c)) {
        return;
    }
    g_space.known = true;
    g_space.w = c.w;
    g_space.h = c.h;
    g_space.pitch = c.pitch;
    if (panel.h < LowestPanel(g.look) || !Inside(panel, c)) {
        return;
    }
    co::Painter &p = g.begin(call.keep);
    if (g.frame) {
        g.frame(panel);
    }
    if (call.controls) {
        const int room = panel.w - g.look.pads.left - g.look.pads.right;
        g_space.label = co::fit::Text(p, g.speedLabel(), room, co::Font::SideLabel);
        int wordW = std::max(p.TextWidth(PauseWord(0), co::Font::SideButton),
                             p.TextWidth(PauseWord(1), co::Font::SideButton));
        if (co::fit::On()) { // a button as wide as the panel lets it, not none (the word is cut then)
            wordW = std::min(wordW, room / kTile * kTile - kWordMargin);
        }
        g_space.layout = LayOut(panel, g.look, p.TextWidth(g_space.label.c_str(), co::Font::SideLabel),
                                p.TextWidth("100%", co::Font::SideValue), wordW);
        g_space.layout.shown = g_space.layout.shown && Inside(g_space.layout.area, c);
    }
    if (g_space.layout.shown) {
        const Box &a = g_space.layout.area;
        g_space.under.resize(static_cast<size_t>(a.w) * a.h);
        Copy(c, true);
        g_space.shown = Now();
        if (g_space.shown.valid) {
            DrawBlock(p, g_space.shown);
        }
    }
    call.keep.Undo();
}

struct FrameCall {
    core::diag::Restore keep;
};

// The city's screen: the block drawn again where something in it changed.
void FrameNow(void *arg)
{
    FrameCall &call = *static_cast<FrameCall *>(arg);
    const Game &g = *g_game;
    Canvas c;
    if (!g.canvas(&c)) {
        g_space.known = false;
        return;
    }
    if (!SameScreen(c)) {
        g_space.known = false;
        if (g_asks < kAskLimit) { // one redraw brings the space; a few without it: it is not seen being drawn
            ++g_asks;
            g.redraw();
            if (g_asks == kAskLimit) {
                core_log("%s: side extras: the space below the side panel is not seen being drawn", g.log);
            }
        }
        return;
    }
    if (!g_space.layout.shown) {
        return;
    }
    const Shown now = Now();
    if (now == g_space.shown) {
        return;
    }
    g_space.shown = now;
    Copy(c, false);
    if (now.valid) {
        co::Painter &p = g.begin(call.keep);
        DrawBlock(p, now);
        call.keep.Undo();
    }
}

// Another screen: what the block shows is out of date (the P key in front of the troops, a lit button when a window
// opened): the game's background is asked for, which draws it again.
void LoopNow(void *)
{
    const Shown now = Now();
    if (now == g_space.shown) {
        g_askedFor = now;
    }
    else if (!(now == g_askedFor)) {
        g_askedFor = now;
        if (++g_changesAsked <= 20) {
            core_log("%s: side extras: changed on another screen (speed %d, paused %d): its background asked for, %d",
                     g_game->log, now.speed, now.paused, g_changesAsked);
        }
        g_game->redraw();
    }
}

struct InputCall {
    bool acted;
};

void InputNow(void *arg)
{
    const Game &g = *g_game;
    const Mouse m = g.mouse();
    const Part at = g_space.layout.At(m.x, m.y);
    if (m.pressed) {
        g_pressed = at;
    }
    if (!m.released) {
        return;
    }
    const Part was = g_pressed;
    g_pressed = Part::None;
    if (was == Part::None || was != at) {
        return;
    }
    static_cast<InputCall *>(arg)->acted = true;
    if (at == Part::Pause) {
        g.togglePause();
        return;
    }
    const int speed = g.speed();
    const int to = std::clamp(speed + (at == Part::Faster ? 10 : -10), 10, 100);
    if (to != speed) {
        g.setSpeed(to);
    }
}

// After a fault: the feature is off; the game draws its space again, without us.
void Failed()
{
    g_space.known = false;
    g_pressed = Part::None;
    g_game->redraw();
    core_log("%s: side extras: off after an error; the space below the side panel as with the setting off", g_game->log);
}

} // namespace

Part Layout::At(int x, int y) const
{
    if (!shown) {
        return Part::None;
    }
    return slower.Has(x, y) ? Part::Slower
           : faster.Has(x, y) ? Part::Faster
           : pause.Has(x, y)  ? Part::Pause
                              : Part::None;
}

Layout LayOut(const Box &panel, const Look &look, int labelW, int valueW, int wordW)
{
    Layout l;
    const Pads &pads = look.pads;
    const int x = panel.x + pads.left, w = panel.w - pads.left - pads.right;
    l.valueW = std::max(look.valueMin, valueW + 4); // 2 px on each side of the widest number
    const int arrowsW = 2 * kArrowSize + l.valueW;
    const int buttonW = std::max(look.buttonMin, (wordW + kWordMargin + kTile - 1) / kTile * kTile);
    if (arrowsW > w || buttonW > w || labelW < 0) {
        return l;
    }
    const bool beside = arrowsW + 2 + buttonW <= w;
    const bool onLabel = !beside && labelW + 6 + buttonW <= w;
    const int rows = kArrowSize + (beside ? 0 : kButtonH + 2); // the arrows' row, the button under it
    const int labelledRows = onLabel ? kButtonH + 2 + kArrowSize : look.labelStep + rows;
    l.labelled = labelW > 0 && labelW <= w && pads.top + labelledRows + pads.bottom <= panel.h;
    if (!l.labelled && pads.lowTop + rows + pads.lowBottom > panel.h) {
        return l;
    }
    l.shown = true;
    const int top = panel.y + (l.labelled ? pads.top : pads.lowTop);
    int y = top;
    const bool buttonAbove = l.labelled && onLabel;
    if (l.labelled) {
        l.labelX = x;
        l.labelY = y + (onLabel ? look.buttonTextDown : look.labelDown);
        y += onLabel ? kButtonH + 2 : look.labelStep;
    }
    l.slower = Box{x, y, kArrowSize, kArrowSize};
    l.valueX = x + kArrowSize;
    l.valueY = y + look.valueDown;
    l.faster = Box{l.valueX + l.valueW, y, kArrowSize, kArrowSize};
    // Beside the arrows the button is one row higher than they are: it starts one row above them.
    l.pause = beside        ? Box{x + w - buttonW, y - 1, buttonW, kButtonH}
              : buttonAbove ? Box{x + w - buttonW, top, buttonW, kButtonH}
                            : Box{x, y + kArrowSize + 2, buttonW, kButtonH};
    const int bottom = l.labelled ? top + labelledRows : top + rows;
    l.area = Box{x - kMargin, top - kMargin, w + 2 * kMargin, bottom - top + 2 * kMargin};
    return l;
}

void RegisterSettings()
{
    using core::settings::Effect;
    using core::settings::Item;
    using core::settings::Type;
    const int i = core::settings::Register(Item{
        "ui", "side_extras", "Extra controls and info below side panel",
        "on (default): adds game speed controls and info below the side panel, including unemployment, invasions, the status "
        "of heroes or gods, and more. off: the regular side panel fills the space. Needs a game drawn taller than about 820 "
        "pixels; the taller, the more is shown.",
        Type::Bool, "on", Effect::Live, true, true, 0, 0, 0, nullptr, nullptr, nullptr, 0});
    core::settings::OnChange(i, [](int, const char *v, bool initial) {
        const bool before = On();
        g_setting = std::strcmp(v, "off") != 0;
        if (!initial && g_attached && On() != before) {
            g_space.known = false;
            g_asks = 0;
            g_pressed = Part::None;
            g_game->redraw(); // the space drawn again: with the block, or without it
            LogState();
        }
        return true;
    });
}

void Attach(const Game &game, bool installed, const char *why)
{
    g_game = &game;
    g_automatic = core::diag::autorun::Requested();
    g_asked = false;
    if (g_automatic) {
        wchar_t v[32];
        const DWORD n = GetEnvironmentVariableW(kRunVariable, v, 32);
        if (n > 0 && n < 32) {
            std::size_t len = std::wcslen(v);
            while (len > 0 && v[len - 1] == L' ') {
                v[--len] = 0; // a test runner may pad its variables with spaces
            }
            g_asked = std::wcscmp(v, L"on") == 0;
        }
    }
    g_attached = installed;
    if (!installed) {
        core_log("%s: side extras: off (not installed: %s)", game.log, why ? why : "unknown");
        return;
    }
    g_phase = core::diag::perf::Register("side panel extras (ours)", core::diag::perf::Thread::Game);
    g_phaseRows = core::diag::perf::Register("side panel rows (ours)", core::diag::perf::Thread::Game);
    LogState();
}

bool On()
{
    return g_attached && g_setting && (!g_automatic || g_asked) && core::diag::Enabled(*g_game->feature);
}

void SpaceDrawn(const Box &panel, bool controls)
{
    g_space.known = false;
    g_space.layout = Layout{};
    g_space.shown = Shown{};
    g_rows.placed = false;
    g_asks = 0;
    if (!On()) {
        return;
    }
    DrawnCall c{panel, controls && g_game->shown(), {}};
    {
        core::diag::perf::Scope scope(g_phase);
        if (!core::diag::Guarded(*g_game->feature, &DrawnNow, &c, &c.keep)) {
            Failed();
            return;
        }
    }
    if (g_space.layout.shown && RowsOn()) {
        core::diag::perf::Scope scope(g_phaseRows);
        RowsCall r{panel, {}};
        if (!core::diag::Guarded(*g_game->rowsFeature, &RowsDrawnNow, &r, &r.keep)) {
            RowsFailed();
        }
    }
}

void EveryDraw()
{
    if (!On() || !g_game->shown() || !g_game->city()) {
        g_pressed = Part::None;
        return;
    }
    {
        core::diag::perf::Scope scope(g_phase);
        FrameCall c;
        if (!core::diag::Guarded(*g_game->feature, &FrameNow, &c, &c.keep)) {
            Failed();
            return;
        }
    }
    if (g_space.known && g_rows.placed && RowsOn() && RowsDue(Clock())) {
        core::diag::perf::Scope scope(g_phaseRows);
        RowsCall r{{}, {}};
        if (!core::diag::Guarded(*g_game->rowsFeature, &RowsFrameNow, &r, &r.keep)) {
            RowsFailed();
        }
    }
}

void EveryLoop()
{
    if (!On() || !g_space.known || !g_space.layout.shown || !g_game->shown() || g_game->city()) {
        return;
    }
    if (!core::diag::Guarded(*g_game->feature, &LoopNow, nullptr)) {
        Failed();
    }
}

void SetClockForTest(unsigned long long (*clock)())
{
    g_clock = clock;
}

bool PauseForRun()
{
    if (!g_attached || !g_game->shown()) {
        return false;
    }
    g_game->togglePause();
    return true;
}

bool Input()
{
    if (!On() || !g_game->shown() || !g_game->city() || !g_space.known || !g_space.layout.shown || !g_space.shown.valid) {
        return false;
    }
    InputCall c{false};
    if (!core::diag::Guarded(*g_game->feature, &InputNow, &c)) {
        Failed();
        return false;
    }
    return c.acted;
}

} // namespace core::ui::side_extras
