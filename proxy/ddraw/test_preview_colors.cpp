// Offline test of core/display/preview_colors (not the game): the building preview's colors with [video] colorblind_mode.
// Fake drawing functions with the games' calling conventions, hooked for real (MinHook on this program's own code), on a
// small drawing buffer; they draw as the games do (the picture's pixels, then AND with the mask; or the mask in the copy):
//   - the setting off, or outside the preview, or a mask that is not the preview's: the same pixels as without the hooks;
//   - on: the four masks give blue, orange with stripes and gray, as light as the picture, its black pixels too; pixels the
//     game does not draw stay; a picture drawn without tinting stays as it is, black pixels too;
//   - the green mask that the game itself turns into yellow (Emperor's feng shui), and the mask variable afterwards;
//   - mirrored pictures and the upper parts; a building's ground to the left of and below its position; the clip;
//   - the tint-only function (marked tiles) on what is drawn already; results passed on;
//   - the colors told apart with simulated color blindness (Machado, Oliveira and Fernandes 2009, severity 1.0);
//   - the preview left without returning (a jump out of it, as an exception of the game's own caught further up; a guard
//     giving the whole city's drawing up), between two pictures and half way through our second drawing: from the next
//     drawing of the city on, the game's own colors and the mask it had, and ours again in the next preview;
//   - a fault in the drawing: the mask and the pixels put back, the feature off, the game's own drawing from then on.
// Writes test_preview_colors.log. With the argument "reach": only prints Reach for a range of sizes (one line each: the size,
// then left, top, right and bottom relative to the position), for comparing another calculation of it.
#include "core/diag/guard.h"
#include "core/display/preview_colors.h"
#include "core/hook/hook.h"
#include "core/log.h"
#include "core/settings/settings.h"

#include <cmath>
#include <csetjmp>
#include <cstdio>
#include <cstring>

// The settings registry: only what preview_colors uses.
namespace core::settings {
namespace {
Apply g_apply = nullptr;
}
int Register(const Item &item)
{
    return std::strcmp(item.key, "colorblind_mode") == 0 && std::strcmp(item.defaultValue, "off") == 0 ? 0 : -1;
}
void OnChange(int index, Apply apply)
{
    if (index == 0) {
        g_apply = apply;
    }
}
} // namespace core::settings

