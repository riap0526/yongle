// Autosaves the player can shape (Yongle and Pericles): how often the game saves the city by itself, older autosaves
// kept instead of overwritten, and (Pericles) a faster compression for the autosave so the game does not stop for
// half a second each time.
//
// How the games autosave (both the same, the game layer gives the addresses): one function after every simulation
// tick (sim_after_tick) looks at a request word. 0 = the start of a mission: saved whatever the game's Autosave
// option says (the game's "replay mission" reads that file). 2 = the month-end job asked for the half-yearly autosave
// (months 0 and 6 in Zeus, 1 and 7 in Emperor): saved unless the game's Autosave option is off, which leaves it at 2.
// 1 = done. The file name is one of the game's texts (group 53), chosen by the kind of game and, in Emperor, by the
// half of the year. Nothing is saved in the map editor (and in an Emperor multiplayer game, which sets 1).
//
// What we add, in the game layer's sim_after_tick detour, before the game's own function runs:
//   1. How often (gameplay.autosave_interval, months: 1, 2, 3, 6 or 12; 6 = the game's own, then nothing changes).
//      Every interval divides 12, so whether a month is due is (month - the game's first month) mod interval. A month
//      counts as new only when it is the last one seen + 1 (the year the same or one more): a load, the start of a
//      mission or the DLL just loaded only record it. A new month that is due sets the request to 2; one that is not
//      due turns the game's own 2 into 1. A request of 0 (the start of a mission) is never touched.
//   2. Which file the game is about to write: the game's own rule, from its own memory and texts. Wrong at worst means
//      one copy more or less is kept; the game writes what it always writes.
//   3. How many autosaves (gameplay.autosave_count, 2..10: the newest and the older copies, which are one fewer;
//      an automatic run may also ask for none, the game's own names). The later autosaves are numbered, the
//      newest always _1: the name the game would use loses its number, if it has one, and gets _1 (Emperor's
//      autosave_2 and Zeus's autosave_history both become <base>_1), so the half of the year no longer picks the
//      file. Before the game writes <base>_1, the copies _2, _3, ... move up by one (the one past the number kept is
//      deleted, for good: there would be one more in the Recycle Bin at every autosave), and _1 is copied to _2.
//      The game itself is given the new name (TextSelect, while its function asks for the file's text), so the
//      file it records as its last save, which "Resume" opens, is the one it wrote. The save at the start of a
//      mission in the main kind (the replay file, which the game opens by its own name) keeps its name, and its
//      older copies are <name>-old1, -old2, ... the same way. A copy, not a move: the newest file stays until the
//      save itself replaces it, and our own format is replaced in one step, so a failed write leaves last time's. (The
//      game's own writer, when ours is off after a fault, empties the file first.) The copies move up once for each
//      save written: while none can be (a full disk) the newest and its copy are the same, and the older ones stay. A .sav
//      and a .svx of one name (an exported save, or one the game wrote without us) are one place: both are copied, both
//      move up, and both are deleted with it. No older copies (only an automatic run) changes nothing: the game's own
//      names.
//   4. The game's function, with "an autosave is being written" set for the block writer (FastBlocks).
//
// Faster compression (Pericles): the game compresses each block of a save with PKWARE DCL "implode" and a search
// without a limit, about half a second for a city. While an autosave is written, the game layer's block writer
// detour calls Block, which compresses with a shallower search (zip_compress_fast, about 20 times faster, a few
// percent larger), checks the result by unpacking it again, and writes it in the game's own block format (the
// length, then the data). Any fault, a check that fails or a result not smaller than the data: the block is written
// stored, as the game itself does when its compression does not help (0x80000000, then the data). Saves made by the
// player are the game's own, byte for byte.
//
// Automatic runs (the unattended smoke test, its traces, comparisons and scans: core/diag/autorun Requested())
// always run as the original game (interval 6, no copies, the game's compression), whatever the settings file says,
// unless the run's environment asks (IMPRESSIONS_AUTOSAVE="<interval>,<keep>,<fast|original>", e.g. "1,2,fast").
// The state and its source are logged at Attach and on every change ("<game>: autosave: interval <n>, keep <n>,
// compression <fast|original> (<why>)").
//
// Failures: every part is guarded; a fault switches the feature off (the game's own autosave from then on), a copy
// or a move that fails is logged and the rest of the copies are left as they are (the game saves as always).
// Game thread. Nothing here knows a game's addresses.
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstddef>
#include <string>

#include "core/diag/guard.h"

namespace core::save::autosave {

// The texts (indices in the game's text group) the game names its autosaves by.
struct Names {
    int replay;      // the start of a mission, in the main kind of game
    int history[2];  // the main kind's later autosaves: the first half of the year (month <= 5), the second half
    int other[2];    // every autosave of the other kinds of game, by half of the year as above
};

// Where the game keeps what its autosave looks at (addresses through core/hook/site's image shift). Every field is
// given.
struct Layout {
    const char *log;              // the log lines' prefix, e.g. "zeus"
    core::diag::Feature *feature; // the game layer's; switched off on a fault
    DWORD editor;                 // int: 1 in the map editor
    DWORD request;                // int: the autosave request (0, 1, 2)
    DWORD autosaveOff;            // int: not 0 when the game's Autosave option is off
    DWORD kind;                   // byte: the kind of game; mainKind is the one with a replay file
    int mainKind;
    DWORD month;                  // int: 0..11
    DWORD year;                   // int
    DWORD multiplayer;            // int: not 0 in a multiplayer game (no autosave); 0: the game has none
    int firstMonth;               // the first month the game itself autosaves in (its half-yearly ones are this + 6)
    int textGroup;                // the group of the file names
    Names names;
    const char *(*text)(int group, int index); // the game's text (read only)
    const char *(*folder)();                   // the game's saves folder, with or without the ending '\'
    bool fastBlocks;                           // the game layer hooks the block writer (Block)
    DWORD selectedText;                        // const char *: where the game's text select (TextSelect) keeps it

