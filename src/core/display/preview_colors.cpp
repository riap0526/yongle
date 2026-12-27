#include "core/display/preview_colors.h"

#include "core/log.h"
#include "core/settings/settings.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <vector>

namespace core::display::preview_colors {
namespace {

bool g_on = false;
// The preview is being drawn. The game's code below can be left without returning here (a guard of ours around the whole city
// gives the drawing up, or an exception of the game's own is caught further up), and nothing of ours runs then, no destructor
// either: so this is also cleared whenever the game starts to draw the city (Ground_detour). The same for a picture that was
// left half way (g_unfinished): the mask the game had is put back there, if the guard around our drawing did not do it at once.
bool g_inPreview = false;
bool g_unfinished = false;
WORD g_unfinishedMask = 0;
const Layout *g_layout = nullptr; // the game's (one DLL serves one game)
std::vector<WORD> g_kept;         // the pixels kept between the two drawings (the memory stays: a preview is drawn every frame)
RECT g_keptAt{};                  // where they are from while the buffer shows something else (empty: nowhere)
bool g_logged = false;

using Void_fn = void(__cdecl *)();
// __thiscall reached as __fastcall: ecx = the image manager, edx unused, the rest on the stack, the callee cleans.
using Draw6_fn = int(__fastcall *)(void *, void *, int, int, int, int, int, int);
using Draw3_fn = int(__fastcall *)(void *, void *, int, int, int);
using Tint_fn = int(__fastcall *)(void *, void *, int, int, int, int);
using ImageSize_fn = int(__fastcall *)(void *, void *, int, int *, int *);
using Ground_fn = int(__cdecl *)(int);
Void_fn o_Preview, o_Markers;
Ground_fn o_Ground;
Draw6_fn o_Draw;
Draw3_fn o_DrawTop, o_DrawTopMirrored, o_DrawMirrored;
Tint_fn o_Tint;

struct Rgb {
    int r, g, b;
};
// The sky blue and the orange of Okabe and Ito's set for color blindness, and a dark gray. The marked tiles: the blue at
// kMarkedBlue percent and a light gray; each differs about as much from the tiles around it as from the other state's (so a
// marked tile that can be built is not taken for one that can't), with each kind of color blindness simulated.
constexpr Rgb kBlue{86, 180, 233}, kOrange{230, 159, 0}, kGray{40, 40, 40}, kLightGray{140, 140, 140};
constexpr int kMarkedBlue = 55;

// The color scaled by a pixel's brightness (0..255): from 0.35 of it for black to 1.25 for white.
constexpr WORD Scaled(const Rgb &c, int light, int percent = 100)
{
    const int k = 350 * 255 + 900 * light;
    int v[3] = {c.r, c.g, c.b};
    for (int &x : v) {
        x = x * k / 255000;
        x = x > 255 ? 255 : x;
        x = x * percent / 100;
    }
    return static_cast<WORD>(((v[0] >> 3) << 11) | ((v[1] >> 2) << 5) | (v[2] >> 3));
}

struct Tables {
    WORD good[256], poor[256], poorDark[256], blocked[256], goodMarked[256], blockedMarked[256];
    constexpr Tables() : good(), poor(), poorDark(), blocked(), goodMarked(), blockedMarked()
    {
        for (int i = 0; i < 256; ++i) {
            good[i] = Scaled(kBlue, i);
            poor[i] = Scaled(kOrange, i);
            poorDark[i] = Scaled(kOrange, i, 50);
            blocked[i] = Scaled(kGray, i);
            goodMarked[i] = Scaled(kBlue, i, kMarkedBlue);
            blockedMarked[i] = Scaled(kLightGray, i);
        }
    }
};
constexpr Tables kTables;

// One call of a drawing function: run(context, mask) calls the game's own function and gives its result. mask is for the
// tint-only function (its argument); the others read the game's variable.
struct Call {
    int (*run)(void *context, WORD mask);
    void *context;
    int image, x, y;
};

struct Work {
    const Layout *l;
    const Call *c;
    core::diag::Restore *undo;
    WORD mask;
    bool tint; // the tint-only function: the mask is its argument, nothing is drawn first
    int result;
};

WORD *PixelAt(const Layout &l, int x, int y)
{
    return reinterpret_cast<WORD *>(*l.buffer + static_cast<ptrdiff_t>(y) * *l.pitch) + x;
}

void Run(void *p)
{
    Work &w = *static_cast<Work *>(p);
    const Layout &l = *w.l;
    const Call &c = *w.c;
    WORD mask = w.mask;
    int width = 0, height = 0;
    if (!w.tint) {
        w.undo->Save(l.mask.ptr());
        g_unfinishedMask = mask;
        g_unfinished = true;
        if (l.resolve && (mask == kMaskGreen || mask == kMaskGreen2)) {
            mask = l.resolve(mask);
        }
    }
    const State state = StateOf(mask);
    if (state == State::None) { // the game made another mask of it: its own drawing
        *l.mask = mask;
        w.result = c.run(c.context, mask);
        return;
    }
    core::site::Function<ImageSize_fn>(l.imageSize)(core::site::At<void>(l.imageManager), nullptr, c.image, &width,
                                                    &height);
    if (!w.tint) { // first the picture in its own colors
        *l.mask = 0;
        w.result = c.run(c.context, 0);
        width = std::max<int>(width, *l.imageWidth); // a picture can be drawn from another record than its own
        height = std::max<int>(height, *l.imageHeight);
    }
    const RECT r = Reach(c.x, c.y, width, height, {*l.clipLeft, *l.clipTop, *l.clipRight, *l.clipBottom});
    const int cols = r.right - r.left, rows = r.bottom - r.top;
    if (cols > 0 && rows > 0) {
        const size_t n = static_cast<size_t>(cols);
        g_kept.resize(n * rows);
        for (int y = 0; y < rows; ++y) {
            std::memcpy(&g_kept[y * n], PixelAt(l, r.left, r.top + y), n * 2);
        }
        g_keptAt = r;
        for (int y = 0; y < rows; ++y) {
            std::memset(PixelAt(l, r.left, r.top + y), 0xff, n * 2);
        }
        if (!w.tint) {
            *l.mask = 1;
        }
        const int second = c.run(c.context, 1); // then: 0 or 1 where the game tints
        w.result = w.tint ? second : w.result;
        // A picture that the game does not tint can have black pixels of its own; then no other pixel is black here.
        bool tinted = w.tint;
        for (int y = 0; y < rows && !tinted; ++y) {
            const WORD *at = PixelAt(l, r.left, r.top + y);
            const WORD *kept = &g_kept[y * n];
            for (int x = 0; x < cols && !tinted; ++x) {
                tinted = at[x] <= 1 && kept[x] > 1;
            }
        }
        for (int y = 0; y < rows; ++y) {
            WORD *at = PixelAt(l, r.left, r.top + y);
            const WORD *kept = &g_kept[y * n];
            for (int x = 0; x < cols; ++x) {
                at[x] = tinted && at[x] <= 1 ? Recolor(kept[x], state, r.left + x, r.top + y) : kept[x];
            }
        }
        g_keptAt = {};
        if (!g_logged) {
            g_logged = true;
            core_log("%s: colorblind mode: the first preview in our colors (image %d, %d x %d, mask 0x%04x)", l.log,
                     c.image, width, height, mask);
        }
    }
    else if (w.tint) {
        w.result = c.run(c.context, mask); // outside the clip: for its result
    }
    if (!w.tint) {
        *l.mask = mask; // as the game's function leaves it
    }
}

int Draw(const Layout &l, const Call &c, WORD mask, bool tint)
{
    core::diag::Restore undo;
    Work w{&l, &c, &undo, mask, tint, 0};
    const bool drawn = core::diag::Guarded(*l.feature, &Run, &w, &undo);
    g_unfinished = false; // done, or put back by the guard
    if (drawn) {
        return w.result;
    }
    // Switched off now. The pixels as they were, then the game's own drawing (its mask is back already).
    const size_t n = static_cast<size_t>(g_keptAt.right - g_keptAt.left);
    for (int y = g_keptAt.top; y < g_keptAt.bottom; ++y) {
        std::memcpy(PixelAt(l, g_keptAt.left, y), &g_kept[(y - g_keptAt.top) * n], n * 2);
    }
    g_keptAt = {};
    return c.run(c.context, mask);
}

// A mask in the preview that we do not know keeps the game's color: once per value in the log.
void LogUnknown(const Layout &l, WORD mask)
{
    static WORD seen[8];
    static int count = 0;
    if (count == 8 || std::find(seen, seen + count, mask) != seen + count) {
        return;
    }
    seen[count++] = mask;
    core_log("%s: colorblind mode: the mask 0x%04x in the preview is not known: the game's own color", l.log, mask);
}

// The state of a mask here and now: None outside the preview, with the setting off or after a fault.
State Wanted(const Layout &l, WORD mask)
{
    if (!g_on || !g_inPreview || !core::diag::Enabled(*l.feature)) {
        return State::None;
    }
    const State state = StateOf(mask);
    if (state == State::None && mask != 0) {
        LogUnknown(l, mask);
    }
    return state;
}

int DrawPicture(const Call &c)
{
    const Layout &l = *g_layout;
    const WORD mask = *l.mask;
    return Wanted(l, mask) == State::None ? c.run(c.context, mask) : Draw(l, c, mask, false);
}

void RunPreview(Void_fn original)
{
    g_inPreview = true;
    original();
    g_inPreview = false;
}

void __cdecl Preview_detour()
{
    RunPreview(o_Preview);
}

void __cdecl Markers_detour()
{
    RunPreview(o_Markers);
}

// The first thing the game draws of the city, before the marks and the preview.
int __cdecl Ground_detour(int kind)
{
    g_inPreview = false;
    if (g_unfinished) {
        g_unfinished = false;
        g_keptAt = {}; // the whole city is drawn again now
        *g_layout->mask = g_unfinishedMask;
        core_log("%s: colorblind mode: a preview was left half way; the game's tint mask put back (0x%04x)", g_layout->log,
                 g_unfinishedMask);
    }
    return o_Ground(kind);
}

int __fastcall Draw_detour(void *self, void *, int image, int x, int y, int a, int b, int c)
{
    struct Args {
        void *self;
        int image, x, y, a, b, c;
    } args{self, image, x, y, a, b, c};
    return DrawPicture({[](void *p, WORD) {
                            const Args &g = *static_cast<Args *>(p);
                            return o_Draw(g.self, nullptr, g.image, g.x, g.y, g.a, g.b, g.c);
                        },
                        &args, image, x, y});
}

int Draw3(Draw3_fn original, void *self, int image, int x, int y)
{
    struct Args {
        Draw3_fn original;
        void *self;
        int image, x, y;
    } args{original, self, image, x, y};
    return DrawPicture({[](void *p, WORD) {
                            const Args &g = *static_cast<Args *>(p);
                            return g.original(g.self, nullptr, g.image, g.x, g.y);
                        },
                        &args, image, x, y});
}

int __fastcall DrawTop_detour(void *self, void *, int image, int x, int y)
{
    return Draw3(o_DrawTop, self, image, x, y);
}

int __fastcall DrawTopMirrored_detour(void *self, void *, int image, int x, int y)
{
    return Draw3(o_DrawTopMirrored, self, image, x, y);
}

int __fastcall DrawMirrored_detour(void *self, void *, int image, int x, int y)
{
    return Draw3(o_DrawMirrored, self, image, x, y);
}

int __fastcall Tint_detour(void *self, void *edx, int image, int x, int y, int mask)
{
    const WORD low = static_cast<WORD>(mask); // the game's functions use the low word only
    if (Wanted(*g_layout, low) == State::None) {
        return o_Tint(self, edx, image, x, y, mask);
    }
    struct Args {
        void *self;
        int image, x, y;
    } args{self, image, x, y};
    return Draw(*g_layout,
                {[](void *p, WORD m) {
                     const Args &g = *static_cast<Args *>(p);
                     return o_Tint(g.self, nullptr, g.image, g.x, g.y, m);
                 },
                 &args, image, x, y},
                low, true);
}

// A reason when a site does not match or a hook could not be installed (the hooks that are in then only pass on: the
// feature is off).
const char *Install(const Layout &l)
{
    const core::site::Site *const sites[] = {&l.preview,         &l.markers,      &l.draw, &l.drawTop,
                                             &l.drawTopMirrored, &l.drawMirrored, &l.tint, &l.imageSize,
                                             &l.ground,          l.resolveSite};
    for (const core::site::Site *s : sites) {
        if (s && !core::site::Matches(*s)) {
            return s->name;
        }
    }
    using core::site::Install;
    if (!Install(l.ground, &Ground_detour, o_Ground) || !Install(l.draw, &Draw_detour, o_Draw) || !Install(l.drawTop, &DrawTop_detour, o_DrawTop) ||
        !Install(l.drawTopMirrored, &DrawTopMirrored_detour, o_DrawTopMirrored) ||
        !Install(l.drawMirrored, &DrawMirrored_detour, o_DrawMirrored) || !Install(l.tint, &Tint_detour, o_Tint) ||
        !Install(l.markers, &Markers_detour, o_Markers) || !Install(l.preview, &Preview_detour, o_Preview)) {
        return "a hook could not be installed";
    }
    return nullptr;
}

bool ApplyMode(int, const char *value, bool initial)
{
    g_on = std::strcmp(value, "on") == 0;
    if (!initial && g_layout) {
        core_log("%s: colorblind mode: %s", g_layout->log, value);
    }
    return true;
}

} // namespace

State StateOf(WORD mask)
{
    switch (mask) {
    case kMaskGreen:
    case kMaskGreen2:
        return State::Good;
    case kMaskYellow:
        return State::Poor;
    case kMaskRed:
        return State::Blocked;
    case kMaskDarkGreen:
        return State::GoodMarked;
    case kMaskDarkRed:
        return State::BlockedMarked;
    default:
        return State::None;
    }
}

WORD Recolor(WORD pixel, State state, int x, int y)
{
    const int r = (pixel >> 11) * 255 / 31, g = ((pixel >> 5) & 63) * 255 / 63, b = (pixel & 31) * 255 / 31;
    const int light = (299 * r + 587 * g + 114 * b) / 1000;
    switch (state) {
    case State::Good:
        return kTables.good[light];
    case State::Poor:
        return ((x + y) & (kStripe - 1)) >= kStripe / 2 ? kTables.poorDark[light] : kTables.poor[light];
    case State::Blocked:
        return kTables.blocked[light];
    case State::GoodMarked:
        return kTables.goodMarked[light];
    case State::BlockedMarked:
        return kTables.blockedMarked[light];
    default:
        return pixel;
    }
}

RECT Reach(int x, int y, int w, int h, const RECT &clip)
{
    // A building: its ground starts at its topmost tile, (w - one tile) / 2 from its left end, and is about w / 2 high;
    // its upper part ends at most h above the ground's bottom. Other pictures: w x h from (x, y).
    if (w <= 0 || h <= 0) {
        return {};
    }
    const LONG half = w / 2 + 4;
    RECT r;
    r.left = std::max({x - half, clip.left, 0L});
    r.top = std::max({static_cast<LONG>(y - h - 4), clip.top, 0L});
    r.right = std::min(static_cast<LONG>(x + w + 4), clip.right);
    r.bottom = std::min(y + std::max(static_cast<LONG>(h), half) + 4, clip.bottom);
    return r.right > r.left && r.bottom > r.top ? r : RECT{};
}

void RegisterSettings(const char *help)
{
    static const char *const kChoices[] = {"off", "on"};
    static const char *const kLabels[] = {"off (as in the game)", "on (easier to tell apart)"};
    using core::settings::Effect;
    using core::settings::Item;
    using core::settings::Type;
    const int i = core::settings::Register(Item{"video", "colorblind_mode", "Colorblind mode", help, Type::Choice, "off",
                                                Effect::Live, true, true, 0, 0, 0, nullptr, kChoices, kLabels, 2});
    core::settings::OnChange(i, &ApplyMode);
}

void Attach(const Layout &l)
{
    g_layout = &l; // before the hooks: their detours use it
    if (const char *why = Install(l)) {
        core_log("%s: colorblind mode: not installed, the game's own preview colors (%s)", l.log, why);
        core::diag::Disable(*l.feature, why);
        return;
    }
    core_log("%s: colorblind mode: installed (now %s)", l.log, g_on ? "on" : "off");
}

} // namespace core::display::preview_colors
