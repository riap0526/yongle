// The main menu's Multiplayer Scenarios button: see mp_entry.h.
//
// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e), read from the disassembly; calling conventions checked by
// disassembly:
//   - The main menu (class FirstModeDlg, built again each time the menu shows) draws its six buttons in one loop in
//     main_menu_draw 0x4ec160: lang_text_draw_centered 0x528890 (__cdecl; group, id, x, y, width, font, 0; ret) at
//     0x4ec27a with group 30, the button's text id and the font image_get_id(0x1e14) (white, large) for all six.
//     0x1e19 is the same size in red.
//   - Its buttons are the table 0x84f9a8 (6 entries of 0x1c bytes, in .data); entry 1 (0x84f9c4) is Multiplayer
//     Scenarios, text id 2, parameter 1. Each entry's left-click handler (+8) is 0x4fa430 (__cdecl, no arguments,
//     ret): it stores the parameter (0x10c6f60) in the open dialog's +0x24, which main_menu_click 0x4ec2b0 then
//     switches on (1: the multiplayer lobby). A click on a button ends the menu's loop whatever its handler does;
//     with +0x24 left at -1 main_menu_click takes its default (nothing) and the menu is built again.
//   - The handler runs from button_table_click 0x44a710 on the left button's release, and only for the entry that
//     was pressed (0xa59a58, cleared at 0x44a78a before the handler is called). The game's box (modal_dialog_run
//     0x5bfe60) takes its OK through the same function with its own table (0x85e900), so its OK also fires on the
//     release: when the box closes the button is up and the menu sees no new press or release.
#include "games/emperor/mp_entry.h"

#include "core/diag/guard.h"
#include "core/log.h"
#include "games/emperor/game_menu.h"
#include "games/emperor/options_text.h"
#include "games/emperor/site.h"

#include <cstring>

