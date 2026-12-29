// Every save of the city written as ".svx" (core/save/svx) and read back from it; a file the game wrote (".sav") is
// read as before. A test run that needs the game's own files switches it off (IMPRESSIONS_SAVE_SVX=off): nothing is
// hooked then.
// Emperor.exe 1.0.1.0 (SHA256 6373328bfc5c4886d9abc9544eb706e89e7d465b18176ea8205fe27aaee53c0e).
//
// The file holds the game's own save, whole (the game's zlib container as save_game_save wrote it), and what that
// container has no room for: the routes from number 1,000 on, with the larger tables (games/emperor/larger_tables).
// The longer building and figure lists need nothing of their own: the game writes each list with its length. The
// header marks a city that has or ever had more than the game's own counts: such a file is never read with those.
//
// Writing (save_game_save 0x534880, the game's only writer of a city):
// - A multiplayer game's save is left to the game whole: another computer reads that file.
// - The game's save_game_save writes "<file>.svx.part". A city past the game's counts gets its lists written up to the
//   last slot in use, or still holding an object of a class of its own (some animals are left so while the map still
//   names them); any other city's lists are cut to the game's counts, so the bytes are the game's own.
// - The game does not check that its writing worked: a full disk makes MFC throw a C++ exception nobody catches, which
//   ends the game with the file it was replacing already lost. While the game writes the part for us, on this thread,
//   the function that throws it (AfxThrowFileException 0x77cb64) only notes the failure and returns; every place that
//   calls it goes on when it does. Then the part is deleted, the old file stays and the player is told. Any other
//   C++ exception (no memory) ends the game as it does without us; the old file is still whole.
// - "Game saved" (city_warning_show 7, which the game shows before we know whether our file is written) is held back
//   by the Warnings switch, which the game writes into Emperor.inf at exit: it is put back on every way out.
// - The part is walked block by block and must end where its last block does; the game does not look at its
//   compressor's answer, and a failed block shows by its length.
// - Then core/save/replace, and the save of the other format under the same name goes: a name the player gave into the
//   Recycle Bin, a name the game writes by itself for good, or not at all while there is no copy of it (core/save/autosave).
// - The city kept for the campaign's next mission ("<name>cNN.dat") is written as "<name>cNN.svc", so that the game
//   without us finds no file instead of reading ours as a very old save. The one replaced is kept as ".svc.bak", the
//   game's own as ".dat.bak". When it cannot be written, those of an earlier time are renamed so too: a later mission
//   would start with that city, and no save says that it is the wrong one.
// - A fault in our writer switches it off: a city that always fitted the game's counts is then saved by the game as
//   ".sav", any other is not saved and the player is told. The city kept for a later mission the game then writes beside
//   the one there is, which stays when the new one does not check out.
//
// Reading (save_game_load 0x534a30, hooked by games/emperor/game_load, which asks here first):
// - The game clears the city before it opens the file, so everything is checked before the game is called: the whole
//   file, and every block unpacked. A file refused leaves the city as it was, and the player is told.
// - ".sav" not there, or older than the ".svx" of the same name: the ".svx" is read.
// - A ".sav" is checked too: every block there and unpacking to its length and sum. The game itself ends on most
//   damaged ones, with whatever was not saved.
// - The game reads its own save from "<file>.part". When its game_serialize (0x52fda0) returns from that file, the
//   routes past the game's count are put back (reading the building list cleared them) and the city is marked.
// - The city of the campaign's last mission is opened by the start of a mission itself (0x42e7cd), after it cleared
//   the city: a file refused there is "not there" for the game, which goes to the campaign menu without a word; the
//   save window's part says why (TakeNoCity).
//
// A file whose own name the game cannot have (core/save/file_names, StandIn) is ours to read and write: the game gets
//   its ".sav" as a copy, "<name>.sav.part", as it gets the game's save in a ".svx". Without our reader or writer such
//   a file is not read, and nothing is saved under such a name.
//
// The other places that look for a save by the game's name find ours too: the file dialog's two looks (0x401a58,
// 0x401b09), the lost mission's (0x42f456), the campaign menu's Resume (0x5166a3) and Load (0x516660), and the command
// line's "/sg=<file>" (0x474fbb, 0x474fd8): a ".svx" named there is read itself, a ".sav" as any other name. Deleting a
// player deletes our files in the player's folder.
//
// The save window (games/emperor/save_window): lists ours beside the game's own, says which cannot be read, and exports
// one as the game's own ".sav": the bytes the game wrote for that city, as they are. A city that ever went past the
// game's counts cannot be exported (the game would cut it short).
//
// Game thread.
#pragma once

