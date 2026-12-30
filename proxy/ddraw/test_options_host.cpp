// Offline test of core/options/options_host: the options window in a game on a fake game layer (no DLL, no game):
// opening, drawing where the game allows it, the Hotkeys window over the options window (the options window's rows
// keep their settings), Apply after it, the options key and a right click closing it, Options from the pause menu
// and back, the picture under the window put back when it closes (only into the same picture), and an error while
// drawing (the window and the pause menu close, the window stays unavailable).
#include "core/diag/guard.h"
#include "core/display/virtual_display.h"
#include "core/input/keys.h"
#include "core/options/options_host.h"
#include "core/options/pause_menu.h"
#include "core/options/setting_rows.h"
#include "core/settings/settings.h"
#include "core/ui/notice.h"
#include "core/ui/settings_view.h"
#include "draw_record.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>

namespace co = core::options;
namespace oh = core::options::options_host;
namespace pm = core::options::pause_menu;

// ---------------------------------------------------------------------------------------------------------------
// What the host uses from the rest of the core, faked

const core::display::ModalInput *g_modal = nullptr;
int g_clears = 0, g_saves = 0, g_listed = -1;

namespace core::display {
void SetModalInput(const ModalInput *input) { g_modal = input; }
} // namespace core::display
namespace core::input::keys {
bool IsOptionsKey(unsigned vk, unsigned mods) { return vk == VK_F6 && mods == 0; }
} // namespace core::input::keys
namespace core::settings {
void RequestSave() { ++g_saves; }
void RunPending() {}
void SaveWaiting() {}
int Find(const char *, const char *) { return -1; }
// The save window (core/options/save_host, linked with the host; never opened here).
int Register(const Item &) { return -1; }
void Value(int, char *out, size_t size) { std::snprintf(out, size, "newest"); }
void Request(int, const char *, bool) {}
} // namespace core::settings
namespace core::ui {
void SetOtherCapture(bool, unsigned) {}
void SetTypingCapture(bool) {}
void SetListedElsewhere(const int *, int count) { g_listed = count; }
} // namespace core::ui
namespace core::ui::notice {
void PostAnywhere(const core::lang::Str &, const core::lang::Str *) {}
} // namespace core::ui::notice
namespace core::options::setting_rows {
std::vector<int> g_none;
void Clear() { ++g_clears; }
void SetDry(bool) {}
bool Dry() { return false; }
const std::vector<int> &Listed() { return g_none; }
} // namespace core::options::setting_rows

