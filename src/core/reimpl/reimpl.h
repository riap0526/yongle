// Replaced functions: our own implementation of a function of the game's exe, checked against the original call by
// call before it is ever used in its place.
//
// A game layer registers each replaced function with one fixed line (Replaced below: a switch name and the address as
// literals, then the first bytes the function has in the known build). A registration has no mode and no default:
// which functions run in which mode is decided only here, from the environment, so the default is always the original
// one. Without the environment variable IMPRESSIONS_REIMPL nothing is installed and none of our code runs.
//
// Modes (IMPRESSIONS_REIMPL, items separated by ';'):
//   compare:<switch>,...  both run on every call: ours first, then what it wrote is put back and the original runs
//                         last, so the game always goes on with the original's result (also with anything the
//                         original writes that was not declared); the two results are compared and every difference
//                         is recorded (the registers the call returns, and the declared memory it writes)
//   ours:<switch>,...     only ours runs (counted); for the replacement comparison of two tick traces
//   audit:<n>             every n-th compared call also compares the whole .data before and after each side: a byte
//                         written outside the declared memory makes the run invalid (unattended runs only: it costs
//                         tens of milliseconds)
//   observe:imports       counts, inside the simulation tick on the game thread, every call through the exe's import
//                         table and into our own DirectDraw, by name (no registration needed; it replaces nothing)
//   "all" names every registration of this build. Anything not understood -- an unknown word or switch, a switch in two
//   modes, a registration whose first bytes are not the exe's, a hook that cannot be installed -- refuses the whole
//   variable: nothing is installed, the log says why and the report says INVALID.
// IMPRESSIONS_REIMPL_COUNT=<file>: count-only. Each line "<address> <16 hex digits: the first 8 bytes> [name]"; every
//   address gets an entry that counts the call and jumps on to the original, touching no register or flag and not the
//   arguments, so no calling convention is needed. Not a registration: it replaces nothing. A line that cannot be read,
//   bytes that do not match, an address already hooked: the whole list is refused.
// IMPRESSIONS_REIMPL_REPORT=<file>: where the report goes (default: reimpl_report.json next to our log). Written when
//   the game ends (marked final) and every 60 s while it runs (the whole file rewritten, then renamed).
//
// Our implementation runs under core/diag's Guarded: a hardware exception in it puts the declared memory back, the
// original runs for that call and every later one, the run is marked invalid (a tick trace in progress is stopped
// without its normal end) and the player is told once. The registered original itself never runs under a guard of
// ours: its own exceptions go where they went without us. The original functions our implementation calls do run
// under it in ours' side, so a fault in one of them is taken as a fault of ours.
//
// Only the game's main thread compares: another thread that reaches a registered function runs the original (counted).
// A registered function reached while another one is being compared (nested) does not open a comparison of its own:
// a pure one in compare mode is compared as usual; one that writes memory, or one in "ours" mode, follows the outer
// call's side (ours while ours runs, the original while the original runs), so the outer comparison is "all ours"
// against "all original" (counted apart). Our implementation's callees run under our guard in ours' side: a fault
// in one of them is taken as a fault of ours (the original's side is never guarded).
//
// The tripwire: while any function is in compare mode (or with observe:imports), every slot of the exe's import
// table leads through a short entry of ours that, on the game thread and only during a side of a comparison (or
// inside the tick when observing), counts the call by slot and goes on to the function the slot held: arguments,
// registers, flags and the stack are left as they were. Our own DirectDraw's methods count the same way. A compared
// call whose either side reached any import outside the harmless list below, or our DirectDraw, is invalid ("outside
// effect"): that function runs the original from then on, the player is told once, a trace in progress is stopped
// without its end. Calls of a harmless import count too: a different number in the two sides is a difference. The
// last error code is set to the caller's before each side and left as the original's side left it. A slot that does
// not lead to committed code, or a table that cannot be read or written, refuses everything.
// Harmless (they change nothing of the game or the system): GetLastError, OutputDebugStringA, MultiByteToWideChar,
// WideCharToMultiByte, LCMapStringA, LCMapStringW, GetStringTypeA, GetStringTypeW, PtInRect.
//
// Pure functions can also be scanned (core/diag/autorun "reimpl scan"): ours and the original called with every
// combination of the given integer arguments, the full return register compared. Only __cdecl and __stdcall
// functions whose stack arguments are all integers.
//
// Nothing here knows a game: addresses come from the registrations, the rest from Game.
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "core/hook/site.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace core::reimpl {

