// Texts for players (a text check scans every string literal here for both games).
#include "core/options/menu_text.h"

namespace core::options::menu_text {

const char *const kMenuReplayMap = "Replay map";             // Emperor's "Replay mission", Zeus's "Replay episode"
const char *const kMenuExitToMainMenu = "Exit to main menu"; // Emperor's "New game", Zeus's "New adventure"
const char *const kPauseTitle = "Pause";
const char *const kPauseContinue = "Continue";
const char *const kPauseOptions = "Options";
const char *const kLeaveGame = "Do you wish to leave the current game?";
const char *const kReplayCant = "Can't replay this mission";
const char *const kReplayMissingFile = "The file \"%s\" is missing from the %s folder.";
const char *const kReplayMissingCity =
    "This mission starts with your city from an earlier mission, but its save is missing.";

const char *const kRestartTip = "Takes effect after the game is restarted.";
const char *const kMissionCant = "Can't start this mission";
const char *const kMissionMissingCity =
    "This mission starts with your city from an earlier mission, but its save is missing.\n"
    "Load a save or autosave from before you won that mission, and win it again.";
const char *const kMissionDamagedCity =
    "This mission starts with your city from an earlier mission, but its save is damaged.\n"
    "Load a save or autosave from before you won that mission, and win it again.";
const char *const kCityNotKeptTitle = "Couldn't save this city for a later mission";
const char *const kCityNotKept =
    "A later mission may start with this city. Your own saves are fine.\n"
    "Load a save or autosave from before you won, and win this mission again.";
const char *const kCityNotKeptRestart =
    "A later mission may start with this city. Your earlier saves are fine,\n"
    "but saving won't work until you restart the game.\n"
    "After that, load a save or autosave from before you won, and win this mission again.";
const char *const kMenuGeneral = "General Settings";
const char *const kMenuVideo = "Video";
const char *const kMenuAudio = "Audio";
const char *const kMainMenuOptions = "Options";
const char *const kMenuHotkeys = "Hotkeys";
const char *const kMenuCityScreenshot = "Save city screenshot";       // 136 in Emperor's menu font
const char *const kMenuMinimapScreenshot = "Save minimap screenshot"; // 165
const char *const kCategoryMessages = "Messages";
const char *const kCategoryDifficulty = "Difficulty";
const char *const kMenuDifficulty = "Difficulty";
const char *const kMenuAutoDefendOn = "Auto Defend - ON"; // as the game's "Autosave - ON" and Zeus's own
const char *const kMenuAutoDefendOff = "Auto Defend - OFF";
// Short enough for the games' widest notice box (Zeus's: 460 pixels).
const char *const kAutoDefendLocked = "Auto defend can't be changed during an attack.";

const char *const kSidePause = "Pause";
const char *const kSideResume = "Resume";
const char *const kSideUnemployed = "Unemployed";
const char *const kSideUnemployedValue = "%d (%d%%)";
const char *const kSideWorkersNeeded = "Workers needed";
const char *const kSideEnemyArmy = "Enemy army";
const char *const kSideMonths = "%d months";
const char *const kSideOneMonth = "1 month";
const char *const kSideEnemiesAttacking = "Enemies attacking!";
const char *const kSideNoThreats = "No known threats";
const char *const kSideHeroes = "Heroes";
const char *const kSideGods = "Gods";
const char *const kSideDiscontented = "%d discontented";
const char *const kSideBeingBuilt = "being built";
const char *const kSideNeedsPriests = "needs priests";
const char *const kSideNeedsSacrifice = "needs sacrifice";
const char *const kSideAwaitingSacrifice = "awaiting sacrifice";
const char *const kSideJustBlessed = "just blessed";
const char *const kSideWithOthers = "with others";
const char *const kSideTooBusy = "too busy";
const char *const kSideNotYet = "not yet";
const char *const kSideFinishingUp = "finishing up";
const char *const kSideAlmostReady = "almost ready";
const char *const kSideWillHelp = "will help";
const char *const kSideNotReady = "Not ready";
const char *const kSideCanCome = "Can come";
const char *const kSideTraveling = "Traveling";
const char *const kSideOnQuest = "On a quest";
const char *const kSideFighting = "Fighting";
const char *const kSideInCity = "In the city";
const char *const kSideResting = "Resting";
const char *const kSideAtWar = "At war";

const char *const kHotkeysTitle = "Hotkeys";
const char *const kColumnAction = "Action";
const char *const kColumnKey = "Hotkey";
const char *const kColumnAlternative = "Alternative";
const char *const kPressKey = "Press a key";
const char *const kKeyNotChanged = "Not changed.";
const char *const kKeyNotUsable = "That key cannot be used here; try another one.";
const char *const kKeyInUse = "%s is already the key for \"%s\"; try another one.";
const char *const kKeyReserved = "The game keeps this key for itself; choose another one.";
const char *const kKeyClearHint = "Backspace: no key.";
const char *const kKeyTip = "Click to change; right-click to remove.";
const char *const kKeepTitle = "Keep this setting?";
const char *const kKeepCountdown = "The previous setting comes back in %d s.";
const char *const kKeep = "Keep";
const char *const kRevert = "Revert";
const char *const kOverlayName = "%s overlay";

namespace {
const char *const kKeySections[] = {"Arrow keys", "Global hotkeys", "City hotkeys", "Building menus",
                                    "Overlays",   "Bookmarks",      "Army groups"};
} // namespace

const char *KeySection(int section)
{
    return section >= 0 && section < static_cast<int>(sizeof(kKeySections) / sizeof(kKeySections[0]))
               ? kKeySections[section]
               : "";
}

const char *const kKeyNoteWindow =
    "{product} also uses this key to switch between window and full screen; that no longer works with it.";
const char *const kKeyNoteResolution = "{product} also uses this key to change the resolution; that no longer works with it.";

const char *const kUpdatesTitle = "Updates";
const char *const kUpdatesVersion = "%s %s";
const char *const kUpdatesButton = "Check for updates";
const char *const kUpdatesTip = "Opens the page of the latest version in your browser, so you can compare it with your "
                                "version. {product} itself does not use the internet.";
const char *const kUpdatesFailed = "Your browser could not be opened. The page is:\n%s";

const char *const kSaveLoad = "Load";
const char *const kSaveSave = "Save";
const char *const kSaveDelete = "Delete";
const char *const kSaveCancel = "Cancel";
const char *const kSortNewest = "Sort: newest first";
const char *const kSortName = "Sort: by name";
const char *const kSaveFilter = "Filter";
const char *const kSaveNewFile = "New file";
const char *const kSaved = "Saved %s";
// One line in the right side (340 pixels wide in either game's font).
const char *const kSaveNotOpenable = "The game can't open this file name.";
// In place of the window's title (800 pixels).
const char *const kSaveNoRecycleBin = "Not deleted: Windows would not keep it in the Recycle Bin.";
const char *const kSaveNotDeleted = "The file could not be deleted.";
// The preview of the selected save (core/options/save_host): while it is still read, when there is none, the labels
// before the numbers, a mission's number after the adventure's name (printf format: the name, the number) and the
// numbers' thousands separator.
const char *const kSaveReading = "Reading...";
const char *const kSaveNoPreview = "No preview for this file.";
const char *const kSavePopulation = "Population:";
const char *const kSaveFunds = "Funds:";
const char *const kSaveMission = "%s, mission %d";
const char *const kThousands = ",";
const char *const kSaveDateBefore = "%s %d %s";
const char *const kSaveDateAfter = "%s %s %d";
// The export: the button (beside Load), the reasons in its tooltip, the lines in
// place of the title (one line of at most 752 pixels, not measured: Zeus's title letters are wide. No file name in
// them; the window stays on the file and shows it).
const char *const kSaveExport = "Export for the original game";
const char *const kExportWentPast = "Can't export: this city once went past the original game's limits.";
const char *const kExportHomeWentPast = "Can't export: its home city once went past the original game's limits.";
const char *const kExportHomeTooLarge = "Can't export: its home city is too large for the original game's save.";
const char *const kExportHomeMissing = "Can't export: its home city is not in this save.";
const char *const kExportDamaged = "Can't export: this save is damaged.";
const char *const kExported = "Exported for the original game as a .sav file.";
const char *const kExportedRecycled = "Exported. The old .sav is in the Recycle Bin.";
const char *const kExportNotRecycled = "Not exported: the old .sav can't be replaced.";
const char *const kExportFailed = "The file could not be exported.";

} // namespace core::options::menu_text
