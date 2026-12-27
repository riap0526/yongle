// Offline test of core/options/updates (no DLL, no game): the options window's "About" rows in a real Window with a
// fake painter. What opens the page is a fake: no browser is started and nothing connects. At the end the real one
// (core/platform/shell_open) is given a file that is not there.
#include "core/display/common_sizes.h"
#include "core/display/logical_size.h"
#include "core/display/virtual_display.h"
#include "core/diag/background.h"
#include "core/game.h"
#include "core/options/setting_rows.h"
#include "core/options/updates.h"
#include "core/options/window.h"
#include "core/platform/shell_open.h"
#include "draw_record.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// What core/options/setting_rows asks for a Resolution row (none here).
namespace core::display {
SIZE NativeSize() { return SIZE{1920, 1080}; }
void GameMinimum(int *w, int *h) { *w = 1024; *h = 768; }
int CommonSizes(int, int, int, int, bool, CommonSize *, int) { return 0; }
} // namespace core::display

namespace co = core::options;
namespace up = core::options::updates;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-72s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) ++g_failures;
}

struct Drawn {
    std::string text;
    int x, y;
    co::Font font;
};

class FakePainter : public co::Painter {
public:
    std::vector<Drawn> texts;
    void Panel(int, int, int, int) override {}
    void Inset(int, int, int, int) override {}
    void ButtonBar(int, int, int, int) override {}
    void Frame(int, int, int, int) override {}
    void Strip(int, int, int) override {}
    void Check(int, int, bool) override {}
    void ArrowButton(int, int, co::Arrow, co::ArrowState) override {}
    void Knob(int, int) override {}
    void Thumb(int, int) override {}
    void Line(int, int, int) override {}
    void Text(const char *t, int x, int y, co::Font f) override
    {
        RecordDraw("text", t, x, y, 0, static_cast<int>(f));
        texts.push_back({t, x, y, f});
    }
    int TextWidth(const char *t, co::Font f) override
    {
        RecordDraw("width", t, 0, 0, 0, static_cast<int>(f));
        return 7 * static_cast<int>(std::strlen(t));
    }
    void TipBox(int, int, int, int) override {}
    const Drawn *Find(const char *t) const
    {
        for (const auto &o : texts) {
            if (o.text == t) return &o;
        }
        return nullptr;
    }
};

int g_opened = 0;
std::wstring g_page;
void (*g_done)(bool, unsigned) = nullptr;
unsigned g_tag = 0;
bool g_starts = true;
unsigned long g_now = 1000;

bool FakeOpen(const wchar_t *target, const char *, void (*done)(bool, unsigned), unsigned tag)
{
    ++g_opened;
    g_page = target;
    g_done = done;
    g_tag = tag;
    return g_starts;
}
unsigned long FakeClock() { return g_now; }

int g_value = 0, g_sets = 0;
int Get(const void *) { return g_value; }
void Set(const void *, int v)
{
    g_value = v;
    ++g_sets;
}

core_game_info g_info = {"test", "Tester", "1.2.3-x", L"Tester", L"test.ini", "test.ini", 1024, 768, nullptr, nullptr,
                         nullptr, nullptr, nullptr, 0, "https://example.org/latest"};

std::vector<co::Page> Pages()
{
    co::Category c{"General", {}};
    co::Row r;
    r.kind = co::Kind::Check;
    r.label = "A setting";
    r.value = {Get, Set, nullptr};
    r.defaultValue = 1;
    c.rows.push_back(r);
    up::Rows(c.rows);
    return {{"General", {c}}};
}

FakePainter Draw(co::Window &w)
{
    FakePainter p;
    w.Draw(p);
    return p;
}

bool Click(co::Window &w, const char *text)
{
    const FakePainter p = Draw(w);
    const auto *t = p.Find(text);
    if (!t) {
        return false;
    }
    w.MouseDown(t->x + 4, t->y + 4, g_now);
    return w.MouseUp(t->x + 4, t->y + 4) == co::Action::None;
}

int g_answer = -1;
HANDLE g_answered = nullptr;

// What the real ShellOpen answers for a file that is not there: nothing opens either way.
int OpenMissing(bool unattended)
{
    core::diag::background::SetForTest(unattended, core::diag::background::How::Off, nullptr);
    g_answer = -1;
    g_answered = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const bool started = core::platform::ShellOpen(L"test_latest_page_no_such_file.txt", "open file", [](bool ok, unsigned) {
        g_answer = ok;
        SetEvent(g_answered);
    });
    if (started) {
        WaitForSingleObject(g_answered, 20000);
    }
    CloseHandle(g_answered);
    return g_answer;
}

