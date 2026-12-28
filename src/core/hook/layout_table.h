// Numbers of the game's code and data that place what its windows show (rows, widths, frames), changed for a language
// whose texts need more room, and back: a table of rows, one window's rows together. The game layer gives the table;
// nothing here knows a game or a language.
//
// A row is a number of one, two or four bytes at the end of the instruction (or of the piece of data) it belongs to, and
// what it gets: value + d * grow / per. value is what the language needs (the original number where it needs nothing
// else), d how much wider the window is to be; so one place has one row, whatever is asked for. A row can also name
// something of ours: the function a call or jump goes to, or the address of a table.
//
// Set makes the game's code what is asked for, from whatever it is now: everything goes back first, then every window is
// written. It can be called again at any time (another language, another window size). With nothing asked for, every byte
// is the game's own.
//
// A window is written whole or not at all: before its first byte, all its instructions must be the known ones and all its
// numbers must fit. One that does not stays as the game has it, is logged, and the other windows are written. A place that
// somebody else changed after us is left alone, and its window is out for the rest of the run.
//
// Threads: the game thread (the code changed is the game thread's).
#pragma once

#include "core/hook/site.h"

#include <vector>

namespace core::layout {

struct Row {
    enum class Is {
        Number,
        Jump,    // the target of a call or jump (four bytes, counted from their end)
        Address, // the address of something of ours
    };
    static constexpr int kMostBytes = 8;

    DWORD address;            // of the instruction
    BYTE expect[kMostBytes];  // the instruction as the known build has it (its first bytes when it is longer)
    BYTE size;                // how many of them; the number is the last ones
    BYTE width;               // of the number: 1, 2 or 4
    Is is;
    int value;
    int (*choose)();          // gives value when it depends on more than the language (nullptr: value)
    const void *ours;         // Jump and Address
    short grow, per;
};

// The bytes of an instruction, for the makers below.
template <int N> constexpr Row Known(DWORD address, const int (&bytes)[N], BYTE width)
{
    static_assert(N <= Row::kMostBytes);
    Row r{address, {}, static_cast<BYTE>(N), width, Row::Is::Number, 0, nullptr, nullptr, 0, 1};
    for (int i = 0; i < N; ++i) {
        r.expect[i] = static_cast<BYTE>(bytes[i]);
    }
    return r;
}
template <int N> constexpr Row Byte(DWORD address, const int (&bytes)[N], int value)
{
    Row r = Known(address, bytes, 1);
    r.value = value;
    return r;
}
template <int N> constexpr Row Short(DWORD address, const int (&bytes)[N], int value)
{
    Row r = Known(address, bytes, 2);
    r.value = value;
    return r;
}
template <int N> constexpr Row Dword(DWORD address, const int (&bytes)[N], int value)
{
    Row r = Known(address, bytes, 4);
    r.value = value;
    return r;
}
template <int N> constexpr Row Jump(DWORD address, const int (&bytes)[N], const void *function)
{
    Row r = Known(address, bytes, 4);
    r.is = Row::Is::Jump;
    r.ours = function;
    return r;
}
template <int N> constexpr Row Address(DWORD address, const int (&bytes)[N], const void *ours)
{
    Row r = Known(address, bytes, 4);
    r.is = Row::Is::Address;
    r.ours = ours;
    return r;
}
// A row whose number grows with its window: by d * grow / per (per: 16 for a frame counted in tiles of 16 pixels).
constexpr Row Grows(Row row, short grow = 1, short per = 1)
{
    row.grow = grow;
    row.per = per;
    return row;
}
constexpr Row Chosen(Row row, int (*choose)())
{
    row.choose = choose;
    return row;
}

struct Window {
    const char *name; // for the log
    const Row *rows;
    int count;
    int (*wider)() = nullptr; // d, in pixels (nullptr: 0)
};

struct Want {
    bool values = false; // the rows' value, ours for the ones that name something of ours; else the original numbers
    bool wider = false;  // the windows' d
};

class Table {
public:
    Table(const Window *windows, int count) : windows_(windows), count_(count)
    {
    }

    void Set(const Want &want);
    // One window the game's own again, for the rest of the run.
    void Drop(int window);
    // The window is as asked for.
    bool Written(int window) const;
    int RowsChanged() const; // how many places are not the game's own now

    // Two rows that touch the same byte, or a row that cannot be one (nullptr: none): for the offline tests.
    const Row *Wrong() const;

private:
    struct State {
        std::vector<DWORD> before, now; // of every row, the number's bytes: the game's own, what we wrote
        std::vector<char> changed;
        bool written = false, lost = false, told = false;
    };
    void MakeStates();
    void PutBack(int window);
    bool Write(int window, const Want &want, const char **why, const Row **where);

    const Window *windows_;
    int count_;
    std::vector<State> states_;
};

} // namespace core::layout