namespace {

int g_failures = 0;
void Check(bool ok, const char *what)
{
    std::printf("%-78s %s\n", what, ok ? "ok" : "FAILED");
    g_failures += ok ? 0 : 1;
}

// The game layer: a painter that counts what it draws (and faults when asked), its callbacks.
struct Op {
    std::string op, text;
    int x, y, w;
};
bool g_fault = false;
class FakePainter : public co::Painter {
public:
    std::vector<Op> ops;
    void Add(const char *op, int x, int y, int w, const char *t = "")
    {
        if (g_fault) {
            *static_cast<volatile int *>(nullptr) = 1; // an access violation, as a fault in the game's art would be
        }
        ops.push_back({op, t, x, y, w});
    }
    void Panel(int x, int y, int w, int) override { Add("panel", x, y, w); }
    void Inset(int x, int y, int w, int) override { Add("inset", x, y, w); }
    void ButtonBar(int x, int y, int w, int) override { Add("bar", x, y, w); }
    void Frame(int x, int y, int w, int) override { Add("frame", x, y, w); }
    void Strip(int x, int y, int w) override { Add("strip", x, y, w); }
    void Check(int x, int y, bool) override { Add("check", x, y, 16); }
    void ArrowButton(int x, int y, co::Arrow, co::ArrowState) override { Add("arrow", x, y, 24); }
    void Knob(int x, int y) override { Add("knob", x, y, 16); }
    void Thumb(int x, int y) override { Add("thumb", x, y, 26); }
    void Line(int x, int y, int w) override { Add("line", x, y, w); }
    void Text(const char *t, int x, int y, co::Font f) override
    {
        RecordDraw("text", t, x, y, 0, static_cast<int>(f));
        Add("text", x, y, TextWidth(t, f), t);
    }
    int TextWidth(const char *t, co::Font f) override
    {
        RecordDraw("width", t, 0, 0, 0, static_cast<int>(f));
        return 7 * static_cast<int>(std::strlen(t));
    }
    void TipBox(int x, int y, int w, int) override { Add("tip", x, y, w); }
    const Op *Find(const char *t) const
    {
        for (const Op &o : ops) {
            if (o.op == "text" && o.text == t) return &o;
        }
        return nullptr;
    }
};
FakePainter g_painter;
int g_redraws = 0, g_clicks = 0, g_begins = 0;
bool g_canDraw = true;

void Origin(int *x, int *y) { *x = *y = 0; }
void BeginDraw() { ++g_begins; }
void Redraw() { ++g_redraws; }
void Click() { ++g_clicks; }
bool CanDraw(unsigned long) { return g_canDraw; }
void Act(int item)
{
    if (item == 1) {
        oh::Open(0, 0); // Options: over the pause menu
    }
    else {
        pm::Close("item");
    }
}

// The settings in effect, set only through Apply.
int g_values[4] = {0, 0, 0, 0};
int Get(const void *ctx) { return g_values[reinterpret_cast<intptr_t>(ctx)]; }
void Set(const void *ctx, int v) { g_values[reinterpret_cast<intptr_t>(ctx)] = v; }
co::Row CheckRow(const char *label, int slot)
{
    co::Row r;
    r.kind = co::Kind::Check;
    r.label = label;
    r.value = {Get, Set, reinterpret_cast<const void *>(static_cast<intptr_t>(slot))};
    return r;
}
bool g_sameNames = false; // a language in which two categories have one name
bool g_auto = false;      // a slider at its automatic value
bool g_long = false;      // a first page with a category too long for the window, and a second page
std::vector<co::Page> Pages()
{
    if (g_long) {
        std::vector<co::Row> many;
        for (int i = 0; i < 30; ++i) {
            many.push_back(CheckRow(("Row " + std::to_string(i)).c_str(), 0));
        }
        return {{"General", {{"First", {CheckRow("Smooth scrolling", 0)}, "c.one"}, {"Long", many, "c.two"}}},
                {"Video", {{"", {CheckRow("Third", 0)}}}}};
    }
    if (g_auto) {
        co::Row r = CheckRow("Scale", 2);
        r.kind = co::Kind::Slider;
        r.min = 50;
        r.step = 1;
        r.hasAuto = true;
        return {{"General", {{"", {r}}}}};
    }
    if (g_sameNames) {
        return {{"General", {{"Same", {CheckRow("Smooth scrolling", 0)}, "c.one"}, {"Same", {CheckRow("Second", 0)}, "c.two"}}}};
    }
    return {{"General", {{"", {CheckRow("Smooth scrolling", 0)}}}}};
}
std::vector<co::Page> KeyPages() { return {{"Hotkeys", {{"", {CheckRow("A key row's stand-in", 1)}}}}}; }
bool Reserved(unsigned, unsigned) { return false; }

const pm::PauseGame kPause("test", g_painter, co::MenuLook(), &Origin, &BeginDraw, &Redraw, &Click, &CanDraw, &Act,
                           &oh::PauseOptionsKey);
// The game's picture: 8 x 4 pixels in rows of 20 bytes (a pitch wider than the picture), screen 0x3b.
constexpr int kW = 8, kH = 4, kPitch = 20;
unsigned char g_pixels[kPitch * kH];
oh::GameFrame g_frame{g_pixels, kPitch, kW, kH, 0x3b};
bool g_hasFrame = true;
bool Frame(oh::GameFrame *out)
{
    *out = g_frame;
    return g_hasFrame;
}
void Fill(unsigned char v)
{
    for (int y = 0; y < kH; ++y) {
        std::memset(g_pixels + y * kPitch, v, kW * 2);
    }
}
bool Filled(unsigned char v)
{
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW * 2; ++x) {
            if (g_pixels[y * kPitch + x] != v) return false;
        }
    }
    return true;
}

