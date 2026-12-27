// Offline test of core/ui/map_right_click's rule (no DLL, no game): every sequence of four input passes (the map screen
// or another, the right button going down, let go or neither, a selection or none, the mouse on the map, beside it or
// elsewhere) against the rule written another way: by looking back from the release for its press. The game layers'
// own tests (test_restore's scenario map_right_click) run it with the games' variables, map and screens.
#include "core/ui/map_right_click.h"

#include <cstdio>

namespace mrc = core::ui::map_right_click;

namespace {

constexpr int kPasses = 4;

mrc::Pass Make(int n) // 0 .. 35
{
    static constexpr mrc::Place places[] = {mrc::Place::Elsewhere, mrc::Place::OnMap, mrc::Place::BesideMap};
    const int event = n % 3;
    return mrc::Pass{n / 18 % 2 == 1, event == 1, event == 2, n / 9 % 2 == 1, places[n / 3 % 3]};
}

// Does the release in pass i leave the map? Its press is the nearest pass before it with either edge; the map was the
// screen in every pass between; the press was where letting go leaves, and so is the release.
bool Leaves(const mrc::Pass *p, int i)
{
    if (!p[i].released || !p[i].mapScreen || p[i].place == mrc::Place::Elsewhere ||
        (p[i].place == mrc::Place::OnMap && p[i].selected)) {
        return false;
    }
    for (int k = i - 1; k >= 0; --k) {
        if (!p[k].mapScreen || p[k].released) {
            return false;
        }
        if (p[k].pressed) {
            return p[k].place == mrc::Place::BesideMap || (p[k].place == mrc::Place::OnMap && !p[k].selected);
        }
    }
    return false; // no press seen: a release the map had no part in
}

} // namespace

int main()
{
    long sequences = 0, wrong = 0, left = 0;
    int n[kPasses] = {};
    for (;;) {
        mrc::Pass p[kPasses];
        for (int i = 0; i < kPasses; ++i) {
            p[i] = Make(n[i]);
        }
        mrc::Click click;
        for (int i = 0; i < kPasses; ++i) {
            const bool got = click.Step(p[i]);
            left += got;
            if (got != Leaves(p, i) && ++wrong <= 10) {
                std::printf("  passes %d %d %d %d: pass %d: %s\n", n[0], n[1], n[2], n[3], i, got ? "left" : "stayed");
            }
        }
        ++sequences;
        int k = 0;
        while (k < kPasses && ++n[k] == 36) {
            n[k++] = 0;
        }
        if (k == kPasses) {
            break;
        }
    }
    const bool ok = wrong == 0 && sequences == 36L * 36 * 36 * 36 && left > 0;
    std::printf("%ld sequences of %d passes, the map left %ld times, %ld wrong\nRESULT: %s\n", sequences, kPasses, left,
                wrong, ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
