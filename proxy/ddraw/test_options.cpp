// Offline test of core/options (the options window; no DLL, no game): drafts and OK / Cancel / Apply / Restore
// defaults, checkboxes, choices, sliders (arrows, held repeat, the track, dragging, "automatic", the limit now),
// rows shown only for another row's value, categories and tabs, scrolling (wheel, arrows, thumb), the tooltip after
// a pause, keys, and that everything drawn stays inside the window. Drawing goes to a fake painter that records it.
#include "core/options/fit.h"
#include "core/options/menu.h"
#include "core/options/window.h"
#include "core/ui/hotkey.h"
#include "draw_longer.h"
#include "draw_record.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace co = core::options;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-64s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) ++g_failures;
}

struct Op {
    std::string op, text;
    int x, y, w, h, extra;
    co::Font font;
};

class FakePainter : public co::Painter {
public:
    std::vector<Op> ops;
    void Add(const char *op, int x, int y, int w, int h, int extra = 0, const char *text = "",
             co::Font f = co::Font::Normal)
    {
        ops.push_back({op, text, x, y, w, h, extra, f});
    }
    void Panel(int x, int y, int w, int h) override { Add("panel", x, y, w, h); }
    void Inset(int x, int y, int w, int h) override { Add("inset", x, y, w, h); }
    void ButtonBar(int x, int y, int w, int style) override { Add("bar", x, y, w, 25, style); }
    void Frame(int x, int y, int w, int h) override { Add("frame", x, y, w, h); }
    void Strip(int x, int y, int w) override { Add("strip", x, y, w, 20); }
    void Check(int x, int y, bool on) override { Add("check", x, y, 16, 16, on); }
    void ArrowButton(int x, int y, co::Arrow a, co::ArrowState s) override
    {
        Add("arrow", x, y, 24, 24, static_cast<int>(a) * 10 + static_cast<int>(s));
    }
    void Knob(int x, int y) override { Add("knob", x, y, co::kKnobSize, co::kKnobSize); }
    void Thumb(int x, int y) override { Add("thumb", x, y, 26, 26); }
    void Line(int x, int y, int w) override { Add("line", x, y, w, 3); }
    void Text(const char *t, int x, int y, co::Font f) override
    {
        RecordDraw("text", t, x, y, 0, static_cast<int>(f));
        Add("text", x, y, TextWidth(t, f), 14, 0, t, f);
    }
    int TextWidth(const char *t, co::Font f) override
    {
        RecordDraw("width", t, 0, 0, 0, static_cast<int>(f));
        return 7 * static_cast<int>(std::strlen(t));
    }
    void TipBox(int x, int y, int w, int h) override { Add("tip", x, y, w, h); }

    const Op *FindText(const char *t) const
    {
        for (const Op &o : ops) {
            if (o.op == "text" && o.text == t) return &o;
        }
        return nullptr;
    }
    const Op *Find(const char *op, int n = 0) const
    {
        for (const Op &o : ops) {
            if (o.op == op && n-- == 0) return &o;
        }
        return nullptr;
    }
    int Count(const char *op) const
    {
        int n = 0;
        for (const Op &o : ops) n += o.op == op;
        return n;
    }
};

// Values in effect, set only through Apply.
int g_values[16];
int g_sets = 0;
int Get(const void *ctx) { return g_values[reinterpret_cast<intptr_t>(ctx)]; }
void Set(const void *ctx, int v)
{
    g_values[reinterpret_cast<intptr_t>(ctx)] = v;
    ++g_sets;
}
co::Value V(int slot) { return {Get, Set, reinterpret_cast<const void *>(static_cast<intptr_t>(slot))}; }
int g_maxNow = 400;
int MaxNow() { return g_maxNow; }

co::Row CheckRow(const char *label, int slot, int def, const char *help = "")
{
    co::Row r;
    r.kind = co::Kind::Check;
    r.label = label;
    r.help = help;
    r.value = V(slot);
    r.defaultValue = def;
    return r;
}

co::Row SliderRow(const char *label, int slot, int def, int min, int max, int step)
{
    co::Row r;
    r.kind = co::Kind::Slider;
    r.label = label;
    r.value = V(slot);
    r.defaultValue = def;
    r.min = min;
    r.max = max;
    r.step = step;
    r.unit = "%";
    r.help = "How fast it goes.";
    return r;
}

co::Row Header(const char *t)
{
    co::Row r;
    r.kind = co::Kind::Header;
    r.label = t;
    return r;
}

std::vector<co::Page> Pages()
{
    // General: two categories. Display: a long category (scrolls). Sound: no category list.
    co::Category speed{"Speed", {SliderRow("Game speed", 0, 80, 10, 200, 10), Header("Scrolling"),
                                 CheckRow("Smooth scrolling", 1, 1, "Moves the map smoothly.")}};
    co::Row choice;
    choice.kind = co::Kind::Choice;
    choice.id = "res";
    choice.label = "Resolution";
    choice.value = V(2);
    choice.choices = {"Scaled", "1024 x 768", "1920 x 1080"};
    choice.help = "Pick a size.";
    choice.choiceHelp = {"Help for scaled.", "Help for 1024.", ""};
    choice.restart = true;
    co::Row scale = SliderRow("Display scale", 3, 100, 50, 400, 1);
    scale.hasAuto = true;
    scale.maxNow = MaxNow;
    scale.shownIfId = "res";
    scale.shownIfValue = 0;
    co::Category general{"General", {CheckRow("Autosave", 4, 1)}};
    co::Category screen{"Screen", {choice, scale}};
    co::Category many{"Many", {}};
    for (int k = 0; k < 14; ++k) many.rows.push_back(CheckRow("Row", 5, 0));
    co::Row cs;
    cs.kind = co::Kind::CheckSlider;
    cs.label = "Music";
    cs.value = V(6);
    cs.toggle = V(7);
    cs.min = 0;
    cs.max = 100;
    cs.step = 5;
    cs.defaultValue = 80;
    cs.defaultToggle = 1;
    return {{"General", {general, speed}}, {"Display", {screen, many}}, {"Sound", {{"", {cs}}}}};
}

bool AllInside(const FakePainter &p)
{
    for (const Op &o : p.ops) {
        if (o.x < 0 || o.y < 0 || o.x + o.w > co::kWidth || o.y + o.h > co::kHeight) {
            std::printf("  outside: %s %s at %d,%d %dx%d\n", o.op.c_str(), o.text.c_str(), o.x, o.y, o.w, o.h);
            return false;
        }
    }
    return true;
}