namespace emperor::mp_entry {
namespace {

namespace ot = emperor::options_text;
using core::site::At;

// push ecx; push 0x1e; call lang_text_draw_centered (rel32 0x3c611 from 0x4ec27f).
const Site kDrawCall{"main_menu_draw_text_call", 0x4ec277, {0x51, 0x6a, 0x1e, 0xe8, 0x11, 0xc6, 0x03, 0x00}};
constexpr DWORD kCallAt = 0x4ec27a;
constexpr DWORD kTextCentred = 0x528890;
using TextCentred_fn = int(__cdecl *)(int group, int id, int x, int y, int width, int font, int z);

// image_get_id 0x408170: __thiscall on the image table 0x1c42130, (group), ret 4.
const Site kImageGetId{"image_get_id", 0x408170, {0x56, 0x57, 0x8b, 0x7c, 0x24, 0x0c, 0x8b, 0xc7}};
constexpr DWORD kImages = 0x1c42130;
using ImageGetId_fn = int(__thiscall *)(void *, int);
constexpr int kWhiteFont = 0x1e14, kRedFont = 0x1e19;

// The button: its rectangle (154, 282)-(346, 307) as shorts, then the left-click handler at +8 and its parameter at
// +0x14; its text id in the menu's text table 0x84fa50 (one int per button).
constexpr DWORD kButton = 0x84f9c4;
const BYTE kButtonRect[8] = {0x9a, 0x00, 0x1a, 0x01, 0x5a, 0x01, 0x33, 0x01};
constexpr DWORD kButtonHandler = kButton + 8, kButtonParam = kButton + 0x14;
constexpr DWORD kButtonTextId = 0x84fa50 + 4;
constexpr DWORD kSelect = 0x4fa430; // the game's handler: the parameter into the open dialog
using Void_fn = void(__cdecl *)();
constexpr int kTextGroup = 30, kMultiplayerId = 2, kMultiplayerParam = 1;

const Var<char> kGameScreen{0x10de045};
const Var<char> kRedrawAll{0x10de036}; // the screen is drawn again (the main menu sets it when it is built)

core::diag::Feature g_feature{"main menu Multiplayer (games/emperor/mp_entry)"};
bool g_on = false; // both changes are in place

DWORD &Handler()
{
    return *At<DWORD>(kButtonHandler);
}

int ImageId(int group)
{
    return reinterpret_cast<ImageGetId_fn>(kImageGetId.address + g_imageShift)(
        reinterpret_cast<void *>(kImages + g_imageShift), group);
}

void CallSelect()
{
    reinterpret_cast<Void_fn>(kSelect + g_imageShift)();
}

void __cdecl Clicked();

// The button is the game's again: its handler back, the text white (the drawing call passes the font through).
void Off(const char *why)
{
    if (Handler() == reinterpret_cast<DWORD>(&Clicked)) {
        Handler() = kSelect; // the value the table held
    }
    g_on = false;
    core_log("multiplayer entry: off (%s); the main menu's Multiplayer is the game's again", why);
}

struct Font {
    int font;
};

void RedFont(void *p)
{
    Font &f = *static_cast<Font *>(p);
    if (f.font == ImageId(kWhiteFont)) { // only the menu's own white font is changed
        f.font = ImageId(kRedFont);
    }
}

int __cdecl MenuText(int group, int id, int x, int y, int width, int font, int z)
{
    Font f{font};
    if (g_on && group == kTextGroup && id == kMultiplayerId && core::diag::Enabled(g_feature)) {
        if (!core::diag::Guarded(g_feature, &RedFont, &f)) {
            f.font = font;
            Off("an error while drawing the button");
        }
    }
    return reinterpret_cast<TextCentred_fn>(kTextCentred + g_imageShift)(group, id, x, y, width, f.font, z);
}

void ShowBox(void *)
{
    game_menu::OkBox(core::lang::Tr(ot::kMainMenuMultiplayerTitle), core::lang::Tr(ot::kMainMenuMultiplayerText));
}

// In place of the game's handler: the box, and the dialog's choice left as it is (-1), so the main menu does nothing
// and is shown again.
void __cdecl Clicked()
{
    if (!g_on || !core::diag::Enabled(g_feature)) {
        CallSelect(); // switched off meanwhile: the game's own click
        return;
    }
    core_log("multiplayer entry: clicked, not supported");
    core::diag::Restore undo;
    undo.Save(kGameScreen.ptr()); // the box sets screen 0x54 and puts it back; not if it is abandoned
    if (!core::diag::Guarded(g_feature, &ShowBox, nullptr, &undo)) {
        *kRedrawAll = 1;
        Off("an error in the notice box");
    }
}

} // namespace

bool Attach()
{
    const char *wrong = nullptr;
    if (!MatchesInCopy(kDrawCall)) {
        wrong = "the main menu's drawing call";
    }
    else if (!MatchesInCopy(kImageGetId)) {
        wrong = "image_get_id";
    }
    else if (std::memcmp(At<BYTE>(kButton), kButtonRect, sizeof(kButtonRect)) != 0 || Handler() != kSelect ||
             *At<int>(kButtonParam) != kMultiplayerParam) {
        wrong = "the main menu's button table";
    }
    else if (*At<int>(kButtonTextId) != kMultiplayerId) {
        wrong = "the main menu's text table";
    }
    else if (!game_menu::OkBoxMatches()) {
        wrong = "the game's notice box";
    }
    if (wrong) {
        core_log("multiplayer entry: %s does not match; the main menu's Multiplayer stays as the game's", wrong);
        return false;
    }
    BYTE call[5] = {0xe8};
    const DWORD rel = reinterpret_cast<DWORD>(&MenuText) - (kCallAt + g_imageShift + 5);
    std::memcpy(call + 1, &rel, 4);
    if (!PatchCode(kCallAt + g_imageShift, call, sizeof(call))) {
        core_log("multiplayer entry: the drawing call could not be written; the main menu's Multiplayer stays as the "
                 "game's");
        return false;
    }
    Handler() = reinterpret_cast<DWORD>(&Clicked); // .data: writable as it is
    g_on = true;
    core_log("multiplayer entry: closed (red, a notice box)");
    return true;
}

bool Active()
{
    return g_on && core::diag::Enabled(g_feature);
}

} // namespace emperor::mp_entry
