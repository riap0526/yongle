// Esc and the pause menu (0.2.0): see game_menu.h.
//
// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e): the game's menus and dialogs read from the disassembly; calling conventions
// checked by disassembly.
#include "games/emperor/game_menu.h"

#include "core/diag/guard.h"
#include "core/hook/hook.h"
#include "core/lang/convert.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/options/named_text.h"
#include "core/options/pause_menu.h"
#include "core/options/replay.h"
#include "core/options/save_host.h"
#include "core/ui/map_right_click.h"
#include "games/emperor/options_text.h"
#include "games/emperor/options_window.h"
#include "games/emperor/save_window.h"
#include "games/emperor/site.h"
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace emperor::game_menu {
namespace {

namespace ot = emperor::options_text;
namespace pm = core::options::pause_menu;
using core::lang::ForGame;
using core::lang::Tr;

// modal_dialog_run 0x5bfe60: __cdecl(title, text, buttons), returns 6 for Yes with buttons 4 (Yes / No); runs its own
// message loop (game_screen 0x54 meanwhile).
const Site kModalDialog{"modal_dialog_run", 0x5bfe60, {0x83, 0xec, 0x20, 0x53, 0x33, 0xc0, 0xa0, 0x45}};
using ModalDialog_fn = int(__cdecl *)(const char *title, const char *text, int buttons);
constexpr int kYesNo = 4, kYes = 6;
// Buttons 0: one OK (modal_dialog_draw 0x5bfa00 takes 0 as its single-button layout, the game's text 18 / 3).
constexpr int kOkOnly = 0;
// modal_dialog_draw's call of text_draw_centered 0x5282a0 (__cdecl(text, x, y, width, font, color, flag), ret) for the
// text.
const Site kBoxTextCall{"modal_dialog_draw: the text", 0x5bfc4f, {0xe8, 0x4c, 0x86, 0xf6, 0xff, 0x8b, 0x4c, 0x24}};
const Site kTextCentered{"text_draw_centered", 0x5282a0, {0x8a, 0x44, 0x24, 0x1c, 0x84, 0xc0, 0x74, 0x12}};
using TextCentered_fn = void(__cdecl *)(const char *, int, int, int, int, int, int);
// For a text of several lines the box is made higher, and only for that drawing of it: the one call of modal_dialog_draw
// (__cdecl(title, text, buttons), returns the button, ret), in that its call of panel_draw 0x5363f0 (__cdecl(x, y,
// columns, rows, offset x, offset y), ret) and where it works out the buttons' top from the box's, in edi:
// lea ebx, [edi + 0x46]; mov eax, 0x55555556 (the flags of the compare before them are used after them).
const Site kBoxDrawCall{"modal_dialog_run: the drawing", 0x5bfe2d, {0xe8, 0xce, 0xfb, 0xff, 0xff, 0x8b, 0xf0, 0xe8}};
const Site kBoxDraw{"modal_dialog_draw", 0x5bfa00, {0x83, 0xec, 0x20, 0xa1, 0x1c, 0xe0, 0x0d, 0x01}};
const Site kBoxPanelCall{"modal_dialog_draw: the panel", 0x5bfac4, {0xe8, 0x27, 0x69, 0xf7, 0xff, 0x8b, 0x15, 0x10}};
const Site kPanelDraw{"panel_draw", 0x5363f0, {0x51, 0xa1, 0x1c, 0xf5, 0x15, 0x01, 0x85, 0xc0}};
const Site kBoxButtons{"modal_dialog_draw: the buttons' top", 0x5bfc5e, {0x8d, 0x5f, 0x46, 0xb8, 0x56, 0x55, 0x55, 0x55}};
using BoxDraw_fn = int(__cdecl *)(const char *, const char *, int);
using PanelDraw_fn = void(__cdecl *)(int, int, int, int, int, int);

// From the box's top: the first row below the line under the title, the one line's y, the buttons' top.
constexpr int kUnderTitle = 38, kTextTop = 48, kButtonsTop = 70, kPanelRow = 16;
constexpr int kLeastGap = 5; // free rows above and below the lines, at least

// count lines, step rows apart, of letters whose ink starts inkTop below the y they are drawn at and is inkHeight high:
// how many rows of the panel the box needs more, and the first line's place from the one line's, the free rows shared out.
struct Lines {
    int rows, first, step;
};
constexpr Lines PlaceLines(int count, int inkTop, int inkHeight, int step)
{
    const int block = (count - 1) * step + inkHeight;
    int rows = 0;
    while (kButtonsTop + rows * kPanelRow - kUnderTitle < block + 2 * kLeastGap) {
        ++rows;
    }
    const int gap = (kButtonsTop + rows * kPanelRow - kUnderTitle - block) / 2;
    return {rows, kUnderTitle + gap - inkTop - kTextTop, step};
}
constexpr Lines InGameFont(int count) // 0x1e14, at the game's own line height
{
    return PlaceLines(count, -3, 14, 16);
}
static_assert(InGameFont(2).rows == 1 && InGameFont(2).first == 2);
static_assert(InGameFont(3).rows == 2 && InGameFont(3).first == 2);
// What file_menu_leave_game 0x4493c0 calls after Yes: back to the main menu (or the campaign menu) / replay.
const Site kLeaveToMenu{"leave_to_main_menu", 0x401260, {0x53, 0xe8, 0x5a, 0x78, 0x00, 0x00, 0x8b, 0xc8}};
const Site kReplay{"replay_map", 0x42f500, {0x68, 0xea, 0xe2, 0x0d, 0x01, 0xe8, 0x36, 0x0a}};
// What a right click on the city calls (screen_handle_input 0x538842): drops the building tool, back to game_screen 1
// (from a selected company 0x48 or god 0x49); true when there was something to drop.
const Site kCityCancel{"city_cancel_tool", 0x404880, {0x53, 0xe8, 0x1a, 0x20, 0x0c, 0x00, 0x8a, 0x1d}};
// The China map's "return to the city" button (0x81d7e0, its handler 0x488510 jumps here): game_screen 1, drawn again.
const Site kMapToCity{"china_map_to_city", 0x406cc0, {0x83, 0x3d, 0x38, 0xec, 0x88, 0x00, 0x01, 0x75}};
using Void_fn = void(__cdecl *)();
using Bool_fn = bool(__cdecl *)();
// input_update_mouse 0x52b000 (__cdecl, no arguments): the buttons' edges of this pass; a pending right click of ours
// is added after it (right button released: 0x10de064).
const Site kInputMouse{"input_update_mouse", 0x52b000, {0x83, 0xec, 0x08, 0x8d, 0x44, 0x24, 0x00, 0x53}};
Void_fn o_InputMouse = nullptr;
// text_get_width(text, font) 0x527a80 (__cdecl) and image_get_id 0x408170 (__thiscall on the image table 0x1c42130,
// ret 4): what modal_dialog_draw 0x5bfa00 measures with. Its box is max(title in font 0x1e1c, text in font 0x1e14)
// + 20 pixels wide and each button a third of that [confirmed: Ghidra, 0x5bfa00].
const Site kTextWidth{"text_get_width", 0x527a80, {0x51, 0x53, 0x55, 0x56, 0x57, 0x68, 0x1c, 0x1e}};
using TextWidth_fn = int(__cdecl *)(const char *text, int font);
using ImageGetId_fn = int(__thiscall *)(void *, int);
const DWORD kImageGetId = 0x408170, kImages = 0x1c42130;
const Site kImageGetIdSite{"image_get_id", 0x408170, {0x56, 0x57, 0x8b, 0x7c, 0x24, 0x0c, 0x8b, 0xc7}};
constexpr int kTitleFont = 0x1e1c, kTextFont = 0x1e14;
// lang_get_string 0x5278b0 (__cdecl(group, index); hooked by options_entry, which passes the game's texts on).
const DWORD kLangString = 0x5278b0;
using Lang_fn = const char *(__cdecl *)(int group, int index);

const Var<char> kGameScreen{0x10de045};
const Var<char> kRightUp{0x10de064};        // the right button released in this input pass (the dialogs close)
// The China map's right click is 0x10de063 (pressed), not the release (0x489d20): its selection is let go here directly.
const Var<int> kMapSelected{0xc5d0d8};      // the China map's selected city or army (0: none)
const Var<int> kMapSelected2{0x82b7cc};     // ... its second selection (-1: none)
const Var<char> kQuit{0x10c7205};           // the game ends
const Var<char> kRedrawAll{0x10de036};      // the screen is drawn again
const Var<char> kModalSeen{0x10de073};      // cleared after each confirmation (0x4770e7, 0x44940e)
const Var<char> kModalDone{0x13f8090};      // modal_dialog_done
const Var<int> kModalChoice{0x13f8094};     // modal_dialog_choice
const Var<int> kModalButtons{0x13f8098};    // modal_dialog_buttons
const Var<int> kBuildType{0x88ebdc};        // the building tool (0: none)
const Var<int> kBuilding{0x88ebd8};         // a building being placed
const Var<int> kEditor{0x88ec38};           // 1: the map editor
const Var<int> kScreenWidth{0x10de01c};

core::diag::Feature g_feature{"Esc and the pause menu (games/emperor/game_menu)"};
bool g_attached = false;
bool g_rightClick = false; // a right click for the next input pass
// ButtonsFirstScreen: the input passes left with the mouse off the screen; the right click comes in the last of them,
// if the screen is still the one Esc was pressed on.
int g_awayPasses = 0;
int g_awayScreen = -1;
// The game's mouse (mouse_x / mouse_y in game pixels): only input_update_mouse writes them, at every pass (0x52b10d,
// 0x52b12f), so a position set after it lasts for that pass only. Far outside every button, without overflowing the
// hit tests' sums.
const Var<int> kMouseX{0x10de0a0}, kMouseY{0x10de09c};
// The China map's right click (core/ui/map_right_click). input_update_mouse clears both of the right button's edges at
// every pass and sets one when the button's state changed (0x52b155, 0x52b15b, 0x52b221, 0x52b230). The map (screen
// 0x14 only; the campaign map is 0x34, the editor's 0x15) reads the press (0x48a076: its selection let go); the city
// reads the release (0x538842: the tool dropped, else the information window).
const Var<unsigned char> kScreen{0x10de045};
const Var<char> kRightDown{0x10de063};
const Var<int> kSidebarX{0x13f8e0c}, kDdHeight{0x10de004};
constexpr unsigned char kWorldMap = 0x14;
constexpr int kTopBarH = 0x28;
constexpr int kMouseAway = -10000;
// Two passes for the button's count (2) to run out, the right click in the third.
constexpr int kAwayPasses = 3;

const char *Lang(int group, int index)
{
    const char *t = reinterpret_cast<Lang_fn>(kLangString + g_imageShift)(group, index);
    return t ? t : "";
}

// The same as UTF-8, to go with our texts.
std::string Words(int group, int index)
{
    return core::lang::FromGameFile(Lang(group, index));
}

// Screens that close (or step back) with a right click: the dialogs and pop-ups over the city and the map
// (the function below lists them): Esc does the same.
bool RightClickScreen(int s)
{
    switch (s) {
    case 0x03: case 0x05: case 0x06: case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d:
    case 0x0e: case 0x0f: case 0x11: case 0x16: case 0x19: case 0x1a: case 0x1c: case 0x1d: case 0x1e:
    case 0x21: case 0x23: case 0x2a: case 0x2d: case 0x3b: case 0x3f: case 0x45: case 0x51: case 0x52: case 0x55:
        return true;
    default:
        return false;
    }
}

// The dialogs whose input lets the buttons under the mouse take a right click before the dialog closes with it
// (screen_handle_input 0x538160): the sidebar's dialogs 0x07 (the sidebar's buttons first, 0x449e70: a right click on
// one opens its help), the message list 0x11 (messages_input 0x549ad0) and the message box 0x3f (0x44a930). Each closes
// with a right click wherever the mouse is when no button takes it, so Esc's right click comes with the mouse off the
// screen: it closes the dialog and opens no help. The buttons' function 0x449e70 keeps a button under the mouse for one
// more call after the mouse leaves it (+0x1a: set to 2 while the mouse is on it, one less at each call, the button's
// actions while it is not 0), so the mouse is off the screen for kAwayPasses passes before the right click.
bool ButtonsFirstScreen(int s)
{
    return s == 0x07 || s == 0x11 || s == 0x3f;
}

// The menu screens that go back a step with a right click (released, 0x10de064), as Augustus' menus do with Esc:
// tutorials 0x02 (0x5edbc0), choose a campaign 0x1f, choose an emperor 0x2f (0x5a6df0), the emperor's campaigns 0x30
// (0x5165e0 -> screen_enter_registry), the mission intro 0x35, mission choice and briefing 0x3d (0x4472d0), high
// scores 0x53 (0x50b150 -> the main menu) [confirmed: Ghidra, screen_handle_input 0x538160 and those functions;
// 0x1f and 0x35 go through objects' virtual functions, not followed]. Not the victory and defeat screens (0x43, 0x33:
// a right click there moves on to the next mission): Esc does nothing there (NoEscScreen).
bool MenuBackScreen(int s)
{
    switch (s) {
    case 0x02: case 0x1f: case 0x2f: case 0x30: case 0x35: case 0x3d: case 0x53:
        return true;
    default:
        return false;
    }
}

// The screens where Esc does nothing (as in Pericles: not the game's question, not back either,
// as the mission intro): the timed full-screen picture 0x04, the mission summary 0x17, defeat 0x33, the score 0x42,
// victory 0x43, and the score details 0x59 (the score button of the victory dialog; goals_input 0x55d610 keeps 0x43
// and 0x59 from going back to the city on a right click). Their right click moves on (the next mission) or does
// nothing, so no right click is added either. The videos (0x4a) are the game's: Esc skips them.
bool NoEscScreen(int s)
{
    return s == 0x04 || s == 0x17 || s == 0x33 || s == 0x42 || s == 0x43 || s == 0x59;
}

int TextWidth(const char *text, int fontGroup);
int TitleWidth(const char *text);
int TextFontWidth(const char *text);

// modal_dialog_draw 0x5bfa00: the title centred in the box's width from x + 16, the text in the width - 10 from x + 10
// (core/options/pause_menu LayOutConfirm puts both in the panel's middle, as Pericles does; with the game's own rule the
// title "Quit" stood right of the middle).
const pm::ConfirmBox &Box()
{
    static const pm::ConfirmBox box(16, 10, &TitleWidth, &TitleWidth, &TextFontWidth);
    return box;
}

// minWidth: the box at least this wide (the text's measure; 0: as its texts make it).
bool Confirm(std::string title, std::string text, int minWidth = 0)
{
    pm::LayOutConfirm(Box(), &title, &text, minWidth);
    const int r = Function<ModalDialog_fn>(kModalDialog)(ForGame(title.c_str()).Get(), ForGame(text.c_str()).Get(),
                                                         kYesNo);
    *kModalSeen = 0;
    return r == kYes;
}

void ReplayNow()
{
    Function<Void_fn>(kReplay)();
}

void LeaveNow()
{
    Function<Void_fn>(kLeaveToMenu)();
}

core::options::replay::ReplayGame::Check_fn g_replayCheck = nullptr;

// One OK button; a file's name in the text is cut when the screen is too narrow for it.
void NamedBox(const char *title0, const core::options::NamedText &named)
{
    std::string title = title0, text;
    pm::FitText(Box(), &title, named, *kScreenWidth, &text);
    Function<ModalDialog_fn>(kModalDialog)(ForGame(title.c_str()).Get(), ForGame(text.c_str()).Get(), kOkOnly);
    *kModalSeen = 0; // the mouse buttons' state, cleared as the game's own callers do after a box
}

// Answered No from the pause menu: the pause menu again (core/options/pause_menu).
void Replay(bool fromPause)
{
    // "Do you wish to leave the current game?"
    core::options::replay::Ask(
        core::options::replay::ReplayGame("game menu", options_text::kReplayCant, g_replayCheck, &NamedBox,
                                          [] { return Confirm(Tr(ot::kMenuReplayMap), Words(5, 129)); }, &ReplayNow),
        fromPause);
}

void MainMenu(bool fromPause)
{
    pm::AfterConfirm(Confirm(Tr(ot::kMenuExitToMainMenu), Words(5, 129)), fromPause, &LeaveNow, "game menu",
                     "back to the main menu");
}

int TextWidth(const char *text, int fontGroup)
{
    const int font = reinterpret_cast<ImageGetId_fn>(kImageGetId + g_imageShift)(
        reinterpret_cast<void *>(kImages + g_imageShift), fontGroup);
    return Function<TextWidth_fn>(kTextWidth)(ForGame(text).Get(), font);
}

int TitleWidth(const char *text)
{
    return TextWidth(text, kTitleFont);
}

int TextFontWidth(const char *text)
{
    return TextWidth(text, kTextFont);
}

void QuitNow()
{
    *kQuit = 1;
    *kRedrawAll = 1;
}

void Exit(bool fromPause)
{
    // Title "Quit", text "Leave Emperor?" (as Augustus has them; the game's own box at 0x4770bb has them the other way
    // round). The short title would make the box and its buttons small, so the box is at least as wide as the game's
    // own box: "Leave Emperor?" in the title font.
    const bool yes = Confirm(Words(5, 0), Words(5, 1), TextWidth(Words(5, 1).c_str(), kTitleFont));
    pm::AfterConfirm(yes, fromPause, &QuitNow, "game menu", "exit");
}

void RunPending(void *p)
{
    const Item item = *static_cast<const Item *>(p);
    switch (item) {
    case Item::Replay: Replay(true); break;
    case Item::MainMenu: MainMenu(true); break;
    case Item::Exit: Exit(true); break;
    // Our save window (or the game's dialog); closed, it brings the pause menu back.
    case Item::Load: core::options::save_host::FromPauseMenu(); emperor::save_window::MenuLoad(); break;
    case Item::Save: core::options::save_host::FromPauseMenu(); emperor::save_window::MenuSave(); break;
    case Item::Delete: core::options::save_host::FromPauseMenu(); emperor::save_window::MenuDelete(); break;
    }
}

struct EscCall {
    LPARAM lparam;
    bool handled;
};

void EscapeNow(void *p)
{
    EscCall &c = *static_cast<EscCall *>(p);
    const int s = static_cast<unsigned char>(*kGameScreen);
    if (s == 0x54) { // a confirmation: its last button (No / Cancel)
        const int n = *kModalButtons;
        if (n > 0 && (c.lparam & (1 << 30)) == 0) {
            *kModalChoice = n - 1;
            *kModalDone = 1;
        }
        c.handled = true;
        return;
    }
    if (c.lparam == 0 || *kEditor == 1) {
        return; // posted by the game (lParam 0), or the editor: the game's own Esc
    }
    if ((c.lparam & (1 << 30)) != 0) { // held: repeats do nothing more
        c.handled = s == 0 || s == 1 || s == 0x48 || s == 0x49 || s == 0x14 || RightClickScreen(s) ||
                    MenuBackScreen(s) || NoEscScreen(s);
        return;
    }
    if (NoEscScreen(s)) {
        c.handled = true; // nothing at all
        return;
    }
    if (s == 0) { // the main menu: the game quits at once; ours asks first (as Augustus does), the same box as Exit game
        c.handled = true;
        Exit(false);
        return;
    }
    if (MenuBackScreen(s)) {
        g_rightClick = true;
        c.handled = true;
        return;
    }
    if (s == 0x14) { // the China map: its selection let go as its right click does (0x489d20), else back to the city
        if (*kMapSelected != 0 || *kMapSelected2 != -1) {
            *kMapSelected = 0;
            *kMapSelected2 = -1;
            *kRedrawAll = 1;
        }
        else {
            Function<Void_fn>(kMapToCity)();
        }
        c.handled = true;
        return;
    }
    if (s == 1 || s == 0x48 || s == 0x49) {
        if (s != 1 || *kBuildType != 0 || *kBuilding != 0) {
            Function<Bool_fn>(kCityCancel)(); // as a right click: the tool dropped, the company or god let go
            c.handled = true;
            return;
        }
        c.handled = emperor::options_window::OpenPause();
        return;
    }
    if (RightClickScreen(s)) {
        if (ButtonsFirstScreen(s)) {
            g_awayPasses = kAwayPasses;
            g_awayScreen = s;
        }
        else {
            g_rightClick = true;
        }
        c.handled = true;
    }
}

const core::ui::map_right_click::Game &MapGame()
{
    static const core::ui::map_right_click::Game game(
        "emperor", kScreen, kWorldMap, kEditor, kRightDown, kRightUp, kMapSelected, kMapSelected2, kMouseX, kMouseY,
        kSidebarX, kDdHeight, kTopBarH, [] { Function<Void_fn>(kMapToCity)(); });
    return game;
}

void __cdecl InputMouse_detour()
{
    Original(o_InputMouse, kInputMouse)();
    core::ui::map_right_click::AfterMouse(); // before Esc's own right click below: that one is never the map's
    if (g_awayPasses > 0) {
        if (static_cast<unsigned char>(*kGameScreen) != g_awayScreen) { // the dialog went away meanwhile
            g_awayPasses = 0;
            return;
        }
        *kMouseX = kMouseAway;
        *kMouseY = kMouseAway;
        if (--g_awayPasses == 0) {
            *kRightUp = 1;
        }
        return;
    }
    if (g_rightClick) {
        g_rightClick = false;
        *kRightUp = 1;
    }
}

} // namespace

bool Attach()
{
    const Site *sites[] = {&kModalDialog, &kLeaveToMenu, &kReplay, &kCityCancel, &kInputMouse,
                           &kMapToCity, &kTextWidth};
    for (const Site *s : sites) {
        if (!Matches(*s)) {
            core_log("game menu: %s at 0x%lx does not match; Esc, the pause menu and the File menu stay the game's",
                     s->name, s->address);
            return false;
        }
    }
    if (!emperor::save_window::FileMenuMatches()) { // the pause menu's Load / Save / Delete call them
        core_log("game menu: the File menu's Load / Save / Delete do not match; Esc, the pause menu and the File menu "
                 "stay the game's");
        return false;
    }
    if (!emperor::options_window::Available()) {
        core_log("game menu: the options window is not available; Esc and the File menu stay the game's");
        return false;
    }
    if (!Install(kInputMouse, &InputMouse_detour, o_InputMouse)) {
        core_log("game menu: input_update_mouse could not be hooked; Esc and the File menu stay the game's");
        return false;
    }
    g_attached = true;
    core::ui::map_right_click::Attach(MapGame());
    core_log("game menu: Esc closes windows (as a right click), goes back on the menu screens (as a right click), "
             "asks before quitting on the main menu and opens the pause menu on the city screen; confirmations take "
             "Esc as No");
    return true;
}

void AttachMouseForTest()
{
    core::ui::map_right_click::AttachForTest(MapGame());
    g_attached = true;
}

void InputMouseForTest()
{
    InputMouse_detour();
}

bool OkBoxMatches()
{
    return MatchesInCopy(kModalDialog) && MatchesInCopy(kTextWidth) && MatchesInCopy(kImageGetIdSite);
}

// A text of several lines: the widest is given to the box, which takes its width from it; BoxText draws them all.
bool g_linesOn = false;
std::string g_sized;              // the line given to the box, as it is laid out
std::vector<std::string> g_lines; // all of them; empty: only that one
size_t g_sizedAt = 0;             // its place among them
int g_moreRows = 0; // of the box being drawn

bool HasLines(const char *text)
{
    return !g_lines.empty() && text == g_sized.c_str();
}

} // namespace emperor::game_menu