namespace {

namespace pc = core::display::preview_colors;
using core::site::Site;
using core::site::Var;

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-86s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

void Set(const char *v)
{
    if (core::settings::g_apply) {
        core::settings::g_apply(0, v, false);
    }
}

constexpr int kW = 128, kH = 96;
constexpr WORD kGround = 0x5aa6;
// The game's variables.
WORD g_screen[kW * kH];
BYTE *g_buffer = reinterpret_cast<BYTE *>(g_screen);
int g_pitch = kW * 2, g_left = 8, g_top = 8, g_right = kW - 8, g_bottom = kH - 8;
WORD g_mask = 0;
short g_imageW = 0, g_imageH = 0;
int g_manager = 0x1234; // the image manager: an object; only its address matters
bool g_poor = false;    // what the game says of the feng shui here
void (*g_drawNow)() = nullptr; // what the preview draws
int g_calls = 0;
std::jmp_buf g_out;

enum Image { kPlain = 1, kUntinted, kTile, kFault, kJump };
constexpr int kImgW = 20, kImgH = 12;

// The picture's pixel: 0 = black, -1 = transparent.
int Source(int x, int y)
{
    return (x + y) % 7 == 0 ? -1 : (x * y) % 5 == 0 ? 0 : 0x1082 + x * 0x0821 + y * 0x0041;
}

void Put(int image, int x, int y, WORD value)
{
    if (x < g_left || x >= g_right || y < g_top || y >= g_bottom) {
        return;
    }
    WORD &at = g_screen[y * kW + x];
    if (image == kUntinted) {
        at = value;
        return;
    }
    at = value;
    if (g_mask != 0) {
        at &= g_mask;
    }
}

int DrawAt(void *self, int image, int x, int y, bool mirrored)
{
    ++g_calls;
    if (self != &g_manager) {
        return -100; // a wrong calling convention
    }
    if ((g_mask == pc::kMaskGreen || g_mask == pc::kMaskGreen2) && g_poor) {
        g_mask = pc::kMaskYellow; // the game's own replacement, before it draws
    }
    g_imageW = kImgW;
    g_imageH = kImgH;
    if (image == kTile) { // the ground of a building: its left half starts left of x, and it is drawn from y down
        for (int j = 0; j < 2 * 5; ++j) {
            for (int i = -kImgW / 2; i < kImgW; ++i) {
                Put(image, x + i, y + j, 0x8410);
            }
        }
        return 30;
    }
    for (int j = 0; j < kImgH; ++j) {
        for (int i = 0; i < kImgW; ++i) {
            const int s = Source(mirrored ? kImgW - 1 - i : i, j);
            if (s >= 0) {
                Put(image, x + i, y + j, static_cast<WORD>(s));
            }
        }
        if (image == kJump && g_mask == 1 && j == 5) {
            std::longjmp(g_out, 1); // the second drawing is left half way
        }
        if (image == kFault && g_mask == 1 && j == 5) {
            *reinterpret_cast<volatile int *>(8) = 1; // the second drawing faults half way
        }
    }
    return kImgW;
}

__attribute__((noinline)) int __fastcall GameDraw(void *self, void *, int image, int x, int y, int a, int b, int c)
{
    return DrawAt(self, image, x, y, false) + a + 10 * b + 100 * c;
}
__attribute__((noinline)) int __fastcall GameTop(void *self, void *, int image, int x, int y)
{
    return DrawAt(self, image, x, y, false) + 1000;
}
__attribute__((noinline)) int __fastcall GameTopMirrored(void *self, void *, int image, int x, int y)
{
    return DrawAt(self, image, x, y, true) + 2000;
}
__attribute__((noinline)) int __fastcall GameMirrored(void *self, void *, int image, int x, int y)
{
    return DrawAt(self, image, x, y, true) + 3000;
}
__attribute__((noinline)) int __fastcall GameTint(void *self, void *, int image, int x, int y, int mask)
{
    ++g_calls;
    if (self != &g_manager || image == 0) {
        return -100;
    }
    for (int j = 0; j < kImgH; ++j) {
        for (int i = 0; i < kImgW; ++i) {
            const int px = x + i, py = y + j;
            if (Source(i, j) >= 0 && px >= g_left && px < g_right && py >= g_top && py < g_bottom) {
                g_screen[py * kW + px] &= static_cast<WORD>(mask);
            }
        }
    }
    return 4000;
}
__attribute__((noinline)) int __fastcall GameSize(void *self, void *, int image, int *w, int *h)
{
    *w = self == &g_manager && image != 0 ? kImgW : 0;
    *h = *w ? kImgH : 0;
    return 1;
}
__attribute__((noinline)) void __cdecl GamePreview()
{
    ++g_calls;
    g_drawNow();
}
__attribute__((noinline)) int __cdecl GameGround(int kind)
{
    ++g_calls;
    return kind + 5000;
}
__attribute__((noinline)) void __cdecl GameMarkers()
{
    g_calls += 2;
    g_drawNow();
}

template <typename F> Site SiteOf(const char *name, F f)
{
    Site s{name, reinterpret_cast<DWORD>(f), {}};
    std::memcpy(s.expect, reinterpret_cast<const void *>(f), sizeof(s.expect));
    return s;
}

// Called through volatile pointers, so the compiler keeps the calls as they are written.
int (__fastcall *volatile g_draw)(void *, void *, int, int, int, int, int, int) = &GameDraw;
int (__fastcall *volatile g_topFn)(void *, void *, int, int, int) = &GameTop;
int (__fastcall *volatile g_topMirroredFn)(void *, void *, int, int, int) = &GameTopMirrored;
int (__fastcall *volatile g_mirroredFn)(void *, void *, int, int, int) = &GameMirrored;
int (__fastcall *volatile g_tintFn)(void *, void *, int, int, int, int) = &GameTint;
void (__cdecl *volatile g_previewFn)() = &GamePreview;
void (__cdecl *volatile g_markersFn)() = &GameMarkers;
int (__cdecl *volatile g_groundFn)(int) = &GameGround;

core::diag::Feature g_feature{"colorblind mode (test)"};

void Clear()
{
    for (int i = 0; i < kW * kH; ++i) {
        g_screen[i] = static_cast<WORD>(kGround + i % 3);
    }
}

// One case: which function, image, position and mask; drawn inside the preview.
struct Case {
    int fn; // 0 draw, 1 top, 2 top mirrored, 3 mirrored, 4 tint only
    int image, x, y;
    WORD mask;
} g_case;
int g_result;

void DrawCase()
{
    const Case &c = g_case;
    g_mask = c.fn == 4 ? 0 : c.mask;
    switch (c.fn) {
    case 0:
        g_result = g_draw(&g_manager, nullptr, c.image, c.x, c.y, 1, 2, 3);
        break;
    case 1:
        g_result = g_topFn(&g_manager, nullptr, c.image, c.x, c.y);
        break;
    case 2:
        g_result = g_topMirroredFn(&g_manager, nullptr, c.image, c.x, c.y);
        break;
    case 3:
        g_result = g_mirroredFn(&g_manager, nullptr, c.image, c.x, c.y);
        break;
    default:
        g_result = g_tintFn(&g_manager, nullptr, c.image, c.x, c.y, static_cast<short>(c.mask));
    }
}

struct Shot {
    WORD px[kW * kH];
    int result;
    WORD mask;
};

void Take(Shot *s, const Case &c, bool preview, bool markers = false)
{
    Clear();
    g_case = c;
    g_drawNow = &DrawCase;
    if (!preview) {
        DrawCase();
    }
    else if (markers) {
        g_markersFn();
    }
    else {
        g_previewFn();
    }
    std::memcpy(s->px, g_screen, sizeof(g_screen));
    s->result = g_result;
    s->mask = g_mask;
}

// Ways to leave the preview without returning to its detour.
int g_leave = 0; // 1: jump out of it; 2: a fault in it (the guard around the city gives it up); 3: out of our second drawing
core::diag::Feature g_cityFeature{"the city around the preview (test)"};

void Leave()
{
    if (g_leave == 1) {
        std::longjmp(g_out, 1);
    }
    if (g_leave == 2) {
        *reinterpret_cast<volatile int *>(8) = 1;
    }
    if (g_leave == 3) {
        g_case = {0, kJump, 40, 40, pc::kMaskGreen};
        DrawCase();
    }
}

bool Same(const Shot &a, const Shot &b)
{
    return a.result == b.result && a.mask == b.mask && std::memcmp(a.px, b.px, sizeof(a.px)) == 0;
}

// The expected picture in our colors: where the original's tinted drawing (o) is what the mask leaves of the untinted one
// (u) and the game drew there, our color; else the untinted one.
bool Ours(const Case &c, pc::State state, const char *what)
{
    static Shot plain, ours, off;
    Set("off");
    Case bare = c;
    bare.mask = c.fn == 4 ? 0xffff : 0;
    Take(&plain, bare, true);
    Take(&off, c, true);
    Set("on");
    Take(&ours, c, true);
    bool ok = ours.result == off.result && ours.mask == off.mask;
    int recolored = 0;
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            bool drawn = x >= g_left && x < g_right && y >= g_top && y < g_bottom;
            const int i = x - c.x, j = y - c.y;
            if (c.image == kTile) {
                drawn = drawn && i >= -kImgW / 2 && i < kImgW && j >= 0 && j < 10;
            }
            else {
                drawn = drawn && i >= 0 && i < kImgW && j >= 0 && j < kImgH &&
                        Source(c.fn == 2 || c.fn == 3 ? kImgW - 1 - i : i, j) >= 0;
            }
            const WORD u = plain.px[y * kW + x];
            ok = ok && ours.px[y * kW + x] == (drawn ? pc::Recolor(u, state, x, y) : u);
            recolored += drawn;
        }
    }
    Check(ok && recolored > 0, what);
    return ok;
}

