// The texts for players of our pause menu, the options window's frame (Hotkeys, "keep this setting?"), the menu
// items both games add or rename and the panel's notes on our own keys (shared, so the two games say the same).
// Moved from Yongle's games/emperor/options_text for Pericles.
//
// Each has its key in a language folder beside it: shown through core::lang::Tr or Format ({0}, {1}: its values).
#pragma once

#include "core/lang/strings.h"

namespace core::options::menu_text {

// The File menu's renamed items (also the titles of their confirmations) and the pause menu.
extern const core::lang::Str kMenuReplayMap, kMenuExitToMainMenu;
extern const core::lang::Str kPauseTitle, kPauseContinue, kPauseOptions;
// The text of the confirmation before Replay map / Exit to main menu, for a game whose texts have none (Zeus; Emperor
// uses its own text 5, 129, which says the same).
extern const core::lang::Str kLeaveGame;
// Replay map when the mission cannot be started again (core/options/replay): the box's title and its one line
// (kReplayMissingFile: {0} the file, {1} its folder).
extern const core::lang::Str kReplayCant, kReplayMissingFile, kReplayMissingCity;
// An adventure's or a campaign's file is there and cannot be read ({0}: its name without ".pak").
extern const core::lang::Str kCampaignDamaged;

// The red first line of the tooltips of a setting marked "*".
extern const core::lang::Str kRestartTip;
// A mission of a campaign does not start: the box's title, and its text when the file of the city it starts with is not
// there or damaged (else why it cannot be read). '\n': the box's second line (both boxes here).
extern const core::lang::Str kMissionCant, kMissionMissingCity, kMissionDamagedCity;
// A mission was won and its city could not be written for a later one: the box's title and text; Restart: nor would it
// be before the game is started again.
extern const core::lang::Str kCityNotKeptTitle, kCityNotKept, kCityNotKeptRestart;

// The game's Options menu and the main menu's button that open the window; the File menu's screenshot items.
extern const core::lang::Str kMenuGeneral, kMenuVideo, kMenuAudio, kMainMenuOptions, kMenuHotkeys;
extern const core::lang::Str kMenuCityScreenshot, kMenuMinimapScreenshot;
extern const core::lang::Str kCategoryMessages; // the options window's General > Messages (the message list opens it)
// The options window's General > Difficulty (the Options menus' Difficulty opens it); the Options menu's Difficulty
// and Auto defend ON / OFF for a game whose texts have none (Emperor; Zeus uses its own); the notice when auto defend
// cannot be changed now.
extern const core::lang::Str kCategoryDifficulty, kMenuDifficulty, kMenuAutoDefendOn,
    kMenuAutoDefendOff, kAutoDefendLocked;

// The button below the side panel (core/ui/side_extras): while the game runs, while it is paused.
extern const core::lang::Str kSidePause, kSideResume;
// The rows under it (core/ui/side_rows). *Value, *Months and *Discontented have the numbers' places.
extern const core::lang::Str kSideUnemployed, kSideUnemployedValue, kSideWorkersNeeded;
extern const core::lang::Str kSideEnemyArmy, kSideMonths, kSideOneMonth, kSideEnemiesAttacking,
    kSideNoThreats;
extern const core::lang::Str kSideHeroes, kSideGods, kSideDiscontented;
// A sanctuary, from one being built to one whose god is willing to help.
extern const core::lang::Str kSideBeingBuilt, kSideNeedsPriests, kSideNeedsSacrifice,
    kSideAwaitingSacrifice, kSideJustBlessed, kSideWithOthers, kSideTooBusy,
    kSideNotYet, kSideFinishingUp, kSideAlmostReady, kSideWillHelp;
// A hero (Zeus): not called yet, on the way, in the city and away from it.
extern const core::lang::Str kSideNotReady, kSideCanCome, kSideTraveling, kSideOnQuest,
    kSideFighting, kSideInCity, kSideResting, kSideAtWar;

// The Hotkeys window and "keep this setting?" (core/options Window::Texts; the values as there).
extern const core::lang::Str kHotkeysTitle, kColumnAction, kColumnKey, kColumnAlternative,
    kPressKey, kKeyNotChanged, kKeyNotUsable, kKeyInUse, kKeyReserved,
    kKeyClearHint, kKeyTip, kKeepTitle, kKeepCountdown, kKeep, kRevert;
// The options windows' buttons, and a slider's value one step below its smallest (core/options Window::Texts too).
extern const core::lang::Str kButtonDefaults, kButtonCancel, kButtonOk, kButtonApply, kButtonHotkeys, kAuto;
extern const core::lang::Str kOverlayName; // {0}: an overlay's name in the Hotkeys window
extern const core::lang::Str kOverlaySee;  // what the game's texts for its overlays start with, left out of the name
// The Hotkeys window's section titles, as they are shown (core::input::keys::Section; "" for another number).
const char *KeySection(int section);

// The debug panel's note when one of our key settings is set to a key that stays ours ({product}: the game's product,
// filled in by core/options/hotkeys_page).
extern const core::lang::Str kKeyNoteWindow, kKeyNoteResolution;

// The options window's version line and "Check for updates" (core/options/updates): the section's title,
// the button, its tooltip ({product}) and the red lines under it when Windows could not open the page ({0}: the address;
// a new line at '\n').
extern const core::lang::Str kUpdatesTitle, kUpdatesButton, kUpdatesTip, kUpdatesFailed;
// "Credits" under it (core/options/credits_page): the button's row, the button (and its window's title), its tooltip; in the
// window who checked a translation ({0}: names), the title over the others' names, and where to read names that cannot be
// drawn ({0}: the language's folder).
extern const core::lang::Str kCreditsLabel, kCreditsTitle, kCreditsTip, kCreditsChecked, kCreditsHelpers, kCreditsNotShown;

// A language's tooltip in the options window (core/options/language_row): who translated it ({0}), the version of ours it
// was made for ({0}; {product}), and that some of its files are not in use.
extern const core::lang::Str kLanguageBy, kLanguageMadeFor, kLanguageSomeEnglish;

// The save window (core/options/save_host; its titles and "File does not exist" are the games' own): the buttons, the
// sort button in its two states, the filter's hint, the right side's lines (kSaved: {0} the date and time)
// and the lines in place of the title when a delete did not happen.
extern const core::lang::Str kSaveLoad, kSaveSave, kSaveDelete, kSaveCancel, kSortNewest,
    kSortName, kSaveFilter, kSaveNewFile, kSaved, kSaveNotOpenable,
    kSaveNoRecycleBin, kSaveNotDeleted;
// The preview of the selected save: while it is still read, when there is none, the labels before the population and
// the funds, a mission's number after the adventure's name ({0} the name, {1} the number), and the separator
// of the thousands in the numbers; the date as the games' top panels write it (before the common era: {0} the month,
// {1} the year, {2} the era's word; after it: {0} the month, {1} the era's word, {2} the year).
extern const core::lang::Str kSaveReading, kSaveNoPreview, kSavePopulation, kSaveFunds,
    kSaveMission, kThousands, kSaveDateBefore, kSaveDateAfter;
// The Load window's export of a save in our format to one the original game reads (core/options/save_host): the
// button, why it is greyed out (its tooltip), and the lines below the preview after it (kExportedRecycled and
// kExportNotRecycled when a newer file of that name was there).
extern const core::lang::Str kSaveExport, kExportWentPast, kExportHomeWentPast, kExportHomeTooLarge,
    kExportHomeMissing, kExportDamaged, kExported, kExportedRecycled, kExportNotRecycled, kExportFailed;

} // namespace core::options::menu_text
