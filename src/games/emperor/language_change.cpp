// See language_change.h.
#include "games/emperor/language_change.h"

#include "core/lang/hooks.h"
#include "core/lang/originals.h"
#include "core/log.h"
#include "core/options/options_host.h"
#include "core/options/save_host.h"
#include "games/emperor/options_window.h"
#include "games/emperor/language.h"
#include "games/emperor/notice.h"
#include "games/emperor/options_entry.h"
#include "games/emperor/site.h"
#include "games/emperor/text_layout.h"

namespace emperor::language_change {
namespace {

// No arguments, ret: the width of each text group's drop-down. The game calls it once, at the start.
const Site kMenuWidths{"menu_popup_widths_init", 0x535bc0, {0x56, 0x57, 0x33, 0xff, 0xbe, 0x18, 0xd5, 0x15}};
// No arguments, ret: the width of the build submenus, from the longest name of a building, and with it the right edge of
// each line's button. The game calls it once, when it first asks where a part of the screen is (0x535b80).
const Site kBuildWidth{"build_submenu_width_init", 0x535bf0, {0x6a, 0x1c, 0xe8, 0x89, 0x00, 0x00, 0x00, 0x8b}};
bool g_widthsKnown = true, g_buildWidthKnown = true; // they are the functions we know

// The names among the game's texts that become a player's, and so a folder's: each a call of lang_set_current_text
// 0x527c80 (group, index), after which the text at 0x10c73c8 is copied.
// - The window for a new emperor (0x58f530): what its box starts with (341, 17), and a click in its list of historical
//   names (0x5822a0; 197 and 342, whose first texts are the titles above them).
const Site kFirstName{"the call for the name a new emperor starts with", 0x58f546, {0xe8, 0x35, 0x87, 0xf9, 0xff, 0x8b, 0x3d, 0xc8}};
const Site kHistoricalName{"the call for a historical name", 0x5822e9, {0xe8, 0x92, 0x59, 0xfa, 0xff, 0x8b, 0x3d, 0xc8}};
// - A click in the list of the screen that window took the place of (0x51; only a button nothing uses opens it).
const Site kClickedName{"the call for a name taken from the list", 0x40796d, {0xe8, 0x0e, 0x03, 0x12, 0x00, 0x8b, 0x3d, 0xc8}};
constexpr DWORD kSelectedText = 0x10c73c8;

const Var<unsigned char> kGameScreen{0x10de045};
const Var<char> kRedraw{0x10de036}; // screen_redraw
// A question of the game (modal_dialog_run keeps its texts while it is open) and its message and help window (lines and
// scrolling are counted for the text it was opened with).
constexpr unsigned char kQuestion = 0x54, kMessage = 0x05;

bool Ready()
{
    const unsigned char screen = *kGameScreen;
    return screen != kQuestion && screen != kMessage && !core::options::options_host::WindowOpen() &&
           !core::options::save_host::IsOpen();
}

void Rebuilt()
{
    using Void_fn = void(__cdecl *)();
    *kRedraw = 1; // first: also when something below fails
    text_layout::Apply();
    if (g_widthsKnown) {
        Function<Void_fn>(kMenuWidths)();
    }
    if (g_buildWidthKnown) {
        Function<Void_fn>(kBuildWidth)();
    }
    options_entry::TextsChanged();
    notice::CloseBoxes();
    options_window::TextsChanged();
}

// lang_load 0x52a930 reads the text file's start (0x1c bytes) and index (0x1f40) into one place, the messages' index
// (0x13898) into another, and the texts into two buffers it allocates.
const core::lang::change::Game kGame{language::Files(), "EmperorText.eng", "EmperorMM.eng", "Model\\EmperorEventmsg.txt",
                                     core::lang::change::Memory(0x10dd8cc, 0x10dd8d0, 0x10db898, 0x10c7600, 0xc7f698, 0x82d020),
                                     language::Names(), &Ready, &Rebuilt};

// dialog_frame (__thiscall without arguments, here as __fastcall with an edx nobody reads; ret): one pass of the loop in
// which the game's dialog objects run (0x4fa580, the only caller, until the dialog closes). The main menu is such an
// object, so the game's own loop does not turn again until one of the menu's buttons is clicked: a language chosen there is
// changed at the start of a pass of this loop. Not in the loops of the other dialogs, which may hold texts; there it waits
// for the game's loop.
const Site kDialogFrame{"dialog_frame", 0x4fa4b0, {0x83, 0xec, 0x1c, 0x33, 0xc0, 0x56, 0x8b, 0xf1}};
constexpr DWORD kMainMenu = 0x7b2aa0; // the main menu's table of functions, an object's first field
using DialogFrame_fn = void(__fastcall *)(void *dialog, void *);
DialogFrame_fn o_DialogFrame = nullptr;

void __fastcall DialogFrame_detour(void *dialog, void *)
{
    if (GameAddress(*static_cast<void *const *>(dialog)) == kMainMenu) {
        core::lang::change::OnLoop();
    }
    Original(o_DialogFrame, kDialogFrame)(dialog, nullptr);
}

const Detour kDetours[] = {{&kDialogFrame, reinterpret_cast<void *>(&DialogFrame_detour)}};

} // namespace

const Detour *Detours(int *count)
{
    *count = static_cast<int>(sizeof(kDetours) / sizeof(kDetours[0]));
    return kDetours;
}

void Attach()
{
    g_widthsKnown = Matches(kMenuWidths);
    if (!g_widthsKnown) {
        core_log("language: %s at 0x%lx does not match; the menus keep their widths when the language changes",
                 kMenuWidths.name, static_cast<unsigned long>(kMenuWidths.address));
    }
    g_buildWidthKnown = Matches(kBuildWidth);
    if (!g_buildWidthKnown) {
        core_log("language: %s at 0x%lx does not match; the build submenus keep their width when the language changes",
                 kBuildWidth.name, static_cast<unsigned long>(kBuildWidth.address));
    }
    core::lang::change::Attach(kGame);
    core::lang::originals::AttachName(kFirstName, kSelectedText);
    core::lang::originals::AttachName(kHistoricalName, kSelectedText);
    core::lang::originals::AttachName(kClickedName, kSelectedText);
    if (core::lang::hooks::WhyFixed()) {
        return; // no language to choose, or it cannot be changed: nothing of ours in the main menu's loop
    }
    if (!Matches(kDialogFrame) || !Install(kDialogFrame, &DialogFrame_detour, o_DialogFrame)) {
        core_log("language: %s at 0x%lx does not match or could not be hooked; a language chosen on the main menu is "
                 "changed once one of its buttons is clicked",
                 kDialogFrame.name, static_cast<unsigned long>(kDialogFrame.address));
    }
}

const core::lang::change::Game &TheGame()
{
    return kGame;
}

} // namespace emperor::language_change
