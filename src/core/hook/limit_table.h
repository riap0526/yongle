// A table of the game that can move to memory of our own and get more records there (core/hook/relocate.h), named as
// one thing: where its records start now, how many it has now. For code that computes addresses from a record number.
//
// Map() (core/hook/site.h) sends an address to its new place by its value. That is right for every record the game
// has room for, but not past the last one: "old start + number * size" then lies in the next table, and Map() sends it
// there. A LimitTable takes the new start first and counts from it, so every number is right:
//
//   const u32 at = kSomeTable + number * kSomeTable.size + kField; // the table's new start, then the record
//   value = *At<volatile u16>(at);                                 // At() leaves an address already moved alone
//
// The sum is an address the game's code would hold in a register, moved like the game's own (no Map() of it, even when
// it is returned or passed on). Nothing moved: the game's own address, and the same code as with a plain constant
// but for reading where the table is.
//
//   - A loop over the records ends at End() (or runs to Count()), never at an address or a number written out.
//   - Take it where it is used: a constant at namespace scope is computed when the DLL is loaded, before the tables
//     move. The memory a replaced function declares (core/reimpl Region) is such a constant: it keeps the game's own
//     address and count (kSomeTable.address, kSomeTable.count), which core/reimpl maps when it uses them.
//   - A table that does not move needs none of this; its address never goes through Map().
//   - At() maps the sum once more, by its value. The new place is so far from the old one that no 16-bit number brings
//     the sum back there, nor one with a second one inside the record (core/hook/relocate.h, Table::entry); a 32-bit
//     number that is broken still can.
#pragma once

#include "core/hook/site.h"

namespace core::site {

// How many records a table has now, for the tables that got more (start: the game's own address of record 0). Set once
// with the moved ranges (site.h), never changed after; none when no table was enlarged.
struct EnlargedTable {
    DWORD start, count;
};
inline const EnlargedTable *g_enlarged = nullptr;
inline int g_enlargedCount = 0;

// The bytes each moved range (g_moved, in its order) has room for now: its own size (to - from), or more when the
// counts grew (a grown matrix: each row). Set with the moved ranges; nullptr when nothing moved. For the memory a
// replaced function declares (core/reimpl), which names the game's own records and grows with them.
inline const DWORD *g_rangeRoom = nullptr;

// The tables lie in the larger layout (each at its own distance from where it was), with more records or, to tell a
// wrong layout from a wrong limit, with the game's own counts: code that moves an address by its value is then right
// only for the records the game has (core/reimpl installs only the replacements on the game layer's list for it).
inline bool g_largerLayout = false;

// A run with the larger layout or its baseline (the same memory, nothing moved): what takes memory by the tables' size
// takes the same in both, or the game's own allocations would lie elsewhere and the two could not be compared (not the
// pictures of the whole city: a compared run takes none).
inline bool g_largerMemory = false;

// The counts of the larger layout while g_largerMemory holds (in the larger run and in its baseline alike, unlike
// g_enlarged): for what takes memory by the tables' size. nullptr otherwise.
inline const EnlargedTable *g_largerCounts = nullptr;
inline int g_largerCountsCount = 0;

struct LimitTable {
    DWORD address; // record 0, the game's own address
    DWORD size;    // one record, bytes
    DWORD count;   // the records the game has room for

    // Where record 0 is now (a game address: At() and Var<T> take it as any other).
    DWORD Start() const
    {
        return Map(address);
    }
    operator DWORD() const
    {
        return Start();
    }
    // How many records there are room for now.
    DWORD Count() const
    {
        for (int i = 0; i < g_enlargedCount; ++i) {
            if (g_enlarged[i].start == address) {
                return g_enlarged[i].count;
            }
        }
        return count;
    }
    // How many records the larger layout has room for, in the larger run and in its baseline alike (Count() in
    // any other run).
    DWORD LargerCount() const
    {
        for (int i = 0; g_largerMemory && i < g_largerCountsCount; ++i) {
            if (g_largerCounts[i].start == address) {
                return g_largerCounts[i].count;
            }
        }
        return Count();
    }
    // The address after the last record.
    DWORD End() const
    {
        return Start() + Count() * size;
    }
};

} // namespace core::site
