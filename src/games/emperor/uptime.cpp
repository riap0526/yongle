// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...3c0e):
// - frame_timers_update 0x418aa0 (__cdecl, no arguments, plain ret), called at 0x536b9e and 0x5034fd after frame_time
//   0x1156dec was written: clears the 51 flags at 0x8901cc, then for each timer sets flag i and its last time
//   0x890100 + 4 i when frame_time >= last + 20 i, compared signed (0x418ac6 cmp, jl).
// - The text cursor 0x5bf8c0: draws nothing until 200 ms after its last time 0x13f8e88 (signed, 0x5bf8df); only this
//   function uses it, so it starts at 0.
// - The input function at 0x538214..0x538237: a held arrow button repeats when timeGetTime is 30 ms or more after the
//   last time 0x115f544 (signed); only these instructions use it.
#include "games/emperor/uptime.h"

#include "core/diag/guard.h"
#include "core/log.h"
#include "core/sim/frame_timers.h"
#include "games/emperor/deterministic.h"
#include "games/emperor/site.h"

namespace emperor::uptime {
namespace {

namespace ft = core::sim::frame_timers;

const Site kTimers{"frame_timers_update", 0x418aa0, {0x56, 0x57, 0xb9, 0x0c, 0x00, 0x00, 0x00, 0x33}};
// Checked only, so that the places below are the ones the game uses.
const Site kFlagsUse{"frame_timers_update's flags", 0x418aa9, {0xbf, 0xcc, 0x01, 0x89, 0x00, 0x8b, 0x35, 0xec}};
const Site kCursorUse{"text cursor", 0x5bf8c0, {0x8b, 0x0d, 0xec, 0x6d, 0x15, 0x01, 0x8b, 0x15}};
const Site kRepeatUse{"held arrow repeat", 0x53821a, {0x8b, 0x15, 0x44, 0xf5, 0x15, 0x01, 0x8b, 0xc8}};
using Timers_fn = void(__cdecl *)();
Timers_fn o_Timers = nullptr;

const Var<std::uint32_t> kFrameTime{0x1156dec};
constexpr DWORD kLast = 0x890100, kDue = 0x8901cc;
constexpr int kCount = 51;
constexpr std::uint32_t kStepMs = 20;
const Var<std::uint32_t> kCursorLast{0x13f8e88};
const Var<std::uint32_t> kRepeatLast{0x115f544};
constexpr std::uint32_t kBehindMs = 1000; // longer than both waits

core::diag::Feature g_feature{"animations after a long uptime (games/emperor/uptime)"};

void FixBody(void *)
{
    const std::uint32_t now = *kFrameTime;
    ft::FireMissed(now, core::site::At<volatile std::uint32_t>(kLast), core::site::At<volatile unsigned char>(kDue),
                   kCount, kStepMs);
    ft::Unstick(now, *kCursorLast, kBehindMs);
    ft::Unstick(now, *kRepeatLast, kBehindMs);
}

void FixedTimers()
{
    Original(o_Timers, kTimers)();
    if (*kFrameTime >= ft::kHigh && core::diag::Enabled(g_feature)) {
        core::diag::Guarded(g_feature, &FixBody, nullptr); // a fault: off (logged), the game's own way from here
    }
}

} // namespace

void __cdecl TimersDetour()
{
    deterministic::Timers(&FixedTimers); // only passes the call on, unless an automatic test asked for that run
}

bool Attach()
{
    const Site *sites[] = {&kTimers, &kFlagsUse, &kCursorUse, &kRepeatUse};
    for (const Site *s : sites) {
        if (!Matches(*s)) {
            core_log("emperor: %s at 0x%lx does not match: animations may stop on a computer that is on for more than "
                     "24 days", s->name, static_cast<unsigned long>(s->address));
            return false;
        }
    }
    return Install(kTimers, &TimersDetour, o_Timers);
}

} // namespace emperor::uptime
