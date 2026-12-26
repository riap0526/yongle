// Autosaves in Emperor (autosave.h). The rules, the settings and the log are the core's; here are Emperor's addresses.
//
// sim_after_tick 0x535770 (Emperor.exe 1.0.1.0; __cdecl, no arguments, ret): game_frame calls it after every tick,
// and the starts of a mission and loads. Nothing in the map editor ([0x88ec38] == 1). The request [0x13125ec]: 1
// returns; 2 returns while autosave_off [0x10de15c] is not 0; then, in a multiplayer game ([0x10bc348 + 0x10] not 0:
// 0x4fae50 on the object 0x408ac0 returns), it sets 1 and returns; anything else saves. The name: text group 53,
// chosen by the byte [0x8d379c]: 1 (the campaign) gives 0 (autosave_replay.sav) for a request of 0, else 1 or 2
// (autosave_history_1 / _2.sav) for a month [0xc82eec] up to 5 or past it; any other value gives 3 or 4 (autosave_1 /
// _2.sav) the same way. The path: 0x5a66e0 ("save\<player>\") + "\" + the name, to save_game_save 0x534880. The
// month-end job sets the request to 2 in months 1 and 7 (0x4ac918). The month moves at 0x4ac7a3 (past 11 back to 0);
// the year [0xd623fc] goes up when the month has just become the value 0x4f8d50 returns, always 1 (0x4ac7d5).
#include "games/emperor/autosave.h"
#include "games/emperor/deterministic.h"
#include "games/emperor/larger_tables.h"
#include "games/emperor/save_at.h"

#include "core/diag/guard.h"
#include "core/log.h"
#include "core/save/autosave.h"

namespace emperor::autosave {
namespace {

namespace as = core::save::autosave;

const Site kAfterTick{"sim_after_tick", 0x535770, {0x81, 0xec, 0x04, 0x01, 0x00, 0x00, 0x53, 0x56}};
// lang_get_string(group, index): __cdecl, the caller pops; reads the text table only.
const Site kLangGetString{"lang_get_string", 0x5278b0, {0x8b, 0x44, 0x24, 0x04, 0x8b, 0x15, 0xcc, 0xd8}};
// save_dir_path(): __cdecl, no arguments; builds "save\<player>\" in its own buffer (the game builds it again right
// after, for the save itself).
const Site kSaveDir{"save_dir_path", 0x5a66e0, {0x56, 0x57, 0x8b, 0x3d, 0x48, 0xd5, 0x85, 0x00}};
// lang_set_current_text(group, index): __cdecl, the caller pops; lang_get_string, the result kept at 0x10c73c8 and
// returned. sim_after_tick (0x535807) takes its file name from there; no other code asks for group 53. After an
// autosave the game copies the path it wrote to 0x8d18dc (256 bytes), which "Resume" opens (0x516867).
const Site kTextSelect{"lang_set_current_text", 0x527c80, {0x8b, 0x44, 0x24, 0x08, 0x8b, 0x4c, 0x24, 0x04}};

core::diag::Feature g_feature{"autosave (games/emperor/autosave)"};

const char *Text(int group, int index)
{
    return Function<const char *(__cdecl *)(int, int)>(kLangGetString)(group, index);
}

const char *Folder()
{
    return Function<const char *(__cdecl *)()>(kSaveDir)();
}

const as::Layout kLayout{"emperor",
                         &g_feature,
                         0x88ec38,           // editor
                         0x13125ec,          // the request
                         0x10de15c,          // autosave_off
                         0x8d379c,           // the kind of game (byte)
                         1,                  // the campaign: the one with a replay file
                         0xc82eec,           // month
                         0xd623fc,           // year
                         0x10bc348 + 0x10,   // multiplayer
                         1,                  // the first month it autosaves in (and 7)
                         53,
                         {0, {1, 2}, {3, 4}},
                         &Text,
                         &Folder,
                         false,
                         0x10c73c8}; // current_text

void(__cdecl *o_AfterTick)() = nullptr;
as::TextSelectOriginal o_TextSelect = nullptr;

bool g_attached = false, g_held = false;
MissionSaved_fn g_missionSaved = nullptr;

void __cdecl AfterTick_detour()
{
    if (g_held) {
        g_held = false;
        return;
    }
    // The start of a campaign's mission: the game writes autosave_replay and sets the request from 0 to 1.
    const Var<int> request{kLayout.request};
    const Var<unsigned char> kind{kLayout.kind};
    const bool start = *request == 0 && *kind == kLayout.mainKind;
    emperor::save_at::BeforeTick(); // an automatic run's save at a day (only when one asked for it)
    as::AfterTick(kLayout, Original(o_AfterTick, kAfterTick));
    if (start && *request == 1 && g_missionSaved) {
        g_missionSaved();
    }
    emperor::save_at::AfterTick();
    emperor::larger_tables::TickCheck(); // with the larger tables only: the slots past the game's counts
    emperor::deterministic::TickLeave(); // after everything of the tick (the save at a day included)
}

const char *__cdecl TextSelect_detour(int group, int index)
{
    return emperor::save_at::Text(group, index,
                                  as::TextSelect(kLayout, group, index, Original(o_TextSelect, kTextSelect)));
}

} // namespace

void RegisterSettings()
{
    as::RegisterSettings();
}

bool Hold(bool on)
{
    g_held = on && g_attached;
    return g_attached;
}

void OnMissionSaved(MissionSaved_fn fn)
{
    g_missionSaved = fn;
}

void SetAttachedForTest(bool attached)
{
    g_attached = attached;
}

void Attach()
{
    const Site *sites[] = {&kAfterTick, &kLangGetString, &kSaveDir, &kTextSelect};
    for (const Site *s : sites) {
        if (!Matches(*s)) {
            core::diag::Disable(g_feature, "a site does not match");
            core_log("emperor: autosave: %s at 0x%lx does not match the known Emperor.exe", s->name,
                     static_cast<unsigned long>(s->address));
            as::Attach(kLayout, false, "a site does not match the known Emperor.exe");
            return;
        }
    }
    // The text select first: without sim_after_tick's hook it only ever passes the game's own text on.
    if (!Install(kTextSelect, &TextSelect_detour, o_TextSelect) ||
        !Install(kAfterTick, &AfterTick_detour, o_AfterTick)) {
        core::diag::Disable(g_feature, "the hooks could not be installed");
        as::Attach(kLayout, false, "the hooks could not be installed");
        return;
    }
    g_attached = true;
    as::Attach(kLayout, true, nullptr);
    emperor::save_at::Attach();
}

const Detour *Detours(int *count)
{
    static const Detour kDetours[] = {
        {&kAfterTick, reinterpret_cast<void *>(&AfterTick_detour)},
        {&kTextSelect, reinterpret_cast<void *>(&TextSelect_detour)},
    };
    *count = static_cast<int>(sizeof(kDetours) / sizeof(kDetours[0]));
    return kDetours;
}

} // namespace emperor::autosave
