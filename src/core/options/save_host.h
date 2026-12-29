// Our save window in the game (Yongle and Pericles): core/options/save_window drawn with the game layer's Painter over
// the game's picture while the game is paused, in place of the game's own Load / Save / Delete dialog. Nothing here
// knows a game address: the game layer gives the saves folder, the city's name, the last name read or saved, the
// game's titles and the call that hands a name to the game's own dialog code, in a SaveGame (every field required).
//
// What happens where: the game layer's File menu functions call Open instead of the game's dialog. The window picks a
// file or a name. Load and Save close it and, at the start of the next game loop pass (RunPending, so the game's
// function runs as it does from its own dialog), hand the name to the game: reading, saving, the game's own question
// before saving over a file and going back to the city are the game's. A save the player declined (No to "overwrite?")
// opens the window again with the name. So does a Load the game layer refused where it cannot tell the player itself
// (Refused_fn: at a menu, not in the city): the file selected and the reason in place of the title. Delete moves the file into the Recycle Bin here (core/options/save_files) and
// the window stays open; a drive without a Recycle Bin keeps the file. Cancel closes the window: the game is where it
// was (the city, or the campaign menu).
//
// Input: the options window's input slot (core/options/options_host passes messages here while this window is open);
// while it is open the window takes every key (core::ui::SetOtherCapture), so letters typed into a name do not fire our
// hotkeys; the screenshot and report keys on a function key still work (core::ui::SetTypingCapture).
//
// Failure: opening, input, drawing and the hand-over run under the guard "save window (core/options/save_host)";
// when it trips the window closes, the screen is drawn again and Open returns false from then on (OpenOr then calls the
// game's own dialog and tells the player to restart). The preview has a guard of its own (core/options/save_preview_loader): when it trips,
// only the preview is gone. So has the export ("save window's export"): when it trips, only the export button is gone.
//
// Export (ExportGame): Load's button for a file of the other extension; the export runs at the next game loop pass, as
// a load or a save does (the game's question box runs a loop of its own), then the window opens again on that file with
// a line below the preview saying what happened.
//
// The clipboard (the name and filter boxes' Ctrl+C, X, V): Windows' own, as Unicode text; a clipboard that cannot be
// opened (another program holds it) or holds no text is as an empty one (logged).
//
// Which file: a row is its file's own name (core/save/file_names), and what is done with the row is done with that file:
// Delete by that name; reading, the preview and the export only where the path given to the game names that same file. A
// file whose own name the game cannot have is known to it by another (file_names::StandIn), where the game layer says
// that it reads and writes such files (StandIns_fn); the player only ever sees the file's own.
//
// The name a save starts with is English letters (core/save/plain_name), whatever the language and the city's name, so
// that every Windows can write it.
//
// Threads: the game thread only.
#pragma once

#include <string>
#include <vector>

#include "core/input/ime.h"
#include "core/options/options_host.h"
#include "core/options/pause_menu.h"
#include "core/options/save_files.h"
#include "core/options/save_minimap_sg3.h"
#include "core/options/save_preview_loader.h"
#include "core/options/save_window.h"

namespace core::options::save_host {

// Whether a save of the other extension can be exported to one the original game reads (and why not).
enum class Exportable {
    Yes,
    Damaged,      // it does not check out
    WentPast,     // the city ever had more than the original game's counts
    HomeWentPast, // a colony's home city did
    HomeTooLarge, // a colony's home city is larger than the original game's save takes along with it
    HomeMissing,  // a colony's home city is not in the file: the original game would have none to go back to
};

// The export (Load window): a file of the other extension is written as "<name>.sav", the same bytes the original
// game itself would have written for that city, with the file's last write time (so that, while the game layer reads
// the newer of the two and the other one in the same second, the other one is still read). A ".sav" of that name is
// replaced only after the game's own question for saving over a file. The game layer gives:
struct ExportGame {
    using Check_fn = Exportable (*)(const std::string &path); // path: the folder and the file (its whole bytes read)
    // The bytes for the original game, or false with why (for the log): what Check says, and the bytes.
    using Bytes_fn = bool (*)(const std::string &path, std::vector<unsigned char> *out, std::string *why);
    using Ask_fn = bool (*)(); // the game's own "saving over a file?" question: true for Yes