const char *const kEmergency[][2] = {{"video", "resolution"}};
const oh::OptionsGame kGame(kPause, core::lang::Str{"t.title", "Test options"}, &Pages, &KeyPages, &Reserved, kEmergency,
                            1, false, &Frame);

void Send(UINT m, WPARAM w = 0, int x = 0, int y = 0) { g_modal->message(m, w, 0, x, y); }
void ClickAt(int x, int y)
{
    Send(WM_LBUTTONDOWN, 0, x, y);
    Send(WM_LBUTTONUP, 0, x, y);
}
void Present()
{
    g_painter.ops.clear();
    oh::OnPresent(0x1234);
}

} // namespace

int main()
{
    core::diag::InstallExceptionLog();
    oh::Attach(kGame);
    Check(g_modal && oh::Available() && !oh::IsOpen() && g_listed == -1,
          "attach: the modal input registered; the debug panel keeps every setting (not hidden)");

    Check(oh::Open(0, 0) && oh::IsOpen() && oh::WindowOpen() && g_modal->active() && g_clears == 1,
          "open: the window, its rows built afresh");
    g_canDraw = false;
    Present();
    Check(g_painter.ops.empty(), "draw: nothing where the game does not allow it (canDraw false)");
    g_canDraw = true;
    Present();
    const Op *row = g_painter.Find("Smooth scrolling");
    Check(row && g_begins > 0 && g_redraws > 0, "draw: the window (after beginDraw), the screen drawn again next frame");

    // A change, the Hotkeys window over the window and back, then Apply: the row still has its setting.
    ClickAt(row->x + 5, row->y + 3);
    Check(g_clicks == 1 && g_values[0] == 0, "a click: the game's click sound, a draft only");
    const Op *hk = g_painter.Find("Hotkeys");
    Check(hk != nullptr, "the Hotkeys button (the game has a Hotkeys page)");
    ClickAt(hk->x + 5, hk->y + 3);
    Present();
    Check(g_painter.Find("A key row's stand-in") && g_clears == 1,
          "Hotkeys over the window: its page shown, the window's rows kept (not cleared)");
    Send(WM_KEYDOWN, VK_ESCAPE);
    Present();
    const Op *apply = g_painter.Find("Apply");
    Check(oh::WindowOpen() && g_painter.Find("Smooth scrolling") && apply, "Esc closes Hotkeys: the window again");
    ClickAt(apply->x + 5, apply->y + 3);
    Check(g_values[0] == 1, "Apply after Hotkeys: the change set through the row's setting");

    Send(WM_KEYDOWN, VK_F6);
    Check(!oh::IsOpen(), "the options key closes the window");
    oh::Open(0, 0);
    Send(WM_RBUTTONUP, 0, 100, 100);
    Check(!oh::IsOpen(), "a right click closes the window");

    // The buttons and a slider's automatic value: each its own text, in the language when the window opens.
    g_auto = true;
    core::lang::g_lookup.store([](const core::lang::Str &s) -> const char * {
        static const char *const kWords[][2] = {
            {"options.button.restore_defaults", "Standaard"}, {"options.button.cancel", "Annuleren"},
            {"options.button.ok", "Goed"}, {"options.button.apply", "Toepassen"}, {"options.button.hotkeys", "Sneltoetsen"},
            {"options.auto", "Vanzelf"}};
        for (const auto &w : kWords) {
            if (std::strcmp(s.key, w[0]) == 0) return w[1];
        }
        return s.english;
    });
    oh::Open(0, 0);
    core::lang::g_lookup.store(nullptr);
    Present();
    const char *const inOrder[] = {"Sneltoetsen", "Standaard", "Annuleren", "Goed", "Toepassen"};
    bool ordered = g_painter.Find("Vanzelf") && !g_painter.Find("Auto") && !g_painter.Find("OK");
    for (int k = 0; k < 5; ++k) {
        const Op *a = g_painter.Find(inOrder[k]), *b = k ? g_painter.Find(inOrder[k - 1]) : nullptr;
        ordered = ordered && a && (k == 0 || (b && b->x < a->x));
    }
    Check(ordered, "another language: the five buttons in their places and the automatic value");
    Send(WM_RBUTTONUP, 0, 100, 100);
    g_auto = false;

    // A category opened by its name's key: another one may be shown with the same name in some language.
    g_sameNames = true;
    oh::OpenCategory(0, core::lang::Str{"c.one", "One"});
    Present();
    Check(g_painter.Find("Smooth scrolling") && !g_painter.Find("Second"), "a category by its key: the first of one name");
    Send(WM_RBUTTONUP, 0, 100, 100);
    oh::OpenCategory(0, core::lang::Str{"c.two", "Two"});
    Present();
    Check(!g_painter.Find("Smooth scrolling") && g_painter.Find("Second"), "... and the second");
    Send(WM_RBUTTONUP, 0, 100, 100);
    g_sameNames = false;

    // Options from the pause menu: over it; closing the window shows the pause menu again.
    pm::Open("Pause", {"Continue", "Options", "Exit"});
    Check(pm::IsOpen() && oh::IsOpen() && !oh::WindowOpen(), "pause menu: open (the window not)");
    Send(WM_KEYDOWN, VK_F6);
    Check(oh::WindowOpen() && pm::IsOpen(), "pause menu: the options key opens the window over it");
    Send(WM_KEYDOWN, VK_ESCAPE);
    Check(!oh::WindowOpen() && pm::IsOpen(), "... Esc closes the window: the pause menu again");
    // Another language chosen in the window: the menu under it, and the one that a declined question brings back.
    pm::SetTexts("Pauze", {"Verder", "Opties", "Einde"});
    Present();
    Check(g_painter.Find("Pauze") && g_painter.Find("Opties") && !g_painter.Find("Continue"),
          "pause menu: open while the language changes: the new texts");
    pm::Close("test");
    pm::SetTexts("Pause", {"Go on", "Options", "Exit"});
    Check(!pm::IsOpen(), "pause menu: closed while the language changes: stays closed");
    pm::Reopen();
    Present();
    Check(g_painter.Find("Go on") && !g_painter.Find("Verder"), "pause menu: ... opened again: the new texts");
    pm::SetTexts("Other", {"One"});
    Present();
    Check(g_painter.Find("Go on") && !g_painter.Find("One"), "pause menu: the texts of another menu: not taken");

    // The one job of the check of a language: also over the pause menu, where languages are changed; not with a window open.
    {
        static bool s_due;
        static int s_ran;
        static size_t s_drawn;
        oh::WhenIdle([] { return s_due; }, [](co::Painter &p, const co::MenuLook &) {
            ++s_ran;
            s_due = false;
            s_drawn = g_painter.ops.size();
            oh::EachWindow([](void *painter, co::Window &w, std::vector<co::Page> pages, const std::string &) {
                w.SetPages(std::move(pages));
                w.Open(0, 0);
                (void)painter;
            }, &p);
        });
        const auto presented = [](bool due) {
            s_due = due;
            s_ran = 0;
            Present();
            return s_ran;
        };
        Check(pm::IsOpen() && presented(true) == 1 && s_drawn == 0 && g_painter.Find("Go on"),
              "a job for later: done with the pause menu open, before the menu is drawn; the menu stays");
        Check(presented(false) == 0, "... once");
        g_canDraw = false;
        Check(presented(true) == 0, "... not where nothing can be drawn");
        g_canDraw = true;
        Send(WM_KEYDOWN, VK_F6);
        Check(oh::WindowOpen() && presented(true) == 0 && g_painter.Find("Smooth scrolling"),
              "... not while the options window is open over the menu");
        Send(WM_KEYDOWN, VK_ESCAPE);
        Check(!oh::WindowOpen() && pm::IsOpen() && presented(true) == 1, "... but once it is closed, the menu still there");
        Send(WM_KEYDOWN, VK_F6);
        Present();
        Check(oh::WindowOpen() && g_painter.Find("Smooth scrolling"), "... after which the options window opens as before");
        Send(WM_KEYDOWN, VK_ESCAPE);
        pm::Close("test");
        Check(presented(true) == 1, "... and with neither open");
        oh::WhenIdle(nullptr, nullptr);
        pm::Reopen();
    }

    // The picture under the window: kept at its first drawing, put back when it closes (the game draws only its
    // dialog again on some screens), only into the same picture; the bytes beyond a row's pixels are not touched.
    pm::Close("test");
    std::memset(g_pixels, 0xEE, sizeof g_pixels);
    Fill(0x11);
    oh::Open(0, 0);
    Present();
    Fill(0x77); // the window drawn over the picture
    Send(WM_RBUTTONUP, 0, 100, 100);
    Check(!oh::IsOpen() && Filled(0x11) && g_pixels[kW * 2] == 0xEE,
          "closed: the picture under the window put back (the rows' pixels only)");
    oh::Open(0, 0);
    Fill(0x22);
    Send(WM_KEYDOWN, VK_F6); // closed before its first drawing: nothing kept, nothing put back
    Check(!oh::IsOpen() && Filled(0x22), "closed before it was drawn: the picture left as it is");
    oh::Open(0, 0);
    Present();
    Fill(0x77);
    g_frame.width = kW - 2; // the resolution changed while the window was open
    Send(WM_RBUTTONUP, 0, 100, 100);
    g_frame.width = kW;
    Check(!oh::IsOpen() && Filled(0x77),
          "a changed picture: not put back");
    oh::Open(0, 0);
    Present();
    Fill(0x77);
    g_frame.screen = 0x01;
    Send(WM_RBUTTONUP, 0, 100, 100);
    g_frame.screen = 0x3b;
    Check(Filled(0x77), "another screen: not put back");
    g_hasFrame = false;
    oh::Open(0, 0);
    Present();
    g_hasFrame = true;
    Send(WM_RBUTTONUP, 0, 100, 100);
    Check(!oh::IsOpen() && Filled(0x77),
          "no picture at the first drawing: nothing kept, nothing put back");

    // For an automatic run: every category, scrolled to its end, "keep this setting?", the Hotkeys, closed.
    {
        g_long = true;
        std::string seen;
        int steps = 0;
        bool rows[30] = {};
        do {
            Check(oh::NextForRun(), "an automatic run: the next part");
            Present();
            seen += g_painter.Find("Smooth scrolling") ? "1" : g_painter.Find("Third") ? "3" : "";
            seen += g_painter.Find("Keep this setting?") ? "K" : "";
            seen += g_painter.Find("A key row's stand-in") ? "H" : "";
            for (int i = 0; i < 30; ++i) {
                rows[i] = rows[i] || g_painter.Find(("Row " + std::to_string(i)).c_str());
            }
        } while (oh::IsOpen() && ++steps < 40);
        g_long = false;
        Check(seen == "133KH" && !oh::IsOpen(), "an automatic run: every part once, in order, then closed");
        Check(std::all_of(rows, rows + 30, [](bool b) { return b; }), "an automatic run: every row of a long category");
        Check(g_values[0] == 1, "an automatic run: no setting changed");
    }

    // An error while drawing: the window and the pause menu close, the window stays unavailable.
    oh::Open(0, 0);
    const int redraws = g_redraws;
    g_fault = true;
    Present();
    g_fault = false;
    Check(!oh::IsOpen() && !pm::IsOpen() && !oh::Available() && g_redraws > redraws,
          "an error while drawing: everything closed, the screen drawn again, the window unavailable");
    Check(!oh::Open(0, 0), "... Open refuses from then on (the game layer's menus fall back)");
    // The pause menu stays usable (its own guard); its Options does nothing but log.
    Check(pm::Open("Pause", {"Continue", "Options", "Exit"}) && pm::IsOpen() && g_modal->active(),
          "after the window's error: the pause menu still opens (its input through the same slot)");
    Send(WM_KEYDOWN, VK_F6);
    Check(pm::IsOpen() && !oh::WindowOpen(), "... its options key: no window, the pause menu stays");
    pm::Close("test");

    std::printf("RESULT: %s (%d failure(s))\n", g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