#include "core/options/save_host.h"
#include "games/emperor/save_preview.h"
#include "games/emperor/site.h"

#include <cstddef>
#include <string>
#include <vector>

namespace emperor::save_svx {

using SaveGame_fn = int(__cdecl *)(const char *);

// The environment does not switch it off.
bool Wanted();
// The places hooked or patched here have their known bytes (before anything moves).
bool SitesMatch();
// larger: the larger tables are in with the larger counts. writable false: a hook they need is missing, no game is
// saved in this run. False: something could not be installed (the log says what follows).
bool Attach(bool larger, bool writable);
// Attached: saves go through Save.
bool On();

// On and not switched off: files of ours are read as well as kept from the game.
bool Reading();
// As things are now, files known to the game by a name that stands for them are read and written.
bool StandIns();
// The save window lists files of ours: whatever the player picks is read or refused with its reason (also while Reading()
// is false: start the game again).
bool Lists();

// Once for every pass of the game's loop: the file a load that ended in an error left open is let go.
void LetGo();

// What save_game_save's detour runs; returns what save_game_save returns (0 written). caller: the return address.
int Save(const char *path, DWORD caller, SaveGame_fn game);
// The last Save did not write its file.
bool LastSaveFailed();

// Before the game reads a save: the path to give it, or nullptr when the file is refused (the player told, nothing of
// the game touched; the load then "could not open the file"). The path itself when not On(). After the game's function
// returned r: EndLoad.
const char *BeginLoad(const char *path);
void EndLoad(int r);

// A save refused at a menu: the game looks at no result of save_game_load and goes to the city, and our notices show
// only there. Whoever starts such a read calls HoldRefusal just before it and TakeRefusal after: true when the read was
// refused, with the file and the reason for the player, which was then not posted as a notice. It holds for the next
// read only (a read that never came leaves nothing behind once TakeRefusal is called).
struct RefusedSave {
    std::string path; // the folder and the file that was to be read (its own extension)
    const core::lang::Str *why = nullptr; // core/ui/notice_text
    bool emptied = false; // the game had begun: the city that was open is gone
};
void HoldRefusal();
bool TakeRefusal(RefusedSave *out);
// A mission left at its briefing did not start, because the city it starts with, of an earlier mission, could not be
// read: true once, with the file and the reason; why nullptr: there is no such file. The game goes to the campaign menu.
bool TakeNoCity(RefusedSave *out);
// The city of the mission just won could not be kept, and a later mission goes on with it: true once. *restart: won
// again before the game is started again, it would not be kept either.
bool TakeCityNotKept(bool *restart = nullptr);

// A save read from the file alone, checked to its end as a load would check it (nothing of the game's is touched, no
// file written).
struct Blocks {
    std::vector<unsigned char> bytes;   // the whole file
    std::vector<unsigned char> mission; // the mission's record in it (0xc5cee4, 0x164 bytes); empty: not readable that far
    bool ours = false;                  // our format
    bool otherVersion = false;          // of another version of the game, laid out otherwise: the mission is not looked for
    const core::lang::Str *refusal = nullptr; // why a load would not take it (core/ui/notice_text); nullptr: it would
};
// False: there is no such file.
bool ReadSave(const std::string &path, Blocks *out);
// The city kept for a later mission, by the game's name for it ("<name>cNN.dat"): the file the start of that mission
// would open. False: it would find none (also when only one of an earlier time is there).
bool ReadKeptCity(const std::string &path, Blocks *out);

// ---- The save window ----

// The file the player chose (the folder and the file, with its extension): the next load of a save of that name reads
// it and not the newer of the two. Used once, by the next load of any save, whatever its name; "" forgets it. The city of
// a campaign's last mission neither uses it nor forgets it.
void ChooseFile(const std::string &path);
// The line for a .svx file (path: the folder and the file) and whether it can be read: from its header and size only
// (the whole file is checked when it is read).
void Classify(const std::string &path, core::options::save_files::Entry *e);
// Whether a file of ours can be exported (its whole bytes read and checked, nothing unpacked), and its bytes for the
// game. The bytes only when the lists in them, as far as they can be followed, have the game's own lengths.
core::options::save_host::Exportable ExportCheck(const std::string &path);
bool ExportBytes(const std::string &path, std::vector<unsigned char> *out, std::string *why);

// An automatic run's check of the export (autorun action): the city saved by the game's own writer, saved as .svx and
// exported, and saved by the game's own writer again; the export and the last one must be the same bytes. The first is
// there because the game's saving changes the city once (a hero whose figure is gone is cleared after it was written), so
// that only saves after it are alike; first false leaves it out (to see that the check finds the difference). The log
// has it ("save export check: ..."); the files are removed (kept under other names when they differ). exportFile:
// core/options/save_host ExportFile. False with why: it could not be run.
using ExportFile_fn = bool (*)(const std::string &path, const std::string &target, std::string *why);
struct ExportRun {
    bool compared = false, same = false;
    size_t differing = 0;      // bytes, the export and the game's save after it (a longer one's rest counted)
    size_t firstDiffering = 0; // ... the game's save before it and the export
};
bool ExportCheckRun(ExportFile_fn exportFile, bool first, ExportRun *out, char *why, int size);

// ---- The offline tests ----
const Detour *Detours(int *count);
const Site *const *SitesForTest(int *count); // every place Attach checks before it changes anything
void SetForTest(bool on, bool larger, bool writable); // as Attach would, and the feature on again after a fault
void SaveHookMissingForTest();                        // as when Attach could not hook the game's save
void ReadingOffForTest();      // as after a fault
void SetCheckFaultForTest(bool fault); // true: the look at the game's own save before the game reads it faults
bool GameSaveUnpacks(const std::vector<unsigned char> &file, std::string *why); // what that look asks
bool PatchLooks(bool reads);   // the part of Attach that changes the calls (reads false: a hook is missing)
int MissionBeginForTest(DWORD caller);
void SetWalkForTest(save_preview::Walk_fn walk); // nullptr: the real one
void ForgetForTest();                                  // a test's originals (SetOriginalsForTest) forgotten
struct Originals {
    SaveGame_fn saveGame = nullptr;
    int(__cdecl *serialize)(void *, int) = nullptr;
    int(__cdecl *missionBegin)() = nullptr;
    void(__cdecl *campaignMenu)() = nullptr;
    void(__stdcall *throwFile)(int, long, const char *) = nullptr;
};
void SetOriginalsForTest(const Originals &o);
int __fastcall OpenLinkedForTest(void *file, void *, const char *path, DWORD mode, void *exception);
BOOL __stdcall RemoveFolderForTest(const char *folder);
bool StartTakesForTest(const char *path); // the command line's two calls, as cmdline_parse makes them
// The game's own container (0xfedcbaaa, then blocks of 0xabcdefff, packed length, unpacked length, zlib): where its
// last block ends; false with why when a block does not check out. Nothing is unpacked.
bool ContainerEnd(const unsigned char *data, size_t size, size_t *end, std::string *why);

} // namespace emperor::save_svx
