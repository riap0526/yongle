// The notice texts the core shows in the games' boxes (core/ui/notice.h): every string literal here is text for
// players (checked by the settings template check for both games).
#include "core/ui/notice.h"

namespace core::ui::notice {

using core::lang::Str;

const Str kZoomFormat{"notice.zoom", "Zoom: {0}%"};
// Shown only in a test run that compares replaced functions with the original ones (never in a player's).
const char *const kShadowDifferenceFormat = "Shadow check: a difference was logged (%s). Please save the game now.";
const char *const kShadowFaultFormat = "Shadow check: our %s failed; the original runs from now on.";
const char *const kShadowOutsideFormat =
    "Shadow check: %s reached outside the game while being checked; the original runs from now on.";
const Str kCityTooLargeToSave{"notice.city_too_large_to_save",
    "Game not saved: this city is too large for the game's save file."};
// The boxes in the city have one line of at most 460 pixels and do not wrap (Zeus writes on past the frame), so a
// longer message is two notices.
const Str kGameNotSaved{"notice.game_not_saved", "Game not saved. The old file is kept."};
const Str kParentNotSaved{"notice.parent_not_saved", "Home city not saved. Save it under a new name."};
const Str kParentStayHere{"notice.parent_stay_here", "Please don't go on to the next episode."};
const Str kParentNotRead{"notice.parent_not_read", "Your home city can't be read. Load an earlier save."};
const Str kParentIncomplete{"notice.parent_incomplete", "The home city in this save is incomplete."};
const Str kParentLoadEarlier{"notice.parent_load_earlier", "Load a save from before the colony."};
const Str kSaveNeedsLargerLimits{"notice.save_needs_larger_limits", "Can't open now: this city is too large."};
const Str kSaveFromNewerVersion{"notice.save_from_newer_version", "Can't open: this save is from a newer version."};
const Str kSaveDamaged{"notice.save_damaged", "Can't open: this save is damaged."};
const Str kSaveDiskFull{"notice.save_disk_full", "Can't open now: the disk may be full."};
const Str kSaveInUse{"notice.save_in_use", "Can't open: another program may be using it."};
const Str kSaveRestart{"notice.save_restart", "Can't open now: please restart the game."};
const Str kLanguageNotUsed{"notice.language_not_used", "This language can't be used. Nothing was changed."};
const Str kLanguageNotChanged{"notice.language_not_changed", "The language could not be changed."};
const Str kLanguageBack{"notice.language_back", "The text is back in English."};
const Str kLanguageRestart{"notice.language_restart", "Please save your city and restart the game."};
// The settings file ({0}): never in the boxes, on the output's own line, which is as wide as the picture.
const Str kSettingsNotRead{"notice.settings_not_read",
    "{0} could not be opened. The game is using its default settings, and changes are not saved. "
    "Restart the game to try again."};
const Str kSettingsNotSaved{"notice.settings_not_saved",
    "Your changes could not be saved to {0}. They stay active until you close the game."};
// The pictures' (moved from Yongle's options_text.cpp). The numbers are their widths in Yongle's notice font (px,
// measured from the font): Yongle's box is 400 pixels wide for a text up to 320 pixels (with its side
// ornaments), 460 for a longer one. Errors are shown in red.
const Str kCityPictureSaved{"notice.city_picture_saved", "City screenshot saved in the shots folder."}; // 279
const Str kMinimapPictureSaved{"notice.minimap_picture_saved",
    "Minimap screenshot saved in the shots folder."}; // 309 (still the 400 box)
const Str kPictureNotSaved{"notice.picture_not_saved", "Screenshot could not be saved; see the log."}; // 291
const Str kPictureBusy{"notice.picture_busy", "Still saving the last screenshot."}; // 212
const Str kPictureOnlyCity{"notice.picture_only_city", "Screenshots work only in the city view."}; // 265
const Str kPictureUnavailable{"notice.picture_unavailable", "The screenshots are not available now."}; // 261
const Str kPictureNoMemory{"notice.picture_no_memory", "No memory for the screenshot; not saved."}; // 279
const Str kPictureClosePanel{"notice.picture_close_panel", "Close the debug panel first."}; // 186

} // namespace core::ui::notice
