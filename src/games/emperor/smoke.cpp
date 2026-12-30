#include "games/emperor/smoke.h"

#include "core/display/virtual_display.h"
#include "core/lang/setting.h"
#include "core/log.h"
#include "core/options/options_host.h"
#include "core/scroll/zoom.h"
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

// box_ok_esc, box_early_esc: Esc, once, from a timer that the box's own loop runs.
void CALLBACK EscTimer(HWND, UINT, UINT_PTR id, DWORD)
{
    KillTimer(nullptr, id);
    core_log("smoke: Esc");
    core::display::SendKey(VK_ESCAPE);
}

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
// script's last click left it; nothing is built without a click. The first two: 2 x 2 and 5 x 5 tiles, feng shui
// values 2 and 5.
const Var<int> kBuildTool{0x88ebdc};
const struct {
    const char *name;
    int tool;
} kPreviews[] = {{"preview_small", 2}, {"preview_large", 53}, {"preview_bronzeware", 42}, {"preview_monument", 0x4d},
               {"preview_kiln", 43},  {"preview_none", 0},
               {"preview_laborers", 233}, {"preview_masons", 235},
               {"preview_palace", 110},  {"preview_farmhouse", 193}, {"preview_crop", 196}};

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

// The window of a message or a help page, one after the other, to look at every text there is: 0x50b370 (number, 0 or 1,
// 0: not one of the list's), __cdecl, 3 arguments. The table: 1000 of 80 bytes, the text's place at 0x10c7664 (0x50bf2e); 0:
// there is none. The screen it goes back to, 0x10bf568, stays the first one's.
const Site kMessageOpen{"help_window_open", 0x50b370, {0x8a, 0x44, 0x24, 0x0c, 0x53, 0x33, 0xdb, 0x56}};
constexpr unsigned char kMessageScreen = 5, kInfoScreen = 9;

bool NextMessage(char *why, int size)
{
    static int next = 0;
    const auto text = [](int i) { return *core::site::At<int>(0x10c7664 + 80u * static_cast<DWORD>(i)); };
    while (next < 1000 && text(next) == 0) {
        ++next;
    }
    if (next >= 1000 || !core::site::Matches(kMessageOpen)) {
        std::snprintf(why, size, "message_next: there are no more, or not the tested exe");
        return false;
    }
    int *const back = core::site::At<int>(0x10bf568);
    const int before = *back;
    const bool open = *kGameScreen == kMessageScreen;
    core::site::Function<void(__cdecl *)(int, int, int)>(kMessageOpen)(next, 0, 0);
    if (open) {
        *back = before;
    }
    core_log("emperor: smoke: message %d", next++);
    return true;
}

// The window of one building of each kind the city has, one kind after the other, to look at every window there is:
// info_window_open 0x5a15e0, __cdecl without arguments, which takes the tile the cursor is on (x 0x101d0b8, y 0x101d0bc; the
// map's first tile is [0x101d0c8], a row is 228 tiles: 0x5a1688 .. 0x5a16b6) and the building there (0xfc3750, two bytes a
// tile: 0x5a16c9). With a notice open it only closes that (0x5a162a). A building's kind: building_get 0x47f1b0 (this 0x8c7634,
// its number; ret 4), the two bytes at +0x14 of what the first field points to (0x5a176a).
const Site kInfoOpen{"info_window_open", 0x5a15e0, {0x64, 0xa1, 0x00, 0x00, 0x00, 0x00, 0x6a, 0xff}};
const Site kBuildingGet{"building_get", 0x47f1b0, {0xe8, 0x5b, 0x90, 0x07, 0x00, 0x8b, 0x4c, 0x24}};
const Var<int> kNotices{0x1192a28};

int KindOf(int building)
{
    using Get_fn = const BYTE *const *(__thiscall *)(void *list, int building);
    const BYTE *const *b = core::site::Function<Get_fn>(kBuildingGet)(core::site::At<void>(0x8c7634), building);
    return b && *b ? *reinterpret_cast<const short *>(*b + 0x14) : 0;
}

bool NextWindow(char *why, int size)
{
    static bool shown[0x400];
    if ((*kGameScreen != kCityScreen && *kGameScreen != kInfoScreen) || !core::site::Matches(kInfoOpen) ||
        !core::site::Matches(kBuildingGet)) {
        std::snprintf(why, size, "window_next: not on the city screen (screen 0x%02x), or not the tested exe", *kGameScreen);
        return false;
    }
    const int first = *core::site::At<int>(0x101d0c8);
    for (int y = 0; y < 228; ++y) {
        for (int x = 0; x < 228; ++x) {
            const int tile = first + y * 228 + x;
            if (tile < 0 || tile >= 228 * 228) {
                continue;
            }
            const int building = core::site::At<short>(0xfc3750)[tile];
            const int kind = building > 0 ? KindOf(building) : 0;
            if (kind <= 0 || kind >= 0x400 || shown[kind]) {
                continue;
            }
            shown[kind] = true;
            *kGameScreen = kCityScreen; // what the window goes back to
            *core::site::At<int>(0x101d0b8) = x;
            *core::site::At<int>(0x101d0bc) = y;
            const auto open = core::site::Function<int(__cdecl *)()>(kInfoOpen);
            for (int i = 0; i < 10 && *kNotices > 0; ++i) {
                open();
            }
            open();
            core_log("emperor: smoke: the window of building %d, kind 0x%x, at %d, %d (screen 0x%02x)", building, kind, x, y,
                     *kGameScreen);
            return true;
        }
    }
    core_log("emperor: smoke: window_next: there are no more"); // the script goes on: how many there are depends on the city
    return true;
}

} // namespace

