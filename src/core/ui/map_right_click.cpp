// The world map closed with a right click (map_right_click.h).
#include "core/ui/map_right_click.h"

#include "core/diag/autorun.h"
#include "core/display/map_screen.h"
#include "core/log.h"

#include <cwchar>
#include <optional>

namespace core::ui::map_right_click {
namespace {

core::diag::Feature g_feature{"right click on the world map (core/ui/map_right_click)"};
std::optional<Game> g_game;
bool g_on = false; // attached, and not an automatic run that did not ask for it
Click g_click;
int g_logs = 0;
constexpr int kLogs = 20;

Place Where(const Game &g)
{
    const int x = *g.mouseX, y = *g.mouseY;
    const int shown = core::display::map_screen::ShownTop(); // 0: the game's own drawing of the map
    if (x < 0 || x >= *g.sidebarX || y < (shown ? shown : g.topBarH) || y >= *g.ddHeight) {
        return Place::Elsewhere;
    }
    return core::display::map_screen::Beside(x, y) ? Place::BesideMap : Place::OnMap;
}

void MapPass(void *p)
{
    core::diag::Restore &r = *static_cast<core::diag::Restore *>(p);
    const Game &g = *g_game;
    Pass pass{true, *g.rightPressed != 0, *g.rightReleased != 0, *g.selected != 0 || *g.selected2 != -1,
              Place::Elsewhere};
    if (!pass.pressed && !pass.released) {
        return;
    }
    pass.place = Where(g);
    if (!g_click.Step(pass)) {
        return;
    }
    r.Save(g.screen.ptr()); // an error on the way: still the map, and the release is the game's
    g.toCity();
    *g.rightReleased = 0; // the dispatch of this pass is the city's: it would open the building under the mouse
    r.Forget();
    if (++g_logs <= kLogs) {
        core_log("%s: map right click: back to the city (the mouse at %d,%d, %s the map)", g.log, *g.mouseX, *g.mouseY,
                 pass.place == Place::BesideMap ? "beside" : "on");
    }
}

bool RunAsks()
{
    wchar_t v[32];
    const DWORD n = GetEnvironmentVariableW(kRunVariable, v, 32);
    if (n == 0 || n >= 32) {
        return false;
    }
    std::size_t len = std::wcslen(v);
    while (len > 0 && v[len - 1] == L' ') {
        v[--len] = 0; // a test runner may pad its variables with spaces
    }
    return std::wcscmp(v, L"on") == 0;
}

} // namespace

void Attach(const Game &game)
{
    g_game.emplace(game);
    g_click.Forget();
    const bool automatic = core::diag::autorun::Requested();
    g_on = !automatic || RunAsks();
    core_log("%s: map right click: %s (%s)", game.log, g_on ? "on" : "off",
             !automatic ? "a right click beside the world map, or on it with nothing selected, goes back to the city"
             : g_on     ? "an automatic run that asks for it"
                        : "an automatic run: always off unless the run asks");
}

void AfterMouse()
{
    if (!On()) {
        return;
    }
    if (*g_game->screen != g_game->mapScreen || *g_game->editor == 1) {
        g_click.Forget(); // a window over the map, another screen, the editor: the click is not the map's any more
        return;
    }
    core::diag::Restore r;
    if (!core::diag::Guarded(g_feature, &MapPass, &r, &r)) {
        g_click.Forget();
        core_log("%s: map right click: off after an error; a right click on the map is the game's own again", g_game->log);
    }
}

void WindowOpened()
{
    g_click.Forget();
}

void AttachForTest(const Game &game)
{
    g_game.emplace(game);
    g_click.Forget();
    g_feature.off = false;
    g_on = true;
}

bool On()
{
    return g_on && core::diag::Enabled(g_feature);
}

} // namespace core::ui::map_right_click
