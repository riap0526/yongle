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
//   record:<switch>,...   once-only registrations only ("Once-only functions" below): the original runs, and the
//                         record of its calls is kept as in ours mode; a once-only registration is never compared
//   audit:<n>            every n-th compared call also compares the whole .data before and after each side: a byte
//                         written outside the declared memory makes the run invalid (unattended runs only: it costs
//                         tens of milliseconds)
//   observe:imports       counts, inside the simulation tick on the game thread, every call through the exe's import
//                         table and into our own DirectDraw, by name (no registration needed; it replaces nothing)
//   "all" names every registration of this build (of compare: every one that can be compared; of record: every
//   once-only one). It may be followed by "-<switch>" items that leave those out, so that a long list need not be
//   written out: "compare:all,-a,-b;ours:a" compares every one but a and b, runs ours of a, and b stays the original
//   (each left-out switch must be one that "all" takes). Anything not understood -- an unknown word or switch, a
//   switch in two modes, a registration whose first bytes are not the exe's, a hook that cannot be installed --
//   refuses the whole variable: nothing is installed, the log says why and the report says INVALID. A variable of any
//   length is read; one that is set but cannot be read refuses everything the same way (never taken as not set).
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
// combination of the given integer arguments, the full return register compared. Functions whose stack arguments are
// all integers; a __thiscall function's this is scanned over given objects or addresses, or "none" (see StartScan).
//
// Nothing here knows a game: addresses come from the registrations, the rest from Game.
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "core/hook/site.h"

#include <concepts>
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

enum class Kind { kPure, kStateful, kOnce };

// How one argument of a recorded call goes into the record of a once-only function (below): its value; the n bytes
// it points to (a pointer whose own value differs between two runs, e.g. into the caller's stack); or not at all
// (a narrower record, written only where it was allowed for that argument).
enum class Rec : std::uint8_t { kValue, kBytes, kIgnore };
struct ArgRecord {
    Rec kind;
    std::uint32_t bytes;
};
constexpr std::uint32_t kMaxRecordBytes = 256;
constexpr ArgRecord Value{Rec::kValue, 0};
constexpr ArgRecord Ignore{Rec::kIgnore, 0};
constexpr ArgRecord Bytes(std::uint32_t n)
{
    return {Rec::kBytes, n};
}

// What our implementation is: pure (writes nothing: it reads its arguments and may read the game's memory, so there is
// nothing to put back between the two sides), stateful (writes the regions given) or once-only (it, or something it
// calls, has an effect that cannot be put back or run a second time: it is never compared in the game; see "Once-only
// functions" below). Any may call functions of the game, each named in the registration's Calls (below); without
// Calls it calls none.
struct Implementation {
    Kind kind;
    const void *fn;
    const Region *writes;
    int writeCount;
    int recordCount = -1; // kOnce: how many of its own arguments have a way given below (-1: every one by value)
    ArgRecord record[kMaxArgs] = {};
};
template <typename F> Implementation Pure(F *fn)
{
    return {Kind::kPure, reinterpret_cast<const void *>(fn), nullptr, 0};
}
template <typename F, std::size_t N> Implementation Stateful(F *fn, const Region (&writes)[N])
{
    return {Kind::kStateful, reinterpret_cast<const void *>(fn), writes, static_cast<int>(N)};
}
// A function whose only writes are into memory its caller hands it (a caller's local, through a pointer argument or
// this): there is no fixed memory to declare, back up or restore, so it declares no region. Unlike Pure it may write.
template <typename F> Implementation StatefulBuffers(F *fn)
{
    return {Kind::kStateful, reinterpret_cast<const void *>(fn), nullptr, 0};
}
// Once-only functions. Once(&ours, regions[, how each of its own arguments is recorded]): the regions are what the
// function itself and its Twice and Ours callees write (put back when ours faults; what an Effect callee writes need
// not be in them). Without regions it writes nothing itself. In the game such a registration runs one side only:
//   ours:<switch>    ours runs, and a record is kept
//   record:<switch>  the original runs (nothing is replaced), and the same record is kept
//   compare:<switch> is refused; compare:all leaves it out (the log and the report list it); ours:all includes it;
//   record:all names every once-only registration of the build.
// The record: every call's arguments (as given above; this of a __thiscall function by value) and the compared bits
// of eax, and every call of its Effect callees made while it runs, in order, folded into one running hash; the same
// per Effect callee; the hash as it stood every kCheckpointTicks game ticks; the first kFirstRecorded calls in full.
// Two runs of the same save, one "record" and one "ours", must give the same record (compared outside the game).
// A once-only registration reached while another function is being compared makes that compared call invalid, as an
// outside effect does (it ran in both sides by then; it is never taken as the same).
constexpr long kCheckpointTicks = 100;
constexpr int kFirstRecorded = 20;
template <typename F, std::size_t N, std::same_as<ArgRecord>... A>
Implementation Once(F *fn, const Region (&writes)[N], A... own)
{
    Implementation im{Kind::kOnce, reinterpret_cast<const void *>(fn), writes, static_cast<int>(N)};
    if (sizeof...(A) > 0) {
        const ArgRecord list[] = {own..., Value};
        im.recordCount = static_cast<int>(sizeof...(A));
        for (std::size_t i = 0; i < sizeof...(A) && i < static_cast<std::size_t>(kMaxArgs); ++i) {
            im.record[i] = list[i];
        }
    }
    return im;
}
template <typename F, std::same_as<ArgRecord>... A> Implementation Once(F *fn, A... own)
{
    Implementation im{Kind::kOnce, reinterpret_cast<const void *>(fn), nullptr, 0};
    if (sizeof...(A) > 0) {
        const ArgRecord list[] = {own..., Value};
        im.recordCount = static_cast<int>(sizeof...(A));
        for (std::size_t i = 0; i < sizeof...(A) && i < static_cast<std::size_t>(kMaxArgs); ++i) {
            im.record[i] = list[i];
        }
    }
    return im;
}

