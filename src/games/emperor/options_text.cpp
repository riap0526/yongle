// Yongle's own texts for players in the options window (a text check scans every string literal here); the texts both
// games share are in core/options/option_text and core/options/menu_text.
#include "games/emperor/options_text.h"

#include "core/settings/settings.h"
#include "core/ui/hotkey.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace emperor::options_text {

using core::lang::Str;
namespace {

#define CHOICES(name, ...) const ChoiceText name[] = {__VA_ARGS__}
#define N(a) static_cast<int>(sizeof(a) / sizeof((a)[0]))

CHOICES(kIntro,
        {"play", "The game's intro movie plays when the game starts.", "Play"},
        {"skip", "The game starts at the main menu.", "Skip"});

CHOICES(kMenus,
        {"city", "In a fret border, with your city blurred around it. A picture of your own named "
                 "menu_background.png or .bmp in Yongle's folder or the game folder is used instead of the city.",
         "City"},
        {"panel", "In a fret border on the game's own panel pattern.", "Panel"},
        {"framed", "In a fret border, black around it.", "Framed"},
        {"original", "The game's own picture, black around it, as the game shows it on a wide screen.", "Original"});

CHOICES(kEmpireMap,
        {"scaled", "Larger than its own size (see the scale below), in a fret border, over the background below.",
         "Scaled"},
        {"native", "At its own size, centered, over the background below.", "Native"});

CHOICES(kEmpireMapBackground,
        {"map", "The same map, blurred and darkened.", "Blurred map"},
        {"city", "Your city as it was when you opened the map, standing still, as if the map were a window over it.",
         "City"});

CHOICES(kColorblind,
        {"off", "Green: you can build here. Yellow: you can build here, but the feng shui is poor. Red: you can't build "
                "here.", "Off"},
        {"on", "Blue: you can build here. Orange with stripes: you can build here, but the feng shui is poor. Dark gray: "
               "you can't build here.", "On"});

// Yongle's own: its game's files and folders, the empire map, auto defend.
const Text kTexts[] = {
    {"ui", "intro_movie", "Whether the game plays its intro movie when it starts. If PlayIntroMovie=no is set in "
                          "the game's Emperor.ini, the movie is skipped either way.",
     kIntro, N(kIntro), true},
    {"video", "menu_screens", "What is around the main menu, the choice of emperor and campaign, briefings, high "
                                "scores, victory and defeat.",
     kMenus, N(kMenus)},
    {"video", "colorblind_mode", "Colors that are easier to tell apart with color blindness, for the building preview "
                                 "while you place a building.",
     kColorblind, N(kColorblind)},
    {"video", "empire_map", "How the empire map is shown on a screen larger than the map.", kEmpireMap,
     N(kEmpireMap)},
    {"video", "empire_map_scale", "How large the map is, in percent of its own size. Auto: as large as fits.",
     nullptr, 0},
    {"video", "empire_map_background", "What is around the map.", kEmpireMapBackground, N(kEmpireMapBackground)},
    // The shared text, then what only Emperor has: no switch in the game itself (the setting is kept in Emperor.inf
    // and the saved games, and the game goes on using it).
    {"game", "auto_defend", "When enemies come, your soldiers march out to meet them on their own and return to "
                            "their forts later. You can't change this during an attack. Turn it off before you "
                            "remove Yongle, or it stays on.",
     nullptr, 0, false, "Auto defend"},
};

const Str kGameKeyUses{"hotkeys.game_key_uses", "The game also uses this key; it no longer reaches the game."};
const Str kGameKeyReacts{"hotkeys.game_key_reacts", "The game also reacts to this key itself."};

#undef CHOICES
#undef N

} // namespace

const Str kOptionsTitle{"options.title", "Yongle options"};
// The name inside sentences ({product}); not in the version line, the log or the name of a folder.
const Str kProductName{"product.name", "Yongle"};

// The box the main menu's Multiplayer Scenarios opens (games/emperor/mp_entry); the game draws its text on one line.
const Str kMainMenuMultiplayerTitle{"menu.main_menu_multiplayer_title", "Multiplayer"};
const Str kMainMenuMultiplayerText{"menu.main_menu_multiplayer_text",
    "Multiplayer games are currently not supported with Yongle."};

const Str kReplayCant{"menu.replay_cant", "Can't replay this mission"};
const Str kReplayMissingCity{"menu.replay_missing_city",
    "This mission starts with your city from an earlier mission, but its save is missing."};
const Str kMissionCant{"menu.mission_cant", "Can't start this mission"};
const Str kMissionMissingCity{"menu.mission_missing_city",
    "This mission starts with your city from an earlier mission, but its save is missing.\n"
    "Load a save or autosave from before you won that mission, and win it again."};
const Str kMissionDamagedCity{"menu.mission_damaged_city",
    "This mission starts with your city from an earlier mission, but its save is damaged.\n"
    "Load a save or autosave from before you won that mission, and win it again."};
const Str kCityNotKeptTitle{"menu.city_not_kept_title", "Couldn't save this city for a later mission"};
const Str kCityNotKept{"menu.city_not_kept",
    "A later mission may start with this city. Your own saves are fine.\n"
    "Load a save or autosave from before you won, and win this mission again."};
const Str kCityNotKeptRestart{"menu.city_not_kept_restart",
    "A later mission may start with this city. Your earlier saves are fine,\n"
    "but saving won't work until you restart the game.\n"
    "After that, load a save or autosave from before you won, and win this mission again."};

void Register()
{
    core::settings::SetProductName(kProductName);
    core::options::option_text::SetGameTexts(kTexts, static_cast<int>(sizeof(kTexts) / sizeof(kTexts[0])));
}

// Our own fixed keys (F5, Alt+Enter, Shift+F7) are answered by the core (core/options/hotkeys_page) first.
const char *GameKeyNote(unsigned vk, unsigned mods)
{
    using core::ui::kModAlt;
    using core::ui::kModCtrl;
    if (mods == kModAlt && ((vk >= '1' && vk <= '5') || vk == 'T')) {
        return core::lang::Tr(kGameKeyUses);
    }
    if (mods == (kModCtrl | kModAlt) && vk == 'C') {
        return core::lang::Tr(kGameKeyUses);
    }
    if ((vk == VK_INSERT || vk == VK_DELETE) && mods == 0) {
        // Only for typing in the game (Insert: insert / overwrite; Delete: deleting, and closing the
        // editor's number pad, screen 0x0e, game_wndproc -> 0x5eec50): hardly ever used, so nothing to tell.
        return nullptr;
    }
    if (vk == VK_F2 || vk == VK_F5 || vk == VK_F6 || vk == 'R') {
        return core::lang::Tr(kGameKeyReacts);
    }
    if ((mods & (kModCtrl | kModAlt)) == 0) {
        const bool used = (vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') || (vk >= VK_F1 && vk <= VK_F9) ||
                          vk == VK_SPACE || vk == VK_TAB || vk == VK_HOME || vk == VK_END || vk == VK_PRIOR ||
                          vk == VK_NEXT || vk == VK_NUMPAD2;
        if (used) {
            return core::lang::Tr(kGameKeyUses);
        }
    }
    return nullptr;
}

} // namespace emperor::options_text
