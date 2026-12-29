// Offline test of core/display/logical_size (not the game): the display scale rules
// (fixed, scale, auto, cap) with Emperor's 1024x768 minimum.
#include "core/display/logical_size.h"

#include <cstdio>
#include <vector>

namespace {

int g_failures = 0;

void Expect(const char *what, int nw, int nh, core_resolution_kind kind, int fw, int fh, int scale, int w, int h,
            int pct, bool limited)
{
    core::display::LogicalSize r = core::display::ChooseLogicalSize(nw, nh, kind, fw, fh, scale, 1024, 768);
    bool ok = r.w == w && r.h == h && r.scale_percent == pct && r.limited == limited;
    std::printf("%-44s %dx%d %d%%%s  %s\n", what, r.w, r.h, r.scale_percent, r.limited ? " limited" : "",
                ok ? "ok" : "FAILED");
    if (!ok) {
        std::printf("    expected %dx%d %d%%%s\n", w, h, pct, limited ? " limited" : "");
        ++g_failures;
    }
}

} // namespace

int main()
{
    const auto F = CORE_RESOLUTION_FIXED, S = CORE_RESOLUTION_SCALED;
    Expect("fixed 1024x768 on 2560x1440", 2560, 1440, F, 1024, 768, 0, 1024, 768, 100, false);
    Expect("fixed 1280x1024 on 2560x1440", 2560, 1440, F, 1280, 1024, 0, 1280, 1024, 100, false);
    Expect("fixed 2560x1080 on 2560x1440", 2560, 1440, F, 2560, 1080, 0, 2560, 1080, 100, false);
    Expect("fixed 2557x1440: the width made even", 2560, 1440, F, 2557, 1440, 0, 2556, 1440, 100, false);
    Expect("fixed 1025x768: the width made even", 2560, 1440, F, 1025, 768, 0, 1024, 768, 100, false);
    Expect("fixed 800x600 raised to the minimum", 2560, 1440, F, 800, 600, 0, 1024, 768, 100, true);
    Expect("auto on 1920x1080", 1920, 1080, S, 0, 0, 0, 1920, 1080, 100, false);
    Expect("auto on 2560x1440 (exactly 1080 high)", 2560, 1440, S, 0, 0, 0, 1920, 1080, 133, false);
    Expect("auto on 3440x1440 (ultrawide)", 3440, 1440, S, 0, 0, 0, 2580, 1080, 133, false);
    Expect("auto on 2560x1600", 2560, 1600, S, 0, 0, 0, 1728, 1080, 148, false);
    Expect("auto on 1080x1920 (portrait: too narrow)", 1080, 1920, S, 0, 0, 0, 1080, 1920, 100, false);
    Expect("auto on 3840x2160", 3840, 2160, S, 0, 0, 0, 1920, 1080, 200, false);
    Expect("100% on 3840x2160 (offline)", 3840, 2160, S, 0, 0, 100, 3840, 2160, 100, false);
    Expect("125% on 3840x2160", 3840, 2160, S, 0, 0, 125, 3072, 1728, 125, false);
    Expect("250% on 3840x2160 (the largest scale fits)", 3840, 2160, S, 0, 0, 250, 1536, 864, 250, false);
    Expect("auto on 1920x1200", 1920, 1200, S, 0, 0, 0, 1728, 1080, 111, false);
    Expect("auto on 2560x1080 (ultrawide)", 2560, 1080, S, 0, 0, 0, 2560, 1080, 100, false);
    Expect("150% on 2560x1440", 2560, 1440, S, 0, 0, 150, 1706, 960, 150, false);
    Expect("250% on 2560x1440 lowered to 185%", 2560, 1440, S, 0, 0, 250, 1382, 778, 185, true);
    Expect("100% on 1280x720 (screen below the minimum)", 1280, 720, S, 0, 0, 100, 1280, 768, 100, true);
    // The games' smallest city screen, 1024 x 720 (the sidebar gives the rows below 768).
    auto Low = [](const char *what, int nw, int nh, core_resolution_kind kind, int fw, int fh, int scale, int w, int h,
                  int percent, bool limited) {
        const core::display::LogicalSize r =
            core::display::ChooseLogicalSize(nw, nh, kind, fw, fh, scale, 1024, 720);
        const bool ok = r.w == w && r.h == h && r.scale_percent == percent && r.limited == limited;
        std::printf("%-60s %s (%dx%d, %d%%)\n", what, ok ? "ok" : "FAILED", r.w, r.h, r.scale_percent);
        g_failures += ok ? 0 : 1;
    };
    // The window: asked for, or three quarters of the work area and then never lower than the game's own size.
    using core::display::WindowSide;
    const bool sides = WindowSide(0, 1392, 768, 720) == 1044 && WindowSide(0, 1020, 768, 720) == 768 &&
                       WindowSide(0, 860, 768, 720) == 768 && WindowSide(720, 1392, 768, 720) == 720 &&
                       WindowSide(735, 1392, 768, 720) == 735 && WindowSide(600, 1392, 768, 720) == 720 &&
                       WindowSide(900, 1392, 768, 720) == 900;
    std::printf("%-52s %s\n", "the window's height: automatic at least 768, asked at least 720", sides ? "ok" : "FAILED");
    g_failures += sides ? 0 : 1;
    // A remembered place of the window: its title bar (31 px high, 1040 wide) must be reachable on a monitor.
    using core::display::Area;
    using core::display::TitleReachable;
    const Area main{0, 0, 2560, 1392}, left{-1920, 200, 0, 1240}, above{300, -1080, 2220, -40}, large{0, 0, 3840, 2092};
    const auto bar = [](long x, long y, long h) { return Area{x, y, x + 1040, y + h}; };
    const auto Reach = [](const char *what, const Area &title, const std::vector<Area> &on, bool want) {
        const bool ok = TitleReachable(title, on.data(), static_cast<int>(on.size())) == want;
        std::printf("%-60s %s\n", what, ok ? "ok" : "FAILED");
        g_failures += ok ? 0 : 1;
    };
    Reach("window: on the main monitor", bar(400, 100, 31), {main}, true);
    Reach("window: at its left edge (-8, the invisible border)", bar(-8, 0, 31), {main}, true);
    Reach("window: on a monitor to the left", bar(-1500, 300, 31), {main, left}, true);
    Reach("window: ... which is gone", bar(-1500, 300, 31), {main}, false);
    Reach("window: on a monitor above", bar(500, -900, 31), {main, above}, true);
    Reach("window: ... which is gone", bar(500, -900, 31), {main}, false);
    Reach("window: on a second monitor to the right, gone", bar(3000, 100, 31), {main}, false);
    Reach("window: 20 px of it left on the screen", bar(2540, 100, 31), {main}, false);
    Reach("window: 186 px of it left on the screen", bar(2374, 100, 31), {main}, true);
    Reach("window: ... 185", bar(2375, 100, 31), {main}, false);
    Reach("window: 186 px left on the screen at 200%, a bar of 62", bar(3654, 100, 62), {large}, false);
    Reach("window: the bar above the screen", bar(400, -31, 31), {main}, false);
    Reach("window: half of the bar above the screen", bar(400, -15, 31), {main}, true);
    Reach("window: more than half of the bar above it", bar(400, -16, 31), {main}, false);
    Reach("window: the bar behind the taskbar", bar(400, 1395, 31), {main}, false);
    Reach("window: below a screen that is lower now", bar(400, 1100, 31), {{0, 0, 1920, 1032}}, false);
    Reach("window: across two monitors", bar(-500, 300, 31), {main, left}, true);
    Low("1024x720: 200% on 2560x1440", 2560, 1440, S, 0, 0, 200, 1280, 720, 200, false);
    Low("1024x720: 205% on 2560x1440 lowered to 200%", 2560, 1440, S, 0, 0, 205, 1280, 720, 200, true);
    Low("1024x720: 300% on 3840x2160", 3840, 2160, S, 0, 0, 300, 1280, 720, 300, false);
    Low("1024x720: 300% on 5120x2880 (the largest scale)", 5120, 2880, S, 0, 0, 300, 1706, 960, 300, false);
    Low("1024x720: 150% on 1920x1080", 1920, 1080, S, 0, 0, 150, 1280, 720, 150, false);
    Low("1024x720: 155% on 1920x1080 lowered to 150%", 1920, 1080, S, 0, 0, 155, 1280, 720, 150, true);
    Low("1024x720: 100% on 1280x720", 1280, 720, S, 0, 0, 100, 1280, 720, 100, false);
    Low("1024x720: 200% on 3440x1440", 3440, 1440, S, 0, 0, 200, 1720, 720, 200, false);
    Low("1024x720: 200% on 1600x1200 lowered to 155% (the width)", 1600, 1200, S, 0, 0, 200, 1032, 774, 155, true);
    Low("1024x720: fixed 1280x720", 2560, 1440, F, 1280, 720, 0, 1280, 720, 100, false);
    Low("1024x720: fixed 800x600 raised", 2560, 1440, F, 800, 600, 0, 1024, 720, 100, true);
    Low("1024x720: auto on 2560x1440 as before", 2560, 1440, S, 0, 0, 0, 1920, 1080, 133, false);
    Low("1024x720: auto on 1920x1080 as before", 1920, 1080, S, 0, 0, 0, 1920, 1080, 100, false);
    Low("1024x720: 135% on 1920x1080 as before", 1920, 1080, S, 0, 0, 135, 1422, 800, 135, false);
    Expect("auto on 1024x768", 1024, 768, S, 0, 0, 0, 1024, 768, 100, false);
    std::printf("RESULT: %s (%d failure(s))\n", g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
