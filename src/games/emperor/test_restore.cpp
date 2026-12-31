// Offline test of the failure fallbacks of the game layer (not the game): the real detours of games/emperor run on a
// copy of the game's address range (emperor::g_imageShift, games/emperor/site.h) where the game's functions are
// small fakes. A fake faults on purpose; the test then checks that the game state the detour had changed is back
// to the game's own values, that the feature is switched off, and what the detour does afterwards (the fallback in
// each module's Failure note).
//
// The info windows the game always opens at (0, 0x2a) (Mill, Warehouse, Trading Quay, Trading Station) are shown
// elsewhere without moving them in the game (drawn into a copy of the screen, the mouse moved back); the sidebar
// backdrop's edges below and right of the sidebar, row by row, from the player's own China_Interface pack when
// TEST_RESTORE_PACK names it (run_tests.ps1 passes the game's DATA\China_Interface.sg3; skipped otherwise).
//
// Each scenario runs in a child process of its own (a feature switched off stays off for the rest of a process):
//   test_restore.exe            runs every scenario and prints one line each
//   test_restore.exe <name>     one scenario (exit code 0 = passed)
#include "core/assets/sg3.h"
#include "core/capture/big_picture.h"
#include "core/ddraw/surface_memory.h"
#include "core/diag/autorun.h"
#include "../proxy/ddraw/map_right_click_cases.h"
#include "core/diag/guard.h"
#include "core/game.h"
#include "core/input/keys.h"
#include "core/display/city_zoom.h"
#include "core/display/resolution_switch.h"
#include "core/display/logical_size.h"
#include "core/display/map_screen.h"
#include "core/ui/notice.h"
#include "core/ui/message_rows.h"
#include "core/log.h"
#include "core/options/game_options.h"
#include "core/options/window.h"
#include "core/settings/settings.h"
#include "games/emperor/low_sidebar.h"
#include "games/emperor/china_map.h"
#include "games/emperor/keys.h"
#include "games/emperor/language.h"
#include "games/emperor/language_change.h"
#include "../proxy/ddraw/language_change.h"
#include "games/emperor/message_box.h"
#include "games/emperor/mp_entry.h"
#include "games/emperor/emperor.h"
#include "games/emperor/larger_tables.h"
#include "games/emperor/fullscreen.h"
#include "games/emperor/notice.h"
#include "games/emperor/options_entry.h"
#include "games/emperor/options_original.h"
#include "games/emperor/options_text.h"
#include "games/emperor/options_window.h"
#include "games/emperor/house_plots.h"
#include "games/emperor/people_room.h"
#include "games/emperor/player_city.h"
#include "games/emperor/resolution.h"
#include "games/emperor/scroll.h"
#include "games/emperor/side_extras.h"
#include "games/emperor/side_info.h"
#include "core/ui/side_extras.h"
#include "games/emperor/site.h"
#include "games/emperor/save_window.h"
#include "games/emperor/save_svx.h"
#include "games/emperor/save_preview.h"
#include "games/emperor/save_preview_host.h"
#include "games/emperor/game_load.h"
#include "games/emperor/display_options.h"
#include "games/emperor/game_menu.h"
#include "games/emperor/deterministic.h"
#include "games/emperor/deterministic_trace.h"
#include "games/emperor/save_at.h"
#include "games/emperor/smoke.h"
#include "games/emperor/ui_fixes.h"
#include "games/emperor/uptime.h"
#include "core/scroll/zoom.h"
#include "games/emperor/zoom.h"
#include "../proxy/ddraw/draw_record.h"
#include "../proxy/ddraw/draw_settings.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <map>
#include <string>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------------------------
// Stubs for the parts of the DLL these files call that are not under test

namespace core::display {
volatile bool g_nativeFaults = false;
SIZE NativeSize()
{
    if (g_nativeFaults) {
        *static_cast<volatile int *>(nullptr) = 1;
    }
    return SIZE{2560, 1440};
}
SIZE ModeSize()
{
    return SIZE{1024, 768};
}
using KeyFilter = bool (*)(UINT, WPARAM, LPARAM);
void SetKeyFilter(KeyFilter) {}
using KeyTranslator = bool (*)(UINT, WPARAM, LPARAM);
void SetKeyTranslator(KeyTranslator) {}
// What the key bindings sent to the game (scenario key_bindings), with key_ctrl_down at that moment.
struct Sent {
    UINT m;
    WPARAM w;
    int ctrl;
};
Sent g_sent[16];
int g_sentCount = 0;
volatile int *g_ctrlForTest = nullptr;
LRESULT SendToGame(UINT m, WPARAM w, LPARAM)
{
    if (g_sentCount < 16) {
        g_sent[g_sentCount++] = Sent{m, w, g_ctrlForTest ? *g_ctrlForTest : -1};
    }
    return 0;
}
using KeyStateFilter = SHORT (*)(int, SHORT);
void SetKeyStateFilter(KeyStateFilter) {}
using FocusHandler = void (*)();
void SetFocusHandler(FocusHandler) {}
void SetCloseHandler(bool (*)()) {}
using MouseFilter = bool (*)(UINT, WPARAM, int, int);
void SetMouseFilter(MouseFilter) {}
void HideCursor(bool) {} // drag scrolling: no game window here (its own offline test is test_drag)
HWND GameWindow() { return nullptr; }
bool SendKey(WPARAM) { return false; }
struct Placement;
bool ModePlacement(Placement *) { return false; }
bool Windowed() { return false; }
void SetWindowClient(int, int) {}
struct ActionKey;
void AddActionKey(ActionKey *) {}
struct ModalInput;
const ModalInput *g_modalInput = nullptr; // whose window is open
void SetModalInput(const ModalInput *input) { g_modalInput = input; }
} // namespace core::display

namespace core::output {
bool FrameWanted() { return false; }
void HoldNextFrame(DWORD) {}
void TakeCounts(long *a, long *b) { *a = *b = 0; }
int RefreshHz() { return 60; }
void MeasureFromNow() {}
void TakeIntervals(char *out, std::size_t) { out[0] = 0; }
int g_captionNotices = 0; // notice_boxes: texts on our caption line (core/ui/notice's fallback)
void SetNotice(const char *, unsigned) { ++g_captionNotices; }
} // namespace core::output

namespace core::ui {
bool g_open = false;
bool IsOpen() { return g_open; }
bool WantsGameFrames() { return g_open; }
void SetTitle(const char *) {}
using Section = void (*)();
void AddSection(const char *, Section) {}
void PerfWidget() {}
using GameKeyNote = const char *(*)(unsigned, unsigned);
void SetGameKeyNote(GameKeyNote) {}
GameKeyNote GetGameKeyNote() { return nullptr; }
void SetOtherCapture(bool, unsigned) {}
void SetTypingCapture(bool) {}
void SetListedElsewhere(const int *, int) {}
} // namespace core::ui

namespace core::diag::autorun { // the smoke test is not started here (its own test: test_autorun)
bool Start(const Game &) { return false; }
void Frame() {}
bool Requested() { return GetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN", nullptr, 0) != 0; } // save_at_day sets it
} // namespace core::diag::autorun
namespace core::exe { // the letters' edition check hashes the font files at attach, which no scenario does
bool Sha256File(const wchar_t *, char *, std::uint64_t *) { return false; }
} // namespace core::exe

namespace core::capture {
using TagProvider = void (*)(char *, size_t);
void SetTagProvider(TagProvider) {}
bool SaveOne(const void *, int, int, int, const char *, const char *) { return true; }
int Flush(unsigned long) { return 0; }
bool SaveBig(BigPicture *pic, const BigOptions &) // the city picture's file (not under test here)
{
    delete pic;
    return true;
}
} // namespace core::capture

extern "C" unsigned core_timer_resolution_us(void) { return 1000; }
extern "C" void core_timer_end(void) {}
extern "C" void emperor_box_buttons(void);

namespace core::display::framed { // the framing (core/display/framed_screens) is not under test here
void NoteCitySkipped(const char *, int, int, int, int) {}
bool BorderPicture(int w, int h, std::vector<WORD> *out) // a plain frame: 0x1111 border, 0x2222 inside
{
    out->assign(static_cast<size_t>(w) * h, 0x2222);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (x < 16 || y < 16 || x >= w - 16 || y >= h - 16) {
                (*out)[static_cast<size_t>(y) * w + x] = 0x1111;
            }
        }
    }
    return true;
}
int CityFramesDrawn() { return 0; } // no city drawn: the map's own background
} // namespace core::display::framed

namespace emperor::fullscreen {
void RegisterSettings() {}
bool Attach() { return false; }
void OnArtLoaded(int, int, int) {}
void OnLoop() {}
void OnPresent() {}
void OnGameEnd() {}
} // namespace emperor::fullscreen
namespace emperor::text_layout { // games/emperor/text_layout: its own test (test_text_layout)
int g_applied = 0;
void Apply() { ++g_applied; }
} // namespace emperor::text_layout

namespace {

using emperor::g_imageShift;

int g_failures = 0;

void Check(bool ok, const char *what)
{
    if (accents::On()) {
        return;
    }
    std::printf("  %-74s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

bool LogContains(const char *text)
{
    FILE *f = std::fopen("test_restore.log", "rb");
    if (!f) {
        return false;
    }
    static char buf[1 << 20];
    size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
    std::fclose(f);
    buf[n] = 0;
    return std::strstr(buf, text) != nullptr;
}

// The game's memory: our copy of 0x400000 .. 0x1e60000.
constexpr DWORD kImageBase = 0x400000, kImageSize = 0x1a60000;

template <typename T> volatile T &At(DWORD address)
{
    return *reinterpret_cast<volatile T *>(address + g_imageShift);
}

void Thunk(DWORD address, const void *target) // jmp target at the game's address
{
    BYTE *p = reinterpret_cast<BYTE *>(address + g_imageShift);
    p[0] = 0xe9;
    *reinterpret_cast<DWORD *>(p + 1) = reinterpret_cast<DWORD>(target) - reinterpret_cast<DWORD>(p + 5);
}

template <typename F> F DetourOf(const emperor::Detour *list, int n, const char *name)
{
    for (int i = 0; i < n; ++i) {
        if (std::strcmp(list[i].site->name, name) == 0) {
            return reinterpret_cast<F>(list[i].detour);
        }
    }
    std::printf("no detour %s\n", name);
    ExitProcess(3);
}

template <typename F> F Scroll(const char *name)
{
    int n;
    const emperor::Detour *d = emperor::scroll::Detours(&n);
    return DetourOf<F>(d, n, name);
}

template <typename F> F Res(const char *name)
{
    int n;
    const emperor::Detour *d = emperor::resolution::Detours(&n);
    return DetourOf<F>(d, n, name);
}

template <typename F> F Main(const char *name)
{
    int n;
    const emperor::Detour *d = emperor::MainDetours(&n);
    return DetourOf<F>(d, n, name);
}

// A fake faults once when its name is the armed one.
const char *volatile g_fault = "";
bool Fires(const char *name)
{
    if (std::strcmp(g_fault, name) == 0) {
        g_fault = "";
        return true;
    }
    return false;
}
void Fault()
{
    *static_cast<volatile int *>(nullptr) = 1;
}

// ---------------------------------------------------------------------------------------------
// The game's variables used below

constexpr DWORD aViewX = 0x101d0ac, aViewY = 0x101d0b0, aOriginX = 0xadf8f0, aOriginY = 0xadf8ec,
                aCols = 0xadf8c4, aRows = 0xadf8c0, aTileW = 0xadf8b8, aTileHalfH = 0xadf8ac,
                aCursorX = 0x10de030, aCursorY = 0x10de02c, aDesktopW = 0x10de024, aDesktopH = 0x10de020,
                aScrolling = 0x10de038, aScrollSpeed = 0x10de0e0, aFrame = 0x10de418, aClipL = 0xadf89c,
                aClipT = 0xadf894, aClipR = 0xadf898, aClipB = 0xadf890, aDrawBuffer = 0x1156df8,
                aPitch = 0x10de000, aDdW = 0x10de008, aDdH = 0x10de004, aScreenW = 0x10de01c, aScreenH = 0x10de018,
                aSidebarX = 0x13f8e0c, aSidebarX2 = 0x13f8e08, aGameScreen = 0x10de045, aScreenMode = 0x10de0d8,
                aSmallTiles = 0x13f8e20, aInfoX = 0x1312b40, aInfoY = 0x1312b3c, aInfoCols = 0x1312b38,
                aInfoRows = 0x1312b34, aMouseX = 0x10de0a0, aMouseY = 0x10de09c, aArtOX = 0x10c7334,
                aArtOY = 0x10c7330, aArtW = 0x10c733c, aArtH = 0x10c7338, aInfoKind = 0x1312b04,
                aTradePopup = 0x1e50a3c;

// ---------------------------------------------------------------------------------------------
// The China map (games/emperor/china_map): fakes of the China map's functions

constexpr DWORD aMapOriginX = 0x82b7b0, aMapOriginY = 0x82b7b4, aMapScrollX = 0xc05900, aMapScrollY = 0xc058fc,
                aMapW = 0x82b7a8, aMapH = 0x82b7ac, aMapNumber = 0xc058d4;

WORD g_mapOther = 0; // other names on the map (another language): its pixels differ
WORD MapPattern(int x, int y) // the map's pixel (x, y): never the sentinel, never 0
{
    return static_cast<WORD>((static_cast<WORD>(0x4000 + ((x * 7 + y * 13) & 0x3fff))) ^ g_mapOther);
}

struct MapCalls {
    int draws, tops, inputs, campaign, clicks;
    BYTE *drawBuffer, *topBuffer;
    int mouseX, mouseY;
    int drawHeight, drawClip, inputHeight; // dd_height and the clip's bottom as the drawing / the input saw them
} g_map;
constexpr DWORD aClipBottom = 0x10c7318; // screen_clip_rect's bottom (exclusive)

using MapVoid_fn = void(__cdecl *)();
using MapTop_fn = int(__cdecl *)(int);
constexpr WORD kSentinel16 = 0x1234;
MapTop_fn g_topBarHook = nullptr; // the hook in front of top_bar_piece_and_popup, as MinHook puts it

void __cdecl FakeMapDraw() // as china_map_draw: origin (0, 40), the picture at (0, 40), top_bar_piece_and_popup(1)
{
    ++g_map.draws;
    g_map.drawBuffer = At<BYTE *>(aDrawBuffer);
    if (Fires("china_map_draw")) {
        Fault();
    }
    if (At<int>(aMapW) == 0) { // china_map_load: the first map
        At<int>(aMapW) = 848;
        At<int>(aMapH) = 746;
    }
    At<int>(aMapOriginX) = 0;
    At<int>(aMapOriginY) = 0x28;
    g_map.drawHeight = At<int>(aDdH);
    g_map.drawClip = At<int>(aClipBottom);
    BYTE *buf = At<BYTE *>(aDrawBuffer);
    const int pitch = At<int>(aPitch), w = At<int>(aMapW);
    // As the game: dd_height - 40 rows (the map's own height at most: image_draw stops at the picture and the clip).
    int h = At<int>(aMapH);
    h = h < g_map.drawHeight - 0x28 ? h : g_map.drawHeight - 0x28;
    h = h < g_map.drawClip - 0x28 ? h : g_map.drawClip - 0x28;
    for (int y = 0; y < h; ++y) {
        WORD *row = reinterpret_cast<WORD *>(buf + static_cast<size_t>(y + 0x28) * pitch);
        for (int x = 0; x < w; ++x) {
            row[x] = MapPattern(x, y);
        }
    }
    g_topBarHook(1);
}

int __cdecl FakeTopBar(int)
{
    ++g_map.tops;
    g_map.topBuffer = At<BYTE *>(aDrawBuffer);
    return 0;
}

void __cdecl FakeMapInput()
{
    ++g_map.inputs;
    g_map.inputHeight = At<int>(aDdH);
    g_map.mouseX = At<int>(aMouseX);
    g_map.mouseY = At<int>(aMouseY);
}

void __cdecl FakeCampaignDraw()
{
    ++g_map.campaign;
    g_map.mouseX = At<int>(aMouseX);
    g_map.mouseY = At<int>(aMouseY);
    // a marker on the map at (100, 100) of the map, and the sidebar's strip at the screen's right
    BYTE *buf = At<BYTE *>(aDrawBuffer);
    const int pitch = At<int>(aPitch);
    reinterpret_cast<WORD *>(buf + static_cast<size_t>(0x28 + 100) * pitch)[100] = 0x0001;
    reinterpret_cast<WORD *>(buf + static_cast<size_t>(5) * pitch)[At<int>(aSidebarX) + 5] = 0x0002;
}

unsigned __cdecl FakeAnim(int, unsigned frame) // anim_advance_ui: one step while frame_timer_flags[0] is set
{
    return At<BYTE>(0x8901cc) ? frame + 1 : frame;
}

struct PanelCall {
    int calls, x, y, w, h;
} g_panel;

void __fastcall FakePanel(void *, void *, int x, int y, int w, int h) // __thiscall: ecx = the panel, ret 0x10
{
    g_panel = PanelCall{g_panel.calls + 1, x, y, w, h};
}

int g_frameDraws = 0;
void __cdecl FakeFrameDraw()
{
    ++g_frameDraws;
}

void __cdecl FakeCampaignClick()
{
    ++g_map.clicks;
    g_map.mouseX = At<int>(aMouseX);
    g_map.mouseY = At<int>(aMouseY);
}


// ---------------------------------------------------------------------------------------------
// Fakes of the game's functions

struct Seen {
    int calls = 0;
    int a = 0, b = 0, c = 0, d = 0;
    BYTE *buffer = nullptr;
};
Seen g_render, g_convert, g_clamp, g_drag, g_viewport, g_draws, g_info, g_loop;
int g_simDueInside = -1;

void __cdecl FakeMessagePanel();                 // below
void __cdecl FakeFillRect(int, int, int, int, int); // below

// Pixels the fake city_render draws (what is shown of the city past its clip).
struct Mark {
    int x, y;
    WORD v;
};
Mark g_marks[8];
int g_markCount = 0;

// When set, the fake city_render asks for the cursor tile as city_render_markers 0x46a810 does (the cursor and the
// construction preview are drawn on it).
using MouseToGrid_fn = int(__cdecl *)(int);
MouseToGrid_fn g_renderMouse = nullptr;
int g_renderMouseTile = -1;

void __cdecl FakeCityRender(int, int, int)
{
    ++g_render.calls;
    g_render.buffer = At<BYTE *>(aDrawBuffer);
    g_render.a = At<int>(aClipR);
    g_render.b = At<int>(aClipB);
    g_render.c = At<int>(aCols);
    g_render.d = At<int>(aRows);
    if (Fires("city_render")) {
        Fault();
    }
    for (int i = 0; i < g_markCount; ++i) {
        reinterpret_cast<WORD *>(g_render.buffer + g_marks[i].y * At<int>(aPitch))[g_marks[i].x] = g_marks[i].v;
    }
    if (g_renderMouse) {
        g_renderMouseTile = g_renderMouse(0);
    }
}

int g_convertArgs[2] = {};
int g_mouseSeen[2] = {};

int __cdecl FakeScreenToGrid(int x, int y)
{
    g_convertArgs[0] = x;
    g_convertArgs[1] = y;
    ++g_convert.calls;
    g_convert.a = At<int>(aOriginX);
    g_convert.b = At<int>(aOriginY);
    g_convert.c = At<int>(aCols);
    g_convert.d = At<int>(aRows);
    if (Fires("screen_to_grid")) {
        Fault();
    }
    return 1234;
}

// As mouse_to_grid 0x469c60: no tile (0) outside origin + viewport, else a tile.
Seen g_mouse;
int __cdecl FakeMouseToGrid(int)
{
    ++g_mouse.calls;
    const int x = At<int>(aMouseX), y = At<int>(aMouseY), ox = At<int>(aOriginX), oy = At<int>(aOriginY);
    g_mouseSeen[0] = x;
    g_mouseSeen[1] = y;
    if (x < ox || x >= ox + (At<int>(aTileW) + 2) * At<int>(aCols) || y < oy ||
        y >= oy + At<int>(aTileHalfH) * At<int>(aRows)) {
        return 0;
    }
    return 1234;
}

void __cdecl FakeGridToScreen(int, int, int *x, int *y)
{
    *x = At<int>(aOriginX);
    *y = At<int>(aOriginY);
}

int __cdecl FakeGetDirection()
{
    return 3; // the game's own direction (right-down)
}

void __cdecl FakeScrollStep(int) {}

void __cdecl FakeViewClamp()
{
    ++g_clamp.calls;
    if (Fires("view_clamp")) {
        Fault();
    }
}

void __cdecl FakeNothing() {}

void __fastcall FakeDragStart(int *) {}

// What drag_select_draw sees of its limits and of grid_to_screen (the hooked one, as the game calls it).
using GridToScreen_fn = void(__cdecl *)(int, int, int *, int *);
GridToScreen_fn g_dragGts = nullptr;
int g_dragLimits[2] = {}, g_dragGtsSeen[2] = {};

void __fastcall FakeDragDraw(int *drag)
{
    ++g_drag.calls;
    g_drag.a = drag[2];
    g_drag.b = drag[3];
    g_dragLimits[0] = At<int>(aSidebarX);
    g_dragLimits[1] = At<int>(aDdH);
    if (g_dragGts) {
        g_dragGts(1, 2, &g_dragGtsSeen[0], &g_dragGtsSeen[1]);
    }
    if (Fires("drag_draw")) {
        Fault();
    }
}

void __cdecl FakeModeGetSize(int mode)
{
    if (mode == 3) {
        At<int>(aScreenW) = 1024;
        At<int>(aScreenH) = 768;
    }
}

int g_changeModes = 0; // screen_change_mode calls

void __cdecl FakeChangeMode(int mode)
{
    ++g_changeModes;
    using Fn = void(__cdecl *)(int);
    Res<Fn>("screen_mode_get_size")(mode); // the game calls the (hooked) mode size
    if (Fires("change_mode")) {
        Fault();
    }
}

constexpr DWORD aCityClipBottom = 0xadf890;

// viewport_init (__cdecl): the parts the tests look at, written as the game writes them (clip right =
// (tile width + 2) x cols - 2 + origin x, clip bottom = (rows - 1) x half-height + origin y).
void __cdecl FakeViewportInit(int, int, int originX, int originY, int cols, int rows, int tileW, int tileH)
{
    ++g_viewport.calls;
    if (Fires("viewport_init")) {
        Fault();
    }
    g_viewport.a = cols;
    g_viewport.b = rows;
    At<int>(aCols) = cols;
    At<int>(aRows) = rows;
    At<int>(aCityClipBottom) = (rows - 1) * (tileH / 2) + originY;
    At<int>(aClipR) = (tileW + 2) * cols - 2 + originX;
}

bool g_fixedKind = false; // the next window is one of the kinds the game opens at (0, 0x2a)

void __cdecl FakeInfoPlace()
{
    ++g_info.calls;
    if (g_fixedKind) { // info_window_place's second special case
        At<int>(aInfoKind) = 2;
        At<int>(aInfoX) = 0;
        At<int>(aInfoY) = 0x2a;
        At<int>(aInfoCols) = 0x1e;
        At<int>(aInfoRows) = 0x20;
        return;
    }
    At<int>(aInfoKind) = 1;
    At<int>(aInfoX) = 8;
    At<int>(aInfoY) = 0x20;
    At<int>(aInfoCols) = 0x1d;
    At<int>(aInfoRows) = 20;
}

int __cdecl FakeFixedKind(int)
{
    return g_fixedKind ? 1 : 0;
}

// building_get 0x47f1b0: a holder of the building object, whose vtable slot 0x178 is the storage window draw (or,
// with g_unknownClass, something else).
bool g_unknownClass = false;
void *g_vtable[0x200 / 4];
void *g_object = g_vtable;
void *g_holder = &g_object;

void *g_buildingList = nullptr; // `this` the detour passed (the game's building list 0x8c7634)

void **__attribute__((thiscall)) FakeBuildingGet(void *list, int)
{
    g_buildingList = list;
    g_vtable[0x178 / 4] = reinterpret_cast<void *>((g_unknownClass ? 0x5a0000 : 0x5d74e0) + g_imageShift);
    return reinterpret_cast<void **>(&g_holder);
}

// Pixels of the back buffer (RGB565, 1920 x 1080).
WORD &Px(int x, int y)
{
    return reinterpret_cast<WORD *>(At<BYTE *>(aDrawBuffer))[y * 1920 + x];
}

// A fixed-position window's draw (storage / trade window, __thiscall with x, y, cols, rows, flag): a mark inside its
// frame, one at an absolute y the way the game draws the employee panel ((rows - 4) x 16, without the window's y),
// one elsewhere on the screen; optionally the trade popup; optionally a fault.
struct DrawSeen {
    int calls = 0;
    BYTE *buffer = nullptr;
    int mx = 0, my = 0;
};
DrawSeen g_window, g_popup, g_input;
int g_buttonsX = 0, g_buttonsY = 0;
bool g_callPopup = false;

WORD *Target(int x, int y)
{
    return reinterpret_cast<WORD *>(At<BYTE *>(aDrawBuffer)) + y * 1920 + x;
}

void __attribute__((thiscall)) FakeWindowDraw(void *self, int x, int y, int, int rows, int)
{
    ++g_window.calls;
    g_window.buffer = At<BYTE *>(aDrawBuffer);
    g_window.mx = At<int>(aMouseX);
    g_window.my = At<int>(aMouseY);
    *Target(x + 5, y + 5) = 0xabcd;
    *Target(x + 5, (rows - 4) * 16 + 2) = 0x1234;
    *Target(1000, 900) = 0x7777;
    if (g_callPopup) {
        using Fn = void(__fastcall *)(void *);
        Res<Fn>("trade_popup_draw")(self);
    }
    if (Fires("window_draw")) {
        Fault();
    }
}

// The mill window's foreground (__thiscall with x, y, cols, rows; ret 0x10): the food list at the places the window
// draw laid it out (the game's own place of the window, not the x, y it is given).
DrawSeen g_foreground;
int g_foregroundX = -1, g_foregroundY = -1;

void __attribute__((thiscall)) FakeMillForeground(void *, int x, int y, int, int)
{
    ++g_foreground.calls;
    g_foreground.buffer = At<BYTE *>(aDrawBuffer);
    g_foregroundX = x;
    g_foregroundY = y;
    *Target(30, 0x2a + 100) = 0xbeef;
    if (Fires("mill_foreground")) {
        Fault();
    }
}

void __fastcall FakePopup(void *)
{
    ++g_popup.calls;
    g_popup.buffer = At<BYTE *>(aDrawBuffer);
    g_popup.mx = At<int>(aMouseX);
    g_popup.my = At<int>(aMouseY);
    *Target(1100, 950) = 0x5555;
}

void __cdecl FakeInfoInput()
{
    ++g_input.calls;
    g_input.mx = At<int>(aMouseX);
    g_input.my = At<int>(aMouseY);
}

void __cdecl FakeButtons(int x, int y, void *, int)
{
    g_buttonsX = x;
    g_buttonsY = y;
}

// The sidebar's own panels (group 0x27f at y 0, 0x274 at y 458), from the pack, as sidebar_draw_panels draws them.
std::vector<WORD> g_upper, g_lower;

void __cdecl FakeSidebarPanels()
{
    const int x0 = At<int>(aSidebarX);
    for (int pass = 0; pass < 2; ++pass) {
        const std::vector<WORD> &img = pass ? g_lower : g_upper;
        const int h = pass ? 310 : 458, top = pass ? 458 : 0;
        if (img.size() != static_cast<size_t>(226 * h)) {
            continue;
        }
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < 226; ++x) {
                WORD v = img[y * 226 + x];
                if (v != 0xf81f) {
                    Px(x0 + x, top + y) = v;
                }
            }
        }
    }
}

constexpr int kArtGroup = 0x1a01;
int __attribute__((thiscall)) FakeImageGetId(void *, int group)
{
    return group; // image id = group, for the test
}

void __attribute__((thiscall)) FakeImageSize(void *, int id, int *w, int *h)
{
    if (Fires("image_size")) {
        Fault();
    }
    *w = id == kArtGroup ? 848 : id == 0x27e ? 798 : id == 0x27e + (2045 - 1221) ? 226 : 100;
    *h = id == kArtGroup ? 746 : id == 0x27e ? 40 : id == 0x27e + (2045 - 1221) ? 768 : 8;
}

int g_bottomEdgeDraws = 0; // the city's bottom edge (group 0x2d6; image id = group in this test)

int __cdecl FakeImageDraw(int id, int, int, int, int, int)
{
    ++g_draws.calls;
    g_bottomEdgeDraws += id == 0x2d6;
    if (Fires("image_draw")) {
        Fault();
    }
    return 1;
}

int __cdecl FakeLoopStep()
{
    ++g_loop.calls;
    using Fn = int(__cdecl *)();
    g_simDueInside = Main<Fn>("sim_tick_due")();
    if (Fires("loop_step")) {
        Fault();
    }
    return 5;
}

int __cdecl FakeSimDue()
{
    return 1;
}

void Setup()
{
    BYTE *block = static_cast<BYTE *>(VirtualAlloc(nullptr, kImageSize, MEM_COMMIT | MEM_RESERVE,
                                                   PAGE_EXECUTE_READWRITE));
    if (!block) {
        std::printf("cannot allocate the game's address range\n");
        ExitProcess(3);
    }
    g_imageShift = reinterpret_cast<DWORD>(block) - kImageBase;
    Thunk(0x46a220, reinterpret_cast<void *>(&FakeCityRender));
    Thunk(0x50bf10, reinterpret_cast<void *>(&FakeMessagePanel)); // city_message_panel_layout
    Thunk(0x5296f0, reinterpret_cast<void *>(&FakeFillRect));
    Thunk(0x469e50, reinterpret_cast<void *>(&FakeScreenToGrid));
    Thunk(0x469c60, reinterpret_cast<void *>(&FakeMouseToGrid));
    Thunk(0x5a0f60, reinterpret_cast<void *>(&FakeGridToScreen));
    Thunk(0x52b310, reinterpret_cast<void *>(&FakeGetDirection));
    Thunk(0x53c950, reinterpret_cast<void *>(&FakeScrollStep));
    Thunk(0x53cbd0, reinterpret_cast<void *>(&FakeViewClamp));
    Thunk(0x4456a0, reinterpret_cast<void *>(&FakeNothing));
    Thunk(0x44bb00, reinterpret_cast<void *>(&FakeDragStart));
    Thunk(0x44bb90, reinterpret_cast<void *>(&FakeDragDraw));
    Thunk(0x52b910, reinterpret_cast<void *>(&FakeModeGetSize));
    Thunk(0x476650, reinterpret_cast<void *>(&FakeChangeMode));
    Thunk(0x469820, reinterpret_cast<void *>(&FakeViewportInit));
    Thunk(0x5a1430, reinterpret_cast<void *>(&FakeInfoPlace));
    Thunk(0x5beb60, reinterpret_cast<void *>(&FakeNothing));   // city_frame_bars
    Thunk(0x53b3a0, reinterpret_cast<void *>(&FakeSidebarPanels)); // sidebar_draw_panels
    Thunk(0x5d3690, reinterpret_cast<void *>(&FakeFixedKind));
    Thunk(0x47f1b0, reinterpret_cast<void *>(&FakeBuildingGet));
    Thunk(0x5d74e0, reinterpret_cast<void *>(&FakeWindowDraw));  // storage window draw
    Thunk(0x5e0610, reinterpret_cast<void *>(&FakeWindowDraw));  // trade window draw
    Thunk(0x556e50, reinterpret_cast<void *>(&FakeWindowDraw));  // mill window draw
    Thunk(0x556a80, reinterpret_cast<void *>(&FakeMillForeground)); // mill window foreground
    Thunk(0x5dd810, reinterpret_cast<void *>(&FakePopup));
    Thunk(0x5a23a0, reinterpret_cast<void *>(&FakeInfoInput));
    Thunk(0x449c10, reinterpret_cast<void *>(&FakeButtons));
    Thunk(0x408170, reinterpret_cast<void *>(&FakeImageGetId));
    Thunk(0x5cd800, reinterpret_cast<void *>(&FakeImageSize));
    Thunk(0x413960, reinterpret_cast<void *>(&FakeImageDraw));
    Thunk(0x475b00, reinterpret_cast<void *>(&FakeLoopStep));
    Thunk(0x53a130, reinterpret_cast<void *>(&FakeSimDue));
    // The city's scroll_get_direction call at 0x538503 (returning to 0x538508), as the game makes it.
    using Fn = int(__cdecl *)();
    BYTE *call = reinterpret_cast<BYTE *>(0x538503 + g_imageShift);
    call[0] = 0xe8;
    *reinterpret_cast<DWORD *>(call + 1) =
        reinterpret_cast<DWORD>(Scroll<Fn>("scroll_get_direction")) - reinterpret_cast<DWORD>(call + 5);
    call[5] = 0xc3;
    // screen_draw's buttons_draw call for the info window (returning to 0x5378ef): a stub at 0x5378d0 pushes
    // (x 0, y 0x2a + 0x20 x 16 - 0x28, table 0, count 2) and calls the detour from 0x5378ea, as the game does.
    BYTE *stub = reinterpret_cast<BYTE *>(0x5378d0 + g_imageShift);
    const DWORD args[4] = {2, 0, 0x2a + 0x20 * 16 - 0x28, 0}; // pushed in this order: count, table, y, x
    for (int i = 0; i < 4; ++i) {
        stub[i * 5] = 0x68;
        *reinterpret_cast<DWORD *>(stub + i * 5 + 1) = args[i];
    }
    for (int i = 20; i < 0x1a; ++i) {
        stub[i] = 0x90;
    }
    using Buttons_fn = void(__cdecl *)(int, int, void *, int);
    BYTE *bcall = reinterpret_cast<BYTE *>(0x5378ea + g_imageShift);
    bcall[0] = 0xe8;
    *reinterpret_cast<DWORD *>(bcall + 1) =
        reinterpret_cast<DWORD>(Res<Buttons_fn>("buttons_draw")) - reinterpret_cast<DWORD>(bcall + 5);
    bcall[5] = 0x83; // add esp, 0x10
    bcall[6] = 0xc4;
    bcall[7] = 0x10;
    bcall[8] = 0xc3;
    // A 1920x1080 city screen with its back buffer.
    static WORD back[1920 * 1080];
    At<BYTE *>(aDrawBuffer) = reinterpret_cast<BYTE *>(back);
    At<int>(aPitch) = 1920 * 2;
    At<int>(aDdW) = 1920;
    At<int>(aDdH) = 1080;
    At<int>(aScreenW) = 1920;
    At<int>(aScreenH) = 1080;
    At<int>(aScreenMode) = 3;
    At<char>(aGameScreen) = 1;
    At<int>(aTileW) = 78;
    At<int>(aTileHalfH) = 20;
    At<int>(aOriginX) = 0;
    At<int>(aOriginY) = 40;
    At<int>(aCols) = 21;
    At<int>(aRows) = 53; // clip bottom 40 + 52 x 20 = 1080 (viewport_init)
    At<int>(aClipL) = 0;
    At<int>(aClipT) = 40;
    At<int>(aClipR) = 21 * 80 - 2;
    At<int>(aClipB) = 40 + 52 * 20;
    At<int>(aDesktopW) = 1920;
    At<int>(aDesktopH) = 1080;
    At<int>(aCursorX) = 900;
    At<int>(aCursorY) = 500;
    At<int>(aScrollSpeed) = 100;
    At<int>(aSidebarX) = 1678;
    At<int>(aSidebarX2) = 1798;
}

core_config Config1920()
{
    core_config c{};
    c.backend = CORE_BACKEND_EMULATED;
    c.resolution = CORE_RESOLUTION_FIXED;
    c.resolution_w = 1920;
    c.resolution_h = 1080;
    return c;
}

// ---------------------------------------------------------------------------------------------
// Smooth scrolling

using Render_fn = void(__cdecl *)(int, int, int);
using Convert_fn = int(__cdecl *)(int, int);
using Drag_fn = void(__fastcall *)(int *);

void RenderOk()
{
    emperor::scroll::SetRemainderForTest(5, 6);
    BYTE *back = At<BYTE *>(aDrawBuffer);
    Scroll<Render_fn>("city_render")(0, 0, 0);
    Check(g_render.calls == 1 && g_render.buffer != back, "while the game draws: draw_buffer is our city buffer");
    Check(g_render.a == 1678 + 80 && g_render.b == 1080 + 40 && g_render.c == 22 && g_render.d == 55,
          "while the game draws: clip one column / row pair larger, viewport +1 / +2");
    Check(At<BYTE *>(aDrawBuffer) == back && At<int>(aClipR) == 1678 && At<int>(aClipB) == 1080 &&
              At<int>(aCols) == 21 && At<int>(aRows) == 53,
          "afterwards: draw_buffer, clip and viewport are the game's again");
    int r = Scroll<Convert_fn>("screen_to_grid")(10, 50);
    Check(r == 1234 && g_convert.a == -5 && g_convert.b == 34 && g_convert.c == 22 && g_convert.d == 55,
          "screen_to_grid sees the origin moved by the remainder and a larger viewport");
    Check(At<int>(aOriginX) == 0 && At<int>(aOriginY) == 40 && At<int>(aCols) == 21 && At<int>(aRows) == 53,
          "afterwards: origin and viewport are the game's again");
    Check(emperor::scroll::Working(), "smooth scrolling still on");
}

void RenderFault()
{
    emperor::scroll::SetRemainderForTest(5, 6);
    BYTE *back = At<BYTE *>(aDrawBuffer);
    g_fault = "city_render";
    Scroll<Render_fn>("city_render")(0, 0, 0);
    Check(!emperor::scroll::Working(), "fault while the game draws into our buffer: smooth scrolling off");
    Check(At<BYTE *>(aDrawBuffer) == back && At<int>(aClipR) == 1678 && At<int>(aClipB) == 1080 &&
              At<int>(aCols) == 21 && At<int>(aRows) == 53,
          "draw_buffer, clip and viewport put back");
    Check(g_render.calls == 2 && g_render.buffer == back && g_render.a == 1678 && g_render.c == 21,
          "the city is drawn again the game's own way (its buffer, its clip)");
    int px, py;
    emperor::scroll::Remainder(&px, &py);
    Check(px == 0 && py == 0, "the view snaps to its whole tile (remainder 0)");
    Scroll<Convert_fn>("screen_to_grid")(10, 50);
    Check(g_convert.a == 0 && g_convert.b == 40 && g_convert.c == 21, "conversions pass through unchanged");
    Check(!emperor::scroll::SetSmooth(true), "cannot be switched on again from the panel");
    Check(LogContains("feature \"smooth scrolling (games/emperor/scroll)\" switched off") &&
              LogContains("6 changed value(s) put back"),
          "log: switched off, the 6 changed values put back");
}

void ConvertFault()
{
    emperor::scroll::SetRemainderForTest(5, 6);
    g_fault = "screen_to_grid";
    int r = Scroll<Convert_fn>("screen_to_grid")(10, 50);
    Check(!emperor::scroll::Working(), "fault in screen_to_grid with the origin moved: smooth scrolling off");
    Check(At<int>(aOriginX) == 0 && At<int>(aOriginY) == 40 && At<int>(aCols) == 21 && At<int>(aRows) == 53,
          "origin and viewport put back");
    Check(r == 1234 && g_convert.calls == 2 && g_convert.a == 0 && g_convert.b == 40,
          "converted again the game's own way, its result returned");
    Scroll<Render_fn>("city_render")(0, 0, 0);
    Check(g_render.calls == 1 && g_render.buffer == At<BYTE *>(aDrawBuffer), "city_render passes through");
}

void DirectionFault()
{
    using Fn = int(__cdecl *)();
    Fn cityCall = reinterpret_cast<Fn>(0x538503 + g_imageShift);
    At<int>(aTileW) = 0; // 2 px columns: every move changes view_x
    At<int>(aTileHalfH) = 1;
    At<int>(aCursorX) = 1919; // right edge
    emperor::scroll::SetSmooth(true);
    g_fault = "view_clamp";
    int before[3] = {}, r = 0;
    for (int i = 0; i < 400 && emperor::scroll::Working(); ++i) {
        At<int>(aFrame) = i + 1;
        At<int>(aScrolling) = 7; // as a sentinel
        before[0] = At<int>(aViewX);
        before[1] = At<int>(aViewY);
        before[2] = At<int>(aScrolling);
        r = cityCall();
        Sleep(2);
    }
    Check(!emperor::scroll::Working(), "fault in view_clamp during a smooth frame: smooth scrolling off");
    Check(At<int>(aViewX) == before[0] && At<int>(aViewY) == before[1] && At<int>(aScrolling) == before[2],
          "camera and view_scrolling put back to the frame's start");
    Check(r == 3, "that call returns the game's own direction");
    Check(cityCall() == 3, "afterwards the game's own scrolling");
}

void DragFault()
{
    int drag[16] = {0, 0, 300, 400}; // the game's drag structure (0xa59a68) reaches +0x30
    using Fn = void(__fastcall *)(int *);
    emperor::scroll::SetRemainderForTest(0, 0);
    Scroll<Fn>("drag_select_start")(drag);
    emperor::scroll::SetRemainderForTest(7, 4);
    Scroll<Drag_fn>("drag_select_draw")(drag);
    Check(g_drag.a == 293 && g_drag.b == 396 && drag[2] == 300 && drag[3] == 400,
          "drag: start corner moved by the remainder for the call only");
    g_fault = "drag_draw";
    Scroll<Drag_fn>("drag_select_draw")(drag);
    Check(!emperor::scroll::Working() && drag[2] == 300 && drag[3] == 400, "fault: drag start corner put back");
    Check(g_drag.calls == 3 && g_drag.a == 300 && g_drag.b == 400, "drawn again the game's own way");
}

// ---------------------------------------------------------------------------------------------
// Conversions while the city is zoomed

void ZoomConversions()
{
    // The city on the screen: (0, 40) to (1678, 1080), 1678 x 1040; at 150% the buffer part shown is 2518 x 1561.
    emperor::scroll::SetCityExtent(1678, 1080);
    emperor::zoom::InstallForTest(); // the drag's limits need the zoom's view of the game (sidebar_x)
    core::scroll::zoom::SetForTest(150, 2518, 1561);
    emperor::scroll::SetRemainderForTest(5, 6);
    const double fx = 2518.0 / 1678, fy = 1561.0 / 1040;
    namespace cd = core::display;

    Scroll<Convert_fn>("screen_to_grid")(100, 140);
    Check(g_convertArgs[0] == cd::ZoomToBuffer(100, 0, fx) && g_convertArgs[1] == cd::ZoomToBuffer(140, 40, fy) &&
              g_convert.a == -5 && g_convert.b == 34,
          "zoomed screen_to_grid: the buffer pixel the point shows, the origin moved by the remainder");
    Check(At<int>(aOriginX) == 0 && At<int>(aOriginY) == 40, "afterwards: the origin is the game's again");

    At<int>(aMouseX) = 100;
    At<int>(aMouseY) = 140;
    Scroll<MouseToGrid_fn>("mouse_to_grid")(0);
    Check(g_mouseSeen[0] == cd::ZoomToBuffer(100, 0, fx) && g_mouseSeen[1] == cd::ZoomToBuffer(140, 40, fy),
          "zoomed mouse_to_grid: the game reads the mouse as the buffer pixel it shows");
    Check(At<int>(aMouseX) == 100 && At<int>(aMouseY) == 140, "afterwards: the game's mouse is the screen's again");
    const int before = g_mouse.calls;
    At<int>(aMouseX) = 1700; // over the sidebar: the zoomed viewport reaches past it, the city on the screen does not
    Check(Scroll<MouseToGrid_fn>("mouse_to_grid")(0) == 0 && g_mouse.calls == before,
          "zoomed: a click on the sidebar is no tile (the city as shown on the screen, not the zoomed viewport)");
    At<int>(aMouseX) = 100;

    int sx = 0, sy = 0;
    Scroll<GridToScreen_fn>("grid_to_screen")(1, 2, &sx, &sy); // the fake gives the (moved) origin: (-5, 34)
    Check(sx == cd::ZoomToScreen(-5, 0, fx) && sy == cd::ZoomToScreen(34, 40, fy),
          "zoomed grid_to_screen outside the drawing: back on the screen");

    int drag[16] = {0, 0, 300, 400};
    using Fn = void(__fastcall *)(int *);
    Scroll<Fn>("drag_select_start")(drag);
    g_dragGts = Scroll<GridToScreen_fn>("grid_to_screen");
    emperor::scroll::SetRemainderForTest(7, 4);
    Scroll<Drag_fn>("drag_select_draw")(drag);
    Check(g_dragLimits[0] == cd::ZoomToBuffer(1678, 0, fx) && g_dragLimits[1] == cd::ZoomToBuffer(1080, 40, fy),
          "zoomed drag_select_draw: its limits (sidebar_x, dd_height) as buffer pixels while it runs");
    Check(g_dragGtsSeen[0] == -7 && g_dragGtsSeen[1] == 36,
          "zoomed drag: grid_to_screen gives buffer pixels meanwhile (only the remainder moves the origin)");
    Check(g_drag.a == 300 - 2 && g_drag.b == 400 + 2, "zoomed drag: the start corner moved by the remainder's change");
    Check(At<int>(aSidebarX) == 1678 && At<int>(aDdH) == 1080 && drag[2] == 300 && drag[3] == 400,
          "afterwards: sidebar_x, dd_height and the start corner are the game's again");
    g_dragGts = nullptr;
    Check(emperor::scroll::Working(), "smooth scrolling still on");
    // A drag pressed on the city: the smallest frame is 8 screen px (in buffer pixels, rounded up, + 2).
    Check(drag[11] == static_cast<int>(std::ceil(8 * fx)) + 2 && drag[12] == static_cast<int>(std::ceil(8 * fy)) + 2,
          "drag from the city: the smallest frame is 8 screen px (buffer pixels)");
    int sidebarDrag[16] = {};
    At<int>(aMouseX) = 1700; // pressed on the sidebar
    Scroll<Fn>("drag_select_start")(sidebarDrag);
    Check(sidebarDrag[11] == 4 && sidebarDrag[12] == 4, "drag from the sidebar: the game's own smallest frame");
    At<unsigned char>(0x10de041) = 0x4d;
    Check(Scroll<MouseToGrid_fn>("mouse_to_grid")(0) == 0,
          "drag from the sidebar: the cursor there is no tile (a click on the sidebar orders nothing)");
    At<unsigned char>(0x10de041) = 0;
    At<int>(aMouseX) = 100;
    Scroll<Fn>("drag_select_start")(drag); // pressed on the city again (100, 140), for the checks below
    At<unsigned char>(0x10de041) = 0x4d;
    At<int>(aMouseX) = 105; // 5 px: not a frame yet
    At<int>(aMouseY) = 20;
    Check(Scroll<MouseToGrid_fn>("mouse_to_grid")(0) == 0, "a drag of 5 px: not kept to the city (still a click)");
    At<unsigned char>(0x10de041) = 0;
    At<int>(aMouseX) = 100;
    At<int>(aMouseY) = 140;

    // The "Game paused" banner is centred on the city's width on the screen, not the zoomed buffer's.
    using Width_fn = int(__cdecl *)();
    Check(Scroll<Width_fn>("city_view_width_px")() == 1678, "zoomed city_view_width_px: the city's width on the screen");

    // During a military drag selection (mouse mode 0x4d) a cursor on the sidebar is kept to the city's edge for
    // mouse_to_grid, so the frame's corner stays on the city; the game's mouse is put back afterwards.
    At<unsigned char>(0x10de041) = 0x4d;
    At<int>(aMouseX) = 1700;
    At<int>(aMouseY) = 20; // on the top bar too
    const int calls = g_mouse.calls;
    Scroll<MouseToGrid_fn>("mouse_to_grid")(0);
    Check(g_mouse.calls == calls + 1 && g_mouseSeen[0] == cd::ZoomToBuffer(1677, 0, fx) &&
              g_mouseSeen[1] == cd::ZoomToBuffer(40, 40, fy),
          "drag selection: the cursor on the sidebar / top bar is taken at the city's edge");
    Check(At<int>(aMouseX) == 1700 && At<int>(aMouseY) == 20, "afterwards: the game's mouse is the screen's again");
    At<unsigned char>(0x10de041) = 0;
    Check(Scroll<MouseToGrid_fn>("mouse_to_grid")(0) == 0 && g_mouse.calls == calls + 1,
          "no drag selection: the sidebar is no tile, as before");

    // drag_select_draw's grid_to_screen (returning to 0x44bbb5) gives the cursor's pixel (kept to the city, as the
    // buffer pixel it shows) plus the cursor tile's height x 40, which the game takes off again. A stub at 0x44bb9c
    // pushes (gx 1, gy 2, &sx, &sy) and calls the detour from 0x44bbb0, as the game does.
    static int cornerX = 0, cornerY = 0;
    BYTE *stub = reinterpret_cast<BYTE *>(0x44bb9c + g_imageShift);
    const DWORD pushed[4] = {reinterpret_cast<DWORD>(&cornerY), reinterpret_cast<DWORD>(&cornerX), 2, 1};
    for (int i = 0; i < 4; ++i) {
        stub[i * 5] = 0x68;
        *reinterpret_cast<DWORD *>(stub + i * 5 + 1) = pushed[i];
    }
    BYTE *call = reinterpret_cast<BYTE *>(0x44bbb0 + g_imageShift);
    call[0] = 0xe8;
    *reinterpret_cast<DWORD *>(call + 1) =
        reinterpret_cast<DWORD>(Scroll<GridToScreen_fn>("grid_to_screen")) - reinterpret_cast<DWORD>(call + 5);
    call[5] = 0x83; // add esp, 0x10
    call[6] = 0xc4;
    call[7] = 0x10;
    call[8] = 0xc3;
    using Stub_fn = void(__cdecl *)();
    const Stub_fn corner = reinterpret_cast<Stub_fn>(stub);
    At<unsigned char>(0x10de041) = 0x4d;
    At<int>(0x101d0b4) = 1000;          // the cursor's tile
    At<signed char>(0xbebf38 + 2 + 1000) = 2; // its height
    At<int>(aMouseX) = 1700;
    At<int>(aMouseY) = 20;
    corner();
    Check(cornerX == cd::ZoomToBuffer(1677, 0, fx) && cornerY == cd::ZoomToBuffer(42, 40, fy) + 80,
          "drag frame corner: the cursor (kept to the city, 2 px inside at the top) as a buffer pixel, plus the "
          "tile's height x 40");
    At<int>(aMouseX) = -5; // left of the city: 2 px inside, so the game draws the left side (it leaves out 0 or less)
    corner();
    Check(cornerX == cd::ZoomToBuffer(2, 0, fx) && cornerX > 0, "drag frame corner: 2 px inside on the left");
    At<unsigned char>(0x10de041) = 0;
    cornerX = cornerY = -1;
    corner();
    Check(cornerX != cd::ZoomToBuffer(2, 0, fx) || cornerY != cd::ZoomToBuffer(42, 40, fy) + 80,
          "no drag selection: grid_to_screen as before");
    At<int>(aMouseX) = 100;
    At<int>(aMouseY) = 140;
}

// drag_select_box_valid as the game has it (0x44c120, compared instruction by instruction): the frame's four sides inside
// the city, wider and taller than its smallest size less 2.
bool g_boxFaults = false;
int g_boxInDraw = -1; // its answer from inside drag_select_draw (-1: not asked)

unsigned char __fastcall FakeDragBoxValid(int *drag)
{
    if (g_boxFaults) {
        g_boxFaults = false;
        Fault();
    }
    return drag[8] >= 40 && drag[9] <= At<int>(aSidebarX) && drag[10] <= At<int>(aDdH) && drag[7] >= 0 &&
           drag[11] + drag[7] - 2 < drag[9] && drag[12] + drag[8] - 2 < drag[10];
}

using BoxValid_fn = unsigned char(__fastcall *)(int *);

void __fastcall FakeDrawAsksBox(int *drag)
{
    g_boxInDraw = Scroll<BoxValid_fn>("drag_select_box_valid")(drag);
}

// The release of a drag selection asks the same question as its drawing: a frame drawn on the screen is a frame then too,
// at every zoom.
void DragBoxZoomed()
{
    emperor::scroll::SetCityExtent(1678, 1080);
    emperor::zoom::InstallForTest();
    Thunk(0x44c120, reinterpret_cast<void *>(&FakeDragBoxValid));
    namespace cd = core::display;
    const auto valid = [](int l, int t, int r, int b) {
        int drag[16] = {};
        drag[7] = l, drag[8] = t, drag[9] = r, drag[10] = b;
        drag[11] = drag[12] = 4;
        return Scroll<BoxValid_fn>("drag_select_box_valid")(drag) != 0;
    };
    for (const int percent : {50, 75, 100, 125, 150}) {
        const int bufW = 1678 * percent / 100, bufH = 1040 * percent / 100;
        core::scroll::zoom::SetForTest(percent, bufW, bufH);
        const double fx = percent == 100 ? 1 : static_cast<double>(bufW) / 1678;
        const double fy = percent == 100 ? 1 : static_cast<double>(bufH) / 1040;
        const auto bx = [&](int x) { return cd::ZoomToBuffer(x, 0, fx); };
        const auto by = [&](int y) { return cd::ZoomToBuffer(y, 40, fy); };
        const int l = 2, t = 40 + 2, r = 1678 - 1, b = 40 + 1040 - 1; // the city's corners on the screen
        const int mx = 1678 / 2, my = 40 + 1040 / 2;
        const bool corners = valid(bx(l), by(t), bx(mx), by(my)) && valid(bx(mx), by(t), bx(r), by(my)) &&
                             valid(bx(l), by(my), bx(mx), by(b)) && valid(bx(mx), by(my), bx(r), by(b)) &&
                             valid(bx(l), by(t), bx(r), by(b));
        const bool outside = !valid(bx(mx), by(my), bx(1678) + 1, by(b)) && !valid(bx(mx), by(my), bx(r), by(b + 1) + 1) &&
                             !valid(-1, by(t), bx(mx), by(my)) && !valid(bx(l), 40 - 1, bx(mx), by(my)) &&
                             !valid(bx(l) + 4 * bufW, by(t), bx(r) + 4 * bufW, by(b)) &&
                             !valid(bx(mx), by(my), bx(mx) + 1, by(my) + 1);
        char what[120];
        std::snprintf(what, sizeof(what), "%d%%: a frame in any corner of the city as shown, or all of it, is a frame", percent);
        Check(corners, what);
        std::snprintf(what, sizeof(what), "%d%%: past any side of it, wholly outside or too small: none (a click)", percent);
        Check(outside, what);
    }
    Check(At<int>(aSidebarX) == 1678 && At<int>(aDdH) == 40 + 1040, "sidebar_x and dd_height are the game's afterwards");
    // Drawing the frame changes the limits itself: they are not scaled twice.
    Thunk(0x44bb90, reinterpret_cast<void *>(&FakeDrawAsksBox));
    int drag[16] = {};
    drag[7] = 2, drag[8] = 40 + 2, drag[9] = 1678 * 3 / 2 + 40, drag[10] = 40 + 200, drag[11] = drag[12] = 4;
    Scroll<BoxValid_fn>("drag_select_draw")(drag);
    Check(g_boxInDraw == 0, "asked while the frame is drawn, at 150%: past the city as shown is no frame");
    drag[9] = 1678 * 3 / 2 - 2;
    Scroll<BoxValid_fn>("drag_select_draw")(drag);
    Check(g_boxInDraw == 1, "... and inside it is one");
    g_boxFaults = true;
    const bool after = valid(2, 40 + 2, 1678 / 2, 40 + 200);
    Check(after && At<int>(aSidebarX) == 1678 && At<int>(aDdH) == 40 + 1040 && core::scroll::zoom::Percent() == 100,
          "a fault: the limits put back, the zoom off, the game's own answer");
    Check(emperor::scroll::Working(), "smooth scrolling still on");
}

// ---------------------------------------------------------------------------------------------
// The logical resolution

void SwitchFault()
{
    core_config c = Config1920();
    emperor::resolution::InstalledForTest(&c);
    At<int>(aScreenW) = 1024;
    At<int>(aScreenH) = 768;
    g_fault = "change_mode";
    emperor::resolution::OnLoop(); // city screen: switch to 1920x1080; screen_change_mode faults after the size
    Check(At<int>(aScreenW) == 1920 && LogContains("feature \"resolution switching"),
          "fault in the mode change: switching off (the size was already 1920)");
    Check(LogContains("back to the game's own 1024x768 on the next loop"), "the game's own size is due");
    Sleep(520);
    emperor::resolution::OnLoop(); // the game's own mode change: mode 3 is 1024x768 again
    emperor::resolution::OnLoop();
    Check(At<int>(aScreenW) == 1024 && At<int>(aScreenH) == 768 && LogContains("the game runs at its own 1024x768"),
          "next loops: the game's own 1024x768");
    Check(!emperor::resolution::SettingsChanged(&c), "a new resolution from the panel is refused");
}

void ModeFault()
{
    core_config c = Config1920();
    emperor::resolution::InstalledForTest(&c);
    emperor::resolution::OnLoop(); // city screen -> 1920x1080 (NativeSize fine)
    Check(At<int>(aScreenW) == 1920 && At<int>(aScreenH) == 1080, "mode 3 = 1920x1080");
    core::display::g_nativeFaults = true; // the next size cannot be worked out
    using Fn = void(__cdecl *)(int);
    Res<Fn>("screen_mode_get_size")(3);
    core::display::g_nativeFaults = false;
    Check(At<int>(aScreenW) == 1024 && At<int>(aScreenH) == 768,
          "fault in our mode size: the game's own 1024x768 put back for this mode set");
    Check(LogContains("2 changed value(s) put back") || LogContains("0 changed value(s) put back"),
          "log: the guard reports what it put back");
    Res<Fn>("screen_mode_get_size")(3);
    Check(At<int>(aScreenW) == 1024, "from then on mode 3 is the game's own 1024x768");
}

// The original's settings file with its own window (F5 there) or another mode: the game starts in its full screen mode 3.
int __cdecl FakeInitialMode()
{
    At<int>(aScreenMode) = 2;
    At<int>(0x10de0cc) = 0;
    return 1;
}

void InitialModeSet()
{
    core_config c = Config1920();
    emperor::resolution::InstalledForTest(&c);
    Thunk(0x4761a0, reinterpret_cast<void *>(&FakeInitialMode));
    Check(Res<int(__cdecl *)()>("screen_select_initial_mode")() == 1 && At<int>(aScreenMode) == 3,
          "Emperor.inf's mode 2: the game starts in 3");
    Check(At<int>(0x10de0cc) == 1 && LogContains("has the original's own window"),
          "Emperor.inf left by the original's own window: the game starts in its full screen mode");
}

// The game's own BMP screenshot (Alt+1..5): not run while our resolutions are used; a required site, so without it
// our resolutions are not installed; with the real DirectDraw nothing is hooked and the game keeps it.
int g_bmpShots = 0;

void __cdecl FakeBmpShot(const char *)
{
    ++g_bmpShots;
}

void BmpScreenshot()
{
    Thunk(0x52abc0, reinterpret_cast<void *>(&FakeBmpShot));
    core_config c = Config1920();
    emperor::resolution::InstalledForTest(&c);
    using Shot_fn = void(__cdecl *)(const char *);
    Res<Shot_fn>("bmp_screenshot")("shot1.bmp");
    Check(g_bmpShots == 0 && LogContains("the game's own screenshot (shot1.bmp) is not taken"),
          "our resolutions: Alt+1's BMP screenshot is not run (it writes past its buffer above 1024x768)");
    Check(emperor::resolution::RequiresSiteForTest("bmp_screenshot"),
          "bmp_screenshot is a required site: if it does not match, our resolutions are not installed");
    Check(!emperor::resolution::RequiresSiteForTest("no_such_site"), "... (the check itself tells sites apart)");
    core_config sys = Config1920();
    sys.backend = CORE_BACKEND_SYSTEM;
    Check(!emperor::resolution::Attach(&sys) && LogContains("the game's own modes only"),
          "backend = system: not installed (nothing hooked: the game's own Alt+1..5 screenshot stays)");
}

// The help and the mission goals at a mode change (games/emperor/resolution): the help is closed first when its
// right click would close it (no choice buttons), else left (the game's mode change does nothing there); on the
// mission goals the city is drawn behind once, as screen 1, and the goals drawn again.
constexpr DWORD aHelpChoices = 0x10bf574, aHover = 0xa599fc, aHover2 = 0xa599f8, aRedraw = 0x10de036;
constexpr char kModeScreensOff[] =
    "feature \"help and mission goals at a mode change (games/emperor/resolution)\" switched off";
int g_helpCloses = 0, g_goalsBackgrounds = 0, g_goalsDraws = 0, g_goalsDrawScreen = -1;

void __cdecl FakeHelpClose()
{
    ++g_helpCloses;
    if (Fires("help_close")) {
        Fault();
    }
    At<char>(aGameScreen) = 0x01; // back to the screen it was opened from
}

void __cdecl FakeGoalsBackground(int)
{
    ++g_goalsBackgrounds;
    At<char>(aRedraw) = 0; // drawn
}

void __cdecl FakeGoalsScreenDraw()
{
    ++g_goalsDraws;
    g_goalsDrawScreen = At<unsigned char>(aGameScreen);
    if (Fires("goals_draw")) {
        Fault();
    }
}

void SetupModeScreens()
{
    Thunk(0x50e090, reinterpret_cast<void *>(&FakeHelpClose));
    Thunk(0x5371f0, reinterpret_cast<void *>(&FakeGoalsBackground));
    Thunk(0x537690, reinterpret_cast<void *>(&FakeGoalsScreenDraw));
    core_config c = Config1920();
    emperor::resolution::InstalledForTest(&c);
    emperor::resolution::OnLoop(); // the city at 1920x1080
}

// A new fixed resolution from the settings, and the loop that changes the mode.
void ModeChangeTo(int w, int h)
{
    core_config c = Config1920();
    c.resolution_w = w;
    c.resolution_h = h;
    emperor::resolution::SettingsChanged(&c);
    Sleep(520); // the mode change is tried at most every 500 ms
    emperor::resolution::OnLoop();
}

void ModeScreens()
{
    SetupModeScreens();
    // The help without choice buttons: closed first, then the game's mode change.
    At<char>(aGameScreen) = 0x05;
    At<int>(aHelpChoices) = 0;
    int changes = g_changeModes;
    ModeChangeTo(1280, 1024);
    Check(g_helpCloses == 1 && g_changeModes == changes + 1 && At<char>(aGameScreen) == 0x01 &&
              LogContains("the help closed for the mode change"),
          "help: closed first (as its right click), then the mode change");
    // With choice buttons: left as it is (its right click does not close it either).
    At<char>(aGameScreen) = 0x05;
    At<int>(aHelpChoices) = 1;
    ModeChangeTo(1600, 900);
    Check(g_helpCloses == 1 && At<char>(aGameScreen) == 0x05, "help with choice buttons: left open");
    At<int>(aHelpChoices) = 0;
    // The mission goals: the city drawn behind once as the city screen, then the goals' screen and a redraw.
    At<char>(aGameScreen) = 0x3b;
    At<int>(aHover) = 7;
    At<int>(aHover2) = 9;
    changes = g_changeModes;
    ModeChangeTo(1440, 900);
    Check(g_changeModes == changes + 1 && g_goalsBackgrounds == 1 && g_goalsDraws == 1 && g_goalsDrawScreen == 0x01,
          "mission goals: the city drawn behind once, as screen 1");
    Check(At<char>(aGameScreen) == 0x3b && At<int>(aHover) == 7 && At<int>(aHover2) == 9 && At<char>(aRedraw) == 1,
          "... the goals' screen and both hovers back, drawn again over it");
    // Other screens: neither.
    At<char>(aGameScreen) = 0x07;
    ModeChangeTo(1920, 1080);
    Check(g_helpCloses == 1 && g_goalsDraws == 1, "another screen: nothing more");
}

// A fault in the help's close: the feature off (logged), the game's own mode change still made; from then on neither
// the help nor the goals are touched (the game's own behavior).
void ModeScreensHelpFault()
{
    SetupModeScreens();
    At<char>(aGameScreen) = 0x05;
    At<int>(aHelpChoices) = 0;
    const int changes = g_changeModes;
    g_fault = "help_close";
    ModeChangeTo(1280, 1024);
    Check(g_helpCloses == 1 && LogContains(kModeScreensOff), "a fault in help_close: the feature off (logged)");
    Check(g_changeModes == changes + 1, "... the game's own mode change still made");
    At<char>(aGameScreen) = 0x05;
    ModeChangeTo(1600, 900);
    Check(g_helpCloses == 1 && At<char>(aGameScreen) == 0x05, "then the help is left as the game leaves it");
    At<char>(aGameScreen) = 0x3b;
    ModeChangeTo(1440, 900);
    Check(g_goalsDraws == 0, "... and no city behind the goals");
}

// A fault while the city is drawn behind the goals: the goals' screen and hovers put back, the feature off (logged).
void ModeScreensDrawFault()
{
    SetupModeScreens();
    At<char>(aGameScreen) = 0x3b;
    At<int>(aHover) = 7;
    At<int>(aHover2) = 9;
    const int changes = g_changeModes;
    g_fault = "goals_draw";
    ModeChangeTo(1440, 900);
    Check(g_changeModes == changes + 1 && g_goalsDraws == 1 && LogContains(kModeScreensOff),
          "a fault in screen_draw behind the goals: the feature off (logged)");
    Check(At<char>(aGameScreen) == 0x3b && At<int>(aHover) == 7 && At<int>(aHover2) == 9 && At<char>(aRedraw) == 1,
          "... the goals' screen and both hovers put back, the goals drawn again");
    ModeChangeTo(1920, 1080);
    Check(g_goalsDraws == 1, "then no city behind the goals");
}

// City message panel (0x50bf10) and fill_rect, as the tests see them: the clip the panel is laid out in, the clip
// the city is drawn with inside it (city_draw_view -> our city_render), and the fills that reach the game.
int g_panelClipR = 0, g_panelClipB = 0, g_fills = 0;
using Render_fn2 = void(__cdecl *)(int, int, int);
Render_fn2 g_cityRenderDetour = nullptr;

void __cdecl FakeMessagePanel()
{
    g_panelClipR = At<int>(aClipR);
    g_panelClipB = At<int>(aClipB);
    if (g_cityRenderDetour) {
        g_cityRenderDetour(0, 0, 0);
    }
}

void __cdecl FakeFillRect(int, int, int, int, int)
{
    ++g_fills;
}

// The sidebar against the right edge; the city shown past its clip (which stays on the tile grid) to
// the sidebar and the screen's bottom, through our city buffer or (bottom only) straight into the back buffer.
void FillScreen(WORD v); // below

void CityExtent()
{
    using Fn = void(__cdecl *)();
    core_config c = Config1920();
    emperor::resolution::InstalledForTest(&c);
    BYTE *back = At<BYTE *>(aDrawBuffer);
    At<int>(aScreenH) = 1066; // 135% of 1440: not 40 + a multiple of 20
    At<int>(aDdH) = 1066;     // the test's back buffer has 1080 rows: rows 1066.. stand for the spare rows
    At<int>(aClipB) = 1440; // still the last mode's clip: the game sets the sidebar before the viewport
    core::ddraw::SetCanaryAllowance(0);
    Res<Fn>("ui_set_sidebar_position")();
    Check(At<int>(aSidebarX) == 1694 && At<int>(aSidebarX2) == 1814, "the sidebar against the right edge: 1920 - 226");
    Check(core::ddraw::CanaryAllowance() == 0,
          "the sidebar does not set the spare rows from the last mode's clip (1440 at 1066 high)");
    Res<Fn>("city_viewport_large")();
    Check(At<int>(aCols) == 21 && At<int>(aClipR) == 1678 && At<int>(aClipB) == 1060,
          "the game's clip stays on the tile grid: (1678, 1060), a gap of 16 px and 6 rows");
    Check(core::ddraw::CanaryAllowance() == 14, "spare rows the city may draw into: 1080 - 1066 = 14");
    FillScreen(0x0101);
    g_marks[0] = {1690, 1063, 0xaaaa}; // in the gap, in the bottom rows: shown
    g_marks[1] = {100, 100, 0xdddd};   // the city: shown
    g_marks[2] = {1700, 500, 0xbbbb};  // under the sidebar: not shown
    g_marks[3] = {500, 1070, 0xcccc};  // below the screen: not shown
    g_markCount = 4;
    emperor::scroll::SetRemainderForTest(0, 0);
    Scroll<Render_fn>("city_render")(0, 0, 0);
    Check(g_render.buffer != back && g_render.a == 1678 + 80 && g_render.b == 1060 + 40 && g_render.c == 22 &&
              g_render.d == 54,
          "gap: drawn into our buffer, the clip one column / row pair larger (still on the grid)");
    Check(Px(1690, 1063) == 0xaaaa && Px(100, 100) == 0xdddd, "shown: the city, the gap and the bottom rows");
    Check(Px(1700, 500) == 0x0101 && Px(500, 1070) == 0x0101, "not shown: under the sidebar, below the screen");
    Check(At<BYTE *>(aDrawBuffer) == back && At<int>(aClipR) == 1678 && At<int>(aClipB) == 1060 &&
              At<int>(aCols) == 21 && At<int>(aRows) == 52,
          "afterwards: draw_buffer, clip and viewport are the game's again");
    // No gap (1904 = 224 + 21 x 80), bottom only: straight into the back buffer.
    At<int>(aScreenW) = 1904;
    Res<Fn>("ui_set_sidebar_position")();
    Res<Fn>("city_viewport_large")();
    Check(At<int>(aSidebarX) == 1678 && At<int>(aClipR) == 1678, "1904 wide: the sidebar right at the clip, no gap");
    FillScreen(0x0101);
    Scroll<Render_fn>("city_render")(0, 0, 0);
    Check(g_render.buffer == back && g_render.b == 1080 && g_render.d == 53 && g_render.a == 1678,
          "bottom only: the back buffer itself, the clip down to the next half row (1080), viewport +1 half row");
    Check(Px(1690, 1063) == 0xaaaa && Px(500, 1070) == 0xcccc,
          "the bottom rows drawn (and the row below the screen lands in the spare rows)");
    Check(At<int>(aClipB) == 1060 && At<int>(aRows) == 52, "afterwards the game's clip and viewport again");
    // A whole number of rows: nothing below the clip to show, no spare rows used.
    At<int>(aScreenH) = 1080;
    At<int>(aDdH) = 1080;
    Res<Fn>("city_viewport_large")();
    Check(At<int>(aClipB) == 1080 && core::ddraw::CanaryAllowance() == 0, "1080 high: the clip reaches the bottom");
    g_markCount = 0;
    Check(LogContains("scroll: the city is shown past its clip to (1694,1066)"), "log: the extent, once");
}

// The cursor tile and clicks only from the city as shown. With a pixel remainder the game's own bounds
// (origin moved by the remainder, viewport one column and a row pair larger) reached into the sidebar and the top
// bar: holding a road, a click on the sidebar built under it (seen in play).
void Rc2CityInput()
{
    using Fn = void(__cdecl *)();
    core_config c = Config1920();
    emperor::resolution::InstalledForTest(&c);
    Res<Fn>("ui_set_sidebar_position")();
    Res<Fn>("city_viewport_large")();
    Check(At<int>(aSidebarX) == 1694 && At<int>(aClipR) == 1678, "1920x1080: sidebar at 1694, the grid clip at 1678");
    auto mouse = [](int x, int y) {
        At<int>(aMouseX) = x;
        At<int>(aMouseY) = y;
        g_mouse.calls = 0;
        return Scroll<MouseToGrid_fn>("mouse_to_grid")(0);
    };
    auto screen = [](int x, int y) {
        g_convert.calls = 0;
        return Scroll<Convert_fn>("screen_to_grid")(x, y);
    };
    // Our layout, remainder (5, 6): the game would take x up to 22 x 80 - 5 = 1755 and y from 40 - 6 = 34.
    emperor::scroll::SetRemainderForTest(5, 6);
    Check(mouse(1700, 500) == 0 && g_mouse.calls == 0, "remainder: the mouse on the sidebar is no tile (game not asked)");
    Check(mouse(1693, 500) == 1234 && g_mouse.calls == 1, "remainder: the gap left of the sidebar is the city");
    Check(mouse(500, 37) == 0 && g_mouse.calls == 0, "remainder: the mouse on the top bar is no tile");
    Check(mouse(500, 40) == 1234 && mouse(0, 1079) == 1234, "remainder: the city's top row and bottom left corner");
    Check(screen(1700, 500) == 0 && g_convert.calls == 0 && screen(500, 37) == 0 && g_convert.calls == 0,
          "remainder: screen_to_grid the same (sidebar, top bar)");
    Check(screen(1693, 500) == 1234 && g_convert.calls == 1, "remainder: screen_to_grid in the gap");
    // While the game draws the city into our buffer (viewport larger still): the cursor tile drawn on the sidebar.
    At<int>(aMouseX) = 1700;
    At<int>(aMouseY) = 500;
    g_renderMouse = Scroll<MouseToGrid_fn>("mouse_to_grid");
    Scroll<Render_fn>("city_render")(0, 0, 0);
    Check(g_render.buffer != At<BYTE *>(aDrawBuffer) && g_renderMouseTile == 0,
          "while the city is drawn: no cursor tile (construction preview) under the sidebar");
    At<int>(aMouseX) = 1000;
    Scroll<Render_fn>("city_render")(0, 0, 0);
    Check(g_renderMouseTile == 1234, "while the city is drawn: the cursor tile in the city");
    g_renderMouse = nullptr;
    // Our layout, no remainder: the game's bounds (1680) inside the city as shown already.
    emperor::scroll::SetRemainderForTest(0, 0);
    Check(mouse(1700, 500) == 0 && mouse(1000, 500) == 1234 && g_mouse.calls == 1, "no remainder: sidebar no, city yes");
    // The game's own layout (no extent): no remainder -> the game decides (its own 2 px past the clip at 1679); a
    // remainder -> the grid clip (1678, where the game's sidebar starts) and its top.
    emperor::scroll::SetCityExtent(0, 0);
    Check(mouse(1679, 500) == 1234 && g_mouse.calls == 1, "game's layout, no remainder: the game's own bounds");
    emperor::scroll::SetRemainderForTest(5, 6);
    Check(mouse(1690, 500) == 0 && g_mouse.calls == 0 && mouse(500, 37) == 0, "game's layout, remainder: clip and top");
    Check(mouse(1677, 500) == 1234, "game's layout, remainder: inside the clip");
    Check(At<int>(aOriginX) == 0 && At<int>(aOriginY) == 40 && At<int>(aCols) == 21 && At<int>(aRows) == 53,
          "afterwards origin and viewport are the game's");
}

// menu_screens = native_city keeps the city around the menus, but not before a mission or in the editors
// (parchment there); the player's own menu_background picture everywhere.
void Rc2CityAround()
{
    using emperor::fullscreen::CityAround;
    Check(CityAround(0x00, false) && CityAround(0x2f, false) && CityAround(0x30, false) && CityAround(0x1f, false) &&
              CityAround(0x02, false) && CityAround(0x53, false) && CityAround(0x43, false) && CityAround(0x33, false),
          "the city around: main menu and its screens, high scores, victory, defeat");
    Check(!CityAround(0x3d, false) && !CityAround(0x35, false) && !CityAround(0x04, false) && !CityAround(0x17, false),
          "parchment: mission choice and briefing, mission introduction, timed picture, mission summary");
    Check(!CityAround(0x10, false) && !CityAround(0x58, false) && !CityAround(0x22, false) && !CityAround(0x57, false),
          "parchment: the map and campaign editors");
    Check(CityAround(0x35, true) && CityAround(0x3d, true) && CityAround(0x10, true),
          "the player's own picture on every screen");
}

// The city message panel laid out in the extent, the city inside it still drawn on the grid; city_draw_background's
// bottom strip not cleared while the city reaches the screen's bottom (only that call; other fills pass).
void MessagePanel()
{
    using Fn = void(__cdecl *)();
    core_config c = Config1920();
    emperor::resolution::InstalledForTest(&c);
    At<int>(aScreenH) = 1066;
    At<int>(aDdH) = 1066;
    Res<Fn>("ui_set_sidebar_position")();
    Res<Fn>("city_viewport_large")();
    g_cityRenderDetour = Scroll<Render_fn2>("city_render");
    emperor::scroll::SetRemainderForTest(0, 0);
    Res<Fn>("city_message_panel_layout")();
    Check(g_panelClipR == 1694 && g_panelClipB == 1066,
          "the panel is laid out in the city as shown: right to the sidebar (1694), bottom of the screen (1066)");
    Check(g_render.a == 1678 + 80 && g_render.b == 1060 + 40 && g_render.c == 22,
          "the city drawn inside it still on the grid clip (worked out from the viewport)");
    Check(At<int>(aClipR) == 1678 && At<int>(aClipB) == 1060, "afterwards the game's clip again");
    g_cityRenderDetour = nullptr;
    // city_draw_background's call at 0x5b5a80 (returning to 0x5b5a85): a stub at 0x5b5a60 pushes
    // (x 0, y 1060, w 1920, h 6, colour 0) and calls the detour, as the game does.
    BYTE *stub = reinterpret_cast<BYTE *>(0x5b5a60 + g_imageShift);
    const DWORD args[5] = {0, 6, 1920, 1060, 0}; // pushed in this order: colour, h, w, y, x
    for (int i = 0; i < 5; ++i) {
        stub[i * 5] = 0x68;
        *reinterpret_cast<DWORD *>(stub + i * 5 + 1) = args[i];
    }
    for (int i = 25; i < 0x20; ++i) {
        stub[i] = 0x90;
    }
    using Fill_fn = void(__cdecl *)(int, int, int, int, int);
    BYTE *call = reinterpret_cast<BYTE *>(0x5b5a80 + g_imageShift);
    call[0] = 0xe8;
    *reinterpret_cast<DWORD *>(call + 1) =
        reinterpret_cast<DWORD>(Res<Fill_fn>("fill_rect")) - reinterpret_cast<DWORD>(call + 5);
    call[5] = 0x83; // add esp, 0x14
    call[6] = 0xc4;
    call[7] = 0x14;
    call[8] = 0xc3;
    g_fills = 0;
    reinterpret_cast<Fn>(stub)();
    Check(g_fills == 0, "city_draw_background's bottom strip: not cleared while the city reaches the bottom");
    Res<Fill_fn>("fill_rect")(10, 10, 20, 20, 0);
    Check(g_fills == 1, "fill_rect from anywhere else: as always");
}

void LayoutFault()
{
    using Fn = void(__cdecl *)();
    emperor::resolution::InstalledForTest(core_config_get()); // as after Attach: the core's switching knows the game
    g_fault = "viewport_init";
    Res<Fn>("city_viewport_large")();
    Check(g_viewport.calls == 2 && g_viewport.a == 10 && g_viewport.b == 37,
          "fault in viewport_init: set again with the game's 1024 values (10 x 37)");
    Check(LogContains("feature \"city layout") && LogContains("feature \"resolution switching"),
          "layout and switching off");
    Check(LogContains("back to the game's own 1024x768 on the next loop"), "the game's own size is due");
    Res<Fn>("ui_set_sidebar_position")();
    Check(At<int>(aSidebarX) == 798 && At<int>(aSidebarX2) == 918, "sidebar at the 1024 layout's 798 meanwhile");
}

void InfoWindow()
{
    using Fn = void(__cdecl *)();
    using emperor::resolution::InfoMode;
    Fn place = Res<Fn>("info_window_place");
    At<int>(aMouseX) = 300;
    At<int>(aMouseY) = 200;
    place();
    Check(At<int>(aInfoX) == 0xbc + (1678 - 798) / 2 && At<int>(aInfoY) == 1072 - 320,
          "original: the game's rule, moved with the city area's centre (628, 752)");
    emperor::resolution::SetInfoMode(InfoMode::Centered);
    place();
    Check(At<int>(aInfoX) == (1678 - 464) / 2 && At<int>(aInfoY) == 40 + (1080 - 40 - 320) / 2,
          "centered: in the middle of the city area, which reaches the bottom (607, 400)");
    emperor::resolution::SetInfoMode(InfoMode::Cursor);
    place();
    Check(At<int>(aInfoX) == 324 && At<int>(aInfoY) == 40, "cursor: right of the cursor, not above the top bar");
    At<int>(aMouseX) = 1500;
    At<int>(aMouseY) = 1060;
    place();
    Check(At<int>(aInfoX) == 1500 - 24 - 464 && At<int>(aInfoY) == 1080 - 320,
          "cursor near the sidebar and the bottom: left of it, not past the bottom");
    // Fault inside our part (after the position was saved): the screen variables' page is made unreadable.
    DWORD old;
    VirtualProtect(reinterpret_cast<void *>(0x10de000 + g_imageShift), 0x1000, PAGE_NOACCESS, &old);
    place();
    VirtualProtect(reinterpret_cast<void *>(0x10de000 + g_imageShift), 0x1000, PAGE_EXECUTE_READWRITE, &old);
    Check(At<int>(aInfoX) == 8 && At<int>(aInfoY) == 0x20, "fault: the game's own position put back (8, 32)");
    place();
    Check(At<int>(aInfoX) == 8 && At<int>(aInfoY) == 0x20 && LogContains("feature \"info window position"),
          "afterwards the game's own position");
    Check(LogContains("feature \"info window position") && !LogContains("feature \"resolution switching"),
          "only the info window part is off (the resolution stays)");
}

void InfoWindowPositions()
{
    using emperor::resolution::InfoArea;
    using emperor::resolution::InfoMode;
    using emperor::resolution::InfoPosition;
    InfoArea a{0, 40, 1678, 1072};
    POINT p = InfoPosition(InfoMode::Cursor, a, 464, 320, 10, 600);
    Check(p.x == 34 && p.y == 440, "cursor at the left edge: right of it");
    p = InfoPosition(InfoMode::Cursor, a, 464, 320, 1670, 45);
    Check(p.x == 1670 - 24 - 464 && p.y == 40, "cursor at the top right: left of it, below the top bar");
    p = InfoPosition(InfoMode::Centered, InfoArea{0, 40, 400, 300}, 464, 320, 0, 0);
    Check(p.x == 0 && p.y == 40, "larger than the area: at its top left");
    for (int mx = 0; mx < 1678; mx += 97) {
        for (int my = 40; my < 1072; my += 53) {
            p = InfoPosition(InfoMode::Cursor, a, 464, 512, mx, my);
            if (p.x < 0 || p.y < 40 || p.x + 464 > 1678 || p.y + 512 > 1072) {
                Check(false, "cursor: inside the city area for every cursor position");
                return;
            }
        }
    }
    Check(true, "cursor: inside the city area for every cursor position");
}

void BarsAndFiller()
{
    using Fn = void(__cdecl *)();
    Res<Fn>("city_frame_bars")();
    int drawn = g_draws.calls;
    Check(drawn > 2, "top bar drawn (tiled)");
    Check(g_bottomEdgeDraws == 0, "no bottom edge wider than 1024 (the city reaches the screen's bottom)");
    g_fault = "image_draw";
    Res<Fn>("city_frame_bars")();
    int before = g_draws.calls;
    Res<Fn>("city_frame_bars")();
    Check(g_draws.calls == before && LogContains("feature \"top bar ("),
          "fault: top bar no longer drawn");
    // The filler (no DATA pack next to the test: drawn with image_draw).
    Res<Fn>("sidebar_draw_panels")();
    Check(g_draws.calls > before, "filler drawn");
    g_fault = "image_draw";
    Res<Fn>("sidebar_draw_panels")();
    before = g_draws.calls;
    Res<Fn>("sidebar_draw_panels")();
    Check(g_draws.calls == before && LogContains("feature \"sidebar filler"), "fault: filler no longer drawn");
    Check(!LogContains("feature \"resolution switching"), "the resolution stays");
}

void ClampFault()
{
    using Fn = int(__cdecl *)(int, int, int, int, int, int);
    emperor::resolution::InstalledForTest(core_config_get()); // as after Attach: the core's switching knows the game
    Fn draw = Res<Fn>("image_draw");
    At<int>(aArtOX) = 0;
    At<int>(aArtOY) = 0;
    At<int>(aArtW) = 1920;
    At<int>(aArtH) = 1040;
    draw(kArtGroup, 0, 40, 0, 0, 0);
    Check(At<int>(aArtW) == 848 && At<int>(aArtH) == 746 && g_draws.calls == 1,
          "the China map's copy clamped to the picture (848 x 746), then drawn");
    draw(5, 0, 0, 0, 0, 0);
    Check(g_draws.calls == 2, "other images drawn as they are");
    At<int>(aArtW) = 1920;
    At<int>(aArtH) = 1040;
    g_fault = "image_size";
    draw(kArtGroup, 0, 40, 0, 0, 0);
    Check(g_draws.calls == 2 && At<int>(aArtW) == 1920 && At<int>(aArtH) == 1040,
          "fault while clamping: the picture is not drawn, the rectangle untouched");
    Check(LogContains("feature \"full-screen picture clamp") && LogContains("feature \"resolution switching") &&
              LogContains("back to the game's own 1024x768 on the next loop"),
          "clamp and switching off; the game's own size is due");
    draw(kArtGroup, 0, 40, 0, 0, 0);
    Check(g_draws.calls == 2, "not drawn while the screen is still larger than 1024x768");
    At<int>(aScreenW) = 1024;
    At<int>(aScreenH) = 768;
    draw(kArtGroup, 0, 40, 0, 0, 0);
    Check(g_draws.calls == 3, "drawn again at the game's own 1024x768");
}

// ---------------------------------------------------------------------------------------------
// The draw-only pause

void DrawOnly()
{
    using Fn = int(__cdecl *)();
    Fn loop = Main<Fn>("game_loop_step"), simDue = Main<Fn>("sim_tick_due");
    core::ui::g_open = true; // the panel asks to keep a new resolution
    int r = loop();
    Check(r == 5 && g_loop.calls == 1 && g_simDueInside == 0, "draw-only frame: drawn, sim_tick_due says no");
    Check(simDue() == 1, "afterwards sim_tick_due is the game's again");
    Sleep(20);
    g_fault = "loop_step";
    r = loop();
    Check(r == 0 && g_loop.calls == 2 && g_simDueInside == 0, "fault in a draw-only frame: abandoned");
    Check(simDue() == 1, "g_drawOnly put back: the simulation is not held back afterwards");
    Sleep(20);
    loop();
    Check(g_loop.calls == 2 && LogContains("feature \"draw-only frames"),
          "no more draw-only frames (the game stays paused while the panel asks)");
    core::ui::g_open = false;
    r = loop();
    Check(r == 5 && g_loop.calls == 3, "with the panel closed the game's frames run as always");
}

// ---------------------------------------------------------------------------------------------
// Windows the game always opens at (0, 0x2a), shown elsewhere

using WindowDraw_fn = void(__fastcall *)(void *, void *, int, int, int, int, int);
using Void_fn = void(__cdecl *)();

void FillScreen(WORD v)
{
    for (int y = 0; y < 1080; ++y) {
        for (int x = 0; x < 1920; ++x) {
            Px(x, y) = v;
        }
    }
}

void FixedWindow()
{
    using emperor::resolution::InfoMode;
    BYTE *back = At<BYTE *>(aDrawBuffer);
    WindowDraw_fn draw = Res<WindowDraw_fn>("storage_window_draw");
    Void_fn input = Res<Void_fn>("info_window_input");
    Void_fn buttons = reinterpret_cast<Void_fn>(0x5378d0 + g_imageShift);
    const int dx = (1678 - 480) / 2, dy = 40 + (1040 - 512) / 2 - 0x2a; // centred: (599, 304) on screen
    At<int>(aMouseX) = 300;
    At<int>(aMouseY) = 200;
    g_fixedKind = true;
    emperor::resolution::SetInfoMode(InfoMode::Centered);
    Res<Void_fn>("info_window_place")();
    At<char>(aGameScreen) = 9;
    Check(At<int>(aInfoX) == 0 && At<int>(aInfoY) == 0x2a, "fixed kind: the game keeps its own (0, 42)");
    Check(g_buildingList == reinterpret_cast<void *>(0x8c7634 + g_imageShift),
          "building_get called as __thiscall on the building list 0x8c7634 (as the game calls it)");
    FillScreen(0x0101);
    draw(nullptr, nullptr, 0, 0x2a, 0x1e, 0x20, 0);
    Check(g_window.buffer != back && g_window.mx == 300 - dx && g_window.my == 200 - dy,
          "while it draws: a copy of the screen, the mouse in the game's place of the window");
    Check(At<BYTE *>(aDrawBuffer) == back && At<int>(aMouseX) == 300 && At<int>(aMouseY) == 200,
          "afterwards: draw_buffer and the mouse are the game's again");
    Check(Px(dx + 5, 0x2a + dy + 5) == 0xabcd, "the window is shown centred (its frame mark at (604, 309))");
    Check(Px(dx + 5, (0x20 - 4) * 16 + 2 + dy) == 0x1234,
          "the part the game draws at an absolute y (employee panel) moves with it");
    Check(Px(5, 0x2a + 5) == 0x0101 && Px(5, (0x20 - 4) * 16 + 2) == 0x0101,
          "nothing of the window where the game has it (the city shows there)");
    Check(Px(1000, 900) == 0x7777, "anything drawn outside the window stays where it was drawn");
    input();
    Check(g_input.mx == 300 - dx && g_input.my == 200 - dy && At<int>(aMouseX) == 300,
          "input: the mouse in the game's place of the window (clicks hit what is shown)");
    At<int>(aMouseX) = 10;
    At<int>(aMouseY) = 60;
    input();
    Check(g_input.mx == 10 - dx && (g_input.mx < 0 || g_input.my < 0x2a),
          "a click at the window's hidden place lands outside the game's window");
    At<int>(aMouseX) = 300;
    At<int>(aMouseY) = 200;
    buttons();
    Check(g_buttonsX == dx && g_buttonsY == 0x2a + 0x20 * 16 - 0x28 + dy, "help / OK buttons shown with the window");
    At<char>(aTradePopup) = 1;
    g_callPopup = true;
    Res<WindowDraw_fn>("trade_window_draw")(nullptr, nullptr, 0, 0x2a, 0x1e, 0x20, 0);
    Check(g_popup.calls == 1 && g_popup.buffer == back && g_popup.mx == 300 && Px(1100, 950) == 0x5555,
          "trade popup: drawn on the real screen with the real mouse");
    Check(Px(dx + 5, 0x2a + dy + 5) == 0xabcd, "the window under the popup is still shown moved");
    FillScreen(0x0101);
    Res<WindowDraw_fn>("mill_window_draw")(nullptr, nullptr, 0, 0x2a, 0x1e, 0x20, 0);
    Check(Px(dx + 5, 0x2a + dy + 5) == 0xabcd && Px(5, 0x2a + 5) == 0x0101, "the mill window is shown moved too");
    using Foreground_fn = void(__fastcall *)(void *, void *, int, int, int, int);
    Res<Foreground_fn>("mill_window_foreground")(nullptr, nullptr, 0, 0x2a, 0x1e, 0x20);
    Check(g_foreground.calls == 1 && g_foreground.buffer != back && g_foregroundX == 0 && g_foregroundY == 0x2a &&
              At<BYTE *>(aDrawBuffer) == back,
          "mill foreground: drawn into the copy with the game's own x, y; draw_buffer back afterwards");
    Check(Px(dx + 30, 0x2a + dy + 100) == 0xbeef && Px(30, 0x2a + 100) == 0x0101 &&
              Px(dx + 5, 0x2a + dy + 5) == 0xabcd,
          "mill foreground: its food list is shown with the moved window, nothing at the game's place");
    input();
    Check(g_input.mx == 300 && g_input.my == 200, "popup open: the input is not moved (the popup takes it)");
    At<char>(aTradePopup) = 0;
    g_callPopup = false;
    // A fault while the window draws: put back, and from then on the window is where the game has it.
    FillScreen(0x0101);
    g_fault = "window_draw";
    draw(nullptr, nullptr, 0, 0x2a, 0x1e, 0x20, 0);
    Check(At<BYTE *>(aDrawBuffer) == back && At<int>(aMouseX) == 300 && At<int>(aMouseY) == 200,
          "fault while it draws: draw_buffer and the mouse put back");
    Check(Px(5, 0x2a + 5) == 0xabcd && g_window.buffer == back, "drawn again where the game has it");
    input();
    buttons();
    Check(g_input.mx == 300 && g_buttonsX == 0, "input and buttons not moved any more");
    Check(LogContains("feature \"info window position"), "log: the info window part switched off");
}

void UnknownClass()
{
    g_fixedKind = true;
    g_unknownClass = true;
    emperor::resolution::SetInfoMode(emperor::resolution::InfoMode::Centered);
    Res<Void_fn>("info_window_place")();
    At<char>(aGameScreen) = 9;
    At<int>(aMouseX) = 300;
    At<int>(aMouseY) = 200;
    Res<Void_fn>("info_window_input")();
    reinterpret_cast<Void_fn>(0x5378d0 + g_imageShift)();
    Check(At<int>(aInfoX) == 0 && At<int>(aInfoY) == 0x2a && g_input.mx == 300 && g_buttonsX == 0,
          "a fixed kind whose window draw is not one of ours stays where the game has it (nothing moved)");
}

void FixedOriginal()
{
    BYTE *back = At<BYTE *>(aDrawBuffer);
    g_fixedKind = true;
    Res<Void_fn>("info_window_place")(); // original mode
    At<char>(aGameScreen) = 9;
    At<int>(aMouseX) = 300;
    At<int>(aMouseY) = 200;
    Res<WindowDraw_fn>("storage_window_draw")(nullptr, nullptr, 0, 0x2a, 0x1e, 0x20, 0);
    Res<Void_fn>("info_window_input")();
    Check(At<int>(aInfoX) == 0 && At<int>(aInfoY) == 0x2a && g_window.buffer == back && g_input.mx == 300,
          "original: fixed kinds stay at the game's (0, 42), nothing moved");
    g_fixedKind = false;
    emperor::resolution::SetInfoMode(emperor::resolution::InfoMode::Cursor);
    Res<Void_fn>("info_window_place")();
    Res<WindowDraw_fn>("storage_window_draw")(nullptr, nullptr, 0, 0x2a, 0x1e, 0x20, 0);
    Check(At<int>(aInfoX) == 324 && g_window.buffer == back, "other kinds: the game's position is set, no copy");
}

// The sidebar backdrop from the player's own pack: the sidebar's left edge (dark, light) continues on every row below
// the sidebar's own panels, the strip right of it has its edge on every row, and no band at the bottom.
int Lum(WORD p)
{
    int r = (p >> 11) * 255 / 31, g = ((p >> 5) & 63) * 255 / 63, b = (p & 31) * 255 / 31;
    return (r * 299 + g * 587 + b * 114) / 1000;
}

void WriteBmp(const char *file, int x0, int y0, int w, int h)
{
    FILE *f = std::fopen(file, "wb");
    if (!f) {
        return;
    }
    const int row = (w * 3 + 3) & ~3;
    BYTE hdr[54] = {'B', 'M'};
    *reinterpret_cast<DWORD *>(hdr + 2) = 54 + row * h;
    *reinterpret_cast<DWORD *>(hdr + 10) = 54;
    *reinterpret_cast<DWORD *>(hdr + 14) = 40;
    *reinterpret_cast<LONG *>(hdr + 18) = w;
    *reinterpret_cast<LONG *>(hdr + 22) = h;
    *reinterpret_cast<WORD *>(hdr + 26) = 1;
    *reinterpret_cast<WORD *>(hdr + 28) = 24;
    std::fwrite(hdr, 1, 54, f);
    std::vector<BYTE> line(row, 0);
    for (int y = h - 1; y >= 0; --y) {
        for (int x = 0; x < w; ++x) {
            WORD p = Px(x0 + x, y0 + y);
            line[x * 3] = static_cast<BYTE>((p & 31) * 255 / 31);
            line[x * 3 + 1] = static_cast<BYTE>(((p >> 5) & 63) * 255 / 63);
            line[x * 3 + 2] = static_cast<BYTE>((p >> 11) * 255 / 31);
        }
        std::fwrite(line.data(), 1, row, f);
    }
    std::fclose(f);
}

void SidebarEdges()
{
    const char *pack = std::getenv("TEST_RESTORE_PACK");
    if (!pack || !*pack) {
        std::printf("  (skipped: TEST_RESTORE_PACK does not name China_Interface.sg3)\n");
        return;
    }
    wchar_t path[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, pack, -1, path, MAX_PATH);
    core::assets::Sg3Pack sg;
    Check(sg.Open(path) && sg.Decode565(1223, 0xf81f, &g_upper) && sg.Decode565(1224, 0xf81f, &g_lower),
          "the sidebar's own panels read from the pack (entries 1223, 1224)");
    emperor::resolution::SetInterfacePackForTest(path);
    FillScreen(0x0000);
    using Fn = void(__cdecl *)();
    Res<Fn>("sidebar_draw_panels")();
    WriteBmp("test_restore_sidebar.bmp", 1600, 680, 320, 400);
    const int left = 1678, right = 1678 + 226;
    int badLeft = 0, firstLeft = -1, badRight = 0, firstRight = -1;
    for (int y = 60; y < 1080; ++y) {
        if (!(Lum(Px(left, y)) < 50 && Lum(Px(left + 1, y)) > 150)) {
            ++badLeft;
            if (firstLeft < 0) firstLeft = y;
        }
        if (!(Lum(Px(right, y)) < 150 && Lum(Px(right + 1, y)) < 150 && Lum(Px(right + 2, y)) < 150)) {
            ++badRight; // a light line next to the sidebar (the backdrop's edge columns)
            if (firstRight < 0) firstRight = y;
        }
    }
    char what[160];
    std::snprintf(what, sizeof(what), "left edge (dark, light) on every row 60..1079 (%d rows off, first %d)", badLeft,
                  firstLeft);
    Check(badLeft == 0, what);
    std::snprintf(what, sizeof(what),
                  "right strip: plain leather, no light edge line next to the sidebar, rows 60..1079 (%d rows off, "
                  "first %d)",
                  badRight, firstRight);
    Check(badRight == 0, what);
    int blue = 0;
    for (int y = 768; y < 1080; ++y) {
        for (int x = left + 3; x < 1920; ++x) {
            WORD p = Px(x, y);
            int r = (p >> 11) * 255 / 31, b = (p & 31) * 255 / 31;
            blue += b > r + 40;
        }
    }
    Check(blue == 0, "no blue band below the sidebar's panels or at the bottom");
}

// games/emperor/ui_fixes: the Mill's list top in drawing and clicks moves by the same amount; the build
// submenu's names and costs move down; the messages screen's second-row button (frame and text) is centred while
// there is no third button and the game's own again with it.
struct TextCall {
    int calls, x, y, width;
} g_text;

int __cdecl FakeTextCentred(int, int, int x, int y, int width, int, int)
{
    ++g_text.calls;
    g_text.x = x;
    g_text.y = y;
    g_text.width = width;
    return 0;
}

void Plant(DWORD address, std::initializer_list<BYTE> bytes)
{
    BYTE *p = const_cast<BYTE *>(&At<BYTE>(address));
    for (BYTE b : bytes) {
        *p++ = b;
    }
}

void UiFixes()
{
    Plant(0x556b0b, {0x8d, 0x59, 0x73, 0x89, 0x5c, 0x24, 0x28, 0x0f});
    Plant(0x556983, {0x8d, 0x6a, 0x73, 0x8b, 0x54, 0x24, 0x20, 0xc1});
    Plant(0x857ef4, {0x9c, 0xff, 0x20, 0x00, 0xc8, 0x00, 0x3e, 0x00});
    Plant(0x5b7136, {0x8d, 0x4c, 0x06, 0x71, 0x8b, 0x44, 0x24, 0x4c});
    Plant(0x5b71cf, {0x8d, 0x44, 0x16, 0x71, 0x68, 0xb0, 0x00, 0x00});
    Plant(0x5b7242, {0x8d, 0x54, 0x0e, 0x71, 0x68, 0xb0, 0x00, 0x00});
    Plant(0x5b7375, {0x8d, 0x4c, 0x06, 0x71, 0x68, 0x00, 0x01, 0x00});
    Plant(0x5b72e2, {0x8d, 0x54, 0x0e, 0x72, 0x53, 0x8d, 0x47, 0xbe});
    Plant(0x5b73fb, {0x8d, 0x4c, 0x06, 0x72, 0x53, 0x8d, 0x57, 0xdc});
    Plant(0x5496b6, {0x6a, 0x07, 0x6a, 0x3f, 0xe8, 0xd1, 0xf1, 0xfd, 0xff});
    Thunk(0x528890, reinterpret_cast<void *>(&FakeTextCentred)); // lang_text_draw_centered
    At<int>(0x10bc358) = 0;
    At<int>(0x1192a58) = 34; // the messages dialog's width in 16-pixel units
    Check(emperor::ui_fixes::Attach(), "ui_fixes: attached");
    const int top = 0x73 + emperor::ui_fixes::kMillListShift;
    Check(At<BYTE>(0x556b0d) == top && At<BYTE>(0x556985) == top,
          "Mill list: the same new top for drawing and clicks");
    Check(At<BYTE>(0x556b0b) == 0x8d && At<BYTE>(0x556b0e) == 0x89 && At<BYTE>(0x556983) == 0x8d &&
              At<BYTE>(0x556986) == 0x8b,
          "Mill list: nothing else in the instructions changed");
    const int d = emperor::ui_fixes::kSubmenuTextShift;
    Check(At<BYTE>(0x5b7139) == 0x71 + d && At<BYTE>(0x5b71d2) == 0x71 + d && At<BYTE>(0x5b7245) == 0x71 + d &&
              At<BYTE>(0x5b7378) == 0x71 + d && At<BYTE>(0x5b72e5) == 0x72 + d && At<BYTE>(0x5b73fe) == 0x72 + d,
          "build submenu: names and costs moved down by the same amount");
    Check(At<BYTE>(0x5b7138) == 0x06 && At<BYTE>(0x5b713a) == 0x8b && At<BYTE>(0x5b72e6) == 0x53,
          "build submenu: nothing else in the instructions changed");
    Check(At<short>(0x857ef4) == -100, "messages: the table untouched until the first pass");
    Check(At<BYTE>(0x5496ba) == 0xe8 && At<BYTE>(0x5496b9) == 0x3f, "messages: still a call after push 0x3f");
    using Text_fn = int(__cdecl *)(int, int, int, int, int, int, int);
    BYTE *call = const_cast<BYTE *>(&At<BYTE>(0x5496ba));
    Text_fn target = reinterpret_cast<Text_fn>(call + 5 + *reinterpret_cast<int *>(call + 1));
    target(0x3f, 7, 100 + 0x40, 500, 0xf0, 0, 0);
    Check(g_text.calls == 1 && g_text.x == 100 + 0x40 && g_text.y == 500 && g_text.width == 0xf0,
          "messages text before the first pass: the game's own place");
    emperor::ui_fixes::OnLoop();
    Check(At<short>(0x857ef4) == 0 && At<short>(0x857ef8) == 300 && At<short>(0x857ef6) == 32 &&
              At<short>(0x857efa) == 62,
          "messages, no third button: (0, 32)-(300, 62), under Delete opened messages");
    target(0x3f, 7, 100 + 0x40, 500, 0xf0, 0, 0);
    // The frame: base + (0 .. 300) with base = window x + 34 * 8 - 0x8c (window x = 100); the game centres in it.
    Check(g_text.calls == 2 && g_text.x == 100 + 34 * 8 - 0x8c && g_text.width == 300,
          "messages text, no third button: centred in its frame (x = frame left, width = frame width)");
    At<int>(0x10bc358) = 1;
    emperor::ui_fixes::OnLoop();
    Check(At<short>(0x857ef4) == -100 && At<short>(0x857ef8) == 200, "messages, third button: the game's own place");
    target(0x3f, 7, 100 + 0x40, 500, 0xf0, 0, 0);
    Check(g_text.x == 100 + 0x40 && g_text.width == 0xf0, "messages text, third button: the game's own place");
}

// games/emperor/mp_entry: the main menu's Multiplayer Scenarios drawn in the red font and its click opening the
// game's box with one OK instead of the lobby; an error in the box puts the button back to the game's own, and a byte
// that does not match leaves both places untouched.
struct MenuTextCall {
    int calls, group, id, font;
} g_menuText;

int __cdecl FakeMenuText(int group, int id, int, int, int, int font, int)
{
    g_menuText = MenuTextCall{g_menuText.calls + 1, group, id, font};
    return 0;
}

struct ModalCall {
    int calls, buttons;
    std::string title, text;
    bool fault;
} g_modal;

int __cdecl FakeModal(const char *title, const char *text, int buttons)
{
    RecordDraw("title", title);
    RecordDraw("box", text, buttons);
    ++g_modal.calls;
    g_modal.title = title;
    g_modal.text = text;
    g_modal.buttons = buttons;
    const char screen = At<char>(0x10de045);
    At<char>(0x10de045) = 0x54; // as modal_dialog_run: its own screen while it runs
    if (g_modal.fault) {
        Fault();
    }
    At<char>(0x10de045) = screen;
    return 1;
}

int __cdecl FakeMenuTextWidth(const char *text, int font)
{
    RecordDraw("width", text, 0, 0, 0, font);
    return static_cast<int>(std::strlen(text)) * 8;
}

int g_selectCalls = 0;
void __cdecl FakeSelect()
{
    ++g_selectCalls;
}

constexpr DWORD kMpButtonHandler = 0x84f9c4 + 8;

// The game's bytes the module checks; the functions it calls are fakes only after Attach (Thunk writes over the
// functions' first bytes).
void PlantMultiplayerEntry(int textId)
{
    Plant(0x4ec277, {0x51, 0x6a, 0x1e, 0xe8, 0x11, 0xc6, 0x03, 0x00});
    Plant(0x408170, {0x56, 0x57, 0x8b, 0x7c, 0x24, 0x0c, 0x8b, 0xc7});
    Plant(0x5bfe60, {0x83, 0xec, 0x20, 0x53, 0x33, 0xc0, 0xa0, 0x45});
    Plant(0x527a80, {0x51, 0x53, 0x55, 0x56, 0x57, 0x68, 0x1c, 0x1e});
    Plant(0x84f9c4, {0x9a, 0x00, 0x1a, 0x01, 0x5a, 0x01, 0x33, 0x01});
    At<DWORD>(kMpButtonHandler) = 0x4fa430;
    At<int>(0x84f9c4 + 0x14) = 1;
    At<int>(0x84fa50 + 4) = textId;
}

void FakesForMultiplayerEntry()
{
    Thunk(0x408170, reinterpret_cast<void *>(&FakeImageGetId)); // image id = group
    Thunk(0x528890, reinterpret_cast<void *>(&FakeMenuText));   // lang_text_draw_centered
    Thunk(0x5bfe60, reinterpret_cast<void *>(&FakeModal));      // modal_dialog_run
    Thunk(0x527a80, reinterpret_cast<void *>(&FakeMenuTextWidth));
    Thunk(0x4fa430, reinterpret_cast<void *>(&FakeSelect));     // dialog_button_select
}

using MenuText_fn = int(__cdecl *)(int, int, int, int, int, int, int);
MenuText_fn PatchedMenuText()
{
    BYTE *call = const_cast<BYTE *>(&At<BYTE>(0x4ec27a));
    return reinterpret_cast<MenuText_fn>(call + 5 + *reinterpret_cast<int *>(call + 1));
}

void MultiplayerEntry()
{
    PlantMultiplayerEntry(2);
    Check(emperor::mp_entry::Attach() && emperor::mp_entry::Active(), "multiplayer entry: attached");
    Check(LogContains("multiplayer entry: closed (red, a notice box)"), "multiplayer entry: logged as closed");
    FakesForMultiplayerEntry();
    Check(At<BYTE>(0x4ec27a) == 0xe8 && At<BYTE>(0x4ec279) == 0x1e, "drawing: still a call after push 0x1e");
    MenuText_fn text = PatchedMenuText();
    text(30, 2, 154, 291, 192, 0x1e14, 0);
    Check(g_menuText.calls == 1 && g_menuText.group == 30 && g_menuText.id == 2 && g_menuText.font == 0x1e19,
          "drawing: Multiplayer Scenarios in the red font of the same size");
    text(30, 1, 154, 249, 192, 0x1e14, 0);
    Check(g_menuText.id == 1 && g_menuText.font == 0x1e14, "drawing: the other buttons in the game's white font");
    text(30, 2, 154, 291, 192, 0x1e1c, 0);
    Check(g_menuText.font == 0x1e1c, "drawing: (30, 2) in another font than the menu's: passed through");

    const DWORD handler = At<DWORD>(kMpButtonHandler);
    Check(handler != 0x4fa430, "click: the button's handler is ours");
    At<DWORD>(0x10bc160) = 0; // no open dialog: the game's handler would not write anything either
    At<char>(0x10de045) = 0;
    At<char>(0x10de073) = 1;
    reinterpret_cast<void(__cdecl *)()>(handler)();
    Check(g_modal.calls == 1 && g_modal.buttons == 0, "click: the game's box with one OK (buttons 0)");
    Check(g_modal.title.find("Multiplayer") != std::string::npos &&
              g_modal.text.find("Multiplayer games are currently not supported with Yongle.") != std::string::npos,
          "click: its title and text");
    Check(g_selectCalls == 0, "click: the game's handler not called (the menu's choice stays -1)");
    Check(At<char>(0x10de045) == 0 && At<char>(0x10de073) == 0,
          "click: back on the main menu; the mouse buttons' state cleared as after the game's boxes");
    Check(LogContains("multiplayer entry: clicked, not supported"), "click: logged");

    g_modal.fault = true;
    At<char>(0x10de036) = 0;
    reinterpret_cast<void(__cdecl *)()>(handler)();
    Check(g_modal.calls == 2 && At<char>(0x10de045) == 0 && At<char>(0x10de036) == 1,
          "error in the box: the screen back to the main menu, drawn again");
    Check(At<DWORD>(kMpButtonHandler) == 0x4fa430 && !emperor::mp_entry::Active(),
          "error in the box: the button's handler is the game's again, the feature off");
    text(30, 2, 154, 291, 192, 0x1e14, 0);
    Check(g_menuText.font == 0x1e14, "error in the box: the text white again");
    Check(LogContains("multiplayer entry: off (an error in the notice box)"), "error in the box: logged");
}

void MultiplayerEntryMismatch()
{
    PlantMultiplayerEntry(3); // the text table not as expected
    Check(!emperor::mp_entry::Attach() && !emperor::mp_entry::Active(), "multiplayer entry: not attached");
    Check(At<DWORD>(kMpButtonHandler) == 0x4fa430, "the button's handler untouched");
    Check(At<BYTE>(0x4ec27b) == 0x11 && At<BYTE>(0x4ec27c) == 0xc6, "the drawing call untouched");
    Check(LogContains("multiplayer entry: the main menu's text table does not match; the main menu's Multiplayer "
                      "stays as the game's"),
          "logged with what did not match");
}


// games/emperor/china_map: the map drawn into our layer, shown scaled or at its own size over the backdrop in the
// map area; the top bar's piece drawn afterwards on the screen; the mouse converted only inside the map's input.
template <typename F> F MapDetour(const char *name)
{
    int n = 0;
    const emperor::Detour *d = emperor::china_map::Detours(&n);
    return DetourOf<F>(d, n, name);
}

std::vector<WORD> g_mapScreen;

void MapScreen(int w, int h, int sidebar)
{
    g_mapScreen.assign(static_cast<size_t>(w) * h, kSentinel16);
    At<BYTE *>(aDrawBuffer) = reinterpret_cast<BYTE *>(g_mapScreen.data());
    At<int>(aPitch) = w * 2;
    At<int>(aDdW) = w;
    At<int>(aDdH) = h;
    At<int>(aClipBottom) = h; // the game's clip: the screen
    At<int>(aSidebarX) = sidebar;
    At<int>(aMapW) = 848;
    At<int>(aMapH) = 746;
    At<int>(aMapScrollX) = 0;
    At<int>(aMapScrollY) = 0;
    At<int>(aMapNumber) = 1;
    At<char>(aGameScreen) = 0x14;
    g_map = MapCalls{};
}

WORD Screen(int x, int y)
{
    return g_mapScreen[static_cast<size_t>(y) * At<int>(aDdW) + x];
}

void ChinaMap()
{
    Thunk(0x5b9c40, reinterpret_cast<void *>(&FakeMapDraw));
    Thunk(0x489d20, reinterpret_cast<void *>(&FakeMapInput));
    Thunk(0x42f900, reinterpret_cast<void *>(&FakeCampaignDraw));
    Thunk(0x42f7d0, reinterpret_cast<void *>(&FakeCampaignClick));
    Thunk(0x5b6480, reinterpret_cast<void *>(&FakeTopBar)); // the detour's original
    g_topBarHook = MapDetour<MapTop_fn>("top_bar_piece_and_popup");
    auto draw = MapDetour<MapVoid_fn>("china_map_draw");
    auto input = MapDetour<MapVoid_fn>("china_map_input");

    // 2560x1440, sidebar at 2334: the map area is 2334 x 1400 below the top bar.
    MapScreen(2560, 1440, 2334);
    emperor::china_map::SetModeForTest(0, 0);
    draw();
    Check(g_map.draws == 1 && g_map.drawBuffer != At<BYTE *>(aDrawBuffer), "scaled: the game draws into our layer");
    Check(At<BYTE *>(aDrawBuffer) == reinterpret_cast<BYTE *>(g_mapScreen.data()), "the screen's buffer afterwards");
    // Frame 880 x 778 at scale min(2334 / 880, 1400 / 778) = 1.7995: 1584 x 1400 at (375, 40); the map at +29.
    const double s = 1400.0 / 778;
    const int tx = (2334 - static_cast<int>(880 * s + 0.5)) / 2, ty = 40; // the framed map: 375, 40
    const int mapX = tx + static_cast<int>(16 * s), mapY = ty + static_cast<int>(16 * s);
    const int cx = tx + static_cast<int>((16 + 424 + 0.5) * s), cy = ty + static_cast<int>((16 + 373 + 0.5) * s);
    if (Screen(cx, cy) != MapPattern(424, 373)) {
        std::printf("    at (%d,%d): %04x, expected %04x; around: %04x %04x\n", cx, cy, Screen(cx, cy), MapPattern(424, 373),
                    Screen(cx - 1, cy), Screen(cx + 1, cy));
    }
    Check(Screen(cx, cy) == MapPattern(424, 373), "scaled: the map's middle pixel in the middle of the screen's map");
    Check(Screen(mapX - 10, mapY + 100) == 0x1111, "scaled: the fret border left of the map");
    Check(Screen(20, 700) != kSentinel16 && Screen(20, 700) != MapPattern(20, 660), "scaled: the backdrop outside");
    Check(Screen(2400, 700) == kSentinel16 && Screen(100, 10) == kSentinel16,
          "the sidebar and the top bar are not touched");
    Check(g_map.tops == 1 && g_map.topBuffer == At<BYTE *>(aDrawBuffer),
          "top bar piece: drawn once, after the map, on the screen (not into the layer)");
    // Mouse: on the map, in the backdrop, on the sidebar.
    At<int>(aMouseX) = cx;
    At<int>(aMouseY) = cy;
    input();
    Check(g_map.inputs == 1 && g_map.mouseX == 424 && g_map.mouseY == 373 + 40,
          "mouse on the map: the game sees its own map coordinates");
    Check(At<int>(aMouseX) == cx && At<int>(aMouseY) == cy, "and the real position afterwards");
    At<int>(aMouseX) = 100;
    At<int>(aMouseY) = 700;
    input();
    Check(g_map.mouseX == 850 && g_map.mouseY == 42, "mouse on the backdrop: an empty point of the game's map window");
    At<int>(aMouseX) = 2400;
    At<int>(aMouseY) = 100;
    input();
    Check(g_map.mouseX == 2400 && g_map.mouseY == 100, "mouse on the sidebar: the real position");

    // Native: the map at its own size in the middle of the area, pixel for pixel.
    MapScreen(2560, 1440, 2334);
    emperor::china_map::SetModeForTest(1, 0);
    draw();
    const int nx = (2334 - 880) / 2 + 16, ny = 40 + (1400 - 778) / 2 + 16;
    Check(Screen(nx, ny) == MapPattern(0, 0) && Screen(nx + 847, ny + 745) == MapPattern(847, 745) &&
              Screen(nx + 300, ny + 200) == MapPattern(300, 200),
          "native: the map pixel for pixel, centred");
    At<int>(aMouseX) = nx + 300;
    At<int>(aMouseY) = ny + 200;
    input();
    Check(g_map.mouseX == 300 && g_map.mouseY == 240, "native: the mouse in the game's map coordinates");

    // The names on the map are part of the backdrop: it is kept while the language is the same, made again after a change.
    const WORD before = Screen(20, 700);
    g_mapOther = 0x7bcf;
    draw();
    Check(Screen(20, 700) == before && Screen(nx + 300, ny + 200) == MapPattern(300, 200),
          "the same language: the backdrop is kept");
    ++core::lang::g_changes;
    draw();
    Check(Screen(20, 700) != before && Screen(20, 700) != kSentinel16, "another language: the backdrop is made again");
    g_mapOther = 0;
    ++core::lang::g_changes;

    // At 1364x768 (sidebar 1138): the map (848 x 746) is taller than the area (728 rows): drawn whole with
    // the game's height and clip raised to 786 for the call, shown at its own size with its middle in the area, its
    // first and last 9 rows cut, the input with the same height.
    for (int mode = 1; mode >= 0; --mode) {
        MapScreen(1364, 768, 1138);
        emperor::china_map::SetModeForTest(mode, 0);
        draw();
        Check(g_map.draws == 1 && g_map.drawBuffer != At<BYTE *>(aDrawBuffer) && g_map.drawHeight == 786 &&
                  g_map.drawClip == 786,
              mode ? "1364x768 native: drawn whole into our layer (dd_height and clip 786 for the call)"
                   : "1364x768 scaled: drawn whole into our layer (dd_height and clip 786 for the call)");
        Check(At<int>(aDdH) == 768 && At<int>(aClipBottom) == 768, "1364x768: dd_height and the clip back afterwards");
        const int ttx = (1138 - 880) / 2, tty = 40 + (728 - 778) / 2;
        Check(Screen(100, 39) == kSentinel16 && Screen(1200, 400) == kSentinel16 && Screen(5, 767) != kSentinel16 &&
                  Screen(1137, 41) != kSentinel16,
              "1364x768: the whole map area filled (backdrop and map), not the top bar or the sidebar");
        // The framed map itself (not only the backdrop; seen in testing: the map was missing): the fret border's
        // left edge (the fake border is 0x1111, 16 px) and the map right of it, pixel for pixel.
        Check(Screen(ttx + 15, 400) == 0x1111 && Screen(ttx + 16, 40) == MapPattern(0, 9) &&
                  Screen(ttx + 16 + 300, 400) == MapPattern(300, 400 - tty - 16) &&
                  Screen(ttx + 16 + 847, 767) == MapPattern(847, 736),
              "1364x768: the border's left edge, the map's middle at its own size (its rows 9 to 736)");
        const int tcx = ttx + 16 + 424, tcy = tty + 16 + 373;
        At<int>(aMouseX) = tcx;
        At<int>(aMouseY) = tcy;
        input();
        Check(g_map.mouseX == 424 && g_map.mouseY == 413 && g_map.inputHeight == 786,
              "1364x768: the map's middle clicked is the map's, the input sees the map's height (786)");
        At<int>(aMouseY) = 767;
        input();
        Check(g_map.mouseY == 776 && At<int>(aDdH) == 768,
              "1364x768: the screen's last row is the map's row 736 (y 776 of 786); dd_height back afterwards");
        // The campaign map: the markers' hover the same, the height for them the map's.
        At<int>(aMouseY) = tcy;
        g_map.campaign = 0;
        MapDetour<MapVoid_fn>("campaign_map_sidebar_draw")();
        Check(g_map.campaign == 1 && g_map.mouseX == 424 && g_map.mouseY == 413 && At<int>(aMouseX) == tcx && At<int>(aMouseY) == tcy,
              "1364x768: the campaign map's hover in map coordinates");
    }
    // Putting the map on the screen fails -- logged, the game's drawing as it drew it, the real
    // mouse.
    MapScreen(1364, 768, 1138);
    emperor::china_map::SetModeForTest(1, 0);
    core::display::map_screen::FailScalingForTest(true);
    draw();
    core::display::map_screen::FailScalingForTest(false);
    Check(LogContains("could not be scaled to") && LogContains("drawn the game's way"),
          "1364x768, the scaling fails: logged, drawn the game's way");
    At<int>(aMouseX) = 500;
    At<int>(aMouseY) = 400;
    input();
    Check(g_map.mouseX == 500 && g_map.mouseY == 400, "1364x768, the scaling failed: the real mouse (nothing of ours shown)");
    MapScreen(1364, 768, 1138); // the first map (not loaded yet): drawn at the screen's height, then again whole
    At<int>(aMapW) = 0;
    At<int>(aMapH) = 0;
    emperor::china_map::SetModeForTest(1, 0);
    draw();
    Check(g_map.draws == 2 && g_map.drawHeight == 786 && At<int>(aDdH) == 768 && Screen(5, 767) != kSentinel16,
          "1364x768, the first map: drawn again whole (786), then shown");
    Check(LogContains("taller than the 1138x728 map area: drawn whole (786 rows), its middle shown"),
          "log: the map taller than the area");

    // A scale of one's own: 100% at 2560x1440 is the same as native.
    MapScreen(2560, 1440, 2334);
    emperor::china_map::SetModeForTest(0, 100);
    draw();
    Check(Screen(nx + 300, ny + 200) == MapPattern(300, 200), "scale 100% at 2560x1440: the map's own size");
    // 3840x2160 at 200%: each map pixel a 2 x 2 block.
    MapScreen(3840, 2160, 3614);
    emperor::china_map::SetModeForTest(0, 200);
    draw();
    const int ix = (3614 - 1760) / 2 + 32, iy = 40 + (2120 - 1556) / 2 + 32;
    Check(Screen(ix + 600, iy + 400) == MapPattern(300, 200) && Screen(ix + 601, iy + 401) == MapPattern(300, 200),
          "scale 200% at 3840x2160: each map pixel a 2 x 2 block");
    // 400% at 2560x1440 is more than fits (1.8): shown as large as fits, as Auto.
    MapScreen(2560, 1440, 2334);
    emperor::china_map::SetModeForTest(0, 400);
    draw();
    Check(Screen(cx, cy) == MapPattern(424, 373) && Screen(mapX - 10, mapY + 100) == 0x1111,
          "scale 400% at 2560x1440: as large as fits (as Auto)");

    // Original, the editor's map, a screen too small for the whole map: the game's own drawing and mouse.
    MapScreen(2560, 1440, 2334);
    emperor::china_map::SetModeForTest(2, 0);
    draw();
    Check(g_map.drawBuffer == At<BYTE *>(aDrawBuffer) && Screen(5, 45) == MapPattern(5, 5),
          "original: drawn straight to the screen at (0, 40)");
    At<int>(aMouseX) = 100;
    At<int>(aMouseY) = 700;
    input();
    Check(g_map.mouseX == 100 && g_map.mouseY == 700, "original: the real mouse");
    MapScreen(2560, 1440, 2334);
    emperor::china_map::SetModeForTest(0, 0);
    At<char>(aGameScreen) = 0x15;
    draw();
    Check(g_map.drawBuffer == At<BYTE *>(aDrawBuffer), "the editor's map (0x15): the game's way");
    MapScreen(1024, 768, 798);
    draw();
    Check(g_map.drawBuffer == At<BYTE *>(aDrawBuffer), "1024x768 (the map scrolls): the game's way");

    // Campaign map (0x34): markers into the layer and shown with the map, the sidebar's strip to the screen.
    MapScreen(2560, 1440, 2334);
    At<char>(aGameScreen) = 0x34;
    draw();
    At<int>(aMouseX) = cx;
    At<int>(aMouseY) = cy;
    MapDetour<MapVoid_fn>("campaign_map_sidebar_draw")();
    Check(g_map.campaign == 1 && g_map.mouseX == 424 && g_map.mouseY == 413, "campaign map: hover in map coordinates");
    const int mx = tx + static_cast<int>((16 + 100 + 0.5) * s), my = ty + static_cast<int>((16 + 100 + 0.5) * s);
    Check(Screen(mx, my) == 0x0001, "campaign map: the marker shown on the scaled map");
    Check(Screen(2334 + 5, 5) == 0x0002, "campaign map: the sidebar drawn where it belongs");
    MapDetour<MapVoid_fn>("campaign_map_click")();
    Check(g_map.clicks == 1 && g_map.mouseX == 424, "campaign map: the click in map coordinates");

    // Animations of speed 0 (the allies' flags): one step per 50 ms of frame_time, the same for every call of a pass.
    Thunk(0x5b9760, reinterpret_cast<void *>(&FakeAnim));
    using Anim_fn = unsigned(__cdecl *)(int, unsigned);
    auto anim = MapDetour<Anim_fn>("anim_advance_ui");
    At<BYTE>(0x8901cc) = 1;
    unsigned frame = 1;
    int steps = 0;
    bool same = true;
    for (DWORD t = 100000; t < 101000; t += 5) { // 200 passes in one second, two calls each
        At<DWORD>(0x1156dec) = t;
        const unsigned a = anim(0, frame), b = anim(0, frame);
        steps += a != frame;
        same = same && a == b;
        frame = a;
    }
    Check(same, "speed 0: every call of a pass steps alike");
    Check(steps == 20, "speed 0: 20 steps in a second of 200 passes (one per 50 ms)");
    Check(At<BYTE>(0x8901cc) == 1, "frame_timer_flags[0] as the game set it afterwards");

    // The city map panels: the rectangle cut to the 924 x 914 grid around the same centre.
    Thunk(0x5cbc30, reinterpret_cast<void *>(&FakePanel));
    Thunk(0x5cb170, reinterpret_cast<void *>(&FakePanel));
    using Panel_fn = void(__fastcall *)(void *, void *, int, int, int, int);
    MapDetour<Panel_fn>("city_map_panel_spy")(nullptr, nullptr, 0, 40, 2334, 1400);
    Check(g_panel.calls == 1 && g_panel.w == 924 && g_panel.h == 914 && g_panel.x == 704 && g_panel.y == 282 &&
              g_panel.x + g_panel.w / 2 == 1166 && g_panel.y + g_panel.h / 2 == 739,
          "spy map at 2560x1440: (704, 282) 924 x 914, the same centre (rows in pairs)");
    MapDetour<Panel_fn>("city_map_panel")(nullptr, nullptr, 0, 40, 798, 728);
    Check(g_panel.calls == 2 && g_panel.x == 0 && g_panel.y == 40 && g_panel.w == 798 && g_panel.h == 728,
          "city map at 1024x768: unchanged");

    // The map's sidebar: drawn by the game, then the leather below it (resolution's filler, here off: 1024 x 768).
    Thunk(0x5b81d0, reinterpret_cast<void *>(&FakeFrameDraw));
    MapDetour<MapVoid_fn>("china_map_frame_draw")();
    Check(g_frameDraws == 1, "china_map_frame_draw: the game's sidebar drawn");

    // A fault while the game draws into our layer: off, the game's own drawing again.
    MapScreen(2560, 1440, 2334);
    g_fault = "china_map_draw";
    draw();
    Check(g_map.draws == 2 && g_map.drawBuffer == At<BYTE *>(aDrawBuffer) && Screen(5, 45) == MapPattern(5, 5),
          "fault: drawn again the game's way, straight to the screen");
    Check(LogContains("feature \"China map layout"), "fault: the China map layout is switched off");
    At<int>(aMouseX) = 100;
    At<int>(aMouseY) = 700;
    input();
    Check(g_map.mouseX == 100, "fault: the real mouse from then on");
}

// Where the Empire map's scale slider ends (core/display/map_screen FitPercent): worked out from the city's size
// before a map was shown, the same as the map then shown at it, and followed when the resolution changes.
void MapScaleLimit()
{
    namespace ms = core::display::map_screen;
    namespace sw = core::display::resolution;
    core_config c = Config1920();
    c.resolution = CORE_RESOLUTION_SCALED;
    c.scale_percent = 100;
    At<int>(aScreenW) = 1024; // the main menu: the game's own frame
    At<int>(aScreenH) = 768;
    emperor::resolution::InstalledForTest(&c);
    emperor::china_map::SetModeForTest(0, 0);
    // The framed map is 880 x 778; the area 2334 x 1400 at 2560x1440, 1694 x 1040 at 1920x1080.
    Check(ms::FitPercent() == 179, "the main menu, no map yet, 2560x1440: up to what fits there (179%)");
    c.scale_percent = 200;
    sw::SettingsChanged(&c);
    Check(ms::FitPercent() < 100, "display scale 200% (1280x768 here): nothing larger than its own size fits");
    c.resolution = CORE_RESOLUTION_FIXED; // 1920x1080
    sw::SettingsChanged(&c);
    Check(ms::FitPercent() == 133, "1920x1080: 133%");
    c.resolution_w = 1280;
    c.resolution_h = 1024;
    sw::SettingsChanged(&c);
    Check(ms::FitPercent() == 119, "1280x1024, where the width decides: 119%");
    c.resolution_w = 1920; // chosen below
    c.resolution_h = 1080;
    c.resolution = CORE_RESOLUTION_SCALED;
    c.scale_percent = 100;
    sw::SettingsChanged(&c);

    Thunk(0x5b9c40, reinterpret_cast<void *>(&FakeMapDraw));
    Thunk(0x5b6480, reinterpret_cast<void *>(&FakeTopBar));
    g_topBarHook = MapDetour<MapTop_fn>("top_bar_piece_and_popup");
    auto draw = MapDetour<MapVoid_fn>("china_map_draw");
    MapScreen(2560, 1440, 2334);
    draw();
    Check(ms::Shown() && ms::FitPercent() == 179, "the map shown at 2560x1440: the same 179%");
    c.resolution = CORE_RESOLUTION_FIXED;
    sw::SettingsChanged(&c);
    Check(ms::FitPercent() == 133, "then 1920x1080 chosen: 133%, not the last map's 179%");
    MapScreen(1920, 1080, 1694);
    draw();
    Check(ms::FitPercent() == 133, "the map shown at 1920x1080: the same 133%");
    sw::ToGameSize("the test");
    Check(ms::FitPercent() == 90, "back at the game's own 1024x768: the map does not fit larger");
}

// The China map's right click back to the city (core/ui/map_right_click): the real detour of input_update_mouse and the
// real layout of the map (proxy/ddraw/map_right_click_cases.h).
const map_click::Host kMapClickHost{
    aGameScreen, 0x88ec38, 0x10de063, 0x10de064, 0xc5d0d8, 0x82b7cc, aMouseX, aMouseY, aSidebarX, aDdH, 0x28,
    &emperor::game_menu::InputMouseForTest, [] { return emperor::game_menu::Escape(1); },
    [](bool on) { SetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN", on ? L"quit" : nullptr); },
    [](bool open) {
        core::ui::g_open = open;
        Main<int(__cdecl *)()>("game_loop_step")();
    },
    &Check, &LogContains, &Fault};

void MapRightClick()
{
    Thunk(0x5b9c40, reinterpret_cast<void *>(&FakeMapDraw));
    Thunk(0x5b6480, reinterpret_cast<void *>(&FakeTopBar));
    Thunk(0x52b000, reinterpret_cast<void *>(&map_click::FakeInputMouse));
    Thunk(0x406cc0, reinterpret_cast<void *>(&map_click::FakeToCity));
    g_topBarHook = MapDetour<MapTop_fn>("top_bar_piece_and_popup");
    auto draw = MapDetour<MapVoid_fn>("china_map_draw");
    map_click::g_h = &kMapClickHost;
    const auto attach = [] { emperor::game_menu::AttachMouseForTest(); };
    attach();

    std::printf("  2560x1440, the map at its own size in the middle\n");
    MapScreen(2560, 1440, 2334);
    emperor::china_map::SetModeForTest(1, 0);
    draw();
    const int fx = (2334 - 880) / 2, fy = 40 + (1400 - 778) / 2; // the frame's first pixel; the map's 16 on
    map_click::Points({fx - 1, fy}, {fx + 16, fy + 16}, {fx, fy});
    const auto picture = [] { return reinterpret_cast<const WORD *>(At<BYTE *>(aDrawBuffer)); };
    map_click::AroundIsWhatIsDrawn(picture(), 2560, 1440, kSentinel16, RECT{fx, fy, fx + 880, fy + 778});
    map_click::Clicks(true);
    map_click::Points({2333, 1439}, {fx + 16 + 847, fy + 16 + 745}, {fx + 879, fy + 777});
    map_click::Clicks(true);
    map_click::Points({20, 700}, {fx + 300, fy + 200}, {fx + 5, fy + 5});
    map_click::Windows();
    map_click::LostRelease();
    map_click::Elsewhere();
    map_click::Automatic(attach);

    std::printf("  2560x1440, scaled as large as fits\n");
    MapScreen(2560, 1440, 2334);
    emperor::china_map::SetModeForTest(0, 0);
    draw();
    const int tx = (2334 - static_cast<int>(880 * (1400.0 / 778) + 0.5)) / 2;
    map_click::Points({tx - 1, 40}, {tx + 40, 100}, {tx, 40});
    map_click::AroundIsWhatIsDrawn(picture(), 2560, 1440, kSentinel16, RECT{tx, 40, 2334 - tx, 1440});
    map_click::Clicks(true);

    const struct {
        int w, h, mode; // 1 native, 0 fit
    } low[] = {{1364, 768, 1}, {1280, 720, 1}, {1280, 720, 0}};
    for (const auto &c : low) {
        std::printf("  %dx%d, %s: the map taller than its area, its upper and lower edge cut\n", c.w, c.h,
                    c.mode ? "native" : "fit");
        const int side = c.w - 226;
        MapScreen(c.w, c.h, side);
        emperor::china_map::SetModeForTest(c.mode, 0);
        draw();
        const int cx = (side - 880) / 2, cy = 40 + (c.h - 40 - 778) / 2; // the frame's first pixel, above the area
        Check(core::display::map_screen::ShownTop() == 40 && cy < 40, "ours, the frame's first rows cut");
        map_click::AroundIsWhatIsDrawn(picture(), c.w, c.h, kSentinel16, RECT{cx, cy, cx + 880, cy + 778});
        map_click::Points({cx - 1, 40}, {cx + 16, 40}, {cx, 40});
        map_click::Clicks(true);
        map_click::Points({cx + 880, c.h - 1}, {cx + 16 + 847, c.h - 1}, {cx + 879, c.h - 1});
        map_click::g_points[map_click::kTopBar].x = cx + 100; // where the cut rows would be
        map_click::Clicks(true);
    }

    std::printf("  1024x768: the map scrolls, drawn the game's way: all of the area is map\n");
    MapScreen(1024, 768, 798);
    draw();
    map_click::Points({0, 40}, {797, 767}, {0, 0});
    map_click::Clicks(false);

    std::printf("  2560x1440, the map drawn the game's way after an error: all of the area is map\n");
    MapScreen(2560, 1440, 2334);
    draw();
    MapScreen(2560, 1440, 2334);
    g_fault = "china_map_draw";
    draw();
    map_click::Points({20, 700}, {300, 300}, {0, 0});
    map_click::Clicks(false);
    map_click::Fault(attach);
}

// The display scale steps and the status lines of our Display options dialog (pure parts).
// ---------------------------------------------------------------------------------------------
// The simulation pace while falling behind (games/emperor/emperor.cpp, DueBody)

// sim_tick_due as game_frame calls it: from a call whose return address is 0x536ba8 (kDueFromFrame).
int CallDueFromFrame()
{
    using Fn = int(__cdecl *)();
    BYTE *call = reinterpret_cast<BYTE *>(0x536ba3 + g_imageShift);
    call[0] = 0xe8;
    *reinterpret_cast<DWORD *>(call + 1) =
        reinterpret_cast<DWORD>(Main<Fn>("sim_tick_due")) - reinterpret_cast<DWORD>(call + 5);
    call[5] = 0xc3;
    return reinterpret_cast<Fn>(call)();
}

void FallingBehind()
{
    At<int>(0x10de0dc) = 90;           // game_speed 90 %: tick_interval_table[1] + 2 ms
    At<int>(0x855214 + 4) = 20;        // 22 ms a tick
    At<DWORD>(0x115f540) = timeGetTime(); // sim_last_tick_time
    for (int i = 0; i < 20; ++i) {     // a pass every 10 ms
        CallDueFromFrame();
        Sleep(10);
    }
    Check(!LogContains("falling behind"), "a pass every 10 ms: not behind");
    for (int i = 0; i < 25; ++i) {     // a pass every 80 ms: 3 ticks owed per pass
        CallDueFromFrame();
        Sleep(80);
    }
    Check(LogContains("emperor: falling behind (a pass every") && LogContains("at most 2 ticks per pass"),
          "a pass every 80 ms: falling behind, at most 2 ticks per pass (logged)");
    for (int i = 0; i < 40; ++i) {     // fast again
        CallDueFromFrame();
        Sleep(10);
    }
    Check(LogContains("emperor: no longer behind (a pass every") && !LogContains("ticks are made up again; 0 dropped"),
          "fast again: no longer behind, the ticks dropped meanwhile logged");
}

// The key bindings (games/emperor/keys): on a city screen a bound key becomes the game's own key (its character eaten);
// a game key bound to nothing is kept from the game; a Ctrl action sends key_ctrl_down 1 and puts it back; R's poll
// says "pressed" once; other screens get the keys as they are, F7 never reaches the game.
void KeyBindings()
{
    namespace cs = core::settings;
    namespace k = emperor::keys;
    namespace d = core::display;
    k::RegisterSettings();
    auto *screen = reinterpret_cast<volatile char *>(0x10de045 + emperor::g_imageShift);
    auto *ctrl = reinterpret_cast<volatile int *>(0x1156e00 + emperor::g_imageShift);
    d::g_ctrlForTest = ctrl;
    *ctrl = 0;
    *screen = 1;
    auto bind = [](const char *key, const char *v) {
        cs::Request(cs::Find("keys", key), v, false);
        cs::RunPending();
    };
    d::g_sentCount = 0;
    Check(k::TranslateForTest(WM_KEYDOWN, VK_UP, 1) && d::g_sentCount == 1 && d::g_sent[0].m == WM_KEYDOWN &&
              d::g_sent[0].w == VK_UP && d::g_sent[0].ctrl == 0,
          "keys: Up (the default) sent to the game as Up");
    bind("scroll_up", "W");
    bind("overlay_water", "Comma");
    d::g_sentCount = 0;
    Check(k::TranslateForTest(WM_KEYDOWN, 'W', 1) && d::g_sentCount == 1 && d::g_sent[0].w == VK_UP,
          "keys: W bound to scrolling up: the game gets Up");
    Check(k::TranslateForTest(WM_CHAR, 'w', 1) && d::g_sentCount == 1, "keys: ... and not the character w");
    d::g_sentCount = 0;
    Check(k::TranslateForTest(WM_KEYDOWN, VK_UP, 1) && d::g_sentCount == 0, "keys: Up bound to nothing: kept from the game");
    Check(k::TranslateForTest(WM_KEYDOWN, VK_OEM_COMMA, 1) && d::g_sentCount == 1 && d::g_sent[0].m == WM_CHAR &&
              d::g_sent[0].w == 'w',
          "keys: the water overlay on Comma: the game gets the character w");
    bind("bookmark_set_1", "Equals");
    d::g_sentCount = 0;
    Check(k::TranslateForTest(WM_KEYDOWN, VK_OEM_PLUS, 1) && d::g_sentCount == 1 && d::g_sent[0].w == VK_F1 &&
              d::g_sent[0].ctrl == 1 && *ctrl == 0,
          "keys: set bookmark 1 on Equals: F1 with key_ctrl_down 1, put back after");
    d::g_sentCount = 0;
    Check(k::TranslateForTest(WM_KEYDOWN, 'R', 1) && d::g_sentCount == 1 && d::g_sent[0].w == 'R' &&
              k::KeyStateForTest('R', 0) == static_cast<SHORT>(0x8001) && k::KeyStateForTest('R', 0) == 0,
          "keys: R: the game gets R, and its poll says pressed once");
    Check(k::KeyStateForTest('Q', static_cast<SHORT>(0x8000)) == static_cast<SHORT>(0x8000), "keys: other polls as they are");
    d::g_sentCount = 0;
    Check(k::TranslateForTest(WM_KEYDOWN, VK_SPACE, 1) && d::g_sentCount == 1 && d::g_sent[0].m == WM_CHAR &&
              d::g_sent[0].w == ' ',
          "keys: Space (Toggle current overlay) sent as the character space");
    d::g_sentCount = 0;
    Check(k::TranslateForTest(WM_KEYDOWN, VK_DOWN, 1) && d::g_sentCount == 1, "keys: Down sent");
    *screen = 3;
    d::g_sentCount = 0;
    Check(!k::TranslateForTest(WM_KEYDOWN, 'W', 1) && !k::TranslateForTest(WM_CHAR, 'w', 1) && d::g_sentCount == 0,
          "keys: not a city screen: the keys as they are (typing)");
    Check(k::TranslateForTest(WM_KEYDOWN, VK_F7, 1) && d::g_sentCount == 0, "keys: F7 never reaches the game");
    d::g_ctrlForTest = nullptr;
}

// --- The smoke test's actions (games/emperor/smoke). cheat_run 0x43ce20 is __cdecl (one argument [esp+8] after
// push esi, returns al, plain ret; the caller cleans): the fake is the same.
int g_cheatArg = -1;
char __cdecl FakeCheatRun(int n)
{
    g_cheatArg = n;
    if (n == 1) { // I win again
        At<char>(0x10de043) = 1;
        At<char>(0x10de042) = 1;
    }
    return 1;
}

void SmokeActions()
{
    const BYTE body[8] = {0x53, 0x83, 0xfe, 0x64, 0x7d, 0x4e, 0xe8, 0x8d};
    const BYTE iwin[8] = {0xb0, 0x01, 0xa2, 0x43, 0xe0, 0x0d, 0x01, 0xa2};
    for (int i = 0; i < 8; ++i) {
        At<BYTE>(0x43ce28 + i) = body[i];
        At<BYTE>(0x43cdf0 + i) = iwin[i];
    }
    Thunk(0x43ce20, reinterpret_cast<const void *>(&FakeCheatRun)); // the first 5 bytes only
    At<char>(0x82ab50) = 1;
    At<DWORD>(0x7abe10) = 0x43cdf0;
    At<int>(0x13125dc) = -1;
    At<short>(0x1312538) = 0x1234;
    char why[200] = "";
    namespace s = emperor::smoke;
    At<unsigned char>(0x10de045) = 0x00;
    Check(!s::Action("win", why, sizeof(why)) && std::strstr(why, "not on the city") && g_cheatArg == -1,
          "smoke win off the city screen: refused, cheat_run not called");
    At<unsigned char>(0x10de045) = 0x01;
    At<int>(0x13124f8) = 1;
    Check(!s::Action("win", why, sizeof(why)) && std::strstr(why, "governed on"), "smoke win while governing on: refused");
    At<int>(0x13124f8) = 0;
    At<int>(0x13125e4) = 1;
    Check(!s::Action("win", why, sizeof(why)) && std::strstr(why, "already won"), "smoke win when won: refused");
    At<int>(0x13125e4) = 0;
    Check(s::Action("win", why, sizeof(why)) && g_cheatArg == 1 && At<char>(0x10de043) == 1,
          "smoke win in the city: cheat_run(1) (__cdecl), cheat_win set");
    g_cheatArg = -1;
    At<DWORD>(0x7abe10) = 0x43cdf1;
    Check(!s::Action("win", why, sizeof(why)) && g_cheatArg == -1, "smoke win, entry 1 not I win again: not called");
    Check(s::Action("lose", why, sizeof(why)) && At<int>(0x13125dc) == 0x573 && At<short>(0x1312534) == 0x573 &&
              At<short>(0x1312536) == 0x572 && At<short>(0x1312538) == 0x1234,
          "smoke lose: lose_reason 0x573 (4 bytes), the two words 0x573 / 0x572, nothing after them");
    Check(!s::Action("lose", why, sizeof(why)), "smoke lose twice: refused");
    At<int>(0x10de014) = 192;
    At<int>(0x10de010) = 144;
    int x = 0, y = 0;
    s::DialogOffset(&x, &y);
    Check(x == 192 && y == 144, "smoke dialog offset (dialog_offset_x / _y)");
}

// --- A deterministic run (games/emperor/deterministic): off without the variable; D1 one tick a frame with the
// real-time test passed; D2 the game's random state in a tick is the simulation's, whatever happened between ticks;
// D3 the same for the C runtime's rand (a fake thread state here); D4 the frame timers on game time.
unsigned g_fakeCrt = 0;
unsigned *FakeCrt() { return &g_fakeCrt; }
int g_fakeDue = 0;
int FakeDue() { return g_fakeDue; }
void FakeTimers() // as frame_timers_update: flag i when now >= last + 20 i
{
    for (int i = 0; i < 51; ++i) {
        At<BYTE>(0x8901cc + i) = 0;
        if (At<DWORD>(0x1156dec) >= At<DWORD>(0x890100 + 4 * i) + 20u * i) {
            At<BYTE>(0x8901cc + i) = 1;
            At<DWORD>(0x890100 + 4 * i) = At<DWORD>(0x1156dec);
        }
    }
}

void DeterministicRun()
{
    namespace dt = emperor::deterministic;
    const DWORD rnd = 0x10c6f8c, iv1 = 0x10c714c, iv2 = 0x10c7148, lastTick = 0x115f540, frameTime = 0x1156dec;
    dt::SetCrtState(&FakeCrt);
    SetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN", L"x");
    SetEnvironmentVariableW(L"IMPRESSIONS_DETERMINISTIC", nullptr);
    dt::Reset();
    Check(!dt::On(), "deterministic: off without the variable");
    g_fakeDue = 3;
    Check(dt::Due(&FakeDue) == 3, "deterministic off: sim_tick_due's own answer");
    At<int>(iv1) = 11;
    dt::TickEnter();
    Check(At<int>(iv1) == 11, "deterministic off: a tick changes nothing");
    dt::TickLeave();
    SetEnvironmentVariableW(L"IMPRESSIONS_DETERMINISTIC", L"2");
    dt::Reset();
    Check(!dt::On(), "deterministic: a value other than 1: off");

    SetEnvironmentVariableW(L"IMPRESSIONS_DETERMINISTIC", (L"0" + std::wstring(399, L' ')).c_str());
    dt::Reset();
    Check(!dt::On(), "deterministic: 0 padded to 400 as a test runner gives it: off");
    SetEnvironmentVariableW(L"IMPRESSIONS_DETERMINISTIC", (L"1" + std::wstring(399, L' ')).c_str());
    dt::Reset();
    Check(dt::On(), "deterministic: 1 padded to 400 as a test runner gives it: on");

    // D1
    At<DWORD>(lastTick) = 0;
    g_fakeDue = 4;
    Check(dt::Due(&FakeDue) == 1, "D1: four ticks owed: one");
    g_fakeDue = 0;
    Check(dt::Due(&FakeDue) == 0, "D1: none (paused, a message): none");
    Check(At<DWORD>(lastTick) + 100000 - GetTickCount() < 1000,
          "D1: the last tick time put 100 s in the past before the game's test");

    // D2, D3: a load, then ticks with other code moving the states in between
    for (DWORD a = rnd; a < 0x10c7150; a += 4) {
        At<DWORD>(a) = a; // the loaded state
    }
    g_fakeCrt = 777; // srand(time) at the start: anything
    dt::AfterLoad();
    auto tickRun = [&](int outsideMoves) { // between ticks: the drawing turns both; in the tick: the simulation does
        At<int>(iv1) = At<int>(iv1) + outsideMoves;
        At<int>(iv2) = At<int>(iv2) - outsideMoves;
        g_fakeCrt += 5 * outsideMoves;
        dt::TickEnter();
        const int seen1 = At<int>(iv1), seen2 = At<int>(iv2);
        const unsigned seenCrt = g_fakeCrt;
        At<int>(iv1) = At<int>(iv1) + 1; // the simulation's own use
        At<int>(iv2) = At<int>(iv2) + 2;
        g_fakeCrt = g_fakeCrt * 3 + 1;
        dt::TickLeave();
        return std::to_string(seen1) + "/" + std::to_string(seen2) + "/" + std::to_string(seenCrt);
    };
    const std::string a1 = tickRun(0), a2 = tickRun(7), a3 = tickRun(1);
    const int afterA = At<int>(iv1);
    Check(a1 == std::to_string(iv1) + "/" + std::to_string(iv2) + "/1",
          "D2, D3: the first tick sees the loaded random state and rand's fixed seed 1");
    for (DWORD a = rnd; a < 0x10c7150; a += 4) {
        At<DWORD>(a) = a;
    }
    g_fakeCrt = 12345; // another start time
    dt::AfterLoad();
    const std::string b1 = tickRun(3), b2 = tickRun(0), b3 = tickRun(9);
    Check(a1 == b1 && a2 == b2 && a3 == b3,
          "D2, D3: the ticks see the same states however much other code turned them between ticks");
    Check(At<int>(iv1) != afterA, "D2: between ticks the outside state is back (the outside moves differ)");
    dt::TickLeave();
    Check(At<int>(iv1) != afterA, "D2: a tick's end with no start swaps nothing");

    // D4: the timers on game time, from one common start
    for (int i = 0; i < 51; ++i) {
        At<DWORD>(0x890100 + 4 * i) = 0x70000000 + 1000 * i; // real times from before the mode: anything
    }
    At<DWORD>(frameTime) = 0x80000000;
    dt::Timers(&FakeTimers);
    Check(At<BYTE>(0x8901cc + 0) == 1 && At<BYTE>(0x8901cc + 1) == 0,
          "D4: the first call: every timer starts at the same time (only timer 0, period 0, set)");
    Check(At<DWORD>(frameTime) == 0x80000000u, "D4: frame_time is the real one again after the call");
    At<DWORD>(frameTime) = 0x80123456; // much later in real time, no tick run
    dt::Timers(&FakeTimers);
    Check(At<BYTE>(0x8901cc + 1) == 0, "D4: real time passing without a tick sets no timer");
    tickRun(0); // one tick: 20 ms of game time
    dt::Timers(&FakeTimers);
    Check(At<BYTE>(0x8901cc + 1) == 1 && At<BYTE>(0x8901cc + 2) == 0, "D4: one tick later: the 20 ms timer set");

    SetEnvironmentVariableW(L"IMPRESSIONS_DETERMINISTIC", nullptr);
    dt::Reset();
    dt::SetCrtState(nullptr);
}

// --- A computer on for more than 24.8 days (games/emperor/uptime): the real detour over the game's rule (signed).
int g_uptimeCalls = 0;
void FakeSignedTimers()
{
    ++g_uptimeCalls;
    for (int i = 0; i < 51; ++i) {
        At<BYTE>(0x8901cc + i) = 0;
        if (static_cast<int>(At<DWORD>(0x1156dec)) >= static_cast<int>(At<DWORD>(0x890100 + 4 * i) + 20u * i)) {
            At<BYTE>(0x8901cc + i) = 1;
            At<DWORD>(0x890100 + 4 * i) = At<DWORD>(0x1156dec);
        }
    }
}

int UptimeFrame(DWORD now) // how many timers fire
{
    At<DWORD>(0x1156dec) = now;
    emperor::uptime::TimersDetour();
    int n = 0;
    for (int i = 0; i < 51; ++i) {
        n += At<BYTE>(0x8901cc + i);
    }
    return n;
}

void LongUptime()
{
    Thunk(0x418aa0, reinterpret_cast<void *>(&FakeSignedTimers));
    At<DWORD>(0x13f8e88) = 0;
    At<DWORD>(0x115f544) = 0;
    At<BYTE>(0x8901cc + 51) = 0x77;
    Check(UptimeFrame(5000) == 51 && UptimeFrame(5010) == 1 && UptimeFrame(5020) == 2 && g_uptimeCalls == 4 - 1,
          "a usual start: the game's own timers");
    Check(At<DWORD>(0x13f8e88) == 0 && At<DWORD>(0x115f544) == 0, "... and the cursor's and arrows' last times not written");
    for (int i = 0; i < 51; ++i) {
        At<DWORD>(0x890100 + 4 * i) = 0; // the game started again
    }
    const DWORD now = 0x80000001u;
    Check(UptimeFrame(now) == 51, "started after 2^31 ms: every timer fires");
    Check(UptimeFrame(now + 10) == 1 && UptimeFrame(now + 20) == 2, "... and then by its own interval");
    Check(At<BYTE>(0x8901cc + 51) == 0x77 && At<DWORD>(0x1156dec) == now + 20, "nothing after the flags, nor frame_time, written");
    Check(At<DWORD>(0x13f8e88) == now - 1000 && At<DWORD>(0x115f544) == now - 1000,
          "the cursor's and arrows' last times one second in the past");
    At<DWORD>(0x13f8e88) = now + 15;
    UptimeFrame(now + 30);
    Check(At<DWORD>(0x13f8e88) == now + 15, "a last time the game wrote is kept");

    // A deterministic run goes through the same hook, on its game time.
    namespace dt = emperor::deterministic;
    SetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN", L"x");
    SetEnvironmentVariableW(L"IMPRESSIONS_DETERMINISTIC", L"1");
    dt::Reset();
    Check(UptimeFrame(now + 50000) == 1 && UptimeFrame(now + 90000) == 1 && At<DWORD>(0x1156dec) == now + 90000,
          "a deterministic run: the real time passing fires only timer 0");
    SetEnvironmentVariableW(L"IMPRESSIONS_DETERMINISTIC", nullptr);
    dt::Reset();
    // A fault in our part: the game's own function has run and goes on running; our part is off.
    for (int i = 0; i < 51; ++i) {
        At<DWORD>(0x890100 + 4 * i) = 0;
    }
    DWORD was = 0;
    void *page = reinterpret_cast<void *>((0x13f8e88 + g_imageShift) & ~0xfffu);
    VirtualProtect(page, 0x1000, PAGE_NOACCESS, &was);
    UptimeFrame(now + 40);
    VirtualProtect(page, 0x1000, was, &was);
    for (int i = 0; i < 51; ++i) {
        At<DWORD>(0x890100 + 4 * i) = 0;
    }
    const int calls = g_uptimeCalls;
    Check(UptimeFrame(now + 50) == 0 && g_uptimeCalls == calls + 1, "after a fault: off, the game's own way");
}

// --- A deterministic run's trace (games/emperor/deterministic_trace): the figures' update call wrapped (the wrapper
// run for real on a made-up figure), the records of a tick's start and end, each update, and a change between ticks.
int g_traceUpdates = 0;
void __attribute__((thiscall)) TraceUpdate(BYTE *figure) // a figure's update, virtual +0x28
{
    ++g_traceUpdates;
    figure[8] = static_cast<BYTE>(figure[8] + 7);
}

void DeterministicTrace()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0); // a fault in the wrapper must not lose the lines before it
    namespace tr = emperor::deterministic_trace;
    using R = tr::Record;
    const DWORD call = 0x4e2902;
    const BYTE code[10] = {0x8b, 0x06, 0x83, 0xc4, 0x04, 0x8b, 0xce, 0xff, 0x50, 0x28};
    for (int i = 0; i < 10; ++i) {
        At<BYTE>(call + i) = code[i];
    }
    static void *vtable[16] = {};
    vtable[0x28 / 4] = reinterpret_cast<void *>(&TraceUpdate);
    static BYTE figs[3][tr::kObjectSize] = {};
    static BYTE *slots[3] = {figs[0], figs[1], figs[2]};
    for (auto &f : figs) {
        void *v = vtable;
        std::memcpy(f, &v, 4);
    }
    figs[1][0x12] = 9;
    At<BYTE *const *>(0x10315e0) = slots;
    At<BYTE *const *>(0x10315e4) = slots + 3;
    wchar_t path[MAX_PATH];
    GetTempPathW(MAX_PATH, path);
    std::wcscat(path, L"impressions_deterministic_trace_test.bin");

    SetEnvironmentVariableW(L"IMPRESSIONS_DETERMINISTIC_TRACE", nullptr);
    Check(!tr::Attach() && !tr::On(), "trace: off without the variable");
    SetEnvironmentVariableW(L"IMPRESSIONS_DETERMINISTIC_TRACE", (std::wstring(path) + std::wstring(300, L' ')).c_str());
    Check(tr::Attach() && tr::On(), "trace: on with a path padded as a test runner gives it");
    Check(At<BYTE>(call) == 0x83 && At<BYTE>(call + 3) == 0x8b && At<BYTE>(call + 5) == 0xe8,
          "trace: the site keeps add esp, 4 and mov ecx, esi, then calls the wrapper");
    if (!tr::On() || At<BYTE>(call + 5) != 0xe8) {
        SetEnvironmentVariableW(L"IMPRESSIONS_DETERMINISTIC_TRACE", nullptr);
        return; // no wrapper to run
    }
    DWORD rel = 0;
    for (int i = 0; i < 4; ++i) {
        rel |= static_cast<DWORD>(At<BYTE>(call + 6 + i)) << (8 * i);
    }
    using Wrapper = void(__attribute__((thiscall)) *)(BYTE *);
    const auto wrapper = reinterpret_cast<Wrapper>(call + g_imageShift + 10 + rel);

    BYTE random[16] = {1, 2, 3};
    tr::Enter(1, random, sizeof(random), 5);
    At<DWORD>(0x10aeee4) = 1;
    wrapper(figs[1]); // as the loop does for slot 1: the figure's own update, between Before and After
    Check(g_traceUpdates == 1 && figs[1][8] == 7, "trace: the wrapper runs the figure's own update once");
    tr::Leave(1, random, sizeof(random), 6);
    figs[2][0x30] = 0x55; // between ticks
    figs[2][0x40] = 0x66;
    tr::Enter(2, random, sizeof(random), 6);
    tr::Leave(2, random, sizeof(random), 6);
    tr::Close();

    std::vector<R> rec;
    if (FILE *f = _wfopen(path, L"rb")) {
        R r{};
        while (std::fread(&r, sizeof(r), 1, f) == 1) {
            rec.push_back(r);
        }
        std::fclose(f);
    }
    DeleteFileW(path);
    Check(rec.size() == 6, "trace: six records (start, update, end, start, a change between ticks, end)");
    if (rec.size() == 6) {
        Check(rec[0].type == tr::kEnter && rec[0].tick == 1 && rec[0].b == 5, "trace: a tick's start with rand's state");
        Check(rec[1].type == tr::kUpdate && rec[1].slot == 1 && rec[1].state == 9 && rec[1].b != rec[1].c &&
                  rec[1].d == 7 && rec[1].a == reinterpret_cast<DWORD>(vtable),
              "trace: the update: slot, state, class, the object changed, +8 after");
        Check(rec[2].type == tr::kLeave && rec[3].type == tr::kEnter && rec[3].tick == 2, "trace: end, then start");
        Check(rec[4].type == tr::kOutside && rec[4].slot == 2 && rec[4].a == 0x30 && rec[4].b == 0x40 &&
                  rec[4].c == 2,
              "trace: the change between ticks: the slot, first and last offset, two bytes");
        Check(rec[0].d != rec[3].d, "trace: the figures' hash moves with them");
    }
    SetEnvironmentVariableW(L"IMPRESSIONS_DETERMINISTIC_TRACE", nullptr);
}

// --- An automatic run's save at a day (games/emperor/save_at): the variable, the day count from the first tick, the
// request and the file name at the right tick, the broken loop bound. The game's sim_after_tick is not called here:
// BeforeTick, the text select and AfterTick are driven as the detour drives them.
void SaveAtDay()
{
    namespace sa = emperor::save_at;
    sa::Asked a;
    Check(sa::Parse(L"off", &a) && !a.on, "save at: off parses, nothing asked");
    Check(sa::Parse(L"90", &a) && a.on && a.days == 90 && !a.brk, "save at: 90");
    Check(sa::Parse(L"90,break", &a) && a.on && a.days == 90 && a.brk, "save at: 90,break");
    Check(!sa::Parse(L"0", &a) && !sa::Parse(L"-3", &a) && !sa::Parse(L"90,brake", &a) && !sa::Parse(L"", &a) &&
              !sa::Parse(L"9x", &a) && !sa::Parse(L"100001", &a),
          "save at: 0, negative, a wrong word, empty, junk and too many days are refused");

    const DWORD days = 0xc82ef4, request = 0x13125ec, ticks = 0x115f550, selected = 0x10c73c8, bound = 0x4e2947;
    const BYTE cmp2000[5] = {0xe8, 0xb4, 0x22, 0x07, 0x00}; // call 0x554c00 (the list's size)
    char why[200] = "";
    auto run = [&](const wchar_t *value) {
        SetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN", L"x");
        SetEnvironmentVariableW(L"IMPRESSIONS_SAVE_AT", value);
        for (int i = 0; i < 5; ++i) {
            At<BYTE>(bound + i) = cmp2000[i];
        }
        At<int>(days) = 100;
        At<int>(request) = 1;
        At<int>(ticks) = 5000;
        sa::Attach();
    };
    auto tick = [&](bool ran, bool newDay) { // one call of sim_after_tick: a tick that ran or a load's call
        if (ran) {
            At<int>(ticks) = At<int>(ticks) + 1;
        }
        if (newDay) {
            At<int>(days) = At<int>(days) + 1;
        }
        sa::BeforeTick();
        const char *name = sa::Text(53, 3, "autosave_1.sav"); // the game asks for its file name (it saves or not)
        const bool asked = At<int>(request) == 0;
        if (asked) {
            Check(std::strcmp(name, "compare.sav") == 0 &&
                      std::strcmp(At<const char *>(selected), "compare.sav") == 0,
                  "save at: the file name compare.sav, also where the game reads it");
            At<int>(request) = 1; // the game saved
        }
        sa::AfterTick();
        return asked;
    };

    run(L"3");
    Check(sa::Wait("saved", why, sizeof(why)) == 0, "save at 3: waiting");
    Check(!tick(false, false) && !tick(false, false), "save at: a load's calls (no tick) start nothing");
    Check(!tick(true, false), "save at: the first tick that ran sets the start (day 100)");
    Check(!tick(true, true) && !tick(true, true), "save at: day 1 and 2 passed: no save");
    Check(std::strcmp(sa::Text(53, 3, "autosave_1.sav"), "autosave_1.sav") == 0,
          "save at: the game's own name while no save is under way");
    Check(tick(true, true), "save at: day 3 passed: the request set to 0 at that tick");
    Check(sa::Wait("saved", why, sizeof(why)) == 1, "save at: saved");
    Check(!tick(true, true), "save at: only once");
    Check(At<BYTE>(bound) == 0xe8 && At<BYTE>(bound + 1) == 0xb4, "save at without break: the loop bound untouched");
    Check(sa::Wait("other", why, sizeof(why)) == -1, "save at: an unknown condition never holds");

    run(L"4,break");
    tick(true, false);
    tick(true, true);
    Check(At<BYTE>(bound) == 0xe8, "save at 4,break: day 1: the bound still the list's size");
    tick(true, true);
    Check(At<BYTE>(bound) == 0xb8 && At<BYTE>(bound + 1) == 0xe8 && At<BYTE>(bound + 2) == 0x03,
          "save at 4,break: day 2: the bound 1000 (mov eax, 1000)");
    tick(true, true);
    Check(tick(true, true) && sa::Wait("saved", why, sizeof(why)) == 1, "save at 4,break: saved on day 4");

    run(L"4,break");
    At<BYTE>(bound + 1) = 0xb5;
    sa::Attach();
    Check(sa::Wait("saved", why, sizeof(why)) == -1 && std::strstr(why, "loop bound"),
          "save at break: another loop bound refuses at once");

    run(L"soon");
    Check(sa::Wait("saved", why, sizeof(why)) == -1 && std::strstr(why, "is not off"), "save at: a wrong value refused");
    run(L"off    ");
    Check(sa::Wait("saved", why, sizeof(why)) == -1 && !tick(true, true), "save at: off (padded): nothing, never saved");

    run(L"2");
    tick(true, false);
    tick(true, true);
    At<int>(days) = At<int>(days) + 1;
    sa::BeforeTick();
    sa::AfterTick(); // the game did not ask for the file name
    Check(sa::Wait("saved", why, sizeof(why)) == -1 && std::strstr(why, "did not ask"),
          "save at: a save the game did not write by our name fails the wait");

    SetEnvironmentVariableW(L"IMPRESSIONS_SAVE_AT", nullptr);
    SetEnvironmentVariableW(L"IMPRESSIONS_AUTORUN", nullptr);
    sa::Attach();
    Check(sa::Wait("saved", why, sizeof(why)) == -1, "save at: no variable, nothing asked");
}

// --- The notice boxes with core/ui/notice. city_warning_show_text(text, flag) is
// __cdecl (2 arguments, ret), text_get_width __cdecl (2); image_get_id __thiscall (ecx = the image table, 1 argument,
// ret 4): the fakes are the same (__fastcall with an unused edx for __thiscall).
constexpr DWORD aNoticeSlots = 0x1192778, aWarnings = 0x10de131;
int g_noticeCalls = 0, g_noticeWarnings = -1;

void __cdecl FakeShowText(const char *text, char)
{
    RecordDraw("notice", text);
    ++g_noticeCalls;
    g_noticeWarnings = At<BYTE>(aWarnings);
    if (Fires("city_warning_show_text")) {
        Fault();
    }
    if (At<BYTE>(aWarnings) == 0) {
        return;
    }
    for (int k = 0; k < 5; ++k) {
        const DWORD slot = aNoticeSlots + k * 0x78;
        if (At<short>(slot + 6) != 0) {
            continue;
        }
        At<short>(slot + 6) = 1;
        At<short>(slot) = -1;
        std::strncpy(reinterpret_cast<char *>(slot + 0x12 + g_imageShift), text, 99);
        return;
    }
}
int __fastcall FakeNoticeImageId(void *, void *, int id)
{
    return id;
}
int __cdecl FakeNoticeWidth(const char *text, int font)
{
    RecordDraw("width", text, 0, 0, 0, font);
    return static_cast<int>(std::strlen(text)) * 7;
}

void NoticeBoxes()
{
    Thunk(0x547d30, reinterpret_cast<const void *>(&FakeShowText));
    Thunk(0x408170, reinterpret_cast<const void *>(&FakeNoticeImageId));
    Thunk(0x527a80, reinterpret_cast<const void *>(&FakeNoticeWidth));
    At<BYTE>(aWarnings) = 0; // the player's warnings off
    emperor::notice::InstallForTest();
    core::ui::notice::Post("Emperor test");
    core::ui::notice::OnFrame();
    Check(g_noticeCalls == 1 && g_noticeWarnings == 1 && At<BYTE>(aWarnings) == 0,
          "shown with the switch on for the call only; off again afterwards");
    Check(At<short>(aNoticeSlots + 6) == 1 && At<short>(aNoticeSlots) == -1 && At<short>(aNoticeSlots + 0xa) == 200,
          "the box: slot 0, id -1, 84 px -> 200");
    core::ui::notice::Post("Red", true);
    core::ui::notice::OnFrame();
    Check(At<short>(aNoticeSlots + 0x78) == 5, "a red one: id 5 (the game's red warning font)");
    Check(LogContains("notice: the game's warnings are off; ours are shown all the same"), "log: the switch was off");

    g_fault = "city_warning_show_text";
    core::ui::notice::Post("faults");
    core::ui::notice::OnFrame();
    Check(At<BYTE>(aWarnings) == 0, "a fault in the game's call: the Warnings switch put back (off)");
    Check(LogContains("feature \"notices in the game's boxes (core/ui/notice)\" switched off"), "log: notices off");
    const int calls = g_noticeCalls, caption = core::output::g_captionNotices;
    core::ui::notice::Post("after");
    core::ui::notice::OnFrame();
    Check(g_noticeCalls == calls && core::output::g_captionNotices == caption + 1,
          "afterwards: our caption line, the game not called");
}

// --- The difficulty and auto defend (games/emperor/options_original and options_entry on core/options/game_options).
// difficulty_step 0x401f80 is __cdecl with no arguments, and so is the fake; lang_get_string 0x5278b0 is
// __cdecl(group, index).
constexpr DWORD aDifficultyE = 0x10de2e0, aDifficultyLowestE = 0x1312620, aButtonParamE = 0x10c6f60,
                aAutoCombatE = 0x10de2e8, aInvasionAE = 0x1312564, aInvasionBE = 0x1312780, aGameScreenE = 0x10de045,
                aEditorE = 0x88ec38, aMultiplayerE = 0x10bc348 + 0x10, aRedrawE = 0x10de036;
std::vector<int> g_difficultyStepsE; // button_param at each call
void __cdecl FakeDifficultyStepE() // as 0x401f80: button_param 0 up, else down, clamped to 0..4
{
    const int p = At<int>(aButtonParamE);
    g_difficultyStepsE.push_back(p);
    At<int>(aDifficultyE) = std::max(0, std::min(4, At<int>(aDifficultyE) + (p == 0 ? 1 : -1)));
}
const char *__cdecl FakeLangE(int group, int index)
{
    static char buf[32];
    std::snprintf(buf, sizeof(buf), "%d,%d", group, index);
    return accents::Game(buf);
}

void DifficultyOptions()
{
    namespace go = core::options::game_options;
    Thunk(0x401f80, reinterpret_cast<void *>(&FakeDifficultyStepE));
    Thunk(0x5278b0, reinterpret_cast<void *>(&FakeLangE));
    At<int>(aDifficultyE) = 2;
    At<int>(aDifficultyLowestE) = 2;
    At<int>(aButtonParamE) = 9;
    At<unsigned char>(aAutoCombatE) = 0;
    At<int>(aInvasionAE) = 0;
    At<int>(aInvasionBE) = 0;
    At<char>(aGameScreenE) = 1;
    At<int>(aEditorE) = 0;
    At<int>(aMultiplayerE) = 0;
    emperor::options_text::Register(); // Yongle's own texts (options_window's Attach does it in the DLL)
    emperor::options_original::AttachForTest();

    std::vector<core::options::Row> rows;
    go::DifficultyRows(rows);
    Check(rows.size() == 2 && rows[0].choices.size() == 5 && rows[0].choices[0] == "153,1" &&
              rows[0].choices[4] == "153,5" && rows[0].defaultValue == 2 && rows[1].id == "auto_defend",
          "difficulty: in the city, single player: the game's five levels (group 153), default Normal; auto defend");
    Check(rows[1].help.find("Turn it off before you remove Yongle") != std::string::npos,
          "difficulty: Yongle's auto defend text says to turn it off first");
    // Not shown: multiplayer, the editor, the other screens; shown with a company or a god selected.
    struct Case {
        int screen, editor, multi;
        bool shown;
        const char *what;
    } cases[] = {
        {1, 0, 1, false, "difficulty: multiplayer: none"},
        {1, 1, 0, false, "difficulty: the map editor: none"},
        {0x00, 0, 0, false, "difficulty: the main menu: none"},
        {0x35, 0, 0, false, "difficulty: the briefing: none"},
        {0x14, 0, 0, false, "difficulty: the China map: none"},
        {0x48, 0, 0, true, "difficulty: a company selected: shown"},
        {0x49, 0, 0, true, "difficulty: a god selected: shown"},
    };
    for (const Case &c : cases) {
        At<char>(aGameScreenE) = static_cast<char>(c.screen);
        At<int>(aEditorE) = c.editor;
        At<int>(aMultiplayerE) = c.multi;
        std::vector<core::options::Row> r;
        go::DifficultyRows(r);
        Check(r.empty() != c.shown, c.what);
    }
    At<char>(aGameScreenE) = 1;
    At<int>(aEditorE) = 0;
    At<int>(aMultiplayerE) = 0;

    const core::options::Row &level = rows[0], &defend = rows[1];
    level.value.set(level.value.ctx, 0);
    Check(At<int>(aDifficultyE) == 0 && g_difficultyStepsE.size() == 2 && g_difficultyStepsE[1] == 1 &&
              At<int>(aButtonParamE) == 9 && At<int>(aDifficultyLowestE) == 0,
          "difficulty: Normal -> Very Easy: two steps down, button_param back, lowest Very Easy");
    g_difficultyStepsE.clear();
    level.value.set(level.value.ctx, 4);
    Check(At<int>(aDifficultyE) == 4 && g_difficultyStepsE.size() == 4 && At<int>(aDifficultyLowestE) == 0,
          "difficulty: up to Very Hard: four steps, the lowest stays Very Easy");

    // Auto Combat: our own switch (0 / 1, the army panel drawn again); not while enemies attack.
    At<char>(aRedrawE) = 0;
    defend.value.set(defend.value.ctx, 1);
    Check(At<unsigned char>(aAutoCombatE) == 1 && At<char>(aRedrawE) == 1, "auto combat: on (1), screen redrawn");
    At<int>(aInvasionAE) = 2;
    defend.value.set(defend.value.ctx, 0);
    Check(At<unsigned char>(aAutoCombatE) == 1 && LogContains("enemies are attacking"),
          "auto combat: while enemies attack: stays on (logged)");
    At<int>(aInvasionAE) = 0;
    defend.value.set(defend.value.ctx, 0);
    Check(At<unsigned char>(aAutoCombatE) == 0, "auto combat: off (0) after the attack");

    // The single-player Options menu: General, Video, Audio, Hotkeys, Difficulty, Autosave, Auto defend; Autosave and
    // Auto defend keep the drop-down open (+8).
    const core::ui::game_menu_layout::MenuItem *items = nullptr;
    const int n = emperor::options_entry::SingleItemsForTest(&items);
    const short want[] = {20, 21, 22, 23, 25, 24, 26};
    bool order = n == 7;
    for (int k = 0; order && k < 7; ++k) {
        order = items[k].text == want[k] && items[k].y == 20 * k;
    }
    Check(order && items[5].flags == 1 && items[6].flags == 1 && items[4].flags == 0 &&
              reinterpret_cast<DWORD>(items[5].handler) == 0x449460,
          "menu: General, Video, Audio, Hotkeys, Difficulty, Autosave (the game's), Auto defend; 20 px apart");
    for (int k = 0; k < 60; ++k) {
        accents::See("menu", emperor::options_entry::MenuTextForTest(k, &FakeLangE));
    }
    Check(std::strcmp(emperor::options_entry::MenuTextForTest(25, &FakeLangE), "Difficulty") == 0 &&
              std::strcmp(emperor::options_entry::MenuTextForTest(26, &FakeLangE), "Auto Defend - OFF") == 0,
          "menu: the texts Difficulty and Auto Defend - OFF");
    At<int>(0xa59a40) = 0; // dropdown_input clears it before the item
    items[6].handler();
    Check(At<unsigned char>(aAutoCombatE) == 1 && At<int>(0xa59a40) == 1 &&
              std::strcmp(emperor::options_entry::MenuTextForTest(26, &FakeLangE), "Auto Defend - ON") == 0,
          "menu: Auto Defend switches it on, keeps the drop-down open (0xa59a40), the item says ON");
    At<int>(aInvasionBE) = 1;
    At<int>(0xa59a40) = 0;
    items[6].handler();
    Check(At<unsigned char>(aAutoCombatE) == 1 && At<int>(0xa59a40) == 0,
          "menu: ... not while enemies attack (the drop-down closes)");
    At<int>(aInvasionBE) = 0;
    items[4].handler(); // the window is not attached in this test: nothing, logged
    Check(LogContains("the Options menu's Difficulty does nothing"),
          "menu: Difficulty without the window: nothing, logged");
}

// --- The Hotkeys window's page (built by the core from Emperor's actions). The overlays' names are the game's texts
// (FakeLangE: "group,index"); our five keys first in Global hotkeys. KEY_PAGE_DUMP=1 prints every row (to compare
// the page before and after a change of how it is built).
const char *__cdecl FakeLangKeysE(int group, int index) // "See ..." as the game's group 14; group 59 without it
{
    static char buf[32];
    std::snprintf(buf, sizeof(buf), group == 14 ? "See name %d,%d" : "name %d,%d", group, index);
    return accents::Game(buf);
}

// The options window's pages, named with their keys; with accents also a preview's words (FakeLangE's texts).
// Our texts in the game's own boxes: the questions before leaving a city, the question before a save is written over
// (the game's texts), a notice, the zoom made and rewritten in place, the Display options dialog.
int __cdecl FakeTextLines(const char *text)
{
    RecordDraw("lines", text);
    return static_cast<int>(std::strlen(text));
}
void __cdecl FakeTextCopy(const char *text, char *out, int n)
{
    RecordDraw("copy", text);
    std::memcpy(out, text, static_cast<size_t>(n) + 1);
}
void __cdecl FakeTextCentered(const char *text, int x, int y, int width, int font, int, int)
{
    RecordDraw("text", text, x, y, width, font);
}
void __cdecl FakeDraws()
{
}

void OurBoxes()
{
    PlantMultiplayerEntry(2);
    FakesForMultiplayerEntry(); // the game's box, the widths and the font's image
    Thunk(0x5278b0, reinterpret_cast<void *>(&FakeLangE));
    emperor::game_menu::MenuExit();
    Check(g_modal.calls == 1 && g_modal.buttons == 4 && At<char>(0x10de045) != 0x54, "exit: asked, Yes and No");
    emperor::game_menu::MenuMainMenu();
    emperor::game_menu::MenuReplay();
    Check(g_modal.calls == 3 && g_modal.buttons == 4, "to the main menu, replay: asked");
    // A mission that cannot be replayed: said in place of the question.
    using core::options::replay::Answer;
    At<int>(0x10de01c) = 1920;
    emperor::game_menu::SetReplayCheck([] { return Answer::MissingCity(emperor::options_text::kReplayMissingCity); });
    emperor::game_menu::MenuReplay();
    Check(g_modal.calls == 4 && g_modal.buttons == 0, "replay, the city it starts with is missing: said, not asked");
    accents::See("the box", g_modal.text.c_str());
    emperor::game_menu::SetReplayCheck([] { return Answer::MissingFile("Xia.pak", "Campaigns"); });
    emperor::game_menu::MenuReplay();
    Check(g_modal.calls == 5 && g_modal.buttons == 0 && g_modal.text.find("Xia.pak") != std::string::npos,
          "... a file is missing: its name said");
    emperor::game_menu::SetReplayCheck([] { return Answer::Yes(); });
    emperor::game_menu::MenuReplay();
    Check(g_modal.calls == 6 && g_modal.buttons == 4, "... nothing missing: asked");
    emperor::game_menu::SetReplayCheck(nullptr);
    Check(!emperor::game_menu::AskSaveOver() && g_modal.calls == 7, "a save written over: asked");

    Thunk(0x547d30, reinterpret_cast<const void *>(&FakeShowText));
    Thunk(0x527b70, reinterpret_cast<const void *>(&FakeTextLines));
    Thunk(0x5279d0, reinterpret_cast<const void *>(&FakeTextCopy));
    At<BYTE>(aWarnings) = 1;
    emperor::notice::InstallForTest();
    core::ui::notice::Post(core::ui::notice::kSaveDamaged);
    core::ui::notice::OnFrame();
    const int calls = g_noticeCalls;
    core::ui::notice::Zoom(50);
    core::ui::notice::OnFrame();
    core::ui::notice::Zoom(125);
    core::ui::notice::OnFrame();
    const char *const slot = reinterpret_cast<const char *>(aNoticeSlots + 0x78 + 0x12 + g_imageShift);
    accents::See("the zoom's box", slot);
    Check(calls == 1 && g_noticeCalls == 2 && std::strstr(slot, "125%"), "a notice; the zoom's box rewritten in place");

    Thunk(0x5282a0, reinterpret_cast<const void *>(&FakeTextCentered));
    for (const DWORD at : {0x5363f0, 0x536180, 0x535f50, 0x413960, 0x5bf860}) {
        Thunk(at, reinterpret_cast<const void *>(&FakeDraws)); // the panel, the buttons, the game's own texts, the arrows
    }
    At<int>(0x10de01c) = 1920;
    At<int>(0x10de018) = 1080;
    Check(emperor::display_options::DrawForTest(), "the Display options dialog drawn");
}

// The pause banner measured in a language: text_get_width __cdecl (text, font), the font's id = its group.
int g_bannerFont = 0, g_bannerLetter = 7;
int __cdecl FakeBannerWidth(const char *text, int font)
{
    g_bannerFont = font;
    return static_cast<int>(std::strlen(text)) * g_bannerLetter;
}

int __cdecl FaultyBannerWidth(const char *, int)
{
    return *static_cast<volatile int *>(nullptr);
}

// An error while the banner is measured: the game's own text from then on.
void BannerFault()
{
    Thunk(0x408170, reinterpret_cast<void *>(&FakeImageGetId));
    Thunk(0x527a80, reinterpret_cast<void *>(&FakeBannerWidth));
    core_config_load(nullptr);
    emperor::keys::RegisterSettings();
    Check(std::strstr(emperor::options_entry::BannerForTest(&FakeLangE), "Game paused ('") != nullptr, "the banner: our text");
    Thunk(0x527a80, reinterpret_cast<void *>(&FaultyBannerWidth));
    core::lang::g_lookup.store([](const core::lang::Str &s) -> const char * { return s.english; });
    const std::string first = emperor::options_entry::BannerForTest(&FakeLangE);
    Thunk(0x527a80, reinterpret_cast<void *>(&FakeBannerWidth));
    const std::string second = emperor::options_entry::BannerForTest(&FakeLangE);
    core::lang::g_lookup.store(nullptr);
    Check(first == "13,2" && second == "13,2", "... an error while it is measured: the game's own text, also after it");
}

// The settings' texts (the core's settings, the keys and the game layer's own table).
void SettingTexts()
{
    Thunk(0x408170, reinterpret_cast<void *>(&FakeImageGetId));
    Thunk(0x527a80, reinterpret_cast<void *>(&FakeBannerWidth));
    core_config_load(nullptr);
    emperor::keys::RegisterSettings();
    emperor::options_text::Register();
    Check(accents::AskSettingTexts() > 60, "settings' texts: every registered setting asked");
    // The pause banner with one key, two and none, as the game gets it.
    namespace cs = core::settings;
    const int pause = cs::Find("keys", "pause");
    bool banners = pause >= 0;
    for (const char *keys : {"P", "Space, P", "none"}) {
        cs::Request(pause, keys, false);
        cs::RunPending();
        const char *const text = emperor::options_entry::BannerForTest(&FakeLangE);
        banners = banners && text && std::strstr(text, "ame paused");
        accents::See("banner", text);
    }
    Check(banners, "the pause banner's three texts");
    cs::Request(pause, "Space, P", false);
    cs::RunPending();
    g_bannerLetter = 12;
    const char *const wide = emperor::options_entry::BannerForTest(&FakeLangE);
    accents::Must(g_bannerFont == 0x1e14 && std::strstr(wide, "'Space' key"), "the pause banner wider than its panel: one key");
    Check(g_bannerFont == 0x1e14 && std::strcmp(wide, "Game paused ('Space' key continues)") == 0,
          "the pause banner wider than its panel: one key, in English too");
    g_bannerLetter = 14;
    Check(std::strcmp(emperor::options_entry::BannerForTest(&FakeLangE), "Game paused") == 0,
          "... and none when that is too wide as well");
    g_bannerLetter = 7;
}

void OptionsPages()
{
    Thunk(0x5278b0, reinterpret_cast<void *>(&FakeLangE));
    emperor::options_text::Register();
    emperor::options_original::AttachForTest();
    const auto pages = accents::SeePages(emperor::options_window::PagesForTest());
    bool keys = !pages.empty();
    for (const auto &page : pages) {
        for (const auto &c : page.categories) {
            keys = keys && c.key.empty() == c.name.empty();
        }
    }
    Check(keys, "options pages: every category that has a name has its key");
    core::options::save_preview::Preview p;
    std::string city, date, campaign;
    p.city = accents::Game("Anyang");
    p.campaign = accents::Game("A campaign");
    emperor::save_preview_host::WordsForTest(p, &city, &date, &campaign);
    Check(city == "Anyang" && campaign == "A campaign", "a preview's city and campaign: the save's own names");
    for (const std::string &t : {city, date, campaign}) {
        accents::SeeShown("preview", t);
    }
}

void KeyPage()
{
    namespace cs = core::settings;
    using cs::Effect;
    using cs::Item;
    using cs::Type;
    static const core_game_info kYongle = {"emperor", "Yongle", "dev", L"Yongle", L"emperor_engine.ini",
                                           "emperor_engine.ini", 1024, 768, nullptr, nullptr, nullptr, nullptr,
                                           nullptr};
    core_game_set(&kYongle);
    const struct {
        const char *section, *key, *label;
    } ours[] = {{"ui", "panel_key", "Debug panel: key"},
                {"debug", "screenshot_key", "Screenshot: key"},
                {"debug", "report_key", "Report screenshot: key"},
                {"ui", "city_picture_key", "Full city screenshot: key"},
                {"ui", "minimap_picture_key", "Minimap screenshot: key"}};
    for (const auto &o : ours) { // stand-ins for the core's (core/config) and city_picture's own
        Item it{};
        it.section = o.section;
        it.key = o.key;
        it.label = o.label;
        it.help = "";
        it.type = Type::Hotkey;
        it.defaultValue = "";
        it.effect = Effect::Live;
        it.inPanel = it.editable = true;
        cs::Register(it);
    }
    emperor::keys::RegisterSettings();
    Thunk(0x5278b0, reinterpret_cast<void *>(&FakeLangKeysE));
    emperor::options_text::Register();
    emperor::options_original::AttachForTest();
    const auto pages = accents::SeePages(emperor::options_window::KeyPagesForTest());
    Check(pages.size() == 1 && pages[0].categories.size() == 1, "key page: one page, one category");
    if (pages.size() != 1 || pages[0].categories.size() != 1) {
        return;
    }
    const auto &rows = pages[0].categories[0].rows;
    const bool dump = std::getenv("KEY_PAGE_DUMP") != nullptr;
    int headers = 0, keys = 0;
    for (const core::options::Row &r : rows) {
        headers += r.kind == core::options::Kind::Header ? 1 : 0;
        keys += r.kind == core::options::Kind::Key ? 1 : 0;
        if (dump) {
            std::printf("ROW %d|%s|%s|%s|%s|%s\n", static_cast<int>(r.kind), r.id.c_str(), r.label.c_str(),
                        r.help.c_str(), r.rightLabel.c_str(), r.rightLabel2.c_str());
        }
    }
    Check(headers == 7 && rows[0].kind == core::options::Kind::Columns && rows[1].label == "Arrow keys",
          "key page: the column titles, then seven sections from Arrow keys");
    Check(keys == core::input::keys::ActionCount() + 5, "key page: every action and our five keys");
}

// games/emperor/message_box: the side panel's messages, as many as fit, on fakes of the game's message list
// functions (sidebar_list_draw's loop as the game has it, calling whatever its call at 0x4490c0 names).
constexpr DWORD aMsgList = 0xa59758, aMsgCount = 0x1192b30, aMsgNumbers = 0x1192b88, aMsgWrap = 0x10c73d4,
                aMsgLineHeight = 0x10c72c8, aMsgRedraw = 0x10de036, aMsgBoxMode = 0x115f58c, aMsgPressed = 0x10de06f,
                aMsgMouseX = 0x10de0a0, aMsgMouseY = 0x10de09c, aMsgWidth = 0x10de01c;
constexpr int kMsgLineH = 11, kMsgMax = 12;

struct MsgFake {
    const char *text[kMsgMax];
    bool hidden[kMsgMax];   // message_display_mode answers 0
    int drawn;              // text_draw_wrapped calls
    int drawnY[16];
    char drawnText[16];
    int listDraw, listInput;
    int calls;              // the game loop's calls at 0x4490c0
    int handle, handleResult, handleX, handleY;
    DWORD handleTable;
    int open, openIndex;
} g_msg;

int MsgIndexOf(void *m)
{
    return static_cast<int>((reinterpret_cast<DWORD>(m) - (aMsgNumbers + g_imageShift)) / 0x40);
}
int __fastcall FakeDisplayMode(void *, void *, void *m)
{
    return g_msg.hidden[MsgIndexOf(m)] ? 0 : 1;
}
int __cdecl FakeTextId(int number)
{
    return number == 99 ? -1 : number;
}
int __cdecl FakeCharWidth(int, int font)
{
    if (Fires("char_width")) {
        Fault();
    }
    return font == 0x1e16 ? 6 : 1;
}
int MsgSix(unsigned char, void *)
{
    return 6;
}
void __cdecl FakeWrapped(const char *text, int, int y, int w, int, int)
{
    const int k = g_msg.drawn++ & 15;
    g_msg.drawnY[k] = y;
    g_msg.drawnText[k] = text[0];
    At<int>(aMsgLineHeight) = kMsgLineH;
    const int lines = core::ui::message_rows::WrapLines(reinterpret_cast<const unsigned char *>(text), w, &MsgSix,
                                                        nullptr);
    At<int>(aMsgWrap) = At<int>(aMsgWrap) + lines * (5 + kMsgLineH);
}
int __cdecl FakeHandle(int x, int y, void *table, int)
{
    ++g_msg.handle;
    g_msg.handleX = x;
    g_msg.handleY = y;
    g_msg.handleTable = reinterpret_cast<DWORD>(table) - g_imageShift;
    return g_msg.handleResult;
}
void __cdecl FakeOpen(int index)
{
    ++g_msg.open;
    g_msg.openIndex = index;
}
// sidebar_list_draw as the game has it (without the date and the arrows): from the first shown on, each message
// that passes its two checks is drawn by the call at 0x4490c0, until +0x14 have been drawn.
void __fastcall FakeListDraw(void *p, void *)
{
    ++g_msg.listDraw;
    volatile int *list = static_cast<volatile int *>(p);
    using Wrapped = void(__cdecl *)(const char *, int, int, int, int, int);
    const DWORD call = 0x4490c0 + g_imageShift;
    const Wrapped target = reinterpret_cast<Wrapped>(call + 5 + *reinterpret_cast<const int *>(call + 1));
    At<int>(aMsgWrap) = 0;
    int seen = 0, drawn = 0;
    for (int i = 0; i < At<int>(aMsgCount); ++i) {
        void *m = const_cast<BYTE *>(&At<BYTE>(aMsgNumbers + i * 0x40));
        const int number = *static_cast<short *>(m);
        if (FakeDisplayMode(nullptr, nullptr, m) == 0 || number < 0 || FakeTextId(number) < 0 || ++seen <= list[6]) {
            continue;
        }
        ++g_msg.calls;
        target(g_msg.text[i], list[0] + 5, list[1] + 5 + At<int>(aMsgWrap), list[2], 0x1e16, 0);
        if (++drawn >= list[5]) {
            break;
        }
    }
}
void __fastcall FakeListInput(void *, void *)
{
    ++g_msg.listInput;
}

void MsgList(int x, int y, int w, int h, int canShow, int first)
{
    volatile int *l = &At<int>(aMsgList);
    l[0] = x;
    l[1] = y;
    l[2] = w;
    l[3] = h;
    l[4] = canShow;
    l[5] = 1; // as sidebar_list_layout leaves it
    l[6] = first;
    At<BYTE>(aMsgList + 0x1c) = 0;
}

void MsgSet(int count)
{
    At<int>(aMsgCount) = count;
    for (int i = 0; i < count; ++i) {
        At<short>(aMsgNumbers + i * 0x40) = static_cast<short>(i == 4 ? 99 : 10 + i); // message 4: no text
    }
}

void MsgReset()
{
    g_msg.drawn = 0;
    g_msg.listDraw = g_msg.listInput = g_msg.handle = g_msg.open = g_msg.calls = 0;
    g_msg.openIndex = -1;
    At<BYTE>(aMsgRedraw) = 0;
}

void MsgClick(int x, int y)
{
    At<int>(aMsgMouseX) = x;
    At<int>(aMsgMouseY) = y;
    At<char>(aMsgPressed) = 1;
}

void SidePanelMessages()
{
    using List = void(__fastcall *)(void *, void *);
    int n = 0;
    const emperor::Detour *d = emperor::message_box::Detours(&n);
    const List draw = DetourOf<List>(d, n, "sidebar_list_draw");
    const List input = DetourOf<List>(d, n, "sidebar_list_input");
    void *list = const_cast<int *>(&At<int>(aMsgList));

    // The sites as the game has them; message_open's first bytes wrong first: nothing may change.
    Plant(0x448f40, {0xa1, 0x30, 0x2b, 0x19, 0x01, 0x81, 0xec, 0x28});
    Plant(0x449160, {0x53, 0x55, 0x56, 0x8b, 0xf1, 0xbb, 0x01, 0x00});
    Plant(0x4490c0, {0xe8, 0x7b, 0xfc, 0x0d, 0x00, 0x8b, 0x44, 0x24});
    Plant(0x528d40, {0x51, 0x53, 0x8b, 0x5c, 0x24, 0x14, 0x55, 0x8b});
    Plant(0x527b90, {0x8b, 0x44, 0x24, 0x04, 0x84, 0xc0, 0x75, 0x03});
    Plant(0x44a170, {0x53, 0x55, 0x8b, 0x6c, 0x24, 0x18, 0x33, 0xdb});
    Plant(0x546da0, {0x53, 0x55, 0x56, 0x57, 0x8b, 0x7c, 0x24, 0x14});
    Plant(0x4a5960, {0x8b, 0x44, 0x24, 0x04, 0x3d, 0xe6, 0x07, 0x00});
    Plant(0x5476b0, {0x8b, 0x44, 0x24, 0x04, 0x8b, 0x0d, 0x30, 0x2c});
    Check(!emperor::message_box::AttachForTest() && At<BYTE>(0x4490c1) == 0x7b && At<BYTE>(0x4490c4) == 0x00 &&
              !emperor::message_box::ActiveForTest() && LogContains("message_open at 0x5476b0 does not match"),
          "a site not as expected: nothing changed, the game's own box");
    Plant(0x5476b0, {0x8b, 0x44, 0x24, 0x04, 0x8b, 0x0d, 0x30, 0x2b});
    Check(emperor::message_box::AttachForTest() && emperor::message_box::ActiveForTest() &&
              At<BYTE>(0x4490c0) == 0xe8 && At<BYTE>(0x4490c5) == 0x8b &&
              !(At<BYTE>(0x4490c1) == 0x7b && At<BYTE>(0x4490c2) == 0xfc),
          "attached: the call at 0x4490c0 is ours, the next instruction untouched");
    Thunk(0x448f40, reinterpret_cast<void *>(&FakeListDraw));
    Thunk(0x449160, reinterpret_cast<void *>(&FakeListInput));
    Thunk(0x528d40, reinterpret_cast<void *>(&FakeWrapped));
    Thunk(0x527b90, reinterpret_cast<void *>(&FakeCharWidth));
    Thunk(0x44a170, reinterpret_cast<void *>(&FakeHandle));
    Thunk(0x546da0, reinterpret_cast<void *>(&FakeDisplayMode));
    Thunk(0x4a5960, reinterpret_cast<void *>(&FakeTextId));
    Thunk(0x5476b0, reinterpret_cast<void *>(&FakeOpen));

    // Ten messages of two lines each at 180 px (6 px a letter): 32 rows, 38 with the gap. The box at 1024: (814, 462)
    // 180 x 270; text from row 467, the last row a message may take 462 + 270 - 5 = 727.
    static const char kTwo[] = "aaaaaaaaaa bbbbbbbbbb cccccccccc dddddddddd";
    static char texts[kMsgMax][64];
    for (int i = 0; i < kMsgMax; ++i) {
        std::snprintf(texts[i], sizeof(texts[i]), "%c%s", 'A' + i, kTwo);
        g_msg.text[i] = texts[i];
        g_msg.hidden[i] = false;
    }
    Check(core::ui::message_rows::WrapLines(reinterpret_cast<const unsigned char *>(texts[0]), 180, &MsgSix,
                                            nullptr) == 2,
          "(the test's messages take two lines)");
    At<int>(aMsgWidth) = 1024;
    At<int>(aMsgBoxMode) = 0;
    MsgSet(10);
    MsgList(814, 462, 180, 270, 10, 0);
    MsgReset();
    draw(list, nullptr);
    Check(g_msg.listDraw == 1 && g_msg.drawn == 7, "1024: seven messages of two lines fit (the eighth does not)");
    Check(g_msg.calls == 7, "the box full after the seventh: the game's loop ends there (not one call per message)");
    Check(g_msg.drawnY[0] == 467 && g_msg.drawnY[1] == 467 + 38 && g_msg.drawnY[6] == 467 + 6 * 38 &&
              g_msg.drawnText[0] == 'A' && g_msg.drawnText[3] == 'D',
          "one under another, 6 rows apart, in the game's order");
    Check(At<int>(aMsgList + 0x14) == 1, "the game's count shown at a time is back after the drawing");

    // Messages the game leaves out of the list: 2 (its display mode answers 0), 4 (no text).
    g_msg.hidden[2] = true;
    MsgReset();
    draw(list, nullptr);
    Check(g_msg.drawn == 7 && g_msg.drawnText[2] == 'D' && g_msg.drawnText[3] == 'F',
          "the messages the game leaves out are not drawn (its own loop picks them)");
    Check(At<BYTE>(aMsgRedraw) == 1, "the list changed since the last drawing: the screen drawn again");
    MsgReset();
    draw(list, nullptr);
    Check(At<BYTE>(aMsgRedraw) == 0, "the same list again: no redraw");

    // Clicks: the rows drawn are A, B, D, F, G, H, I (indices 0, 1, 3, 5, 6, 7, 8).
    MsgReset();
    MsgClick(900, 467 + 2 * 38 + 10);
    input(list, nullptr);
    Check(g_msg.open == 1 && g_msg.openIndex == 3 && At<BYTE>(aMsgList + 0x1c) == 1,
          "a click on the third message opens it (index 3, two left out before it)");
    MsgReset();
    MsgClick(900, 467 + 32 + 2);
    input(list, nullptr);
    Check(g_msg.open == 0 && At<BYTE>(aMsgList + 0x1c) == 1, "a click between two messages opens nothing");
    MsgReset();
    MsgClick(900, 730);
    input(list, nullptr);
    Check(g_msg.open == 0 && At<BYTE>(aMsgList + 0x1c) == 1, "a click below the last message opens nothing");
    MsgReset();
    MsgClick(814 + 181, 470);
    input(list, nullptr);
    Check(g_msg.open == 0 && At<BYTE>(aMsgList + 0x1c) == 0, "outside the box: not hovered, nothing opened");
    MsgReset();
    g_msg.handleResult = 1;
    MsgClick(900, 470);
    input(list, nullptr);
    Check(g_msg.handle == 1 && g_msg.handleX == 814 + 180 && g_msg.handleY == 462 && g_msg.handleTable == 0x81b6d0 &&
              g_msg.open == 0,
          "an arrow acted: nothing else (the game's arrows at x + width, its 1024 table)");
    g_msg.handleResult = 0;
    MsgReset();
    At<char>(aMsgPressed) = 0;
    At<int>(aMsgMouseY) = 470;
    input(list, nullptr);
    Check(g_msg.open == 0 && At<BYTE>(aMsgList + 0x1c) == 1, "over a message without a press: hovered only");

    // Scrolled: the first shown is the third the game picks (D, index 3).
    MsgList(814, 462, 180, 270, 8, 2);
    MsgReset();
    draw(list, nullptr);
    Check(g_msg.drawn == 6 && g_msg.drawnText[0] == 'D' && g_msg.drawnText[5] == 'J', "scrolled by two: from D on");
    MsgReset();
    MsgClick(900, 467 + 10);
    input(list, nullptr);
    Check(g_msg.open == 1 && g_msg.openIndex == 3, "scrolled: the first row opens D (index 3)");
    At<int>(aMsgList + 0x18) = 3; // scrolled by an arrow since the last drawing
    MsgReset();
    MsgClick(900, 467 + 10);
    input(list, nullptr);
    Check(g_msg.open == 0, "scrolled after the drawing: no click on the old rows");

    // 800 x 600: the box 104 rows high (the last row 561), the 800 table.
    At<int>(aMsgWidth) = 800;
    MsgList(558 + 0x10, 462, 180, 104, 8, 0);
    MsgReset();
    draw(list, nullptr);
    Check(g_msg.drawn == 2, "800: two messages of two lines fit in 104 rows");
    Check(g_msg.calls == 3, "800: the third does not fit and the game's loop ends with it");
    MsgReset();
    MsgClick(600, 600);
    input(list, nullptr);
    Check(g_msg.handleTable == 0x81b698, "800: the game's 800 table for the arrows");
    At<int>(aMsgWidth) = 1024;

    // A first message taller than the box is drawn (as the game draws it); nothing after it.
    static char tall[400];
    std::memset(tall, 0, sizeof(tall));
    for (int i = 0; i < 20; ++i) {
        std::strcat(tall, "aaaaaaaaaaaaaaaaaaaaaaaaa ");
    }
    g_msg.text[0] = tall;
    MsgList(814, 462, 180, 270, 8, 0);
    MsgReset();
    draw(list, nullptr);
    Check(g_msg.drawn == 1 && g_msg.drawnText[0] == 'a' && g_msg.calls == 1,
          "a first message taller than the box: only it, and the game's loop ends");
    g_msg.text[0] = texts[0];

    // The box shows the minimap: the game's own input.
    At<int>(aMsgBoxMode) = 1;
    MsgReset();
    MsgClick(900, 470);
    input(list, nullptr);
    Check(g_msg.listInput == 1 && g_msg.open == 0, "the box shows the minimap: the game's own input");
    At<int>(aMsgBoxMode) = 0;
    MsgReset();
    MsgClick(900, 470);
    input(list, nullptr);
    Check(g_msg.open == 0 && g_msg.listInput == 0,
          "back to the messages before their next drawing: the rows drawn before are not clicked");
    MsgReset();
    draw(list, nullptr);
    MsgClick(900, 470);
    input(list, nullptr);
    Check(g_msg.open == 1 && g_msg.openIndex == 0, "drawn again: the first row opens its message");

    // A fault while measuring: off, the game's call back, its count back; the game finishes with one message.
    MsgReset();
    g_fault = "char_width";
    draw(list, nullptr);
    Check(!emperor::message_box::ActiveForTest() && At<BYTE>(0x4490c1) == 0x7b && At<BYTE>(0x4490c2) == 0xfc &&
              At<int>(aMsgList + 0x14) == 1 && g_msg.drawn == 1,
          "a fault: the game's call and count back, one message drawn as the game draws it");
    Check(LogContains("message box: off after an error"), "the fallback is logged");
    MsgReset();
    draw(list, nullptr);
    Check(g_msg.listDraw == 1 && g_msg.drawn == 1, "afterwards: the game's own box, one message");
    MsgReset();
    MsgClick(900, 467 + 2 * 38 + 10);
    input(list, nullptr);
    Check(g_msg.listInput == 1 && g_msg.open == 0, "afterwards: the game's own input");
}

// [ui] side_extras with Emperor's addresses (core/ui/side_extras has its own test): the block drawn through the game's
// functions with the game's clip and line height put back, the speed and the pause flag changed as the game's own
// Speed options and its P key change them (the flag's one byte, then city_warnings_layout), nothing in the editors or on other screens.
struct SideFakes {
    int resets = 0, texts = 0, images = 0, clips = 0, content = 0, bottom = 0;
} g_side;
int __cdecl FakeSideText(const char *text, int x, int y, int font, int, int)
{
    RecordDraw("text", text, x, y, 0, font);
    ++g_side.texts;
    At<int>(0x10c72c8) = 12; // text_draw leaves the font's line height
    return 0;
}
int __cdecl FakeSideWidth(const char *text, int font)
{
    RecordDraw("width", text, 0, 0, 0, font);
    return static_cast<int>(std::strlen(text)) * 6;
}
void __cdecl FakeSideClip()
{
    ++g_side.clips;
    for (DWORD a = 0x10c7318; a < 0x10c7318 + 16; a += 4) {
        At<int>(a) = 7777;
    }
}
void __cdecl FakeSideReset()
{
    ++g_side.resets;
}
void __cdecl FakeSideContent()
{
    ++g_side.content;
}
int g_bottomAnswer = 0;
int __cdecl FakeSideBottom()
{
    ++g_side.bottom;
    return g_bottomAnswer;
}

void SideExtras()
{
    using Void_fn = void(__cdecl *)();
    using Int_fn = int(__cdecl *)();
    Thunk(0x528430, reinterpret_cast<const void *>(&FakeSideText));
    Thunk(0x527a80, reinterpret_cast<const void *>(&FakeSideWidth));
    Thunk(0x5bf860, reinterpret_cast<const void *>(&FakeSideClip));
    Thunk(0x548000, reinterpret_cast<const void *>(&FakeSideReset));
    Thunk(0x53b460, reinterpret_cast<const void *>(&FakeSideContent));
    Thunk(0x53b630, reinterpret_cast<const void *>(&FakeSideBottom));
    int n = 0;
    const emperor::Detour *d = emperor::side_extras::Detours(&n);
    Check(n == 2, "two hooks");
    const Void_fn content = reinterpret_cast<Void_fn>(d[0].detour);
    const Int_fn bottom = reinterpret_cast<Int_fn>(d[1].detour);
    emperor::side_extras::AttachForTest();
    At<int>(0x10de0dc) = 80;
    At<int>(0x10de120) = 80;
    At<int>(0x10c72c8) = 33;
    for (int i = 0; i < 4; ++i) {
        At<int>(0x10c7318 + 4 * i) = 100 + i;
    }
    Res<Void_fn>("sidebar_draw_panels")(); // the leather, then the block
    Check(g_side.texts == 2 && g_side.clips >= 1 && g_draws.calls > 0, "drawn after the leather (the percent, Pause)");
    Check(At<int>(0x10c72c8) == 33 && At<int>(0x10c7318) == 100 && At<int>(0x10c7324) == 103,
          "the game's clip and line height put back");
    g_side.texts = 0;
    content();
    Check(g_side.content == 1 && g_side.texts == 0, "every frame: the game's content, nothing changed, nothing drawn");
    // Panel (1678 + 9, 773) 217 wide; no words from the game here: the arrows' row alone at 783, from 1687 + 17, the
    // right arrow 24 + 48 further, the button's right end 18 before the panel's.
    const auto click = [&](int x, int y) {
        At<int>(0x10de0a0) = x;
        At<int>(0x10de09c) = y;
        At<char>(0x10de06f) = 1;
        At<char>(0x10de06c) = 1;
        content(); // the game draws a frame, then asks for its input
        const int first = bottom();
        At<char>(0x10de06f) = 0;
        At<char>(0x10de06c) = 0;
        At<char>(0x10de070) = 1;
        content();
        const int r = bottom();
        At<char>(0x10de070) = 0;
        content();
        return first == 0 ? r : -1;
    };
    Check(click(1704 + 5, 790) == 1 && At<int>(0x10de0dc) == 70 && At<int>(0x10de120) == 70,
          "slower: the speed and the remembered speed (game_speed_step)");
    At<int>(0x10bc348) = 5;
    At<int>(0x10bc358) = 1;
    Check(click(1704 + 72 + 5, 790) == 1 && At<int>(0x10de0dc) == 80 && At<int>(0x10de120) == 70,
          "faster while the game does not keep the speed: the remembered one stays");
    At<int>(0x10bc348) = 0;
    At<BYTE>(0x10de0d1) = 0x5a; // the byte after the flag
    Check(click(1687 + 217 - 18 - 20, 790) == 1 && At<BYTE>(0x10de0d0) == 1 && At<BYTE>(0x10de0d1) == 0x5a &&
              g_side.resets == 1,
          "pause: the flag's byte, then city_warnings_layout");
    Check(click(1687 + 217 - 18 - 20, 790) == 1 && At<BYTE>(0x10de0d0) == 0 && g_side.resets == 2, "resume: the same");
    g_bottomAnswer = 0x101;
    Check(click(1704 + 5, 790) == -1 && At<int>(0x10de0dc) == 80, "a button of the game's acted: the game's answer, not ours");
    g_bottomAnswer = 0;
    Check(click(1700, 400) == 0, "elsewhere on the side panel: the game's");
    At<int>(0x88ec38) = 1;
    Check(click(1704 + 5, 790) == 0 && At<int>(0x10de0dc) == 80, "an editor: nothing of ours");
    At<int>(0x88ec38) = 0;
    // Every other screen of the city with the side panel: shown, not clicked.
    for (const int screen : {3, 5, 7, 8, 9, 0x11, 0x2d, 0x48, 0x49}) {
        At<char>(aGameScreen) = static_cast<char>(screen);
        g_side.texts = 0;
        Res<Void_fn>("sidebar_draw_panels")();
        char what[80];
        std::snprintf(what, sizeof(what), "screen 0x%02x: shown, not clicked", screen);
        Check(g_side.texts == 2 && click(1704 + 5, 790) == 0 && At<int>(0x10de0dc) == 80, what);
    }
    At<BYTE>(0x10de0d0) = 1; // the P key in front of a company
    At<BYTE>(0x10de036) = 0;
    core::ui::side_extras::EveryLoop();
    Check(At<BYTE>(0x10de036) == 1, "... paused there: the background asked for (screen_redraw)");
    At<BYTE>(0x10de0d0) = 0;
    At<char>(aGameScreen) = 0x14;
    g_side.texts = 0;
    emperor::resolution::DrawSidebarFiller(true);
    Check(g_side.texts == 2 && click(1704 + 5, 790) == 0, "the map of China: shown, not clicked");
    At<char>(aGameScreen) = 0x34;
    g_side.texts = 0;
    g_draws.calls = 0;
    emperor::resolution::DrawSidebarFiller(false);
    Check(g_side.texts == 0 && g_draws.calls > 8 && click(1704 + 5, 790) == 0, "the campaign map: the panel without the block");
    At<char>(aGameScreen) = 1;
    At<int>(0x13f8e20) = 1; // the city without its side panel
    Check(click(1704 + 5, 790) == 0 && At<int>(0x10de0dc) == 80, "the side panel hidden: nothing of ours");
    At<int>(0x13f8e20) = 0;
}

// The rows below the side panel from Emperor's memory (games/emperor/side_info): the unemployed, which invasions are shown
// (only what the game has told: its +0x57), the heroes' moods; numbers that make no sense. Nothing is written.
BYTE *SideMem(DWORD address)
{
    return const_cast<BYTE *>(&At<BYTE>(address));
}
const char *__cdecl FakeLangSide(int group, int index)
{
    static const char *const kTexts[] = {"Nu Wa", "Shen Nong", "Huang Di", "Xi Wang Mu", "Zao Jun", "Guan Di", "Guan Yin",
                                         "Bodhidharma", "Sun Wu Kong", "Confucius", "Sun Tzu", "Mencius", "Angry", "Unhappy",
                                         "Neglected", "Contented", "Pleased", "Happy", "Joyful", "Exalted"};
    return group == 185 && index >= 0 && index < 20 ? accents::Game(kTexts[index]) : "";
}

void SideInfo()
{
    namespace sr = core::ui::side_rows;
    Thunk(0x5278b0, reinterpret_cast<void *>(&FakeLangSide));
    emperor::options_original::AttachForTest();
    static BYTE religions[4][0x70];
    const auto hero = [](int r, int k) { return &religions[r][0x28 + k * 0x18]; };
    const auto mood = [&](int number, int value, int state) {
        BYTE *h = hero(number / 3, number % 3);
        *reinterpret_cast<int *>(h + 0xc) = state;
        *reinterpret_cast<int *>(h + 0x10) = number;
        *reinterpret_cast<int *>(h + 0x14) = value;
    };
    for (int r = 0; r < 4; ++r) {
        At<BYTE *>(0x1312f40 + r * 4) = religions[r];
    }
    const auto read = [] {
        sr::Data d;
        emperor::side_info::Read(&d);
        accents::SeeSide(d);
        return d;
    };
    sr::Data d = read();
    Check(d.unemployed == sr::Row{"Unemployed", "0 (0%)"} && d.army == sr::Row{"No known threats", ""} && d.blocks.empty(),
          "an empty city without religions: no one unemployed, no threats, no block");
    At<int>(0x1312204) = 12;
    At<int>(0x1312208) = 3;
    Check(read().unemployed == sr::Row{"Unemployed", "12 (3%)"}, "the unemployed and their percentage");
    At<int>(0x1312204) = 0;
    At<int>(0x1312208) = 0;
    At<int>(0x1312210) = 15;
    Check(read().unemployed == sr::Row{"Workers needed", "15"}, "the workers needed");

    // One invasion: leaves in month 4 of year +2, travels 8 months; the first year -200.
    At<short>(0xc5cae0) = -200;
    At<int>(0xc7eda0) = 3;
    const auto event = [](int i) { return SideMem(0xc75098 + i * 0x10c); };
    BYTE *e = event(1);
    e[2] = 2;
    e[3] = 4;
    *reinterpret_cast<short *>(e + 0x14) = 2;
    *reinterpret_cast<short *>(e + 0x2c) = 8;
    const auto months = [&](int year, int month, int said, unsigned flags) {
        At<int>(0xd623fc) = year;
        At<int>(0xc82eec) = month;
        e[0x57] = static_cast<BYTE>(said);
        *reinterpret_cast<unsigned *>(e + 0x28) = flags;
        const sr::Row row = read().army;
        return row.name == "Enemy army" ? row.value : row.name;
    };
    const std::string none = "No known threats";
    Check(months(-198, 3, 1, 0) == none && months(-198, 3, 4, 0) == none, "not left yet: not shown, whatever was said");
    Check(months(-198, 4, 0, 0) == none, "just left, the game has not told of it yet: not shown");
    Check(months(-198, 4, 1, 0) == "8 months" && months(-198, 6, 1, 0) == "6 months", "left and told (1): the months to go");
    Check(months(-198, 6, 0x40, 0) == "6 months" && months(-198, 10, 4, 0) == "2 months" && months(-198, 11, 8, 0) == "1 month",
          "told by the messages of 6, 2 months and 1 month");
    Check(months(-198, 5, 2, 0) == none, "only the spy's report (no number in it): not shown");
    Check(months(-197, 0, 1, 0) == none && months(-198, 0, 1, 0) == none, "a month of 0 is the twelfth: 0 to go, not shown");
    *reinterpret_cast<short *>(e + 0x2c) = 10;
    Check(months(-198, 0, 1, 0) == "2 months", "... with a longer way: 8 months gone in month 0, 2 to go");
    *reinterpret_cast<short *>(e + 0x2c) = 8;
    Check(months(-197, 1, 0x4d, 0) == none, "past its months: not shown");
    Check(months(-198, 6, 0x4d, 4) == none, "over or called off: not shown, its marks still there");
    Check(months(-198, 6, 0x41, 1) == none && months(-198, 6, 0x41, 0x20000) == none,
          "a template record: not shown (the one message of the game's that is left out)");
    *reinterpret_cast<short *>(e + 0x2c) = 3; // a short way: the message of 6 months comes before it leaves
    Check(months(-198, 1, 0x40, 0) == "6 months" && months(-198, 2, 0x40, 0) == "5 months", "not left, told 6 months ahead (0x40): shown");
    Check(months(-199, 12, 0x40, 0) == none, "... an old mark in a record used again: not from more than 6 months");
    Check(months(-198, 1, 1, 0) == none && months(-198, 1, 0x40, 0x20000) == none, "... the other marks, a template: not shown");
    Check(months(-198, 5, 4, 0) == "2 months", "... and after it left");
    *reinterpret_cast<short *>(e + 0x2c) = 8;
    BYTE *other = event(2);
    std::memcpy(other, e, 0x10c);
    *reinterpret_cast<short *>(other + 0x2c) = 4;
    other[0x57] = 1;
    Check(months(-198, 5, 1, 0) == "3 months", "two armies: the nearest");
    other[2] = 5;
    Check(months(-198, 5, 1, 0) == "7 months", "another kind of event: not an army");
    At<int>(0xc7eda0) = 1;
    Check(months(-198, 5, 1, 0) == none, "past the number of events: not looked at");
    At<int>(0xc7eda0) = 3;
    At<int>(0x1312564) = 5;
    Check(months(-198, 5, 1, 0) == "Enemies attacking!" && read().army.warnName, "soldiers in the city: attacking, in red");
    At<int>(0x1312564) = 0;

    // The heroes, at each mood's limits.
    religions[0][0x14] = 1;
    mood(0, -50, 1);
    mood(1, -40, 1);
    mood(2, -21, 2);
    d = read();
    Check(d.blocks.size() == 1 && d.blocks[0].title == "Heroes" && d.blocks[0].rows.size() == 3 &&
              d.blocks[0].rows[0] == sr::Row{"Nu Wa", "Angry", false, true} && d.blocks[0].rows[1].value == "Unhappy" &&
              d.blocks[0].rows[2].value == "Unhappy",
          "the ancestors: -50 Angry, -40 and -21 Unhappy, in red");
    Check(d.blocks[0].counted == std::vector<sr::Row>{{"Angry", "1", true, true}, {"Unhappy", "2", true, true}} &&
              d.blocks[0].upset == sr::Row{"Heroes", "3 discontented", false, true},
          "... counted, worst first, and together");
    mood(0, -41, 1);
    mood(1, -20, 1);
    mood(2, -1, 1);
    d = read();
    Check(d.blocks[0].rows[0].value == "Angry" && d.blocks[0].rows[1].value == "Neglected" && d.blocks[0].rows[2].value == "Neglected",
          "-41 Angry, -20 and -1 Neglected");
    const int at[] = {0, 20, 21, 40, 41, 60, 61, 80, 81, 150};
    const char *const words[] = {"Contented", "Contented", "Pleased", "Pleased", "Happy", "Happy", "Joyful", "Joyful", "Exalted", "Exalted"};
    bool right = true;
    mood(0, 0, 1);
    mood(1, 0, 0);
    mood(2, 0, 0);
    for (int i = 0; i < 10; ++i) {
        mood(7, at[i], 2);
        d = read();
        right = right && d.blocks.size() == 1 && d.blocks[0].rows.size() == 2 && d.blocks[0].rows[1] == sr::Row{"Bodhidharma", words[i]} &&
                d.blocks[0].upset.name.empty();
    }
    Check(right, "0 to 150: the other five words, not in red; only the heroes of this mission, the ancestors first");

    // Numbers that make no sense: that block is left out, one line in the log.
    mood(7, 151, 1);
    Check(read().blocks.empty() && read().blocks.empty() && LogContains("not shown: the heroes"), "a mood of 151: no heroes");
    mood(7, 5, 3);
    Check(read().blocks.empty(), "a state of 3: no heroes");
    mood(7, 5, 1);
    At<BYTE *>(0x1312f48) = nullptr;
    Check(read().blocks.empty(), "a religion missing: no heroes");
    At<BYTE *>(0x1312f48) = religions[2];
    Check(read().blocks.size() == 1, "... back again: shown");
    At<int>(0x1312208) = 101;
    Check(read().unemployed.name.empty() && read().army.name == "Enemy army" && LogContains("not shown: the unemployed"),
          "101%: no row of the unemployed, the rest as before");
    At<int>(0x1312208) = 0;
    At<int>(0xc7eda0) = 141;
    Check(read().army.name.empty() && LogContains("not shown: the enemy's army"), "141 events: no row of the army");
    At<int>(0xc7eda0) = 3;
    *reinterpret_cast<short *>(e + 0x2c) = 700;
    Check(read().army.name.empty(), "more than 600 months: no row of the army");
    *reinterpret_cast<short *>(e + 0x2c) = 8;
    At<int>(0x1312564) = -1;
    Check(read().army.name.empty(), "-1 soldiers: no row of the army");
    At<int>(0x1312564) = 0;
    const std::vector<BYTE> before(SideMem(0xc75090), SideMem(0xc7eda4));
    read();
    Check(std::memcmp(before.data(), SideMem(0xc75090), before.size()) == 0, "nothing of the events is written");
}

// The panel's frame: its rows, and (with the player's own pack) its pixels on the screen.
void SidePanelFrame()
{
    namespace sx = emperor::side_extras;
    Check(sx::FrameRow(0, 303) == 70 && sx::FrameRow(7, 303) == 77 && sx::FrameRow(8, 303) == 80 &&
              sx::FrameRow(293, 303) == 365 && sx::FrameRow(294, 303) == 380 && sx::FrameRow(302, 303) == 388 &&
              sx::FrameRow(8 + 297, 1383) == 377 && sx::FrameRow(8 + 298, 1383) == 377 &&
              sx::FrameRow(8 + 596, 1383) == 80 && sx::FrameRow(44, 45) == 388 && sx::FrameRow(35, 45) == 107,
          "the top edge, the inside there and back, the bottom edge, at any height");
    const char *pack = std::getenv("TEST_RESTORE_PACK");
    if (!pack || !*pack) {
        std::printf("  (skipped: TEST_RESTORE_PACK does not name China_Interface.sg3)\n");
        return;
    }
    wchar_t path[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, pack, -1, path, MAX_PATH);
    core::assets::Sg3Pack sg;
    std::vector<WORD> map;
    Check(sg.Open(path) && sg.Decode565(1656, 0, &map), "entry 1656 read from the pack");
    emperor::resolution::SetInterfacePackForTest(path);
    Thunk(0x5bf860, reinterpret_cast<const void *>(&FakeSideClip));
    sx::AttachForTest();
    FillScreen(0x0000);
    emperor::resolution::DrawSidebarFiller(false);
    bool same = true;
    for (int y = 773; y < 1076; ++y) {
        for (int x = 0; x < 217; ++x) {
            same = same && Px(1678 + 9 + x, y) == map[static_cast<size_t>(sx::FrameRow(y - 773, 303)) * 226 + 9 + x];
        }
    }
    Check(same, "the carved panel on the leather, (9, 773) 217 x 303, every pixel the picture's");
    Check(Px(1678 + 1, 900) != 0 && Px(1678 + 1, 1078) != 0 && Px(1678 + 100, 770) != 0 && Px(1678 + 100, 1078) != 0,
          "the leather left of it, above and below");
}

// ---------------------------------------------------------------------------------------------
// games/emperor/player_city: a loaded save keeps its own player's city. The game's marking (0x43ab50) is a fake that
// does what the loop does: the city numbered record[+0x7dbf6 + campaign] gets +6 = 0 and player_city_index, every
// other +6 that was 0 becomes 2.

constexpr DWORD aCities = 0xc07b80, aPlayerIndex = 0x1312498, aMultiplayer = 0x10bc348 + 0x10;
constexpr DWORD kRebuildReturn = 0x534c15, kDialogReturn = 0x401aa8, kSgReturn = 0x536d3c;
constexpr DWORD kResumeReturn = 0x51687b, kTutorialReturn = 0x5edea7; // Resume Campaign; a tutorial's own save
BYTE g_record[0x7dc10]; // the campaign record (its slots at +0x7dbf6)
bool g_markFaults = false;

volatile BYTE &CityByte(int city, int at)
{
    return *reinterpret_cast<volatile BYTE *>(aCities + g_imageShift + static_cast<DWORD>(city) * 0x3c00 + at);
}

volatile int &PlayerIndex()
{
    return *reinterpret_cast<volatile int *>(aPlayerIndex + g_imageShift);
}

void __fastcall FakeMark(void *record, void *, int campaign)
{
    const int slot = static_cast<BYTE *>(record)[0x7dbf6 + campaign];
    for (int i = 0; i < 22; ++i) {
        if (i == slot) {
            CityByte(i, 6) = 0;
            PlayerIndex() = i;
        }
        else if (CityByte(i, 6) == 0) {
            CityByte(i, 6) = 2;
        }
    }
    if (g_markFaults) { // reading the last city's marks faults from now on (ours, after this)
        DWORD old;
        VirtualProtect(const_cast<BYTE *>(&CityByte(21, 0)), 8, PAGE_NOACCESS, &old);
    }
}

// cities 0..11 in use, the save's own city marked (+6 = 0, player_city_index), every other city 2 (as in every save
// seen, the cities not in use too; unusedKind other than 2: a save not seen); the record's slot for campaign 0 names
// a city (254: none).
void SaveWithCity(int own, int slot, BYTE unusedKind = 2)
{
    for (int i = 0; i < 22; ++i) {
        CityByte(i, 4) = i < 12 ? 1 : 0;
        CityByte(i, 6) = i < 12 ? (i == own ? 0 : 2) : unusedKind;
    }
    PlayerIndex() = own;
    std::memset(g_record, 0, sizeof(g_record));
    g_record[0x7dbf6] = static_cast<BYTE>(slot);
    *reinterpret_cast<volatile int *>(aMultiplayer + g_imageShift) = 0;
}

int Marked()
{
    int marked = -1, count = 0;
    for (int i = 0; i < 22; ++i) {
        if (CityByte(i, 4) && CityByte(i, 6) == 0) {
            marked = i;
            ++count;
        }
    }
    return count == 1 ? marked : -1;
}

void Load(DWORD loadCaller, DWORD markCaller)
{
    emperor::player_city::BeforeLoad(loadCaller);
    emperor::player_city::MarkForTest(g_record, 0, markCaller, &FakeMark);
    emperor::player_city::AfterLoad();
}

void PlayerCityKept()
{
    SaveWithCity(0, 10);
    Load(kDialogReturn, kRebuildReturn);
    Check(Marked() == 0 && PlayerIndex() == 0 && CityByte(10, 6) == 2,
          "load dialog: the save's own city 0 kept (the game's marking would have made it 10)");
    Check(g_record[0x7dbf6] == 0, "... and the record's slot names city 0 now");
    // starting the map again (the mission start's marking, not a player's load) marks from the slot: the save's city
    emperor::player_city::MarkForTest(g_record, 0, 0x42e9a0, &FakeMark);
    Check(Marked() == 0 && PlayerIndex() == 0, "replaying the map afterwards: still city 0");
    SaveWithCity(1, 0);
    Load(kSgReturn, kRebuildReturn);
    Check(Marked() == 1 && PlayerIndex() == 1 && CityByte(0, 6) == 2, "command line /sg=: the save's own city 1 kept");
    SaveWithCity(1, 0);
    Load(kResumeReturn, kRebuildReturn);
    Check(Marked() == 1 && PlayerIndex() == 1 && CityByte(0, 6) == 2 && g_record[0x7dbf6] == 1,
          "Resume Campaign: the save's own city 1 kept, the slot names it");
    // Replay map reads the save of a mission's start itself.
    SaveWithCity(1, 0);
    emperor::player_city::OurLoad(true);
    Load(kTutorialReturn, kRebuildReturn);
    Check(Marked() == 1 && PlayerIndex() == 1, "a load of our own: the save's own city 1 kept");
    SaveWithCity(0, 10);
    Load(kTutorialReturn, kRebuildReturn);
    Check(Marked() == 10, "... only that one: the next is the game's");
    SaveWithCity(9, 9);
    Load(kDialogReturn, kRebuildReturn);
    Check(Marked() == 9 && PlayerIndex() == 9 && g_record[0x7dbf6] == 9, "the game marked the save's own city: unchanged");
    // the record's slot names no city (254, Guangzhou read after an open play's save): the game marks none
    SaveWithCity(1, 254);
    Load(kDialogReturn, kRebuildReturn);
    Check(Marked() == 1 && PlayerIndex() == 1 && g_record[0x7dbf6] == 1,
          "the game marked no city: the save's own city 1 kept, the slot names it");
    // a save whose cities not in use have +6 == 0 (the marking turns them all to 2): 10 of them, more than the undo
    // list holds with the others; put back as well
    SaveWithCity(3, 5, 0);
    Load(kDialogReturn, kRebuildReturn);
    bool unused = true;
    for (int i = 12; i < 22; ++i) {
        unused = unused && CityByte(i, 6) == 0;
    }
    Check(Marked() == 3 && PlayerIndex() == 3 && unused, "the cities not in use back to their own +6 as well");
}

void PlayerCityGameMarks()
{
    SaveWithCity(0, 10);
    Load(kTutorialReturn, kRebuildReturn);
    Check(Marked() == 10 && PlayerIndex() == 10 && g_record[0x7dbf6] == 10,
          "another load (none of the player's three): the game's marking and the record's slot stay");
    SaveWithCity(0, 10);
    Load(kDialogReturn, 0x42ed72); // the marking called by a mission start, not by save_load_rebuild
    Check(Marked() == 10, "the marking from elsewhere during a load: the game's");
    SaveWithCity(0, 10);
    emperor::player_city::MarkForTest(g_record, 0, kRebuildReturn, &FakeMark); // no load going on
    Check(Marked() == 10, "a rebuild outside a player's load: the game's");
    SaveWithCity(0, 10);
    *reinterpret_cast<volatile int *>(aMultiplayer + g_imageShift) = 1;
    Load(kDialogReturn, kRebuildReturn);
    Check(Marked() == 10, "multiplayer: the game's");
    // a save whose two marks disagree: the game's marking stays
    SaveWithCity(0, 10);
    PlayerIndex() = 4;
    Load(kDialogReturn, kRebuildReturn);
    Check(Marked() == 10 && PlayerIndex() == 10, "player_city_index not the marked city: the game's marking");
    SaveWithCity(0, 10);
    CityByte(5, 6) = 0;
    Load(kDialogReturn, kRebuildReturn);
    Check(Marked() == 10, "two cities marked in the save: the game's marking");
}

void PlayerCityFault()
{
    SaveWithCity(0, 10);
    g_markFaults = true;
    Load(kDialogReturn, kRebuildReturn);
    DWORD old;
    VirtualProtect(const_cast<BYTE *>(&CityByte(21, 0)), 8, PAGE_READWRITE, &old);
    g_markFaults = false;
    Check(Marked() == 10 && PlayerIndex() == 10 && CityByte(0, 6) == 2 && g_record[0x7dbf6] == 10,
          "a fault reading the marks after the game's marking (before anything is put back): the game's marking (10) "
          "and the slot stay");
    SaveWithCity(0, 10);
    Load(kDialogReturn, kRebuildReturn);
    Check(Marked() == 10, "after the fault the fix is off: the game's marking");
}

// --- The held figure records freed when a city is loaded (games/emperor/people_room): the figure list's vector (begin
// and end at 0x10315d8 + 8, + 0xc) points at figures of our own; the game's rebuild 0x4e9fe0 is a fake that, as the
// game's, walks 1,999 down to 1 and puts every state-0 number in the queue (here a vector), skipping state 2.
constexpr DWORD aFigureListR = 0x10315d8, fRebuildR = 0x4e9fe0;
constexpr int kFigureBytesR = 0x19c;
std::vector<BYTE *> g_figuresR;  // slot n's figure (nullptr: an empty slot)
std::vector<DWORD> g_slotsR;     // the vector the list points at
std::vector<int> g_queueR;       // what the fake rebuild put in the queue, in order
BYTE *g_figurePageR = nullptr;   // the page of the figures (one figure per 0x200 bytes)

void __cdecl FakeRebuildR()
{
    g_queueR.clear();
    for (int n = 1999; n >= 1; --n) {
        const BYTE *f = reinterpret_cast<const BYTE *>(g_slotsR[n]);
        if (f && f[0x16] == 0) {
            g_queueR.push_back(n);
        }
    }
}

using Rebuild_fnR = void(__cdecl *)();

Rebuild_fnR RebuildDetourR()
{
    int n;
    return reinterpret_cast<Rebuild_fnR>(emperor::people_room::Detours(&n)[0].detour);
}

// slots figures, all empty (state 0, kind 0, the other fields a stale value as the game's empty figures have), slot
// 1,500 without a figure; then: 5 and 1,999 held (state 2, kind 0); 6 state 2 of kind 9; 7 state 1 of kind 9;
// 8 state 1, kind 0 (not yet held: left as it is); 0 state 2, kind 0 (slot 0 is never looked at).
void SetupFiguresR(int slots)
{
    if (!g_figurePageR) {
        g_figurePageR = static_cast<BYTE *>(VirtualAlloc(nullptr, 8000 * 0x200, MEM_COMMIT | MEM_RESERVE,
                                                         PAGE_READWRITE));
    }
    DWORD old;
    VirtualProtect(g_figurePageR, 8000 * 0x200, PAGE_READWRITE, &old);
    g_figuresR.assign(slots, nullptr);
    g_slotsR.assign(slots, 0);
    for (int n = 0; n < slots; ++n) {
        if (n == 1500) {
            continue;
        }
        BYTE *f = g_figurePageR + n * 0x200;
        std::memset(f, 0, kFigureBytesR);
        std::memset(f + 0x17c, 0x5a, 0x14); // stale bytes the game's figure_clear leaves
        g_figuresR[n] = f;
        g_slotsR[n] = reinterpret_cast<DWORD>(f);
    }
    auto set = [](int n, BYTE state, BYTE kind) {
        g_figuresR[n][0x16] = state;
        g_figuresR[n][0x12] = kind;
    };
    set(0, 2, 0);
    set(5, 2, 0);
    set(1999, 2, 0);
    set(6, 2, 9);
    set(7, 1, 9);
    set(8, 1, 0);
    At<DWORD>(aFigureListR + 8) = reinterpret_cast<DWORD>(g_slotsR.data());
    At<DWORD>(aFigureListR + 0xc) = reinterpret_cast<DWORD>(g_slotsR.data() + slots);
    At<int>(aMultiplayer) = 0;
    Thunk(fRebuildR, reinterpret_cast<const void *>(&FakeRebuildR));
}

// The queue for the same figures with 5 and 1,999 never held.
std::vector<int> QueueWithoutHeldR()
{
    std::vector<int> q;
    for (int n = 1999; n >= 1; --n) {
        if (n != 1500 && n != 6 && n != 7 && n != 8) {
            q.push_back(n);
        }
    }
    return q;
}

void PeopleRoomFree()
{
    SetupFiguresR(2000);
    Check(emperor::people_room::FreeHeld(g_slotsR.data(), 2000, false) == 2, "counting: 5 and 1,999 held");
    Check(g_figuresR[5][0x16] == 2, "counting writes nothing");
    SetEnvironmentVariableW(L"IMPRESSIONS_PEOPLE_ROOM", nullptr);
    Check(emperor::people_room::ChooseForTest(false), "a game started by hand: reclaim");
    RebuildDetourR()();
    Check(g_figuresR[5][0x16] == 0 && g_figuresR[1999][0x16] == 0, "the rebuild: 5 and 1,999 freed");
    Check(g_figuresR[5][0x17c] == 0x5a && g_figuresR[5][0x12] == 0, "... only the state byte written");
    Check(g_figuresR[0][0x16] == 2, "slot 0 not looked at");
    Check(g_figuresR[6][0x16] == 2 && g_figuresR[7][0x16] == 1 && g_figuresR[8][0x16] == 1,
          "a state-2 figure of a kind, one in use, and one in use with no kind yet: untouched");
    Check(g_queueR == QueueWithoutHeldR(), "the game's queue: as for figures that were never held");
    // a second load: nothing more to free, the same queue
    RebuildDetourR()();
    Check(g_queueR == QueueWithoutHeldR(), "a second load: the same queue");
    // the larger list (8,000 slots): a held figure past 2,000 freed as well (the game's walk stops at 1,999)
    SetupFiguresR(8000);
    g_figuresR[5000][0x16] = 2;
    RebuildDetourR()();
    Check(g_figuresR[5000][0x16] == 0 && g_figuresR[5][0x16] == 0, "a list of 8,000: 5 and 5,000 freed");
    // multiplayer: counted, nothing written
    SetupFiguresR(2000);
    At<int>(aMultiplayer) = 3;
    RebuildDetourR()();
    Check(g_figuresR[5][0x16] == 2 && g_figuresR[1999][0x16] == 2, "multiplayer: the held figures kept");
    std::vector<int> game = QueueWithoutHeldR();
    game.erase(std::remove(game.begin(), game.end(), 1999), game.end());
    game.erase(std::remove(game.begin(), game.end(), 5), game.end());
    Check(g_queueR == game, "multiplayer: the game's own queue");
    // an empty list (not loaded yet): nothing, no fault
    At<DWORD>(aFigureListR + 8) = 0;
    At<DWORD>(aFigureListR + 0xc) = 0;
    At<int>(aMultiplayer) = 0;
    RebuildDetourR()();
    Check(emperor::people_room::Reclaims(), "an empty list: nothing to free, no fault, still on");
}

// The multiplayer game's start 0x4fb530 (__thiscall, one argument, ret 4): a fake that loads, as the game's does, by
// way of the rebuild (here the rebuild's detour, which calls the fake rebuild).
constexpr DWORD fMultiplayerStartR = 0x4fb530;
int g_startArgR = -1;
char g_startResultR = 1; // what the game's function returns in al (0 or 1)

char __fastcall FakeMultiplayerStartR(void *, void *, int a)
{
    g_startArgR = a;
    RebuildDetourR()();
    return g_startResultR;
}

using Start_fnR = char(__fastcall *)(void *, void *, int);

void PeopleRoomMultiplayer()
{
    SetEnvironmentVariableW(L"IMPRESSIONS_PEOPLE_ROOM", nullptr);
    emperor::people_room::ChooseForTest(false);
    Thunk(fMultiplayerStartR, reinterpret_cast<const void *>(&FakeMultiplayerStartR));
    int n;
    const Start_fnR start = reinterpret_cast<Start_fnR>(emperor::people_room::Detours(&n)[1].detour);
    // a single player's load: freed
    SetupFiguresR(2000);
    RebuildDetourR()();
    Check(g_figuresR[5][0x16] == 0 && g_figuresR[1999][0x16] == 0, "a single player's load: freed");
    // a load inside the multiplayer game's start (the flags 0 there): only counted
    SetupFiguresR(2000);
    g_startResultR = 1;
    const char started = start(reinterpret_cast<void *>(0x10bc348 + g_imageShift), nullptr, 7);
    Check(g_startArgR == 7, "the multiplayer start: the game's function called with its argument");
    Check(g_figuresR[5][0x16] == 2 && g_figuresR[1999][0x16] == 2, "a load inside the multiplayer start: kept");
    g_startResultR = 0;
    const char refused = start(reinterpret_cast<void *>(0x10bc348 + g_imageShift), nullptr, 7);
    Check(started == 1 && refused == 0, "the multiplayer start: the game's result (1, then 0) handed on");
    // the flags not 0 (outside the start): only counted
    SetupFiguresR(2000);
    At<int>(aMultiplayer) = 1;
    RebuildDetourR()();
    Check(g_figuresR[5][0x16] == 2 && g_figuresR[1999][0x16] == 2, "the multiplayer flags not 0: kept");
    // after the start returned and with the flags 0: freed again
    SetupFiguresR(2000);
    RebuildDetourR()();
    Check(g_figuresR[5][0x16] == 0 && g_figuresR[1999][0x16] == 0, "after the multiplayer start: freed again");
    Check(emperor::people_room::Reclaims(), "still on");
}

void PeopleRoomOriginal()
{
    SetupFiguresR(2000);
    SetEnvironmentVariableW(L"IMPRESSIONS_PEOPLE_ROOM", nullptr);
    Check(!emperor::people_room::ChooseForTest(true), "an automatic run without the variable: original");
    RebuildDetourR()();
    Check(g_figuresR[5][0x16] == 2 && g_figuresR[1999][0x16] == 2, "original: the held figures kept");
    SetEnvironmentVariableW(L"IMPRESSIONS_PEOPLE_ROOM", L"reclaim   ");
    Check(emperor::people_room::ChooseForTest(true), "an automatic run that asks (padded with spaces): reclaim");
    SetEnvironmentVariableW(L"IMPRESSIONS_PEOPLE_ROOM", L"reclaimx");
    Check(!emperor::people_room::ChooseForTest(true), "a value that only starts with reclaim: original");
    Check(emperor::people_room::ChooseForTest(false), "by hand with another value: reclaim");
    SetEnvironmentVariableW(L"IMPRESSIONS_PEOPLE_ROOM", L"original");
    Check(!emperor::people_room::ChooseForTest(false), "by hand asking for the original: original");
    SetEnvironmentVariableW(L"IMPRESSIONS_PEOPLE_ROOM", nullptr);
}

void PeopleRoomFault()
{
    SetupFiguresR(2000);
    SetEnvironmentVariableW(L"IMPRESSIONS_PEOPLE_ROOM", nullptr);
    emperor::people_room::ChooseForTest(false);
    DWORD old;
    VirtualProtect(g_figuresR[1999], 1, PAGE_READONLY, &old); // the walk goes up: 5 is freed first
    RebuildDetourR()();
    VirtualProtect(g_figuresR[1999], 1, PAGE_READWRITE, &old);
    Check(g_figuresR[5][0x16] == 0 && g_figuresR[1999][0x16] == 2, "a fault at 1,999: 5 stays freed, 1,999 held");
    std::vector<int> game = QueueWithoutHeldR();
    game.erase(std::remove(game.begin(), game.end(), 1999), game.end());
    Check(g_queueR == game, "the game's rebuild ran after the fault");
    Check(!emperor::people_room::Reclaims(), "the fix is off after the fault");
    g_figuresR[5][0x16] = 2;
    RebuildDetourR()();
    Check(g_figuresR[5][0x16] == 2, "after the fault: nothing freed, the game's own rebuild");
}

// --- Housing plots after a load (games/emperor/house_plots): the building list's vector (begin and end at 0x8c7634 + 4,
// + 8) points at buildings of our own. The game's redraw 0x4bc220 is a fake that does what the game's does to a common
// house without residents (0x519060): kind 3, level 0, drawn with the first house's group 0x471.
constexpr DWORD aBuildingListP = 0x8c7634, fRedrawP = 0x4bc220, fDrawP = 0x4b72b0;
constexpr int kBuildingBytesP = 0x140;
std::vector<BYTE *> g_buildingsP;
std::vector<DWORD> g_listP;
BYTE *g_buildingPageP = nullptr; // a page a building, so one of them can be made read-only
std::map<int, std::array<int, 7>> g_drawnP; // a building's number: what it was last drawn with
int g_redrawsP = 0;
// The redraw removes plot 3 and people are in plot 4 after it (the game does neither; the fix must not count on it).
bool g_removesP = false;
int g_plagueP = 0; // the building with the plague's mark

short &WordP(int n, int at)
{
    return *reinterpret_cast<short *>(g_buildingsP[n] + at);
}

void __cdecl FakeDrawP(int n, int x, int y, int w, int h, int image, int terrain, int one)
{
    g_drawnP[n] = {x, y, w, h, image, terrain, one};
}

void __cdecl FakeRedrawP()
{
    ++g_redrawsP;
    for (int n = 1; n < static_cast<int>(g_buildingsP.size()); ++n) {
        const BYTE state = g_buildingsP[n][4];
        const short kind = WordP(n, 0x14);
        if ((state != 1 && state != 3) || kind < 2 || kind > 10) {
            continue;
        }
        if (n == g_plagueP) { // the game's other way: the kind stays, the first house's picture
            FakeDrawP(n, WordP(n, 0xa), WordP(n, 0xc), 2, 2, 0x471, 8, 1);
        }
        else if (WordP(n, 0x20) == 0) {
            WordP(n, 0x14) = 3;
            WordP(n, 0x16) = 0;
            FakeDrawP(n, WordP(n, 0xa), WordP(n, 0xc), 2, 2, 0x471, 8, 1);
        }
        else {
            FakeDrawP(n, WordP(n, 0xa), WordP(n, 0xc), 2, 2, 0x471 + kind, 8, 1);
        }
    }
    if (g_removesP) {
        g_buildingsP[3][4] = 2;
        WordP(4, 0x20) = 5;
    }
}

// 1 a house of kind 5 with 9 people; 2 one its people left (kind 3); 3, 4 and 7 plots; 5 a plot being removed (state
// 2); 6 a road (kind 40); 8 a plot people have just moved into; 9 an estate's plot (kind 11); 10 a plot whose own
// number is not its place in the list.
void SetupPlotsP()
{
    if (!g_buildingPageP) {
        g_buildingPageP = static_cast<BYTE *>(VirtualAlloc(nullptr, 11 * 0x1000, MEM_COMMIT | MEM_RESERVE,
                                                           PAGE_READWRITE));
    }
    std::memset(g_buildingPageP, 0, 11 * 0x1000);
    g_buildingsP.assign(11, nullptr);
    g_listP.assign(11, 0);
    const short kinds[11] = {0, 5, 3, 2, 2, 2, 40, 2, 2, 11, 2}, people[11] = {0, 9, 0, 0, 0, 0, 0, 0, 4, 0, 0};
    for (int n = 0; n < 11; ++n) {
        BYTE *b = g_buildingPageP + n * 0x1000;
        g_buildingsP[n] = b;
        g_listP[n] = reinterpret_cast<DWORD>(b);
        b[4] = n == 5 ? 2 : n == 7 ? 3 : 1;
        b[7] = 2;
        WordP(n, 0xa) = static_cast<short>(10 + n);
        WordP(n, 0xc) = static_cast<short>(50 + n);
        WordP(n, 0x14) = kinds[n];
        WordP(n, 0x20) = people[n];
        *reinterpret_cast<int *>(b + 0xb4) = n == 10 ? 77 : n;
    }
    At<DWORD>(aBuildingListP + 4) = reinterpret_cast<DWORD>(g_listP.data());
    At<DWORD>(aBuildingListP + 8) = reinterpret_cast<DWORD>(g_listP.data() + g_listP.size());
    At<int>(aMultiplayer) = 0;
    g_drawnP.clear();
    g_redrawsP = 0;
    g_removesP = false;
    g_plagueP = 0;
    Thunk(fRedrawP, reinterpret_cast<const void *>(&FakeRedrawP));
    Thunk(fDrawP, reinterpret_cast<const void *>(&FakeDrawP));
    Thunk(0x408170, reinterpret_cast<const void *>(&FakeImageGetId)); // image id = group
}

void RedrawP()
{
    int n;
    reinterpret_cast<void(__cdecl *)()>(emperor::house_plots::Detours(&n)[0].detour)();
}

char __fastcall FakeMultiplayerStartP(void *, void *, int)
{
    RedrawP();
    return 1;
}

bool HutP(int n)
{
    return WordP(n, 0x14) == 3 && g_drawnP[n][4] == 0x471;
}

void HousePlots()
{
    emperor::people_room::StartHookedForTest(true);
    SetupPlotsP();
    const std::vector<BYTE> before(g_buildingPageP, g_buildingPageP + 11 * 0x1000);
    RedrawP();
    Check(g_redrawsP == 1, "house plots: the game's redraw ran once");
    Check(WordP(3, 0x14) == 2 && WordP(4, 0x14) == 2 && WordP(7, 0x14) == 2, "house plots: the plots are plots");
    Check(g_drawnP[3] == std::array<int, 7>{13, 53, 2, 2, 0x47a, 8, 1} &&
              g_drawnP[7] == std::array<int, 7>{17, 57, 2, 2, 0x47a, 8, 1},
          "house plots: drawn as the game draws a plot when it is placed");
    Check(std::memcmp(before.data() + 3 * 0x1000, g_buildingsP[3], 0x1000) == 0,
          "house plots: nothing else of a plot changed");
    Check(HutP(2), "house plots: a house its people left stays the empty house the game makes of it");
    Check(WordP(1, 0x14) == 5 && g_drawnP[1][4] == 0x476 && WordP(8, 0x14) == 2 && g_drawnP[8][4] == 0x473,
          "house plots: houses with people as the game drew them");
    Check(WordP(5, 0x14) == 2 && WordP(9, 0x14) == 11 && !g_drawnP.count(5) && !g_drawnP.count(6) &&
              !g_drawnP.count(9),
          "house plots: a plot being removed, a road and an estate's plot not touched");
    Check(HutP(10), "house plots: a building whose number is not its place in the list: as the game drew it");
    RedrawP();
    Check(WordP(3, 0x14) == 2 && g_drawnP[3][4] == 0x47a, "house plots: a second load the same");

    SetupPlotsP();
    g_removesP = true;
    RedrawP();
    Check(HutP(3) && HutP(4) && WordP(7, 0x14) == 2,
          "house plots: one the redraw removed and one with people after it are left alone");

    SetupPlotsP();
    At<int>(aMultiplayer) = 3;
    RedrawP();
    Check(HutP(3) && HutP(4), "house plots: a multiplayer game: the original's");
    // inside the multiplayer game's start, which has cleared the flags
    SetupPlotsP();
    Thunk(fMultiplayerStartR, reinterpret_cast<const void *>(&FakeMultiplayerStartP));
    int n;
    const Start_fnR start = reinterpret_cast<Start_fnR>(emperor::people_room::Detours(&n)[1].detour);
    start(reinterpret_cast<void *>(0x10bc348 + g_imageShift), nullptr, 7);
    Check(g_redrawsP == 1 && HutP(3) && HutP(4), "house plots: a load inside the multiplayer start: the original's");
    SetupPlotsP();
    RedrawP();
    Check(WordP(3, 0x14) == 2, "house plots: after the multiplayer start: plots again");
    SetupPlotsP();
    g_plagueP = 3;
    RedrawP();
    Check(WordP(3, 0x14) == 2 && g_drawnP[3][4] == 0x471 && WordP(4, 0x14) == 2 && g_drawnP[4][4] == 0x47a,
          "house plots: one with the plague's mark as the game drew it");
    At<int>(aMultiplayer) = 0;
    emperor::people_room::StartHookedForTest(false);
    SetupPlotsP();
    RedrawP();
    Check(HutP(3) && HutP(4), "house plots: cannot tell whether it is a multiplayer game: the original's");
    emperor::people_room::StartHookedForTest(true);

    At<DWORD>(aBuildingListP + 4) = 0;
    At<DWORD>(aBuildingListP + 8) = 0;
    g_buildingsP.resize(1);
    RedrawP();
    Check(g_redrawsP == 2, "house plots: no list yet: only the game's redraw");
    SetupPlotsP();
    RedrawP();
    Check(WordP(3, 0x14) == 2, "house plots: still on");
}

void __cdecl FaultingDrawP(int n, int x, int y, int w, int h, int image, int terrain, int one)
{
    if (n == 4 && image == 0x47a) {
        *reinterpret_cast<volatile int *>(4) = 1;
    }
    FakeDrawP(n, x, y, w, h, image, terrain, one);
}

void HousePlotsFault()
{
    emperor::people_room::StartHookedForTest(true);
    SetupPlotsP();
    Thunk(fDrawP, reinterpret_cast<const void *>(&FaultingDrawP));
    RedrawP();
    Check(WordP(3, 0x14) == 2 && HutP(4) && HutP(7), "a fault at the second plot: it and the rest as the game drew them");
    SetupPlotsP();
    RedrawP();
    Check(g_redrawsP == 1 && HutP(3) && HutP(4) && HutP(7), "after the fault: the game's own redraw");
}

void HousePlotsNoteFault()
{
    emperor::people_room::StartHookedForTest(true);
    SetupPlotsP();
    g_listP[6] = 8; // not a building: reading it faults
    RedrawP();
    Check(g_redrawsP == 1 && HutP(3) && HutP(4), "a fault before the redraw: the game's own redraw, complete");
}

// A screen of 720 to 767 rows (games/emperor/low_sidebar): the eleven values that lay the sidebar's lower half out, and
// the lower panel's picture drawn without the rows it is short of. Every value is written out for its height.
struct LowValue {
    DWORD at;
    int size, own;
};
const LowValue kLowValues[] = {
    {0x53b1e7, 4, 167}, {0x53b2d1, 4, 167}, {0x53b611, 4, 167}, {0x53b641, 4, 167}, {0x5b85eb, 4, 167},
    {0x489d86, 4, 167}, {0x42fc4b, 4, 167}, {0x53c28e, 4, 270}, {0x449291, 4, 166}, {0x81b6ee, 2, 260},
    {0x855702, 2, 692},
};
struct LowCase {
    int h, buttons, minimap, list, arrow, edge; // the values in the order above (the first seven are one)
};
const LowCase kLowCases[] = {
    {768, 167, 270, 166, 260, 692}, {720, 119, 222, 118, 212, 644}, {735, 134, 237, 133, 227, 659},
    {767, 166, 269, 165, 259, 691}, {900, 167, 270, 166, 260, 692}, {720, 119, 222, 118, 212, 644},
    {768, 167, 270, 166, 260, 692},
};

// The values as the exe has them, each between bytes of our own (nothing but the value may change).
void PlantLowValues()
{
    for (const LowValue &v : kLowValues) {
        std::memset(reinterpret_cast<BYTE *>(v.at + g_imageShift) - 4, 0xc5, 12);
        std::memcpy(reinterpret_cast<BYTE *>(v.at + g_imageShift), &v.own, static_cast<size_t>(v.size));
    }
}

bool LowValuesAre(const LowCase &c)
{
    for (int i = 0; i < 11; ++i) {
        const LowValue &v = kLowValues[i];
        const int want = i < 7 ? c.buttons : i == 7 ? c.minimap : i == 8 ? c.list : i == 9 ? c.arrow : c.edge;
        const BYTE *p = reinterpret_cast<const BYTE *>(v.at + g_imageShift);
        int now = 0;
        std::memcpy(&now, p, static_cast<size_t>(v.size));
        if (now != want) {
            std::printf("    0x%lx is %d, not %d\n", v.at, now, want);
            return false;
        }
        for (int k = -4; k < 8; ++k) {
            if ((k < 0 || k >= v.size) && p[k] != 0xc5) {
                std::printf("    a byte beside 0x%lx changed\n", v.at);
                return false;
            }
        }
    }
    return true;
}

// The game's image_draw for the lower panel's picture (group 0x274, 226 x 310): each row its own colour, inside the
// game's clip rows (bottom exclusive).
int g_panelDraws = 0, g_panelY[8];
int __cdecl FakeLowPanelDraw(int id, int x, int y, int, int, int)
{
    if (Fires("low_panel")) {
        Fault();
    }
    if (g_panelDraws < 8) {
        g_panelY[g_panelDraws] = y;
    }
    ++g_panelDraws;
    if (id == 0x274) {
        for (int r = 0; r < 310; ++r) {
            if (y + r >= At<int>(0x10c731c) && y + r < At<int>(0x10c7318)) {
                Px(x, y + r) = static_cast<WORD>(0x4000 + r);
                Px(x + 225, y + r) = static_cast<WORD>(0x4000 + r);
            }
        }
    }
    return 1;
}

void __cdecl FakeOwnSidebarPos() // ui_set_sidebar_position at 1024 (and 800) wide
{
    At<int>(aSidebarX) = At<int>(aScreenW) == 1024 ? 798 : 638;
}

// The game's drawing buffer, as wide as Px takes it to be, and its own sidebar position.
void LowScreen()
{
    Thunk(0x5b5a00, reinterpret_cast<void *>(&FakeOwnSidebarPos));
    static WORD back[1920 * 1080];
    At<BYTE *>(aDrawBuffer) = reinterpret_cast<BYTE *>(back);
    At<int>(aPitch) = 1920 * 2;
    At<int>(aDdW) = 1920;
}

void LowSidebar()
{
    using Fn = void(__cdecl *)();
    using Draw_fn = int(__cdecl *)(int, int, int, int, int, int);
    core_config c = Config1920();
    PlantLowValues();
    LowScreen();
    Check(emperor::low_sidebar::Attach(), "the game's eleven values as expected");
    Thunk(0x413960, reinterpret_cast<void *>(&FakeLowPanelDraw));
    emperor::resolution::InstalledForTest(&c);
    const auto position = Res<Fn>("ui_set_sidebar_position");
    const auto draw = Res<Draw_fn>("image_draw");
    for (int w : {1024, 1920}) {
        for (const LowCase &k : kLowCases) {
            std::printf("  %d x %d\n", w, k.h);
            At<int>(aScreenW) = w;
            At<int>(aScreenH) = k.h;
            At<int>(aDdH) = k.h;
            At<int>(0x10c7318) = k.h; // the clip rows: the screen
            At<int>(0x10c731c) = 0;
            position();
            Check(LowValuesAre(k), "the eleven values, and nothing beside them");
            const int x = w - 226, cut = k.h < 768 ? 768 - k.h : 0;
            Check(At<int>(aSidebarX) == x, "the sidebar where it is at any height");
            for (int y = 0; y < 1080; ++y) {
                Px(x, y) = Px(x + 225, y) = 0x0101;
            }
            g_panelDraws = 0;
            draw(0x274, x, 458, 0, 0, 0);
            bool ok = true;
            for (int y = 0; y < 1080; ++y) {
                int row = -1; // the picture's row wanted there
                if (y >= 458 && y < 548) {
                    row = y - 458;
                }
                else if (y >= 548 && y < 768 - cut) {
                    row = y - 458 + cut;
                }
                const WORD want = row < 0 ? 0x0101 : static_cast<WORD>(0x4000 + row);
                ok = ok && Px(x, y) == want && Px(x + 225, y) == want;
            }
            Check(ok, "the lower panel's picture: rows 0..89, then from 90 + the missing rows to its last (309)");
            Check(At<int>(0x10c7318) == k.h && At<int>(0x10c731c) == 0, "the game's clip rows back");
            Check(g_panelDraws == (cut ? 2 : 1), "one drawing at 768 rows and more");
            g_panelDraws = 0;
            draw(0x275, x, 458, 0, 0, 0);
            draw(0x274, x, 457, 0, 0, 0);
            Check(g_panelDraws == 2, "another picture there, or this one elsewhere: as the game draws it");
        }
    }
    // The game's own smaller sizes have a sidebar of their own.
    At<int>(aScreenW) = 800;
    At<int>(aScreenH) = 600;
    position();
    Check(LowValuesAre(kLowCases[0]), "800 x 600: the game's values");

    // One value changed by somebody else: none is written, and the game goes back to its own size.
    At<int>(aScreenW) = 1280;
    At<int>(0x449291) = 200;
    At<int>(aScreenH) = 720;
    position();
    At<int>(0x449291) = 166;
    Check(LowValuesAre(kLowCases[0]) && LogContains("the sidebar could not be shortened") &&
              LogContains("the message list's height less 104 is not as it was left"),
          "a value not as it was left: nothing changed, back to the game's own size");
}

// The same on the way back from 720 rows: the other ten are the game's again.
void LowSidebarBack()
{
    PlantLowValues();
    Check(emperor::low_sidebar::Attach() && emperor::low_sidebar::Set(48) && LowValuesAre(kLowCases[1]), "720 rows");
    At<int>(0x449291) = 200;
    Check(!emperor::low_sidebar::Set(0) && emperor::low_sidebar::Cut() == 0 && At<int>(0x449291) == 200,
          "somebody else's value stays");
    At<int>(0x449291) = 166;
    Check(LowValuesAre(kLowCases[0]), "the others are the game's again");
    Check(emperor::low_sidebar::Set(33) && emperor::low_sidebar::Set(0) && LowValuesAre(kLowCases[0]),
          "all as they were left: all back");
}

void LowGame() // the game's info as the DLL gives it: 720 rows at least
{
    static core_game_info info = *core_game();
    info.min_height = 720;
    core_game_set(&info);
}

// The city as low as 720 rows (the game's info gives it): the settings reach it, the front-end screens and the way
// back after an error stay 1024 x 768; with the sidebar's values not as expected the city ends at 768.
void LowCityScreen()
{
    using Fn = void(__cdecl *)(int);
    LowGame();
    PlantLowValues();
    emperor::low_sidebar::Attach();
    core_config c = Config1920();
    c.resolution_w = 1280;
    c.resolution_h = 720;
    At<char>(aGameScreen) = 0;
    emperor::resolution::InstalledForTest(&c);
    Res<Fn>("screen_mode_get_size")(3);
    Check(At<int>(aScreenW) == 1024 && At<int>(aScreenH) == 768, "a front-end screen: 1024 x 768");
    At<char>(aGameScreen) = 1;
    emperor::resolution::OnLoop();
    Res<Fn>("screen_mode_get_size")(3);
    Check(At<int>(aScreenW) == 1280 && At<int>(aScreenH) == 720, "1280 x 720 in the city");
    ModeChangeTo(1280, 600);
    Res<Fn>("screen_mode_get_size")(3);
    Check(At<int>(aScreenW) == 1280 && At<int>(aScreenH) == 720, "1280 x 600: 720 rows at least");
    core_game_no_low_screens();
    Res<Fn>("screen_mode_get_size")(3);
    Check(At<int>(aScreenW) == 1280 && At<int>(aScreenH) == 768, "no low screens: 768 rows at least");
}

// An error in the change to a low city: the game's own 1024 x 768, not 1024 x 720.
void LowCityScreenFault()
{
    LowGame();
    core_config c = Config1920();
    c.resolution_w = 1280;
    c.resolution_h = 720;
    emperor::resolution::InstalledForTest(&c);
    At<int>(aScreenW) = 1024;
    At<int>(aScreenH) = 768;
    g_fault = "change_mode";
    emperor::resolution::OnLoop();
    Check(At<int>(aScreenW) == 1280 && At<int>(aScreenH) == 720, "the change to 1280 x 720 fails after the size");
    Sleep(520);
    emperor::resolution::OnLoop();
    emperor::resolution::OnLoop();
    Check(At<int>(aScreenW) == 1024 && At<int>(aScreenH) == 768 && LogContains("the game runs at its own 1024x768"),
          "next loops: the game's own 1024 x 768");
}

// An error while the short panel is drawn: the picture as the game draws it, back to the game's own size, and the
// values the game's when it has been laid out again.
void LowSidebarFault()
{
    using Fn = void(__cdecl *)();
    using Draw_fn = int(__cdecl *)(int, int, int, int, int, int);
    core_config c = Config1920();
    PlantLowValues();
    LowScreen();
    emperor::low_sidebar::Attach();
    Thunk(0x413960, reinterpret_cast<void *>(&FakeLowPanelDraw));
    emperor::resolution::InstalledForTest(&c);
    At<int>(aScreenW) = 1280;
    At<int>(aScreenH) = 720;
    At<int>(0x10c7318) = 720;
    At<int>(0x10c731c) = 0;
    Res<Fn>("ui_set_sidebar_position")();
    Check(LowValuesAre(kLowCases[1]), "720 rows");
    g_fault = "low_panel";
    g_panelDraws = 0;
    Check(Res<Draw_fn>("image_draw")(0x274, 1054, 458, 0, 0, 0) == 1 && g_panelDraws == 1 && g_panelY[0] == 458,
          "a fault: drawn once more, the game's way");
    Check(At<int>(0x10c7318) == 720 && At<int>(0x10c731c) == 0, "the clip rows back");
    Check(LogContains("the sidebar's lower panel could not be drawn"), "log: back to the game's own size");
    At<int>(aScreenW) = 1024;
    At<int>(aScreenH) = 768;
    Res<Fn>("ui_set_sidebar_position")();
    Check(LowValuesAre(kLowCases[0]), "1024 x 768 after the error: the game's values");
}

// A value not the game's at start-up: none is ever changed.
void LowSidebarSites()
{
    for (const LowValue &v : kLowValues) {
        PlantLowValues();
        ++*reinterpret_cast<BYTE *>(v.at + g_imageShift);
        const bool attached = emperor::low_sidebar::Attach();
        --*reinterpret_cast<BYTE *>(v.at + g_imageShift);
        Check(!attached && !emperor::low_sidebar::Set(48) && LowValuesAre(kLowCases[0]) &&
                  emperor::low_sidebar::Cut() == 0,
              "a value not as expected: not attached, nothing changed");
    }
}

struct Scenario {
    const char *name;
    void (*run)();
};

// --- The save window's hand-over to the game (games/emperor/save_window): the fake file_dialog_confirm reads what
// was written for it and, as the game's, writes current_save_name only when it finished (a save declined does not);
// before a load the session object's reset (0x5004f0, __thiscall on multiplayer_state_get's object) runs, as
// file_menu_load does.
constexpr DWORD aFileNameS = 0x10ddcd0, aLastNameS = 0x10ddc8c, aModeS = 0x10c6f88, aBuildToolS = 0x88ebdc;
bool g_confirmFinishes = true;
int g_confirmCalls = 0, g_confirmMode = -1, g_confirmButton = -1, g_resetCalls = 0;
std::string g_confirmName;
int g_session = 0;      // multiplayer_state_get's object
void *g_resetThis = nullptr;

char *Buffer(DWORD address)
{
    return const_cast<char *>(&At<char>(address));
}

void __cdecl FakeConfirmS()
{
    ++g_confirmCalls;
    g_confirmName = Buffer(aFileNameS);
    g_confirmMode = At<char>(aModeS);
    g_confirmButton = At<int>(aButtonParamE);
    if (g_confirmFinishes) {
        std::snprintf(Buffer(aLastNameS), 65, "%s", g_confirmName.c_str());
    }
}
void *__cdecl FakeSessionS()
{
    return &g_session;
}
void __fastcall FakeResetS(void *self, void *) // __thiscall, no stack arguments
{
    ++g_resetCalls;
    g_resetThis = self;
}

void SaveWindowConfirm()
{
    namespace co = core::options;
    Thunk(0x4018e0, reinterpret_cast<void *>(&FakeConfirmS));
    Thunk(0x408ac0, reinterpret_cast<void *>(&FakeSessionS));
    Thunk(0x5004f0, reinterpret_cast<void *>(&FakeResetS));
    std::snprintf(Buffer(aLastNameS), 65, "older");
    std::snprintf(Buffer(aFileNameS), 65, "a longer name that was there before");
    At<int>(aBuildToolS) = 7;
    bool done = emperor::save_window::ConfirmForTest(co::SaveMode::Load, "Jiangling");
    Check(done && g_confirmCalls == 1 && g_confirmName == "Jiangling" && g_confirmMode == 1 && g_confirmButton == 1,
          "save window: Load: the name, mode 1 and button_param 1 for the game's confirm; done");
    Check(g_resetCalls == 1 && g_resetThis == &g_session && At<int>(aBuildToolS) == 0,
          "save window: Load: the session reset on its object and the building tool let go first (as file_menu_load)");
    g_confirmFinishes = false;
    At<int>(aBuildToolS) = 7;
    done = emperor::save_window::ConfirmForTest(co::SaveMode::Save, "Jiangling 2");
    Check(!done && g_confirmMode == 0 && std::string(Buffer(aLastNameS)) == "Jiangling",
          "save window: Save declined (No to saving over): not done, the last name put back");
    Check(g_resetCalls == 1 && At<int>(aBuildToolS) == 7, "save window: Save: no reset, the building tool left");
}

// The game's question before saving over a file (modal_dialog_run): 6 is Yes; it answers 7 for No, and 0 or -1 when the
// game is being closed under it. Without our own save format the window is given nothing of it.
int g_askAnswer = 0, g_askGroup = 0, g_askIndex[2] = {}, g_askTexts = 0;
const char *__cdecl FakeAskText(int group, int index)
{
    g_askGroup = group;
    g_askIndex[g_askTexts++ & 1] = index;
    return accents::Game(index == 0x51 ? "File Exists" : "Overwrite existing file?");
}
int __cdecl FakeAskBox(const char *title, const char *text, int buttons)
{
    RecordDraw("title", title);
    RecordDraw("box", text, buttons);
    g_modal.title = title;
    g_modal.text = text;
    g_modal.buttons = buttons;
    return g_askAnswer;
}

void SaveWindowAsk()
{
    Check(!emperor::game_menu::AskSaveOverMatches(), "save window: the question's box is not the known one: no export");
    Plant(0x5bfe60, {0x83, 0xec, 0x20, 0x53, 0x33, 0xc0, 0xa0, 0x45});
    Check(emperor::game_menu::AskSaveOverMatches(), "save window: the question's box is the known one");
    Thunk(0x5bfe60, reinterpret_cast<void *>(&FakeAskBox));
    Thunk(0x5278b0, reinterpret_cast<void *>(&FakeAskText));
    for (int answer : {6, 7, 0, -1, 1}) {
        g_askAnswer = answer;
        At<char>(0x10de073) = 1;
        const bool yes = emperor::game_menu::AskSaveOver();
        const std::string what = "save window: the question answered " + std::to_string(answer) +
                                 (answer == 6 ? ": Yes" : ": not Yes, nothing written");
        Check(yes == (answer == 6) && At<char>(0x10de073) == 0, what.c_str());
    }
    Check(g_modal.title == "File Exists" && g_modal.text == "Overwrite existing file?" && g_modal.buttons == 4 &&
              g_askGroup == 5 && g_askIndex[0] + g_askIndex[1] == 0x51 + 0x52,
          "save window: the question is the game's own, its texts as they are, Yes / No");
}

// A save our reader refuses: the fakes of the game's callers go on to the city whatever the read returns, as the game's
// do. What is put back, the last name, where the reason is told.
constexpr DWORD aScreenR = 0x10de045, aSidebarDialogR = 0x115f5a0, aRedrawR = 0x10de036, aEditorR = 0x88ec38,
                aTutorialNumberR = 0x875aa4, aTutorialGroupR = 0x1e52218;
const char *g_loadPathR = "";
int g_gameLoadsR = 0, g_screenAtBoxR = -1, g_boxesR = 0;
int g_gameAnswerR = 0; // 1: the game empties the city and cannot open the file

int __cdecl FakeGameLoadR(const char *, int)
{
    ++g_gameLoadsR;
    return g_gameAnswerR;
}

int LoadR(const char *path, DWORD caller = 0)
{
    return emperor::game_load::LoadForTest(path, 1, &FakeGameLoadR, false, caller);
}

void GoesOnToTheCity()
{
    At<int>(aTutorialNumberR) = -1;
    At<int>(aTutorialGroupR) = -1;
    At<unsigned char>(aScreenR) = 1;
    At<char>(aSidebarDialogR) = 0;
    At<char>(aRedrawR) = 0;
}

void __cdecl FakeConfirmLoadR()
{
    LoadR(g_loadPathR);
    GoesOnToTheCity();
    std::snprintf(Buffer(aLastNameS), 65, "%s", Buffer(aFileNameS));
}

void __cdecl FakeResumeR()
{
    At<int>(aEditorR) = 0;
    LoadR(g_loadPathR);
    GoesOnToTheCity();
}

const char *__cdecl FakeTextR(int group, int index)
{
    return accents::Game(group == 293 && index == 0 ? "Resume Campaign" : group == 293 && index == 1 ? "Load Saved Mission" : "");
}

std::string g_drawnR;                  // the box's text as it is drawn, each line with where it is
std::string g_sizedR;                  // ... and the one line the box takes its width from
std::string g_linesR;                  // ... and the lines alone
bool g_drawsR = false;                 // FakeOkBoxR draws its text as the box does
void __cdecl FakeTextCenteredR(const char *text, int x, int y, int width, int font, int, int)
{
    const std::string line = text;
    accents::See("a line of the box", text);
    g_linesR += line;
    const size_t from = line.find_first_not_of(' '), to = line.find_last_not_of(' ');
    g_drawnR += std::to_string(y) + ":" + line.substr(from, to + 1 - from) + (x == 10 && width == 500 && font == 7 ? "|" : "?");
}
int __cdecl FakeLinesBoxR(const char *title, const char *text, int buttons)
{
    g_modal.title = title;
    g_modal.buttons = buttons;
    g_sizedR = text;
    g_drawnR.clear();
    return emperor::game_menu::BoxDraw(title, text, buttons);
}

// modal_dialog_draw's parts that are ours: the panel of 7 rows, the text, the buttons' top from the box's (100).
struct {
    int rows = 0, top = 0, height = 0;
    bool registers = false, faults = false;
} g_boxR;
void __cdecl FakePanelR(int x, int y, int columns, int rows, int offsetX, int offsetY)
{
    g_boxR.rows = x == 1 && y == 100 && columns == 3 && offsetX == 4 && offsetY == 5 ? rows : -1;
}
int __cdecl FakeBoxDrawR(const char *, const char *text, int)
{
    emperor::game_menu::BoxPanel(1, 100, 3, 7, 4, 5);
    if (g_boxR.faults) {
        Fault();
    }
    emperor::game_menu::BoxText(text, 10, 48, 500, 7, 0, 0);
    int top = 100, buttons = 0, third = 0, edx = 0x1234, equal = 0;
    __asm__ volatile("cmpl $0x1234, %%edx\n\t" // the flags are used after the call
                     "call _emperor_box_buttons\n\t"
                     "movl $0, %%ecx\n\t"
                     "jne 1f\n\t"
                     "movl $1, %%ecx\n"
                     "1:\n\t"
                     : "+D"(top), "=b"(buttons), "=a"(third), "+d"(edx), "=c"(equal)
                     :
                     : "cc", "memory");
    g_boxR.top = buttons - 100;
    g_boxR.height = top - buttons + 0x5f; // as the game works it out
    g_boxR.registers = third == 0x55555556 && edx == 0x1234 && equal == 1;
    return 1;
}
bool BoxIsR(int rows, int buttons)
{
    return g_boxR.rows == rows && g_boxR.top == buttons && g_boxR.height == 25 && g_boxR.registers;
}

// A text of two lines in the game's box.
void BoxLines()
{
    Thunk(0x5bfe60, reinterpret_cast<void *>(&FakeLinesBoxR));
    Thunk(0x5bfa00, reinterpret_cast<void *>(&FakeBoxDrawR));
    Thunk(0x5363f0, reinterpret_cast<void *>(&FakePanelR));
    Thunk(0x527a80, reinterpret_cast<void *>(&FakeMenuTextWidth));
    Thunk(0x408170, reinterpret_cast<void *>(&FakeImageGetId));
    Thunk(0x5282a0, reinterpret_cast<void *>(&FakeTextCenteredR));
    emperor::game_menu::SetLinesForTest(true);
    emperor::game_menu::OkBox("Title", "A first line that is the wider one\nThe second");
    Check(g_drawnR == "50:A first line that is the wider one|66:The second|" &&
              g_sizedR.find("The second") == std::string::npos && g_sizedR.find("wider") != std::string::npos,
          "the box: two lines, its width from the first");
    Check(BoxIsR(8, 86), "... one row higher, its button as much lower");
    emperor::game_menu::OkBox("Title", "The first\nA second line that is the wider one");
    Check(g_drawnR == "50:The first|66:A second line that is the wider one|" &&
              g_sizedR.find("wider") != std::string::npos,
          "... its width from the second, the lines in their order");
    emperor::game_menu::OkBox("Title", "The first\nThe second, the widest one\nThe third line");
    Check(g_drawnR == "50:The first|66:The second, the widest one|82:The third line|" && BoxIsR(9, 102) &&
              g_sizedR.find("widest") != std::string::npos,
          "... three lines: two rows higher, the free rows above them the same");
    // Letters past 0x7f, two bytes in our texts and one in the game's: the box is still known as one of several lines.
    emperor::game_menu::OkBox("Title \xc3\xa9o", "First \xc3\xa9o\nSecond, the widest one \xc3\xa9o\nThird \xc3\xa9o");
    Check(g_drawnR == "50:First \xe9o|66:Second, the widest one \xe9o|82:Third \xe9o|" && BoxIsR(9, 102) &&
              g_sizedR.find("widest one \xe9o") != std::string::npos &&
              g_modal.title.find("Title \xe9o") != std::string::npos,
          "... with accents: every line and the title once in the game's bytes, the box as high");
    emperor::game_menu::OkBox("Title", "One line");
    Check(g_drawnR == "48:One line|" && BoxIsR(7, 70), "... one line where the game has it");
    static core::diag::Feature box{"test: a box that faults"};
    g_boxR.faults = true;
    const bool whole = core::diag::Guarded(box, [](void *) { emperor::game_menu::OkBox("Title", "The first\nThe second"); },
                                           nullptr);
    g_boxR.faults = false;
    g_drawnR.clear();
    emperor::game_menu::BoxDraw("Title", "The game's own", 4);
    Check(!whole && g_drawnR == "48:The game's own|" && BoxIsR(7, 70),
          "... and the game's own boxes as they are, also after an error in one of ours");
    emperor::game_menu::SetLinesForTest(false);
    emperor::game_menu::OkBox("Title", "The first\nThe second");
    Check(g_drawnR == "48:The first|", "... the call not the known one: only the first line");
    Plant(0x5bfe2d, {0xe8, 0xce, 0xfb, 0xff, 0xff, 0x8b, 0xf0, 0xe8});
    Plant(0x5bfa00, {0x83, 0xec, 0x20, 0xa1, 0x1c, 0xe0, 0x0d, 0x01});
    Plant(0x5bfac4, {0xe8, 0x27, 0x69, 0xf7, 0xff, 0x8b, 0x15, 0x10});
    Plant(0x5363f0, {0x51, 0xa1, 0x1c, 0xf5, 0x15, 0x01, 0x85, 0xc0});
    Plant(0x5bfc5e, {0x8d, 0x5f, 0x46, 0xb8, 0x56, 0x55, 0x55, 0x55});
    auto runs = [](DWORD at, const void *target) {
        const BYTE *code = reinterpret_cast<const BYTE *>(at + g_imageShift);
        DWORD to = 0;
        std::memcpy(&to, code + 1, 4);
        return code[0] == 0xe8 && to + reinterpret_cast<DWORD>(code + 5) == reinterpret_cast<DWORD>(target);
    };
    BYTE *call = reinterpret_cast<BYTE *>(0x5bfc4f + g_imageShift);
    const BYTE other[8] = {0xe8, 0x4c, 0x86, 0xf6, 0xff, 0x8b, 0x4c, 0x25};
    std::memcpy(call, other, sizeof(other));
    Check(!emperor::game_menu::AttachLines() && std::memcmp(call, other, sizeof(other)) == 0 &&
              *reinterpret_cast<BYTE *>(0x5bfc5e + g_imageShift) == 0x8d &&
              !runs(0x5bfe2d, reinterpret_cast<void *>(&emperor::game_menu::BoxDraw)),
          "... and it is left as it is");
    call[7] = 0x24; // the game's: call text_draw_centered; mov ecx, [esp + 0x58]
    const bool attached = emperor::game_menu::AttachLines();
    const BYTE *after = reinterpret_cast<const BYTE *>(0x5bfc63 + g_imageShift);
    Check(attached && call[5] == 0x8b && call[6] == 0x4c && call[7] == 0x24 &&
              runs(0x5bfc4f, reinterpret_cast<void *>(&emperor::game_menu::BoxText)) &&
              runs(0x5bfe2d, reinterpret_cast<void *>(&emperor::game_menu::BoxDraw)) &&
              runs(0x5bfac4, reinterpret_cast<void *>(&emperor::game_menu::BoxPanel)) &&
              runs(0x5bfc5e, reinterpret_cast<void *>(&emperor_box_buttons)) && after[0] == 0x90 && after[1] == 0x90 &&
              after[2] == 0x90,
          "... the known ones: they run ours, the code after them as it was");
    Thunk(0x5bfa00, reinterpret_cast<void *>(&FakeBoxDrawR));
    Thunk(0x5363f0, reinterpret_cast<void *>(&FakePanelR));
    emperor::game_menu::OkBox("Title", "The first\nThe second");
    Check(g_drawnR == "50:The first|66:The second|", "... and both lines are drawn");
}

// The game's own modal_dialog_draw, run from a copy of the player's Emperor.exe (TEST_RESTORE_EXE): everything it draws
// goes through these seven functions, so the same calls with the same numbers are the same picture.
constexpr DWORD kBoxCode = 0x5bfa00, kBoxCodeEnd = 0x5bfdd4, aBoxButtons = 0x85e900, aBoxDone = 0x13f8090,
                aBoxChoice = 0x13f8094;
std::string g_callsX;
void LogX(const char *what, std::initializer_list<int> numbers)
{
    g_callsX += what;
    for (int n : numbers) {
        g_callsX += " " + std::to_string(n);
    }
    g_callsX += "\n";
}
void __cdecl PanelX(int x, int y, int columns, int rows, int a, int b) { LogX("panel", {x, y, columns, rows, a, b}); }
void __cdecl TitlePanelX(int x, int y, int columns, int rows, int a, int b) { LogX("title", {x, y, columns, rows, a, b}); }
void __cdecl TextX(const char *text, int x, int y, int width, int font, int color, int flag)
{
    LogX(text, {x, y, width, font, color, flag});
}
void __cdecl ButtonX(int a, int x, int y, int width, int height, int color, int b, int c)
{
    LogX("button", {a, x, y, width, height, color, b, c});
}
void __cdecl ButtonTextX(int group, int index, int x, int y, int width, int font, int color, int a, int b)
{
    LogX("button text", {group, index, x, y, width, font, color, a, b});
}
int __cdecl WidthX(const char *text, int font) { return static_cast<int>(std::strlen(text)) * (font == 0x1e1c ? 13 : 7); }
int __fastcall ImageIdX(void *, void *, int id) { return id; }

// What the game's file has at these addresses. False: another file.
bool ReadExe(const char *path, DWORD first, DWORD end, std::vector<BYTE> *out)
{
    std::vector<BYTE> f;
    if (FILE *in = std::fopen(path, "rb")) {
        std::fseek(in, 0, SEEK_END);
        f.resize(static_cast<size_t>(std::ftell(in)));
        std::fseek(in, 0, SEEK_SET);
        f.resize(std::fread(f.data(), 1, f.size(), in));
        std::fclose(in);
    }
    if (f.size() < 0x1000) {
        return false;
    }
    const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS32 *>(
        f.data() + reinterpret_cast<const IMAGE_DOS_HEADER *>(f.data())->e_lfanew);
    const IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++s) {
        const DWORD from = nt->OptionalHeader.ImageBase + s->VirtualAddress;
        if (first >= from && end <= from + s->SizeOfRawData && s->PointerToRawData + (end - from) <= f.size()) {
            const BYTE *at = f.data() + s->PointerToRawData + (first - from);
            out->assign(at, at + (end - first));
            return true;
        }
    }
    return false;
}

// One drawing: the calls, the buttons' places for the mouse, how many buttons and the one it says was clicked.
std::string DrawX(bool ours, const char *title, const char *text, int buttons, int width, int height)
{
    At<int>(aScreenW) = width;
    At<int>(aScreenH) = height;
    std::memset(const_cast<BYTE *>(&At<BYTE>(aBoxButtons)), 0, 3 * 0x1c);
    At<BYTE>(aBoxDone) = 1;
    At<int>(aBoxChoice) = 0;
    g_callsX.clear();
    const auto game = reinterpret_cast<int(__cdecl *)(const char *, const char *, int)>(kBoxCode + g_imageShift);
    const int r = ours ? emperor::game_menu::BoxDraw(title, text, buttons) : game(title, text, buttons);
    LogX("answer", {r, At<int>(0x13f8098)});
    for (int b = 0; b < 3; ++b) {
        const DWORD at = aBoxButtons + static_cast<DWORD>(b) * 0x1c;
        LogX("place", {At<short>(at), At<short>(at + 2), At<short>(at + 4), At<short>(at + 6)});
    }
    return g_callsX;
}

int __cdecl LinesBoxX(const char *title, const char *text, int buttons)
{
    DrawX(true, title, text, buttons, 1024, 768);
    return 1;
}

// Letters as wide as the player's own fonts have them (text_get_width 0x527a80): China_Fonts.sg3 beside the pack, the
// letters' table 0x8549ac of Emperor.exe.
core::assets::Sg3Pack g_fontsX;
std::vector<BYTE> g_lettersX;
int __cdecl FontWidthX(const char *text, int font)
{
    const bool title = font == 0x1e1c;
    int width = 0;
    for (; *text; ++text) {
        const BYTE c = static_cast<BYTE>(*text);
        int w = 0, h = 0;
        if (c == ' ') {
            width += title ? 10 : 6;
        }
        else if (g_lettersX[c] && g_fontsX.Size(g_fontsX.GroupFirst(font - 0x1e00) + g_lettersX[c] - 1, &w, &h)) {
            width += w + (title ? 1 : 0);
        }
    }
    return width;
}

// Our texts in the game's box, laid out and drawn by the game's code: no box wider than a screen of 800 has room for.
void BoxWidths(const char *exe)
{
    namespace text = emperor::options_text;
    namespace word = core::ui::notice;
    constexpr int kWidest = 780;
    const char *pack = std::getenv("TEST_RESTORE_PACK");
    std::string fonts = pack ? pack : "";
    const size_t slash = fonts.find_last_of("\\/");
    wchar_t path[MAX_PATH] = L"";
    fonts = slash == std::string::npos ? "" : fonts.substr(0, slash + 1) + "China_Fonts.sg3";
    MultiByteToWideChar(CP_ACP, 0, fonts.c_str(), -1, path, MAX_PATH);
    if (fonts.empty() || !ReadExe(exe, 0x8549ac, 0x8549ac + 256, &g_lettersX) || !g_fontsX.Open(path)) {
        std::printf("  the boxes' widths: SKIPPED (no China_Fonts.sg3 beside TEST_RESTORE_PACK)\n");
        return;
    }
    Thunk(0x527a80, reinterpret_cast<void *>(&FontWidthX));
    struct {
        const char *what;
        core::lang::Str title, text;
    } const boxes[] = {
        {"a mission whose city is missing", text::kMissionCant, text::kMissionMissingCity},
        {"a mission whose city is damaged", text::kMissionCant, text::kMissionDamagedCity},
        {"a city not kept", text::kCityNotKeptTitle, text::kCityNotKept},
        {"a city not kept, the game to be started again", text::kCityNotKeptTitle, text::kCityNotKeptRestart},
        {"a save that is damaged", text::kMissionCant, word::kSaveDamaged},
        {"a save not read before the game is started again", text::kMissionCant, word::kSaveRestart},
    };
    for (const auto &b : boxes) {
        emperor::game_menu::OkBox(b.title.english, b.text.english);
        int x = 0, y = 0, columns = 0, rows = 0;
        std::sscanf(g_callsX.c_str(), "panel %d %d %d %d", &x, &y, &columns, &rows);
        std::printf("  %4d x %d  %s\n", columns * 16, rows * 16, b.what);
        Check(columns > 0 && columns * 16 <= kWidest && x >= (1024 - kWidest) / 2, "... the box is not too wide");
    }
}

void BoxOfTheGame()
{
    const char *exe = std::getenv("TEST_RESTORE_EXE");
    std::vector<BYTE> code;
    if (!exe || !*exe || !ReadExe(exe, kBoxCode, kBoxCodeEnd, &code)) {
        std::printf("  the game's own box, its code run: SKIPPED (TEST_RESTORE_EXE is not set to an Emperor.exe)\n");
        return;
    }
    BYTE *to = const_cast<BYTE *>(&At<BYTE>(kBoxCode));
    std::memcpy(to, code.data(), code.size());
    Plant(0x5bfe2d, {0xe8, 0xce, 0xfb, 0xff, 0xff, 0x8b, 0xf0, 0xe8});
    Plant(0x5363f0, {0x51, 0xa1, 0x1c, 0xf5, 0x15, 0x01, 0x85, 0xc0});
    // Its addresses, which stand in the copy: moved as the copy is, once ours is attached (that compares the bytes).
    auto move = [&] {
        for (size_t i = 0; i + 4 <= code.size(); ++i) {
            DWORD v = 0;
            std::memcpy(&v, code.data() + i, 4);
            for (DWORD known : {0x10de01cu, 0x10de018u, 0x10de010u, 0x10de014u, 0x13f8098u, 0x13f8090u, 0x13f8094u,
                                0xa599fcu, 0x85e902u, 0x5bfdc0u, 0x5bfb05u, 0x5bfb2bu, 0x5bfb61u, 0x5bfb98u, 0x5bfbc2u}) {
                if (v == known) {
                    v += g_imageShift;
                    std::memcpy(to + i, &v, 4);
                    i += 3;
                    break;
                }
            }
        }
        FlushInstructionCache(GetCurrentProcess(), to, code.size());
        Thunk(0x5363f0, reinterpret_cast<void *>(&PanelX));
        Thunk(0x5362b0, reinterpret_cast<void *>(&TitlePanelX));
        Thunk(0x5282a0, reinterpret_cast<void *>(&TextX));
        Thunk(0x5360d0, reinterpret_cast<void *>(&ButtonX));
        Thunk(0x535f50, reinterpret_cast<void *>(&ButtonTextX));
        Thunk(0x527a80, reinterpret_cast<void *>(&WidthX));
        Thunk(0x408170, reinterpret_cast<void *>(&ImageIdX));
    };
    auto all = [](bool ours) {
        std::string s;
        for (int buttons : {0, 1, 2, 3, 4, 5, 6, 0x24}) {
            for (const char *text : {"Do you wish to leave the current game?", "No", "A text a good deal wider than its title is"}) {
                s += DrawX(ours, "Exit Game", text, buttons, 1024, 768) + DrawX(ours, "Exit Game", text, buttons, 2561, 1441);
            }
        }
        return s;
    };
    move();
    const std::string before = all(false);
    Check(before.find("panel 369 334 18 7 ") != std::string::npos && before.find("answer 6 2\n") != std::string::npos,
          "the game's own box, its code run: drawn, the answer Yes of two buttons");
    std::memcpy(to, code.data(), code.size());
    Plant(0x5363f0, {0x51, 0xa1, 0x1c, 0xf5, 0x15, 0x01, 0x85, 0xc0});
    const bool attached = emperor::game_menu::AttachLines();
    move();
    Check(attached && to[0x5bfc5e - kBoxCode] == 0xe8 && all(true) == before,
          "... with ours attached: every call of every kind of box, the buttons' places and the answer the same");
    Thunk(0x5bfe60, reinterpret_cast<void *>(&LinesBoxX));
    emperor::game_menu::OkBox("Title", "The first\nA second line that is the wider one");
    // The box's top at 334: the panel of 8 rows, the lines at 384 and 400, the button from 420 to 445.
    auto has = [](const char *s) { return g_callsX.find(s) != std::string::npos; };
    Check(has(" 334 ") && has(" 8 0 0\n") && has(" 384 ") && has(" 400 ") && !has(" 382 "), "... a text of two lines: higher");
    // Left, top, right, bottom.
    Check(has("button 0 465 420 95 25 ") && has("place 465 420 560 445\n"),
          "... the mouse finds its button where it is drawn");
    Check(DrawX(true, "Exit Game", "No", 4, 1024, 768) == DrawX(false, "Exit Game", "No", 4, 1024, 768),
          "... the game's next box as before");
    BoxWidths(exe);
}

int __cdecl FakeOkBoxR(const char *title, const char *text, int buttons)
{
    RecordDraw("title", title);
    RecordDraw("box", text, buttons);
    ++g_boxesR;
    g_screenAtBoxR = At<unsigned char>(aScreenR);
    g_modal.title = title;
    g_modal.text = text;
    g_modal.buttons = buttons;
    if (g_drawsR) {
        g_linesR.clear();
        emperor::game_menu::BoxText(text, 10, 48, 500, 7, 0, 0);
        g_modal.text = g_linesR;
    }
    return 1;
}

void AtScreenR(unsigned char screen)
{
    At<unsigned char>(aScreenR) = screen;
    At<char>(aSidebarDialogR) = 3;
    At<char>(aRedrawR) = 0;
    At<int>(aEditorR) = 2;
    At<int>(aTutorialNumberR) = 5;
    At<int>(aTutorialGroupR) = 4;
    std::snprintf(Buffer(aLastNameS), 65, "older");
}

bool AsItWasR(unsigned char screen)
{
    return At<unsigned char>(aScreenR) == screen && At<char>(aSidebarDialogR) == 3 && At<char>(aRedrawR) == 1 &&
           At<int>(aEditorR) == 2 && At<int>(aTutorialNumberR) == 5 && At<int>(aTutorialGroupR) == 4 &&
           std::string(Buffer(aLastNameS)) == "older";
}

bool InTheCityR(const char *last)
{
    return At<unsigned char>(aScreenR) == 1 && At<char>(aSidebarDialogR) == 0 && At<int>(aTutorialNumberR) == -1 &&
           std::string(Buffer(aLastNameS)) == last;
}

bool SaysR(const std::string &text, const char *why) // the box may be laid out on more than one line
{
    std::string a, b;
    for (char c : text) {
        a += c > ' ' ? std::string(1, c) : "";
    }
    for (const char *p = why; *p; ++p) {
        b += *p > ' ' ? std::string(1, *p) : "";
    }
    return a.find(b) != std::string::npos;
}

// The box fails after it has set its own screen, as 0x5bfe60 does first.
int __cdecl FaultingOkBoxR(const char *title, const char *text, int buttons)
{
    RecordDraw("title", title);
    RecordDraw("box", text, buttons);
    ++g_boxesR;
    At<unsigned char>(aScreenR) = 0x54;
    At<char>(aRedrawR) = 0;
    return *reinterpret_cast<volatile int *>(4);
}

// An error in the box: the player still at the menu; from then on no box, a refused Resume Campaign goes to the city as
// the game does, with the notice there. start: the error is in the command line's box, else in Resume Campaign's.
void SaveRefusedBoxFaults(const char *refusedFile, bool start)
{
    int &notices = core::output::g_captionNotices;
    Thunk(0x5bfe60, reinterpret_cast<void *>(&FaultingOkBoxR));
    g_loadPathR = refusedFile;
    auto fromStart = [&] {
        AtScreenR(0x0d);
        notices = g_boxesR = 0;
        LoadR(refusedFile, 0x536d3c);
        GoesOnToTheCity();
        emperor::save_window::OnLoop();
    };
    auto resume = [&] {
        AtScreenR(0x30);
        notices = g_boxesR = 0;
        emperor::save_window::ResumeForTest();
    };
    if (start) {
        fromStart();
        Check(At<unsigned char>(aScreenR) == 0 && At<char>(aRedrawR) == 1 && g_boxesR == 1 && notices == 0,
              "the command line's save refused, an error in the box: the main menu");
    }
    else {
        resume();
        Check(AsItWasR(0x30) && g_boxesR == 1 && notices == 0,
              "Resume Campaign refused, an error in the box: still at the campaign menu");
    }
    resume();
    Check(InTheCityR("older") && g_boxesR == 0 && notices == 1,
          "... and the next Resume Campaign refused: no box, to the city with the notice");
    fromStart();
    Check(At<unsigned char>(aScreenR) == 0 && At<char>(aRedrawR) == 1 && g_boxesR == 0,
          "... and the command line's save refused: the main menu, no box");
}

// The box ready, and a file of ours by its name with nothing in it: refused.
void SaveRefusedStartBoxFault()
{
    const char *const kFile = "test_restore_refused_start.svx";
    if (FILE *f = std::fopen(kFile, "wb")) {
        std::fwrite("\0\0\0\0", 1, 4, f);
        std::fwrite(emperor::save_preview::kSvxMark, 1, 8, f);
        std::fclose(f);
    }
    emperor::save_svx::SetForTest(true, true, true);
    Thunk(0x516850, reinterpret_cast<void *>(&FakeResumeR));
    Thunk(0x527a80, reinterpret_cast<void *>(&FakeMenuTextWidth));
    Thunk(0x408170, reinterpret_cast<void *>(&FakeImageGetId));
    Thunk(0x5278b0, reinterpret_cast<void *>(&FakeTextR));
    emperor::options_original::AttachForTest();
    emperor::save_window::SetBoxForTest(true);
    SaveRefusedBoxFaults(kFile, true);
    DeleteFileA(kFile);
}

// The start gives up at the first place that is not the known one (the fake game has none of them), with the larger
// tables in already: no game is saved in this run. ours: our own save format, whose hook refuses and tells the player;
// else the game's save function returns at once.
int g_savesA = 0;

int __cdecl FakeSaveA(const char *)
{
    ++g_savesA;
    return 0;
}

int SaveA()
{
    return reinterpret_cast<int(__cdecl *)(const char *)>(0x534880 + g_imageShift)("Save\\Player\\kept.sav");
}

void AttachGivesUp(bool ours)
{
    int &notices = core::output::g_captionNotices;
    Thunk(0x534880, reinterpret_cast<void *>(&FakeSaveA));
    emperor_attach();
    Check(!emperor::larger_tables::SavesNothing() && SaveA() == 0 && g_savesA == 1,
          "the start gives up, the game's own tables: the game saves as it does");
    emperor::larger_tables::AttachedForTest(!ours);
    emperor_attach();
    notices = g_savesA = 0;
    if (ours) {
        emperor::save_svx::SetForTest(true, true, true);
        Check(emperor::save_svx::Save("Save\\Player\\kept.sav", 0, &FakeSaveA) != 0 && g_savesA == 0 && notices == 1,
              "the start gives up, the larger tables, our own format: nothing written, and the player told");
        Check(SaveA() == 0 && g_savesA == 1, "... by our hook: the game's own function not changed");
    }
    else {
        Check(SaveA() == 1 && g_savesA == 0, "the start gives up, the larger tables: the game's save function writes nothing");
    }
    Check(emperor::larger_tables::SavesNothing(), "... for the whole run");
}

void AttachGivesUpGames()
{
    AttachGivesUp(false);
}

void AttachGivesUpOurs()
{
    AttachGivesUp(true);
}

void PassesR(int frames);

// The game empties the city and cannot open the file: never to that city, from wherever the read was asked for.
int g_menusR = 0;

void __cdecl FakeCampaignMenuR()
{
    ++g_menusR;
    At<unsigned char>(aScreenR) = 0x30;
}

void SaveEmptied(const char *file)
{
    Thunk(0x516660, reinterpret_cast<void *>(&FakeCampaignMenuR));
    namespace co = core::options;
    const char *const kWhy = core::ui::notice::kSaveInUse.english;
    int &notices = core::output::g_captionNotices;
    std::string why;
    g_loadPathR = file;
    g_gameAnswerR = 1;
    auto confirm = [&](unsigned char screen) {
        AtScreenR(screen);
        g_gameLoadsR = notices = g_boxesR = g_menusR = 0;
        return emperor::save_window::ConfirmForTest(co::SaveMode::Load, "wanted");
    };
    for (unsigned char screen : {0x01, 0x07, 0x12, 0x48, 0x49}) {
        const bool done = confirm(screen);
        Check(g_menusR == 1, "a save read in a city, which is emptied: the game opens its campaign menu, with its buttons");
        Check(!done && g_gameLoadsR == 1 && AsItWasR(0x30) && notices == 0 && !emperor::save_window::RefusedForTest(&why),
              "a save read in a city, which is emptied and nothing read: the campaign menu, the last name as it was");
        PassesR(2);
        Check(g_boxesR == 0, "... no box before the menu is drawn");
        PassesR(3);
        Check(g_boxesR == 1 && g_screenAtBoxR == 0x30 && SaysR(g_modal.text, kWhy) &&
                  SaysR(g_modal.title, "Load Saved Mission") && notices == 0,
              "... then the reason in the game's box, once");
        PassesR(5);
        Check(g_boxesR == 1 && At<unsigned char>(aScreenR) == 0x30, "... and still the campaign menu");
    }
    for (unsigned char menu : {0x00, 0x30}) {
        const bool done = confirm(menu);
        Check(!done && AsItWasR(menu) && emperor::save_window::RefusedForTest(&why) && why == kWhy && notices == 0,
              "the same at a menu: still there, the reason for the window");
        PassesR(5);
        Check(g_boxesR == 0, "... no box besides it");
    }
    AtScreenR(0x30);
    g_boxesR = notices = 0;
    emperor::save_window::ResumeForTest();
    Check(AsItWasR(0x30) && g_boxesR == 1 && SaysR(g_modal.text, kWhy) && notices == 0,
          "Resume Campaign, the same: still at the campaign menu, with the reason");
    AtScreenR(0x0d);
    g_boxesR = notices = 0;
    LoadR(file, 0x536d3c);
    GoesOnToTheCity();
    emperor::save_window::OnLoop();
    Check(At<unsigned char>(aScreenR) == 0 && g_boxesR == 1 && SaysR(g_modal.text, kWhy) && notices == 0,
          "the command line's save, the same: the main menu, with the reason");
    // Without the game's box.
    emperor::save_window::SetBoxForTest(false);
    AtScreenR(0x30);
    g_boxesR = notices = 0;
    emperor::save_window::ResumeForTest();
    Check(AsItWasR(0x30) && g_boxesR == 0 && notices == 1, "Resume Campaign without the box: at the menu all the same");
    confirm(0x01);
    PassesR(5);
    Check(AsItWasR(0x30) && g_boxesR == 0 && notices == 1, "a save read in a city without the box: the menu, a notice");
    emperor::save_window::SetBoxForTest(true);
    g_gameAnswerR = 0;
}

void SaveRefused()
{
    namespace co = core::options;
    const char *const kRefusedFile = "test_restore_refused.svx", *const kGoodFile = "test_restore_good.sav";
    const char *const kWhy = core::ui::notice::kSaveDamaged.english;
    int &notices = core::output::g_captionNotices;
    emperor::save_svx::SetForTest(true, true, true);
    // Without the game's box, Resume Campaign goes on as the game does, with a notice.
    Thunk(0x516850, reinterpret_cast<void *>(&FakeResumeR));
    if (FILE *f = std::fopen(kRefusedFile, "wb")) { // ours by its start, and nothing after it
        std::fwrite("\0\0\0\0", 1, 4, f);
        std::fwrite(emperor::save_preview::kSvxMark, 1, 8, f);
        std::fclose(f);
    }
    if (FILE *f = std::fopen(kGoodFile, "wb")) {
        std::fwrite("\5\0\0\0city", 1, 8, f); // an older version of the game: its blocks are not looked at
        std::fclose(f);
    }
    AtScreenR(0x30);
    g_loadPathR = kRefusedFile;
    notices = 0;
    emperor::save_window::ResumeForTest();
    Check(InTheCityR("older") && notices == 1 && g_gameLoadsR == 0,
          "Resume Campaign refused, the box not the known one: as the game goes on, and a notice");

    Thunk(0x4018e0, reinterpret_cast<void *>(&FakeConfirmLoadR));
    Thunk(0x408ac0, reinterpret_cast<void *>(&FakeSessionS));
    Thunk(0x5004f0, reinterpret_cast<void *>(&FakeResetS));
    std::string why;
    auto load = [&](const char *path, unsigned char screen) {
        AtScreenR(screen);
        g_loadPathR = path;
        g_gameLoadsR = notices = g_boxesR = 0;
        return emperor::save_window::ConfirmForTest(co::SaveMode::Load, "wanted");
    };
    bool done = load(kRefusedFile, 0x30);
    Check(!done && AsItWasR(0x30) && g_gameLoadsR == 0,
          "refused at the campaign menu: still there, the last name and the tutorial's place as they were");
    Check(notices == 0 && emperor::save_window::RefusedForTest(&why) && why == kWhy,
          "refused at the campaign menu: the reason for the window, no notice");
    Check(!emperor::save_window::RefusedForTest(&why) && why.empty(), "... told once");
    load(kRefusedFile, 0x30);
    done = load(kGoodFile, 0x30);
    Check(done && InTheCityR("wanted") && g_gameLoadsR == 1 && notices == 0 && !emperor::save_window::RefusedForTest(&why),
          "a good save right after a refused one: read, in the city, nothing told");
    for (unsigned char screen : {0x01, 0x07, 0x12, 0x48, 0x49}) {
        done = load(kRefusedFile, screen);
        Check(!done && AsItWasR(screen) && notices == 1 && !emperor::save_window::RefusedForTest(&why),
              "refused in the city: a notice, the window does not open again, the city as it was");
    }

    // A read nobody holds the reason of (a tutorial's, a multiplayer game's): a notice, as before.
    notices = 0;
    Check(LoadR(kRefusedFile) == 1 && notices == 1, "a read by any other caller: a notice");
    emperor::save_svx::RefusedSave r;
    emperor::save_svx::HoldRefusal();
    Check(!emperor::save_svx::TakeRefusal(&r), "held with no read: not refused");
    Check(LoadR(kRefusedFile) == 1 && notices == 2, "... and the next read is not held");
    emperor::save_svx::HoldRefusal();
    LoadR(kGoodFile);
    LoadR(kRefusedFile);
    Check(notices == 3 && !emperor::save_svx::TakeRefusal(&r), "held for one read only: a second one gives a notice");

    // Resume Campaign, with the box.
    Thunk(0x5bfe60, reinterpret_cast<void *>(&FakeOkBoxR));
    Thunk(0x527a80, reinterpret_cast<void *>(&FakeMenuTextWidth));
    Thunk(0x408170, reinterpret_cast<void *>(&FakeImageGetId));
    Thunk(0x5278b0, reinterpret_cast<void *>(&FakeTextR));
    emperor::options_original::AttachForTest();
    emperor::save_window::SetBoxForTest(true);
    AtScreenR(0x30);
    g_loadPathR = kRefusedFile;
    notices = g_boxesR = 0;
    emperor::save_window::ResumeForTest();
    Check(AsItWasR(0x30) && g_boxesR == 1 && SaysR(g_modal.text, kWhy) && SaysR(g_modal.title, "Resume Campaign") &&
              g_modal.buttons == 0 && notices == 0,
          "Resume Campaign refused: still at the campaign menu, the reason in the game's box, no notice");
    Check(g_screenAtBoxR == 0x30, "Resume Campaign refused: back at the menu before the box opens");
    AtScreenR(0x30);
    g_loadPathR = kGoodFile;
    emperor::save_window::ResumeForTest();
    Check(InTheCityR("older") && g_boxesR == 1, "Resume Campaign read: in the city, no box");

    // The command line's save (game_frame's read returns to 0x536d3c, then it sets the city's screen).
    AtScreenR(0x0d);
    notices = g_boxesR = 0;
    LoadR(kRefusedFile, 0x536d3c);
    GoesOnToTheCity();
    emperor::save_window::OnLoop();
    Check(At<unsigned char>(aScreenR) == 0 && At<char>(aRedrawR) == 1 && notices == 0,
          "the command line's save refused: the main menu before anything else runs, no notice");
    // In the same pass: the main menu's own loop does not come back here.
    Check(g_boxesR == 1 && SaysR(g_modal.text, kWhy) && SaysR(g_modal.title, "Load Saved Mission") && g_screenAtBoxR == 0,
          "... with the reason in the game's box before it");
    emperor::save_window::OnLoop();
    Check(g_boxesR == 1, "... once");
    LoadR(kGoodFile, 0x536d3c);
    GoesOnToTheCity();
    emperor::save_window::OnLoop();
    Check(At<unsigned char>(aScreenR) == 1 && g_boxesR == 1, "the command line's save read: the city, nothing told");
    auto free = [&] {
        const HANDLE h = CreateFileA(kGoodFile, GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        return h != INVALID_HANDLE_VALUE && CloseHandle(h);
    };
    const bool shares = emperor::game_load::SharesSaves();
    emperor::game_load::SetSharesForTest(true);
    const bool begun = emperor::save_svx::BeginLoad(kGoodFile) != nullptr && !free();
    emperor::save_window::OnLoop();
    emperor::game_load::SetSharesForTest(shares);
    Check(begun && free(), "a load that ended in an error: its file let go in the next pass");
    SaveEmptied(kGoodFile);
    SaveRefusedBoxFaults(kRefusedFile, false);
    DeleteFileA(kRefusedFile);
    DeleteFileA(kGoodFile);
}

// A mission left at its briefing whose city, of an earlier mission, is not there or not read: the game clears the city,
// gets no file and goes to the campaign menu (0x42e6a0's answer 0 at 0x42f2fc).
int __fastcall FakeOpenNoneR(void *, void *, const char *, DWORD, void *)
{
    return 0;
}

const char *g_linkedPathR = nullptr;

int __cdecl FakeMissionBeginR()
{
    DWORD file[4] = {};
    return emperor::save_svx::OpenLinkedForTest(file, nullptr, g_linkedPathR, 0, nullptr);
}

void BriefingR(const char *path)
{
    AtScreenR(0x35);
    g_linkedPathR = path;
    core::output::g_captionNotices = g_boxesR = 0;
    if (!emperor::save_svx::MissionBeginForTest(0x42f2fc)) {
        At<unsigned char>(aScreenR) = 0x30;
    }
}

void PassesR(int frames)
{
    for (int i = 0; i < frames; ++i) {
        emperor::save_window::OnLoop();
        emperor::save_window::OnLoop(); // more passes than frames
        At<int>(0x10de418) = At<int>(0x10de418) + 1;
    }
}

// The game presents its loading pictures before it has read the art and the fonts: nothing of ours is drawn or measured
// then (a language's check waits for such a frame from the start of the game on).
void FramesBeforeTheArt()
{
    const auto can = emperor::options_window::PauseGame().canDraw;
    constexpr DWORD kGroups = 0x1c42130 + 0x1000 + 4, kPack = 0xcc44; // the image manager's tables of groups
    int there = 0;
    At<void *>(0x1156df8) = &there;
    At<void *>(kGroups + 1 * kPack) = nullptr;
    At<void *>(kGroups + 0xf * kPack) = nullptr;
    Check(!can(0x401000), "neither the art nor the fonts read: nothing drawn");
    At<void *>(kGroups + 1 * kPack) = &there;
    Check(!can(0x401000), "... only the art read: nothing drawn");
    At<void *>(kGroups + 0xf * kPack) = &there;
    Check(can(0x401000), "... both read: drawn");
    At<void *>(kGroups + 1 * kPack) = nullptr;
    Check(!can(0x401000), "... only the fonts read: nothing drawn");
    At<void *>(kGroups + 1 * kPack) = &there;
    Check(!can(0x47693f), "a frame for WM_PAINT: nothing drawn");
    At<void *>(0x1156df8) = nullptr;
    Check(!can(0x401000), "no picture to draw in: nothing drawn");
}

void MissionNoCity()
{
    namespace text = emperor::options_text;
    const char *const kDamaged = "test_restore_city.svc", *const kDat = "test_restore_city.dat";
    int &notices = core::output::g_captionNotices;
    emperor::save_svx::SetForTest(true, true, true);
    g_drawsR = true;
    emperor::game_menu::SetLinesForTest(true);
    Thunk(0x5282a0, reinterpret_cast<void *>(&FakeTextCenteredR));
    Thunk(0x42e6a0, reinterpret_cast<void *>(&FakeMissionBeginR));
    Thunk(0x447c90, reinterpret_cast<void *>(&FakeOpenNoneR));
    Thunk(0x5bfe60, reinterpret_cast<void *>(&FakeOkBoxR));
    Thunk(0x527a80, reinterpret_cast<void *>(&FakeMenuTextWidth));
    Thunk(0x408170, reinterpret_cast<void *>(&FakeImageGetId));
    Thunk(0x5278b0, reinterpret_cast<void *>(&FakeTextR));
    emperor::options_original::AttachForTest();
    emperor::save_window::SetBoxForTest(true);
    DeleteFileA(kDamaged);
    DeleteFileA(kDat);

    BriefingR(kDat);
    PassesR(3);
    Check(g_boxesR == 0 && At<unsigned char>(aScreenR) == 0x30, "a mission without its city: the menu is drawn first");
    PassesR(1);
    Check(g_boxesR == 1 && g_screenAtBoxR == 0x30 && SaysR(g_modal.title, text::kMissionCant.english) &&
              SaysR(g_modal.text, text::kMissionMissingCity.english) && g_modal.buttons == 0 && notices == 0,
          "... then the game's box says that the mission does not start, and why");
    PassesR(5);
    Check(g_boxesR == 1, "... once");

    if (FILE *f = std::fopen(kDamaged, "wb")) {
        std::fwrite("\0\0\0\0", 1, 4, f);
        std::fwrite(emperor::save_preview::kSvxMark, 1, 8, f);
        std::fclose(f);
    }
    // The reason is held for the box only when the start of a mission is hooked.
    emperor::save_svx::Originals o;
    o.missionBegin = &FakeMissionBeginR;
    emperor::save_svx::SetOriginalsForTest(o);
    BriefingR(kDat);
    PassesR(4);
    Check(g_boxesR == 1 && SaysR(g_modal.title, text::kMissionCant.english) &&
              SaysR(g_modal.text, text::kMissionDamagedCity.english) && notices == 0,
          "a mission whose city is damaged: the reason in the box, no notice");
    // The language changed after the file was refused: which sentence it is does not depend on it.
    if (!accents::On()) {
        BriefingR(kDat);
        core::lang::g_lookup.store([](const core::lang::Str &s) -> const char * {
            return std::strcmp(s.key, text::kMissionDamagedCity.key) == 0 ? "Beschadigd."
                   : std::strcmp(s.key, core::ui::notice::kSaveDamaged.key) == 0 ? "Het bestand is beschadigd."
                                                                          : s.english;
        });
        PassesR(4);
        core::lang::g_lookup.store(nullptr);
        Check(g_boxesR == 1 && SaysR(g_modal.text, "Beschadigd."),
              "... the language changed meanwhile: the same sentence, in the new one");
    }
    BriefingR(kDat);
    PassesR(1);
    At<unsigned char>(aScreenR) = 0x01;
    PassesR(5);
    Check(g_boxesR == 0 && notices == 1, "... the menu left before the box: a notice in the city");
    emperor::save_window::SetBoxForTest(false);
    BriefingR(kDat);
    PassesR(5);
    Check(g_boxesR == 0 && notices == 1, "... the box not the known one: a notice");
    DeleteFileA(kDamaged);
    BriefingR(kDat);
    PassesR(5);
    Check(g_boxesR == 0 && notices == 0, "... and for a missing one nothing, as the game");
    emperor::save_window::SetBoxForTest(true);
    Thunk(0x5bfe60, reinterpret_cast<void *>(&FaultingOkBoxR));
    BriefingR(kDat);
    PassesR(4);
    Check(At<unsigned char>(aScreenR) == 0x30 && At<char>(aRedrawR) == 1, "an error in the box: still at the menu");
    emperor::save_svx::ForgetForTest();
}

// A mission won at the score screen (0x42), its city not written.
int __cdecl NoSaveR(const char *) { return 1; }
int __fastcall FakeIsMultiR(void *, void *) { return 1; }
void WinR()
{
    AtScreenR(0x42);
    core::output::g_captionNotices = g_boxesR = 0;
    emperor::save_svx::Save("test_restore_city.dat", 0x55e95e, &NoSaveR);
}

void CityNotKept()
{
    namespace text = emperor::options_text;
    int &notices = core::output::g_captionNotices;
    emperor::save_svx::SetForTest(true, true, false); // no save is written in this run
    g_drawsR = true;
    emperor::game_menu::SetLinesForTest(true);
    Thunk(0x5282a0, reinterpret_cast<void *>(&FakeTextCenteredR));
    Thunk(0x5bfe60, reinterpret_cast<void *>(&FakeOkBoxR));
    Thunk(0x527a80, reinterpret_cast<void *>(&FakeMenuTextWidth));
    Thunk(0x408170, reinterpret_cast<void *>(&FakeImageGetId));
    Thunk(0x5278b0, reinterpret_cast<void *>(&FakeTextR));
    emperor::options_original::AttachForTest();
    emperor::save_window::SetBoxForTest(true);

    WinR();
    PassesR(5);
    Check(g_boxesR == 0 && notices == 0, "a city not kept: nothing over the score screen, which goes away");
    At<unsigned char>(aScreenR) = 0x35;
    PassesR(3);
    Check(g_boxesR == 0, "... the next mission's briefing is drawn first");
    PassesR(1);
    Check(g_boxesR == 1 && g_screenAtBoxR == 0x35 && SaysR(g_modal.title, text::kCityNotKeptTitle.english) &&
              SaysR(g_modal.text, text::kCityNotKeptRestart.english) && g_modal.buttons == 0 && notices == 0,
          "... then the game's box says so, and to start the game again: nothing is saved in this run");
    PassesR(5);
    Check(g_boxesR == 1, "... once");
    // The game's own way, taken here because ours needs a whole game; it does not save either (NoSaveR).
    emperor::save_svx::SetForTest(true, false, true);
    Thunk(0x408ac0, reinterpret_cast<void *>(&FakeSessionS));
    Thunk(0x4fae50, reinterpret_cast<void *>(&FakeIsMultiR));
    WinR();
    At<unsigned char>(aScreenR) = 0x30;
    PassesR(4);
    Check(g_boxesR == 1 && g_screenAtBoxR == 0x30 && SaysR(g_modal.text, text::kCityNotKept.english),
          "a city not kept: at the campaign menu too; only this save failed: no word of starting again");
    WinR();
    At<unsigned char>(aScreenR) = 0x35;
    PassesR(1);
    At<unsigned char>(aScreenR) = 0x01;
    PassesR(5);
    Check(g_boxesR == 0 && notices == 1, "a city not kept: a city before the box: a notice there");
    emperor::save_window::SetBoxForTest(false);
    WinR();
    PassesR(5);
    Check(g_boxesR == 0 && notices == 1, "a city not kept: the box not the known one: a notice");
    emperor::save_window::SetBoxForTest(true);
    Thunk(0x5bfe60, reinterpret_cast<void *>(&FaultingOkBoxR));
    WinR();
    At<unsigned char>(aScreenR) = 0x35;
    PassesR(4);
    Check(At<unsigned char>(aScreenR) == 0x35 && At<char>(aRedrawR) == 1 && notices == 1,
          "a city not kept: an error in the box: still at the briefing, and a notice");
    emperor::save_svx::SetForTest(true, true, true);
}

// The mode follows the briefing's picture up to half a second late: the box opens over the picture in its own mode.
void CityNotKeptMode()
{
    emperor::save_svx::SetForTest(true, true, false);
    g_drawsR = true;
    emperor::game_menu::SetLinesForTest(true);
    Thunk(0x5282a0, reinterpret_cast<void *>(&FakeTextCenteredR));
    Thunk(0x5bfe60, reinterpret_cast<void *>(&FakeOkBoxR));
    Thunk(0x527a80, reinterpret_cast<void *>(&FakeMenuTextWidth));
    Thunk(0x408170, reinterpret_cast<void *>(&FakeImageGetId));
    Thunk(0x5278b0, reinterpret_cast<void *>(&FakeTextR));
    emperor::options_original::AttachForTest();
    emperor::save_window::SetBoxForTest(true);
    core_config c = Config1920();
    emperor::resolution::InstalledForTest(&c);
    At<int>(aScreenW) = 1024;
    At<int>(aScreenH) = 768;
    auto city = [] {
        Sleep(520);
        At<unsigned char>(aScreenR) = 0x01;
        emperor::resolution::OnLoop(); // the city's resolution, just now
        WinR();
        At<unsigned char>(aScreenR) = 0x35;
        core::display::resolution::EnterFrontEnd(21);
    };
    auto passes = [](int n) {
        for (int i = 0; i < n; ++i) {
            PassesR(1);
            emperor::resolution::OnLoop();
        }
    };
    city();
    Check(At<int>(aScreenW) == 1920, "a city not kept, the mode: won at 1920x1080");
    passes(10);
    Check(g_boxesR == 0 && At<int>(aScreenW) == 1920, "... the briefing not in its own mode yet: no box over it");
    Sleep(520);
    passes(1);
    Check(g_boxesR == 0 && At<int>(aScreenW) == 1024, "... the mode follows");
    passes(3);
    Check(g_boxesR == 0, "... the picture is drawn in it first");
    passes(2);
    Check(g_boxesR == 1 && g_screenAtBoxR == 0x35, "... then the box");
    city();
    PassesR(10); // the game refuses the change: the mode stays
    Check(g_boxesR == 0 && core::display::resolution::SwitchDue(), "... a mode that does not follow: waited for");
    Sleep(2050);
    PassesR(4);
    Check(g_boxesR == 1, "... not without end: the box all the same");
    emperor::save_svx::SetForTest(true, true, true);
}

// Ours are not read in this run (a fault, a hook missing): still listed, and a load says to start the game again.
void SaveWindowReaderOff()
{
    emperor::save_svx::SetForTest(true, true, true);
    emperor::save_svx::ReadingOffForTest();
    const core::options::save_host::SaveGame &g = emperor::save_window::GameForTest();
    Check(!emperor::save_svx::Reading() && g.otherExtension && std::string(g.otherExtension) == ".svx" && g.classify &&
              g.chosen && g.refused,
          "save window: our reader off when the window is made: .svx listed all the same");
}

void SaveWindowSavOnly()
{
    const core::options::save_host::SaveGame &g = emperor::save_window::GameForTest();
    Check(!g.otherExtension && !g.classify && !g.chosen && !g.exporting && !g.refused,
          "save window: without our own save format: only .sav, no export");
}

void SaveWindowOurs()
{
    emperor::save_svx::SetForTest(true, true, true);
    const core::options::save_host::SaveGame &g = emperor::save_window::GameForTest();
    Check(g.otherExtension && std::string(g.otherExtension) == ".svx" && g.classify && g.chosen && g.refused,
          "save window: with our own save format: .svx listed too, and the window opens again after a refusal");
    Check(!g.exporting, "save window: ... but no export where the game's question is not the known one");
}

void SaveWindowExport()
{
    emperor::save_svx::SetForTest(true, true, true);
    Plant(0x5bfe60, {0x83, 0xec, 0x20, 0x53, 0x33, 0xc0, 0xa0, 0x45});
    const core::options::save_host::SaveGame &g = emperor::save_window::GameForTest();
    Check(g.exporting && g.exporting->check && g.exporting->bytes && g.exporting->askReplace,
          "save window: with our own save format and the game's question: the export");
}

// --- The language folder (games/emperor/language, core/lang/hooks). The fakes take what the game's functions take
// (checked by disassembly): lang_load __cdecl(text, messages); keyed_text_load __thiscall(this, file, names), ret 8
// (a __fastcall with edx unused pops the same 8 bytes), returning this.
const char *g_langText = nullptr, *g_langMessages = nullptr, *g_keyedFile = nullptr;
void *g_keyedSelf = nullptr;

int __cdecl FakeLangLoad(const char *text, const char *messages)
{
    g_langText = text;
    g_langMessages = messages;
    return 1;
}

void *__fastcall FakeKeyedLoad(void *self, void *, const char *file, const void *)
{
    g_keyedSelf = self;
    g_keyedFile = file;
    DWORD *object = static_cast<DWORD *>(self); // something was loaded, for no names
    object[1] = object[2] = 1;
    object[3] = 0;
    return self;
}

void PutFile(const std::string &path, const std::string &data)
{
    if (std::FILE *f = std::fopen(path.c_str(), "wb")) {
        std::fwrite(data.data(), 1, data.size(), f);
        std::fclose(f);
    }
}

// The messages layout (24 bytes, 1000 entries of 80, the strings from 0x13898) with one message's title.
std::string LangMessagesFile(const char *title)
{
    std::string s(0x13898, '\0');
    std::memcpy(&s[0], "Emperor MM file.", 16);
    const DWORD count = 1000, used = 980, offset = 1;
    std::memcpy(&s[16], &count, 4);
    std::memcpy(&s[20], &used, 4);
    std::memcpy(&s[0x18 + 0x44], &offset, 4);
    return s + '\0' + title + '\0';
}

void LanguageFolder()
{
    Thunk(0x52a930, reinterpret_cast<const void *>(&FakeLangLoad));
    Thunk(0x526430, reinterpret_cast<const void *>(&FakeKeyedLoad));
    const std::string base = "test_restore_lang_tmp\\", de = base + "languages\\de\\";
    for (const std::string &d : {base, base + "Model", base + "languages", de, de + "Model"}) {
        CreateDirectoryA(d.c_str(), nullptr);
    }
    PutFile(base + "EmperorMM.eng", LangMessagesFile("Fire"));
    PutFile(base + "Model\\EmperorEventmsg.txt", "PHRASE_fire \"A fire!\"\r\nPHRASE_flood \"A flood\"\r\n");
    PutFile(de + "pack.ini", "[pack]\nformat = 1\nname = Deutsch\n");
    PutFile(de + "EmperorMM.eng", LangMessagesFile("Feuer \xe4"));
    PutFile(de + "Model\\EmperorEventmsg.txt", "PHRASE_fire \"Feuer!\"\r\n"); // PHRASE_flood missing
    core::lang::Setup(emperor::language::Files(), base, core::lang::kAuto, "de-DE", nullptr);
    Check(core::lang::Current() == "de", "language: the test folder chosen");

    int n = 0;
    const emperor::Detour *d = emperor::language::Detours(&n);
    auto langLoad = reinterpret_cast<int(__cdecl *)(const char *, const char *)>(d[0].detour);
    auto keyedLoad = reinterpret_cast<void *(__fastcall *)(void *, void *, const char *, const void *)>(d[1].detour);
    Check(n == 2 && d[0].site->address == 0x52a930 && d[1].site->address == 0x526430, "language: the two sites");
    Check(langLoad("EmperorText.eng", "EmperorMM.eng") == 1 && std::strcmp(g_langText, "EmperorText.eng") == 0 &&
              std::string(g_langMessages) == de + "EmperorMM.eng",
          "language: lang_load: text not in the folder: the game's; the language's messages");
    const char notAName[] = "\xc0\x07";
    Check(langLoad("EmperorText.eng", notAName) == 1 && g_langMessages == notAName,
          "language: a reload's second argument that is not a file name: as it is");
    DWORD object[5] = {};
    Check(keyedLoad(&object, nullptr, "Model\\EmperorEventmsg.txt", nullptr) == &object && g_keyedSelf == &object &&
              std::string(g_keyedFile) == de + "Model\\EmperorEventmsg.txt",
          "language: event messages without one of the English ones: the language's");
    Check(LogContains("1 sentences are not in it (the first: phrase_flood); the English ones are used"),
          "language: ... logged");

    for (const std::string &f : {de + "pack.ini", de + "EmperorMM.eng", de + "Model\\EmperorEventmsg.txt",
                                 base + "EmperorMM.eng", base + "Model\\EmperorEventmsg.txt"}) {
        DeleteFileA(f.c_str());
    }
    for (const std::string &dir : {de + "Model", de, base + "languages", base + "Model", base}) {
        RemoveDirectoryA(dir.c_str());
    }
}

// --- The language changed while the game runs (core/lang/change, games/emperor/language_change).
int g_widthsMade = 0, g_buildWidthMade = 0, g_boxesClosed = 0;
void __cdecl FakeMenuWidths()
{
    ++g_widthsMade;
}
std::string g_buildWidthIn; // the language the build submenus' width was measured in
void __cdecl FakeBuildWidth()
{
    ++g_buildWidthMade;
    g_buildWidthIn = core::lang::Current();
}
void __cdecl FakeBoxesReset()
{
    ++g_boxesClosed;
}

// One pass of a dialog's own loop (dialog_frame): which language it was drawn in, and for which dialog.
std::string g_frameIn = "?";
void *g_frameOf = nullptr;
int g_frames = 0;
void __fastcall FakeDialogFrame(void *dialog, void *)
{
    ++g_frames;
    g_frameOf = dialog;
    g_frameIn = core::lang::Current();
}

void LanguageRow()
{
    core_config_load(nullptr);
    language_change::RunRow(emperor::language_change::TheGame(), &Check);
    language_change::End();
}

// The third of the empire's, the only one in use marked as the player's; the last slot is not in use and all zeros, as in
// an empire of 21 cities.
void SetPlayersCity(int number, const char *own)
{
    for (DWORD i = 0; i < 22; ++i) {
        At<unsigned char>(0xc07b80 + i * 0x3c00 + 4) = i == 21 ? 0 : 1;
        At<unsigned char>(0xc07b80 + i * 0x3c00 + 6) = i == 3 || i == 21 ? 0 : 2;
    }
    unsigned char *city = reinterpret_cast<unsigned char *>(0xc07b80 + 3 * 0x3c00 + emperor::g_imageShift);
    city[7] = own ? 0xfe : static_cast<unsigned char>(number);
    if (own) {
        std::memcpy(city + 8, own, std::strlen(own) + 1);
    }
}
const char *__fastcall CityNameOf(const unsigned char *city, void *)
{
    return city[7] == 0xfe ? reinterpret_cast<const char *>(city + 8) : language_change::GameText(21, city[7]);
}

// The save window's name of the player's city: slots not in use do not count, wherever they are; no name when none or
// more than one city in use is marked.
void SaveWindowCityName()
{
    const auto name = emperor::save_window::GameForTest().cityName;
    auto used = [](DWORD i) -> volatile unsigned char & { return At<unsigned char>(0xc07b80 + i * 0x3c00 + 4); };
    auto kind = [](DWORD i) -> volatile unsigned char & { return At<unsigned char>(0xc07b80 + i * 0x3c00 + 6); };
    SetPlayersCity(0, "Feng");
    Check(name() == "Feng", "city name: a slot not in use, all zeros, is not a second city of the player's");
    for (DWORD i = 0; i < 22; ++i) {
        if (i != 3) {
            used(i) = 0;
            kind(i) = 0;
        }
    }
    Check(name() == "Feng", "city name: every other slot not in use");
    SetPlayersCity(0, "Feng");
    kind(12) = 0;
    Check(name().empty(), "city name: two cities in use marked: no name");
    kind(12) = 2;
    kind(3) = 2;
    Check(name().empty(), "city name: only the slot not in use marked: no name");
    SetPlayersCity(0, "Feng");
    At<int>(aPlayerIndex) = 12;
    Check(name() == "Feng", "city name: the marked city's, whatever the player's city index says");
    At<int>(aPlayerIndex) = 0;
}

void LanguageChange()
{
    Thunk(0x52a930, reinterpret_cast<const void *>(&language_change::LangLoad));
    Thunk(0x526430, reinterpret_cast<const void *>(&language_change::KeyedLoad));
    int n = 0;
    const emperor::Detour *detours = emperor::language::Detours(&n);
    language_change::Detours d;
    d.langLoad = reinterpret_cast<decltype(d.langLoad)>(detours[0].detour);
    d.keyedLoad = reinterpret_cast<decltype(d.keyedLoad)>(detours[1].detour);
    const core::lang::change::Game &game = emperor::language_change::TheGame();
    language_change::Run(game, d, &Check, &LogContains, emperor::language::FontGame());
    // The game's own fonts (from group 0x12) have a soft shadow in their images, those it has from Zeus a plain edge.
    const core::lang::font_text::Game &fonts = emperor::language::FontGame();
    bool soft = fonts.count == 0x1e;
    for (int i = 0; i < fonts.count; ++i) {
        soft = soft && (fonts.fonts[i].main == core::lang::font_text::Main::Soft) == (i >= 0x12);
    }
    Check(soft, "language: which of the game's fonts have a soft shadow");
    bool right = true; // of the two large ones from Zeus the first only
    for (int i = 2; i < 0x12; ++i) {
        const bool dark = i == 2 || i == 6 || i == 7 || i == 9 || i == 0xb;
        right = right && fonts.fonts[i].main ==
                             (dark ? core::lang::font_text::Main::Darker : core::lang::font_text::Main::Lighter);
    }
    Check(right, "language: which of the game's fonts are dark letters");

    // The game layer's own part: not while a question or a message is open; then the menus' widths, the boxes and the
    // whole screen again.
    Thunk(0x535bc0, reinterpret_cast<const void *>(&FakeMenuWidths));
    Thunk(0x535bf0, reinterpret_cast<const void *>(&FakeBuildWidth));
    Thunk(0x548000, reinterpret_cast<const void *>(&FakeBoxesReset));
    language_change::Start(d, "english");
    core::lang::change::AttachForTest(game, "test_language_change\\");
    emperor::text_layout::g_applied = 0;
    language_change::Choose("nl");
    for (int screen : {0x54, 0x05}) {
        At<unsigned char>(0x10de045) = static_cast<unsigned char>(screen);
        language_change::Loop();
        Check(language_change::NotIn("en").empty() && g_widthsMade == 0 && g_buildWidthMade == 0,
              screen == 0x54 ? "change: a question of the game is open: not yet" : "change: a message is open: not yet");
    }
    At<unsigned char>(0x10de045) = 1;
    At<char>(0x10de036) = 0;
    language_change::Loop();
    Check(language_change::NotIn("nl").empty(), "change: closed: changed");
    Check(g_widthsMade == 1 && g_boxesClosed == 1 && At<char>(0x10de036) == 1,
          "change: ... the menus' widths, the notice boxes, the whole screen");
    Check(emperor::text_layout::g_applied == 1, "change: ... where the windows' texts are");
    Check(g_buildWidthMade == 1 && g_buildWidthIn == "nl", "change: ... the build submenus' width, in the new language");

    // The main menu runs in a loop of its own, and the game's loop does not turn until one of its buttons is clicked: only
    // the dialog's passes from here on. Another dialog's loop does not change the language.
    int count = 0;
    using Frame_fn = void(__fastcall *)(void *, void *);
    const emperor::Detour *mine = emperor::language_change::Detours(&count);
    const Frame_fn frame = DetourOf<Frame_fn>(mine, count, "dialog_frame");
    Thunk(0x4fa4b0, reinterpret_cast<const void *>(&FakeDialogFrame));
    DWORD menu[16] = {0x7b2aa0 + emperor::g_imageShift}, other[16] = {0x7b41e4 + emperor::g_imageShift};
    language_change::Choose("english");
    At<unsigned char>(0x10de045) = 0;
    frame(other, nullptr);
    Check(language_change::NotIn("nl").empty() && g_frames == 1 && g_frameOf == other,
          "change: another dialog's loop: not yet, and its pass is run");
    At<unsigned char>(0x10de045) = 0x54;
    frame(menu, nullptr);
    Check(language_change::NotIn("nl").empty() && g_frames == 2, "change: a question over the main menu: not yet");
    At<unsigned char>(0x10de045) = 0;
    At<char>(0x10de036) = 0;
    frame(menu, nullptr);
    Check(language_change::NotIn("en").empty() && At<char>(0x10de036) == 1,
          "change: the main menu, with no pass of the game's loop: changed, the screen drawn again");
    Check(g_frames == 3 && g_frameOf == menu && g_frameIn.empty(), "change: ... before the menu's pass is run");
    language_change::Choose("nl");
    frame(menu, nullptr);
    language_change::RunWindow(&Check, &core::display::g_modalInput, [] {
        static DWORD own[16] = {0x7b2aa0 + emperor::g_imageShift};
        int n = 0;
        DetourOf<Frame_fn>(emperor::language_change::Detours(&n), 1, "dialog_frame")(own, nullptr);
    });
    Thunk(0x4451c0, reinterpret_cast<const void *>(&CityNameOf));
    language_change::RunNames(game, d,
                              {emperor::save_window::GameForTest().cityName, &SetPlayersCity,
                               {{0x58f546, {0xe8, 0x35, 0x87, 0xf9, 0xff, 0x8b, 0x3d, 0xc8}, 341, 17, "My Name"},
                                {0x5822e9, {0xe8, 0x92, 0x59, 0xfa, 0xff, 0x8b, 0x3d, 0xc8}, 342, 1, "Olga"},
                                {0x40796d, {0xe8, 0x0e, 0x03, 0x12, 0x00, 0x8b, 0x3d, 0xc8}, 197, 1, "Olaf"}},
                               0x527c80, 0x10c73c8, &emperor::language_change::Attach},
                              &Check);
    language_change::End();
}

// --- The edition check of the accented letters (core/lang/glyphs CheckEdition with this game's English edition): the
// letters are only made for the English table and fonts. Another table (as the French edition's, its lower case
// pairs exchanged) or other font files (as the Polish edition's, or a file that cannot be read): nothing installed.
void LettersEdition()
{
    using core::lang::glyphs::CheckEdition;
    using core::lang::glyphs::Edition;
    const core::lang::glyphs::English &e = emperor::language::GlyphEnglish();
    Check(e.fileCount == 2 && e.table != nullptr, "letters edition: two font files and the table");
    unsigned char table[224];
    std::memcpy(table, e.table, sizeof(table));
    const char *right[2] = {e.files[0].sha256, e.files[1].sha256};
    Check(CheckEdition(e, table, right) == Edition::English, "letters edition: the English table and fonts");
    // Another table: the lower case a/a pair exchanged (as the French edition does for five pairs).
    std::swap(table[0xe0 - 0x20], table[0xe2 - 0x20]);
    Check(table[0xe0 - 0x20] != table[0xe2 - 0x20], "letters edition: the a pair has two images");
    Check(CheckEdition(e, table, right) == Edition::OtherTable, "letters edition: another table");
    std::memcpy(table, e.table, sizeof(table));
    table[223] = static_cast<unsigned char>(table[223] + 1);
    Check(CheckEdition(e, table, right) == Edition::OtherTable, "letters edition: the last entry differs");
    std::memcpy(table, e.table, sizeof(table));
    // Other fonts: the second file's SHA-256 differs; the first cannot be read; the table is checked first.
    const char other[] = "0000000000000000000000000000000000000000000000000000000000000000";
    const char *otherFonts[2] = {e.files[0].sha256, other};
    Check(CheckEdition(e, table, otherFonts) == Edition::OtherFonts, "letters edition: other font files");
    // The English exe (its own table, which the Polish fonts were made for) with another edition's fonts copied in:
    // the exe is the known one, only the fonts tell; nothing installed.
    const char *copiedFonts[2] = {other, other};
    Check(CheckEdition(e, e.table, copiedFonts) == Edition::OtherFonts,
          "letters edition: the English table with another edition's fonts copied in");
    const char *missing[2] = {nullptr, e.files[1].sha256};
    Check(CheckEdition(e, table, missing) == Edition::OtherFonts, "letters edition: a font file not read");
    table[0] = 1;
    Check(CheckEdition(e, table, otherFonts) == Edition::OtherTable, "letters edition: the table before the fonts");
}

// --- The accented letters (games/emperor/language AttachGlyphs, core/lang/glyphs). The fakes are __cdecl as the
// game's four functions (checked by disassembly) and report the table's value for their character at the time of
// the call; image_get_id is __thiscall (the image manager, the id; ret 4).
constexpr DWORD aCharMap = 0x8549cc;
int g_glyphSeen = -1, g_glyphY = -1;

int __attribute__((thiscall)) FakeGlyphImageId(void *, int id)
{
    return id + 0x100;
}

// image_get (__thiscall, ret 4): image n's entry, the height a 16-bit value at +0x16; every image 12 high but one.
unsigned char g_glyphEntry[2][0x20];
int g_glyphTall = -1;

const unsigned char *__attribute__((thiscall)) FakeGlyphImageGet(void *, int image)
{
    unsigned char *e = g_glyphEntry[image == g_glyphTall ? 1 : 0];
    return e;
}

int __cdecl FakeGlyphDraw(int, int c, int, int y)
{
    g_glyphSeen = At<unsigned char>(aCharMap + static_cast<DWORD>(c & 0xff));
    g_glyphY = y;
    return 9;
}

int __cdecl FakeGlyphRichDraw(int, int c, int, int y, int)
{
    g_glyphSeen = At<unsigned char>(aCharMap + static_cast<DWORD>(c & 0xff));
    g_glyphY = y;
    return 8;
}

int __cdecl FakeGlyphTextWidth(const char *t, int font)
{
    RecordDraw("width", t, 0, 0, 0, font);
    g_glyphSeen = At<unsigned char>(aCharMap - 0x20 + static_cast<unsigned char>(t[0]));
    return 7;
}

int __cdecl FakeGlyphCharWidth(int c, int)
{
    g_glyphSeen = At<unsigned char>(aCharMap - 0x20 + static_cast<DWORD>(c & 0xff));
    return 6;
}

void AccentedLetters()
{
    Thunk(0x408170, reinterpret_cast<const void *>(&FakeGlyphImageId));
    Thunk(0x408100, reinterpret_cast<const void *>(&FakeGlyphImageGet)); // every image the same height until below
    Thunk(0x5287c0, reinterpret_cast<const void *>(&FakeGlyphDraw));
    Thunk(0x50e8b0, reinterpret_cast<const void *>(&FakeGlyphRichDraw));
    Thunk(0x527a80, reinterpret_cast<const void *>(&FakeGlyphTextWidth));
    Thunk(0x527b90, reinterpret_cast<const void *>(&FakeGlyphCharWidth));
    // The game's values for the letters concerned (font_char_map, Emperor.exe).
    const struct {
        unsigned char c, v;
    } kTable[] = {{0xe0, 83}, {0xe2, 84}, {0xc8, 116}, {0xca, 115}, {0xd2, 122}, {0xd4, 121}, {0x85, 83}};
    for (const auto &e : kTable) {
        At<unsigned char>(aCharMap + e.c - 0x20) = e.v;
    }
    int n = 0;
    const emperor::Detour *d = emperor::language::GlyphDetours(&n);
    auto draw = reinterpret_cast<int(__cdecl *)(int, int, int, int)>(d[0].detour);
    auto rich = reinterpret_cast<int(__cdecl *)(int, int, int, int, int)>(d[1].detour);
    auto width = reinterpret_cast<int(__cdecl *)(const char *, int)>(d[2].detour);
    auto charWidth = reinterpret_cast<int(__cdecl *)(int, int)>(d[3].detour);
    auto font = [](int group) { return 0x1e00 + group + 0x100; };
    Check(n == 4 && d[0].site->address == 0x5287c0 && d[1].site->address == 0x50e8b0 &&
              d[2].site->address == 0x527a80 && d[3].site->address == 0x527b90,
          "letters: the four sites");
    Check(draw(font(2), 0xe0 - 0x20, 0, 0) == 9 && g_glyphSeen == 83, "letters: group 2 (as the table): à 83");
    Check(draw(font(1), 0xe0 - 0x20, 0, 0) == 9 && g_glyphSeen == 84, "letters: group 1 (lower case the other way): à 84");
    Check(At<unsigned char>(aCharMap + 0xe0 - 0x20) == 83, "letters: ... the game's table back after the call");
    Check(rich(font(1), 0xc8 - 0x20, 0, 0, 0) == 8 && g_glyphSeen == 115, "letters: rich text, group 1 (capital E): È 115");
    Check(width("\xd4", font(0x13)) == 7 && g_glyphSeen == 122, "letters: width, group 0x13 (capital O): Ô 122");
    Check(charWidth(0xca, font(0x10)) == 6 && g_glyphSeen == 115, "letters: char width, group 0x10 (none): Ê 115");
    Check(charWidth(0xd4, font(0x16)) == 6 && g_glyphSeen == 122 && charWidth(0xca, font(0x16)) == 6 &&
              g_glyphSeen == 115,
          "letters: group 0x16 (read pixel by pixel): Ô 122, Ê as the table 115");
    Check(charWidth(0x85, font(1)) == 6 && g_glyphSeen == 83, "letters: punctuation (…) as the game has it");
    Check(draw(5, 0xe0 - 0x20, 0, 0) == 9 && g_glyphSeen == 83, "letters: not one of the fonts: as the table");
    // The four O and the three E of the capitals: Ó Ô Ò Ö are the table's 120 .. 123; É's 106 is a plain E in one font.
    At<unsigned char>(aCharMap + 0xd3 - 0x20) = 120;
    At<unsigned char>(aCharMap + 0xd6 - 0x20) = 123;
    At<unsigned char>(aCharMap + 0xc9 - 0x20) = 106;
    const auto number = [&](int c, int group) { return charWidth(c, font(group)) == 6 ? static_cast<int>(g_glyphSeen) : -1; };
    Check(number(0xd6, 0x13) == 120 && number(0xd3, 0x13) == 121 && number(0xd4, 0x13) == 122 && number(0xd2, 0x13) == 123,
          "letters: Ö Ó Ô Ò where they are the first to the fourth");
    Check(number(0xd6, 2) == 123 && number(0xd3, 2) == 120 && number(0xd4, 2) == 121 && number(0xd2, 2) == 122,
          "letters: ... and where they are as in the table");
    Check(number(0xc9, 0x11) == 115 && number(0xca, 0x11) == 116 && number(0xc9, 2) == 106, "letters: É 115 in the font whose 106 has no accent");
    // The heights: every image 12 high but group 1's à (84 after its switch), 15;
    // text_line_height 11, a's image 1.
    *reinterpret_cast<short *>(g_glyphEntry[0] + 0x16) = 12;
    *reinterpret_cast<short *>(g_glyphEntry[1] + 0x16) = 15;
    g_glyphTall = font(1) + 84 - 1;
    At<unsigned char>(aCharMap + 'a' - 0x20) = 1;
    At<int>(0x10c72c8) = 11;
    Check(draw(font(1), 0xe0 - 0x20, 0, 50) == 9 && g_glyphSeen == 84 && g_glyphY == 51,
          "letters: height: à moved up 3 (its accent), not 4 (15 - line 11): y 50 given as 51");
    Check(rich(font(1), 0xe0 - 0x20, 0, 50, 0) == 8 && g_glyphY == 51,
          "letters: height, rich text (its line 11): y 50 given as 51");
    Check(rich(font(1), 0xe0 - 0x20, 0, 50, 1) == 8 && g_glyphY == 50, "letters: height: measuring only: y as it is");
    Check(draw(font(1), 'a' - 0x20, 0, 50) == 9 && g_glyphY == 50 && draw(font(1), 0xe7 - 0x20, 0, 50) == 9 &&
              g_glyphY == 50,
          "letters: height: a plain letter and c-cedilla as the game has them");
    Check(draw(font(1), 0x85 - 0x20, 0, 50) == 9 && g_glyphY == 51,
          "letters: height: … not lifted (the game: 12 - line 11 = 1): y 50 given as 51");
    At<int>(0x10c72c8) = 20;
    Check(draw(font(1), 0xe0 - 0x20, 0, 50) == 9 && g_glyphY == 47,
          "letters: height: a tall line (no lift by the game): moved up its accent, 3");
}

const Scenario kScenarios[] = {
    {"language_folder", &LanguageFolder},
    {"language_change", &LanguageChange},
    {"language_row", &LanguageRow},
    {"accented_letters", &AccentedLetters},
    {"letters_edition", &LettersEdition},
    {"save_window_city_name", &SaveWindowCityName}, {"save_window_confirm", &SaveWindowConfirm}, {"save_window_ask", &SaveWindowAsk},
    {"save_window_sav_only", &SaveWindowSavOnly}, {"save_window_ours", &SaveWindowOurs},
    {"save_window_export", &SaveWindowExport}, {"save_refused", &SaveRefused},
    {"save_refused_start_box_fault", &SaveRefusedStartBoxFault},
    {"save_window_reader_off", &SaveWindowReaderOff}, {"mission_no_city", &MissionNoCity},
    {"city_not_kept", &CityNotKept}, {"city_not_kept_mode", &CityNotKeptMode}, {"box_lines", &BoxLines}, {"frames_before_the_art", &FramesBeforeTheArt}, {"box_of_the_game", &BoxOfTheGame},
    {"attach_gives_up", &AttachGivesUpGames}, {"attach_gives_up_ours", &AttachGivesUpOurs},
    {"smoke_actions", &SmokeActions}, {"save_at_day", &SaveAtDay}, {"deterministic_run", &DeterministicRun},
    {"deterministic_trace", &DeterministicTrace}, {"long_uptime", &LongUptime},
    {"render_ok", &RenderOk},       {"render_fault", &RenderFault},
    {"convert_fault", &ConvertFault}, {"direction_fault", &DirectionFault},
    {"drag_fault", &DragFault},     {"switch_fault", &SwitchFault},
    {"mode_fault", &ModeFault},     {"layout_fault", &LayoutFault}, {"bmp_screenshot", &BmpScreenshot},
    {"mode_screens", &ModeScreens}, {"mode_screens_help_fault", &ModeScreensHelpFault},
    {"mode_screens_draw_fault", &ModeScreensDrawFault},
    {"city_extent", &CityExtent},       {"message_panel", &MessagePanel},
    {"rc2_city_input", &Rc2CityInput},  {"rc2_city_around", &Rc2CityAround},
    {"info_window", &InfoWindow},                {"info_window_positions", &InfoWindowPositions},
    {"bars_filler", &BarsAndFiller}, {"clamp_fault", &ClampFault},
    {"draw_only", &DrawOnly},       {"fixed_window", &FixedWindow},
    {"fixed_original", &FixedOriginal}, {"sidebar_edges", &SidebarEdges},
    {"unknown_class", &UnknownClass}, {"ui_fixes", &UiFixes},
    {"multiplayer_entry", &MultiplayerEntry}, {"multiplayer_entry_mismatch", &MultiplayerEntryMismatch},
    {"china_map", &ChinaMap}, {"map_right_click", &MapRightClick}, {"map_scale_limit", &MapScaleLimit},
    {"low_sidebar", &LowSidebar},       {"low_sidebar_fault", &LowSidebarFault},
    {"low_sidebar_sites", &LowSidebarSites},
    {"low_sidebar_back", &LowSidebarBack},
    {"low_city_screen", &LowCityScreen},
    {"low_city_screen_fault", &LowCityScreenFault},
    {"falling_behind", &FallingBehind}, {"zoom_conversions", &ZoomConversions},
    {"drag_box_zoomed", &DragBoxZoomed}, {"initial_mode", &InitialModeSet},
    {"key_bindings", &KeyBindings},
    {"notice_boxes", &NoticeBoxes},
    {"difficulty_options", &DifficultyOptions},
    {"key_page", &KeyPage},
    {"options_pages", &OptionsPages}, {"our_boxes", &OurBoxes},
    {"setting_texts", &SettingTexts},
    {"banner_fault", &BannerFault},
    {"side_panel_messages", &SidePanelMessages},
    {"side_info", &SideInfo},
    {"side_extras", &SideExtras}, {"side_panel_frame", &SidePanelFrame},
    {"player_city_kept", &PlayerCityKept}, {"player_city_game_marks", &PlayerCityGameMarks},
    {"player_city_fault", &PlayerCityFault},
    {"people_room_free", &PeopleRoomFree}, {"people_room_original", &PeopleRoomOriginal},
    {"people_room_fault", &PeopleRoomFault}, {"people_room_multiplayer", &PeopleRoomMultiplayer},
    {"house_plots", &HousePlots}, {"house_plots_fault", &HousePlotsFault},
    {"house_plots_note_fault", &HousePlotsNoteFault},
};

} // namespace

int main(int argc, char **argv)
{
    if (argc >= 2) {
        for (const Scenario &s : kScenarios) {
            if (std::strcmp(argv[1], s.name) == 0) {
                DeleteFileA("test_restore.log");
                core_log_open(GetModuleHandleW(nullptr), "test_restore.log");
                core::diag::InstallExceptionLog();
                Setup();
                accents::Begin("test_restore.log");
                s.run();
                if (accents::On()) { // what the scenario checks is English: only the conversions count
                    return accents::Result();
                }
                return g_failures ? 1 : 0;
            }
        }
        std::printf("unknown scenario %s\n", argv[1]);
        return 2;
    }
    char self[MAX_PATH];
    GetModuleFileNameA(nullptr, self, MAX_PATH);
    int failed = 0;
    const auto run = [&self](const char *name) {
        char cmd[MAX_PATH + 64];
        std::snprintf(cmd, sizeof(cmd), "\"%s\" %s", self, name);
        STARTUPINFOA si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        DWORD code = 99;
        if (CreateProcessA(nullptr, cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, 30000);
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
        }
        return code;
    };
    for (const Scenario &s : kScenarios) {
        std::printf("%s\n", s.name);
        std::fflush(stdout);
        const DWORD code = run(s.name);
        if (code != 0) {
            std::printf("  scenario %s FAILED (exit code %lu)\n", s.name, code);
            ++failed;
        }
    }
    failed += accents::RunAgain({"options_pages", "our_boxes", "setting_texts", "save_window_ask", "save_refused",
                                 "save_refused_start_box_fault", "mission_no_city", "city_not_kept", "multiplayer_entry",
                                 "side_extras", "side_info", "difficulty_options", "key_page", "language_row"}, run);
    std::printf("RESULT: %s (%d scenario(s) failed)\n", failed ? "FAIL" : "PASS", failed);
    return failed ? 1 : 0;
}
