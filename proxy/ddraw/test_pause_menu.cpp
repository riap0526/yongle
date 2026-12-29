// Offline test of core/options/pause_menu (no DLL, no game): opening and closing, the mouse relative to the game's
// dialog origin, a click on an item (pressed and released on it), right click and Esc, other keys to the game layer,
// drawing only where the game layer allows it, the pending item, a confirmation answered Yes / No (No from the menu
// opens it again with the same items), Replay map's check before its question (core/options/replay), the padding of a
// confirmation's text, and a fault in the game layer's callback (the menu closes and stays unavailable). A fake game
// layer records what it is asked.
#include "core/diag/guard.h"
#include "core/log.h"
#include "core/options/menu.h"
#include "core/options/menu_text.h"
#include "core/options/pause_menu.h"
#include "core/options/replay.h"
#include "draw_record.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace co = core::options;
namespace pm = core::options::pause_menu;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-72s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) ++g_failures;
}

class FakePainter : public co::Painter {
public:
    int panels = 0, bars = 0, frames = 0, texts = 0;
    std::vector<std::string> drawn;
    void Panel(int, int, int, int) override { ++panels; }
    void Inset(int, int, int, int) override {}
    void ButtonBar(int, int, int, int) override { ++bars; }
    void Frame(int, int, int, int) override { ++frames; }
    void Strip(int, int, int) override {}
    void Check(int, int, bool) override {}
    void ArrowButton(int, int, co::Arrow, co::ArrowState) override {}
    void Knob(int, int) override {}
    void Thumb(int, int) override {}
    void Line(int, int, int) override {}
    void Text(const char *t, int x, int y, co::Font f) override
    {
        RecordDraw("text", t, x, y, 0, static_cast<int>(f));
        ++texts;
        drawn.push_back(t);
    }
    int TextWidth(const char *t, co::Font f) override
    {
        RecordDraw("width", t, 0, 0, 0, static_cast<int>(f));
        return 7 * static_cast<int>(std::strlen(t));
    }
    void TipBox(int, int, int, int) override {}
    void Reset() { *this = FakePainter(); }
};

FakePainter g_painter;
int g_ox = 100, g_oy = 50; // the game's dialog origin on the screen
int g_redraws = 0, g_clicks = 0, g_begins = 0, g_lastAct = -99, g_acts = 0, g_keys = 0;
bool g_canDraw = true, g_handleKey = false, g_faultInAct = false;
unsigned g_lastKey = 0;

void Origin(int *x, int *y)
{
    *x = g_ox;
    *y = g_oy;
}
void BeginDraw() { ++g_begins; }
void Redraw() { ++g_redraws; }
void Click() { ++g_clicks; }
bool CanDraw(unsigned long caller) { return g_canDraw && caller != 0x1234; }
void Act(int item)
{
    if (g_faultInAct) {
        *static_cast<volatile int *>(nullptr) = 1; // a fault in the game layer's code
    }
    g_lastAct = item;
    ++g_acts;
    if (item == 0) {
        pm::Close("Continue");
    }
    else if (item == 1) {
        pm::Close("Load");
        pm::Request(7);
    }
}
bool Key(unsigned vk, unsigned)
{
    ++g_keys;
    g_lastKey = vk;
    return g_handleKey;
}

const pm::PauseGame kGame("test", g_painter, co::MenuLook{}, &Origin, &BeginDraw, &Redraw, &Click, &CanDraw, &Act, &Key);

// Screen coordinates of item i's button centre.
int ItemX(const co::Menu &m) { return g_ox + m.ButtonX() + co::Menu::kButtonW / 2; }
int ItemY(const co::Menu &m, int i) { return g_oy + m.ButtonY(i) + co::Menu::kButtonH / 2; }

void Send(UINT m, int x, int y, WPARAM w = 0)
{
    pm::HandleMessage(m, w, 0, x, y);
}

int g_actions = 0;
void Action() { ++g_actions; }

