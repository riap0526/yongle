// Housing plots nobody has moved into yet: still plots after a saved city is loaded (house_plots.h).
#include "games/emperor/house_plots.h"

#include <vector>

#include "core/diag/autorun.h"
#include "core/diag/guard.h"
#include "core/log.h"
#include "core/sim/people_room.h"
#include "games/emperor/people_room.h"

namespace emperor::house_plots {
namespace {

using core::site::At;

// Emperor.exe 1.0.1.0. The redraw: __cdecl, no arguments, ret.
const Site kRedraw{"buildings_redraw_after_load", 0x4bc220, {0x53, 0x56, 0x57, 0x6a, 0x01, 0xb9, 0x30, 0x76}};
// building_draw_on_map: __cdecl, (building, x, y, width, height, image, terrain flags, 1), the caller removes them. It
// writes the map's tiles only and does not read the building.
const Site kDraw{"building_draw_on_map", 0x4b72b0, {0x51, 0xa1, 0x20, 0xf7, 0x15, 0x01, 0x8b, 0x54}};
// image_get_id: __thiscall on the image table 0x1c42130, (group), ret 4.
const Site kImageGetId{"image_get_id", 0x408170, {0x56, 0x57, 0x8b, 0x7c, 0x24, 0x0c, 0x8b, 0xc7}};
constexpr DWORD kImages = 0x1c42130;

constexpr DWORD kBuildingList = 0x8c7634; // its vector of pointers, one a building's number (0 never used):
constexpr DWORD kBegin = 4, kEnd = 8;     // 0x4f8210 and 0x4f8200 return them
// A building: bytes, words and an int.
constexpr int kState = 4, kSize = 7, kX = 0xa, kY = 0xc, kKind = 0x14, kResidents = 0x20, kNumber = 0xb4;
constexpr short kPlot = 2, kLowestHouse = 3;
constexpr int kPlotGroup = 0x47a, kBuildingTerrain = 8; // as the game places a plot (0x4b2899, 0x4b28c1)

using Redraw_fn = void(__cdecl *)();
using Draw_fn = void(__cdecl *)(int, int, int, int, int, int, int, int);
using ImageGetId_fn = int(__fastcall *)(void *, void *, int);

core::diag::Feature g_feature{"housing plots after a load (games/emperor/house_plots)"};
Redraw_fn o_Redraw = nullptr;
std::vector<int> g_plots; // the numbers noted before the redraw
int g_kept = 0;

short Word(const BYTE *building, int at)
{
    return *reinterpret_cast<const short *>(building + at);
}

// In use: the states the redraw looks at that a plot can have (0x426d10).
bool EmptyHouse(const BYTE *building, short kind)
{
    return building && (building[kState] == 1 || building[kState] == 3) && Word(building, kKind) == kind &&
           Word(building, kResidents) == 0;
}

BYTE *const *Buildings(int *count)
{
    const DWORD begin = *At<volatile DWORD>(kBuildingList + kBegin);
    const DWORD end = *At<volatile DWORD>(kBuildingList + kEnd);
    *count = begin && end > begin ? static_cast<int>((end - begin) / 4) : 0;
    return reinterpret_cast<BYTE *const *>(begin);
}

void Note(void *)
{
    int count;
    BYTE *const *list = Buildings(&count);
    for (int n = 1; n < count; ++n) {
        if (EmptyHouse(list[n], kPlot) && *reinterpret_cast<const int *>(list[n] + kNumber) == n) {
            g_plots.push_back(n);
        }
    }
}

void PutBack(void *)
{
    int count;
    BYTE *const *list = Buildings(&count);
    const int image = Function<ImageGetId_fn>(kImageGetId)(At<void>(kImages), nullptr, kPlotGroup);
    for (const int n : g_plots) {
        if (n >= count || !EmptyHouse(list[n], kLowestHouse)) {
            continue; // the game did something else with it
        }
        BYTE *building = list[n];
        const int size = building[kSize];
        Function<Draw_fn>(kDraw)(n, Word(building, kX), Word(building, kY), size, size, image, kBuildingTerrain, 1);
        *reinterpret_cast<short *>(building + kKind) = kPlot;
        ++g_kept;
    }
}

void __cdecl Redraw_detour()
{
    g_plots.clear();
    g_kept = 0;
    const bool noted = core::diag::Enabled(g_feature) && core::diag::Guarded(g_feature, &Note, nullptr);
    Original(o_Redraw, kRedraw)();
    if (!noted || g_plots.empty()) {
        return;
    }
    if (people_room::MayBeMultiplayer()) {
        core_log("emperor: house plots: %d empty plots, drawn as the original game does (a multiplayer game, or "
                 "it cannot be told)",
                 static_cast<int>(g_plots.size()));
        return;
    }
    const bool done = core::diag::Guarded(g_feature, &PutBack, nullptr);
    core_log("emperor: house plots: %d of %d empty plots kept as plots%s", g_kept,
             static_cast<int>(g_plots.size()), done ? "" : " (a fault: the others as the original game draws them)");
}

} // namespace

void Attach()
{
    const core::sim::people_room::Choice c = core::sim::people_room::Choose(core::diag::autorun::Requested());
    if (!c.reclaim) {
        core_log("emperor: house plots: original (%s)", c.why);
        return;
    }
    if (!Matches(kRedraw) || !Matches(kDraw) || !Matches(kImageGetId) ||
        !Install(kRedraw, &Redraw_detour, o_Redraw)) {
        core::diag::Disable(g_feature, "the redraw after a load does not match or could not be hooked");
        core_log("emperor: house plots: original (not installed: the game's code does not match the known Emperor.exe "
                 "or could not be hooked)");
        return;
    }
    core_log("emperor: house plots: on (%s)", c.why);
}

const Detour *Detours(int *count)
{
    static const Detour kDetours[] = {{&kRedraw, reinterpret_cast<void *>(&Redraw_detour)}};
    *count = 1;
    return kDetours;
}

} // namespace emperor::house_plots
