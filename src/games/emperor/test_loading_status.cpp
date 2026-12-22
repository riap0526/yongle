// Offline test of games/emperor/fullscreen: when the loading screens' status line is cleared (no DLL, no game). The
// framing (core/display/framed_screens), the resolution switching and the hook engine are fakes here; the real
// framing drops the line when it is told that a picture other than a loading one was shown (PictureShown(nullptr)).
#include "games/emperor/fullscreen.h"

#include "core/config.h"
#include "core/display/framed_screens.h"
#include "core/display/resolution_switch.h"
#include "core/hook/hook.h"
#include "core/settings/settings.h"
#include "games/emperor/scroll.h"
#include "games/emperor/text.h"

#include <cstdio>
#include <cstring>

namespace {

// The test is linked at the game's image base, so this buffer covers the address of the hooked function.
alignas(4096) BYTE g_gameCode[0x200000];
constexpr DWORD kTextGdi = 0x52b460;
constexpr BYTE kTextGdiBytes[8] = {0x83, 0xec, 0x10, 0x53, 0x8b, 0x5c, 0x24, 0x18};
constexpr int kMainMenuPicture = 0x13;

using TextGdi_fn = void(__cdecl *)(const char *);
TextGdi_fn g_textGdi = nullptr; // the detour, called as the loader calls the game's function
int g_gdiLines = 0;             // lines the game itself drew

void __cdecl GameTextGdi(const char *)
{
    ++g_gdiLines;
}

bool g_frontEnd = true;  // resolution switching's answer
bool g_framingOn = true; // the framing's guard
char g_status[256] = "";
int g_cleared = 0;
core_config g_config{};

int g_failed = 0;

void Check(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) {
        ++g_failed;
    }
}

// The start-up loader: each stage draws its line, presents, and draws it again.
void Load()
{
    for (const char *line : {"Arranging the zodiac...", "Loading the crossbows..."}) {
        g_textGdi(line);
        emperor::fullscreen::OnPresent();
        g_textGdi(line);
        emperor::fullscreen::OnPresent();
    }
}

bool LineHeld()
{
    return std::strcmp(g_status, "Loading the crossbows...") == 0;
}

} // namespace

extern "C" int core_hook_install(const char *, void *target, void *detour, void **original)
{
    if (reinterpret_cast<DWORD>(target) != kTextGdi) {
        return 0;
    }
    g_textGdi = reinterpret_cast<TextGdi_fn>(detour);
    *original = reinterpret_cast<void *>(&GameTextGdi);
    return 1;
}

extern "C" const struct core_config *core_config_get(void)
{
    return &g_config;
}

namespace core::display::resolution {
bool FrontEnd() { return g_frontEnd; }
} // namespace core::display::resolution

namespace core::display::framed {
const char *const kMenuChoices[4]{}; // only their addresses are used here
const char *const kMenuLabels[4]{};
bool MenuScreensChanged(int, const char *, bool) { return true; }
void RegisterSettings(void (*)()) {}
void Configure(const FramedGame &) {}
void Install() {}
bool Guarded(void (*fn)(void *), void *arg)
{
    if (g_framingOn) {
        fn(arg);
    }
    return g_framingOn;
}
void PictureShown(const RECT *loading)
{
    if (!loading) {
        g_status[0] = '\0';
        ++g_cleared;
    }
}
void SetLoadingArea(const RECT &) {}
void SetStatus(const char *gameText, const char *) { std::snprintf(g_status, sizeof(g_status), "%s", gameText); }
bool StatusInBlock() { return true; }
void OnLoop() {}
void OnPresent() {}
void OnGameEnd() {}
void KeepCity(const BYTE *, int, int, int, int, int) {}
void Canvas::Paste(const WORD *, int, int, int, int, bool) {}
} // namespace core::display::framed

namespace core::settings {
int Register(const Item &) { return 0; }
void OnChange(int, Apply) {}
void Retire(const char *, const char *, Migrate) {}
void RenameValue(const char *, const char *, const char *, const char *) {}
} // namespace core::settings

namespace emperor::scroll {
void SetCityDrawn(CityDrawn) {}
} // namespace emperor::scroll

namespace emperor::text {
void GameToUtf8(const char *game, char *out, size_t size) { std::snprintf(out, size, "%s", game); }
} // namespace emperor::text

int main()
{
    const DWORD low = reinterpret_cast<DWORD>(g_gameCode);
    if (low > kTextGdi || kTextGdi + sizeof(kTextGdiBytes) > low + sizeof(g_gameCode)) {
        std::printf("FAIL: the test's buffer (0x%lx) does not cover the hooked address\n", low);
        return 1;
    }
    std::memcpy(g_gameCode + (kTextGdi - low), kTextGdiBytes, sizeof(kTextGdiBytes));
    Check(emperor::fullscreen::Attach() && g_textGdi, "the status line's function is hooked");
    if (!g_textGdi) {
        return 1;
    }

    // Straight into a city.
    Load();
    Check(LineHeld() && g_cleared == 0, "while loading: the line stays, also over presents");
    g_frontEnd = false;
    emperor::fullscreen::OnLoop();
    Check(!g_status[0] && g_cleared == 1, "a start straight into the city: the first loop clears the line");
    emperor::fullscreen::OnLoop();
    emperor::fullscreen::OnLoop();
    Check(g_cleared == 1, "later loops on the city: nothing more to clear");

    // Through the main menu.
    g_frontEnd = true;
    g_cleared = 0;
    Load();
    emperor::fullscreen::OnLoop();
    Check(LineHeld() && g_cleared == 0, "a loop before the main menu's picture: the loading picture stays as it is");
    emperor::fullscreen::OnArtLoaded(kMainMenuPicture, 0, 0);
    Check(!g_status[0] && g_cleared == 1, "the main menu's picture clears the line");
    g_frontEnd = false;
    emperor::fullscreen::OnLoop();
    Check(g_cleared == 1, "the city after the menu: not cleared a second time");

    // Resolution switching not installed: FrontEnd() is false from the start.
    g_cleared = 0;
    Load();
    Check(LineHeld() && g_cleared == 0, "without resolution switching: the line still stays while loading");
    emperor::fullscreen::OnLoop();
    Check(!g_status[0] && g_cleared == 1, "without resolution switching: the first loop clears it");

    // The framing switched off by its guard: the game draws its own line, nothing of ours is left to clear.
    g_framingOn = false;
    g_cleared = 0;
    g_gdiLines = 0;
    Load();
    emperor::fullscreen::OnLoop();
    Check(g_gdiLines == 4 && g_cleared == 0, "framing off: the game's own lines, nothing cleared");

    std::printf("test_loading_status: %d failed\n", g_failed);
    return g_failed ? 1 : 0;
}