// Replay map: what the game layer's check finds, and what it is asked to do.
namespace rm = core::options::replay;
rm::Answer g_answer = rm::Answer::Yes();
std::string g_order, g_said;
bool g_yes = true;
rm::Answer Look()
{
    g_order += "look ";
    return g_answer;
}
void ShowBox(const char *title, const co::NamedText &text)
{
    g_order += "box ";
    g_said = std::string(title) + "|" + text.Whole();
}
bool Question()
{
    g_order += "question ";
    return g_yes;
}
void Go() { g_order += "replay "; }

// Whether the log, opened for it here, has a line with text so far.
constexpr char kLog[] = "test_pause_menu.log";
bool LogHas(const char *text)
{
    std::string all;
    if (FILE *f = std::fopen(kLog, "rb")) {
        char part[4096];
        for (size_t n; (n = std::fread(part, 1, sizeof part, f)) > 0;) {
            all.append(part, n);
        }
        std::fclose(f);
    }
    return all.find(text) != std::string::npos;
}

const core::lang::Str kCant{"menu.replay_cant", "Can't replay this mission"};
const core::lang::Str kNoCity{"menu.replay_missing_city", "Its city is missing."};

void ReplayMap()
{
    const rm::ReplayGame game("test", kCant, &Look, &ShowBox, &Question, &Go);
    const auto ask = [&](const rm::Answer &a, bool yes, bool fromPause) {
        g_answer = a;
        g_yes = yes;
        g_order.clear();
        g_said.clear();
        pm::Close("test");
        rm::Ask(game, fromPause);
    };
    ask(rm::Answer::Yes(), true, true);
    Check(g_order == "look question replay " && !pm::IsOpen(), "replay: looked for first, then asked, then replayed");
    ask(rm::Answer::Yes(), false, false);
    Check(g_order == "look question " && !pm::IsOpen(), "replay: No: nothing");
    ask(rm::Answer::Yes(), false, true);
    Check(g_order == "look question " && pm::IsOpen(), "replay: No from the pause menu: it is there again");
    ask(rm::Answer::MissingFile("#Rome_2.pak", "Campaigns"), true, false);
    Check(g_order == "look box " && !pm::IsOpen() &&
              g_said == "Can't replay this mission|The file \"Rome 2.pak\" is missing from the Campaigns folder.",
          "replay: a file missing: said, without the question");
    Check(LogHas("not possible: The file \"#Rome_2.pak\" is missing from the Campaigns folder."),
          "replay: ... the log has the name as the file has it");
    Check(rm::Answer::MissingFile("Caf\xe9.pak", "\xc9tapes").Text().Whole() ==
              "The file \"Caf\xc3\xa9.pak\" is missing from the \xc3\x89tapes folder.",
          "replay: a file's name with accents: UTF-8 in the sentence");
    ask(rm::Answer::MissingCity(kNoCity), true, true);
    Check(g_order == "look box " && pm::IsOpen() &&
              g_said == "Can't replay this mission|Its city is missing.",
          "replay: the earlier city missing; from the pause menu: it is there again");
    ask(rm::Answer::Other(core::lang::Str{"t.reason", "A reason."}), true, false);
    Check(g_said == "Can't replay this mission|A reason.", "replay: a reason of the game layer's");
    pm::Close("test");
    g_order.clear();
    rm::Ask(rm::ReplayGame("test", kCant, nullptr, &ShowBox, &Question, &Go), false);
    Check(g_order == "question replay ", "replay: a game without a check: asked at once");
    Check(rm::Answer::Yes().Text().Whole().empty() && co::NamedText::Shown("&[a]{b}^@#c_d.pak") == "abc d.pak",
          "replay: a name as the games draw it: without the signs they cannot, '_' a space");
}

int Width(const char *t) { return 5 * static_cast<int>(std::strlen(t)); }

// Fonts for the confirmation box: letters and spaces of different widths, as the game's (a space narrower).
int FontW(const char *t, int letter, int space)
{
    int w = 0;
    for (const char *c = t; *c; ++c) {
        w += *c == ' ' ? space : letter;
    }
    return w;
}
int TitleMeasureW(const char *t) { return FontW(t, 13, 6); }
int TitleDrawW(const char *t) { return FontW(t, 15, 8); }
int TextW(const char *t) { return FontW(t, 9, 4); }

