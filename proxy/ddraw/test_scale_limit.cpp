// Offline test of the display scale's limit (no DLL, no game): the options window's real row for it, made from the
// settings, ends at the largest scale the screen or the window has room for, which core/display/resolution_switch
// gives. Also a settings file with a larger scale, automatic, and a screen smaller than the smallest city screen.
#include "core/config.h"
#include "core/diag/guard.h"
#include "core/display/logical_size.h"
#include "core/display/resolution_switch.h"
#include "core/display/virtual_display.h"
#include "core/game.h"
#include "core/options/setting_rows.h"
#include "core/options/window.h"
#include "core/settings/settings.h"
#include "draw_record.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace cs = core::settings;
namespace co = core::options;
namespace sr = core::options::setting_rows;

namespace {
SIZE g_native{1920, 1080}; // the monitor, or windowed the window's client area
bool g_windowed = false;
} // namespace

namespace core::display {
SIZE NativeSize()
{
    return g_native;
}
bool Windowed()
{
    return g_windowed;
}
void SetWindowClient(int, int)
{
}
} // namespace core::display

namespace {

int g_failures = 0;
wchar_t g_path[MAX_PATH];

void Check(bool ok, const char *what)
{
    std::printf("%-78s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) ++g_failures;
}

struct Op {
    std::string op, text;
    int x, y, w, extra;
};

class FakePainter : public co::Painter {
public:
    std::vector<Op> ops;
    void Panel(int, int, int, int) override {}
    void Inset(int, int, int, int) override {}
    void ButtonBar(int, int, int, int) override {}
    void Frame(int, int, int, int) override {}
    void Strip(int x, int y, int w) override { ops.push_back({"strip", "", x, y, w, 0}); }
    void Check(int, int, bool) override {}
    void ArrowButton(int x, int y, co::Arrow a, co::ArrowState) override
    {
        ops.push_back({"arrow", "", x, y, 24, static_cast<int>(a)});
    }
    void Knob(int x, int y) override { ops.push_back({"knob", "", x, y, co::kKnobSize, 0}); }
    void Thumb(int, int) override {}
    void Line(int, int, int) override {}
    void Text(const char *t, int x, int y, co::Font f) override
    {
        RecordDraw("text", t, x, y, 0, static_cast<int>(f));
        ops.push_back({"text", t, x, y, 0, 0});
    }
    int TextWidth(const char *t, co::Font f) override
    {
        RecordDraw("width", t, 0, 0, 0, static_cast<int>(f));
        return 7 * static_cast<int>(std::strlen(t));
    }
    void TipBox(int, int, int, int) override {}

    bool Has(const char *t) const
    {
        for (const Op &o : ops) {
            if (o.op == "text" && o.text == t) return true;
        }
        return false;
    }
    // The last one drawn: the scale's row is below the resolution's.
    const Op *Last(const char *op, int extra = 0) const
    {
        const Op *found = nullptr;
        for (const Op &o : ops) {
            if (o.op == op && o.extra == extra) found = &o;
        }
        return found;
    }
};

constexpr int kScaleRow = 1;

std::string Stored(const char *key = "scale")
{
    char v[cs::kValueSize];
    cs::Value(cs::Find("video", key), v, sizeof(v));
    return v;
}

std::string ReadAll()
{
    std::string out;
    if (FILE *f = _wfopen(g_path, L"rb")) {
        char buf[4096];
        for (size_t n; (n = std::fread(buf, 1, sizeof(buf), f)) > 0;) out.append(buf, n);
        std::fclose(f);
    }
    return out;
}

// The options window as the game layers open it: the pages are built again each time.
struct Opened {
    co::Window w;
    explicit Opened(const char *key = "scale")
    {
        sr::Clear();
        co::Page page{"Video", {co::Category{"Display", {}}}};
        sr::Add(page.categories[0].rows, "video", "resolution");
        sr::Add(page.categories[0].rows, "video", key);
        sr::Resolve(page);
        w.SetOnKept([] { cs::RequestSave(); });
        w.SetPages({page});
        w.Open(0, 0);
    }
    int Draft() { return w.Draft(0, 0, kScaleRow); }
    FakePainter Draw()
    {
        FakePainter p;
        w.Draw(p);
        return p;
    }
    void Click(const char *op, int extra, int at = 12)
    {
        const FakePainter p = Draw();
        if (const Op *o = p.Last(op, extra)) {
            w.MouseDown(o->x + at, o->y + 10, 0);
            w.MouseUp(o->x + at, o->y + 10);
        }
    }
    void Left() { Click("arrow", static_cast<int>(co::Arrow::Left)); }
    void Right() { Click("arrow", static_cast<int>(co::Arrow::Right)); }
    void TrackEnd()
    {
        const FakePainter p = Draw();
        const Op *o = p.Last("strip");
        Click("strip", 0, o ? o->w - 1 : 0);
    }
    bool KnobAtEnd()
    {
        const FakePainter p = Draw();
        const Op *strip = p.Last("strip"), *knob = p.Last("knob");
        return strip && knob && knob->x == strip->x + strip->w - 2 - co::kKnobSize;
    }
};

// The last value the slider reaches, by its track and by its right arrow.
int Reaches()
{
    Opened o;
    o.TrackEnd();
    const int track = o.Draft();
    for (int k = 0; k < 60; ++k) o.Right();
    const int arrows = o.Draft();
    o.w.Cancel();
    return track == arrows ? track : -1;
}

int g_fit = 137; // the limit of a slider that need not be one of its steps (the maps', the city zoom's)

int g_modeW = 1024, g_modeH = 768, g_mode = 3; // the game's own variables
unsigned char g_screen = 1;

// Whether the city, with the file's 300 asked for, is drawn at limit: the size the switching gives the game.
bool DrawnAt(int limit)
{
    core::display::resolution::OnModeSize();
    int w = (g_native.cx * 100 / limit) & ~1, h = g_native.cy * 100 / limit;
    w = w < core_game()->native_width ? core_game()->native_width : w; // a screen smaller than the smallest city
    h = h < core_game_min_height() ? core_game_min_height() : h;
    return g_modeW == w && g_modeH == h;
}

void Screen(int w, int h, int want, const char *what)
{
    g_native = SIZE{w, h};
    const int got = Reaches();
    char line[160];
    std::snprintf(line, sizeof(line), "%s: %dx%d: up to %d%% (got %d%%)", what, w, h, want, got);
    Check(got == want && DrawnAt(want), line);
}

} // namespace

int main()
{
    core_game_info game = *core_game();
    game.min_height = 720; // as both game layers
    core_game_set(&game);
    DWORD n = GetModuleFileNameW(nullptr, g_path, MAX_PATH);
    while (n > 0 && g_path[n - 1] != L'\\') --n;
    wcscpy(g_path + n, core_game()->ini_file);
    const std::string file = "[video]\r\nresolution = scaled\r\nscale = 300\r\n";
    if (FILE *f = _wfopen(g_path, L"wb")) {
        std::fwrite(file.data(), 1, file.size(), f);
        std::fclose(f);
    }
    core::diag::InstallExceptionLog();
    cs::Register(cs::Item{"video", "fit_test", "Fit", "", cs::Type::Int, "fit", cs::Effect::Live, true, true, 100,
                          400, 5, "fit", nullptr, nullptr, 0, "%", [] { return g_fit; }});
    core_config_load(nullptr);
    const int scale = cs::Find("video", "scale");
    Check(scale >= 0 && Stored() == "300", "the file's 300 is taken, whatever the screen");
    Check(!cs::Get(scale).maxNow && Reaches() == 300, "without the logical resolution (not installed): no limit known");
    cs::SetMaxNow(-1, nullptr); // a setting that does not exist: nothing

    const auto var = [](void *p) { return static_cast<DWORD>(reinterpret_cast<uintptr_t>(p)); };
    core::display::resolution::Install(
        core::display::resolution::SwitchGame("test", core::site::Var<int>{var(&g_modeW)},
                                              core::site::Var<int>{var(&g_modeH)}, core::site::Var<int>{var(&g_mode)},
                                              core::site::Var<unsigned char>{var(&g_screen)},
                                              [](unsigned char) { return true; },
                                              [] { core::display::resolution::OnModeSize(); }),
        core_config_get());
    core::display::resolution::OnLoop(); // the first city screen: from the menus' frame to the city's size
    Check(cs::Get(scale).maxNow && cs::Get(scale).max == 300, "installed: a limit now; the file still takes up to 300");

    // Screens; the same window opened again after the screen changed.
    Screen(1920, 1080, 150, "full screen");
    Screen(2560, 1440, 200, "full screen");
    Screen(3840, 2160, 300, "full screen");
    Screen(2560, 1600, 220, "full screen");
    Screen(3440, 1440, 200, "full screen");
    Screen(1920, 1200, 165, "full screen");
    Screen(1080, 1920, 105, "a screen on its side (the width counts)");
    Screen(7680, 4320, 300, "never past the file's largest");
    Screen(1366, 768, 105, "full screen");
    Screen(1280, 720, 100, "the limit is exactly 100");
    Screen(1024, 768, 100, "the limit is exactly 100");
    Screen(800, 600, 100, "smaller than the smallest city screen");
    g_windowed = true;
    Screen(1440, 810, 110, "windowed, the window's inside");
    Screen(1024, 720, 100, "windowed, the smallest window");
    g_windowed = false;

    // Every size: the slider's end is what the game really uses.
    bool same = cs::Get(scale).maxNow != nullptr;
    for (int w = 800; same && w <= 5200; w += 37) {
        for (int h = 600; h <= 3000; h += 41) {
            g_native = SIZE{w, h};
            const int limit = cs::Get(scale).maxNow();
            same = same && DrawnAt(limit) && limit >= 100 && limit <= 300 && limit % 5 == 0;
        }
    }
    Check(same, "every size: the city is drawn at the limit when 300 is asked for");

    // The window's size (or the monitor) changes while the options window is open.
    {
        g_native = SIZE{2560, 1440};
        Opened o;
        o.TrackEnd();
        Check(o.Draft() == 200, "open, 2560x1440: up to 200%");
        g_native = SIZE{1920, 1080};
        o.TrackEnd();
        Check(o.Draft() == 150, "... now 1920x1080: up to 150%");
        o.w.Cancel();
    }

    // The file asks for more than the screen has room for.
    g_native = SIZE{1920, 1080};
    {
        Opened o;
        Check(o.Draft() == 300 && o.Draw().Has("300%") && o.KnobAtEnd() && !o.w.Dirty(),
              "300 in the file, 150 is the most: the file's value shown, the knob at the end");
        const auto action = o.w.Key(VK_RETURN); // OK
        cs::RunPending();
        Check(action == co::Action::Close && Stored() == "300" && ReadAll() == file,
              "... opened and OK: the setting and the file as they were");
    }
    {
        Opened o;
        o.Left();
        Check(o.Draft() == 150, "... the left arrow: the most there is room for");
        o.Left();
        Check(o.Draft() == 145, "... and on from there");
        o.w.Key(VK_ESCAPE);
        cs::RunPending();
        Check(Stored() == "300" && ReadAll() == file, "... Cancel: as it was");
    }
    {
        Opened o;
        o.Right();
        Check(o.Draft() == 150, "... the right arrow: the most there is room for");
        o.w.Apply();
        Check(Stored() == "150" && o.w.Confirming(), "... applied: 150, and the question whether to keep it");
        o.w.Key(VK_ESCAPE); // Revert
        cs::RunPending();
        Check(Stored() == "300" && ReadAll() == file, "... Revert: 300 again, the file as it was");
    }

    // Automatic, below the slider's smallest value.
    cs::Request(scale, "auto", false);
    cs::RunPending();
    {
        Opened o;
        const std::string before = ReadAll();
        Check(o.Draft() == 95 && o.Draw().Has("Auto") && !o.w.Dirty(), "auto: shown as Auto");
        o.w.Key(VK_RETURN);
        cs::RunPending();
        Check(Stored() == "auto" && ReadAll() == before, "... opened and OK: as it was");
        o.Right();
        Check(o.Draft() == 100, "from Auto up: 100");
    }
    g_native = SIZE{1280, 720}; // the limit is 100: only Auto and 100 are left
    {
        Opened o;
        o.Right();
        Check(o.Draft() == 100, "the limit is 100: from Auto up: 100");
        o.Right();
        Check(o.Draft() == 100 && o.KnobAtEnd(), "... no further, the knob at the end");
        o.Left();
        Check(o.Draft() == 95, "... and back to Auto");
        o.TrackEnd();
        Check(o.Draft() == 100, "... the track's end: 100");
    }

    // A limit between two steps: the slider ends at the step below it, which can be stored.
    for (const auto &[limit, want] : {std::pair{137, 135}, {135, 135}, {104, 100}, {90, 100}, {400, 400}, {999, 400}}) {
        g_fit = limit;
        cs::Request(cs::Find("video", "fit_test"), "fit", false);
        cs::RunPending();
        Opened o("fit_test");
        o.TrackEnd();
        const int track = o.Draft();
        o.w.Cancel();
        for (int k = 0; k < 70; ++k) o.Right();
        const int arrows = o.Draft();
        const bool atEnd = o.KnobAtEnd();
        o.w.Apply();
        char line[120];
        std::snprintf(line, sizeof(line), "a limit of %d%%: up to %d%% (track %d, arrows %d), stored: %s", limit, want,
                      track, arrows, Stored("fit_test").c_str());
        Check(track == want && arrows == want && atEnd && Stored("fit_test") == std::to_string(want), line);
    }
    g_fit = 137;
    cs::Request(cs::Find("video", "fit_test"), "300", false); // more than fits, from the file
    cs::RunPending();
    {
        Opened o("fit_test");
        Check(o.Draft() == 300 && o.Draw().Has("300%") && !o.w.Dirty(), "300 stored, 137 fits: shown as stored");
        o.w.Key(VK_RETURN);
        Check(Stored("fit_test") == "300", "... opened and OK: as it was");
    }
    {
        Opened o("fit_test");
        o.Left();
        Check(o.Draft() == 135, "... the left arrow: the largest step that fits");
    }

    // A game layer without the lower city screens (768 rows at least).
    core_game_no_low_screens();
    g_native = SIZE{1920, 1080};
    Check(Reaches() == 140, "768 rows at least: 1920x1080: up to 140%");
    g_native = SIZE{2560, 1440};
    Check(Reaches() == 185, "768 rows at least: 2560x1440: up to 185%");

    DeleteFileW(g_path);
    std::printf("RESULT: %s (%d failure(s))\n", g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
