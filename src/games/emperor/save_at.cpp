// A save at a chosen day for comparing automatic runs (save_at.h).
//
// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...3c0e):
// - days_total 0xc82ef4: the tick job at 0x4ac4c8 adds 1 to day_tick 0xc82ef8 every tick; at 51 it sets it to 0 and
//   jumps to 0x4ac650, which adds 1 to days_total (0x4ac65c..0x4ac66e) and to the day of the month 0xc82ef0. Set to 0
//   by the new-game reset (0x42eac2) and 0x4ac24a. So it counts days, 51 ticks each.
// - The autosave in sim_after_tick 0x535770 (games/emperor/autosave.cpp): a request [0x13125ec] of 0 is saved
//   whatever the game's Autosave option says (the start of a mission); the file name is the text of group 53 the game
//   selects through lang_set_current_text 0x527c80, which keeps it at 0x10c73c8, where sim_after_tick (0x535807)
//   takes it from; the folder is the player's save folder.
// - The figures' tick loop, in 0x4e27e0 (called by sim_tick 0x5371a0 at 0x5371ce): figure_tick_index 0x10aeee4 from
//   1 while it is below the figure list's size; the size comes from 0x554c00 (this 0x10315dc: (end - begin) / 4), called
//   at 0x4e2947 (call rel32) before the loop's cmp ecx, eax; jb 0x4e2829. Each pass runs one figure's update
//   (virtual +0x28 at 0x4e2909). The other loop on figure_tick_index (0x4d6c40, its bound cmp eax, 0x7d0 at 0x4d6cdd)
//   runs only after a load (0x534d13) and from the map rotation (0x406a20), never in a tick.
#include "games/emperor/save_at.h"

#include "core/diag/autorun.h"
#include "core/diag/guard.h"
#include "core/log.h"
#include "games/emperor/larger_tables.h"
#include "games/emperor/save_svx.h"
#include "games/emperor/site.h"

#include <cstdio>
#include <cstring>
#include <cwchar>