// Fonts with letters of different widths, close to the ones Zeus's box has: in the game's bytes, one a letter.
int Letters(const char *t, int space, int more)
{
    int w = 0;
    const core::lang::ForGame bytes(t);
    for (const char *c = bytes.Get(); *c; ++c) {
        w += (*c == ' ' ? space : *c == 'W' ? 22 : std::strchr("il.'!", *c) ? 4 : 9) + more;
    }
    return w;
}
int NameTitleW(const char *t) { return Letters(t, 9, 3); }
int NameTitleDrawW(const char *t) { return Letters(t, 8, 2); }
int NameTextW(const char *t) { return Letters(t, 6, 0); }

std::string Bare(const std::string &s)
{
    const size_t a = s.find_first_not_of(' ');
    return a == std::string::npos ? "" : s.substr(a, s.find_last_not_of(' ') - a + 1);
}

// A name in the box on screens of three widths: whole where the box has room for it, else as long as it can be.
void Names()
{
    const pm::ConfirmBox box(16, 5, &NameTitleW, &NameTitleDrawW, &NameTextW);
    const core::lang::Str sentence{"t.file", "The game can't read the file \"{0}.pak\". It may be damaged."};
    const std::string usual = "The Adventures of Perseus and Medusa and the Gorgons";
    struct Case {
        const char *what;
        std::string name;
        bool whole[3]; // on a screen 800, 1024, 2560 wide
    } const cases[] = {
        {"25 letters", usual.substr(0, 25), {true, true, true}},
        {"34 letters", usual.substr(0, 34), {true, true, true}}, // (just)
        {"40 letters", usual.substr(0, 40), {false, true, true}},
        {"40 W", std::string(40, 'W'), {false, false, true}},
        {"200 W", std::string(200, 'W'), {false, false, false}},
        {"60 accents", std::string(60, '\xe9'), {false, false, true}},
        {"signs and '_'", "#My_" + usual.substr(0, 40) + "_[2]", {false, true, true}},
    };
    const int screens[3] = {800, 1024, 2560};
    for (const Case &c : cases) {
        const co::NamedText text(sentence, c.name);
        for (int k = 0; k < 3; ++k) {
            std::string title = "Can't start this adventure", out;
            pm::FitText(box, &title, text, screens[k], &out);
            // Where the game puts the panel (modal_dialog_draw 0x5a04f0).
            const int w = std::max(NameTitleW(title.c_str()), NameTextW(out.c_str())) + 20;
            const int left = screens[k] / 2 - w / 2, right = left + (w / 16 + 1) * 16;
            const std::string shown = Bare(out), whole = text.Whole();
            const bool isWhole = shown == whole;
            // The letters shown, and that one more would not fit.
            size_t letters = 0;
            for (size_t n = 1; !isWhole && n < text.Letters(); ++n) {
                letters = text.Cut(n) == shown ? n : letters;
            }
            bool most = isWhole;
            if (letters > 0) {
                std::string t = "Can't start this adventure", s = letters + 1 < text.Letters() ? text.Cut(letters + 1) : whole;
                most = !pm::LayOutConfirm(box, &t, &s, 0, screens[k]);
            }
            char what[160];
            std::snprintf(what, sizeof what, "a name in the box: %s, screen %d: %s; panel %d to %d", c.what, screens[k],
                          isWhole ? "whole" : ("cut at " + std::to_string(letters)).c_str(), left, right);
            Check(isWhole == c.whole[k] && most && left >= 8 && right <= screens[k] - 8 &&
                      (isWhole || shown.find("...") != std::string::npos),
                  what);
        }
    }
    // In another language: the box in it, the log in English; the language is asked for when the text is shown.
    {
        const co::NamedText named(sentence, "Caf\xe9_1"), plain(core::lang::Str{"t.plain", "Plain."});
        const rm::Answer city = rm::Answer::MissingCity(kNoCity);
        core::lang::g_lookup.store([](const core::lang::Str &s) -> const char * {
            return std::strcmp(s.key, "t.plain") == 0 ? "Gewoon." : "Niet: {0}";
        });
        const std::string box = named.Whole(), cut = named.Cut(3), other = plain.Whole(), missing = city.Text().Whole();
        const std::string logged = named.ForLog(), loggedPlain = plain.ForLog(), loggedCity = city.Text().ForLog();
        core::lang::g_lookup.store(nullptr);
        Check(box == "Niet: Caf\xc3\xa9 1" && cut == "Niet: Caf..." && other == "Gewoon." && missing == "Niet: {0}",
              "another language: the sentence in it, also when it was chosen before");
        Check(logged == "The game can't read the file \"Caf\xc3\xa9_1.pak\". It may be damaged." && loggedPlain == "Plain." &&
                  loggedCity == kNoCity.english,
              "another language: ... the log in English");
    }
    Check(co::NamedText(sentence, "Caf\xe9").Whole() == "The game can't read the file \"Caf\xc3\xa9.pak\". It may be damaged.",
          "a name in the box: with an accent: UTF-8 in the sentence");
    const auto fit = [&](const co::NamedText &text, int screen, const char *t = "Title") {
        std::string title = t, out;
        pm::FitText(box, &title, text, screen, &out);
        return Bare(out);
    };
    const co::NamedText file(sentence, std::string(90, 'e') + ".map", 4);
    const std::string cut = fit(file, 800);
    Check(cut.find("e....map.pak\"") != std::string::npos, "a name in the box: cut, its extension stays");
    const std::string missing = fit(rm::Answer::MissingFile(std::string(90, 'e') + ".map", "Adventures").Text(), 800);
    Check(missing.find("e....map\" is missing from the Adventures folder.") != std::string::npos,
          "a name in the box: the missing file's extension stays");
    const std::string spaced = fit(co::NamedText(sentence, "Perseus " + std::string(50, ' ') + std::string(90, 'W')), 800);
    Check(spaced.find("\"Perseus...") != std::string::npos, "a name in the box: no space before the dots");
    Check(fit(file, 0) == file.Whole() && fit(file, 639) == file.Whole(),
          "a name in the box: the screen's width not known: whole");
    Check(fit(co::NamedText(sentence, "Perseus"), 640) == "The game can't read the file \"Perseus.pak\". It may be damaged.",
          "a name in the box: a short one is never cut");
    const core::lang::Str wide{"t.wide", "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW {0}"};
    Check(Bare(fit(co::NamedText(wide, "abcdefghijklmnop"), 800)).substr(51) == "abcdefgh...",
          "a name in the box: a sentence too wide by itself: eight letters stay");
    // A text without a name, and one that has room, are laid out as ever.
    std::string t1 = "Title", s1, t2 = "Title", s2 = std::string(120, 'e');
    const std::string plain = s2;
    pm::FitText(box, &t1, core::lang::Str{"t.long", plain.c_str()}, 800, &s1);
    pm::LayOutConfirm(box, &t2, &s2, 0);
    Check(t1 == t2 && s1 == s2, "a text without a name: never cut, laid out as ever");
    const co::NamedText room(sentence, "Perseus and Medusa");
    std::string t3 = "Title", s3, t4 = "Title", s4 = room.Whole();
    pm::FitText(box, &t3, room, 1024, &s3);
    pm::LayOutConfirm(box, &t4, &s4, 0);
    Check(t3 == t4 && s3 == s4, "a name that has room: laid out as ever");
}

