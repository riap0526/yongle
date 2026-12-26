// The texts for players of our pause menu, the options window's frame (Hotkeys, "keep this setting?"), the menu
// items both games add or rename and the panel's notes on our own keys (shared, so the two games say the same).
// Moved from Yongle's games/emperor/options_text for Pericles.
#pragma once

namespace core::options::menu_text {

// The File menu's renamed items (also the titles of their confirmations) and the pause menu.
extern const char *const kMenuReplayMap, *const kMenuExitToMainMenu;
extern const char *const kPauseTitle, *const kPauseContinue, *const kPauseOptions;
// The text of the confirmation before Replay map / Exit to main menu, for a game whose texts have none (Zeus; Emperor
// uses its own text 5, 129, which says the same).
extern const char *const kLeaveGame;
// Replay map when the mission cannot be started again (core/options/replay): the box's title and its one line
// (kReplayMissingFile: printf format, the file and its folder).
extern const char *const kReplayCant, *const kReplayMissingFile, *const kReplayMissingCity;

// The red first line of the tooltips of a setting marked "*".
extern const char *const kRestartTip;
// A mission of a campaign does not start: the box's title, and its text when the file of the city it starts with is not
// there or damaged (else why it cannot be read). '\n': the box's second line (both boxes here).
extern const char *const kMissionCant, *const kMissionMissingCity, *const kMissionDamagedCity;
// A mission was won and its city could not be written for a later one: the box's title and text; Restart: nor would it
// be before the game is started again.
extern const char *const kCityNotKeptTitle, *const kCityNotKept, *const kCityNotKeptRestart;

// The game's Options menu and the main menu's button that open the window; the File menu's screenshot items.
extern const char *const kMenuGeneral, *const kMenuVideo, *const kMenuAudio, *const kMainMenuOptions, *const kMenuHotkeys;
extern const char *const kMenuCityScreenshot, *const kMenuMinimapScreenshot;
extern const char *const kCategoryMessages; // the options window's General > Messages (the message list opens it)
// The options window's General > Difficulty (the Options menus' Difficulty opens it); the Options menu's Difficulty
// and Auto defend ON / OFF for a game whose texts have none (Emperor; Zeus uses its own); the notice when auto defend
// cannot be changed now.
extern const char *const kCategoryDifficulty, *const kMenuDifficulty, *const kMenuAutoDefendOn,
    *const kMenuAutoDefendOff, *const kAutoDefendLocked;

// The button below the side panel (core/ui/side_extras): while the game runs, while it is paused.
extern const char *const kSidePause, *const kSideResume;
// The rows under it (core/ui/side_rows). *Value, *Months and *Discontented are printf formats with the numbers' places.
extern const char *const kSideUnemployed, *const kSideUnemployedValue, *const kSideWorkersNeeded;
extern const char *const kSideEnemyArmy, *const kSideMonths, *const kSideOneMonth, *const kSideEnemiesAttacking,
    *const kSideNoThreats;
extern const char *const kSideHeroes, *const kSideGods, *const kSideDiscontented;
// A sanctuary, from one being built to one whose god is willing to help.
extern const char *const kSideBeingBuilt, *const kSideNeedsPriests, *const kSideNeedsSacrifice,
    *const kSideAwaitingSacrifice, *const kSideJustBlessed, *const kSideWithOthers, *const kSideTooBusy,
    *const kSideNotYet, *const kSideFinishingUp, *const kSideAlmostReady, *const kSideWillHelp;
// A hero (Zeus): not called yet, on the way, in the city and away from it.
extern const char *const kSideNotReady, *const kSideCanCome, *const kSideTraveling, *const kSideOnQuest,
    *const kSideFighting, *const kSideInCity, *const kSideResting, *const kSideAtWar;

// The Hotkeys window and "keep this setting?" (core/options Window::Texts; %s / %d as there).
extern const char *const kHotkeysTitle, *const kColumnAction, *const kColumnKey, *const kColumnAlternative,
    *const kPressKey, *const kKeyNotChanged, *const kKeyNotUsable, *const kKeyInUse, *const kKeyReserved,
    *const kKeyClearHint, *const kKeyTip, *const kKeepTitle, *const kKeepCountdown, *const kKeep, *const kRevert;
extern const char *const kOverlayName; // printf format: an overlay's name in the Hotkeys window
// The Hotkeys window's section titles (core::input::keys::Section; "" for another number).
const char *KeySection(int section);

// The debug panel's note when one of our key settings is set to a key that stays ours ({product}: the game's product,
// filled in by core/options/hotkeys_page).
extern const char *const kKeyNoteWindow, *const kKeyNoteResolution;

// The options window's version line and "Check for updates" (core/options/updates): the section's title, the line (printf
// format: the product, its version), the button, its tooltip ({product}) and the red lines under it when Windows could
// not open the page (printf format: the address; a new line at '\n').
extern const char *const kUpdatesTitle, *const kUpdatesVersion, *const kUpdatesButton, *const kUpdatesTip,
    *const kUpdatesFailed;

// The save window (core/options/save_host; its titles and "File does not exist" are the games' own): the buttons, the
// sort button in its two states, the filter's hint, the right side's lines (kSaved: printf format, the date and time)
// and the lines in place of the title when a delete did not happen.
extern const char *const kSaveLoad, *const kSaveSave, *const kSaveDelete, *const kSaveCancel, *const kSortNewest,
    *const kSortName, *const kSaveFilter, *const kSaveNewFile, *const kSaved, *const kSaveNotOpenable,
    *const kSaveNoRecycleBin, *const kSaveNotDeleted;
// The preview of the selected save: while it is still read, when there is none, the labels before the population and
// the funds, a mission's number after the adventure's name (printf format: the name, the number), and the separator
// of the thousands in the numbers; the date as the games' top panels write it (printf formats: the month, the year and
// the era's word before the common era; the month, the era's word and the year after it).
extern const char *const kSaveReading, *const kSaveNoPreview, *const kSavePopulation, *const kSaveFunds,
    *const kSaveMission, *const kThousands, *const kSaveDateBefore, *const kSaveDateAfter;
// The Load window's export of a save in our format to one the original game reads (core/options/save_host): the
// button, why it is greyed out (its tooltip), and the lines below the preview after it (kExportedRecycled and
// kExportNotRecycled when a newer file of that name was there).
extern const char *const kSaveExport, *const kExportWentPast, *const kExportHomeWentPast, *const kExportHomeTooLarge,
    *const kExportHomeMissing, *const kExportDamaged, *const kExported, *const kExportedRecycled, *const kExportNotRecycled, *const kExportFailed;

} // namespace core::options::menu_text