FakePainter Draw(co::Window &w)
{
    FakePainter p;
    w.Draw(p);
    return p;
}

void Click(co::Window &w, int x, int y, unsigned now = 0)
{
    w.MouseDown(x, y, now);
    w.MouseUp(x, y);
}

int Cx(const Op *o) { return o->x + o->w / 2; }
int Cy(const Op *o) { return o->y + o->h / 2; }

// The text cut to a width: only when it is wider, no more than needed, between two letters.
void Cutting()
{
    const auto wide = [](const std::string &s) { return static_cast<int>(s.size()); };
    Check(co::fit::Cut("abcdef", 6, wide) == "abcdef" && co::fit::Cut("abcdef", 5, wide) == "ab...",
          "cut: only a text wider than its room, with as many letters as fit");
    Check(co::fit::Cut("ab cdef", 6, wide) == "ab...", "cut: no space before the dots");
    const std::string e = "\xc3\xa9";
    Check(co::fit::Cut("a" + e + e + e, 6, wide) == "a" + e + "..." && co::fit::Cut("a" + e + e + e, 5, wide) == "a...",
          "cut: between two letters");
    Check(co::fit::Cut("a" + e + e + e, 5, wide, true) == "a..." &&
              co::fit::Cut("\xe5\xa4\xa9\xe5\xa3\x87" "abc", 8, wide, true) == "\xe5\xa4\xa9...",
          "cut: a file's name the same way, always with three dots");
    std::vector<int> w = {160, 0, 96, 176};
    co::fit::Row(w, 400);
    Check(w[0] == 144 && w[1] == 0 && w[2] == 96 && w[3] == 160, "a row of buttons: the widest made narrower first");
    w = {160, 96};
    co::fit::Row(w, 256);
    Check(w[0] == 160 && w[1] == 96, "... one that fits stays");
    w = {48, 48};
    co::fit::Row(w, 10);
    Check(w[0] == 48, "... never narrower than three tiles");
}

std::vector<longer::Drawn> TextsOf(const FakePainter &p)
{
    std::vector<longer::Drawn> out;
    for (const Op &o : p.ops) {
        if (o.op == "text") out.push_back({o.text, o.x, o.y, o.w});
    }
    return out;
}
std::vector<longer::Bar> BarsOf(const FakePainter &p)
{
    std::vector<longer::Bar> out;
    for (const Op &o : p.ops) {
        if (o.op == "bar" || o.op == "strip") out.push_back({o.x, o.y, o.w, o.h});
    }
    return out;
}

std::string Note() { return longer::Longer("Windows could not open the page. Its address, to copy it by hand:", 60); }

// Every page with texts longer than the English: all in their places, and the wider buttons are where they are drawn.
void LongerTexts()
{
    const longer::Language language;
    for (const int more : {0, 30, 100, 300}) {
        const auto L = [more](const char *t) { return longer::Longer(t, more); };
        const std::string name = "longer by " + std::to_string(more) + "%";
        co::Texts t;
        for (std::string *s : {&t.pressKey, &t.notChanged, &t.notUsable, &t.inUse, &t.reserved, &t.clearHint, &t.keyTip,
                               &t.keepTitle, &t.keepCountdown, &t.keep, &t.revert, &t.defaults, &t.cancel, &t.ok, &t.apply,
                               &t.hotkeys, &t.automatic}) {
            *s = longer::Longer(*s, more);
        }
        std::vector<co::Page> pages = Pages();
        co::Row button;
        button.kind = co::Kind::Button;
        button.label = "Yongle 0.3.0";
        button.button = "Check for updates";
        button.note = &Note;
        pages[0].categories[0].rows.push_back(button);
        pages[0].categories[0].rows[0].restart = true;
        for (co::Page &page : pages) {
            page.name = longer::Longer(page.name, more);
            for (co::Category &c : page.categories) {
                c.name = c.name.empty() ? "" : longer::Longer(c.name, more);
                for (co::Row &r : c.rows) {
                    r.label = longer::Longer(r.label + " and more", more);
                    r.button = longer::Longer(r.button, more);
                    for (std::string &v : r.choices) v = longer::Longer(v, more);
                }
            }
        }
        g_values[2] = 0; // Scaled: the display scale shown
        g_values[3] = 49; // ... automatic
        co::Look look;
        look.title = L("Pericles options");
        co::Window v;
        v.SetLook(look);
        v.SetTexts(t);
        v.SetPages(pages);
        bool inPlace = true;
        for (int page = 0; page < static_cast<int>(pages.size()); ++page) {
            for (int c = 0; c < static_cast<int>(pages[page].categories.size()); ++c) {
                v.Open(page, c);
                const FakePainter q = Draw(v);
                inPlace = longer::InPlace(TextsOf(q), BarsOf(q), 0, co::kWidth, name.c_str()) && AllInside(q) && inPlace;
            }
        }
        Check(inPlace, (name + ": every text of the options window in its place").c_str());
        v.Open(0, 0);
        FakePainter q = Draw(v);
        std::vector<Op> bottom;
        for (const Op &o : q.ops) {
            if (o.op == "bar" && o.y == co::Window::kButtonY) bottom.push_back(o);
        }
        int total = 0;
        for (const Op &o : bottom) total += o.w;
        Check(bottom.size() == 5 && (more == 0 ? total == 544 && bottom[0].w == 160 : total > 544 && total <= 608 - 4 * 8),
              (name + ": the five buttons, as wide as their texts need").c_str());
        v.MouseDown(bottom[4].x + bottom[4].w - 2, bottom[4].y + 5, 0);
        const bool hotkeys = v.MouseUp(bottom[4].x + bottom[4].w - 2, bottom[4].y + 5) == co::Action::OpenHotkeys;
        v.MouseDown(bottom[1].x + 2, bottom[1].y + 5, 0);
        const bool cancel = v.MouseUp(bottom[1].x + 2, bottom[1].y + 5) == co::Action::Close;
        Check(hotkeys && cancel, (name + ": a click at a button's edge as drawn").c_str());
        v.Open(0, 0);
        v.AskForRun(1000);
        v.Tick(1000);
        q = Draw(v);
        size_t box = q.ops.size();
        while (box > 0 && q.ops[box - 1].op != "panel") --box;
        FakePainter only;
        only.ops.assign(q.ops.begin() + static_cast<long>(box), q.ops.end());
        Check(only.Count("bar") == 2 && longer::InPlace(TextsOf(only), BarsOf(only), 120, 520, name.c_str()),
              (name + ": \"keep this setting?\" in its box").c_str());

        // The Hotkeys window.
        co::Row cols, key;
        cols.kind = co::Kind::Columns;
        cols.label = L("Action");
        cols.rightLabel = L("Hotkey, the first one");
        cols.rightLabel2 = L("Alternative, the second");
        key.kind = co::Kind::Key;
        key.label = L("Save full city screenshot");
        key.value = V(8);
        key.toggle = V(9);
        g_values[8] = co::KeyCode('J', core::ui::kModCtrl | core::ui::kModAlt | core::ui::kModShift);
        g_values[9] = 0;
        look.hotkeysButton = look.applyButton = false;
        look.plainHeaders = look.columnsAbove = true;
        co::Window kw;
        kw.SetLook(look);
        kw.SetTexts(t);
        kw.SetPages({{"Hotkeys", {{"", {cols, Header(L("The screenshots and the other hotkeys of the city").c_str()), key}}}}});
        kw.Open(0, 0);
        q = Draw(kw);
        const Op *strip = q.Find("strip", 1);
        kw.MouseDown(Cx(strip), Cy(strip), 0); // waits for a key
        kw.MouseUp(Cx(strip), Cy(strip));
        q = Draw(kw);
        Check(kw.WaitingForKey() && longer::InPlace(TextsOf(q), BarsOf(q), 0, co::kWidth, name.c_str()) && AllInside(q),
              (name + ": every text of the Hotkeys window in its place").c_str());
        kw.SetReservedKey([](unsigned, unsigned) { return true; });
        kw.Key('A');
        q = Draw(kw);
        Check(longer::InPlace(TextsOf(q), BarsOf(q), 0, co::kWidth, name.c_str()) && AllInside(q),
              (name + ": ... and why a key cannot be used").c_str());

        co::Menu m;
        m.Set(L("The game is paused now"), {L("Continue"), L("Exit to the main menu of the game"), L("Options")});
        q = FakePainter();
        m.Draw(q);
        const Op *panel = q.Find("panel");
        Check(longer::InPlace(TextsOf(q), BarsOf(q), panel->x, panel->x + panel->w, name.c_str()),
              (name + ": every text of the pause menu in its place").c_str());
    }
}

} // namespace

