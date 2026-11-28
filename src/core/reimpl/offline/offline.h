// The offline comparison: our implementations of a game's functions against the exe's own machine code, call by call,
// in a test program (no game, no DLL). Nothing here knows a game: the exe's place, size and import table come from
// its PE headers, the functions from the game layer's registrations (core/reimpl/reimpl.h), their inputs from the
// game layer's generators.
//
// The exe has no relocations, so its image is put at its own base. A running process already has that range in use,
// so the program starts itself again, suspended, and reserves the range in the new process first (with write
// watching: the pages each side wrote are known exactly, without page protection or exception handling). It also
// reserves every free range below its own image as no-access, so a pointer of the game's into memory that is not in
// the image faults instead of reaching this program's memory.
//
// One comparison (Feed::Compare): the entry registers, flags and the stack below fixed; the original runs; the pages it
// wrote are kept and put back; ours runs (its branch marks counted); the union of the pages the two wrote is compared
// byte for byte; every byte either side changed must be in the registration's declared memory (a pure one writes
// nothing) when the input is in the domain the registration's memory was worked out for; the pages are put back. A
// fault, a stuck call (a time limit) and an import reached are outcomes, compared like the rest. Every import slot leads
// to its own stub that ends the call ("truncated"): nothing outside the image ever runs.
//
// The verdict is one of four lines, and only SAME passes:
//   OFFLINE: INVALID (why)      the tool could not compare (wrong exe, the range not reserved, a registration whose first
//                               bytes are not the exe's, a function compared 0 times, the image not put back, a broken
//                               sentinel, too many stuck originals, a write outside the declared memory in the domain)
//   OFFLINE: DIFFERENT (...)    any difference
//   OFFLINE: INCOMPLETE (...)   no difference, but a mark never reached in a compared call, a function with 0 calls in
//                               its domain, or an argument the game gave outside what was generated
//   OFFLINE: SAME (...)
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "core/reimpl/reimpl.h"

#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace core::reimpl::offline {

// One input of a function: its stack arguments, this (__thiscall), and whether it lies in the domain its declared
// memory was worked out for (outside it the two sides are still compared; only the declared-memory check is not made).
struct Input {
    std::int32_t args[kMaxArgs] = {};
    std::uint32_t self = 0;
    bool inDomain = true;
};

class Session;

// What a generator works with: the image (the game's memory as the exe's code sees it), its random numbers and the
// comparisons. A generator that changes the image calls Commit for what it changed (the image is otherwise put back
// to the committed state after every call, and checked against it).
class Feed {
public:
    // How many inputs: 1 for the quick run, more for the full one.
    int Scale() const;
    // True on a snapshot of a running game: the state is the game's, a generator gives arguments only.
    bool Snapshot() const;
    std::mt19937 &Rng();
    int Rnd(int lo, int hi);       // lo .. hi, both included
    std::uint32_t Bits();          // 32 random bits
    template <typename T> T *At(DWORD address) const
    {
        return reinterpret_cast<T *>(static_cast<std::uintptr_t>(address));
    }
    // The bytes at address .. address + size are the state from now on.
    void Commit(DWORD address, DWORD size);
    // One comparison; false once the run can no longer give a valid result (the generator should return).
    bool Compare(const Input &in);
    // The image as it was loaded (the exe's own initial data), for a generator that starts again from it.
    void Reset();

    explicit Feed(Session *s) : s_(s) {}

private:
    Session *s_;
};

using Generate = void (*)(Feed &);

// The inputs of one registration, by its switch name. synthetic runs on the exe's initial data, which it may change;
// real runs on each snapshot and must not change the state. Either may be null (the generic generator is used:
// arguments from fixed classes on the state as it is).
struct Inputs {
    const char *name;
    Generate synthetic;
    Generate real;
};

// What the game layer gives.
struct Game {
    const char *name;            // e.g. "zeus"
    const char *exeSha256;       // the exe the registrations are for (64 lowercase digits)
    const Replaced *const *list; // the registrations of this build
    int count;
    const Inputs *inputs;
    int inputCount;
};

// The program's main: parses the command line (see the usage it prints), starts itself again with the image's range
// reserved, runs, prints the table and the verdict, writes the report. The exit code: 0 SAME, 1 DIFFERENT,
// 2 INCOMPLETE, 3 INVALID, 4 usage; with --self-test 0 when every row gave its result.
int Main(const Game &game);

// --- for the self-test (self_test.cpp)

struct Verdict {
    enum Kind { kSame, kDifferent, kIncomplete, kInvalid } kind = kInvalid;
    std::string line;
};

// One function in a self-test run (the registration is built at run time: the fake functions are this program's).
struct TestFunction {
    const Replaced *reg;
    Generate synthetic;
};

struct TestOptions {
    std::vector<TestFunction> functions;
    std::string gameRanges;       // report-file text as the game writes it (two JSON lines), or ""
    bool skipRestoreOnce = false; // put back one page less after one call (the periodic check must see it)
    bool breakSentinel = false;   // overwrite a sentinel of the tool's own state
    DWORD timeoutMs = 300;
};

// Runs a comparison of the functions on the image at [base, base + size) (already loaded by the caller) and returns
// its verdict; text gets the printed table.
Verdict RunForTest(DWORD base, DWORD size, const TestOptions &options, std::string *text);

// The image's range: reserved by the parent with write watching? (false with why)
bool ImageRangeReady(DWORD base, DWORD size, std::string *why);

// Puts a PE image given as bytes at its own base (the range must be ready); checks its SHA-256 against expect first.
// The import slots are pointed at stubs; names receives "DLL!function" per slot. False with why.
bool LoadImage(const std::vector<std::uint8_t> &file, const char *expectSha256, DWORD *base, DWORD *size,
               std::vector<std::string> *names, std::string *why);

// A free range this process reserved as no-access below its image (for the self-test's write into it); 0 when none.
DWORD ReservedNoAccess();

// Runs the self-test rows (self_test.cpp); 0 when every row gave its result.
int SelfTest();

} // namespace core::reimpl::offline