    constexpr Layout(const char *log_, core::diag::Feature *feature_, DWORD editor_, DWORD request_,
                     DWORD autosaveOff_, DWORD kind_, int mainKind_, DWORD month_, DWORD year_, DWORD multiplayer_,
                     int firstMonth_, int textGroup_, Names names_, const char *(*text_)(int, int),
                     const char *(*folder_)(), bool fastBlocks_, DWORD selectedText_)
        : log(log_), feature(feature_), editor(editor_), request(request_), autosaveOff(autosaveOff_), kind(kind_),
          mainKind(mainKind_), month(month_), year(year_), multiplayer(multiplayer_), firstMonth(firstMonth_),
          textGroup(textGroup_), names(names_), text(text_), folder(folder_), fastBlocks(fastBlocks_),
          selectedText(selectedText_)
    {
    }
};

// The environment variable an automatic run sets to ask for the feature: "<interval>,<keep>,<fast|original>".
constexpr const wchar_t *kRunVariable = L"IMPRESSIONS_AUTOSAVE";

// From the game layer's register_settings: [gameplay] autosave_interval and autosave_count (the same texts in every
// game).
void RegisterSettings();

// From the game layer's attach, once its hooks are in (installed true) or not (false, with why). Logs the state.
void Attach(const Layout &l, bool installed, const char *why);

// The game's sim_after_tick detour: original is the game's function (__cdecl, no arguments).
void AfterTick(const Layout &l, void(__cdecl *original)());

// The game's text select detour (__cdecl(group, index): the game's text, also kept at selectedText; sim_after_tick
// gets its file name this way). original is the game's function. Returns the text the game goes on with: the
// numbered name while sim_after_tick asks for the file it writes now, else the game's own.
using TextSelectOriginal = const char *(__cdecl *)(int group, int index);
const char *TextSelect(const Layout &l, int group, int index, TextSelectOriginal original);

// The game's block writer detour (Pericles: the file, the data, its length; returns what the game's would). original
// is the game's function; write is the game's own _write (__cdecl: the file, the bytes, their count). limit: the
// largest block the game writes (it returns 0 for a larger one without writing).
using BlockOriginal = int(__cdecl *)(int file, const void *data, int size);
using GameWrite = int(__cdecl *)(int file, const void *data, unsigned size);
int Block(const Layout &l, int file, const void *data, int size, int limit, BlockOriginal original, GameWrite write);

// What the feature does now (the settings, or the automatic run's own values).
struct Effective {
    int interval = 6;
    int keep = 0;
    bool fast = false;
};
Effective Now();

// True while the game's sim_after_tick runs from our detour and faster compression is on: the saves written now are
// autosaves (the larger-save writer asks this to pick its compression).
bool Autosaving();

// The faster compression as a compressor of the larger-save writer (bool (*)(in, inLength, out, outLength)): false
// when it cannot (the output does not fit, or the check by unpacking it again fails). outLength: the room in, the
// length out.
bool FastImplode(const unsigned char *in, int inLength, unsigned char *out, int *outLength);

// ---- The rules alone (no game memory), for the offline tests. ----

// What sim_after_tick looks at.
struct Seen {
    int editor = 0, request = 1, autosaveOff = 0, kind = 0, month = 0, multiplayer = 0;
};
// The text index of the file the game writes now, or -1 when it writes none.
int Predict(const Layout &l, const Seen &s);

// Whether month/year is the month after lastMonth/lastYear (the year the same, or one more).
bool NewMonth(int lastMonth, int lastYear, int month, int year);

// The request after the interval's rule (newMonth: NewMonth said so for this call).
int Steer(int request, bool newMonth, int month, int firstMonth, int interval);

// folder + the game's file name, with one '\' between them.
std::string Join(const char *folder, const char *name);

// Keeps keep older copies of the file at path (its extension .sav or .svx; the other one looked at too) as
// <name>-old1 ... Returns what happened; on Failed, why says which file and the error. Unwritten: the file is the same as
// its newest copy, so no save was written since the last time, and the copies stay as they are. The two formats of a name
// are one place and stay together.
enum class Rotated { Nothing, Kept, Unwritten, Failed };
Rotated Rotate(const std::string &path, int keep, std::string *why);

// The same for a numbered file: path is <base>_1.<ext>, the copies <base>_2 ... <base>_<keep + 1>.
Rotated RotateNumbered(const std::string &path, int keep, std::string *why);

// Whether the file at path, one the game names by itself, may be deleted for good once a newer save stands beside it: it
// is the same as its newest copy, or no copies are kept (only an automatic run). Else nothing else holds that city.
bool MayGo(const std::string &path);

// The numbered name of the game's file name: its extension kept, a trailing _<digits> dropped, then _1 ("autosave_2.sav"
// -> "autosave_1.sav", "autosave_history.sav" -> "autosave_history_1.sav"). False when it does not fit in size.
bool NumberedName(const char *name, char *out, std::size_t size);

} // namespace core::save::autosave