    ExportGame(Check_fn check, Bytes_fn bytes, Ask_fn askReplace) : check(check), bytes(bytes), askReplace(askReplace)
    {
    }

    Check_fn check;
    Bytes_fn bytes;
    Ask_fn askReplace;
};

struct SaveGame {
    using Text_fn = std::string (*)();
    using Texts_fn = void (*)(SaveTexts *texts); // the game's titles (by SaveMode) and its "File does not exist"
    using Confirm_fn = bool (*)(SaveMode mode, const char *name); // true: the game read or saved it
    // A file of the other extension, listed with the .sav files: whether it can be read and its line for the player
    // (Entry::openable and note; path: the folder and the file).
    using Classify_fn = void (*)(const std::string &path, save_files::Entry *e);
    // The file the player chose to load (the folder and the file, with its extension), just before Confirm hands
    // its name to the game: when both extensions are there, the game layer reads this one.
    using Chosen_fn = void (*)(const std::string &path);
    // After a Load that Confirm says was not done (called once each time). True with why: nothing was read, the game is
    // still at the menu the window was opened from, and the window opens again with why for the player. False: there is
    // nothing to show here (the game layer has told the player in the city, or the game said something itself).
    using Refused_fn = bool (*)(std::string *why);
    // Whether the game layer, as things are now, reads a file known by a name that stands for it and saves over it: the
    // game itself would not find it.
    using StandIns_fn = bool (*)();

    SaveGame(const pause_menu::PauseGame &pause, Text_fn folder, Text_fn cityName, Text_fn lastName, Texts_fn texts,
             Confirm_fn confirm, save_files::ExtraLetters extra, Font messageFont,
             options_host::OptionsGame::Frame_fn frame, const char *otherExtension, Classify_fn classify,
             Chosen_fn chosen, const ExportGame *exporting, StandIns_fn standIns, Refused_fn refused = nullptr)
        : pause(pause), folder(folder), cityName(cityName), lastName(lastName), texts(texts), confirm(confirm),
          extra(extra), messageFont(messageFont), frame(frame), otherExtension(otherExtension), classify(classify),
          chosen(chosen), exporting(exporting), standIns(standIns), refused(refused)
    {
    }

    const pause_menu::PauseGame &pause; // the painter, origin, drawing, redraw, sounds (as the options window)
    Text_fn folder;    // the saves folder (the game's own save_dir_path: no '\' at the end; one is added)
    // The player's city ("" when there is none): Save's starting name. A city of the game by its English name
    // (core/lang/originals), whatever the language.
    Text_fn cityName;
    Text_fn lastName;  // the name last read or saved ("" none): Save's starting name without a city name
    Texts_fn texts;
    Confirm_fn confirm; // hands the name to the game's dialog code (Load, Save)
    save_files::ExtraLetters extra; // the letters the game's text box takes beyond ASCII
    Font messageFont; // a message in place of the title, as the game's dialog shows "File does not exist"
    options_host::OptionsGame::Frame_fn frame; // the game's picture (the one under the window is put back)
    const char *otherExtension; // also listed (".svx": a larger city's save), or nullptr: only ".sav"
    Classify_fn classify;       // for those files (nullptr with no other extension)
    Chosen_fn chosen;           // nullptr: the game layer does not need it
    const ExportGame *exporting; // the export of the other extension's files; nullptr: none (no button)
    StandIns_fn standIns;        // nullptr: it never does
    Refused_fn refused;          // nullptr: a Load that was not done closes the window
};

// The selected save's preview (core/options/save_preview_loader): the game layer's reader and minimap pictures; on
// the game thread, the city's name and the date in the game's own words and the campaign's name as the game shows it
// (it starts as stored); and the icons of the population and the funds, a header group's first picture of a pack in
// the game's folder (read once when the window first opens, kept for the run; one not read: the numbers go without).
struct PreviewGame {
    using Words_fn = void (*)(const save_preview::Preview &p, std::string *city, std::string *date,
                              std::string *campaign);