constexpr int kMaxArgs = 16;

enum class Conv { kCdecl, kStdcall, kThiscall };

// The calling convention and the number of 4-byte stack arguments (__thiscall: this in ecx, not counted).
struct Convention {
    Conv conv;
    int args;
};
constexpr Convention Cdecl(int args)
{
    return {Conv::kCdecl, args};
}
constexpr Convention Stdcall(int args)
{
    return {Conv::kStdcall, args};
}
constexpr Convention Thiscall(int args)
{
    return {Conv::kThiscall, args};
}

// Memory of the game a function writes: count records of size bytes, stride bytes apart, from address (the game's
// address; e.g. one byte of every building: {base + 0x4e, 1, record size, records}).
struct Region {
    DWORD address, size, stride, count;
    constexpr Region(DWORD address_, DWORD size_) : address(address_), size(size_), stride(size_), count(1) {}
    constexpr Region(DWORD address_, DWORD size_, DWORD stride_, DWORD count_)
        : address(address_), size(size_), stride(stride_), count(count_)
    {
    }
};

enum class Kind { kPure, kStateful };

// What our implementation is: pure (writes nothing: it reads its arguments and may read the game's memory, so there is
// nothing to put back between the two sides) or stateful (writes the regions given). Either may call functions of the
// game, each named in the registration's Calls (below); without Calls it calls none.
struct Implementation {
    Kind kind;
    const void *fn;
    const Region *writes;
    int writeCount;
};
template <typename F> Implementation Pure(F *fn)
{
    return {Kind::kPure, reinterpret_cast<const void *>(fn), nullptr, 0};
}
template <typename F, std::size_t N> Implementation Stateful(F *fn, const Region (&writes)[N])
{
    return {Kind::kStateful, reinterpret_cast<const void *>(fn), writes, static_cast<int>(N)};
}

// Which bits of eax are compared. Every bit unless the registration says otherwise; fewer bits (or none, for a
// function without a return value) is a narrower comparison, written only where every call site was checked.
struct ReturnCompare {
    std::uint32_t mask;
};
constexpr ReturnCompare ReturnMask(std::uint32_t mask)
{
    return {mask};
}
constexpr ReturnCompare NoReturn()
{
    return {0};
}

// How many branch marks (Branch(k), k = 0 .. n - 1) our implementation has.
struct BranchMarks {
    int count;
};
constexpr BranchMarks Branches(int n)
{
    return {n};
}

struct Replaced;

// A function of the game our implementation calls (through its address in the game, so that what is hooked there
// runs as it would for the game). Two kinds:
//   Twice(site)    still the original; everything it reaches only writes the game's .data. It runs once in each
//                  side of a comparison; what it writes must be in the caller's declared memory (the range audit
//                  checks), and that it touches nothing outside is checked on every compared call (the tripwire).
//   Ours(another)  a replaced function of this build. It follows the comparison it is called in: a pure one is
//                  compared on its own and gives back the original's result; one that writes memory runs ours
//                  inside ours and the original inside the original. Its declared memory must lie inside the
//                  caller's (refused at install otherwise). When it is not switched on it runs the original in both
//                  sides (the report says so: the "all ours" pair was not compared).
enum class CalleeKind { kTwice, kOurs };
struct Callee {
    CalleeKind kind;
    const core::site::Site *site;   // kTwice
    const Replaced *replaced;       // kOurs
};
inline Callee Twice(const core::site::Site &s)
{
    return {CalleeKind::kTwice, &s, nullptr};
}
inline Callee Ours(const Replaced &r)
{
    return {CalleeKind::kOurs, nullptr, &r};
}
struct CalleeList {
    const Callee *list;
    int count;
};
template <std::size_t N> CalleeList Calls(const Callee (&c)[N])
{
    return {c, static_cast<int>(N)};
}

