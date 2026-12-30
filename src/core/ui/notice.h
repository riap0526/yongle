// Our messages in the game's own notice boxes: the boxes the game shows at the top of the city ("Game saved"), with
// their look, place and time on screen (15 s). The game's own "Warnings" switch does not hide ours: they answer
// something the player just did. This part is the game-independent one: the texts posted from any thread wait here
// and are handed to the game layer on the game thread, from the game layer's detour of the game's notice drawing
// (OnFrame, once per game frame). The game layer makes the boxes (Game below). Until it has installed this, or after
// a fault switched it off, Post shows the text on our own caption line (core/output SetNotice) instead.
#pragma once

#include "core/lang/strings.h"

#include <string>

namespace core::ui::notice {

// The longest text kept, with its terminating zero (the games' boxes hold 99 characters).
constexpr int kTextSize = 100;

// The shadow check's lines (core/reimpl; only when a test run switches it on): a difference was logged, our
// implementation faulted, and a compared call reached outside the game (printf formats with the function's switch
// name).
extern const char *const kShadowDifferenceFormat, *const kShadowFaultFormat, *const kShadowOutsideFormat;

// The zoom box's text ({0}: the zoom in percent); the same in every game.
extern const core::lang::Str kZoomFormat;
// The city and minimap pictures' texts (core/capture/city_picture); the same in every game.
extern const core::lang::Str kCityPictureSaved, kMinimapPictureSaved, kPictureNotSaved, kPictureBusy,
    kPictureOnlyCity, kPictureUnavailable, kPictureNoMemory, kPictureClosePanel;

// A city with more than the game's save file holds was not saved (only a test run can have one).
extern const core::lang::Str kCityTooLargeToSave;
// Our save files (core/save/svx): a save that could not be written (the old file stays); a colony's parent city that
// could not be written while it is the city in memory (two notices, one after the other), or that cannot be read (then
// saving again does not help, an earlier save has it with it), or that the original game has cut short in the save just
// read (two notices); and why a save was not opened (also the save window's
// line for such a file): the city needs more than the game's counts and the larger tables are not there in this run, a
// newer version wrote it, it does not check out, a file the reading needs could not be written, the file could not be
// opened or read, or our reader is off in this run.
extern const core::lang::Str kGameNotSaved, kParentNotSaved, kParentStayHere, kParentNotRead, kParentIncomplete,
    kParentLoadEarlier,
    kSaveNeedsLargerLimits, kSaveFromNewerVersion, kSaveDamaged, kSaveDiskFull,
    kSaveInUse, kSaveRestart;

// The settings file could not be read at start-up, or not written (core/settings/not_saved; {0}: its name).
extern const core::lang::Str kSettingsNotRead, kSettingsNotSaved;

// The language the player chose (core/lang/change): it cannot be used; its texts could not all be loaded and English is
// back; or neither could be loaded. The last two are two notices each, kLanguageNotChanged first.
extern const core::lang::Str kLanguageNotUsed, kLanguageNotChanged, kLanguageBack, kLanguageRestart;

// What the game layer does on the game thread. Every field is given; there are no defaults.
struct Game {
    // Whether the game has a red font for notices (Red::kNone: errors are shown in its plain notice font; the log says
    // so with the text).
    enum class Red { kGameFont, kNone };

    Game(const char *logPrefix_, Red red_, void (*newBox_)(const char *text, bool red), void (*zoomBox_)(int percent),
         bool (*showsBoxes_)())
        : logPrefix(logPrefix_), red(red_), newBox(newBox_), zoomBox(zoomBox_), showsBoxes(showsBoxes_)
    {
    }

    const char *logPrefix; // e.g. "notice" or "zeus: notice"
    Red red;
    // A new box with this text (in the game's bytes, at most kTextSize - 1); red: an error or something to do first. No
    // box when there is no room or the game shows none now (the text is in the log already).
    void (*newBox)(const char *text, bool red);
    // The zoom box: made once, then rewritten in place while the zoom changes (ZoomText).
    void (*zoomBox)(int percent);
    // The game keeps its boxes on this frame's screen. Off it (a building's window, a message, a dialog...) the game
    // clears every box on every frame, so our texts wait until it is true again (at most kHoldMs).
    bool (*showsBoxes)();
};

// How long a text waits for a screen that shows the boxes; older ones are dropped (they are in the log).
constexpr unsigned long kHoldMs = 60000;

// After a screen that does not show the boxes, and at the start (a save on the command line opens a city at once), the
// texts wait for this many frames in a row that do: the first frame of the city can still be in the menus' display
// mode, and the game clears every box when it switches to the city's.
constexpr int kSettleFrames = 8;

// From the game layer's attach, after its sites matched and its detour of the notice drawing is in. Logs that our
// messages go to the game's boxes. The Game is copied.
void Install(const Game &game);

bool Attached();

// Start-up, from the game layer's Attach before its checks: the prefix of Post's log line also when Install is never
// reached (the boxes not hooked: our messages on the caption line).
void SetLogPrefix(const char *prefix);

// From the game layer's detour of the game's notice drawing, before the game's own: the texts posted since the last
// frame, then the latest zoom -- or, while the game does not show its boxes (showsBoxes) and for the first frames after
// that (kSettleFrames), nothing: they wait.
// Guarded: a fault switches this off (logged) and Post goes back to the caption line.
void OnFrame();

// Any thread: shows one of our texts in a notice box at the next game frame that shows the boxes (at most 4 waiting,
// longer texts cut to 99 of the game's characters), in the language now; the log has it in English. A text that is waiting
// already is not added again. red: as the game shows errors and what needs attention, where it has such a font.
void Post(const core::lang::Str &text, bool red = false);
// Game thread: at once and on every screen, with then after it: in the boxes, or both on our caption line while the
// game shows none (its main menu) or there are none. As errors.
void PostAnywhere(const core::lang::Str &text, const core::lang::Str *then = nullptr);
// The same for a text (UTF-8) that has no translation: a test run's. It is logged as it is, so never give it what Tr
// returned.
void Post(const char *text, bool red = false);

// The zoom box's text in the game's bytes, at most kTextSize - 1.
std::string ZoomText(int percent);

// Game thread, from the game layer's box: something of the game's faulted where the game layer guarded it (and put
// back what it had set); our notices are switched off as after a fault in OnFrame (logged with why).
void SwitchOff(const char *why);

// Any thread: the city's zoom in percent, for the zoom box at the next game frame (the latest one wins). Nothing when
// not installed.
void Zoom(int percent);

// For the offline test: back to the state before Install (the feature's switch is not reset; a test that switches it
// off runs in its own process).
void ResetForTest();

} // namespace core::ui::notice
