// Yongle's larger tables, at the exe's entry point before any hook (core/hook/relocate.h). Every player gets them; the
// game's own counts only when a test asks for them.
//
// Only the two route tables move (route_paths 0x10345c0, 1,000 x 500 bytes, and route_figures 0x10ae6e0, 1,000 x 2,
// one right after the other): to memory of our own with room for 4,000 routes. The building list and the figure list
// are lists on the heap and stay where they are: for them only numbers of the code change (how many slots the lists
// get, the bounds of the loops over every figure, the checks of a figure's number). games/emperor/larger_tables.h has
// what else the longer lists need. The variable right after the route tables (0x10aeeb0, the same value as their end)
// is named by instruction and stays.
//
// Modes: enlarged, enlarged_guarded (the routes' old place unreadable), enlarged_layout (only the routes moved, the
// game's counts, no hook), enlarged_reserved (the same memory, nothing moved), and enlarged_capped (the larger counts,
// numbers given only within the game's: for comparing a city whose building list is already full). The modes that
// move without the larger layout are not offered: nothing is gained by moving the routes alone.
#include "games/emperor/relocation.h"

#include "games/emperor/larger_tables.h"
#include "games/emperor/save_svx.h"

#include "core/hook/limit_table.h"
#include "core/log.h"
#include "core/platform/exe_identity.h"

#include <cstddef>
#include <cstdint>
#include <cwchar>
#include <iterator>

namespace {

#include "games/emperor/relocation_list.inc"

constexpr int Count(std::size_t n)
{
    return static_cast<int>(n);
}

static_assert(std::size(kNewSizes) == std::size(kTables), "a new size for every table");

const core::relocate::Enlarge kEnlarge{kNewSizes,
                                       kGrowths,
                                       Count(std::size(kGrowths)),
                                       kGrownFields,
                                       Count(std::size(kGrownFields)),
                                       kNumbers,
                                       Count(std::size(kNumbers)),
                                       nullptr,
                                       0,
                                       kCounts,
                                       Count(std::size(kCounts))};

const core::relocate::Plan kPlan{kTables,
                                 Count(std::size(kTables)),
                                 kFields,
                                 Count(std::size(kFields)),
                                 kValuesHash,
                                 kKept,
                                 Count(std::size(kKept)),
                                 nullptr, // no data word points into the route tables
                                 0,
                                 kCodeLow,
                                 kCodeHigh,
                                 kSlack,
                                 &kEnlarge};

// The variable's value is "enlarged_capped" (the test runner pads it with spaces).
bool AsksCapped()
{
    constexpr DWORD kChars = 1024;
    static wchar_t v[kChars];
    DWORD n = GetEnvironmentVariableW(L"IMPRESSIONS_LIMIT_TABLES", v, kChars);
    if (n == 0 || n >= kChars) {
        return false;
    }
    while (n > 0 && v[n - 1] == L' ') {
        --n;
    }
    v[n] = 0;
    return std::wcscmp(v, L"enlarged_capped") == 0;
}

} // namespace

namespace emperor::relocation {

const core::relocate::Plan &Plan()
{
    return kPlan;
}

core::relocate::Mode Requested(bool *capped)
{
    using core::relocate::Mode;
    *capped = AsksCapped();
    if (*capped) {
        return Mode::kEnlarged;
    }
    const Mode mode = core::relocate::Requested(Mode::kEnlarged); // the game's own counts only when a test asks
    switch (mode) {
    case Mode::kOff:
    case Mode::kEnlarged:
    case Mode::kEnlargedGuarded:
    case Mode::kEnlargedLayout:
    case Mode::kEnlargedReserved:
        return mode;
    default:
        core_log("limit tables: this mode is not offered for Emperor (enlarged, enlarged_guarded, enlarged_layout, "
                 "enlarged_reserved, enlarged_capped): nothing moved");
        return Mode::kOff;
    }
}

} // namespace emperor::relocation

namespace {

// Changes the tables and attaches what goes with them. Whether they have more records now is site.h's to say. Returns
// whether a test asked for larger tables that only the game's own numbers are given from.
bool EnlargeTables(int at_exe_entry)
{
    using core::relocate::Mode;
    bool capped = false;
    const Mode mode = emperor::relocation::Requested(&capped);
    const bool ours = emperor::save_svx::Wanted() && core::exe::Tested(); // our own save format, with or without them
    if (mode == Mode::kOff) {
        if (ours) {
            emperor::save_svx::Attach(false, true);
        }
        return false;
    }
    const bool counts = mode == Mode::kEnlarged || mode == Mode::kEnlargedGuarded;
    const bool wanted = !counts || !at_exe_entry || !core::exe::Tested() ||
                        (emperor::larger_tables::SitesMatch() && (!ours || emperor::save_svx::SitesMatch()));
    if (!wanted) {
        core_log("limit tables: nothing moved: a place the larger tables need does not match");
    }
    if (wanted && core::relocate::Run(kPlan, mode, at_exe_entry != 0, core::exe::Tested()) && counts) {
        const bool saves = emperor::larger_tables::Attach(capped, !ours);
        if (ours) {
            emperor::save_svx::Attach(true, saves);
        }
    }
    else if (ours) {
        emperor::save_svx::Attach(false, true);
    }
    return capped;
}

} // namespace

extern "C" void emperor_before_hooks(int at_exe_entry)
{
    const bool capped = EnlargeTables(at_exe_entry);
    const core::site::LimitTable &routes = emperor::larger_tables::kRoutePaths;
    const emperor::larger_tables::Lengths own = emperor::larger_tables::Most(false);
    const emperor::larger_tables::Lengths now = emperor::larger_tables::Most(core::site::g_enlargedCount > 0);
    core::relocate::LogLimits({now.buildings, now.figures, static_cast<int>(routes.Count())},
                              {own.buildings, own.figures, static_cast<int>(routes.count)}, core::exe::Tested(),
                              capped ? "; a test: only the game's own numbers are given out" : "");
}
