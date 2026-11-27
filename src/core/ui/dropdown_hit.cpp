// The drop-down hit test fixed in place: see dropdown_hit.h.
#include "core/ui/dropdown_hit.h"

#include "core/diag/guard.h"
#include "core/log.h"
#include "core/ui/game_menu_layout.h"

#include <cstring>
#include <optional>

namespace core::ui::dropdown_hit {
namespace {

using core::site::At;
using core::site::Function;
using core::site::Matches;
using core::site::PatchCode;
using core::site::Site;
using core::ui::game_menu_layout::Menu;
using Width_fn = int(__cdecl *)(int group);

constexpr BYTE kRowHeight = 0x14; // the rows are 20 pixels apart in every table

core::diag::Feature g_feature{"drop-down hit test (core/ui/dropdown_hit)"};
std::optional<DropdownGame> g_game;
bool g_installed = false;

// Where a call at site (e8 rel32 at site.address + 1) goes.
DWORD CallTarget(const Site &s)
{
    int rel = 0;
    std::memcpy(&rel, s.expect + 2, sizeof rel);
    return s.address + 1 + 5 + static_cast<DWORD>(rel);
}

bool Expected(const DropdownGame &g)
{
    for (const Site *s : {&g.entry, &g.widthCall, &g.rowHeight, &g.menuWidth}) {
        if (!Matches(*s)) {
            core_log("%s: %s at 0x%lx does not match; the game's drop-down hit test stays as it is", g.logPrefix,
                     s->name, s->address);
            return false;
        }
    }
    const BYTE push[2] = {0x50, 0xe8}, add[3] = {0x83, 0xc7, 0x0f};
    if (std::memcmp(g.widthCall.expect, push, sizeof push) != 0 || CallTarget(g.widthCall) != g.menuWidth.address ||
        std::memcmp(g.rowHeight.expect, add, sizeof add) != 0) {
        core_log("%s: the drop-down hit test's sites are not the call of menu_width and the row's height; the game's "
                 "hit test stays as it is", g.logPrefix);
        return false;
    }
    return true;
}

bool Patch(const DropdownGame &g)
{
    BYTE call[5] = {0xe8, 0, 0, 0, 0};
    const DWORD rel = reinterpret_cast<DWORD>(&Width) - (g.widthCall.address + 1 + 5);
    std::memcpy(call + 1, &rel, sizeof rel);
    const BYTE height = kRowHeight;
    return PatchCode(g.widthCall.address + 1, call, sizeof call) && PatchCode(g.rowHeight.address + 2, &height, 1);
}

// The game's two places as they were (the sites' own bytes).
void PutBack(const DropdownGame &g)
{
    PatchCode(g.widthCall.address + 1, g.widthCall.expect + 1, 5);
    PatchCode(g.rowHeight.address + 2, g.rowHeight.expect + 2, 1);
}

struct Call {
    int itemText;
    int result;
};

void WidthNow(void *p)
{
    Call &c = *static_cast<Call *>(p);
    const DWORD menu = *g_game->openMenu;
    const int group = menu != 0 ? At<Menu>(menu)->group : c.itemText;
    c.result = Function<Width_fn>(g_game->menuWidth)(group);
}

} // namespace

bool Install(const DropdownGame &game)
{
    if (g_installed || !core::diag::Enabled(g_feature)) {
        return g_installed;
    }
    if (!Expected(game)) {
        return false;
    }
    g_game.emplace(game);
    if (!Patch(game)) {
        PutBack(game);
        g_game.reset();
        core_log("%s: the drop-down hit test could not be changed; it stays as it is", game.logPrefix);
        return false;
    }
    g_installed = true;
    core_log("%s: drop-down items can be clicked over the drop-down's drawn width and their whole row (the game "
             "measured each item with its text number as a group, over 15 of the row's 20 pixels)",
             game.logPrefix);
    return true;
}

bool Installed()
{
    return g_installed && core::diag::Enabled(g_feature);
}

int __cdecl Width(int itemText)
{
    if (!g_game) {
        return 0; // not reached: the call is only redirected once the game is known
    }
    Call c{itemText, 0};
    if (g_installed && core::diag::Guarded(g_feature, &WidthNow, &c)) {
        return c.result;
    }
    if (g_installed) {
        g_installed = false;
        PutBack(*g_game);
        core_log("%s: the drop-down hit test failed; the game's own is back", g_game->logPrefix);
    }
    return Function<Width_fn>(g_game->menuWidth)(itemText);
}

void ResetForTest()
{
    g_game.reset();
    g_installed = false;
}

} // namespace core::ui::dropdown_hit
