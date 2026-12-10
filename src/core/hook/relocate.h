// Moving some of the game's fixed-size tables to memory of our own, at the exe's entry point, before any hook.
//
// The game names each table by its absolute address, written in the code as the 4-byte displacement or immediate of
// an instruction (an exe without relocations). Moving a table is rewriting every such field, and every pointer to it in
// the data sections, by the distance it moved. The game layer gives the list (made from the exe it was tested with,
// fixed by that exe's SHA-256): the tables, every field with the table it belongs to, the fields that must stay as they
// are (a neighbouring table's loop end whose value falls in a moved table), and the data words to shift. Nothing here
// knows a game.
//
// The steps, all or nothing (a check that fails moves nothing, and the game runs as without this):
//   1. check: every field is in the exe's code and holds a value in or next to its table; the hash of every field's
//      value is the list's; every field to keep and every data word holds what the list says;
//   2. reserve one span of address space for all the tables (one distance for all: what lies between them keeps its
//      distance), and commit only the pages the tables use (a write into a gap is an exception, not a silent write);
//   3. copy the tables' contents to the new place, rewrite the fields and the data words, restore the protection;
//   4. publish the ranges to core/hook/site.h: Map() sends a moved table's address to its new place for At<T>(),
//      Var<T> and the replaced functions' memory, Expected() adjusts the byte checks of hooks.
// Once moved, the game cannot go back (its code uses the new addresses): a feature that fails is switched off as
// always and the game's own function runs, which uses the new place too.
//
// Switched by the environment only (IMPRESSIONS_LIMIT_TABLES), off by default:
//   moved          move the tables;
//   moved_guarded  move them and make the old place unreadable (a field the list missed then stops with an exception
//                  at its address instead of reading zeros);
//   reserved       reserve and commit the same memory but move nothing (the baseline the moved runs are compared to:
//                  the same allocations, the same environment).
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>

#include "core/hook/site.h"

namespace core::relocate {

// A table to move, by its game addresses [from, to).
struct Table {
    const char *name;
    DWORD from, to;
};

// A field of the code to leave as it is although its value lies in or next to a moved table (it belongs to a table
// that is not moved): its value must be in [low, high].
struct Kept {
    DWORD address, low, high;
};

// A dword of the data sections that holds the address value (a table's start): shifted like the fields.
struct DataWord {
    DWORD address, value;
};

// The game layer's list. fields are sorted by address; each field's range is an index into tables.
struct Plan {
    const Table *tables;
    int tableCount;
    const core::site::MovedField *fields;
    int fieldCount;
    std::uint64_t valuesHash; // FNV-1a (64 bits) of every field's value as 4 little-endian bytes, in the list's order
    const Kept *kept;
    int keptCount;
    const DataWord *data;
    int dataCount;
    DWORD codeLow, codeHigh; // the exe's code section, game addresses
    DWORD slack;             // how far outside its table a field's value may lie (a loop's end, a biased base)
};

enum class Mode { kOff, kReserved, kMoved, kMovedGuarded };

// IMPRESSIONS_LIMIT_TABLES (trailing spaces dropped): kOff when it is not set or says something else.
Mode Requested();

// The whole move (the steps above). atEntry: called at the exe's entry point, before any of the game's code ran;
// tested: the exe is the one the list was made from. Returns true when the tables were moved.
bool Run(const Plan &plan, Mode mode, bool atEntry, bool tested);

// FNV-1a 64 of the 4-byte values of the fields (as Run computes it), for the offline tests.
std::uint64_t ValuesHash(const Plan &plan);

// The offline tests only: forget a move (the site.h ranges and the memory) so that another test can run.
void ResetForTest();

} // namespace core::relocate
