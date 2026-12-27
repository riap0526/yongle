#include "games/emperor/options_entry.h"

#include "core/diag/guard.h"
#include "core/lang/convert.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/options/game_options.h"
#include "core/ui/dropdown_hit.h"
#include "core/ui/game_menu_layout.h"
#include "games/emperor/city_picture.h"
#include "games/emperor/game_menu.h"
#include "games/emperor/keys.h"
#include "games/emperor/options_text.h"
#include "games/emperor/options_window.h"
#include "games/emperor/site.h"

#include <algorithm>
#include <cstring>
#include <initializer_list>

// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e): the menus and the main menu's buttons read
// with a table reader, Ghidra and capstone; calling conventions checked by disassembly.
namespace emperor::options_entry {
namespace {

namespace ow = emperor::options_window;
namespace ot = emperor::options_text;

// lang_get_string(group, index) 0x5278b0 (__cdecl; ret): our texts for the menu items we add.
const Site kLangString{"lang_get_string", 0x5278b0, {0x8b, 0x44, 0x24, 0x04, 0x8b, 0x15, 0xcc, 0xd8}};
// menu_width(group) 0x535c70 (__cdecl; ret): the drop-down's width in 16-pixel tiles, measured once at start-up from
// the group's own texts (0x535bc0); the drop-down's drawing 0x449840 and its hit test 0x44a690 read it.
const Site kMenuWidth{"menu_width", 0x535c70, {0x8b, 0x44, 0x24, 0x04, 0x8b, 0x04, 0x85, 0x18}};
// dropdown_item_at(items, count, x, y) 0x44a690 (__cdecl; ret; its one caller 0x44a547 adds 0x10): the item under the
// cursor. Fixed in place by core/ui/dropdown_hit: its call of menu_width with the item's text number (push eax; call at
// 0x44a6c2) and the row's 15 pixels (add edi, 0x0f at 0x44a6e3). The open drop-down's Menu: 0xa59a48 (read by the
// drawing 0x449861 and the hit test's caller 0x44a530).
const Site kDropdownItemAt{"dropdown_item_at", 0x44a690, {0x8b, 0x44, 0x24, 0x08, 0x53, 0x55, 0xbd, 0x01}};
const Site kDropdownWidthCall{"dropdown_item_at_width_call", 0x44a6c2, {0x50, 0xe8, 0xa8, 0xb5, 0x0e, 0x00, 0x8b, 0x0d}};
const Site kDropdownRowHeight{"dropdown_item_at_row_height", 0x44a6e3, {0x83, 0xc7, 0x0f, 0x3b, 0xf8, 0x7f, 0x13, 0x8b}};
const Var<DWORD> kDropdownMenu{0xa59a48};
// main_menu_click 0x4ec2b0, "Visit Website" (button 3): ShowWindow(game, SW_MINIMIZE) at 0x4ec336 and
// ShellExecuteA(game, "open", lang(9, 10), ...) at 0x4ec35b, both call dword ptr [import]; the rest (the result, the
// menu object's 0x5034b0) is the same for every button and stays.
const Site kWebsiteMinimize{"main_menu_website_minimize", 0x4ec336, {0xff, 0x15, 0x80, 0x93, 0x7a, 0x00, 0x6a, 0x05}};
const Site kWebsiteOpen{"main_menu_website_open", 0x4ec35b, {0xff, 0x15, 0x5c, 0x93, 0x7a, 0x00, 0x8b, 0x4c}};

using Lang_fn = const char *(__cdecl *)(int group, int index);
using Width_fn = int(__cdecl *)(int group);
using core::ui::game_menu_layout::Handler_fn;
using ImageGetId_fn = int(__thiscall *)(void *, int);
using TextWidth_fn = int(__cdecl *)(const char *text, int font);
Lang_fn o_Lang = nullptr;
Width_fn o_Width = nullptr;

// The game's (checked by options_window, which is attached when we are).
const DWORD kImageGetId = 0x408170, kImages = 0x1c42130, kTextWidth = 0x527a80;
constexpr int kFontNormal = 0x1e14; // the drop-down's font (0x449840)

// The Options menu: group 2 of EmperorText.eng. Ours use text numbers the group does not have (it has 7).
constexpr int kOptionsGroup = 2, kTextGeneral = 20, kTextVideo = 21, kTextAudio = 22, kTextHotkeys = 23,
              kTextAutosave = 24, kTextDifficulty = 25, kTextAutoDefend = 26;
constexpr int kAutosaveOn = 4, kAutosaveOff = 5; // the game's "Autosave - ON" / "- OFF" (0x449460)
const Var<int> kAutosaveDisabled{0x10de15c};      // not 0: no autosave (shown as "Autosave - OFF")
constexpr int kMainMenuGroup = 30, kTextWebsite = 4; // the main menu's "Visit Website" (0x84fa50)
// The File menu: group 1 (19 texts); ours use numbers it does not have. The game's: 1 New game, 2 Replay mission,
// 3 Load, 4 Save, 5 Delete, 6 Exit game, 18 Proverbs.
constexpr int kFileGroup = 1, kTextLoad = 3, kTextSaveGame = 4, kTextDelete = 5,
              kTextExit = 6, kTextProverbs = 18;
constexpr int kTextCityShot = 40, kTextMinimapShot = 41, kTextReplayMap = 42, kTextExitToMainMenu = 43;
bool g_optionsOn = false, g_fileOn = false; // which of our menus are in
bool g_shotsOn = false, g_pauseMenuOn = false;     // the File menu's screenshots; its order and names as Augustus's
// The pause banner: group 13, string 2 "Game paused ('P' key continues)" (FUN_005b6b50 0x5b6ee9 -> 0x535f50 ->
// lang_text_draw_centered 0x528890 -> lang_set_current_text -> lang_get_string).
constexpr int kPauseGroup = 13, kTextPaused = 2;

// The game's dialogs, the fall-back when our window is not available: Speed, Display, Sound options; Autosave.
const DWORD kSpeedDialog = 0x402440, kDisplayDialog = 0x401ea0, kSoundDialog = 0x402030, kAutosaveToggle = 0x449460;

void __cdecl MenuGeneral()
{
    if (!ow::Open(ow::kPageGeneral, 0)) {
        reinterpret_cast<Handler_fn>(kSpeedDialog)();
    }
}
void __cdecl MenuVideo()
{
    if (!ow::Open(ow::kPageVideo, 0)) {
        reinterpret_cast<Handler_fn>(kDisplayDialog)();
    }
}
void __cdecl MenuAudio()
{
    if (!ow::Open(ow::kPageAudio, 0)) {
        reinterpret_cast<Handler_fn>(kSoundDialog)();
    }
}
const DWORD kMessagesDialog = 0x402690, kMessagesButtonHandler = 0x857efc;
void __cdecl MessagesButton()
{
    if (!ow::OpenCategory(ow::kPageGeneral, ot::kCategoryMessages)) {
        reinterpret_cast<Handler_fn>(kMessagesDialog)();
    }
}

void __cdecl MenuCityShot()
{
    emperor::city_picture::RequestCity(); // the menu has put the city screen back before calling (0x44a3c0)
}
void __cdecl MenuMinimapShot()
{
    emperor::city_picture::RequestMinimap();
}

void __cdecl MenuHotkeys()
{
    if (!ow::OpenHotkeys()) {
        core_log("options window: not available; the Options menu's Hotkeys does nothing"); // the game has none
    }
}

// Difficulty: our window's General > Difficulty (the game's own dialog was never reachable). The window not available
// or the rows switched off after a fault: nothing (logged).
void __cdecl MenuDifficulty()
{
    if (!core::options::game_options::DifficultyShown() || !ow::OpenCategory(ow::kPageGeneral, ot::kCategoryDifficulty)) {
        core_log("options window: the difficulty is not available now; the Options menu's Difficulty does nothing");
    }
}

// The drop-down stays open after its item when the item sets this (dropdown_input 0x44a3c0 clears it before calling
// the item, 0x44a4f9 reads it after; autosave_toggle 0x449460 sets it).
const Var<int> kDropdownKeepOpen{0xa59a40};

// Auto defend (the game's Auto Combat, which has no switch of its own): not while enemies are attacking. Switched, it
// keeps the drop-down open as Autosave does, so its ON / OFF text changes in front of the player; refused, the
// drop-down closes and the notice says why.
void __cdecl MenuAutoDefend()
{
    if (core::options::game_options::ToggleAutoDefend()) { // logs when it is off or refused
        *kDropdownKeepOpen = 1;
    }
}

const Var<BYTE> kAutoCombat{0x10de2e8}; // the game's Auto Combat (0 / 1): the item's ON / OFF

// A drop-down's item and a bar's menu (core/ui/game_menu_layout; Emperor's at 0x81e2a0 and 0x81e490): +8 is 1 for
// Autosave in the game's table (copied for our items that switch something; the drop-down stays open by
// kDropdownKeepOpen, not by it), +12 goes to button_param.
using core::ui::game_menu_layout::Menu;
using core::ui::game_menu_layout::MenuItem;

// Single player (0x81e2a0 had Display, Sound, Speed, Autosave, Messages): General Settings, Video, Audio, Hotkeys,
// Difficulty, Autosave, Auto defend (as Pericles's order; the two only when the game's difficulty functions matched,
// MakeItems); the modes without Autosave (0x81e2f0, multiplayer: no difficulty or auto defend either).
MenuItem g_items[7];
int g_itemCount = 0;

void MakeItems()
{
    const bool difficulty = core::options::game_options::DifficultyAttached();
    int n = 0;
    g_items[n++] = {0, kTextGeneral, &MenuGeneral, 0, 0};
    g_items[n++] = {0, kTextVideo, &MenuVideo, 0, 0};
    g_items[n++] = {0, kTextAudio, &MenuAudio, 0, 0};
    g_items[n++] = {0, kTextHotkeys, &MenuHotkeys, 0, 0};
    if (difficulty) {
        g_items[n++] = {0, kTextDifficulty, &MenuDifficulty, 0, 0};
    }
    g_items[n++] = {0, kTextAutosave, reinterpret_cast<Handler_fn>(kAutosaveToggle), 1, 0};
    if (difficulty) {
        g_items[n++] = {0, kTextAutoDefend, &MenuAutoDefend, 1, 0};
    }
    for (int k = 0; k < n; ++k) {
        g_items[k].y = static_cast<short>(20 * k);
    }
    g_itemCount = n;
}
MenuItem g_itemsNoAutosave[] = {
    {0, kTextGeneral, &MenuGeneral, 0, 0},
    {20, kTextVideo, &MenuVideo, 0, 0},
    {40, kTextAudio, &MenuAudio, 0, 0},
    {60, kTextHotkeys, &MenuHotkeys, 0, 0},
};
// The File menu: the game's items (0x81e0b0: 6; 0x81e110: 7, with Proverbs) copied at Attach. We add our two
// screenshots after Save game. It is ordered as Augustus's: Replay map, Load, Save,
// (screenshots), Delete, (Proverbs), Exit to main menu (the game's New game), Exit game; Replay map, Exit to main
// menu and Exit game are ours (games/emperor/game_menu: our confirmations, Esc answers No). Every item 20 pixels below
// the one before. Returns the number of items.
const DWORD kFileItems6 = 0x81e0b0, kFileItems7 = 0x81e110;
MenuItem g_file6[9], g_file7[10];

int MakeFileMenu(const MenuItem *game, int count, MenuItem *out)
{
    int n = 0;
    auto shots = [&] {
        if (g_shotsOn) {
            out[n++] = MenuItem{0, kTextCityShot, &MenuCityShot, 0, 0};
            out[n++] = MenuItem{0, kTextMinimapShot, &MenuMinimapShot, 0, 0};
        }
    };
    if (!g_pauseMenuOn) {
        for (int k = 0; k < count; ++k) {
            out[n++] = game[k];
            if (game[k].text == kTextSaveGame) {
                shots();
            }
        }
    }
    else {
        auto copy = [&](int text) {
            for (int k = 0; k < count; ++k) {
                if (game[k].text == text) {
                    out[n++] = game[k];
                }
            }
        };
        out[n++] = MenuItem{0, kTextReplayMap, &emperor::game_menu::MenuReplay, 0, 0};
        copy(kTextLoad);
        copy(kTextSaveGame);
        shots();
        copy(kTextDelete);
        copy(kTextProverbs);
        out[n++] = MenuItem{0, kTextExitToMainMenu, &emperor::game_menu::MenuMainMenu, 0, 0};
        out[n++] = MenuItem{0, kTextExit, &emperor::game_menu::MenuExit, 0, 0};
    }
    for (int k = 0; k < n; ++k) {
        out[k].y = static_cast<short>(20 * k);
    }
    return n;
}

const DWORD kBars[] = {0x81e480, 0x81e4b0, 0x81e4e0, 0x81e510, 0x81e540, 0x81e570}; // menu_bar_select 0x449590
const DWORD kItemsSingle = 0x81e2a0, kItemsOther = 0x81e2f0;

// One of our texts for the game, which holds on to it while a menu is open.
const char *Kept(const core::lang::Str &text)
{
    return core::lang::KeptForGame(core::lang::Tr(text));
}

// A text's width in the pause banner's font (0x5b6ecf), the drop-down's.
int BannerWidth(const char *text)
{
    const int font = reinterpret_cast<ImageGetId_fn>(kImageGetId + g_imageShift)(
        reinterpret_cast<void *>(kImages + g_imageShift), kFontNormal);
    return reinterpret_cast<TextWidth_fn>(kTextWidth + g_imageShift)(core::lang::ForGame(text).Get(), font);
}

core::diag::Feature g_banner{"pause banner keys (games/emperor/options_entry)"};

const char *__cdecl Lang_detour(int group, int index)
{
    if (group == kPauseGroup && index == kTextPaused && core::diag::Enabled(g_banner)) { // the player's pause keys
        const char *t = nullptr;
        if (!core::diag::Guarded(g_banner,
                                 [](void *p) { *static_cast<const char **>(p) = emperor::keys::PauseText(&BannerWidth); },
                                 &t)) {
            core_log("keys: the pause banner shows the game's own text from now on (an error)");
        }
        else if (t) {
            return t;
        }
    }
    if (g_fileOn && group == kFileGroup && index >= kTextCityShot && index <= kTextExitToMainMenu) {
        switch (index) {
        case kTextCityShot: return Kept(ot::kMenuCityScreenshot);
        case kTextMinimapShot: return Kept(ot::kMenuMinimapScreenshot);
        case kTextReplayMap: return Kept(ot::kMenuReplayMap);
        default: return Kept(ot::kMenuExitToMainMenu);
        }
    }
    if (g_optionsOn && group == kOptionsGroup && index >= kTextGeneral) {
        switch (index) {
        case kTextGeneral: return Kept(ot::kMenuGeneral);
        case kTextVideo: return Kept(ot::kMenuVideo);
        case kTextAudio: return Kept(ot::kMenuAudio);
        case kTextHotkeys: return Kept(ot::kMenuHotkeys);
        case kTextAutosave: return o_Lang(group, *kAutosaveDisabled != 0 ? kAutosaveOff : kAutosaveOn);
        case kTextDifficulty: return Kept(ot::kMenuDifficulty);
        case kTextAutoDefend: return Kept(*kAutoCombat != 0 ? ot::kMenuAutoDefendOn : ot::kMenuAutoDefendOff);
        default: break;
        }
    }
    if (g_optionsOn && group == kMainMenuGroup && index == kTextWebsite) {
        return Kept(ot::kMainMenuOptions);
    }
    return o_Lang(group, index);
}

int g_ourWidth = 0, g_fileWidth = 0; // tiles, measured at the first drop-down (the fonts are loaded by then)

// The width in tiles of the widest text, as 0x535bc0 measures a group's own.
int Tiles(std::initializer_list<const char *> texts)
{
    const int font = reinterpret_cast<ImageGetId_fn>(kImageGetId)(reinterpret_cast<void *>(kImages), kFontNormal);
    int px = 1;
    for (const char *t : texts) {
        px = std::max(px, reinterpret_cast<TextWidth_fn>(kTextWidth)(t, font));
    }
    return px / 16 + 2;
}

int __cdecl Width_detour(int group)
{
    int w = o_Width(group);
    if (g_optionsOn && group == kOptionsGroup) {
        if (g_ourWidth == 0) {
            const bool difficulty = core::options::game_options::DifficultyAttached();
            g_ourWidth = Tiles({Kept(ot::kMenuGeneral), Kept(ot::kMenuVideo), Kept(ot::kMenuAudio), Kept(ot::kMenuHotkeys),
                                o_Lang(kOptionsGroup, kAutosaveOn), o_Lang(kOptionsGroup, kAutosaveOff),
                                difficulty ? Kept(ot::kMenuDifficulty) : "",
                                difficulty ? Kept(ot::kMenuAutoDefendOn) : "",
                                difficulty ? Kept(ot::kMenuAutoDefendOff) : ""});
        }
        return std::max(w, g_ourWidth);
    }
    if (g_fileOn && group == kFileGroup) {
        if (g_fileWidth == 0) {
            g_fileWidth = Tiles({g_shotsOn ? Kept(ot::kMenuCityScreenshot) : "",
                                 g_shotsOn ? Kept(ot::kMenuMinimapScreenshot) : "",
                                 g_pauseMenuOn ? Kept(ot::kMenuReplayMap) : "",
                                 g_pauseMenuOn ? Kept(ot::kMenuExitToMainMenu) : ""});
        }
        return std::max(w, g_fileWidth);
    }
    return w;
}

BOOL WINAPI KeepWindow(HWND, int)
{
    return TRUE; // "Visit Website" minimized the game before opening the browser
}

HINSTANCE WINAPI OpenOptions(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, INT)
{
    if (!ow::Open(ow::kPageGeneral, 0)) {
        core_log("options window: not available; the main menu's Options does nothing");
    }
    return reinterpret_cast<HINSTANCE>(33); // ShellExecute's success
}

// The Options menu, the main menu and the message list's button (the options window).
bool OptionsWanted()
{
    if (!ow::Available()) {
        core_log("options window: not available; the game's Options menu and main menu stay as they are");
        return false;
    }
    for (const Site *site : {&kWebsiteMinimize, &kWebsiteOpen}) {
        if (!Matches(*site)) {
            core_log("options window: %s at 0x%lx does not match; the game's Options menu and main menu stay",
                     site->name, site->address);
            return false;
        }
    }
    for (DWORD bar : kBars) {
        const Menu &m = *reinterpret_cast<const Menu *>(bar + sizeof(Menu)); // the bar's second menu: Options
        const DWORD items = reinterpret_cast<DWORD>(m.items);
        if (m.group != kOptionsGroup || !((items == kItemsSingle && m.count == 5) || (items == kItemsOther && m.count == 4))) {
            core_log("options window: the menu bar at 0x%lx is not as expected; the game's Options menu stays", bar);
            return false;
        }
    }
    return true;
}

void OptionsIn()
{
    MakeItems();
    for (DWORD bar : kBars) {
        Menu &m = *reinterpret_cast<Menu *>(bar + sizeof(Menu));
        const bool single = reinterpret_cast<DWORD>(m.items) == kItemsSingle;
        m.items = single ? g_items : g_itemsNoAutosave; // .data: writable as it is
        m.count = single ? g_itemCount : 4;
    }
    const bool mainMenu = CallTo(kWebsiteMinimize.address, reinterpret_cast<const void *>(&KeepWindow)) &&
                          CallTo(kWebsiteOpen.address, reinterpret_cast<const void *>(&OpenOptions));
    // The message list's "Click to change how messages are received" (messages_text_buttons 0x857ed8, button 1:
    // its left-click handler at +0x24 = 0x857efc is the game's Messages dialog 0x402690): our General > Messages.
    Handler_fn &messagesButton = *reinterpret_cast<Handler_fn *>(kMessagesButtonHandler);
    const bool messages = reinterpret_cast<DWORD>(messagesButton) == kMessagesDialog;
    if (messages) {
        messagesButton = &MessagesButton; // .data
    }
    else {
        core_log("options window: the message list's button is not as expected; it opens the game's Messages");
    }
    core_log("options window: the game's Options menu opens it (General Settings, Video, Audio, Hotkeys; %s); the main "
             "menu's Visit Website is Options%s",
             g_itemCount == 7 ? "in single player Difficulty opens General > Difficulty, Autosave as the game's, Auto "
                                "defend not while enemies attack"
                              : "Autosave as the game's",
             mainMenu ? "" : " (not changed: the code could not be written)");
    if (messages) {
        core_log("options window: the message list's button opens it at General > Messages");
    }
}

// The File menu's screenshot items (0.2.0 item 6): when the screenshots are there,
// in the single-player File menus (0x81e0b0, 0x81e110; the other bars' File menus, e.g. multiplayer, stay).
bool IsSinglePlayerFile(const Menu &m)
{
    const DWORD items = reinterpret_cast<DWORD>(m.items);
    return m.group == kFileGroup && ((items == kFileItems6 && m.count == 6) || (items == kFileItems7 && m.count == 7));
}

bool FileWanted()
{
    g_shotsOn = emperor::city_picture::Available();
    g_pauseMenuOn = emperor::game_menu::Available();
    if (!g_shotsOn) {
        core_log("file menu: the screenshots are not available");
    }
    if (!g_pauseMenuOn) {
        core_log("file menu: the pause menu's confirmations are not available; the game's New game, Replay mission "
                 "and Exit game stay");
    }
    if (!g_shotsOn && !g_pauseMenuOn) {
        core_log("file menu: nothing to change; the game's File menu stays");
        return false;
    }
    int found = 0;
    for (DWORD bar : kBars) {
        found += IsSinglePlayerFile(*reinterpret_cast<const Menu *>(bar)) ? 1 : 0; // the bar's first menu: File
    }
    if (found == 0) {
        core_log("file menu: no File menu as expected; the game's File menu stays");
        return false;
    }
    return true;
}

void FileIn()
{
    const int n6 = MakeFileMenu(reinterpret_cast<const MenuItem *>(kFileItems6), 6, g_file6);
    const int n7 = MakeFileMenu(reinterpret_cast<const MenuItem *>(kFileItems7), 7, g_file7);
    int changed = 0;
    for (DWORD bar : kBars) {
        Menu &m = *reinterpret_cast<Menu *>(bar);
        if (!IsSinglePlayerFile(m)) {
            continue;
        }
        const bool seven = reinterpret_cast<DWORD>(m.items) == kFileItems7;
        m.items = seven ? g_file7 : g_file6;
        m.count = seven ? n7 : n6;
        ++changed;
    }
    core_log("file menu: %s%s (%d menu bar(s))",
             g_pauseMenuOn ? "Replay map, Load, Save, Delete, Exit to main menu, Exit game (ours: Replay map, Exit to main "
                      "menu, Exit game)" : "the game's items",
             g_shotsOn ? "; Save city screenshot and Save minimap screenshot after Save game" : "", changed);
}

} // namespace

int SingleItemsForTest(const core::ui::game_menu_layout::MenuItem **items)
{
    MakeItems();
    *items = g_items;
    return g_itemCount;
}

const char *BannerForTest(const char *(__cdecl *original)(int group, int index))
{
    const Lang_fn saved = o_Lang;
    o_Lang = original;
    const char *t = Lang_detour(kPauseGroup, kTextPaused);
    o_Lang = saved;
    return t;
}

const char *MenuTextForTest(int index, const char *(__cdecl *original)(int group, int index))
{
    Lang_fn saved = o_Lang;
    const bool on = g_optionsOn;
    o_Lang = original;
    g_optionsOn = true;
    const char *t = Lang_detour(kOptionsGroup, index);
    o_Lang = saved;
    g_optionsOn = on;
    return t;
}

void TextsChanged()
{
    g_ourWidth = g_fileWidth = 0;
}

bool Attach()
{
    // The game's own fault, fixed whether our menus are in or not.
    core::ui::dropdown_hit::Install(core::ui::dropdown_hit::DropdownGame{
        "menus", kDropdownItemAt, kDropdownWidthCall, kDropdownRowHeight, kMenuWidth, kDropdownMenu});
    for (const Site *site : {&kLangString, &kMenuWidth}) {
        if (!Matches(*site)) {
            core_log("menus: %s at 0x%lx does not match; the game's menus stay as they are", site->name, site->address);
            return false;
        }
    }
    const bool options = OptionsWanted(), file = FileWanted();
    if (!options && !file) {
        return false;
    }
    if (!Install(kLangString, &Lang_detour, o_Lang) || !Install(kMenuWidth, &Width_detour, o_Width)) {
        core_log("menus: the menu texts could not be hooked; the game's menus stay as they are");
        return false;
    }
    g_optionsOn = options;
    g_fileOn = file;
    if (options) {
        OptionsIn();
    }
    if (file) {
        FileIn();
    }
    return options;
}

} // namespace emperor::options_entry