// Which bits of eax are compared, and which of edx. Every bit of eax and none of edx unless the registration says
// otherwise. Fewer bits of eax (or none, for a function without a return value) is a narrower comparison, written only
// where every call site was checked. ReturnEdx is a wider one, for a function whose callers read the edx it leaves:
// every bit of eax and the given bits of edx are compared (differences in edx outside the mask are only counted, as
// for every other registration). Our implementation gives edx by returning a 64-bit value: edx is its upper half in
// each of the three conventions; it gets the edx an original callee leaves the same way, by calling it through a
// function type that returns 64 bits.
struct ReturnCompare {
    std::uint32_t mask;
    std::uint32_t edxMask = 0;
};
constexpr ReturnCompare ReturnMask(std::uint32_t mask)
{
    return {mask, 0};
}
constexpr ReturnCompare NoReturn()
{
    return {0, 0};
}
constexpr ReturnCompare ReturnEdx(std::uint32_t edxMask)
{
    return {0xffffffffu, edxMask};
}
// Two halves of a 64-bit return value (eax, edx), and back.
constexpr std::uint64_t EaxEdx(std::uint32_t eax, std::uint32_t edx)
{
    return static_cast<std::uint64_t>(edx) << 32 | eax;
}

// The registers the call came in with, for an implementation whose original leaves one of them as it came on some
// path (e.g. returns at once with the caller's eax still in eax): it returns the same value, so the whole of eax is
// compared and nothing is narrowed. Valid while core runs our implementation (in the game, in a scan, offline); outside
// such a run (a test calling it directly) it is the values an EntryScope gives, or all 0.
struct EntryRegs {
    std::uint32_t eax, ecx, edx;
};
extern thread_local const EntryRegs *t_entry;
inline EntryRegs EntryRegisters()
{
    return t_entry ? *t_entry : EntryRegs{0, 0, 0};
}
// Sets the entry registers for its lifetime (core around each run of ours; tests that call ours directly).
class EntryScope {
public:
    explicit EntryScope(const EntryRegs &r) : regs_(r), prev_(t_entry)
    {
        t_entry = &regs_;
    }
    ~EntryScope()
    {
        t_entry = prev_;
    }
    EntryScope(const EntryScope &) = delete;
    EntryScope &operator=(const EntryScope &) = delete;

private:
    EntryRegs regs_;
    const EntryRegs *prev_;
};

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
//   Effect(site, convention, how each argument is recorded)
//                  still the original, with an effect that cannot be put back or run twice (or that cannot be seen
//                  through). Only in a once-only registration, whose implementation calls it exactly as the original
//                  does. While such a registration is switched on (ours or record), the callee's entry leads through
//                  an entry of ours that records the call (only while that registration runs) and goes on to the
//                  callee with every register, the flags and the stack as they were. A registration with an Effect
//                  callee, or with Ours(a once-only registration), must be once-only itself.
enum class CalleeKind { kTwice, kOurs, kEffect };
struct Callee {
    CalleeKind kind;
    const core::site::Site *site;   // kTwice, kEffect
    const Replaced *replaced;       // kOurs
    Convention convention{Conv::kCdecl, 0}; // kEffect
    int recordCount = 0;                    // kEffect: the ways given (must be one per stack argument)
    ArgRecord record[kMaxArgs] = {};
};
template <std::same_as<ArgRecord>... A> Callee Effect(const core::site::Site &s, Convention convention, A... how)
{
    Callee c{CalleeKind::kEffect, &s, nullptr, convention, static_cast<int>(sizeof...(A))};
    const ArgRecord list[] = {how..., Value};
    for (std::size_t i = 0; i < sizeof...(A) && i < static_cast<std::size_t>(kMaxArgs); ++i) {
        c.record[i] = list[i];
    }
    return c;
}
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

