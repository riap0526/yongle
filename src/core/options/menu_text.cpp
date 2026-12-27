// Texts for players (a text check scans every string literal here for both games).
#include "core/options/menu_text.h"

namespace core::options::menu_text {

using core::lang::Str;

const Str kMenuReplayMap{"menu.replay_map", "Replay map"}; // Emperor's "Replay mission", Zeus's "Replay episode"
const Str kMenuExitToMainMenu{"menu.exit_to_main_menu",
    "Exit to main menu"}; // Emperor's "New game", Zeus's "New adventure"
const Str kPauseTitle{"menu.pause_title", "Pause"};
const Str kPauseContinue{"menu.pause_continue", "Continue"};
const Str kPauseOptions{"menu.pause_options", "Options"};
const Str kLeaveGame{"dialog.leave_game", "Do you wish to leave the current game?"};
const Str kReplayCant{"menu.replay_cant", "Can't replay this mission"};
const Str kReplayMissingFile{"menu.replay_missing_file", "The file \"{0}\" is missing from the {1} folder."};
const Str kReplayMissingCity{"menu.replay_missing_city",
    "This mission starts with your city from an earlier mission, but its save is missing."};
const Str kCampaignDamaged{"menu.adventure_damaged", "The game can't read the file \"{0}.pak\". It may be damaged."};

const Str kRestartTip{"options.restart_tip", "Takes effect after the game is restarted."};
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
const Str kMenuGeneral{"menu.general", "General Settings"};
const Str kMenuVideo{"menu.video", "Video"};
const Str kMenuAudio{"menu.audio", "Audio"};
const Str kMainMenuOptions{"menu.main_menu_options", "Options"};
const Str kMenuHotkeys{"menu.hotkeys", "Hotkeys"};
const Str kMenuCityScreenshot{"menu.city_screenshot", "Save city screenshot"}; // 136 in Emperor's menu font
const Str kMenuMinimapScreenshot{"menu.minimap_screenshot", "Save minimap screenshot"}; // 165
const Str kCategoryMessages{"options.category.messages", "Messages"};
const Str kCategoryDifficulty{"options.category.difficulty", "Difficulty"};
const Str kMenuDifficulty{"menu.difficulty", "Difficulty"};
const Str kMenuAutoDefendOn{"menu.auto_defend_on", "Auto Defend - ON"}; // as the game's "Autosave - ON" and Zeus's own
const Str kMenuAutoDefendOff{"menu.auto_defend_off", "Auto Defend - OFF"};
// Short enough for the games' widest notice box (Zeus's: 460 pixels).
const Str kAutoDefendLocked{"notice.auto_defend_locked", "Auto defend can't be changed during an attack."};

const Str kSidePause{"side.pause", "Pause"};
const Str kSideResume{"side.resume", "Resume"};
const Str kSideUnemployed{"side.unemployed", "Unemployed"};
const Str kSideUnemployedValue{"side.unemployed_value", "{0} ({1}%)"};
const Str kSideWorkersNeeded{"side.workers_needed", "Workers needed"};
const Str kSideEnemyArmy{"side.enemy_army", "Enemy army"};
const Str kSideMonths{"side.months", "{0} months"};
const Str kSideOneMonth{"side.one_month", "1 month"};
const Str kSideEnemiesAttacking{"side.enemies_attacking", "Enemies attacking!"};
const Str kSideNoThreats{"side.no_threats", "No known threats"};
const Str kSideHeroes{"side.heroes", "Heroes"};
const Str kSideGods{"side.gods", "Gods"};
const Str kSideDiscontented{"side.discontented", "{0} discontented"};
const Str kSideBeingBuilt{"side.being_built", "being built"};
const Str kSideNeedsPriests{"side.needs_priests", "needs priests"};
const Str kSideNeedsSacrifice{"side.needs_sacrifice", "needs sacrifice"};
const Str kSideAwaitingSacrifice{"side.awaiting_sacrifice", "awaiting sacrifice"};
const Str kSideJustBlessed{"side.just_blessed", "just blessed"};
const Str kSideWithOthers{"side.with_others", "with others"};
const Str kSideTooBusy{"side.too_busy", "too busy"};
const Str kSideNotYet{"side.not_yet", "not yet"};
const Str kSideFinishingUp{"side.finishing_up", "finishing up"};
const Str kSideAlmostReady{"side.almost_ready", "almost ready"};
const Str kSideWillHelp{"side.will_help", "will help"};
const Str kSideNotReady{"side.not_ready", "Not ready"};
const Str kSideCanCome{"side.can_come", "Can come"};
const Str kSideTraveling{"side.traveling", "Traveling"};
const Str kSideOnQuest{"side.on_quest", "On a quest"};
const Str kSideFighting{"side.fighting", "Fighting"};
const Str kSideInCity{"side.in_city", "In the city"};
const Str kSideResting{"side.resting", "Resting"};
const Str kSideAtWar{"side.at_war", "At war"};

const Str kHotkeysTitle{"hotkeys.title", "Hotkeys"};
const Str kColumnAction{"hotkeys.column_action", "Action"};
const Str kColumnKey{"hotkeys.column_key", "Hotkey"};
const Str kColumnAlternative{"hotkeys.column_alternative", "Alternative"};
const Str kPressKey{"hotkeys.press_key", "Press a key"};
const Str kKeyNotChanged{"hotkeys.key_not_changed", "Not changed."};
const Str kKeyNotUsable{"hotkeys.key_not_usable", "That key cannot be used here; try another one."};
const Str kKeyInUse{"hotkeys.key_in_use", "{0} is taken by \"{1}\"."};
const Str kKeyReserved{"hotkeys.key_reserved", "The game keeps this key for itself; choose another one."};
const Str kKeyClearHint{"hotkeys.key_clear_hint", "Backspace: no key."};
const Str kKeyTip{"hotkeys.key_tip", "Click to change; right-click to remove."};
const Str kKeepTitle{"dialog.keep_title", "Keep this setting?"};
const Str kKeepCountdown{"dialog.keep_countdown", "The previous setting comes back in {0} s."};
const Str kKeep{"dialog.keep", "Keep"};
const Str kRevert{"dialog.revert", "Revert"};
const Str kButtonDefaults{"options.button.restore_defaults", "Restore defaults"};
const Str kButtonCancel{"options.button.cancel", "Cancel"};
const Str kButtonOk{"options.button.ok", "OK"};
const Str kButtonApply{"options.button.apply", "Apply"};
const Str kButtonHotkeys{"options.button.hotkeys", "Hotkeys"};
const Str kAuto{"options.auto", "Auto"};
const Str kOverlayName{"hotkeys.overlay_name", "{0} overlay"};
const Str kOverlaySee{"hotkeys.overlay_see", "See "};

namespace {
const Str kKeySections[] = { // in the order of core::input::keys::Section
    Str{"hotkeys.section.arrows", "Arrow keys"},      Str{"hotkeys.section.global", "Global hotkeys"},
    Str{"hotkeys.section.city", "City hotkeys"},      Str{"hotkeys.section.build", "Building menus"},
    Str{"hotkeys.section.overlays", "Overlays"},      Str{"hotkeys.section.bookmarks", "Bookmarks"},
    Str{"hotkeys.section.army", "Army groups"},
};
} // namespace

const char *KeySection(int section)
{
    return section >= 0 && section < static_cast<int>(sizeof(kKeySections) / sizeof(kKeySections[0]))
               ? core::lang::Tr(kKeySections[section])
               : "";
}

const Str kKeyNoteWindow{"panel.key_note_window",
    "{product} also uses this key to switch between window and full screen; that no longer works with it."};
const Str kKeyNoteResolution{"panel.key_note_resolution",
    "{product} also uses this key to change the resolution; that no longer works with it."};

const Str kUpdatesTitle{"options.updates_title", "About"};
const Str kUpdatesButton{"options.updates_button", "Check for updates"};
const Str kUpdatesTip{"options.updates_tip",
    "Opens the page of the latest version in your browser, so you can compare it with your version. {product} itself "
    "does not use the internet."};
const Str kUpdatesFailed{"options.updates_failed", "Your browser could not be opened. The page is:\n{0}"};
const Str kCreditsLabel{"credits.label", "Translators and helpers"};
const Str kCreditsTitle{"credits.title", "Credits"};
const Str kCreditsTip{"credits.tip",
    "Shows who translated the languages you have installed, and who else helped with {product}."};
const Str kCreditsChecked{"credits.checked", "The translation was checked by {0}."};
const Str kCreditsHelpers{"credits.helpers", "Others who helped"};
const Str kCreditsNotShown{"credits.not_shown",
    "Some of the names have letters that the game can't show. They are in languages\\{0}\\pack.ini."};

const Str kSaveLoad{"save.load", "Load"};
const Str kSaveSave{"save.save", "Save"};
const Str kSaveDelete{"save.delete", "Delete"};
const Str kSaveCancel{"save.cancel", "Cancel"};
const Str kSortNewest{"save.sort_newest", "Sort: newest first"};
const Str kSortName{"save.sort_name", "Sort: by name"};
const Str kSaveFilter{"save.filter", "Filter"};
const Str kSaveNewFile{"save.new_file", "New file"};
const Str kSaved{"save.saved", "Saved {0}"};
// One line in the right side (340 pixels wide in either game's font).
const Str kSaveNotOpenable{"save.not_openable", "The game can't open this file name."};
// In place of the window's title (800 pixels).
const Str kLanguageBy{"language.by", "The translation is by {0}."};
const Str kLanguageMadeFor{"language.made_for", "Made for {product} {0}."};
const Str kLanguageSomeEnglish{"language.some_english", "Some of the game's texts stay in English. {product}'s log says why."};
const Str kSaveNoRecycleBin{"save.no_recycle_bin", "Not deleted: it can't go to the Recycle Bin."};
const Str kSaveNotDeleted{"save.not_deleted", "The file could not be deleted."};
// The preview of the selected save (core/options/save_host): while it is still read, when there is none, the labels
// before the numbers, a mission's number after the adventure's name ({0} the name, {1} the number) and the
// numbers' thousands separator.
const Str kSaveReading{"save.reading", "Reading..."};
const Str kSaveNoPreview{"save.no_preview", "No preview for this file."};
const Str kSavePopulation{"save.population", "Population:"};
const Str kSaveFunds{"save.funds", "Funds:"};
const Str kSaveMission{"save.mission", "{0}, mission {1}"};
const Str kThousands{"save.thousands", ","};
const Str kSaveDateBefore{"save.date_before", "{0} {1} {2}"};
const Str kSaveDateAfter{"save.date_after", "{0} {1} {2}"};
// The export: the button (beside Load), the reasons in its tooltip, the lines in
// place of the title (one line of at most 752 pixels, not measured: Zeus's title letters are wide. No file name in
// them; the window stays on the file and shows it).
const Str kSaveExport{"save.export", "Export for the original game"};
const Str kExportWentPast{"menu.export_went_past",
    "Can't export: this city once went past the original game's limits."};
const Str kExportHomeWentPast{"menu.export_home_went_past",
    "Can't export: its home city once went past the original game's limits."};
const Str kExportHomeTooLarge{"menu.export_home_too_large",
    "Can't export: its home city is too large for the original game's save."};
const Str kExportHomeMissing{"menu.export_home_missing", "Can't export: its home city is not in this save."};
const Str kExportDamaged{"menu.export_damaged", "Can't export: this save is damaged."};
const Str kExported{"menu.exported", "Exported for the original game as a .sav file."};
const Str kExportedRecycled{"menu.exported_recycled", "Exported. The old .sav is in the Recycle Bin."};
const Str kExportNotRecycled{"menu.export_not_recycled", "Not exported: the old .sav can't be replaced."};
const Str kExportFailed{"menu.export_failed", "The file could not be exported."};

} // namespace core::options::menu_text