// One replaced function. The first three fields are those of core::site::Site (name, address, first bytes).
struct Replaced {
    const char *name; // the switch name: lowercase letters, digits and '_'
    DWORD address;
    BYTE expect[8];
    Convention convention;
    Implementation impl;
    ReturnCompare compare;
    CalleeList calls; // none: our implementation calls no function of the game
    BranchMarks branches;

    Replaced(const char *name_, DWORD address_, const BYTE (&expect_)[8], Convention convention_,
             Implementation impl_, BranchMarks branches_)
        : Replaced(name_, address_, expect_, convention_, impl_, ReturnCompare{0xffffffffu}, CalleeList{nullptr, 0},
                   branches_)
    {
    }
    Replaced(const char *name_, DWORD address_, const BYTE (&expect_)[8], Convention convention_,
             Implementation impl_, ReturnCompare compare_, BranchMarks branches_)
        : Replaced(name_, address_, expect_, convention_, impl_, compare_, CalleeList{nullptr, 0}, branches_)
    {
    }
    Replaced(const char *name_, DWORD address_, const BYTE (&expect_)[8], Convention convention_,
             Implementation impl_, CalleeList calls_, BranchMarks branches_)
        : Replaced(name_, address_, expect_, convention_, impl_, ReturnCompare{0xffffffffu}, calls_, branches_)
    {
    }
    Replaced(const char *name_, DWORD address_, const BYTE (&expect_)[8], Convention convention_,
             Implementation impl_, ReturnCompare compare_, CalleeList calls_, BranchMarks branches_)
        : name(name_), address(address_), expect{}, convention(convention_), impl(impl_), compare(compare_),
          calls(calls_), branches(branches_)
    {
        for (int i = 0; i < 8; ++i) {
            expect[i] = expect_[i];
        }
    }
};

// Our implementation calls a replaced function of the game through its address, as the game would (so that the
// comparison's rules for nested calls apply), never our implementation of it directly.
template <typename F> F Function(const Replaced &r)
{
    return reinterpret_cast<F>(r.address + core::site::g_imageShift);
}

// What the game layer gives. Every field must be given (the constructor takes them all).
struct Game {
    const char *name;            // e.g. "zeus"
    const Replaced *const *list; // the registrations of this build (nullptr with count 0: none)
    int count;
    unsigned long dataLow, dataSize; // the exe's .data in this process (the range audit)
    long (*gameTicks)();             // the game's own tick counter (for the records)
    void (*notify)(const char *text); // one line on the game's screen (a difference, a fault of ours)
    std::wstring settings;            // our settings file (full path): its SHA-256 in the report
    Game(const char *name_, const Replaced *const *list_, int count_, unsigned long dataLow_,
         unsigned long dataSize_, long (*gameTicks_)(), void (*notify_)(const char *), std::wstring settings_)
        : name(name_), list(list_), count(count_), dataLow(dataLow_), dataSize(dataSize_), gameTicks(gameTicks_),
          notify(notify_), settings(std::move(settings_))
    {
    }
};

// From the game layer's attach, last (after every hook of its own is in, so that no registration takes an address a
// hook of the game layer needs; an address already hooked is refused). Reads the environment once. True when anything
// was installed. Game thread (its thread is the one that compares).
bool Attach(const Game &game);

// The game layer: whether the game's simulation tick is running now (on the game thread). Counts are kept apart.
void SetInTick(bool on);

// The game ended through its own exit: the final report (and its verdict in the log).
void GameEnded();

// A branch mark in our implementation: counts branch k of the function being run (nothing outside a run of ours).
struct BranchCounters {
    long *counts;
    int n;
    long *outOfRange;
};
extern thread_local BranchCounters *t_branches;
inline void Branch(int k)
{
    if (BranchCounters *b = t_branches) {
        if (k >= 0 && k < b->n) {
            ++b->counts[k];
        }
        else {
            ++*b->outOfRange;
        }
    }
}