namespace emperor::save_at {
namespace {

constexpr const wchar_t *kVariable = L"IMPRESSIONS_SAVE_AT";
constexpr const char *kFileName = "compare.sav";
constexpr int kNameGroup = 53;

const Var<int> kDaysTotal{0xc82ef4};
const Var<int> kRequest{0x13125ec};
const Var<int> kTickCounter{0x115f550};
const Var<const char *> kSelectedText{0x10c73c8};

constexpr DWORD kLoopBound = 0x4e2947;
constexpr BYTE kLoopBoundCode[5] = {0xe8, 0xb4, 0x22, 0x07, 0x00};   // call 0x554c00 (the list's size)
constexpr BYTE kLoopBoundBroken[5] = {0xb8, 0xe8, 0x03, 0x00, 0x00}; // mov eax, 1000

core::diag::Feature g_feature{"save at a day (games/emperor/save_at)"};

enum class State { Off, Refused, Waiting, Saving, Saved, Failed };
State g_state = State::Off;
Asked g_asked;
long g_lastTicks = -1;
bool g_started = false;
int g_startDay = 0;
bool g_broken = false;
bool g_nameUsed = false;
int g_requestBefore = 0;
char g_why[160] = "";

void Fail(const char *why)
{
    std::snprintf(g_why, sizeof(g_why), "%s", why);
    g_state = State::Failed;
    core_log("emperor: save at: %s; nothing saved", why);
}

void Break()
{
    if (std::memcmp(core::site::At<BYTE>(kLoopBound), kLoopBoundCode, sizeof(kLoopBoundCode)) != 0) {
        Fail("break: the figures' loop bound is not the known call of the list's size");
        return;
    }
    if (!PatchCode(kLoopBound + g_imageShift, kLoopBoundBroken, sizeof(kLoopBoundBroken))) {
        Fail("break: the figures' loop bound could not be written");
        return;
    }
    g_broken = true;
    core_log("emperor: save at: break: the figures' tick loop now stops at 1000 (day %d of %ld, tick %ld)",
             *kDaysTotal - g_startDay, g_asked.days, static_cast<long>(*kTickCounter));
}

void BeforeBody(void *)
{
    const long ticks = *kTickCounter;
    if (!g_started) {
        // The calls at a load or the start of a mission run no tick: the first one after a tick sets the start.
        if (g_lastTicks >= 0 && ticks != g_lastTicks) {
            g_started = true;
            g_startDay = *kDaysTotal;
            core_log("emperor: save at: counting from day %d (tick %ld); saving after %ld days%s", g_startDay, ticks,
                     g_asked.days, g_asked.brk ? ", the figures' loop broken at half of them" : "");
        }
        g_lastTicks = ticks;
        return;
    }
    const long passed = *kDaysTotal - g_startDay;
    if (g_asked.brk && !g_broken && passed >= (g_asked.days + 1) / 2) {
        Break();
        if (g_state == State::Failed) {
            return;
        }
    }
    if (passed >= g_asked.days) {
        g_requestBefore = *kRequest;
        *kRequest = 0; // saved whatever the Autosave option says
        g_nameUsed = false;
        g_state = State::Saving;
        emperor::larger_tables::SetUncut(g_asked.uncut); // only for this save: AfterTick sets it back
    }
}

} // namespace

const char kWaits[] = "saved";

bool Parse(const wchar_t *value, Asked *out)
{
    *out = Asked{};
    if (std::wcscmp(value, L"off") == 0) {
        return true;
    }
    wchar_t *end = nullptr;
    const long days = std::wcstol(value, &end, 10);
    if (end == value || days < 1 || days > 100000) {
        return false;
    }
    if (*end == 0) {
        out->on = true, out->days = days;
        return true;
    }
    if (std::wcscmp(end, L",break") == 0) {
        out->on = true, out->days = days, out->brk = true;
        return true;
    }
    if (std::wcscmp(end, L",uncut") == 0) {
        out->on = true, out->days = days, out->uncut = true;
        return true;
    }
    return false;
}

void Attach()
{
    g_state = State::Off;
    if (!core::diag::autorun::Requested()) {
        return;
    }
    constexpr DWORD kChars = 1024; // a test runner pads its variables to one length
    static wchar_t v[kChars];
    const DWORD n = GetEnvironmentVariableW(kVariable, v, kChars);
    if (n == 0) {
        return;
    }
    if (n >= kChars) {
        g_state = State::Refused;
        std::snprintf(g_why, sizeof(g_why), "%ls is too long", kVariable);
        core_log("emperor: save at: %s", g_why);
        return;
    }
    std::size_t len = std::wcslen(v);
    while (len > 0 && v[len - 1] == L' ') {
        v[--len] = 0;
    }
    if (!Parse(v, &g_asked)) {
        g_state = State::Refused;
        std::snprintf(g_why, sizeof(g_why), "%ls = \"%ls\" is not off, <days>, <days>,break or <days>,uncut",
                      kVariable, v);
        core_log("emperor: save at: %s", g_why);
        return;
    }
    emperor::larger_tables::AttachFullRecord(); // every compared run, off too: when the game finds no free number
    if (!g_asked.on) {
        core_log("emperor: save at: off (asked)");
        return;
    }
    if (g_asked.brk &&
        std::memcmp(core::site::At<BYTE>(kLoopBound), kLoopBoundCode, sizeof(kLoopBoundCode)) != 0) {
        g_state = State::Refused;
        std::snprintf(g_why, sizeof(g_why), "break: the figures' loop bound is not the known call of the list's size");
        core_log("emperor: save at: %s", g_why);
        return;
    }
    g_state = State::Waiting;
    core_log("emperor: save at: %ld days%s, as %s in the player's save folder", g_asked.days,
             g_asked.brk     ? ", broken (the figures' loop bound 1000 at half of them)"
             : g_asked.uncut ? ", the larger tables written whole"
                             : "",
             kFileName);
}

void BeforeTick()
{
    if (g_state != State::Waiting) {
        return;
    }
    if (!core::diag::Guarded(g_feature, &BeforeBody, nullptr)) {
        Fail("an error before the tick's end");
    }
}

void AfterTick()
{
    if (g_state != State::Saving) {
        return;
    }
    const int after = *kRequest;
    emperor::larger_tables::SetUncut(false);
    if (g_nameUsed && emperor::save_svx::On() && emperor::save_svx::LastSaveFailed()) {
        Fail("not saved: our own save was not written (the log above says why)");
        return;
    }
    if (g_nameUsed && !emperor::save_svx::On() && emperor::larger_tables::LastSaveRefused()) {
        Fail("not saved: too large (the city has more than the game's save file holds)");
        return;
    }
    if (!g_nameUsed) {
        Fail("the game did not ask for the file name (no save written by it)");
        return;
    }
    g_state = State::Saved;
    core_log("emperor: save at: %s written after %d days (day %d, tick %ld; the request %d -> 0 -> %d)", kFileName,
             *kDaysTotal - g_startDay, *kDaysTotal, static_cast<long>(*kTickCounter), g_requestBefore, after);
}

const char *Text(int group, int index, const char *text)
{
    (void)index;
    if (g_state != State::Saving || group != kNameGroup) {
        return text;
    }
    g_nameUsed = true;
    *kSelectedText = kFileName;
    return kFileName;
}

int Wait(const char *name, char *why, int size)
{
    if (std::strcmp(name, "saved") != 0) {
        std::snprintf(why, size, "no condition %s", name);
        return -1;
    }
    switch (g_state) {
    case State::Saved:
        return 1;
    case State::Waiting:
    case State::Saving:
        return 0;
    case State::Off:
        std::snprintf(why, size, "no save asked for (IMPRESSIONS_SAVE_AT not set, or off)");
        return -1;
    default:
        std::snprintf(why, size, "%s", g_why);
        return -1;
    }
}

} // namespace emperor::save_at
