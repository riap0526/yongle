// Yongle with larger tables: what the longer lists and the moved routes need besides the numbers of the code
// (games/emperor/relocation.cpp moves the routes and rewrites the numbers; core/hook/relocate.h). Only a run whose
// environment asks for it (IMPRESSIONS_LIMIT_TABLES); the game's own behavior otherwise.
//
// The building list (0x8c7630) and the figure list (0x10315d8) are lists on the heap: 16,000 and 8,000 slots instead
// of 4,000 and 2,000. The routes: 4,000 instead of 1,000. A city that stays within the game's own counts gets the same
// numbers as without this, and its save file is the same byte for byte:
//   - saving: each list's Serialize writes a copy of the list object whose end is the game's last slot (a copy, so
//     that an exception of the game's writing leaves the real list as it was); the routes' two save items keep their
//     sizes (the first 1,000);
//   - loading: the routes from 1,000 on are cleared and what is remembered below is forgotten, before the building
//     list is read; the game's own fill loop makes the building list 16,000 long; the figure list is filled up to
//     8,000 empty figures right after its last figure is read (the game's reading does not fill it);
//   - figure numbers: the game's ring of free numbers (1..1,999) stays as it is; only when it is empty is a number from
//     2,000 on given (the first slot whose figure is not in use), and such a number never goes back into the ring;
//   - a city that needs more than the game's counts is not saved (a notice says so), because the game's save file
//     cannot hold it: a building, figure or route past the game's last one in use, or ever given since the city was
//     loaded (something else may still hold its number);
//   - a building of several parts gets its numbers only where all of them fit in the list (the game's own search took
//     a start whose parts ran past the list's end, and made them through a call that throws): the game's "full";
//   - the length of the building list where the game uses it as the size of a buffer of 4,000 tiles: 4,000, as in the
//     game; figure_tick_index after the two loops over every figure: 2,000, as in the game.
// The capped variant (a test for cities whose building list is already full): the longer lists and the moved routes,
// but numbers given only within the game's counts, so the city can be compared with the game's own run step by step.
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace emperor::larger_tables {

// Every site the hooks use matches the known Emperor.exe. Before anything is moved.
bool SitesMatch();

// After the routes moved with the larger counts (relocation.cpp): installs the hooks. capped: numbers only within the
// game's counts (the route search's bound is put back, no check of several in a row, the figure numbers from 2,000 on are not
// given, building_create sees the list's end at 4,000). A hook that cannot be installed: no save in this run.
void Attach(bool capped);

// From the game layer's attach, in an automatic run that saves at a day: the "table full" record (a line in the log
// each time the game's own search finds no free building, figure or route number), also without the larger tables.
// Nothing when Attach already installed the hooks (they record it too).
void AttachFullRecord();

// After every tick (sim_after_tick): in a run with the larger counts, a check every 2,500 ticks that the slots past
// the game's counts are not in use (one log line).
void TickCheck();

// The slots past the game's counts in use now.
struct Extra {
    int buildings = 0, figures = 0, routes = 0;
    bool Any() const
    {
        return buildings || figures || routes;
    }
};
Extra Count();

// What the save check says now (also true when the check faults, now or before).
bool TooLargeToSave();

// For the automatic save at a day: write the lists whole (16,000 and 8,000 slots) while it is set; the player's saves
// are always cut back. And whether the last save_game_save was refused as too large.
void SetUncut(bool on);
bool LastSaveRefused();

// The shift test (only with the capped variant, only when the environment asks for it: IMPRESSIONS_LIMIT_SHIFT =
// "<buildings K>,<figures K>,<routes K>"): the city was saved by a tool with every building, figure and route number
// n moved to n + K, so that the game runs on numbers past its own counts while giving them in the same order as the
// game would give n. Building numbers are searched from K + 1 to K + 4,000, routes from K + 1 to K + 1,000; the ring of
// free figure numbers is rebuilt from K + 1,999 down to K + 1 after loading and keeps those numbers; the two route save
// items are 4,000 records; the automatic test save is written whole even past the game's counts; any other save (an
// autosave, the player's) runs the game's save whole into a scratch file of the same folder, never to its own name,
// since storing also changes the city; the check every 2,500 ticks looks at the slots outside K + 1 .. K + the game's
// count.
struct Shift {
    int building = 0, figure = 0, route = 0;
    bool Any() const
    {
        return building || figure || route;
    }
};
Shift ShiftNow();

// The shift test's watch on the list getter (0x47f1b0): a call on the building or figure list's vector with a number
// 1..K (one the save tool did not move) is kept by where it was called from; the places are logged before the test
// save.
void NoteStaleGet(const void *list, int number, const void *at);
// The shift test: the place in the game's animal list that the animals' search (0x59dbd0) writes, and that its
// callers use as a figure number, moved up by K (0, "none", left).
void ShiftAnimalPlace(int *out);
void LogStaleGets();

// After loading (figure_free_queue_rebuild 0x4e9fe0, after the game's function), with the larger counts: the figures
// from 2,000 on are counted the way the game counts those below 2,000 (0x4ebb40 and, for an effect, 0x417350); in the
// shift test the ring and the counts are made again from K + 1,999 down to K + 1. Called by the hook of
// games/emperor/people_room, which owns that site; nothing unless Attach ran.
void AfterRebuild();
// That hook could not be installed: with the larger counts, no game is saved from this run (nothing otherwise).
void RebuildNotHooked();

// ---- The offline tests ----
void SetShiftForTest(Shift k);
bool UncutForTest(); // whether the lists are written whole right now
void ForgetStaleGetsForTest();
int StaleGetPlacesForTest(long *calls); // the places kept, and the calls counted at them
// How the test switches are read from the environment: asked (the variable there and not only spaces), valid, the
// K read; and whether the break variable names what.
bool ShiftAskedForTest(Shift *k, bool *valid);
bool BreakAskedForTest(const wchar_t *what);
#ifdef LARGER_TABLES_TEST_ENTRIES
// The shift test's start as the DLL runs it after the hooks are in (the capped variant set by ForgetForTest): checks
// every place it writes, then writes the first numbers, the route search's bound and the route save items' sizes.
void StartShiftForTest();
#endif
using Count_fn = void(__cdecl *)(int, int);
using EffectAdd_fn = void(__cdecl *)();
using RingClear_fn = void(__fastcall *)(void *, void *);
void SetRebuildForTest(Count_fn count, EffectAdd_fn effectAdd, RingClear_fn clear);
// The bodies the detours run, on the game's memory as it is (the test makes it).
int FreeFigureNumber(int ringAnswer);            // figure_free_pop's detour after the game's function
bool KeepsFigureNumber(int number);              // figure_free_push's detour: true when it goes into the ring
void FillFigureList(DWORD listObject);           // the figure list filled up to 8,000 slots
void ClearOnLoading();                           // before the building list is read
void NoteBuilding(int made), NoteRoute(int number);
void ForgetForTest(bool capped);
// The detours of figure_free_pop, figure_free_push and building_create on the game's objects (the game's functions as
// the image has them, or the trampolines).
int PopForTest();
void PushForTest(int number);
int CreateForTest(int kind, int x, int y, int inARow, int number);
// The game's functions the filling calls, replaced by the test's (nullptr: the game's).
using New_fn = void *(__stdcall *)(unsigned);
using FigureMake_fn = void *(__fastcall *)(void *, void *);
using PushBack_fn = void(__fastcall *)(void *, void *, void **);
void SetFillForTest(New_fn make, FigureMake_fn construct, PushBack_fn pushBack);
// The four calls of the building list's length that size a buffer of 4,000 tiles, made mov eax, 4000 (Attach does it);
// false when one is not the known call. And figure_tick_index put back to 2,000 when a loop over the figures ended
// past it (the detours of figure_tick_all and 0x4d6c40 do it after the game's function).
bool PutBufferLengths();
void TickIndexBackForTest();
// building_create's several-in-a-row check: where it goes on (the game's cmp and the rest) and the "full" exit; and the
// naked detour itself, for the test to jump to.
void SetRowForTest(void *next, void *full);
void *RowDetourForTest();
// The detours with the game's functions they call (the test gives its own or the image's).
using Serialize_fn = void(__fastcall *)(void *, void *, void *);
void SetSerializeForTest(Serialize_fn building, Serialize_fn figure);
void __fastcall BuildingSerializeForTest(void *list, void *, void *archive);
void __fastcall FigureSerializeForTest(void *list, void *, void *archive);
using SaveGame_fn = int(__cdecl *)(const char *);
int SaveGameForTest(SaveGame_fn game, const char *path);

} // namespace emperor::larger_tables