const char kActions[] =
    "win lose side_pause companies message_list preview_small preview_large preview_bronzeware preview_monument preview_kiln preview_none "
    "preview_laborers preview_masons preview_palace preview_farmhouse preview_crop "
    "colorblind_on colorblind_off save_load save_save save_delete save_export_check save_export_check_once "
    "leave_city box_ok box_yes_no box_ok_esc box_early_esc replay replay_menu display_options options_next pause_menu language_next "
    "message_next window_next";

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
    // The companies (or ships) the last drag selection chose: drag_select's list 0xa59a9c (+0x34) and its count 0xa5aa3c
    // (+0xfd4), which only drag_select_finish writes for a frame; a release without a frame leaves them.
    if (std::strcmp(name, "companies") == 0) {
        const int n = *core::site::At<int>(0xa5aa3c);
        const int *const list = core::site::At<int>(0xa59a9c);
        core_log("emperor: smoke: companies: %d chosen (first %d, %d, %d); zoom %d%%", n, n > 0 ? list[0] : 0,
                 n > 1 ? list[1] : 0, n > 2 ? list[2] : 0, core::scroll::zoom::Percent());
        return true;
    }
    if (std::strcmp(name, "message_next") == 0) {
        return NextMessage(why, size);
    }
    if (std::strcmp(name, "window_next") == 0) {
        return NextWindow(why, size);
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
    // box_ok_esc, box_early_esc: answered by Esc from a timer the box's own loop runs; the first Esc of box_early_esc is due
    // before the box opens, so it comes before the box is drawn, and a second one follows.
    if (std::strcmp(name, "box_ok_esc") == 0 || std::strcmp(name, "box_early_esc") == 0) {
        const bool early = std::strcmp(name, "box_early_esc") == 0;
        SetTimer(nullptr, 0, 1500, &EscTimer);
        if (early) {
            SetTimer(nullptr, 0, USER_TIMER_MINIMUM, &EscTimer);
            Sleep(100);
        }
    }
    if (std::strcmp(name, "box_ok") == 0 || std::strcmp(name, "box_yes_no") == 0 ||
        std::strcmp(name, "box_ok_esc") == 0 || std::strcmp(name, "box_early_esc") == 0) {
        const int buttons = std::strncmp(name, "box_ok", 6) == 0 ? 0 : 4;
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
// A table's records have fixed places, and a button is there only when its flag is set (the drawing, 0x50b71a to
// 0x50be2a, and the handlers, 0x4a41e0 to 0x4a4540, test the same bits): a message with "Postpone" and "Decline" has no
// first record, so the click goes to the first record whose button is there.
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

// The first record of the table (as MessageTable gives it) whose button these flags show; the first one when none of the
// flags known here is set. An enemy at the gates is the exception: its first button surrenders the city, which ends the
// game a few days later, so the last one, to fight, is taken when it is there.
int MessageButtonIndex(std::uintptr_t table, int flags)
{
    struct Row {
        std::uintptr_t table;
        int shown[3]; // each record's flags
    };
    static constexpr Row kRows[] = {
        {0x853a10, {0x4 | 0xe00 | 0x30000, 0x2, 0x1}},
        {0x853a68, {0x1000 | 0x4000, 0x2000 | 0x8000, 0}},
        {0x853aa0, {0x10, 0x8, 0x20}},
        {0x853af8, {0x40, 0x80, 0x100}},
    };
    if (table == 0x853aa0 && (flags & 0x20) != 0) {
        return 2;
    }
    for (const Row &row : kRows) {
        for (int i = 0; row.table == table && i < 3; ++i) {
            if ((flags & row.shown[i]) != 0) {
                return i;
            }
        }
    }
    return 0;
}
constexpr std::uintptr_t kMessageButtonSize = 28;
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
    const int button = MessageButtonIndex(table, flags);
    // The button: x1, y1, x2, y2.
    const short *r = core::site::At<short>(table + static_cast<std::uintptr_t>(button) * kMessageButtonSize);
    *x = *kMessageRowX + (r[0] + r[2]) / 2; // its middle
    *y = *kMessageRowY + (r[1] + r[3]) / 2;
    static int logged = 0;
    if (logged < 3) {
        ++logged;
        core_log("emperor: smoke: a message with a button row at (%d, %d), table 0x%x, button %d (%d, %d)-(%d, %d): "
                 "its middle (%ld, %ld) (flags 0x%x, row flag %d, topic %d, category %d)", *kMessageRowX,
                 *kMessageRowY, static_cast<unsigned>(table), button, r[0], r[1], r[2], r[3], *x, *y, flags, *kMessageHasRow,
                 topic, category);
    }
    return true;
}

} // namespace emperor::smoke