// CIE76 of two of our colors as a simulated color-blind eye sees them.
double Lin(double c)
{
    c /= 255;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

void Lab(WORD px, const double m[9], double out[3])
{
    const double rgb[3] = {Lin((px >> 11) * 255 / 31), Lin(((px >> 5) & 63) * 255 / 63), Lin((px & 31) * 255 / 31)};
    double s[3];
    for (int i = 0; i < 3; ++i) {
        s[i] = m[3 * i] * rgb[0] + m[3 * i + 1] * rgb[1] + m[3 * i + 2] * rgb[2];
        s[i] = s[i] < 0 ? 0 : s[i] > 1 ? 1 : s[i];
    }
    const double xyz[3] = {(0.4124 * s[0] + 0.3576 * s[1] + 0.1805 * s[2]) / 0.95047,
                           0.2126 * s[0] + 0.7152 * s[1] + 0.0722 * s[2],
                           (0.0193 * s[0] + 0.1192 * s[1] + 0.9505 * s[2]) / 1.08883};
    double f[3];
    for (int i = 0; i < 3; ++i) {
        f[i] = xyz[i] > 0.008856 ? std::cbrt(xyz[i]) : 7.787 * xyz[i] + 16.0 / 116;
    }
    out[0] = 116 * f[1] - 16;
    out[1] = 500 * (f[0] - f[1]);
    out[2] = 200 * (f[1] - f[2]);
}

void CheckColors()
{
    static const struct {
        const char *name;
        double m[9];
    } kEyes[] = {
        {"usual sight", {1, 0, 0, 0, 1, 0, 0, 0, 1}},
        {"protan", {0.152286, 1.052583, -0.204868, 0.114503, 0.786281, 0.099216, -0.003882, -0.048116, 1.051998}},
        {"deutan", {0.367322, 0.860646, -0.227968, 0.280085, 0.672501, 0.047413, -0.011820, 0.042940, 0.968881}},
        {"tritan", {1.255528, -0.076749, -0.178779, -0.078411, 0.930809, 0.147602, 0.004733, 0.691367, 0.303900}},
    };
    const WORD mid = 0x8410; // a middle gray
    const WORD px[3] = {pc::Recolor(mid, pc::State::Good, 0, 0), pc::Recolor(mid, pc::State::Poor, 0, 0),
                        pc::Recolor(mid, pc::State::Blocked, 0, 0)};
    const WORD marked[2] = {pc::Recolor(mid, pc::State::GoodMarked, 0, 0),
                            pc::Recolor(mid, pc::State::BlockedMarked, 0, 0)};
    for (const auto &eye : kEyes) {
        double lab[3][3], least = 1e9;
        for (int i = 0; i < 3; ++i) {
            Lab(px[i], eye.m, lab[i]);
        }
        for (int i = 0; i < 3; ++i) {
            for (int j = i + 1; j < 3; ++j) {
                const double d = std::sqrt(std::pow(lab[i][0] - lab[j][0], 2) + std::pow(lab[i][1] - lab[j][1], 2) +
                                           std::pow(lab[i][2] - lab[j][2], 2));
                least = d < least ? d : least;
            }
        }
        char what[96];
        std::snprintf(what, sizeof(what), "the three colors differ for %s (the least difference: %.0f)", eye.name, least);
        Check(least > 30, what);
        double m[2][3], leastMarked = 1e9;
        for (int i = 0; i < 2; ++i) {
            Lab(marked[i], eye.m, m[i]);
            for (int j : {0, 2}) { // the tile around it and the other state's
                leastMarked = std::fmin(leastMarked, std::sqrt(std::pow(m[i][0] - lab[j][0], 2) +
                                                               std::pow(m[i][1] - lab[j][1], 2) +
                                                               std::pow(m[i][2] - lab[j][2], 2)));
            }
        }
        std::snprintf(what, sizeof(what), "the marked tiles differ from both for %s (the least difference: %.0f)",
                      eye.name, leastMarked);
        Check(leastMarked > 20, what);
    }
    int change = 0;
    for (int x = 1; x <= 64; ++x) {
        change += pc::Recolor(mid, pc::State::Poor, x, 5) != pc::Recolor(mid, pc::State::Poor, x - 1, 5);
    }
    Check(change == 8 && pc::Recolor(mid, pc::State::Poor, 0, 5) == pc::Recolor(mid, pc::State::Poor, 5, 0),
          "orange: diagonal stripes, 16 pixels from one to the next");
    Check(pc::Recolor(mid, pc::State::None, 3, 3) == mid, "no state: the game's pixel");
    Check(pc::Recolor(0xffff, pc::State::Good, 0, 0) != pc::Recolor(0x2104, pc::State::Good, 0, 0),
          "a lighter pixel of the picture is a lighter one of ours");
}

} // namespace