extern "C" {
int g_emperorBoxDown = 0; // the buttons of the box being drawn: this much lower

// edi: the box's top (from here on used for the buttons only), ebx: the buttons' top. No other register, no flag.
__attribute__((naked)) void emperor_box_buttons(void)
{
    __asm__ volatile("pushl %edx\n\t"
                     "movl _g_emperorBoxDown, %edx\n\t"
                     "leal (%edi,%edx), %edi\n\t"
                     "popl %edx\n\t"
                     "leal 0x46(%edi), %ebx\n\t"
                     "movl $0x55555556, %eax\n\t"
                     "ret\n\t");
}
}

namespace emperor::game_menu {

// Set at every drawing: one that ended in an error leaves nothing for the game's own boxes.
int __cdecl BoxDraw(const char *title, const char *text, int buttons)
{
    g_moreRows = HasLines(text) ? InGameFont(static_cast<int>(g_lines.size())).rows : 0;
    g_emperorBoxDown = g_moreRows * kPanelRow;
    const int r = Function<BoxDraw_fn>(kBoxDraw)(title, text, buttons);
    g_moreRows = g_emperorBoxDown = 0;
    return r;
}

void __cdecl BoxPanel(int x, int y, int columns, int rows, int offsetX, int offsetY)
{
    Function<PanelDraw_fn>(kPanelDraw)(x, y, columns, rows + g_moreRows, offsetX, offsetY);
}

void __cdecl BoxText(const char *text, int x, int y, int width, int font, int color, int flag)
{
    const auto draw = Function<TextCentered_fn>(kTextCentered);
    if (!HasLines(text)) {
        draw(text, x, y, width, font, color, flag);
        return;
    }
    const Lines at = InGameFont(static_cast<int>(g_lines.size()));
    for (size_t i = 0; i < g_lines.size(); ++i) {
        draw(i == g_sizedAt ? text : g_lines[i].c_str(), x, y + at.first + static_cast<int>(i) * at.step, width, font, color,
             flag);
    }
}

bool AttachLines()
{
    if (g_linesOn) {
        return true;
    }
    for (const Site *s : {&kBoxTextCall, &kBoxDrawCall, &kBoxDraw, &kBoxPanelCall, &kPanelDraw, &kBoxButtons}) {
        if (!MatchesInCopy(*s)) {
            return false;
        }
    }
    auto call = [](const Site &s, const void *target, size_t size) {
        BYTE code[8] = {0xe8, 0, 0, 0, 0, 0x90, 0x90, 0x90};
        const DWORD at = s.address + g_imageShift;
        const DWORD rel = reinterpret_cast<DWORD>(target) - (at + 5);
        std::memcpy(code + 1, &rel, 4);
        return PatchCode(at, code, size);
    };
    // Each does as the game does until there is a text of several lines, so one that fails leaves the others harmless.
    g_linesOn = call(kBoxDrawCall, reinterpret_cast<const void *>(&BoxDraw), 5) &&
                 call(kBoxPanelCall, reinterpret_cast<const void *>(&BoxPanel), 5) &&
                 call(kBoxButtons, reinterpret_cast<const void *>(&emperor_box_buttons), 8) &&
                 call(kBoxTextCall, reinterpret_cast<const void *>(&BoxText), 5);
    return g_linesOn;
}

void SetLinesForTest(bool on)
{
    g_linesOn = on;
}

void OkBox(const char *title0, const char *text0)
{
    std::string title = title0;
    g_lines.clear(); // also what a box that ended in an error left
    g_sizedAt = 0;
    std::string rest = text0;
    for (size_t end; (end = rest.find('\n')) != std::string::npos; rest.erase(0, end + 1)) {
        g_lines.push_back(rest.substr(0, end));
    }
    g_lines.push_back(rest);
    if (g_linesOn) {
        for (size_t i = 1; i < g_lines.size(); ++i) {
            if (TextFontWidth(g_lines[i].c_str()) > TextFontWidth(g_lines[g_sizedAt].c_str())) {
                g_sizedAt = i;
            }
        }
    }
    g_sized = g_lines[g_sizedAt];
    if (!g_linesOn || g_lines.size() == 1) {
        g_lines.clear();
    }
    pm::LayOutConfirm(Box(), &title, &g_sized, 0);
    // Measured and laid out as UTF-8; from here on in the game's bytes. The box is known by g_sized's own address
    // (HasLines), so that is what the game is given.
    g_sized = ForGame(std::string(g_sized).c_str()).Get();
    for (std::string &line : g_lines) {
        line = ForGame(std::string(line).c_str()).Get();
    }
    Function<ModalDialog_fn>(kModalDialog)(ForGame(title.c_str()).Get(), g_sized.c_str(), kOkOnly);
    g_lines.clear();
    *kModalSeen = 0; // the mouse buttons' state, cleared as the game's own callers do after a box
}

bool ShowMessage(const char *title, const core::options::NamedText &text)
{
    if (!Available()) {
        return false;
    }
    NamedBox(title, text);
    return true;
}

void SetReplayCheck(core::options::replay::ReplayGame::Check_fn check)
{
    g_replayCheck = check;
}

bool AskSaveOverMatches()
{
    return MatchesInCopy(kModalDialog);
}

bool AskSaveOver()
{
    // As file_dialog_confirm asks (0x401b1b..0x401b48): texts (5, 0x51) and (5, 0x52), Yes / No, as they are. The box
    // returns 0 or -1 when the game is being closed under it: only 6 is Yes.
    const int r = Function<ModalDialog_fn>(kModalDialog)(Lang(5, 0x51), Lang(5, 0x52), kYesNo);
    *kModalSeen = 0; // the mouse buttons' state, cleared as the game's own callers do after a box
    return r == kYes;
}

bool Available()
{
    return g_attached && core::diag::Enabled(g_feature);
}

bool Escape(LPARAM lparam)
{
    if (!Available()) {
        return false;
    }
    EscCall c{lparam, false};
    if (!core::diag::Guarded(g_feature, &EscapeNow, &c)) {
        g_rightClick = false;
        g_awayPasses = 0;
        pm::Close("an error in Esc"); // as Pericles': nothing of ours left open without its Esc
        core_log("game menu: off after an error; Esc is the game's own again");
        return false;
    }
    return c.handled;
}

bool OnLoop()
{
    int pending = 0;
    if (!pm::TakePending(&pending)) {
        return false;
    }
    Item item = static_cast<Item>(pending);
    if (!Available() || !core::diag::Guarded(g_feature, &RunPending, &item)) {
        core_log("game menu: the pause menu's item was not carried out (an error)");
    }
    return true;
}

void Request(Item item)
{
    pm::Request(static_cast<int>(item));
}

void __cdecl MenuReplay()
{
    if (!core::diag::Guarded(g_feature, [](void *) { Replay(false); }, nullptr)) {
        core_log("game menu: Replay map failed (an error)");
    }
}

void __cdecl MenuMainMenu()
{
    if (!core::diag::Guarded(g_feature, [](void *) { MainMenu(false); }, nullptr)) {
        core_log("game menu: Exit to main menu failed (an error)");
    }
}

void __cdecl MenuExit()
{
    if (!core::diag::Guarded(g_feature, [](void *) { Exit(false); }, nullptr)) {
        core_log("game menu: Exit game failed (an error)");
    }
}

} // namespace emperor::game_menu