// A window to read (Look::okOnly): its lines, one button, and that OK and Escape close it; a button's row without a line
// under it is as high as the others.
void Reading()
{
    std::vector<co::Page> pages(1);
    pages[0].categories.resize(1);
    std::vector<co::Row> &rows = pages[0].categories[0].rows;
    rows.push_back(Header("Dansk"));
    for (const char *t : {"The first line", "The second line"}) {
        co::Row r;
        r.kind = co::Kind::Text;
        r.label = t;
        rows.push_back(r);
    }
    co::Look look;
    look.title = "Credits";
    look.okOnly = look.plainHeaders = true;
    co::Window w;
    w.SetLook(look);
    w.SetPages(pages);
    w.Open(0, 0);
    FakePainter p = Draw(w);
    const Op *first = p.FindText("The first line"), *second = p.FindText("The second line"), *ok = p.FindText("OK");
    Check(p.FindText("Credits") && first && second && first->font == co::Font::Label && second->y - first->y == 20,
          "reading: the title and the lines");
    Check(first && first->x + co::Window::kTextLineW <= co::kWidth - 16 && AllInside(p), "reading: room for a whole line");
    Check(ok && p.Count("bar") == 1 && !p.FindText("Cancel") && !p.FindText("Apply") && !p.FindText("Hotkeys"),
          "reading: only the OK button");
    if (ok) {
        w.MouseDown(Cx(ok), Cy(ok), 0);
        Check(w.MouseUp(Cx(ok), Cy(ok)) == co::Action::Close, "reading: OK closes it");
        Check(w.Key(0x1b) == co::Action::Close, "reading: Escape closes it"); // VK_ESCAPE
    }
    for (int x = 4; x < co::kWidth; x += 8) { // where the other buttons are in the options window
        if (ok && (x < ok->x - 90 || x > ok->x + 90)) {
            w.MouseDown(x, co::Window::kButtonY + 5, 0);
            if (w.MouseUp(x, co::Window::kButtonY + 5) != co::Action::None) {
                Check(false, "reading: nothing else to press at the bottom");
            }
        }
    }

    co::Row button;
    button.kind = co::Kind::Button;
    button.label = "Pericles 1.0";
    button.button = "Look";
    rows = {button, CheckRow("After it", 1, 1)};
    look.okOnly = false;
    w.SetLook(look);
    w.SetPages(pages);
    w.Open(0, 0);
    p = Draw(w);
    const int alone = p.FindText("After it")->y - p.FindText("Pericles 1.0")->y;
    rows[0].note = [] { return std::string(); };
    w.SetPages(pages);
    w.Open(0, 0);
    p = Draw(w);
    Check(alone == p.FindText("After it")->y - p.FindText("Pericles 1.0")->y, "reading: ... no room for a note it does not have");
    rows[0].note = &Note;
    w.SetPages(pages);
    w.Open(0, 0);
    p = Draw(w);
    Check(alone < p.FindText("After it")->y - p.FindText("Pericles 1.0")->y && alone <= 34,
          "reading: a button's row is higher only with a line under it");
}

