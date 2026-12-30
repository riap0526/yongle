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
//      a span so near the old place that a table's new start and a 16-bit number could reach it is not used: the
//      next one the system gives is tried, and in the end free places further up (eight places in all);
//   3. copy the tables' contents to the new place, rewrite the fields and the data words, restore the protection;
//   4. publish the ranges to core/hook/site.h: Map() sends a moved table's address to its new place for At<T>(),
//      Var<T> and the replaced functions' memory, Expected() adjusts the byte checks of hooks.
// Once moved, the game cannot go back (its code uses the new addresses): a feature that fails is switched off as
// always and the game's own function runs, which uses the new place too.
//
// With more records (Enlarge): each table gets its own new start, in the old order and with the old gaps, so what
// follows a table still follows it (the game reads, and writes, one record past some tables). A field's value is then
// its table's new start plus its old offset, except the listed ones (a loop's end is the new end), and the numbers of
// the code that are a table's limit are rewritten too. A matrix with longer rows is one moved range per row.
//
// What is done is the game layer's default (Requested), or what a test asks for with the environment variable
// IMPRESSIONS_LIMIT_TABLES; there is no setting for players:
//   off            nothing moves, the game's own tables;
//   moved          move the tables;
//   moved_guarded  move them and make the old place unreadable (a field the list missed then stops with an exception
//                  at its address instead of reading zeros);
//   reserved       reserve and commit the same memory but move nothing (the baseline the moved runs are compared to:
//                  the same allocations, the same environment);
//   enlarged, enlarged_guarded    move the tables and give them the larger counts;
//   enlarged_layout, enlarged_layout_guarded   the larger layout with the game's own counts (tells a wrong layout from
//                  a wrong limit);
//   enlarged_reserved  the baseline of those: the same memory reserved and committed, nothing moved.
// IMPRESSIONS_LIMIT_TABLES_NEAR=<0 to 9>, a test only: that many places, from the first on, are refused as if they were
// too near.
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>

#include "core/hook/limit_table.h"
#include "core/hook/site.h"

namespace core::relocate {

// A table to move, by its game addresses [from, to).
//
// entry: the bytes one step of a record number is (of a matrix: one cell of a row). The game keeps the numbers in 16-bit
// fields and does not check them, and Map() (site.h) decides by an address's value: were a table's new start plus a
// broken number's distance an address in the old place, Map() would move it a second time. So the new place is only
// taken where no table's start (of a matrix: no row's) reaches the old place of any table with a number from -32768
// to 32767 and 64 KB more on either side: some records are read at a second 16-bit number that is not checked either (a
// route's step), and both may be broken at once. A number broken in all its 32 bits can still reach it: nothing short
// of never mapping such a sum helps there, and the game's own code reads some unrelated memory with it.
struct Table {
    const char *name;
    DWORD from, to;
    DWORD entry;
};

// A field of the code to leave as it is although its value lies in or next to a moved table (it belongs to a table that
// is not moved, or it is a number and no address): its value must be in [low, high].
struct Kept {
    DWORD address, low, high;
};

// A dword of the data sections that holds the address value (a table's start): shifted like the fields.
struct DataWord {
    DWORD address, value;
};

// What some fields get in the larger layout instead of their own table's distance: the distance of table, and add
// bytes more (limit: that part only when the counts grow too, a loop's end).
struct Growth {
    int table;
    DWORD add;
    bool limit;
};

// A field of the plan with a growth of its own (an index into growths).
struct GrownField {
    DWORD address;
    int growth;
};

// A number of the code (width 4, or 1: the count of a shift) that is a table's limit (only rewritten when the counts
// grow), or a matrix's row length or the length of a block clear (rewritten with the layout).
struct Number {
    DWORD address;
    int width;
    bool limit;
    DWORD from, to;
};

// A table of rows that get longer: each row is a moved range of its own.
struct Rows {
    int table;
    DWORD rows, oldBytes, newBytes;
};

// The larger layout and counts. newSizes has one entry per table of the plan (bytes, at least the old size).
struct Enlarge {
    const DWORD *newSizes;
    const Growth *growths;
    int growthCount;
    const GrownField *fields; // sorted by address
    int fieldCount;
    const Number *numbers; // sorted by address, none within 4 bytes of a field or another number
    int numberCount;
    const Rows *rows;
    int rowsCount;
    const core::site::EnlargedTable *counts;
    int countCount;
};

// A field of the code and the table (an index into tables) its value belongs to.
using Field = core::site::MovedField;

// The game layer's list. fields are sorted by address; each field's add is an index into tables.
struct Plan {
    const Table *tables;
    int tableCount;
    const Field *fields;
    int fieldCount;
    std::uint64_t valuesHash; // FNV-1a (64 bits) of every field's value as 4 little-endian bytes, in the list's order
    const Kept *kept;
    int keptCount;
    const DataWord *data;
    int dataCount;
    DWORD codeLow, codeHigh; // the exe's code section, game addresses
    DWORD slack;             // how far outside its table a field's value may lie (a loop's end, a biased base)
    const Enlarge *enlarge = nullptr; // nullptr: the enlarged modes are refused
};

enum class Mode {
    kOff,
    kReserved,
    kMoved,
    kMovedGuarded,
    kEnlargedReserved,
    kEnlargedLayout,
    kEnlargedLayoutGuarded,
    kEnlarged,
    kEnlargedGuarded,
};

// IMPRESSIONS_LIMIT_TABLES (trailing spaces dropped): unset, the game layer's own default, when it is not set or
// blank; kOff when it says something else (logged).
Mode Requested(Mode unset);

// Whether a mode moves the tables into the larger layout.
bool Larger(Mode mode);

// The log's one line that says which limits this run has: now and the game's own (now the same: not larger). tested: the
// exe is the one the game's own numbers are known of; note: added to the line about larger ones.
struct Limits {
    int buildings, figures, routes;
};
void LogLimits(const Limits &now, const Limits &game, bool tested, const char *note = "");

// The whole move (the steps above). atEntry: called at the exe's entry point, before any of the game's code ran;
// tested: the exe is the one the list was made from. Returns true when the tables were moved.
bool Run(const Plan &plan, Mode mode, bool atEntry, bool tested);

// FNV-1a 64 of the 4-byte values of the fields (as Run computes it), for the offline tests.
std::uint64_t ValuesHash(const Plan &plan);

// The offline tests only: forget a move (the site.h ranges and the memory) so that another test can run.
void ResetForTest();

// The address space a move takes (the span Run reserves, the page before and after the tables included).
DWORD SpanBytes(const Plan &plan, bool larger);

// The offline comparison only: Run takes its span from reserve (given the bytes it needs; nullptr refuses) instead of
// from the system, in memory the comparison watches; the span is then never released. A place that may not be used is
// asked for again, eight times in all. nullptr: the system's again.
void SetReserveForTest(void *(*reserve)(DWORD bytes));

} // namespace core::relocate