const char *const kPairs[3][2] = {{"Replay map", "Do you wish to leave the current game?"},
                                  {"Exit to main menu", "Do you wish to leave the current game?"},
                                  {"Quit", "Exit Game?"}};

// Where the game's box puts the title's letters, the text's letters and the buttons, from the panel's middle; and the
// text's room to the panel's sides (the box's rules: core/options/pause_menu.h ConfirmBox).
struct Placed {
    double title, text, buttons;
    double textLeft, textRight;
};
double Mid(const std::string &s, int (*w)(const char *), double *l, double *r)
{
    const size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    *l = a > 0 ? w(s.substr(0, a).c_str()) : 0;
    *r = *l + w(s.substr(a, b - a + 1).c_str());
    return (*l + *r) / 2;
}
Placed Place(const pm::ConfirmBox &box, const std::string &t, const std::string &s)
{
    const int tm = box.titleMeasure(t.c_str()), sw = box.textWidth(s.c_str());
    const int w = (sw < tm ? tm : sw) + 20, panel = (w / 16 + 1) * 16;
    const double mid = panel / 2.0;
    double l = 0, r = 0, sl = 0, sr = 0;
    const double tMid = Mid(t, box.titleDraw, &l, &r);
    const double tStart = box.titleX + std::max(0, (w - box.titleDraw(t.c_str())) / 2);
    const double sMid = Mid(s, box.textWidth, &sl, &sr);
    const double sStart = box.textX + std::max(0, (w - 10 - sw) / 2);
    const int bw = w / 3;
    return {tStart + tMid - mid, sStart + sMid - mid, w / 2 - (bw / 2) * 2 + bw - mid, sStart + sl, panel - (sStart + sr)};
}

} // namespace