// A hook of the game layer's own on one of the game's functions, which may stay in when that function is a callee
// that runs in both sides of a comparison (Twice): it was read, and what it does depends on the game's memory and the
// arguments alone, so it does the same in both. Accepted only while exactly this function stands there.
struct KnownHook {
    unsigned long address;
    const void *detour;
};

// What the game layer gives. Every field must be given (the constructor takes them all).
struct Game {
    const char *name;            // e.g. "zeus"
    const Replaced *const *list; // the registrations of this build (nullptr with count 0: none)
    int count;
    unsigned long dataLow, dataSize; // the exe's .data in this process (the range audit)
    long (*gameTicks)();             // the game's own tick counter (for the records)
    void (*notify)(const char *text); // one line on the game's screen (a difference, a fault of ours)
    std::wstring settings;            // our settings file (full path): its SHA-256 in the report
    // The registrations that may be installed when the tables lie in the larger layout (core/hook/relocate.h): those
    // that take each table's place and count when they use them (core/hook/limit_table.h) and were compared so, and
    // those that reach no moved table. Any other one asked for stays the game's own there, and the log names it. None:
    // nothing is installed there.
    const Replaced *const *larger;
    int largerCount;
    // The hooks a callee may have (KnownHook); any other hook on a callee refuses the registration that calls it.
    const KnownHook *hooks;
    int hookCount;
    Game(const char *name_, const Replaced *const *list_, int count_, unsigned long dataLow_,
         unsigned long dataSize_, long (*gameTicks_)(), void (*notify_)(const char *), std::wstring settings_,
         const Replaced *const *larger_, int largerCount_, const KnownHook *hooks_, int hookCount_)
        : name(name_), list(list_), count(count_), dataLow(dataLow_), dataSize(dataSize_), gameTicks(gameTicks_),
          notify(notify_), settings(std::move(settings_)), larger(larger_), largerCount(largerCount_),
          hooks(hooks_), hookCount(hookCount_)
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
// number or a range "lo..hi" (both included). A __thiscall function has one spec more, first, for this: addresses
// separated by ',', each a fixed address or objects "<base>+<stride>*<a>..<b>" (base + stride * i), or "none" for a
// function that does not read this (it is given the middle of 16 MB reserved no-access: a read faults, the scan is
// invalid). False with why when the line cannot be done (the switch is not registered or not switched on, not pure, a
// spec that cannot be read, another scan running).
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

// The rules a registration's kind sets for its callees, which need no game to judge (the install applies them too):
// a pure function calls no original that writes and no replaced function that writes; an Effect callee only in a
// once-only registration; a caller of a once-only registration is once-only; one site is not Effect here and Twice
// there, nor recorded in two ways. "" or the first rule broken.
std::string RegistrationRules(const Replaced *const *list, int count);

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
    // __thiscall: the smallest and largest this (ecx) seen, as addresses (unsigned); kept apart from the arguments so
    // that a function without stack arguments has it too
    std::uint32_t thisMin, thisMax;
    bool thisSeen;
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
// A once-only registration's record so far (false: not attached).
struct OnceCounts {
    long recorded;                       // calls in the record
    std::uint64_t hash;                  // the running hash of everything recorded, in order
    long effectCalls;                    // calls of its Effect callees recorded
    std::vector<long> effectCallsBy;     // by Effect callee, in the order of its Calls
    std::vector<std::uint64_t> effectHashBy;
    int checkpoints;                     // kept so far (the one still open not counted)
    long insideComparison;               // times it was reached while another function was being compared
};
bool OnceFor(const char *name, OnceCounts *out);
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
// As Attach, reading the three variables from this process's environment as the game does (a value of any length; one
// that is set and cannot be read refuses everything), with the report at defaultReport when none is given.
bool AttachFromEnvironmentForTest(const Game &game, const wchar_t *defaultReport);
// Writes the report now (as at the game's end when final).
bool WriteReportForTest(bool final);
// Removes every hook of ours and forgets everything (as before Attach).
void ResetForTest();
// The main thread as the comparisons see it (a test that calls from another thread first).
void SetMainThreadForTest(DWORD id);
// The trace's last tick was recorded (as trace's done hook).
void TraceDoneForTest();

// The memory a registration declares, placed where Install places it now (in the larger layout from each table's new
// start, grown with the table), as regions of game addresses: one per declared region whose records lie evenly, else
// one per record. False (why) when a region cannot be placed. For the offline comparison.
bool PlacedRegions(const Replaced &r, std::vector<Region> *out, std::string *why);

} // namespace core::reimpl