    PreviewGame(save_preview_loader::Read_fn read, save_minimap::Sg3Setup art, Words_fn words, std::wstring iconPack,
                int populationIcon, int fundsIcon)
        : read(read), art(std::move(art)), words(words), iconPack(std::move(iconPack)), populationIcon(populationIcon),
          fundsIcon(fundsIcon)
    {
    }

    save_preview_loader::Read_fn read;
    save_minimap::Sg3Setup art;
    Words_fn words;
    std::wstring iconPack; // the .sg3's path in the game's folder (e.g. DATA\x.sg3)
    int populationIcon, fundsIcon; // header groups
};

// The game's folder (the exe's, ending in '\'; empty when it cannot be found): for the game layer's MinimapSetup.
std::wstring GameFolder();

// Start-up, before the settings are loaded: [ui] save_window_sort (the order the window starts in).
void RegisterSettings();

// Game layer, once, after its Painter's art is checked.
void Attach(const SaveGame &game);
// The same when the game's functions that open its dialogs are all hooked; else (false, logged) none opens ours: those
// that are hooked go on to the game's own.
bool AttachWhen(bool hooked, const SaveGame &game);
bool Available(); // attached and not switched off after an error
// Game layer, once after Attach (game thread): previews from then on. Without it the right side shows the file's name
// and time only.
void AttachPreview(const PreviewGame &game);
// For PreviewGame::Words: a date as both games' top panels write it, from the game's words: before the common era (year
// below 0) the month, the year's number and `before`; else the month, `after` and the year.
std::string DateText(const std::string &month, int year, const std::string &before, const std::string &after);

// Game thread (the game's File menu function): opens the window. false: not available (call the game's dialog).
bool Open(SaveMode mode);
// The same for the game layer's detours: ours, or the game's own dialog (theirs). Once ours is off after an error, Load
// and Delete tell the player to restart the game, as the game's dialog lists no file of the other extension: the
// player's saves look gone. Told after theirs, when that dialog's screen is up: a text posted in the city would wait
// until the player is back there. Not for Save, which still works: nobody should leave without saving.
void OpenOr(SaveMode mode, void (*theirs)());
// Before the game layer's pause menu item calls the File menu function: the window it opens goes back to the pause menu
// when it is closed (Cancel) or a save is done (a load goes to the city).
void FromPauseMenu();
bool IsOpen();

// For core/options/options_host (one input slot): this window's input while it is open.
void HandleMessage(UINT m, WPARAM w, LPARAM l, int x, int y);
// The same, for text from an input method (core/input/ime): the window's box while it is open.
core::input::ime::Wanted TextWanted();
void Composing(const std::wstring &text, size_t cursor);
bool Typed(const std::wstring &text); // true: the box took all of it
bool ClickFinishes(int x, int y);
bool TextPlace(RECT *where); // in the mode's coordinates
// Before the game's frame is presented: draws the window over it (options_host passes it on while this is open).
void OnPresent(unsigned long caller);

// The start of each game loop pass: hands a chosen name to the game (see the header), or exports a file.
void RunPending();

// The export itself, without the window or the question (the window's export after the player said Yes; an automatic
// run's check): writes "<folder><name>.sav" from the file at path (the folder and the file) through core/save/replace
// and gives it the file's last write time. False with why: nothing written (a .sav that was there stays, unless only
// the time could not be set: then the new one is removed, so that no .sav newer than the file is left). A .sav there
// that is newer than the file (a later second) goes to the Recycle Bin first; when it cannot, it stays and nothing is
// written.
bool ExportFile(const std::string &path, const std::string &target, std::string *why);

// For the offline tests: while on, setting the exported file's time fails.
void SetExportTimeFailsForTest(bool on);
// For the offline tests: what moves a file into the Recycle Bin (Delete, and a newer .sav before an export replaces it;
// nullptr: the real one, save_files::ToRecycleBin).
using Recycle_fn = core::options::save_files::Removed (*)(const std::wstring &path);
void SetRecycleForTest(Recycle_fn recycle);

} // namespace core::options::save_host