int main()
{
    Cutting();
    Reading();
    LongerTexts();
    std::memset(g_values, 0, sizeof(g_values));
    g_values[0] = 80;
    g_values[1] = 1;
    g_values[2] = 1; // Resolution: 1024 x 768 (Display scale hidden)
    g_values[3] = 120;
    g_values[4] = 1;
    g_values[6] = 80;
    g_values[7] = 1;

    co::Window w;
    w.SetPages(Pages());
    w.SetRestartTip("Restart first.");
    w.Open(0, 1); // General, Speed
    FakePainter p = Draw(w);
    Check(p.Find("panel") && p.Find("panel")->w == 640 && p.Find("panel")->h == 480, "the window frame 640 x 480");
    Check(p.FindText("Options") && p.FindText("Options")->font == co::Font::Title, "title (the core's default)");
    Check(p.FindText("General") && p.FindText("General")->font == co::Font::Gold, "selected tab in gold");
    Check(p.FindText("Display") && p.FindText("Display")->font == co::Font::Normal, "other tabs in white");
    Check(p.FindText("Speed") && p.FindText("Speed")->font == co::Font::Gold, "selected category in gold");
    Check(p.FindText("Apply") && p.FindText("Apply")->font == co::Font::Disabled, "Apply red while nothing changed");
    Check(p.FindText("80%") != nullptr, "slider number with unit");
    Check(p.FindText("80%")->font == co::Font::Accent && p.FindText("Smooth scrolling")->font == co::Font::Label &&
              p.FindText("Game speed")->font == co::Font::Label,
          "on the list: names in Label, a slider's number in Accent");
    Check(p.Count("line") == 2 && p.FindText("Scrolling")->font == co::Font::Accent, "section title between two lines");
    Check(p.Find("inset", 1) && p.Find("inset", 1)->x == co::Window::kListX, "content right of the category list");
    Check(AllInside(p), "everything inside the window (General)");

    // Checkbox: the label toggles too; Apply sets it, once.
    const Op *smooth = p.FindText("Smooth scrolling");
    Click(w, smooth->x + 5, smooth->y + 3);
    Check(w.Draft(0, 1, 2) == 0 && g_values[1] == 1, "label click changes the draft only");
    Check(w.Dirty(), "dirty after a change");
    p = Draw(w);
    Check(p.FindText("Apply")->font == co::Font::Normal, "Apply white when something changed");
    g_sets = 0;
    Click(w, Cx(p.FindText("Apply")), Cy(p.FindText("Apply")));
    Check(g_values[1] == 0 && g_sets == 1 && !w.Dirty(), "Apply sets the changed value once");

    // Slider arrows, held repeat, limits.
    p = Draw(w);
    const Op *less = nullptr, *more = nullptr;
    for (const Op &o : p.ops) {
        if (o.op == "arrow" && o.extra / 10 == static_cast<int>(co::Arrow::Left) && !less) less = &o;
        if (o.op == "arrow" && o.extra / 10 == static_cast<int>(co::Arrow::Right) && !more) more = &o;
    }
    int mx = Cx(more), my = Cy(more);
    w.MouseDown(mx, my, 1000);
    Check(w.Draft(0, 1, 0) == 90, "right arrow: + step");
    w.Tick(1300);
    Check(w.Draft(0, 1, 0) == 90, "no repeat before the delay");
    for (unsigned t = 1400; t <= 3000; t += 60) w.Tick(t);
    Check(w.Draft(0, 1, 0) == 200, "held arrow repeats up to the maximum");
    w.MouseUp(mx, my);
    Click(w, Cx(less), Cy(less));
    Check(w.Draft(0, 1, 0) == 190, "left arrow: - step");

    // Track: the left end and the right end; dragging.
    const Op *strip = nullptr;
    for (const Op &o : p.ops) {
        if (o.op == "strip") { strip = &o; break; }
    }
    Click(w, strip->x + 1, Cy(strip));
    Check(w.Draft(0, 1, 0) == 10, "track left end = minimum");
    w.MouseDown(strip->x + 1, Cy(strip), 0);
    w.MouseMove(strip->x + strip->w / 2, Cy(strip));
    int mid = w.Draft(0, 1, 0);
    w.MouseMove(strip->x + strip->w + 50, 0);
    w.MouseUp(strip->x + strip->w + 50, 0);
    Check(mid > 80 && mid < 130 && w.Draft(0, 1, 0) == 200, "drag: the middle, then past the end = maximum");
    w.Cancel();
    Check(w.Draft(0, 1, 0) == 80 && !w.Dirty(), "Cancel drops the drafts");

    // Tooltip: only after a pause on the label.
    p = Draw(w);
    // Positions are kept as numbers: p = Draw(w) below replaces p.ops, and pointers into it would dangle.
    const Op *game = p.FindText("Game speed");
    const int gameX = game->x, gameY = game->y;
    w.Tick(5000);
    w.MouseMove(gameX + 3, gameY + 3);
    w.Tick(5000);
    w.Tick(5000 + co::Window::kTipDelayMs / 2);
    Check(!w.TipShown(), "no tooltip before the pause");
    w.Tick(5000 + co::Window::kTipDelayMs);
    p = Draw(w);
    Check(w.TipShown() && p.Find("tip") && p.FindText("How fast it goes."), "tooltip after the pause");
    Check(p.Find("tip")->x == gameX + 3 + 20 && p.Find("tip")->y == gameY + 3 + 40 && AllInside(p),
          "tooltip beside the cursor (20 right, 40 down), inside the window");
    w.MouseMove(gameX + 9, gameY + 4);
    w.Tick(5000 + co::Window::kTipDelayMs + 16);
    p = Draw(w);
    Check(w.TipShown() && p.Find("tip")->x == gameX + 9 + 20, "tooltip follows the cursor on the same label");
    w.MouseMove(5, 5);
    w.Tick(6000);
    Check(!w.TipShown(), "tooltip goes when the mouse leaves");

    // Categories and tabs.
    p = Draw(w);
    const Op *cat = p.FindText("General");
    for (const Op &o : p.ops) { // the category button, not the tab
        if (o.op == "text" && o.text == "General" && o.y > co::Window::kContentY) cat = &o;
    }
    Click(w, Cx(cat), Cy(cat));
    Check(w.CategoryIndex() == 0, "category button selects the category");
    p = Draw(w);
    Click(w, Cx(p.FindText("Display")), Cy(p.FindText("Display")));
    Check(w.PageIndex() == 1 && w.CategoryIndex() == 0, "tab selects the page, its first category");

    // Choice cycles; a row shown only for a value; "automatic" below the minimum; the limit now.
    p = Draw(w);
    Check(p.FindText("Display scale") == nullptr, "row hidden while the other row has another value");
    const Op *right = nullptr;
    for (const Op &o : p.ops) {
        if (o.op == "arrow" && o.extra / 10 == static_cast<int>(co::Arrow::Right)) right = &o;
    }
    Click(w, Cx(right), Cy(right));
    Click(w, Cx(right), Cy(right));
    Check(w.Draft(1, 0, 0) == 0, "choice wraps around (1 -> 2 -> 0)");
    g_values[2] = 1;
    w.Open(1, 0);
    Check(w.Draft(1, 0, 0) == 1, "Open reads the values in effect");
    g_values[2] = 0;
    w.Open(1, 0);
    p = Draw(w);
    Check(p.FindText("Display scale") && p.FindText("120%"), "row shown for that value");
    {
        int rights = 0, firstX = -1;
        bool same = true;
        for (const Op &o : p.ops) {
            if (o.op == "arrow" && o.extra / 10 == static_cast<int>(co::Arrow::Right)) {
                firstX = firstX < 0 ? o.x : firstX;
                same = same && o.x == firstX;
                ++rights;
            }
        }
        Check(rights >= 2 && same, "the slider's right arrow lines up with the choice's");
    }
    const Op *sl = nullptr;
    for (const Op &o : p.ops) {
        if (o.op == "arrow" && o.extra / 10 == static_cast<int>(co::Arrow::Left) && o.y > 140) sl = &o;
    }
    for (int k = 0; k < 80; ++k) Click(w, Cx(sl), Cy(sl));
    p = Draw(w);
    Check(w.Draft(1, 0, 1) == 49 && p.FindText("Auto"), "one step below the minimum = automatic");
    const Op *sr = nullptr;
    for (const Op &o : p.ops) {
        if (o.op == "arrow" && o.extra / 10 == static_cast<int>(co::Arrow::Right) && o.y > 140) sr = &o;
    }
    Click(w, Cx(sr), Cy(sr));
    Check(w.Draft(1, 0, 1) == 50, "from automatic up = the minimum");
    g_maxNow = 150;
    for (const Op &o : p.ops) {
        if (o.op == "strip" && o.y > 140) strip = &o;
    }
    Click(w, strip->x + strip->w - 1, Cy(strip));
    Check(w.Draft(1, 0, 1) == 150, "track right end = the limit now");
    g_maxNow = 400;
    w.Cancel();

    // Scrolling: a long category.
    p = Draw(w);
    cat = nullptr;
    for (const Op &o : p.ops) {
        if (o.op == "text" && o.text == "Many") cat = &o;
    }
    Click(w, Cx(cat), Cy(cat));
    p = Draw(w);
    Check(p.Find("thumb") && w.MaxFirstRow() > 0, "a long category scrolls");
    Check(AllInside(p), "everything inside the window (scrolling)");
    int maxFirst = w.MaxFirstRow();
    w.Wheel(-1);
    Check(w.FirstRow() == 1, "wheel down one row");
    w.Wheel(-100);
    Check(w.FirstRow() == maxFirst, "no further than the last row");
    w.Wheel(100);
    p = Draw(w);
    const Op *thumb = p.Find("thumb");
    w.MouseDown(Cx(thumb), Cy(thumb), 0);
    w.MouseMove(Cx(thumb), Cy(thumb) + 400);
    w.MouseUp(Cx(thumb), Cy(thumb) + 400);
    Check(w.FirstRow() == maxFirst, "dragging the thumb to the bottom");

    // A page without categories; the check of a check-slider.
    p = Draw(w);
    Click(w, Cx(p.FindText("Sound")), Cy(p.FindText("Sound")));
    p = Draw(w);
    Check(p.Find("inset")->x == 16 && p.Find("inset")->w == 608, "no category list: the content is full width");
    const Op *music = p.FindText("Music");
    Click(w, music->x + 2, music->y + 2);
    Check(w.DraftToggle(2, 0, 0) == 0 && w.Draft(2, 0, 0) == 80, "check-slider: the label toggles the checkbox");
    Check(AllInside(p), "everything inside the window (Sound)");

    // Restore defaults: the current category only; OK applies and closes; Esc cancels.
    g_values[0] = 150;
    g_values[4] = 0;
    w.Open(0, 1); // General, Speed
    p = Draw(w);
    Click(w, Cx(p.FindText("Restore defaults")), Cy(p.FindText("Restore defaults")));
    Check(w.Draft(0, 1, 0) == 80 && w.Draft(0, 0, 0) == 0, "Restore defaults: this category only");
    w.Cancel();
    g_values[4] = 1;
    g_values[6] = 30;
    w.Open(2, 0);
    p = Draw(w);
    Click(w, Cx(p.FindText("Restore defaults")), Cy(p.FindText("Restore defaults")));
    Check(w.Draft(2, 0, 0) == 80 && w.DraftToggle(2, 0, 0) == 1 && w.Draft(0, 1, 0) == 150,
          "Restore defaults: a page without categories; other pages kept");
    w.MouseDown(Cx(p.FindText("OK")), Cy(p.FindText("OK")), 0);
    co::Action a = w.MouseUp(Cx(p.FindText("OK")), Cy(p.FindText("OK")));
    Check(a == co::Action::Close && g_values[6] == 80, "OK applies and closes");
    w.Open(0, 0);
    p = Draw(w);
    Click(w, Cx(p.FindText("Autosave")), Cy(p.FindText("Autosave")));
    Check(w.Key(0x1b) == co::Action::Close && g_values[4] == 1, "Esc cancels and closes");
    Click(w, Cx(p.FindText("Autosave")), Cy(p.FindText("Autosave")));
    Check(w.Key(0x0d) == co::Action::Close && g_values[4] == 0, "Enter applies and closes");
    p = Draw(w);
    w.MouseDown(Cx(p.FindText("Hotkeys")), Cy(p.FindText("Hotkeys")), 0);
    Check(w.MouseUp(Cx(p.FindText("Hotkeys")), Cy(p.FindText("Hotkeys"))) == co::Action::OpenHotkeys,
          "the Hotkeys button");
    w.MouseDown(Cx(p.FindText("Hotkeys")), Cy(p.FindText("Hotkeys")), 0);
    Check(w.MouseUp(300, 300) == co::Action::None, "released elsewhere: nothing");

    // A choice's tooltip explains the value shown; "*" rows: the red mark and the red line under the rows.
    g_values[2] = 0;
    w.Open(1, 0);
    p = Draw(w);
    const Op *res = p.FindText("Resolution");
    const Op *star = p.FindText("*");
    Check(star && star->font == co::Font::Disabled && star->x > res->x + res->w && star->y == res->y,
          "red * after a restart row's label");
    const Op *value = p.FindText("Scaled");
    Check(value && value->font == co::Font::Value, "a choice's value in Value");
    {
        const Op *strip = nullptr, *right = nullptr;
        for (const Op &o : p.ops) {
            if (o.op == "strip" && o.y == value->y - 3) strip = &o;
            if (o.op == "arrow" && o.extra / 10 == 1 && o.y == value->y - 5) right = &o;
        }
        Check(strip && right && right->x - (strip->x + strip->w) == 2,
              "a choice's strip ends 2 px before its right arrow (as a slider's track)");
    }
    const int resX = res->x, resY = res->y; // kept as numbers: p is drawn again below
    const int valueX = Cx(value), valueY = Cy(value), valueTop = value->y;
    w.MouseMove(valueX, valueY);
    w.Tick(20000);
    w.Tick(20000 + co::Window::kTipDelayMs);
    p = Draw(w);
    const Op *red = p.FindText("Restart first."), *help = p.FindText("Help for scaled.");
    Check(w.TipShown() && help && red && red->font == co::Font::Disabled && red->y < help->y,
          "on the value: the red restart line, then the value's description");
    const Op *more2 = nullptr;
    for (const Op &o : p.ops) {
        if (o.op == "arrow" && o.extra / 10 == static_cast<int>(co::Arrow::Right) && !more2) more2 = &o;
    }
    const int more2X = Cx(more2), more2Y = Cy(more2);
    w.MouseMove(more2X, more2Y);
    w.Tick(20200 + co::Window::kTipDelayMs);
    Check(!w.TipShown(), "no tooltip on an arrow");
    w.MouseDown(more2X, more2Y, 20500);
    w.MouseUp(more2X, more2Y);
    w.Tick(20500 + co::Window::kTipDelayMs);
    Check(!w.TipShown() && w.Draft(1, 0, 0) == 1, "an arrow changes the value, still no tooltip");
    w.MouseMove(valueX, valueTop - 4); // above the text, within the row
    w.Tick(21000);
    w.Tick(21000 + co::Window::kTipDelayMs);
    p = Draw(w);
    Check(w.TipShown() && p.FindText("Help for 1024."), "a little above the value: the new value's tooltip");
    w.MouseMove(resX + 4, resY + 14); // below the name's text, within the row
    w.Tick(22000);
    w.Tick(22000 + co::Window::kTipDelayMs);
    p = Draw(w);
    Check(w.TipShown() && p.FindText("Pick a size.") && p.FindText("Restart first."),
          "a little below the name: its tooltip, with the restart line");
    Click(w, more2X, more2Y);
    w.MouseMove(valueX, valueY);
    w.Tick(23000);
    w.Tick(23000 + co::Window::kTipDelayMs);
    Check(!w.TipShown(), "a value without help: no tooltip");
    w.Cancel();
    w.Open(0, 0);
    p = Draw(w);
    Check(!p.FindText("*"), "no * rows: no mark");

    // "Keep this setting?": a relayout row applied asks; Keep calls the owner; no answer in 15 s reverts.
    {
        static int kept = 0;
        g_values[8] = 1;
        co::Row res;
        res.kind = co::Kind::Choice;
        res.label = "Size";
        res.value = V(8);
        res.choices = {"A", "B", "C"};
        res.relayout = true;
        co::Window r;
        r.SetOnKept([] { ++kept; });
        r.SetPages({{"Video", {{"", {res}}}}});
        r.Open(0, 0);
        r.Tick(1000);
        FakePainter q = Draw(r);
        const Op *more3 = nullptr;
        for (const Op &o : q.ops) {
            if (o.op == "arrow" && o.extra / 10 == static_cast<int>(co::Arrow::Right)) more3 = &o;
        }
        const int more3X = Cx(more3), more3Y = Cy(more3); // kept as numbers: q is drawn again below
        Click(r, more3X, more3Y, 1000);
        q = Draw(r);
        Click(r, Cx(q.FindText("Apply")), Cy(q.FindText("Apply")), 1000);
        q = Draw(r);
        Check(g_values[8] == 2 && r.Confirming() && q.FindText("Keep this setting?") && q.FindText("Keep"),
              "relayout: applied, then asks to keep it");
        Click(r, Cx(q.FindText("Keep")), Cy(q.FindText("Keep")), 2000);
        Check(!r.Confirming() && kept == 1 && g_values[8] == 2, "Keep: kept, the owner told");
        Click(r, more3X, more3Y, 3000);
        q = Draw(r);
        Click(r, Cx(q.FindText("Apply")), Cy(q.FindText("Apply")), 3000);
        r.Tick(3000 + 14000);
        Check(r.Confirming() && g_values[8] == 0, "still asking after 14 s");
        r.Tick(3000 + 15001);
        Check(!r.Confirming() && g_values[8] == 2 && kept == 1, "no answer in 15 s: the previous value back");
        Click(r, more3X, more3Y, 20000);
        q = Draw(r);
        r.MouseDown(Cx(q.FindText("OK")), Cy(q.FindText("OK")), 20000);
        co::Action ra = r.MouseUp(Cx(q.FindText("OK")), Cy(q.FindText("OK")));
        Check(ra == co::Action::None && r.Confirming(), "OK with a relayout change: waits for the answer");
        Check(r.Key(0x0d) == co::Action::None && !r.Confirming() && r.TakeCloseRequest() && kept == 2,
              "Enter keeps, then the window asks to close");
    }

    // The Hotkeys window: Key rows, no Apply, no Hotkeys button.
    {
        g_values[9] = co::KeyCode(0x2d, 0);           // Insert
        g_values[10] = co::KeyCode(0x7a, 0);          // F11
        co::Row cols;
        cols.kind = co::Kind::Columns;
        cols.label = "Action";
        cols.rightLabel = "Key";
        co::Row k1;
        k1.kind = co::Kind::Key;
        k1.label = "Panel";
        k1.value = V(9);
        k1.defaultValue = co::KeyCode(0x2d, 0);
        co::Row k2 = k1;
        k2.label = "Screenshot";
        k2.value = V(10);
        k2.defaultValue = co::KeyCode(0x7a, 0);
        co::Window kw;
        co::Look look;
        look.title = "Hotkeys";
        look.hotkeysButton = look.applyButton = false;
        kw.SetLook(look);
        kw.SetGameKeyNote([](unsigned vk, unsigned) -> const char * { return vk == 0x50 ? "The game uses P." : nullptr; });
        kw.SetPages({{"Hotkeys", {{"", {cols, k1, k2}}}}});
        kw.Open(0, 0);
        FakePainter q = Draw(kw);
        Check(q.FindText("Hotkeys") && !q.FindText("Apply") && q.Count("text") > 0 && q.FindText("Insert") &&
                  q.FindText("F11") && q.FindText("Action") && q.FindText("Key"),
              "Hotkeys window: title, columns, keys; no Apply");
        int hotkeysButtons = 0;
        for (const Op &o : q.ops) hotkeysButtons += o.op == "text" && o.text == "Hotkeys" && o.y > 400;
        Check(hotkeysButtons == 0 && AllInside(q), "no Hotkeys button; everything inside");
        const Op *ins = q.FindText("Insert");
        const int insX = Cx(ins), insY = Cy(ins); // kept as numbers: q is drawn again below
        Click(kw, insX, insY);
        q = Draw(kw);
        Check(kw.WaitingForKey() && q.FindText("Press a key") && q.Count("frame") >= 1, "a click on a key waits");
        kw.Key(0x10, core::ui::kModShift); // Shift alone
        Check(kw.WaitingForKey(), "a modifier alone: still waiting");
        kw.Key(0x7a, 0); // F11: the other row's
        q = Draw(kw);
        Check(kw.WaitingForKey() && q.FindText("F11 is taken by \"Screenshot\"."),
              "a key in use: refused, still waiting");
        kw.Key(0x1b, 0);
        Check(!kw.WaitingForKey() && kw.Draft(0, 0, 1) == co::KeyCode(0x2d, 0) && kw.EndedWaitVk() == 0x1b,
              "Esc: not changed");
        Click(kw, insX, insY);
        kw.Key(0x50, core::ui::kModCtrl); // Ctrl+P
        q = Draw(kw);
        Check(!kw.WaitingForKey() && kw.Draft(0, 0, 1) == co::KeyCode(0x50, core::ui::kModCtrl) && q.FindText("Ctrl+P") &&
                  q.FindText("The game uses P."),
              "a new key: in the draft, the game's note shown");
        Check(g_values[9] == co::KeyCode(0x2d, 0), "not set before OK");
        q = Draw(kw);
        kw.MouseDown(Cx(q.FindText("OK")), Cy(q.FindText("OK")), 0);
        Check(kw.MouseUp(Cx(q.FindText("OK")), Cy(q.FindText("OK"))) == co::Action::Close &&
                  g_values[9] == co::KeyCode(0x50, core::ui::kModCtrl),
              "OK sets the new key and closes");
    }

    // Two keys per Key row (the alternative in toggle): one key, one action across both columns; Backspace leaves a key
    // empty; a reserved key is refused with its own sentence; OK sets both.
    {
        g_values[11] = co::KeyCode(0x79, 0);                   // F10
        g_values[12] = co::KeyCode(0x79, core::ui::kModShift); // Shift+F10 (the alternative)
        g_values[13] = co::KeyCode(0x7a, 0);                   // F11
        g_values[14] = 0;
        co::Row cols;
        cols.kind = co::Kind::Columns;
        cols.label = "Action";
        cols.rightLabel = "Hotkey";
        cols.rightLabel2 = "Alternative";
        co::Row a;
        a.kind = co::Kind::Key;
        a.label = "City";
        a.value = V(11);
        a.toggle = V(12);
        co::Row b = a;
        b.label = "Shot";
        b.value = V(13);
        b.toggle = V(14);
        co::Window kw;
        co::Look look;
        look.title = "Hotkeys";
        look.hotkeysButton = look.applyButton = false;
        kw.SetLook(look);
        kw.SetReservedKey([](unsigned vk, unsigned mods) { return vk == 'A' && mods == core::ui::kModCtrl; });
        kw.SetPages({{"Hotkeys", {{"", {cols, Header("Global hotkeys"), a, b}}}}});
        kw.Open(0, 0);
        FakePainter q = Draw(kw);
        const Op *alt = q.FindText("Shift+F10"), *f10 = q.FindText("F10");
        const int f10X = f10 ? f10->x : 0, f10Y = f10 ? f10->y : 0; // kept as numbers: q is drawn again below
        Check(q.FindText("Hotkey") && q.FindText("Alternative") && q.FindText("Global hotkeys") && alt && f10 &&
                  alt->x > f10->x && AllInside(q),
              "two columns: Hotkey and Alternative, a section title, the alternative at the right");
        Click(kw, Cx(alt), Cy(alt));
        q = Draw(kw);
        Check(kw.WaitingForKey() && q.FindText("Press a key") && q.FindText("Backspace: no key."),
              "the alternative waits for a key; the note says Backspace leaves it empty");
        kw.Key(0x7a, 0); // F11: the other row's first key
        q = Draw(kw);
        Check(kw.WaitingForKey() && q.FindText("F11 is taken by \"Shot\"."),
              "a key in use in the other row: refused");
        kw.Key(0x79, 0); // F10: this row's first key
        Check(kw.WaitingForKey(), "this row's other key: refused too");
        kw.Key('A', core::ui::kModCtrl);
        q = Draw(kw);
        Check(kw.WaitingForKey() && q.FindText("The game keeps this key for itself; choose another one."),
              "a reserved key: its own sentence");
        kw.Key(0x0d, 0); // Enter: not a key that can be chosen
        Check(kw.WaitingForKey(), "Enter: refused");
        kw.Key(0x08, 0); // Backspace
        Check(!kw.WaitingForKey() && kw.DraftToggle(0, 0, 2) == 0 && kw.Draft(0, 0, 2) == co::KeyCode(0x79, 0),
              "Backspace: the alternative empty, the first key kept");
        const Op *empty = nullptr;
        q = Draw(kw);
        for (const Op &o : q.ops) {
            if (o.op == "strip" && f10 && o.y > f10Y - 8 && o.y < f10Y + 8 && o.x > f10X) empty = &o;
        }
        Check(empty != nullptr, "the empty alternative still has its strip");
        Click(kw, Cx(empty), Cy(empty));
        kw.Key(0x7a, core::ui::kModCtrl); // Ctrl+F11 as the alternative
        Check(kw.DraftToggle(0, 0, 2) == co::KeyCode(0x7a, core::ui::kModCtrl), "a new alternative in the draft");
        q = Draw(kw);
        kw.MouseDown(Cx(q.FindText("OK")), Cy(q.FindText("OK")), 0);
        kw.MouseUp(Cx(q.FindText("OK")), Cy(q.FindText("OK")));
        Check(g_values[11] == co::KeyCode(0x79, 0) && g_values[12] == co::KeyCode(0x7a, core::ui::kModCtrl),
              "OK sets both keys");

        // Plain section titles (Augustus's list): gold at the left, no lines. A right click on a key box removes that
        // key; elsewhere it is not taken (the owner closes the window). A key box's tooltip says so.
        look.plainHeaders = true;
        kw.SetLook(look);
        kw.Open(0, 0);
        q = Draw(kw);
        const Op *title = q.FindText("Global hotkeys"), *action = q.FindText("Action");
        int lines = 0;
        for (const Op &o : q.ops) lines += o.op == "line";
        Check(title && action && title->x == action->x && title->font == co::Font::Accent && lines == 1,
              "plain section title: at the left, gold, no lines (only the columns' line)");
        const Op *ctrlF11 = q.FindText("Ctrl+F11");
        kw.MouseMove(Cx(ctrlF11), Cy(ctrlF11));
        kw.Tick(40000);
        kw.Tick(40000 + co::Window::kTipDelayMs);
        Check(kw.TipShown() && kw.TipText() == "Click to change; right-click to remove.", "a key box's tooltip");
        Check(kw.RightClick(Cx(ctrlF11), Cy(ctrlF11)) && kw.DraftToggle(0, 0, 2) == 0 &&
                  kw.Draft(0, 0, 2) == co::KeyCode(0x79, 0),
              "right click on the alternative: removed, the first key kept");
        Check(!kw.RightClick(Cx(title), Cy(title)), "right click elsewhere: not taken");
        kw.Cancel();

        // The column titles above the list (always in sight), no "Action"; a line between two sections.
        look.columnsAbove = true;
        kw.SetLook(look);
        co::Row c2 = b;
        c2.label = "Third";
        kw.SetPages({{"Hotkeys", {{"", {cols, Header("Global hotkeys"), a, b, Header("More"), c2}}}}});
        kw.Open(0, 0);
        q = Draw(kw);
        const Op *hk = q.FindText("Hotkey"), *more = q.FindText("More");
        int lines2 = 0;
        for (const Op &o : q.ops) lines2 += o.op == "line";
        Check(hk && hk->y < co::Window::kContentY && q.FindText("Alternative") && !q.FindText("Action"),
              "column titles above the list, no Action");
        Check(more && lines2 == 0, "no lines: not between the sections, no columns line");
        kw.Cancel();
    }

    // Hover: the button under the mouse in the darker bar (style 1), no frame; the others raised.
    w.MouseMove(Cx(p.FindText("Cancel")), Cy(p.FindText("Cancel")));
    p = Draw(w);
    {
        const Op *cancel = p.FindText("Cancel");
        int dark = 0, cancelStyle = -1;
        for (const Op &o : p.ops) {
            if (o.op != "bar" || o.y != co::Window::kButtonY) continue;
            dark += o.extra == 1;
            if (o.x <= cancel->x && cancel->x < o.x + o.w) cancelStyle = o.extra;
        }
        Check(p.Count("frame") == 0 && cancelStyle == 1 && dark == 1, "the button under the mouse: the darker bar, no frame");
    }

    // One value that takes effect after a restart (the row itself does not): the red line only on that value's
    // tooltip, no "*" after the name; '\n' in a tooltip starts a new line.
    {
        g_values[2] = 0;
        co::Row present;
        present.kind = co::Kind::Choice;
        present.label = "Frame output";
        present.value = V(2);
        present.choices = {"Display", "Original"};
        present.help = "First line.\nSecond line.";
        present.choiceHelp = {"Every refresh.", "The game's own."};
        present.choiceRestart = {false, true};
        co::Window v;
        v.SetPages({{"Video", {{"Screen", {present}}}}});
        v.SetRestartTip("Restart first.");
        v.Open(0, 0);
        FakePainter q = Draw(v);
        Check(!q.FindText("*"), "a value that needs a restart: no * after the name");
        const Op *name = q.FindText("Frame output"), *val = q.FindText("Display");
        const int nameX = Cx(name), nameY = Cy(name), valX = Cx(val), valY = Cy(val); // q is drawn again below
        v.MouseMove(valX, valY);
        v.Tick(30000);
        v.Tick(30000 + co::Window::kTipDelayMs);
        q = Draw(v);
        Check(v.TipShown() && q.FindText("Every refresh.") && !q.FindText("Restart first."),
              "the other value: its tooltip without the red line");
        const Op *more = nullptr;
        for (const Op &o : q.ops) {
            if (o.op == "arrow" && o.extra / 10 == static_cast<int>(co::Arrow::Right) && !more) more = &o;
        }
        Click(v, Cx(more), Cy(more));
        v.MouseMove(valX, valY);
        v.Tick(31000);
        v.Tick(31000 + co::Window::kTipDelayMs);
        q = Draw(v);
        const Op *red = q.FindText("Restart first."), *own = q.FindText("The game's own.");
        Check(v.TipShown() && red && own && red->y < own->y, "that value: the red line first, then its description");
        v.MouseMove(nameX, nameY);
        v.Tick(32000);
        v.Tick(32000 + co::Window::kTipDelayMs);
        q = Draw(v);
        const Op *l1 = q.FindText("First line."), *l2 = q.FindText("Second line.");
        Check(v.TipShown() && l1 && l2 && l2->y > l1->y && !q.FindText("Restart first."),
              "the name: no red line; a line break in the tooltip");
    }

    // The pause menu (core/options/menu.h): Augustus's layout, a click on a button, Esc and right click close.
    {
        co::Menu m;
        m.Set("Pause", {"Continue", "Replay map", "Load game", "Save game", "Delete game", "Options",
                        "Exit to main menu", "Exit game"});
        FakePainter q;
        m.Draw(q);
        const Op *panel = q.Find("panel");
        Check(panel && panel->w == 256 && panel->h == 384 && panel->x == (640 - 256) / 2 && panel->y == (480 - 384) / 2,
              "pause menu: a panel 256 x 384, centred");
        Check(q.Count("bar") == 8 && q.Find("bar")->w == 192 && q.Find("bar", 1)->y - q.Find("bar")->y == 40,
              "pause menu: 8 buttons 192 wide, 40 apart");
        const Op *last = q.Find("bar", 7);
        Check(last && last->y + 25 <= panel->y + panel->h - 16, "pause menu: the last button inside the parchment");
        Check(q.FindText("Pause") && q.FindText("Pause")->font == co::Font::Title && q.Count("frame") == 0,
              "pause menu: the title; no hover frame yet");
        const Op *save = q.FindText("Save game");
        const int saveX = Cx(save), saveY = Cy(save), panelX = panel->x, panelY = panel->y; // q is replaced below
        m.MouseMove(saveX, saveY);
        q = FakePainter();
        m.Draw(q);
        Check(q.Count("frame") == 1 && q.Find("frame")->y == q.Find("bar", 3)->y, "pause menu: hover frame on Save game");
        m.MouseDown(saveX, saveY);
        Check(m.MouseUp(saveX, saveY) == 3, "pause menu: a click on Save game gives item 3");
        m.MouseDown(saveX, saveY);
        Check(m.MouseUp(panelX + 4, panelY + 4) == co::Menu::kNone, "pause menu: released off the button: nothing");
        Check(m.Key(0x1b) == co::Menu::kClose && m.Key('P') == co::Menu::kNone && m.RightClick() == co::Menu::kClose,
              "pause menu: Esc and right click close; other keys nothing");
    }

    std::printf("%s\n", g_failures ? "SOME TESTS FAILED" : "all tests passed");
    return g_failures ? 1 : 0;
}