int main(int argc, char **argv)
{
    if (argc > 1 && std::strcmp(argv[1], "reach") == 0) {
        constexpr int kAt = 20000; // far from the clip's edges
        for (int w = -1; w <= 620; ++w) {
            for (int h = -1; h <= 900; h += h < 40 ? 1 : 7) {
                const RECT r = pc::Reach(kAt, kAt, w, h, {0, 0, 2 * kAt, 2 * kAt});
                const bool none = r.right <= r.left;
                std::printf("%d %d %ld %ld %ld %ld\n", w, h, none ? 0 : r.left - kAt, none ? 0 : r.top - kAt,
                            none ? 0 : r.right - kAt, none ? 0 : r.bottom - kAt);
            }
        }
        return 0;
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    DeleteFileA("test_preview_colors.log");
    core_log_open(GetModuleHandleW(nullptr), "test_preview_colors.log");
    core::diag::InstallExceptionLog();
    pc::RegisterSettings("help");
    Check(core::settings::g_apply != nullptr, "the setting registered with its change callback, default off");
    CheckColors();

    static Shot before, after;
    const Case kCases[] = {
        {0, kPlain, 40, 40, pc::kMaskGreen},  {0, kPlain, 40, 40, pc::kMaskGreen2}, {0, kPlain, 40, 40, pc::kMaskRed},
        {0, kPlain, 40, 40, pc::kMaskYellow}, {1, kPlain, 2, 40, pc::kMaskGreen},   {2, kPlain, 40, 2, pc::kMaskGreen},
        {3, kPlain, 112, 84, pc::kMaskGreen}, {4, kPlain, 40, 40, pc::kMaskRed},    {0, kTile, 40, 40, pc::kMaskGreen},
        {0, kUntinted, 40, 40, pc::kMaskRed}, {0, kPlain, 40, 40, 0x1234},          {4, kPlain, 40, 40, 0x1234},
        {0, kPlain, 40, 40, 0},
    };
    constexpr int kCount = sizeof(kCases) / sizeof(kCases[0]);
    static Shot original[kCount], originalPoor[kCount];
    for (int poor = 0; poor < 2; ++poor) {
        g_poor = poor != 0;
        for (int i = 0; i < kCount; ++i) {
            Take(poor ? &originalPoor[i] : &original[i], kCases[i], true);
        }
    }
    g_poor = false;

    static const pc::Layout kLayout{"test",
                                    &g_feature,
                                    SiteOf("preview", &GamePreview),
                                    SiteOf("markers", &GameMarkers),
                                    SiteOf("ground", &GameGround),
                                    SiteOf("draw", &GameDraw),
                                    SiteOf("top", &GameTop),
                                    SiteOf("top_mirrored", &GameTopMirrored),
                                    SiteOf("mirrored", &GameMirrored),
                                    SiteOf("tint", &GameTint),
                                    SiteOf("size", &GameSize),
                                    reinterpret_cast<DWORD>(&g_manager),
                                    Var<WORD>{reinterpret_cast<DWORD>(&g_mask)},
                                    Var<BYTE *>{reinterpret_cast<DWORD>(&g_buffer)},
                                    Var<int>{reinterpret_cast<DWORD>(&g_pitch)},
                                    Var<int>{reinterpret_cast<DWORD>(&g_left)},
                                    Var<int>{reinterpret_cast<DWORD>(&g_top)},
                                    Var<int>{reinterpret_cast<DWORD>(&g_right)},
                                    Var<int>{reinterpret_cast<DWORD>(&g_bottom)},
                                    Var<short>{reinterpret_cast<DWORD>(&g_imageW)},
                                    Var<short>{reinterpret_cast<DWORD>(&g_imageH)},
                                    nullptr,
                                    [](WORD mask) { return g_poor ? pc::kMaskYellow : mask; }};
    pc::Attach(kLayout);
    Check(core::diag::Enabled(g_feature), "all the hooks installed");

    bool off = true, outside = true;
    for (int poor = 0; poor < 2; ++poor) {
        g_poor = poor != 0;
        for (int i = 0; i < kCount; ++i) {
            Set("off");
            Take(&after, kCases[i], true);
            off = off && Same(after, poor ? originalPoor[i] : original[i]);
            Set("on");
            Take(&after, kCases[i], false);
            outside = outside && Same(after, poor ? originalPoor[i] : original[i]);
        }
    }
    g_poor = false;
    Check(off, "off: every pixel, the results and the mask as without the hooks");
    Check(outside, "on, outside the preview: the same");
    Take(&after, kCases[10], true);
    Take(&before, kCases[11], true);
    Check(Same(after, original[10]) && Same(before, original[11]), "on, a mask that is not the preview's: the same");
    Take(&after, kCases[12], true);
    Check(Same(after, original[12]), "on, no mask: the same");

    Ours({0, kPlain, 40, 40, pc::kMaskGreen}, pc::State::Good, "on: green is blue (black pixels of the picture too)");
    Ours({0, kPlain, 40, 40, pc::kMaskGreen2}, pc::State::Good, "on: the other green is blue");
    Ours({0, kPlain, 40, 40, pc::kMaskYellow}, pc::State::Poor, "on: yellow is orange with stripes");
    Ours({0, kPlain, 40, 40, pc::kMaskRed}, pc::State::Blocked, "on: red is dark gray");
    g_poor = true;
    Ours({0, kPlain, 40, 40, pc::kMaskGreen}, pc::State::Poor,
         "on: the green that the game makes yellow is orange, the mask left as the game leaves it");
    g_poor = false;
    Ours({1, kPlain, 2, 40, pc::kMaskGreen}, pc::State::Good, "on: an upper part cut by the clip's left");
    Ours({2, kPlain, 40, 2, pc::kMaskGreen}, pc::State::Good, "on: a mirrored upper part cut by the clip's top");
    Ours({3, kPlain, 112, 84, pc::kMaskGreen}, pc::State::Good, "on: a mirrored picture cut by the right and the bottom");
    Ours({0, kTile, 40, 40, pc::kMaskGreen}, pc::State::Good, "on: a building's ground, left of and below its position");
    Ours({4, kPlain, 40, 40, pc::kMaskGreen}, pc::State::Good, "on: a marked tile that is fine is blue");
    Ours({4, kPlain, 40, 40, pc::kMaskRed}, pc::State::Blocked, "on: a marked tile in the way is dark gray");
    Ours({4, kPlain, 40, 40, pc::kMaskDarkGreen}, pc::State::GoodMarked, "on: a monument's marked tile is darker blue");
    Ours({4, kPlain, 40, 40, pc::kMaskDarkRed}, pc::State::BlockedMarked,
         "on: a marked tile where it can't be built is light gray");
    Take(&after, kCases[9], true);
    Check(Same(after, original[9]), "on: a picture the game does not tint stays as it is");
    Take(&after, {4, kPlain, 200, 200, pc::kMaskRed}, true);
    Check(after.result == 4000, "on: a tile outside the clip: the game's own result");
    Take(&after, {4, kPlain, 40, 40, pc::kMaskRed}, true, true);
    Take(&before, {4, kPlain, 40, 40, pc::kMaskRed}, true);
    Check(std::memcmp(after.px, before.px, sizeof(after.px)) == 0 && !Same(after, original[7]),
          "on: the area tools' marks have our colors too");

    // The preview left without returning. The original's pixels of the case drawn after it are in original[0].
    static const char *const kLeft[] = {"left by a jump", "given up by a guard around the city",
                                        "left half way through our second drawing"};
    for (g_leave = 1; g_leave <= 3; ++g_leave) {
        g_drawNow = &Leave;
        if (g_leave == 2) {
            core::diag::Guarded(g_cityFeature, [](void *) { g_previewFn(); }, nullptr);
        }
        else if (setjmp(g_out) == 0) {
            g_previewFn();
        }
        const WORD left = g_mask;
        const bool ground = g_groundFn(7) == 5007; // the next frame: the game's function runs, its result passed on
        const WORD after2 = g_mask;
        Take(&after, kCases[0], false); // what is drawn after it, before the preview
        char what[120];
        std::snprintf(what, sizeof(what), "%s: the city drawn next has the game's own colors", kLeft[g_leave - 1]);
        Check(ground && Same(after, original[0]), what);
        if (g_leave == 3) {
            Check(left == 1 && after2 == pc::kMaskGreen, "and the mask the game had is put back (ours was left in it)");
        }
        Take(&after, kCases[0], true);
        Check(!Same(after, original[0]) && core::diag::Enabled(g_feature), "and ours again in the next preview");
    }

    // A fault in the second drawing (only ours calls it).
    Set("off");
    Take(&before, {0, kFault, 40, 40, pc::kMaskGreen}, true);
    Set("on");
    Take(&after, {0, kFault, 40, 40, pc::kMaskGreen}, true);
    Check(Same(after, before) && !core::diag::Enabled(g_feature),
          "a fault: the game's own drawing and mask, the feature switched off");
    Take(&after, kCases[0], true);
    Check(Same(after, original[0]), "after the fault: the game's own colors");

    core_hook_remove_all();
    core_log_close();
    std::printf("%s\n", g_failures == 0 ? "all ok" : "FAILED");
    return g_failures == 0 ? 0 : 1;
}
