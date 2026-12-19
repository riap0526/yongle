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

// ---- The offline tests ----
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