// Offline tests of our implementations: counts the marks of the calls made while it lives; Unreached() lists the
// marks never reached (a test fails when one is).
class BranchProbe {
public:
    explicit BranchProbe(int n);
    ~BranchProbe();
    BranchProbe(const BranchProbe &) = delete;
    BranchProbe &operator=(const BranchProbe &) = delete;
    long Count(int k) const;
    long OutOfRange() const
    {
        return outOfRange_;
    }
    std::vector<int> Unreached() const;

private:
    std::vector<long> counts_;
    long outOfRange_ = 0;
    BranchCounters c_{};
    BranchCounters *prev_ = nullptr;
};

// "reimpl scan <switch> <spec> ..." (core/diag/autorun): one spec per stack argument, items separated by ',', each a
// number or a range "lo..hi" (both included). False with why when the line cannot be done (the switch is not
// registered or not switched on, not pure, not __cdecl or __stdcall, a spec that cannot be read, another scan running).
bool StartScan(const std::vector<std::string> &words, std::string *why);
// Runs the scan for about budgetMs on the game thread (autorun, every frame). Nothing when none runs.
void ScanStep(unsigned long budgetMs);
// "off", "running", "done" or "invalid".
const char *ScanState();

// The verdict as the report has it: "SHADOW: SAME (...)", "SHADOW: DIFFERENT (...)", "SHADOW: INVALID (...)", or ""
// when no function is in compare mode.
std::string Verdict();
// "" or why the whole run is invalid (refused at attach, an exception of ours, a write outside the declared memory).
std::string InvalidWhy();

// --- offline tests

struct Counts {
    long calls[2];   // outside / inside the tick
    long compared;   // both sides run and compared
    long nested;     // inside another one's comparison, not compared on its own
    long otherThread;
    long differences;
    // edx, ecx and the arithmetic and direction flags that differed (not part of the verdict: what a call site reads
    // of them is checked where the function is chosen)
    long edxDifferences, ecxDifferences, flagsDifferences;
    long audits;
    long outsideOurs, outsideOriginal; // bytes written outside the declared memory, found by the audit
    long exceptions;
    long conventionErrors; // the stack after a call was not what the convention says
    std::vector<long> branches;
    long branchOutOfRange;
    std::int32_t argMin[kMaxArgs], argMax[kMaxArgs];
    bool argSeen;
};
// The counts of a registration by its switch name (false: not attached), or of a count-only address.
bool CountsFor(const char *name, Counts *out);
// The calls that reached outside in a compared call of the registration (the tripwire), and the differences in the
// number of calls of a harmless import, so far.
struct TripwireCounts {
    long outsideCalls;     // compared calls made invalid by an import outside the list (or our DirectDraw)
    long countDifferences; // compared calls where a harmless import was called a different number of times
    std::string first;     // the first outside call: "<import> in <side>"
};
bool TripwireFor(const char *name, TripwireCounts *out);
// observe:imports: the calls counted so far by import ("DLL!name", or "our DirectDraw"); -1 when not observed.
long ObservedCalls(const char *import);
// The import table the tripwire takes in the offline tests instead of the exe's (slots and their "DLL!name"; the
// slots must stay valid until ResetForTest). nullptr: the exe's own.
void ImportTableForTest(void **slots, const char *const *names, int n);
bool CountOnly(DWORD address, long *outside, long *inside, long *outsideAtTraceEnd, long *insideAtTraceEnd);
// The report as it would be written now (header line, then the body line).
std::string ReportText(bool final);
// As Attach, with the environment given (nullptr: not set) and the report written to report (nullptr: none).
bool AttachForTest(const Game &game, const char *reimpl, const wchar_t *countList, const wchar_t *report);
// Writes the report now (as at the game's end when final).
bool WriteReportForTest(bool final);
// Removes every hook of ours and forgets everything (as before Attach).
void ResetForTest();
// The main thread as the comparisons see it (a test that calls from another thread first).
void SetMainThreadForTest(DWORD id);
// The trace's last tick was recorded (as trace's done hook).
void TraceDoneForTest();

} // namespace core::reimpl
