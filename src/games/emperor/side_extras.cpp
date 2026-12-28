#include "games/emperor/side_extras.h"

#include "core/diag/guard.h"
#include "core/lang/font_text.h"
#include "core/log.h"
#include "core/ui/side_extras.h"
#include "games/emperor/options_original.h"
#include "games/emperor/options_window.h"
#include "games/emperor/resolution.h"
#include "games/emperor/side_info.h"

#include <cstring>
#include <vector>

// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e):
// - sidebar_content_draw 0x53b460 (__cdecl, no arguments, ret): screen_draw's city case calls 0x5b6270 on every frame
//   (0x53774f), which goes to it; sidebar_draw_panels 0x53b3a0 calls it too (0x53b441), before the leather below the
//   side panel is drawn (games/emperor/resolution, which then calls us).
// - Who draws the space: screen_draw_background 0x5371f0 (when screen_redraw 0x10de036 is set) draws the city's background
//   0x5b5a40, and with it sidebar_draw_panels, for the city, its windows and reports, a company (0x48) and a hero or
//   other figure (0x49); a company's screen sets screen_redraw on every frame (0x54b53a), 0x49 does not (0x515ddf). The
//   map of China 0x14 and the screens over it draw their side panel on every frame (screen_draw 0x537a52: 0x5b81c0), the
//   campaign map 0x34 too (0x537ba0). The editors draw their own side panels (0x5b5b55), where no leather is ours.
// - sidebar_bottom_input 0x53b630 (__cdecl, no arguments, al: a button acted; ret): the side panel's bottom row of
//   buttons, asked by the city screen's input (0x5386c6: true only has the side panel's buttons drawn again) after
//   its other buttons. The space below the side panel is no tile of the city (0x101d0b4 is 0 there), so a click on it
//   does nothing in the game.
// - The P key in game_wndproc (0x477233..0x477267): on a city command screen (1, 7, 0x48, 0x49) and with editor_mode 0 it
//   flips sim_paused 0x10de0d0 (a byte: test al, al; sete) and calls city_warnings_layout 0x548000 (__cdecl, no arguments,
//   ret).
// - The game speed: game_speed_step 0x4024d0 (games/emperor/options_original).
// - screen_clip_reset 0x5bf860 writes 0x10c7318, 1c, 20 and 24; text_draw leaves its line height at 0x10c72c8. Both are
//   put back after drawing, so the rest of the sidebar's drawing goes on as without us.
// - The left button's state of this frame: 0x10de06f pressed, 0x10de070 let go, 0x10de06c held (input_update_mouse).
namespace emperor::side_extras {
namespace {

namespace se = core::ui::side_extras;

const Site kContentDraw{"sidebar_content_draw", 0x53b460, {0xe8, 0x2b, 0x3d, 0x0b, 0x00, 0x8b, 0xc8, 0xe8}};
const Site kBottomInput{"sidebar_bottom_input", 0x53b630, {0x8b, 0x0d, 0x1c, 0xe0, 0x0d, 0x01, 0x33, 0xc0}};
const Site kWarningsLayout{"city_warnings_layout", 0x548000, {0xa1, 0x1c, 0xe0, 0x0d, 0x01, 0x56, 0x05, 0x4c}};
using Void_fn = void(__cdecl *)();
using Int_fn = int(__cdecl *)();
Void_fn o_ContentDraw = nullptr;
Int_fn o_BottomInput = nullptr;

const Var<unsigned char> kGameScreen{0x10de045};
const Var<unsigned char> kScreenRedraw{0x10de036};
const Var<int> kEditorMode{0x88ec38};
const Var<int> kNoSidebar{0x13f8e20}; // not 0: the city without its side panel
const Var<unsigned char> kPaused{0x10de0d0};
const Var<int> kSidebarX{0x13f8e0c};
const Var<unsigned char *> kDrawBuffer{0x1156df8};
const Var<int> kPitch{0x10de000}, kDdWidth{0x10de008}, kDdHeight{0x10de004};
const Var<int> kMouseX{0x10de0a0}, kMouseY{0x10de09c};
const Var<unsigned char> kMousePressed{0x10de06f}, kMouseReleased{0x10de070}, kMouseHeld{0x10de06c};
const Var<int> kClip[] = {{0x10c7318}, {0x10c731c}, {0x10c7320}, {0x10c7324}};
const Var<int> kLineHeight{0x10c72c8};
constexpr int kScreenCity = 1;
constexpr int kTextSpeedGroup = 45, kTextSpeed = 2; // EmperorText.eng: "Game speed"

// The panel: the recess of the map of China's side panel (China_Interface entry 1656: its carved frame and what is inside
// it, columns 9..225), as wide as the recesses of the side panel above it, from 5 rows below them (768) down to 4 rows
// above the screen's bottom. Its top edge, its inside (there and back, so that its ends meet), its bottom edge.
constexpr int kPanelX = 9, kPanelW = 217, kPanelTop = 773, kPanelBottom = 4;
constexpr int kFrameEntry = 1656, kFrameEntryW = 226, kFrameEntryH = 490;
constexpr int kTopFirst = 70, kTopRows = 8, kInsideFirst = 80, kInsideRows = 298, kBottomFirst = 380, kBottomRows = 9;
// Not read: the game's inset panel, on the same columns as the recesses' inside.
constexpr int kInsetX = 12, kInsetW = 210;

struct Carved {
    bool tried = false, ok = false;
    std::vector<unsigned short> px; // the whole entry, RGB565
} g_carved;

core::diag::Feature g_feature{"side panel extras (games/emperor/side_extras)"};
core::diag::Feature g_rowsFeature{"side panel rows (games/emperor/side_info)"};

bool ShownNow()
{
    return *kEditorMode == 0;
}

bool City()
{
    return *kGameScreen == kScreenCity && *kNoSidebar == 0;
}

bool Canvas(se::Canvas *out)
{
    out->px = reinterpret_cast<unsigned short *>(*kDrawBuffer);
    out->pitch = *kPitch / 2;
    out->w = *kDdWidth;
    out->h = *kDdHeight;
    return out->px != nullptr && out->pitch > 0;
}

void DrawPanel(const se::Box &panel)
{
    if (!g_carved.tried) {
        g_carved.tried = true;
        g_carved.ok = emperor::resolution::ReadInterfaceEntry(kFrameEntry, kFrameEntryW, kFrameEntryH, &g_carved.px);
        core_log("emperor: side extras: the panel's frame: %s",
                 g_carved.ok ? "China_Interface's carved recess (in memory only)" : "not read; the game's inset panel");
    }
    if (!g_carved.ok) {
        emperor::options_window::OnScreen()->Inset(*kSidebarX + kInsetX, panel.y, kInsetW, panel.h);
        return;
    }
    se::Canvas c;
    if (!Canvas(&c)) {
        return;
    }
    for (int y = 0; y < panel.h; ++y) { // panel: inside the canvas (the core looked)
        const unsigned short *from =
            &g_carved.px[static_cast<size_t>(emperor::side_extras::FrameRow(y, panel.h)) * kFrameEntryW + kPanelX];
        std::memcpy(c.px + static_cast<size_t>(panel.y + y) * c.pitch + panel.x, from,
                    static_cast<size_t>(panel.w) * sizeof(unsigned short));
    }
}

se::Mouse Mouse()
{
    return se::Mouse{*kMouseX, *kMouseY, *kMousePressed != 0, *kMouseReleased != 0, *kMouseHeld != 0};
}

int Paused()
{
    return *kPaused;
}

void TogglePause() // as the P key
{
    *kPaused = *kPaused == 0 ? 1 : 0;
    Function<Void_fn>(kWarningsLayout)();
}

std::string SpeedLabel()
{
    return emperor::options_original::GameText(kTextSpeedGroup, kTextSpeed);
}

core::options::Painter &Begin(core::diag::Restore &keep)
{
    for (const Var<int> &v : kClip) {
        keep.Save(v.ptr());
    }
    keep.Save(kLineHeight.ptr());
    return *emperor::options_window::OnScreen();
}

void Redraw()
{
    *kScreenRedraw = 1;
}

// The side panel's own spacing: the words above, the arrows apart, a wide button (the game's are wide). The rows are in the
// side panel's small letters, 13 high: 14 a row, 13 where that is what makes them fit.
const se::Game kGame("emperor", g_feature, se::Look(se::Pads(17, 18, 14, 15, 10, 11), 0, 24, 6, 5, 48, 80), &ShownNow,
                     &City, &Canvas, &DrawPanel, &Mouse, &emperor::options_original::GameSpeed,
                     &emperor::options_original::SetGameSpeed, &Paused, &TogglePause, &SpeedLabel, &Begin, &Redraw,
                     g_rowsFeature, core::ui::side_rows::Look(14, 13, 15, 0, 0, 11), &emperor::side_info::Read);

void __cdecl ContentDraw_detour()
{
    Original(o_ContentDraw, kContentDraw)();
    se::EveryDraw();
}

int __cdecl BottomInput_detour()
{
    const int r = Original(o_BottomInput, kBottomInput)();
    return (r & 0xff) == 0 && se::Input() ? 1 : r;
}

// EveryDraw, by way of the content's function, is drawn as on the side panel already (games/emperor/text_layout).
void AfterSidebar(bool below, bool controls)
{
    const core::lang::font_text::OnSide side;
    se::SpaceDrawn(below ? se::Box{*kSidebarX + kPanelX, kPanelTop, kPanelW, *kDdHeight - kPanelTop - kPanelBottom}
                         : se::Box{},
                   controls);
}

const Detour kDetours[] = {
    {&kContentDraw, reinterpret_cast<void *>(&ContentDraw_detour)},
    {&kBottomInput, reinterpret_cast<void *>(&BottomInput_detour)},
};

} // namespace

int FrameRow(int y, int h)
{
    if (y < kTopRows) {
        return kTopFirst + y;
    }
    if (y >= h - kBottomRows) {
        return kBottomFirst + kBottomRows - (h - y);
    }
    const int j = (y - kTopRows) % (2 * kInsideRows);
    return kInsideFirst + (j < kInsideRows ? j : 2 * kInsideRows - 1 - j);
}

void Attach(bool resolution)
{
    const char *why = !resolution ? "our resolutions are not" : nullptr;
    if (!why && !emperor::options_window::HasPainter()) {
        why = "the options window's painter is not";
    }
    for (const Site *s : {&kContentDraw, &kBottomInput, &kWarningsLayout}) {
        if (!why && !Matches(*s)) {
            why = s->name;
            core_log("emperor: side extras: %s at 0x%lx does not match the known Emperor.exe", s->name,
                     static_cast<unsigned long>(s->address));
        }
    }
    if (!why && (!Install(kContentDraw, &ContentDraw_detour, o_ContentDraw) ||
                 !Install(kBottomInput, &BottomInput_detour, o_BottomInput))) {
        why = "a hook could not be installed"; // one already in passes everything on: the core shows nothing
    }
    se::Attach(kGame, why == nullptr, why);
    if (!why) {
        emperor::resolution::SetAfterSidebar(&AfterSidebar);
    }
}

const Detour *Detours(int *count)
{
    *count = static_cast<int>(sizeof(kDetours) / sizeof(kDetours[0]));
    return kDetours;
}

void AttachForTest()
{
    se::Attach(kGame, true, nullptr);
    emperor::resolution::SetAfterSidebar(&AfterSidebar);
}

} // namespace emperor::side_extras