int main()
{
    core::diag::InstallExceptionLog();
    const std::vector<std::string> items{"Continue", "Load", "Exit"};

    Check(!pm::Available() && !pm::Open("Pause", items), "not attached: not available, Open refuses");
    pm::Attach(kGame);
    Check(pm::Available() && !pm::IsOpen() && !pm::Active(), "attached: available, closed");

    // Drawing and input while closed do nothing.
    pm::OnPresent(1);
    Send(WM_LBUTTONDOWN, 0, 0);
    Check(g_begins == 0 && g_clicks == 0, "closed: nothing drawn, no input taken");

    g_redraws = 0;
    Check(pm::Open("Pause", items) && pm::IsOpen() && pm::Active() && g_redraws == 1, "Open: open, screen redrawn");
    Check(pm::Open("Other", {"x"}) && pm::IsOpen(), "Open while open: stays open (true)");

    // Drawing: only where the game layer allows it; the menu's title and items, the screen redrawn under it.
    g_painter.Reset();
    g_redraws = 0;
    pm::OnPresent(0x1234);
    g_canDraw = false;
    pm::OnPresent(1);
    Check(g_begins == 0 && g_painter.panels == 0, "not drawn where canDraw says no");
    g_canDraw = true;
    pm::OnPresent(1);
    Check(g_begins == 1 && g_painter.panels == 1 && g_painter.bars == 3 && g_redraws == 1,
          "drawn: begin, one panel, three bars, screen redrawn");
    Check(g_painter.drawn.size() == 4 && g_painter.drawn[0] == "Pause" && g_painter.drawn[3] == "Exit",
          "drawn texts: the first title and items (a second Open did not replace them)");

    // The mouse is relative to the game's origin: hover over item 2 shows the frame.
    co::Menu layout;
    layout.Set("Pause", items);
    Send(WM_MOUSEMOVE, ItemX(layout), ItemY(layout, 2));
    g_painter.Reset();
    pm::OnPresent(1);
    Check(g_painter.frames == 1, "hover (screen coordinates less the origin): the frame drawn");

    // Pressed on one item, released on another: nothing; a click sound at every press.
    g_clicks = 0;
    Send(WM_LBUTTONDOWN, ItemX(layout), ItemY(layout, 2));
    Send(WM_LBUTTONUP, ItemX(layout), ItemY(layout, 0));
    Check(g_acts == 0 && g_clicks == 1 && pm::IsOpen(), "pressed on one item, released on another: no act; a click");

    // Other keys go to the game layer with the key; Esc closes.
    Send(WM_KEYDOWN, 0, 0, VK_F6);
    Check(g_keys == 1 && g_lastKey == VK_F6 && pm::IsOpen(), "another key: to the game layer; the menu stays");
    Send(WM_KEYDOWN, 0, 0, VK_ESCAPE);
    Check(!pm::IsOpen() && g_keys == 1, "Esc: closed (not passed on)");

    // Right click closes.
    pm::Open("Pause", items);
    Send(WM_RBUTTONUP, 0, 0);
    Check(!pm::IsOpen(), "right click: closed");

    // Click on item 1: act(1), which closes and requests 7; the pending item is taken once.
    pm::Open("Pause", items);
    Send(WM_LBUTTONDOWN, ItemX(layout), ItemY(layout, 1));
    Send(WM_LBUTTONUP, ItemX(layout), ItemY(layout, 1));
    int pending = -1;
    Check(g_acts == 1 && g_lastAct == 1 && !pm::IsOpen(), "click on item 1: act(1); closed by the game layer");
    Check(pm::TakePending(&pending) && pending == 7 && !pm::TakePending(&pending), "pending item taken once");

    // A confirmation: Yes runs the action, the menu stays closed; No from the menu opens it again with its items.
    pm::AfterConfirm(true, true, &Action, "test", "yes");
    Check(g_actions == 1 && !pm::IsOpen(), "Yes: the action runs; the menu stays closed");
    pm::AfterConfirm(false, false, &Action, "test", "no");
    Check(g_actions == 1 && !pm::IsOpen(), "No, not from the menu: nothing");
    pm::AfterConfirm(false, true, &Action, "test", "no");
    g_painter.Reset();
    pm::OnPresent(1);
    Check(g_actions == 1 && pm::IsOpen() && g_painter.drawn.size() == 4 && g_painter.drawn[1] == "Continue",
          "No from the menu: open again with the same title and items");
    pm::Close("test");

    std::remove(kLog);
    core_log_open(nullptr, kLog);
    ReplayMap();
    core_log_close();
    std::remove(kLog);
    Names();

    // Padding: spaces on both sides until at least as wide; at most 40 times.
    Check(pm::PadToWidth("ab", 30, &Width) == "  ab  ", "padded to the width (both sides)");
    Check(pm::PadToWidth("abcdefgh", 30, &Width) == "abcdefgh", "already wide enough: unchanged");
    Check(pm::PadToWidth("a", 100000, &Width).size() == 81, "padding stops after 40 times");

    // The confirmation box's layout (the game's rules): before, the long text 10 px from the box's side and the title
    // right of the middle; after, all three near the panel's middle and the text inside its margins.
    {
        const pm::ConfirmBox zeus(16, 5, &TitleMeasureW, &TitleDrawW, &TextW);
        const pm::ConfirmBox emperor(16, 10, &TitleMeasureW, &TitleMeasureW, &TextW);
        for (const pm::ConfirmBox *box : {&zeus, &emperor}) {
            for (const char *const *pair : {kPairs[0], kPairs[1], kPairs[2]}) {
                std::string t = pair[0], s = pair[1];
                const Placed before = Place(*box, t, s);
                pm::LayOutConfirm(*box, &t, &s, 0);
                const Placed after = Place(*box, t, s);
                char what[160];
                std::snprintf(what, sizeof what, "confirm layout (text x %d): \"%s\": title %.1f -> %.1f, text %.1f -> "
                              "%.1f, buttons %.1f from the middle", box->textX, pair[0], before.title, after.title,
                              before.text, after.text, after.buttons);
                Check(std::abs(after.title) <= 4 && std::abs(after.text) <= 4 && std::abs(after.buttons) <= 4 &&
                          after.textLeft >= 20 && after.textRight >= 20,
                      what);
            }
        }
        std::string t = "Quit", s = "Exit Game?";
        pm::LayOutConfirm(zeus, &t, &s, TitleMeasureW("Exit Game?"));
        Check(TextW(s.c_str()) >= TitleMeasureW("Exit Game?"), "confirm layout: the minimum width kept (Exit game)");
    }

    // A fault in the game layer's act: the menu closes, the screen is redrawn, the menu stays unavailable.
    pm::Open("Pause", items);
    pm::Request(3);
    g_faultInAct = true;
    g_redraws = 0;
    Send(WM_LBUTTONDOWN, ItemX(layout), ItemY(layout, 2));
    Send(WM_LBUTTONUP, ItemX(layout), ItemY(layout, 2));
    Check(!pm::IsOpen() && !pm::Available() && g_redraws == 1, "fault in act: closed, redrawn, not available");
    Check(!pm::TakePending(&pending), "fault: the pending item dropped");
    Check(!pm::Open("Pause", items), "after the fault: Open refuses (the game's own Esc stays)");

    std::printf("%s\n", g_failures == 0 ? "RESULT: PASS (0 failure(s))" : "RESULT: FAILED");
    return g_failures == 0 ? 0 : 1;
}