const char *const kButton = "Check for updates", *const kAddress = "example.org/latest",
                  *const kFailed = "Your browser could not be opened. The page is:";

} // namespace

int main()
{
    up::SetForTest(&FakeOpen, &FakeClock);
    std::vector<co::Row> rows;
    up::Rows(rows);
    Check(rows.empty(), "a game without a page: no rows");
    core_game_set(&g_info);
    core::options::setting_rows::SetDry(true);
    up::Rows(rows);
    Check(rows.empty() && core::options::setting_rows::Listed().empty(), "the dry run: no rows, no setting listed");
    core::options::setting_rows::SetDry(false);
    g_info.latest_page = "C:\\Windows\\notepad.exe";
    up::Rows(rows);
    Check(rows.empty(), "a page that is not an https address: no rows");
    g_info.latest_page = "https://example.org/latest";

    co::Window w;
    w.SetPages(Pages());
    w.Open(0, 0);
    FakePainter p = Draw(w);
    Check(p.Find("About") && p.Find("Tester 1.2.3-x") && p.Find(kButton) && !p.Find(kAddress),
          "drawn: the title, product and version, the button; no red line");
    Check(g_opened == 0, "nothing is opened by showing it");
    // The tooltip, on the button and on the version.
    for (const char *on : {kButton, "Tester 1.2.3-x"}) {
        const auto *t = p.Find(on);
        w.MouseMove(1, 1);
        w.Tick(g_now += 1000);
        w.MouseMove(t->x + 4, t->y + 4);
        w.Tick(g_now += co::Window::kTipDelayMs);
        Check(w.TipText() == "Opens the page of the latest version in your browser, so you can compare it with your "
                             "version. Tester itself does not use the internet.",
              "the tooltip, with the product");
    }

    Check(Click(w, "A setting") && w.Dirty(), "a setting changed, not applied");
    Check(Click(w, kButton) && g_opened == 1 && g_page == L"https://example.org/latest",
          "a click opens the game's page once; the window stays");
    Check(w.Dirty() && w.Draft(0, 0, 0) == 1 && g_sets == 0, "the change not applied is still there");
    g_now += up::kAgainMs - 1;
    Click(w, kButton);
    Check(g_opened == 1, "again within two seconds: nothing");
    g_done(true, g_tag);
    Check(!Draw(w).Find(kAddress), "Windows took it: no red line");
    g_now += 1;
    Click(w, kButton);
    Check(g_opened == 2, "after two seconds: opened again");

    const unsigned old = g_tag;
    g_done(false, g_tag);
    p = Draw(w);
    Check(p.Find(kFailed) && p.Find(kFailed)->font == co::Font::Disabled && p.Find(kAddress) &&
              p.Find(kAddress)->y > p.Find(kFailed)->y && p.Find(kFailed)->y > p.Find(kButton)->y,
          "not opened: two red lines under the button, with the address");
    g_now += up::kAgainMs;
    Click(w, kButton);
    Check(g_opened == 3 && !Draw(w).Find(kAddress), "pressed again: the red lines are gone");
    g_done(false, old);
    Check(g_tag != old && !Draw(w).Find(kAddress), "the older press's answer says nothing about this one");

    g_now += up::kAgainMs;
    g_starts = false;
    Click(w, kButton);
    Check(Draw(w).Find(kAddress) != nullptr, "no thread: the red lines too");
    g_starts = true;
    w.RestoreDefaults();
    w.Apply();
    Check(g_sets == 1 && g_value == 1 && !w.Dirty() && g_opened == 4, "Restore defaults and Apply: only the setting");

    w.SetPages(Pages()); // the window is opened again
    w.Open(0, 0);
    Check(!Draw(w).Find(kAddress), "opened again: no red line");
    g_done(false, g_tag);
    Check(!Draw(w).Find(kAddress), "an answer from the last opening says nothing");
    Click(w, kButton);
    Check(g_opened == 5, "opened again: the button works at once");

    Check(OpenMissing(false) == 0, "Windows is asked: it cannot open a file that is not there");
    Check(OpenMissing(true) == 1, "an unattended run: Windows is not asked, the answer is yes");

    std::printf("%s\n", g_failures ? "SOME TESTS FAILED" : "all tests passed");
    return g_failures ? 1 : 0;
}
