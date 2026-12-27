#include "games/emperor/smoke.h"

#include "core/lang/setting.h"
#include "core/log.h"
#include "core/options/options_host.h"
#include "core/ui/side_extras.h"
#include "core/settings/settings.h"
#include "games/emperor/display_options.h"
#include "games/emperor/game_menu.h"
#include "games/emperor/message_list.h"
#include "games/emperor/options_window.h"
#include "games/emperor/save_svx.h"
#include "games/emperor/save_window.h"
#include "games/emperor/site.h"

#include <cstdio>
#include <cstdint>
#include <cstring>

// Evidence (Emperor.exe SHA256 6373328b...3c0e; Ghidra and the exe's
// bytes).
namespace emperor::smoke {
namespace {

// cheat_run 0x43ce20: push esi; mov esi, [esp+8] (the table index); ...; pop esi; plain ret; returns al: __cdecl.
// 0..99 and not multiplayer: the cheat count 0x13124e4 + 1, then the handler of entry n of the table chosen by
// 0x82ab50 (1 in the exe: cheat_table 0x7abe00, names XOR 3; entry 1 "I win again" = 0x43cdf0), called with no
// arguments; returns 1. Checked before the call: its bytes after the first 8, the table choice, entry 1's handler and
// the handler's bytes (mov al, 1; mov [0x10de043], al; mov [0x10de042], al). Read through At (an offline test's copy).
const Site kCheatRun{"cheat_run", 0x43ce20, {}};
constexpr BYTE kCheatRunBody[8] = {0x53, 0x83, 0xfe, 0x64, 0x7d, 0x4e, 0xe8, 0x8d}; // at 0x43ce28
constexpr DWORD kCheatRunBodyAt = 0x43ce28;
using CheatRun_fn = char(__cdecl *)(int);
constexpr int kIWinAgain = 1;
const Var<char> kCheatTableChoice{0x82ab50};
constexpr DWORD kCheatTableHandler1 = 0x7abe10;
constexpr DWORD kCheatIWinAgain = 0x43cdf0;
constexpr BYTE kIWinAgainCode[8] = {0xb0, 0x01, 0xa2, 0x43, 0xe0, 0x0d, 0x01, 0xa2};

bool Same(DWORD address, const BYTE (&expect)[8])
{
    return std::memcmp(core::site::At<BYTE>(address), expect, sizeof(expect)) == 0;
}

// mission_check 0x55cee0: lose_reason < 0 and 0x13125e8 < 0: the objectives check (0x55b6a0) decides; lose_reason
// >= 0: lost; cheat_win: won; continue_governing (0x13124f8) set: neither. Won: only once 0x13125e4 is 0.
const Var<unsigned char> kGameScreen{0x10de045};
const Var<int> kContinueGoverning{0x13124f8}; // dword (89 3d / a1)
const Var<int> kWonAlready{0x13125e4};
const Var<char> kCheatWin{0x10de043};
const Var<int> kLoseReason{0x13125dc};   // -1: not lost (4 bytes: a3)
const Var<short> kLoseMessage{0x1312534};  // the objectives check: 0x573 (2 bytes: 66 a3)
const Var<short> kLoseMessage2{0x1312536}; // the objectives check: 0x572 (2 bytes: 66 c7 05)
const Var<int> kDialogX{0x10de014}, kDialogY{0x10de010};
constexpr int kCityScreen = 0x01;

bool InCity(const char *name, char *why, int size)
{
    if (*kGameScreen != kCityScreen) {
        std::snprintf(why, size, "%s: not on the city screen (screen 0x%02x)", name, *kGameScreen);
        return false;
    }
    if (*kContinueGoverning != 0) {
        std::snprintf(why, size, "%s: the city is governed on after a won mission (0x13124f8 = %d): mission_check "
                                 "ignores wins and losses", name, *kContinueGoverning);
        return false;
    }
    return true;
}

bool Win(char *why, int size)
{
    if (!InCity("win", why, size)) {
        return false;
    }
    if (*kWonAlready != 0) {
        std::snprintf(why, size, "win: this mission was already won (0x13125e4 = %d)", *kWonAlready);
        return false;
    }
    if (!Same(kCheatRunBodyAt, kCheatRunBody) || *kCheatTableChoice == 0 ||
        *core::site::At<DWORD>(kCheatTableHandler1) != kCheatIWinAgain || !Same(kCheatIWinAgain, kIWinAgainCode)) {
        std::snprintf(why, size, "win: cheat_run or the cheat table is not as expected (not the tested exe?)");
        return false;
    }
    const char ok = Function<CheatRun_fn>(kCheatRun)(kIWinAgain);
    core_log("emperor: smoke: win: cheat_run(1) (I win again) returned %d, cheat_win %d; mission_check takes it on its "
             "next check", static_cast<int>(ok), static_cast<int>(*kCheatWin));
    if (!ok || !*kCheatWin) {
        std::snprintf(why, size, "win: cheat_run(1) did not set cheat_win");
        return false;
    }
    return true;
}

bool Lose(char *why, int size)
{
    if (!InCity("lose", why, size)) {
        return false;
    }
    if (*kLoseReason >= 0) {
        std::snprintf(why, size, "lose: already lost (lose_reason 0x%x)", *kLoseReason);
        return false;
    }
    *kLoseReason = 0x573;
    *kLoseMessage = 0x573;
    *kLoseMessage2 = 0x572;
    core_log("emperor: smoke: lose: lose_reason = 0x573 (in debt too long), as the objectives check writes "
             "it; mission_check takes it on its next two checks");
    return true;
}

// The building preview (the colorblind mode's shots): the building tool as the sidebar sets it, with the cursor where the
// script's last click left it; nothing is built without a click.
const Var<int> kBuildTool{0x88ebdc};
const struct {
    const char *name;
    int tool;
} kPreviews[] = {{"preview_small", 2}, {"preview_large", 53}, {"preview_bronzeware", 42}, {"preview_monument", 0x4d},
               {"preview_kiln", 43},  {"preview_none", 0}}; // 2 x 2 and 5 x 5 tiles; feng shui values 2 and 5

bool Preview(const char *name)
{
    for (const auto &p : kPreviews) {
        if (std::strcmp(name, p.name) == 0) {
            *kBuildTool = p.tool;
            return true;
        }
    }
    for (const char *value : {"on", "off"}) {
        if (std::strncmp(name, "colorblind_", 11) == 0 && std::strcmp(name + 11, value) == 0) {
            core::settings::Request(core::settings::Find("video", "colorblind_mode"), value, false); // not saved
            return true;
        }
    }
    return false;
}

} // namespace

const char kActions[] =
    "win lose side_pause message_list preview_small preview_large preview_bronzeware preview_monument preview_kiln preview_none "
    "colorblind_on colorblind_off save_load save_save save_delete save_export_check save_export_check_once "
    "leave_city box_ok box_yes_no replay replay_menu display_options options_next pause_menu language_next";

bool Action(const char *name, char *why, int size)
{
    if (Preview(name)) {
        return true;
    }
    // The game paused, or let go on, on a screen where the script has no button for it: what side_extras shows there.
    if (std::strcmp(name, "side_pause") == 0) {
        if (!core::ui::side_extras::PauseForRun()) {
            std::snprintf(why, size, "side_pause: side_extras is not attached, or no city in progress");
            return false;
        }
        return true;
    }
    // The next language (core/lang/setting.h), as chosen in the options window; the windows open now stay open.
    if (std::strcmp(name, "language_next") == 0) {
        if (!core::lang::setting::NextForRun()) {
            std::snprintf(why, size, "language_next: no language in the languages folder");
            return false;
        }
        return true;
    }
    // Our windows one after another (core/options/options_host.h NextForRun), and the pause menu as Esc opens it.
    if (std::strcmp(name, "options_next") == 0 || std::strcmp(name, "pause_menu") == 0) {
        const bool pause = name[0] == 'p';
        if (!(pause ? emperor::options_window::OpenPause() : core::options::options_host::NextForRun())) {
            std::snprintf(why, size, "%s: not available", name);
            return false;
        }
        return true;
    }
    // The Display options dialog, which play reaches only when the options window cannot open.
    if (std::strcmp(name, "display_options") == 0) {
        if (!emperor::display_options::OpenForTest()) {
            std::snprintf(why, size, "our Display options dialog is not installed");
            return false;
        }
        return true;
    }
    // The game's message box as the game opens it, in its own loop (the script goes on when it is answered or left).
    if (std::strcmp(name, "box_ok") == 0 || std::strcmp(name, "box_yes_no") == 0) {
        const int buttons = std::strcmp(name, "box_ok") == 0 ? 0 : 4;
        const int answer = reinterpret_cast<int(__cdecl *)(const char *, const char *, int)>(0x5bfe60 + g_imageShift)(
            "A message box", "Opened by the smoke test.", buttons);
        core_log("emperor: smoke: %s: answer %d", name, answer);
        return true;
    }
    // The File menu's Load / Save / Delete game, as the menu calls them: our save window (or the game's dialog).
    if (std::strcmp(name, "save_load") == 0) {
        emperor::save_window::MenuLoad();
        return true;
    }
    if (std::strcmp(name, "save_save") == 0) {
        emperor::save_window::MenuSave();
        return true;
    }
    if (std::strcmp(name, "save_delete") == 0) {
        emperor::save_window::MenuDelete();
        return true;
    }
    // Replay map as the game's own code calls it (0x42f500: no arguments, ret), without a question; replay_menu: the
    // pause menu's item, which looks first, then says what is missing or asks.
    if (std::strcmp(name, "replay") == 0) {
        reinterpret_cast<void(__cdecl *)()>(0x42f500 + g_imageShift)();
        return true;
    }
    if (std::strcmp(name, "replay_menu") == 0) {
        emperor::game_menu::Request(emperor::game_menu::Item::Replay);
        return true;
    }
    // The city saved now by the game's own writer, as .svx and exported, and by the game's own writer again: the last
    // two compared (the log says). "_once" leaves the first out: a city whose first save changes it must then differ.
    const bool once = std::strcmp(name, "save_export_check_once") == 0;
    if (once || std::strcmp(name, "save_export_check") == 0) {
        if (*kGameScreen != kCityScreen) {
            std::snprintf(why, size, "%s: not on the city screen (screen 0x%02x)", name, *kGameScreen);
            return false;
        }
        emperor::save_svx::ExportRun r;
        return emperor::save_svx::ExportCheckRun(&core::options::save_host::ExportFile, !once, &r, why, size);
    }
    // The pause menu's Exit to main menu (it asks first): from a campaign's city to the campaign menu.
    if (std::strcmp(name, "leave_city") == 0) {
        if (*kGameScreen != kCityScreen) {
            std::snprintf(why, size, "leave_city: not on the city screen (screen 0x%02x)", *kGameScreen);
            return false;
        }
        emperor::game_menu::Request(emperor::game_menu::Item::MainMenu);
        return true;
    }
    if (std::strcmp(name, "message_list") == 0) {
        emperor::message_list::LogState(); // the list's counts, for a run that fills it (message_list_full)
        return true;
    }
    if (std::strcmp(name, "win") == 0) {
        return Win(why, size);
    }
    if (std::strcmp(name, "lose") == 0) {
        return Lose(why, size);
    }
    std::snprintf(why, size, "no such action");
    return false;
}

void DialogOffset(int *x, int *y)
{
    *x = *kDialogX;
    *y = *kDialogY;
}

namespace {
// The message window (screen 0x05) with buttons: its input 0x50da50 hands the button row at (x 0x10bf54c,
// y 0x10bf538) to button_table_click when the button flags 0x10bf574 are set and either 0x10bf56c is set (any flags)
// or the message template's category (word at 0x10c7618 + topic * 0x50, topic 0x10bf504) is 2 and the flags have one
// of 0xe07, 0xf000, 0x38, 0x1c0, 0x30000. The table follows the flags (0xe07 and 0x30000: 0x853a10, 0xf000: 0x853a68,
// 0x38: 0x853aa0, the rest 0x853af8; Emperor.exe 6373328b...3c0e); records of 28 bytes, the rectangle four shorts at
// +0, relative to the row. The tables are in .data and the game moves their buttons while it runs, so the rectangle
// is read when the click is made. A right click does not close the window while 0x10bf574 is set.
const Var<int> kMessageRowX{0x10bf54c}, kMessageRowY{0x10bf538};
const Var<int> kMessageHasRow{0x10bf56c}, kMessageButtons{0x10bf574}, kMessageTopic{0x10bf504};
constexpr std::uintptr_t kMessageTemplates = 0x10c7618; // 0x50 bytes each, the category a word at +0
bool g_noPointLogged = false;

std::uintptr_t MessageTable(int flags)
{
    if (flags & 0xe07) {
        return 0x853a10;
    }
    if (flags & 0xf000) {
        return 0x853a68;
    }
    if (flags & 0x38) {
        return 0x853aa0;
    }
    if (*kMessageHasRow == 0 && (flags & 0x1c0) == 0) { // only 0x30000 is left on this path
        return 0x853a10;
    }
    return 0x853af8;
}
} // namespace

bool MessageClick(long *x, long *y)
{
    if (*kGameScreen != 0x05) {
        return false;
    }
    const int flags = *kMessageButtons;
    const int topic = *kMessageTopic;
    const short category =
        topic >= 0 ? *core::site::At<short>(kMessageTemplates + static_cast<std::uintptr_t>(topic) * 0x50) : -1;
    const bool row = flags != 0 &&
                     (*kMessageHasRow != 0 || (category == 2 && (flags & (0xe07 | 0xf000 | 0x38 | 0x1c0 | 0x30000)) != 0));
    if (!row) {
        if (!g_noPointLogged) {
            g_noPointLogged = true;
            core_log("emperor: smoke: a message with no button row known (flags 0x%x, row flag %d, topic %d, "
                     "category %d)", flags, *kMessageHasRow, topic, category);
        }
        return false;
    }
    const std::uintptr_t table = MessageTable(flags);
    const short *r = core::site::At<short>(table); // the first button: x1, y1, x2, y2
    *x = *kMessageRowX + (r[0] + r[2]) / 2;        // its middle
    *y = *kMessageRowY + (r[1] + r[3]) / 2;
    static int logged = 0;
    if (logged < 3) {
        ++logged;
        core_log("emperor: smoke: a message with a button row at (%d, %d), table 0x%x, first button (%d, %d)-(%d, %d): "
                 "its middle (%ld, %ld) (flags 0x%x, row flag %d, topic %d, category %d)", *kMessageRowX,
                 *kMessageRowY, static_cast<unsigned>(table), r[0], r[1], r[2], r[3], *x, *y, flags, *kMessageHasRow,
                 topic, category);
    }
    return true;
}

} // namespace emperor::smoke
