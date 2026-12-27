#include "core/reimpl/reimpl.h"

#include "core/diag/autorun.h"
#include "core/diag/guard.h"
#include "core/diag/trace.h"
#include "core/hook/hook.h"
#include "core/hook/limit_table.h"
#include "core/hook/site.h"
#include "core/log.h"
#include "core/platform/files.h"
#include "core/reimpl/own_entry.h"
#include "core/ui/notice.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

// Calls fn with a copy of the arguments and eax, ecx and edx as given, and records the registers it returns with and
// the stack pointer before and after the call (a convention that does not match shows there). The stack is put back
// whatever the callee did with it.
struct CoreReimplCallSpec {
    const void *fn;              // +0
    std::uint32_t eax, ecx, edx; // +4, +8, +12
    const std::uint32_t *args;   // +16
    int n;                       // +20
};
struct CoreReimplRegs {
    std::uint32_t eax, edx, ecx, flags;  // +0, +4, +8, +12
    std::uint32_t espBefore, espAfter;   // +16, +20
    DWORD lastError;                     // +24: not written by the capture; set right after it by the caller
};
extern "C" void __cdecl CoreReimplCallCapture(const CoreReimplCallSpec *spec, CoreReimplRegs *out);

asm(R"(
.text
.globl _CoreReimplCallCapture
_CoreReimplCallCapture:
.intel_syntax noprefix
    push ebp
    mov ebp, esp
    push ebx
    push esi
    push edi
    mov esi, [ebp+8]
    mov ecx, [esi+20]
    mov edx, [esi+16]
.Lcapture_push:
    test ecx, ecx
    jz .Lcapture_call
    dec ecx
    push dword ptr [edx+ecx*4]
    jmp .Lcapture_push
.Lcapture_call:
    mov edi, [ebp+12]
    mov [edi+16], esp
    mov eax, [esi+4]
    mov ecx, [esi+8]
    mov edx, [esi+12]
    call dword ptr [esi]
    pushfd
    push eax
    mov eax, [ebp+12]
    mov [eax+4], edx
    mov [eax+8], ecx
    pop dword ptr [eax]
    pop dword ptr [eax+12]
    mov [eax+20], esp
    lea esp, [ebp-12]
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret
.att_syntax prefix
)");

namespace core::reimpl {

thread_local BranchCounters *t_branches = nullptr;
thread_local const EntryRegs *t_entry = nullptr;

namespace {

using core::diag::Feature;
using core::diag::Guarded;

constexpr int kMaxDiffs = 20;        // differences of one function kept in full
constexpr int kMaxSegments = 8;      // places of one difference kept
constexpr int kShown = 16;           // bytes of each side shown per place
constexpr int kMaxOutside = 32;      // writes outside the declared memory kept per function
constexpr std::uint32_t kFlagsCompared = 0xcd5; // CF PF AF ZF SF DF OF

constexpr int kMaxCheckpoints = 4096; // of one once-only function (more are counted, not kept)
constexpr int kMaxFirstEffects = 16;  // effect calls kept in full per call kept in full
constexpr int kMaxOnceDepth = 32;     // once-only functions running inside one another

enum class Mode { kOriginal, kCompare, kOurs, kRecord };
enum class Phase { kNone, kOurs, kOriginal };

const char *ModeName(Mode m)
{
    return m == Mode::kCompare ? "compare" : m == Mode::kOurs ? "ours" : m == Mode::kRecord ? "record" : "original";
}

const char *KindName(Kind k)
{
    return k == Kind::kPure ? "pure" : k == Kind::kStateful ? "stateful" : "once";
}

struct Frame {
    std::uint32_t eax, edx, ecx, flags, ret;
    std::uint32_t args[kMaxArgs];
};

struct Segment {
    DWORD address; // the game's address of the first differing byte
    int region;
    DWORD record, offset;
    DWORD bytes; // differing bytes in this record
    int shown;
    BYTE ours[kShown], original[kShown];
};

struct Diff {
    long call;
    long tick;
    bool inTick;
    DWORD from;
    int nargs;
    std::uint32_t args[kMaxArgs];
    CoreReimplRegs ours, original;
    bool eaxDiffers;
    bool edxDiffers; // (only a registration with ReturnEdx compares edx)
    long bytes; // differing bytes in the declared memory
    std::vector<Segment> segments;
    std::string import; // a harmless import called a different number of times ("" when none)
    long importOurs, importOriginal;
};

struct Outside {
    bool ours; // written by ours (false: by the original)
    long call;
    DWORD address, bytes;
    DWORD table = 0, offset = 0; // a grown table's room past its old records (address: where it is now), else 0
};

struct Span {
    BYTE *p;
    DWORD size;
    int region;
    DWORD record;
};

// An Effect callee's entry, one per address whatever number of registrations name it.
struct EffectSite {
    DWORD address = 0;
    std::string name;
    Convention convention{Conv::kCdecl, 0};
    ArgRecord record[kMaxArgs] = {};
    void *trampoline = nullptr; // the thunk jumps through this
    BYTE *thunk = nullptr;
};

// What a once-only registration recorded of one of its Effect callees.
struct EffectUse {
    EffectSite *site = nullptr;
    int callee = 0; // its index in the registration's Calls
    long calls = 0;
    std::uint64_t hash = 0;
};

struct FirstEffect {
    int use; // into Entry::effects
    std::vector<std::string> args;
};
struct FirstCall {
    long tick;
    std::vector<std::string> args;
    std::uint32_t eax;
    std::uint32_t edx; // the compared bits (0 when the registration compares none)
    bool returned;
    std::vector<FirstEffect> effects;
    long effectsDropped;
};
struct Checkpoint {
    long tick; // the first tick of its span
    long calls, effectCalls;
    std::uint64_t hash;
};

struct Entry {
    const Replaced *r = nullptr;
    DWORD address = 0; // r's (kept: what is removed must not depend on r)
    Mode mode = Mode::kOriginal;
    void *trampoline = nullptr;
    BYTE *thunk = nullptr;
    std::string featureName;
    Feature feature{nullptr};
    Counts c{};
    std::vector<Diff> diffs;
    std::vector<Outside> outside;
    bool notified = false;
    std::vector<Span> spans; // the declared memory, one span per record
    std::vector<BYTE> backup, ours;
    long long qpc = 0;
    bool atEndSet = false;
    long atEnd[2] = {0, 0};
    std::vector<std::string> innerOff; // its replaced callees that are not switched on
    TripwireCounts trip{0, 0, ""};
    // a compared function: the once-only function reached during the comparison running now ("" when none)
    const char *onceInside = nullptr;
    // a once-only function: its record
    std::vector<EffectUse> effects;
    long onceRecorded = 0, onceEffectCalls = 0, onceInsideComparison = 0;
    std::uint64_t onceHash = 0;
    int onceDepth = 0; // runs of it under way (it may be re-entered)
    long onceSpan = -1; // the span of game ticks its last recorded call was in
    std::vector<Checkpoint> checkpoints;
    long checkpointsDropped = 0;
    std::vector<FirstCall> first;
};

// The tripwire: one slot of the exe's import table (the last one of g_slots stands for our own DirectDraw).
struct Slot {
    void **slot = nullptr;   // nullptr: our DirectDraw (no slot)
    void *original = nullptr; // what the slot held (the thunk jumps through this)
    std::string name;         // "DLL!name" or "DLL!#ordinal"
    bool harmless = false;
    BYTE *thunk = nullptr;
};

struct CountEntry {
    volatile LONG counts[2] = {0, 0}; // outside / inside the tick (the thunk increments these)
    void *trampoline = nullptr;       // the thunk jumps through this
    DWORD address = 0;
    std::string name;
    BYTE *thunk = nullptr;
    bool atEndSet = false;
    long atEnd[2] = {0, 0};
};

struct ScanDiff {
    std::int32_t args[kMaxArgs];
    std::uint32_t ours, original;
    std::uint32_t oursEdx, originalEdx;
    std::uint32_t self; // __thiscall: this
};

// A __thiscall function said not to read this is given the middle of this much memory the scan reserves and never
// commits: a read or write of this plus or minus half of it faults, and the scan is invalid.
constexpr std::size_t kNoThisSize = 16u << 20;

struct Scan {
    std::string name, spec;
    Entry *e = nullptr;
    bool edx = false; // the registration compares edx (its differences then show both edx)
    std::vector<std::vector<std::int32_t>> values;
    std::vector<std::size_t> at;
    unsigned long long total = 0, done = 0, diffs = 0;
    std::vector<ScanDiff> first;
    std::uint64_t hash = 1469598103934665603ull;
    double ms = 0;
    std::string state = "running", why;
    // __thiscall: the values of this (the outermost, moving slowest) and the memory reserved for "none"
    bool thiscall = false;
    std::vector<std::uint32_t> selves;
    std::size_t selfAt = 0;
    void *noThis = nullptr;
    Scan() = default;
    Scan(const Scan &) = delete;
    Scan &operator=(const Scan &) = delete;
    ~Scan()
    {
        if (noThis) {
            VirtualFree(noThis, 0, MEM_RELEASE);
        }
    }
};

// --- the module's state

bool g_attached = false;     // Attach ran with something set in the environment
std::string g_game;
unsigned long g_dataLow = 0, g_dataSize = 0;
long (*g_gameTicks)() = nullptr;
void (*g_notify)(const char *) = nullptr;
std::wstring g_settings;
std::vector<std::unique_ptr<Entry>> g_entries; // installed (compare or ours)
std::vector<std::unique_ptr<CountEntry>> g_counted;
DWORD g_mainThread = 0;
volatile LONG g_inTick = 0;
long g_audit = 0;
std::string g_envReimpl, g_envCount, g_countSha, g_switches;
bool g_envReimplSet = false, g_envCountSet = false;
std::string g_envWhy; // a variable that is set but could not be read: the whole run is refused with this
std::string g_invalid; // why the whole run is invalid ("" when it is not)
std::wstring g_report;
std::string g_exeSha, g_dllSha, g_savePath, g_saveSha, g_settingsSha;
bool g_traceEnded = false;
CRITICAL_SECTION g_lock;
bool g_lockReady = false;
BYTE *g_code = nullptr;
std::size_t g_codeUsed = 0, g_codeSize = 0;
BYTE *g_audit1 = nullptr, *g_audit2 = nullptr; // two copies of .data (the audit)
std::unique_ptr<Scan> g_scan;
std::vector<std::unique_ptr<Scan>> g_scansDone;
Feature g_scanFeature{"replaced functions: parameter scan (core/reimpl)"};
HANDLE g_writer = nullptr, g_writerStop = nullptr;
bool g_finalWritten = false;
thread_local Phase t_phase = Phase::kNone;
thread_local DWORD t_entryError = 0; // the last error code the game had when the call being run came in
thread_local Entry *t_comparing = nullptr; // the outermost function being compared now
// The once-only functions running now (the game thread's), innermost last, each with the call of it that is kept in
// full (or null); and a count that is not 0 while something of ours that is not the function's own call runs (a
// message to the player goes through the game's own functions, which may be Effect callees).
struct OnceRun {
    Entry *e;
    FirstCall *first;
};
OnceRun g_onceRuns[kMaxOnceDepth];
int g_onceRunCount = 0;
int g_onceQuiet = 0;
std::vector<std::unique_ptr<EffectSite>> g_effectSites;
std::vector<std::string> g_onceNotCompared; // once-only registrations compare:all left out

// The tripwire's state. Rows of g_tripCounts: 0 unused, 1 ours' side, 2 the original's side (both only during the
// outermost comparison), 3 observing inside the tick; each row one counter per slot. g_tripRow is the row the entries
// count into now (0: none); the thunks read it and g_mainThread, nothing else.
constexpr int kTripRows = 4;
std::vector<Slot> g_slots;
std::unique_ptr<volatile LONG[]> g_tripCounts;
volatile LONG g_tripRow = 0;
bool g_tripInstalled = false, g_observe = false;
void **g_testSlots = nullptr;
const char *const *g_testNames = nullptr;
int g_testSlotCount = 0;
bool g_testing = false; // AttachForTest: never the test program's own import table
const char *const kHarmless[] = {"GetLastError",  "OutputDebugStringA", "MultiByteToWideChar",
                                 "WideCharToMultiByte", "LCMapStringA", "LCMapStringW",
                                 "GetStringTypeA", "GetStringTypeW",     "PtInRect"};
const char *const kHarmlessDll[] = {"kernel32.dll", "kernel32.dll", "kernel32.dll", "kernel32.dll", "kernel32.dll",
                                    "kernel32.dll", "kernel32.dll", "kernel32.dll", "user32.dll"};
constexpr const char *kOwnDirectDraw = "our DirectDraw";

struct Lock {
    Lock()
    {
        if (g_lockReady) {
            EnterCriticalSection(&g_lock);
        }
    }
    ~Lock()
    {
        if (g_lockReady) {
            LeaveCriticalSection(&g_lock);
        }
    }
};

void SetInvalid(const std::string &why)
{
    Lock l;
    if (g_invalid.empty()) {
        g_invalid = why;
    }
}

// Through core::site::Map: a moved table's address is its new place (core/hook/relocate.h).
BYTE *GamePtr(DWORD address)
{
    return reinterpret_cast<BYTE *>(core::site::Map(address) + core::site::g_imageShift);
}

// The game's own address of a pointer (a moved table's new place back to its old address, as the reports and the
// runs without moved tables name it).
DWORD GameAddr(const void *p)
{
    return core::site::Unmap(reinterpret_cast<DWORD>(p) - core::site::g_imageShift);
}

// --- the declared memory in the larger layout (core/hook/relocate.h)
//
// A region names the game's own records by their old addresses: (address + n * stride) for n < count. Without the
// larger layout each record is at Map() of its own address, as always. In the larger layout each table (each row of a
// grown matrix) has a start of its own and more room after its last old record, so the old addresses of two tables no
// longer follow each other: a region is placed from its table's new start, and one that runs to its table's last old
// record runs on to the last one there is room for now (the counts grew). A region that lies in a moved table only in
// part, or across two of them, cannot be placed: the registration is refused.

// The moved range a region lies in (-1: none); *across: it lies in one only in part, or in two.
int RegionRange(const Region &g, bool *across)
{
    *across = false;
    const unsigned long long lo = g.address;
    const unsigned long long hi = lo + static_cast<unsigned long long>(g.stride) * (g.count ? g.count - 1 : 0) + g.size;
    int in = -1;
    for (int i = 0; i < core::site::g_movedCount; ++i) {
        const core::site::MovedRange &m = core::site::g_moved[i];
        if (lo < m.to && hi > m.from) {
            *across = *across || in >= 0 || lo < m.from || hi > m.to;
            in = i;
        }
    }
    return in;
}

// Every record of a registration's regions at its place now, one span each (as Install keeps them). *grown: how many
// regions grew with their table. False (*why) when a region cannot be placed.
bool PlaceRegions(const Replaced &r, std::vector<Span> *out, int *grown, std::string *why)
{
    out->clear();
    *grown = 0;
    const DWORD *room = core::site::g_rangeRoom;
    for (int k = 0; k < r.impl.writeCount; ++k) {
        const Region &g = r.impl.writes[k];
        bool across = false;
        const int in = core::site::g_largerLayout && room ? RegionRange(g, &across) : -1;
        if (across) {
            char buf[200];
            std::snprintf(buf, sizeof(buf), "\"%s\": region %d (0x%lx, %lu bytes x %lu) lies across the end of a "
                          "moved table in the larger layout", r.name, k, static_cast<unsigned long>(g.address),
                          static_cast<unsigned long>(g.size), static_cast<unsigned long>(g.count));
            *why = buf;
            return false;
        }
        if (in < 0) {
            for (DWORD n = 0; n < g.count; ++n) {
                out->push_back({GamePtr(g.address + n * g.stride), g.size, k, n});
            }
            continue;
        }
        const core::site::MovedRange &m = core::site::g_moved[in];
        const DWORD offset = g.address - m.from, old = m.to - m.from;
        DWORD count = g.count, size = g.size;
        if (room[in] > old) {
            if (g.count == 1 && offset == 0 && g.size == old) { // the whole table as one block
                size = room[in];
                ++*grown;
            }
            else if (g.count > 1 && g.stride > 0 && old % g.stride == 0 && (room[in] - old) % g.stride == 0 &&
                     offset / g.stride + g.count == old / g.stride) { // a field of every record to the last one
                count = g.count + (room[in] - old) / g.stride;
                ++*grown;
            }
        }
        BYTE *const start = GamePtr(m.from);
        for (DWORD n = 0; n < count; ++n) {
            out->push_back({start + offset + n * g.stride, size, k, n});
        }
    }
    return true;
}

bool Committed(const void *p, std::size_t size, bool writable);

// The larger layout: every region can be placed and its records, at their place now, are writable memory (one check
// from the first record to the end of the last: a region lies in one table).
bool PlacedWritable(const Replaced &r, std::string *why)
{
    std::vector<Span> placed;
    int grown = 0;
    if (!PlaceRegions(r, &placed, &grown, why)) {
        return false;
    }
    for (std::size_t i = 0; i < placed.size();) {
        std::size_t j = i;
        while (j + 1 < placed.size() && placed[j + 1].region == placed[i].region) {
            ++j;
        }
        const BYTE *lo = placed[i].p, *hi = placed[j].p + placed[j].size;
        if (hi < lo || !Committed(lo, static_cast<std::size_t>(hi - lo), true)) {
            char buf[200];
            std::snprintf(buf, sizeof(buf), "\"%s\": region %d is not writable memory where the larger layout put it",
                          r.name, placed[i].region);
            *why = buf;
            return false;
        }
        i = j + 1;
    }
    return true;
}

// The part of each moved range past its old records (the room a grown table got), for the audit: nothing of it is in
// the game's .data. Set by Install in the larger layout with grown counts.
struct Tail {
    BYTE *p;     // where it is now
    DWORD size;  // bytes
    DWORD table; // the game's own address of the range's first byte
    DWORD old;   // the range's old size (the tail starts this far into it)
};
std::vector<Tail> g_tails;
std::size_t g_tailBytes = 0;

void FindTails()
{
    g_tails.clear();
    g_tailBytes = 0;
    const DWORD *room = core::site::g_rangeRoom;
    for (int i = 0; core::site::g_largerLayout && room && i < core::site::g_movedCount; ++i) {
        const core::site::MovedRange &m = core::site::g_moved[i];
        if (room[i] > m.to - m.from) {
            g_tails.push_back({GamePtr(m.from) + (m.to - m.from), room[i] - (m.to - m.from), m.from, m.to - m.from});
            g_tailBytes += g_tails.back().size;
        }
    }
}

// The 8 bytes at a hooked or replaced address are the known ones (as the moved tables left them in the code).
bool SameBytes(DWORD address, const BYTE (&expect)[8])
{
    BYTE now[8];
    core::site::Expected(address, expect, now, sizeof(now));
    return std::memcmp(GamePtr(address), now, sizeof(now)) == 0;
}

bool Committed(const void *p, std::size_t size, bool writable)
{
    const BYTE *b = static_cast<const BYTE *>(p);
    while (size > 0) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(b, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || (mbi.Protect & PAGE_GUARD) ||
            (mbi.Protect & PAGE_NOACCESS)) {
            return false;
        }
        const DWORD rw = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if (writable && !(mbi.Protect & rw)) {
            return false;
        }
        const std::size_t left = static_cast<const BYTE *>(mbi.BaseAddress) + mbi.RegionSize - b;
        const std::size_t step = left < size ? left : size;
        b += step;
        size -= step;
    }
    return true;
}

// Committed (readable) as the game names it: each piece in a moved table at its new place (core::site::Map).
bool CommittedGame(DWORD low, std::size_t size)
{
    const DWORD end = low + static_cast<DWORD>(size);
    for (DWORD at = low; at < end;) {
        DWORD next = end;
        for (int i = 0; i < core::site::g_movedCount; ++i) {
            const core::site::MovedRange &r = core::site::g_moved[i];
            if (r.from > at && r.from < next) {
                next = r.from;
            }
            if (r.to > at && r.to < next) {
                next = r.to;
            }
        }
        if (!Committed(GamePtr(at), next - at, false)) {
            return false;
        }
        at = next;
    }
    return true;
}

// --- machine code

BYTE *Code(std::size_t size)
{
    if (!g_code) {
        g_codeSize = 64 * 1024;
        g_code = static_cast<BYTE *>(VirtualAlloc(nullptr, g_codeSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        g_codeUsed = 0;
        if (!g_code) {
            return nullptr;
        }
    }
    if (g_codeUsed + size > g_codeSize) {
        return nullptr;
    }
    BYTE *p = g_code + g_codeUsed;
    g_codeUsed += (size + 15) & ~static_cast<std::size_t>(15);
    return p;
}

void Put32(BYTE *&p, std::uint32_t v)
{
    std::memcpy(p, &v, 4);
    p += 4;
}

extern "C" void __cdecl ReimplDispatch(Entry *e, Frame *f);

// The registered function's entry: the registers and flags on the stack as a Frame (eax, edx, ecx, flags, then the
// return address and the arguments), ReimplDispatch(entry, frame), which leaves the registers to return with in the
// frame, and the return as the convention says.
BYTE *EntryThunk(Entry *e)
{
    BYTE *start = Code(48);
    if (!start) {
        return nullptr;
    }
    BYTE *p = start;
    *p++ = 0x9c;                 // pushfd
    *p++ = 0x51;                 // push ecx
    *p++ = 0x52;                 // push edx
    *p++ = 0x50;                 // push eax
    *p++ = 0x89, *p++ = 0xe0;    // mov eax, esp
    *p++ = 0x50;                 // push eax
    *p++ = 0x68;                 // push imm32 (the entry)
    Put32(p, reinterpret_cast<std::uint32_t>(e));
    *p++ = 0xb8;                 // mov eax, imm32
    Put32(p, reinterpret_cast<std::uint32_t>(&ReimplDispatch));
    *p++ = 0xff, *p++ = 0xd0;    // call eax
    *p++ = 0x83, *p++ = 0xc4, *p++ = 0x08; // add esp, 8
    *p++ = 0x58;                 // pop eax
    *p++ = 0x5a;                 // pop edx
    *p++ = 0x59;                 // pop ecx
    *p++ = 0x9d;                 // popfd
    const int n = e->r->convention.args;
    if (e->r->convention.conv == Conv::kCdecl || n == 0) {
        *p++ = 0xc3; // ret
    }
    else {
        *p++ = 0xc2; // ret imm16
        *p++ = static_cast<BYTE>((n * 4) & 0xff);
        *p++ = static_cast<BYTE>((n * 4) >> 8);
    }
    FlushInstructionCache(GetCurrentProcess(), start, p - start);
    return start;
}

// Count-only: one more call (inside or outside the tick), then on to the original. Only eax and the flags are used,
// and both are put back.
BYTE *CountThunk(CountEntry *c)
{
    BYTE *start = Code(32);
    if (!start) {
        return nullptr;
    }
    BYTE *p = start;
    *p++ = 0x9c;                        // pushfd
    *p++ = 0x50;                        // push eax
    *p++ = 0xa1;                        // mov eax, [g_inTick]
    Put32(p, reinterpret_cast<std::uint32_t>(&g_inTick));
    *p++ = 0x83, *p++ = 0xe0, *p++ = 0x01; // and eax, 1
    *p++ = 0xf0, *p++ = 0xff, *p++ = 0x04, *p++ = 0x85; // lock inc dword ptr [counts + eax*4]
    Put32(p, reinterpret_cast<std::uint32_t>(&c->counts[0]));
    *p++ = 0x58;                        // pop eax
    *p++ = 0x9d;                        // popfd
    *p++ = 0xff, *p++ = 0x25;           // jmp dword ptr [trampoline]
    Put32(p, reinterpret_cast<std::uint32_t>(&c->trampoline));
    FlushInstructionCache(GetCurrentProcess(), start, p - start);
    return start;
}

// The tripwire's entry for slot i: on the game thread, while a row is set, one more call of slot i in that row; then
// on to what the slot held. Only eax and the flags are used, and both are put back: the callee gets the caller's
// registers, flags, stack and return address.
BYTE *ImportThunk(int i, int slots)
{
    BYTE *start = Code(48);
    if (!start) {
        return nullptr;
    }
    BYTE *p = start;
    *p++ = 0x9c;                                            // pushfd
    *p++ = 0x50;                                            // push eax
    *p++ = 0x64, *p++ = 0xa1;                               // mov eax, fs:[0x24] (the thread's id)
    Put32(p, 0x24);
    *p++ = 0x3b, *p++ = 0x05;                               // cmp eax, [g_mainThread]
    Put32(p, reinterpret_cast<std::uint32_t>(&g_mainThread));
    *p++ = 0x75;                                            // jne done
    BYTE *jne = p++;
    *p++ = 0xa1;                                            // mov eax, [g_tripRow]
    Put32(p, reinterpret_cast<std::uint32_t>(&g_tripRow));
    *p++ = 0x85, *p++ = 0xc0;                               // test eax, eax
    *p++ = 0x74;                                            // jz done
    BYTE *jz = p++;
    *p++ = 0x69, *p++ = 0xc0;                               // imul eax, eax, row size
    Put32(p, static_cast<std::uint32_t>(slots * 4));
    *p++ = 0xf0, *p++ = 0xff, *p++ = 0x80;                  // lock inc dword ptr [eax + counts + i * 4]
    Put32(p, reinterpret_cast<std::uint32_t>(&g_tripCounts[i]));
    BYTE *done = p;
    *jne = static_cast<BYTE>(done - (jne + 1));
    *jz = static_cast<BYTE>(done - (jz + 1));
    *p++ = 0x58;                                            // pop eax
    *p++ = 0x9d;                                            // popfd
    *p++ = 0xff, *p++ = 0x25;                               // jmp dword ptr [the slot's original]
    Put32(p, reinterpret_cast<std::uint32_t>(&g_slots[i].original));
    FlushInstructionCache(GetCurrentProcess(), start, p - start);
    return start;
}

extern "C" void __cdecl ReimplEffectNote(EffectSite *s, const std::uint32_t *frame);

// An Effect callee's entry: everything saved, ReimplEffectNote(site, the saved registers), everything put back, then
// on to the callee: it gets the caller's registers, flags, stack and return address.
BYTE *EffectThunk(EffectSite *s)
{
    BYTE *start = Code(32);
    if (!start) {
        return nullptr;
    }
    BYTE *p = start;
    *p++ = 0x9c;                 // pushfd
    *p++ = 0x60;                 // pushad
    *p++ = 0xfc;                 // cld
    *p++ = 0x54;                 // push esp (the saved registers: edi esi ebp esp ebx edx ecx eax, flags, return, args)
    *p++ = 0x68;                 // push imm32 (the site)
    Put32(p, reinterpret_cast<std::uint32_t>(s));
    *p++ = 0xb8;                 // mov eax, imm32
    Put32(p, reinterpret_cast<std::uint32_t>(&ReimplEffectNote));
    *p++ = 0xff, *p++ = 0xd0;    // call eax
    *p++ = 0x83, *p++ = 0xc4, *p++ = 0x08; // add esp, 8
    *p++ = 0x61;                 // popad
    *p++ = 0x9d;                 // popfd
    *p++ = 0xff, *p++ = 0x25;    // jmp dword ptr [trampoline]
    Put32(p, reinterpret_cast<std::uint32_t>(&s->trampoline));
    FlushInstructionCache(GetCurrentProcess(), start, p - start);
    return start;
}

// Our DirectDraw's methods (core/reimpl/own_entry.h): counted as the last slot.
void OwnEntryCount()
{
    const LONG row = g_tripRow;
    if (row && GetCurrentThreadId() == g_mainThread && !g_slots.empty()) {
        InterlockedIncrement(const_cast<LONG *>(&g_tripCounts[row * g_slots.size() + g_slots.size() - 1]));
    }
}

// The row the entries count into when no side of a comparison runs.
LONG IdleRow()
{
    return g_observe && g_inTick ? 3 : 0;
}

// --- calls

int CalleeCleans(const Replaced &r)
{
    return r.convention.conv == Conv::kCdecl ? 0 : r.convention.args * 4;
}

void CallWith(const void *fn, const Frame *f, int n, CoreReimplRegs *out)
{
    std::uint32_t copy[kMaxArgs];
    std::memcpy(copy, f->args, sizeof(std::uint32_t) * n); // each side its own copy: a callee may write its arguments
    CoreReimplCallSpec s{fn, f->eax, f->ecx, f->edx, copy, n};
    CoreReimplCallCapture(&s, out);
}

bool StackOk(const Entry &e, const CoreReimplRegs &r)
{
    return r.espAfter == r.espBefore + static_cast<std::uint32_t>(CalleeCleans(*e.r));
}

void Notify(Entry &e, const char *format)
{
    if (g_notify) {
        char text[160];
        std::snprintf(text, sizeof(text), format, e.r->name);
        ++g_onceQuiet; // the game's own functions show it: not a call a once-only function made
        g_notify(text);
        --g_onceQuiet;
    }
}

void ConventionError(Entry &e, const char *side)
{
    ++e.c.conventionErrors;
    if (e.c.conventionErrors == 1) {
        core_log("reimpl: %s: the stack after %s's call is not what %s says; the run is invalid", e.r->name, side,
                 e.r->convention.conv == Conv::kCdecl ? "__cdecl" : "the convention");
        SetInvalid(std::string("the stack after a call of ") + e.r->name + " does not fit its convention");
    }
}

// The original, with the caller's last error code set as it came in; out->lastError is what the original left.
void Original(Entry &e, const Frame *f, CoreReimplRegs *out)
{
    const Phase prev = t_phase;
    t_phase = Phase::kOriginal;
    SetLastError(t_entryError);
    CallWith(e.trampoline, f, e.r->convention.args, out);
    out->lastError = GetLastError();
    t_phase = prev;
    if (!StackOk(e, *out)) {
        ConventionError(e, "the original");
    }
}

struct OursCall {
    Entry *e;
    const Frame *f;
    CoreReimplRegs out;
};

// Ours under the guard; false after an exception (the function is switched off; logged, the run invalid).
bool OursSide(Entry &e, const Frame *f, CoreReimplRegs *out)
{
    const Phase prev = t_phase;
    BranchCounters *prevBranches = t_branches;
    BranchCounters bc{e.c.branches.data(), static_cast<int>(e.c.branches.size()), &e.c.branchOutOfRange};
    // The registers the call came in with, for EntryRegisters (set and put back by hand, as t_branches: a fault
    // leaves the guard without running destructors).
    const EntryRegs entry{f->eax, f->ecx, f->edx};
    const EntryRegs *prevEntry = t_entry;
    t_phase = Phase::kOurs;
    t_branches = &bc;
    t_entry = &entry;
    OursCall c{&e, f, {}};
    const bool ok = Guarded(
        e.feature,
        [](void *p) {
            OursCall &c = *static_cast<OursCall *>(p);
            SetLastError(t_entryError);
            CallWith(c.e->r->impl.fn, c.f, c.e->r->convention.args, &c.out);
            c.out.lastError = GetLastError();
        },
        &c);
    t_entry = prevEntry;
    t_branches = prevBranches;
    t_phase = prev;
    if (!ok) {
        ++e.c.exceptions;
        core_log("reimpl: %s: our implementation faulted (the exception log above); its memory put back, the "
                 "original runs for this call and every later one; the run is invalid", e.r->name);
        SetInvalid(std::string("an exception in our ") + e.r->name);
        core::diag::trace::Stop("reimpl: an exception in a replaced function");
        Notify(e, core::ui::notice::kShadowFaultFormat);
        return false;
    }
    *out = c.out;
    if (!StackOk(e, *out)) {
        ConventionError(e, "our implementation");
    }
    return true;
}

void SaveSpans(Entry &e, std::vector<BYTE> &to)
{
    std::size_t at = 0;
    for (const Span &s : e.spans) {
        std::memcpy(to.data() + at, s.p, s.size);
        at += s.size;
    }
}

void PutSpans(Entry &e, const std::vector<BYTE> &from)
{
    std::size_t at = 0;
    for (const Span &s : e.spans) {
        std::memcpy(s.p, from.data() + at, s.size);
        at += s.size;
    }
}

bool InSpans(const Entry &e, const BYTE *p)
{
    for (const Span &s : e.spans) {
        if (p >= s.p && p < s.p + s.size) {
            return true;
        }
    }
    return false;
}

// The game address where .data starts (g_dataLow is a pointer into this process).
DWORD DataGameLow()
{
    return static_cast<DWORD>(g_dataLow) - core::site::g_imageShift;
}

// A copy of .data as the game names it: the moved tables' part from their new place (core::site::CopyFromGame).
void CopyData(BYTE *to)
{
    core::site::CopyFromGame(to, DataGameLow(), g_dataSize);
    std::size_t at = g_dataSize; // the grown tables' room after .data (FindTails)
    for (const Tail &t : g_tails) {
        std::memcpy(to + at, t.p, t.size);
        at += t.size;
    }
}

// The audit of the grown tables' room (FindTails), after .data in the copy: as AuditCompare. Reported where it is now,
// with the table and how far into it (no old address names it).
long AuditTails(Entry &e, const BYTE *copy, bool ours, long call)
{
    long bytes = 0;
    std::size_t at = g_dataSize;
    for (const Tail &t : g_tails) {
        const BYTE *before = copy + at;
        at += t.size;
        if (std::memcmp(t.p, before, t.size) == 0) {
            continue;
        }
        DWORD i = 0;
        while (i < t.size) {
            if (t.p[i] == before[i] || InSpans(e, t.p + i)) {
                ++i;
                continue;
            }
            const DWORD b = i;
            while (i < t.size && t.p[i] != before[i] && !InSpans(e, t.p + i)) {
                ++i;
            }
            bytes += static_cast<long>(i - b);
            Lock l;
            if (static_cast<int>(e.outside.size()) < kMaxOutside) {
                e.outside.push_back({ours, call, static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(t.p + b)) -
                                                     core::site::g_imageShift,
                                     i - b, t.table, t.old + b});
            }
        }
    }
    return bytes;
}

// The audit: bytes of .data that differ from the copy and are not in the declared memory. .data is read as the game
// names it (CopyFromGame), so the moved tables are audited at their new place and reported by their old address.
void AuditCompare(Entry &e, const BYTE *copy, bool ours, long call)
{
    const DWORD low = DataGameLow();
    long bytes = 0;
    constexpr std::size_t kChunk = 4096;
    BYTE moved[kChunk];
    for (std::size_t at = 0; at < g_dataSize; at += kChunk) {
        const std::size_t n = std::min<std::size_t>(kChunk, g_dataSize - at);
        // A chunk with nothing of a moved table is read in place (every chunk when nothing moved: no copy, as fast
        // as reading .data itself); one that overlaps a moved table, as the game names it.
        const DWORD a = low + static_cast<DWORD>(at);
        bool overlaps = false;
        for (int r = 0; r < core::site::g_movedCount; ++r) {
            overlaps = overlaps || (core::site::g_moved[r].from < a + n && a < core::site::g_moved[r].to);
        }
        const BYTE *data = reinterpret_cast<const BYTE *>(a + core::site::g_imageShift);
        if (overlaps) {
            core::site::CopyFromGame(moved, a, n);
            data = moved;
        }
        if (std::memcmp(data, copy + at, n) == 0) {
            continue;
        }
        std::size_t i = at;
        while (i < at + n) {
            if (data[i - at] == copy[i] || InSpans(e, GamePtr(low + static_cast<DWORD>(i)))) {
                ++i;
                continue;
            }
            const std::size_t b = i;
            while (i < at + n && data[i - at] != copy[i] && !InSpans(e, GamePtr(low + static_cast<DWORD>(i)))) {
                ++i;
            }
            bytes += static_cast<long>(i - b);
            Lock l;
            if (static_cast<int>(e.outside.size()) < kMaxOutside) {
                e.outside.push_back({ours, call, low + static_cast<DWORD>(b), static_cast<DWORD>(i - b)});
            }
        }
    }
    if (!g_tails.empty()) {
        bytes += AuditTails(e, copy, ours, call);
    }
    (ours ? e.c.outsideOurs : e.c.outsideOriginal) += bytes;
}

// The smallest and largest value each argument had, for pure and stateful functions alike: the offline comparison
// checks that it covered every value the game passed. A function without arguments keeps no range (null in the report).
// A __thiscall function also keeps the range of this, whatever its number of arguments.
void NoteArgs(Entry &e, const Frame *f)
{
    if (e.r->convention.conv == Conv::kThiscall) {
        const std::uint32_t self = f->ecx;
        if (!e.c.thisSeen || self < e.c.thisMin) {
            e.c.thisMin = self;
        }
        if (!e.c.thisSeen || self > e.c.thisMax) {
            e.c.thisMax = self;
        }
        e.c.thisSeen = true;
    }
    if (e.r->convention.args == 0) {
        return;
    }
    for (int i = 0; i < e.r->convention.args && i < kMaxArgs; ++i) {
        const std::int32_t v = static_cast<std::int32_t>(f->args[i]);
        if (!e.c.argSeen || v < e.c.argMin[i]) {
            e.c.argMin[i] = v;
        }
        if (!e.c.argSeen || v > e.c.argMax[i]) {
            e.c.argMax[i] = v;
        }
    }
    e.c.argSeen = true;
}

// --- once-only functions: the record

std::string Hex(const BYTE *b, int n);

constexpr std::uint64_t kHashStart = 1469598103934665603ull;

std::uint64_t Mix(std::uint64_t h, const void *p, std::size_t n)
{
    const BYTE *b = static_cast<const BYTE *>(p);
    for (std::size_t i = 0; i < n; ++i) {
        h = (h ^ b[i]) * 1099511628211ull;
    }
    return h;
}

// One argument as its way of recording says: folded into both hashes (either may be null) and, when wanted, as text.
// Bytes(n) of memory that cannot be read is recorded as that (the callee may never read it; nothing of ours faults).
void RecordArg(const ArgRecord &how, std::uint32_t v, std::uint64_t *h1, std::uint64_t *h2, std::string *text)
{
    BYTE tag = 'v';
    const void *data = &v;
    std::size_t size = sizeof(v);
    if (how.kind == Rec::kIgnore) {
        tag = 'i';
        size = 0;
    }
    else if (how.kind == Rec::kBytes) {
        const void *p = reinterpret_cast<const void *>(v);
        if (how.bytes > 0 && how.bytes <= kMaxRecordBytes && Committed(p, how.bytes, false)) {
            tag = 'b';
            data = p;
            size = how.bytes;
        }
        else {
            tag = 'u';
            size = 0;
        }
    }
    for (std::uint64_t *h : {h1, h2}) {
        if (h) {
            *h = Mix(Mix(*h, &tag, 1), data, size);
        }
    }
    if (text) {
        *text = tag == 'i'   ? "-"
                : tag == 'u' ? "unreadable"
                : tag == 'v' ? std::to_string(static_cast<std::int32_t>(v))
                             : Hex(static_cast<const BYTE *>(data), static_cast<int>(size));
    }
}

// A recorded call of a once-only function begins: the checkpoint of the span of ticks that ended, the call's
// arguments into the hash, the call on the list of those running. Returns the call kept in full (or null).
FirstCall *OnceBegin(Entry &e, const Frame *f)
{
    const long tick = g_gameTicks ? g_gameTicks() : 0;
    const long span = (tick >= 0 ? tick : 0) / kCheckpointTicks;
    Lock l;
    if (e.onceRecorded > 0 && span != e.onceSpan) {
        if (static_cast<int>(e.checkpoints.size()) < kMaxCheckpoints) {
            e.checkpoints.push_back({e.onceSpan * kCheckpointTicks, e.onceRecorded, e.onceEffectCalls, e.onceHash});
        }
        else {
            ++e.checkpointsDropped;
        }
    }
    e.onceSpan = span;
    ++e.onceRecorded;
    FirstCall *fc = nullptr;
    if (static_cast<int>(e.first.size()) < kFirstRecorded) {
        e.first.push_back(FirstCall{tick, {}, 0, 0, false, {}, 0}); // (reserved at install: the address stays)
        fc = &e.first.back();
    }
    e.onceHash = Mix(e.onceHash, "C", 1);
    std::string text;
    if (e.r->convention.conv == Conv::kThiscall) {
        RecordArg(Value, f->ecx, &e.onceHash, nullptr, fc ? &text : nullptr);
        if (fc) {
            fc->args.push_back("this " + text);
        }
    }
    const Implementation &im = e.r->impl;
    for (int i = 0; i < e.r->convention.args && i < kMaxArgs; ++i) {
        RecordArg(im.recordCount < 0 ? Value : im.record[i], f->args[i], &e.onceHash, nullptr, fc ? &text : nullptr);
        if (fc) {
            fc->args.push_back(text);
        }
    }
    if (g_onceRunCount < kMaxOnceDepth) {
        g_onceRuns[g_onceRunCount] = {&e, fc};
    }
    else if (g_onceRunCount == kMaxOnceDepth) {
        core_log("reimpl: %s: more once-only functions inside one another than the record follows; the run is "
                 "invalid", e.r->name);
        SetInvalid("once-only functions nested too deep to record");
    }
    ++g_onceRunCount;
    return fc;
}

// The call ended: with its result (returned), or given up after a fault of ours (the original runs it again, not
// recorded; the run is invalid by then).
void OnceEnd(Entry &e, FirstCall *fc, bool returned, std::uint32_t eax, std::uint32_t edx)
{
    Lock l;
    --g_onceRunCount;
    if (!returned) {
        return;
    }
    const std::uint32_t kept = eax & e.r->compare.mask;
    e.onceHash = Mix(Mix(e.onceHash, "R", 1), &kept, sizeof(kept));
    // edx only for a registration that compares it: every other record is what it was without this.
    const std::uint32_t keptEdx = edx & e.r->compare.edxMask;
    if (e.r->compare.edxMask) {
        e.onceHash = Mix(Mix(e.onceHash, "D", 1), &keptEdx, sizeof(keptEdx));
    }
    if (fc) {
        fc->eax = kept;
        fc->edx = keptEdx;
        fc->returned = true;
    }
}

extern "C" void __cdecl ReimplEffectNote(EffectSite *s, const std::uint32_t *frame)
{
    if (GetCurrentThreadId() != g_mainThread || g_onceRunCount == 0 || g_onceQuiet) {
        return;
    }
    const DWORD lastError = GetLastError();
    // The innermost once-only function running that names this callee.
    Entry *e = nullptr;
    FirstCall *fc = nullptr;
    int use = -1;
    for (int i = std::min(g_onceRunCount, kMaxOnceDepth) - 1; i >= 0 && !e; --i) {
        Entry &x = *g_onceRuns[i].e;
        for (std::size_t k = 0; k < x.effects.size(); ++k) {
            if (x.effects[k].site == s) {
                e = &x;
                fc = g_onceRuns[i].first;
                use = static_cast<int>(k);
                break;
            }
        }
    }
    if (e) {
        Lock l;
        EffectUse &u = e->effects[static_cast<std::size_t>(use)];
        ++u.calls;
        ++e->onceEffectCalls;
        const std::int32_t callee = u.callee;
        e->onceHash = Mix(Mix(e->onceHash, "E", 1), &callee, sizeof(callee));
        FirstEffect *fe = nullptr;
        if (fc) {
            if (static_cast<int>(fc->effects.size()) < kMaxFirstEffects) {
                fc->effects.push_back(FirstEffect{use, {}});
                fe = &fc->effects.back();
            }
            else {
                ++fc->effectsDropped;
            }
        }
        std::string text;
        // The saved registers: edi esi ebp esp ebx edx ecx eax, the flags, the return address, the arguments.
        if (s->convention.conv == Conv::kThiscall) {
            RecordArg(Value, frame[6], &e->onceHash, &u.hash, fe ? &text : nullptr);
            if (fe) {
                fe->args.push_back("this " + text);
            }
        }
        for (int i = 0; i < s->convention.args && i < kMaxArgs; ++i) {
            RecordArg(s->record[i], frame[10 + i], &e->onceHash, &u.hash, fe ? &text : nullptr);
            if (fe) {
                fe->args.push_back(text);
            }
        }
    }
    SetLastError(lastError);
}

// A compared call during which a once-only function was reached: it ran in both sides by then. The call is not
// compared; as after an outside effect, the function runs the original from then on and the run is invalid.
void OnceJudge(Entry &e)
{
    const std::string what = std::string("a once-only function inside a comparison: ") + e.onceInside +
                             " in a compared call of " + e.r->name;
    e.onceInside = nullptr;
    ++e.trip.outsideCalls;
    if (e.trip.first.empty()) {
        e.trip.first = what;
    }
    core_log("reimpl: %s (call %ld): it ran in both sides; %s runs the original from now on; the run is invalid",
             what.c_str(), e.c.compared + e.c.exceptions, e.r->name);
    SetInvalid(what);
    core::diag::trace::Stop("reimpl: a once-only function was reached inside a comparison");
    core::diag::Disable(e.feature, "a once-only function was reached while it was compared");
    Notify(e, core::ui::notice::kShadowOutsideFormat);
}

// The tripwire's judgement of one outermost compared call: rows 1 and 2 hold what each side called. An import outside
// the harmless list (or our DirectDraw) in either side makes the call invalid; a harmless one called a different
// number of times is a difference (its name and both numbers in *diffImport...). True when the call stays valid.
bool TripJudge(Entry &e, std::string *diffImport, long *diffOurs, long *diffOriginal)
{
    const std::size_t n = g_slots.size();
    std::string outside;
    for (std::size_t i = 0; i < n; ++i) {
        const long ours = g_tripCounts[1 * n + i], original = g_tripCounts[2 * n + i];
        if (!ours && !original) {
            continue;
        }
        if (!g_slots[i].harmless) {
            if (outside.empty()) {
                outside = g_slots[i].name + " in " + (ours ? (original ? "both sides" : "ours") : "the original") +
                          " (" + std::to_string(ours) + "/" + std::to_string(original) + " calls)";
            }
            continue;
        }
        if (ours != original && diffImport->empty()) {
            *diffImport = g_slots[i].name;
            *diffOurs = ours;
            *diffOriginal = original;
        }
    }
    if (outside.empty()) {
        return true;
    }
    ++e.trip.outsideCalls;
    if (e.trip.first.empty()) {
        e.trip.first = outside;
    }
    core_log("reimpl: %s: OUTSIDE EFFECT: %s during its comparison (call %ld); it runs the original from now on; the "
             "run is invalid", e.r->name, outside.c_str(), e.c.compared + e.c.exceptions);
    SetInvalid("outside effect: " + outside + " in a compared call of " + e.r->name);
    core::diag::trace::Stop("reimpl: a compared call reached outside the game");
    core::diag::Disable(e.feature, "a compared call reached outside the game (the tripwire)");
    Notify(e, core::ui::notice::kShadowOutsideFormat);
    return false;
}

void TripRow(LONG row)
{
    InterlockedExchange(&g_tripRow, row);
}

// One comparison: ours, put back, the original last. Returns the last error code the original left.
DWORD Compare(Entry &e, Frame *f, bool inTick)
{
    const long call = e.c.compared + e.c.exceptions;
    const bool stateful = e.r->impl.kind == Kind::kStateful;
    const bool audit = g_audit > 0 && g_audit1 && call % g_audit == 0;
    // Only the outermost comparison counts the tripwire's rows (a pure function compared inside another one's side
    // belongs to that side).
    const bool trip = g_tripInstalled && t_phase == Phase::kNone;
    // A once-only function reached from here until both sides are done ran twice: it tells the outermost comparison.
    const bool outermost = t_comparing == nullptr;
    if (outermost) {
        t_comparing = &e;
        e.onceInside = nullptr;
    }
    if (trip) {
        const std::size_t n = g_slots.size();
        for (std::size_t i = 0; i < 2 * n; ++i) {
            g_tripCounts[n + i] = 0;
        }
    }
    if (stateful) {
        SaveSpans(e, e.backup);
    }
    if (audit) {
        CopyData(g_audit1);
    }
    CoreReimplRegs ro{}, rg{};
    if (trip) {
        TripRow(1);
    }
    const bool ok = OursSide(e, f, &ro);
    if (trip) {
        TripRow(IdleRow());
    }
    if (ok && stateful) {
        SaveSpans(e, e.ours);
    }
    if (audit && ok) {
        AuditCompare(e, g_audit1, true, call);
    }
    if (stateful) {
        PutSpans(e, e.backup);
    }
    if (audit) {
        CopyData(g_audit2);
    }
    if (trip) {
        TripRow(2);
    }
    Original(e, f, &rg);
    if (trip) {
        TripRow(IdleRow());
    }
    if (outermost) {
        t_comparing = nullptr;
    }
    if (audit) {
        AuditCompare(e, g_audit2, false, call);
        ++e.c.audits;
    }
    f->eax = rg.eax, f->edx = rg.edx, f->ecx = rg.ecx, f->flags = rg.flags;
    if (outermost && e.onceInside) {
        OnceJudge(e);
        return rg.lastError; // not compared: the call is invalid
    }
    if (!ok) {
        return rg.lastError;
    }
    std::string diffImport;
    long diffOurs = 0, diffOriginal = 0;
    if (trip && !TripJudge(e, &diffImport, &diffOurs, &diffOriginal)) {
        return rg.lastError; // not compared: the call is invalid
    }
    ++e.c.compared;
    e.c.edxDifferences += ((ro.edx ^ rg.edx) & ~e.r->compare.edxMask) != 0; // (outside the compared bits)
    e.c.ecxDifferences += ro.ecx != rg.ecx;
    e.c.flagsDifferences += ((ro.flags ^ rg.flags) & kFlagsCompared) != 0;
    const bool eaxDiffers = ((ro.eax ^ rg.eax) & e.r->compare.mask) != 0;
    const bool edxDiffers = ((ro.edx ^ rg.edx) & e.r->compare.edxMask) != 0;
    long bytes = 0;
    std::vector<Segment> segs;
    if (stateful) {
        std::size_t at = 0;
        for (const Span &s : e.spans) {
            const BYTE *now = s.p, *mine = e.ours.data() + at;
            at += s.size;
            if (std::memcmp(now, mine, s.size) == 0) {
                continue;
            }
            DWORD first = s.size, count = 0;
            for (DWORD i = 0; i < s.size; ++i) {
                if (now[i] != mine[i]) {
                    first = first == s.size ? i : first;
                    ++count;
                }
            }
            bytes += count;
            if (static_cast<int>(segs.size()) < kMaxSegments) {
                Segment g{};
                g.address = GameAddr(s.p + first);
                g.region = s.region;
                g.record = s.record;
                g.offset = first;
                g.bytes = count;
                g.shown = static_cast<int>(std::min<DWORD>(kShown, s.size - first));
                std::memcpy(g.ours, mine + first, g.shown);
                std::memcpy(g.original, now + first, g.shown);
                segs.push_back(g);
            }
        }
    }
    if (!diffImport.empty()) {
        ++e.trip.countDifferences;
    }
    if (!eaxDiffers && !edxDiffers && bytes == 0 && diffImport.empty()) {
        return rg.lastError;
    }
    ++e.c.differences;
    Lock l;
    if (static_cast<int>(e.diffs.size()) < kMaxDiffs) {
        Diff d{};
        d.call = call;
        d.tick = g_gameTicks ? g_gameTicks() : 0;
        d.inTick = inTick;
        d.from = GameAddr(reinterpret_cast<const void *>(f->ret));
        d.nargs = e.r->convention.args;
        std::memcpy(d.args, f->args, sizeof(std::uint32_t) * d.nargs);
        d.ours = ro;
        d.original = rg;
        d.eaxDiffers = eaxDiffers;
        d.edxDiffers = edxDiffers;
        d.bytes = bytes;
        d.segments = std::move(segs);
        d.import = diffImport;
        d.importOurs = diffOurs;
        d.importOriginal = diffOriginal;
        core_log("reimpl: DIFFERENCE %s call %ld (game tick %ld, %s the tick, from 0x%lx): eax ours 0x%08lx, original "
                 "0x%08lx (compared 0x%08lx); edx ours 0x%08lx, original 0x%08lx (compared 0x%08lx); %ld byte(s) of "
                 "its memory differ%s%s", e.r->name, call, d.tick,
                 inTick ? "inside" : "outside", d.from, static_cast<unsigned long>(ro.eax),
                 static_cast<unsigned long>(rg.eax), static_cast<unsigned long>(e.r->compare.mask),
                 static_cast<unsigned long>(ro.edx), static_cast<unsigned long>(rg.edx),
                 static_cast<unsigned long>(e.r->compare.edxMask), bytes,
                 diffImport.empty() ? "" : "; calls of ",
                 diffImport.empty() ? "" : (diffImport + " ours " + std::to_string(diffOurs) + ", original " +
                                            std::to_string(diffOriginal)).c_str());
        e.diffs.push_back(std::move(d));
    }
    else if (e.c.differences % 1000 == 0) {
        core_log("reimpl: %s: %ld differences so far", e.r->name, e.c.differences);
    }
    if (!e.notified) {
        e.notified = true;
        Notify(e, core::ui::notice::kShadowDifferenceFormat);
    }
    return rg.lastError;
}

DWORD RunOurs(Entry &e, Frame *f)
{
    const bool stateful = e.r->impl.kind == Kind::kStateful;
    if (stateful) {
        SaveSpans(e, e.backup);
    }
    CoreReimplRegs r{};
    if (!OursSide(e, f, &r)) {
        if (stateful) {
            PutSpans(e, e.backup);
        }
        Original(e, f, &r);
    }
    f->eax = r.eax, f->edx = r.edx, f->ecx = r.ecx, f->flags = r.flags;
    return r.lastError;
}

// Inside another comparison (or the same function re-entered), on the outer call's own side: the outer call keeps
// the backup of the memory and puts it back, so nothing is saved or put back here (saving here would overwrite the
// outer call's backup when the same function is re-entered).
DWORD RunNested(Entry &e, Frame *f)
{
    CoreReimplRegs r{};
    if (!OursSide(e, f, &r)) {
        Original(e, f, &r);
    }
    f->eax = r.eax, f->edx = r.edx, f->ecx = r.ecx, f->flags = r.flags;
    return r.lastError;
}

DWORD RunOriginal(Entry &e, Frame *f)
{
    CoreReimplRegs r{};
    Original(e, f, &r);
    f->eax = r.eax, f->edx = r.edx, f->ecx = r.ecx, f->flags = r.flags;
    return r.lastError;
}

// A once-only function, one side only: the original in record mode (in whatever phase the caller is in: recording
// replaces nothing), ours in ours mode; either way the call goes into the record. After a fault of ours the declared
// memory is put back and the original runs the call again (an effect ours made already happens a second time; the
// run is invalid).
DWORD RunOnce(Entry &e, Frame *f)
{
    FirstCall *fc = OnceBegin(e, f);
    CoreReimplRegs r{};
    if (e.mode == Mode::kRecord) {
        SetLastError(t_entryError);
        CallWith(e.trampoline, f, e.r->convention.args, &r);
        r.lastError = GetLastError();
        if (!StackOk(e, r)) {
            ConventionError(e, "the original");
        }
        OnceEnd(e, fc, true, r.eax, r.edx);
    }
    else {
        const bool outer = e.onceDepth == 0; // (re-entered: the outer run keeps the backup)
        if (outer) {
            SaveSpans(e, e.backup);
        }
        ++e.onceDepth;
        const bool ok = OursSide(e, f, &r);
        --e.onceDepth;
        OnceEnd(e, fc, ok, r.eax, r.edx);
        if (!ok) {
            if (outer) {
                PutSpans(e, e.backup);
            }
            Original(e, f, &r);
        }
    }
    f->eax = r.eax, f->edx = r.edx, f->ecx = r.ecx, f->flags = r.flags;
    return r.lastError;
}

extern "C" void __cdecl ReimplDispatch(Entry *ep, Frame *f)
{
    Entry &e = *ep;
    // The caller's last error code, before anything of ours runs: each side starts from it, and the game gets back
    // what the side that counts (the original's, or ours in "ours" mode) left.
    const DWORD entryError = GetLastError();
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    const DWORD prevEntryError = t_entryError;
    t_entryError = entryError;
    const bool main = GetCurrentThreadId() == g_mainThread;
    const bool inTick = main && g_inTick != 0;
    ++e.c.calls[inTick ? 1 : 0];
    DWORD lastError;
    if (!main) {
        ++e.c.otherThread;
        lastError = RunOriginal(e, f);
    }
    else if (e.r->impl.kind == Kind::kOnce && t_comparing) {
        // Reached while another function is being compared: it runs in both sides whatever is done here. The
        // original runs, nothing is recorded, and the comparison is told (it is invalid).
        ++e.onceInsideComparison;
        if (!t_comparing->onceInside) {
            t_comparing->onceInside = e.r->name;
        }
        lastError = RunOriginal(e, f);
    }
    else if (!core::diag::Enabled(e.feature)) {
        lastError = RunOriginal(e, f);
    }
    else if (e.r->impl.kind == Kind::kOnce) {
        NoteArgs(e, f);
        lastError = RunOnce(e, f);
    }
    else if ((e.r->impl.kind == Kind::kStateful || e.mode == Mode::kOurs) && t_phase != Phase::kNone) {
        ++e.c.nested; // follows the outer comparison's side
        NoteArgs(e, f); // its arguments as seen, on whichever side (the ranges are checked against what was compared)
        if (t_phase == Phase::kOurs) {
            lastError = RunNested(e, f);
        }
        else {
            lastError = RunOriginal(e, f);
        }
    }
    else {
        NoteArgs(e, f);
        if (e.mode == Mode::kCompare) {
            lastError = Compare(e, f, inTick);
        }
        else {
            lastError = RunOurs(e, f);
        }
    }
    t_entryError = prevEntryError;
    QueryPerformanceCounter(&t1);
    e.qpc += t1.QuadPart - t0.QuadPart;
    SetLastError(lastError);
}

// --- the environment

std::string Trim(const std::string &s)
{
    std::size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t')) {
        ++b;
    }
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) {
        --e;
    }
    return s.substr(b, e - b);
}

std::vector<std::string> Split(const std::string &s, char c)
{
    std::vector<std::string> out;
    std::size_t b = 0;
    for (;;) {
        const std::size_t e = s.find(c, b);
        out.push_back(Trim(s.substr(b, e == std::string::npos ? std::string::npos : e - b)));
        if (e == std::string::npos) {
            return out;
        }
        b = e + 1;
    }
}

bool ValidName(const char *n)
{
    if (!n || !(*n >= 'a' && *n <= 'z')) {
        return false;
    }
    for (const char *p = n; *p; ++p) {
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_')) {
            return false;
        }
    }
    return true;
}

// The modes asked for: modes[i] for game.list[i]. False with why when anything is not understood.
bool ParseModes(const std::string &text, const Replaced *const *list, int count, std::vector<Mode> *modes,
                long *audit, bool *observe, std::vector<std::string> *onceNotCompared, std::string *why)
{
    bool compareAll = false;
    onceNotCompared->clear();
    modes->assign(count, Mode::kOriginal);
    std::vector<bool> named(count, false);
    *audit = 0;
    *observe = false;
    bool auditSeen = false, anyCompare = false;
    for (const std::string &item : Split(text, ';')) {
        const std::size_t colon = item.find(':');
        if (item.empty() || colon == std::string::npos) {
            *why = "\"" + item + "\" is not <mode>:<value>";
            return false;
        }
        const std::string word = Trim(item.substr(0, colon)), value = Trim(item.substr(colon + 1));
        if (word == "audit") {
            char *end = nullptr;
            const long n = std::strtol(value.c_str(), &end, 10);
            if (auditSeen || value.empty() || *end || n <= 0) {
                *why = "audit:" + value + " is not one positive number (or audit is given twice)";
                return false;
            }
            auditSeen = true;
            *audit = n;
            continue;
        }
        if (word == "observe") {
            if (*observe || value != "imports") {
                *why = "observe:" + value + " is not observe:imports (or observe is given twice)";
                return false;
            }
            *observe = true;
            continue;
        }
        Mode m;
        if (word == "compare") {
            m = Mode::kCompare;
        }
        else if (word == "ours") {
            m = Mode::kOurs;
        }
        else if (word == "record") {
            m = Mode::kRecord;
        }
        else {
            *why = "unknown mode \"" + word + "\"";
            return false;
        }
        const std::vector<std::string> names = Split(value, ',');
        if (!names.empty() && names[0] == "all") {
            // "all" of compare is every registration that can be compared, of record every once-only one. It may be
            // followed by "-<switch>" items, each one of those "all" takes: they are left out (free for another mode).
            compareAll |= m == Mode::kCompare;
            const auto takes = [&](int i) {
                const bool once = list[i]->impl.kind == Kind::kOnce;
                return !((m == Mode::kCompare && once) || (m == Mode::kRecord && !once));
            };
            std::vector<bool> left(count, false);
            for (std::size_t j = 1; j < names.size(); ++j) {
                const std::string &n = names[j];
                if (n.size() < 2 || n[0] != '-') {
                    *why = "\"" + n + "\": after \"all\" only \"-<switch>\" items may follow";
                    return false;
                }
                int k = -1;
                for (int i = 0; i < count; ++i) {
                    if (n.compare(1, std::string::npos, list[i]->name) == 0) {
                        k = i;
                    }
                }
                if (k < 0) {
                    *why = "\"" + n.substr(1) + "\" is not a replaced function of this build";
                    return false;
                }
                if (!takes(k)) {
                    *why = "\"" + n.substr(1) + "\" is not one that " + word + ":all takes";
                    return false;
                }
                if (left[k]) {
                    *why = "\"" + n.substr(1) + "\" is left out twice";
                    return false;
                }
                left[k] = true;
            }
            for (int i = 0; i < count; ++i) {
                if (!takes(i) || left[i]) {
                    continue;
                }
                if (named[i]) {
                    *why = std::string("\"") + list[i]->name + "\" is in two modes";
                    return false;
                }
                named[i] = true;
                (*modes)[i] = m;
            }
            anyCompare |= m == Mode::kCompare;
            continue;
        }
        for (const std::string &n : names) {
            int k = -1;
            for (int i = 0; i < count; ++i) {
                if (n == list[i]->name) {
                    k = i;
                }
            }
            if (n == "all") {
                *why = "\"all\" must be alone in its list";
                return false;
            }
            if (k < 0) {
                *why = "\"" + n + "\" is not a replaced function of this build";
                return false;
            }
            if (named[k]) {
                *why = "\"" + n + "\" is named twice (in two modes, or twice in one)";
                return false;
            }
            const bool once = list[k]->impl.kind == Kind::kOnce;
            if (m == Mode::kCompare && once) {
                *why = "\"" + n + "\": a once-only function cannot be compared (ours:, or record: for the original)";
                return false;
            }
            if (m == Mode::kRecord && !once) {
                *why = "\"" + n + "\": record is for once-only functions";
                return false;
            }
            named[k] = true;
            (*modes)[k] = m;
            anyCompare |= m == Mode::kCompare;
        }
    }
    if (auditSeen && !anyCompare) {
        *why = "audit without any function in compare mode";
        return false;
    }
    for (int i = 0; compareAll && i < count; ++i) {
        if (list[i]->impl.kind == Kind::kOnce && (*modes)[i] == Mode::kOriginal) {
            onceNotCompared->push_back(list[i]->name);
        }
    }
    return true;
}

// The bytes a registration declares, as sorted and merged [low, high) intervals of the game's addresses.
std::vector<std::pair<unsigned long long, unsigned long long>> Intervals(const Replaced &r)
{
    std::vector<std::pair<unsigned long long, unsigned long long>> v;
    std::vector<Span> placed;
    int grown = 0;
    std::string why;
    const bool placedNow = core::site::g_largerLayout && PlaceRegions(r, &placed, &grown, &why);
    if (placedNow) {
        // Where the records are now (a region placed from its table's new start; the old addresses of two tables no
        // longer follow each other). A region that cannot be placed refuses the registration before this is asked.
        for (const Span &s : placed) {
            const unsigned long long lo = reinterpret_cast<std::uintptr_t>(s.p);
            v.push_back({lo, lo + s.size});
        }
    }
    for (int k = 0; !placedNow && k < r.impl.writeCount; ++k) {
        const Region &g = r.impl.writes[k];
        for (DWORD n = 0; n < g.count; ++n) {
            const unsigned long long lo = static_cast<unsigned long long>(g.address) + n * static_cast<unsigned long long>(g.stride);
            v.push_back({lo, lo + g.size});
        }
    }
    std::sort(v.begin(), v.end());
    std::vector<std::pair<unsigned long long, unsigned long long>> out;
    for (const auto &x : v) {
        if (!out.empty() && x.first <= out.back().second) {
            out.back().second = std::max(out.back().second, x.second);
        }
        else {
            out.push_back(x);
        }
    }
    return out;
}

// Whether every byte inner declares is declared by outer too; *missing: the first one that is not.
bool Covers(const Replaced &outer, const Replaced &inner, unsigned long long *missing)
{
    const auto o = Intervals(outer), in = Intervals(inner);
    std::size_t k = 0;
    for (const auto &x : in) {
        unsigned long long at = x.first;
        while (at < x.second) {
            while (k < o.size() && o[k].second <= at) {
                ++k;
            }
            if (k == o.size() || o[k].first > at) {
                *missing = at;
                return false;
            }
            at = o[k].second;
        }
    }
    return true;
}

// What a registration's kind allows of its callees (nothing here reads the game's memory).
bool KindRules(const Replaced &r, std::string *why)
{
    if (r.calls.count < 0 || r.calls.count > 64 || (r.calls.count > 0 && !r.calls.list)) {
        *why = std::string("\"") + r.name + "\": its list of callees cannot be read";
        return false;
    }
    for (int k = 0; k < r.calls.count; ++k) {
        const Callee &c = r.calls.list[k];
        if (c.kind == CalleeKind::kTwice && c.site && c.site->name && r.impl.kind == Kind::kPure) {
            *why = std::string("\"") + r.name + "\" is pure but calls " + c.site->name + " twice (an original that "
                   "writes memory): a pure function may only call pure replaced functions";
            return false;
        }
        if (c.kind == CalleeKind::kEffect && c.site && c.site->name && r.impl.kind != Kind::kOnce) {
            *why = std::string("\"") + r.name + "\" calls " + c.site->name + " as an Effect: only a once-only "
                   "registration may (a function with such a callee cannot be run twice)";
            return false;
        }
        if (c.kind == CalleeKind::kOurs && c.replaced && c.replaced->name) {
            const Replaced &in = *c.replaced;
            if (in.impl.kind == Kind::kOnce && r.impl.kind != Kind::kOnce) {
                *why = std::string("\"") + r.name + "\" calls the once-only \"" + in.name + "\": it must be once-only "
                       "itself (it cannot be run twice either)";
                return false;
            }
            if (in.impl.kind != Kind::kPure && r.impl.kind == Kind::kPure) {
                *why = std::string("\"") + r.name + "\" is pure but calls \"" + in.name + "\", which writes memory";
                return false;
            }
        }
    }
    return true;
}

// An Effect callee is one entry of ours whoever names it: recorded the same way by every registration, and nobody's
// Twice (it would run twice there).
bool EffectSiteRules(const Replaced *const *list, int count, std::string *why)
{
    for (int i = 0; i < count; ++i) {
        for (int k = 0; k < list[i]->calls.count; ++k) {
            const Callee &c = list[i]->calls.list[k];
            if (c.kind != CalleeKind::kEffect || !c.site) {
                continue;
            }
            for (int j = 0; j < count; ++j) {
                for (int m = 0; m < list[j]->calls.count; ++m) {
                    const Callee &o = list[j]->calls.list[m];
                    if (o.kind == CalleeKind::kOurs || !o.site || o.site->address != c.site->address || &o == &c) {
                        continue;
                    }
                    if (o.kind == CalleeKind::kTwice) {
                        *why = std::string("\"") + list[j]->name + "\" calls " + o.site->name + " as Twice, \"" +
                               list[i]->name + "\" as an Effect: it is one or the other";
                        return false;
                    }
                    bool same = o.convention.conv == c.convention.conv && o.convention.args == c.convention.args;
                    for (int a = 0; same && a < c.convention.args && a < kMaxArgs; ++a) {
                        same = o.record[a].kind == c.record[a].kind && o.record[a].bytes == c.record[a].bytes;
                    }
                    if (!same) {
                        *why = std::string("the Effect callee ") + c.site->name + " is recorded in two ways (\"" +
                               list[i]->name + "\" and \"" + list[j]->name + "\")";
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

// The hooks of the game layer's own a callee that runs twice may have (core::reimpl::Game::hooks).
const KnownHook *g_knownHooks = nullptr;
int g_knownHookCount = 0;

// Whether what stands at a hooked function is the hook the game layer names for it, untouched since; before: the
// function's first bytes from before it.
bool KnownHookAt(DWORD address, BYTE (&before)[8])
{
    const void *detour = nullptr;
    if (!core_hook_find(GamePtr(address), &detour, before)) {
        return false;
    }
    for (int i = 0; i < g_knownHookCount; ++i) {
        if (g_knownHooks[i].address == address && g_knownHooks[i].detour && g_knownHooks[i].detour == detour) {
            return true;
        }
    }
    return false;
}

// A registration's callees (Calls): every one usable, and what it implies of the caller.
bool CheckCalls(const Replaced &r, const Replaced *const *list, int count, std::string *why)
{
    char buf[240];
    if (!KindRules(r, why)) {
        return false;
    }
    for (int k = 0; k < r.calls.count; ++k) {
        const Callee &c = r.calls.list[k];
        if (c.kind == CalleeKind::kTwice) {
            const core::site::Site *s = c.site;
            if (!s || !s->name) {
                *why = std::string("\"") + r.name + "\": callee " + std::to_string(k) + " has no site";
                return false;
            }
            if (r.impl.kind == Kind::kPure) {
                *why = std::string("\"") + r.name + "\" is pure but calls " + s->name + " twice (an original that "
                       "writes memory): a pure function may only call pure replaced functions";
                return false;
            }
            for (int j = 0; j < count; ++j) {
                if (list[j]->address == s->address) {
                    *why = std::string("\"") + r.name + "\": " + s->name + " is the replaced function \"" +
                           list[j]->name + "\" of this build (Ours, not Twice)";
                    return false;
                }
            }
            if (s->address == r.address) {
                *why = std::string("\"") + r.name + "\" names itself as a callee";
                return false;
            }
            if (core_hook_is_installed(GamePtr(s->address))) {
                BYTE before[8];
                if (!KnownHookAt(s->address, before)) {
                    std::snprintf(buf, sizeof(buf), "\"%s\": its callee %s at 0x%lx is hooked: our detour would run in "
                                  "both sides, outside what is compared", r.name, s->name,
                                  static_cast<unsigned long>(s->address));
                    *why = buf;
                    return false;
                }
                BYTE expect[8];
                core::site::Expected(s->address, s->expect, expect, sizeof(expect));
                if (std::memcmp(before, expect, sizeof(expect)) != 0) {
                    std::snprintf(buf, sizeof(buf), "\"%s\": its callee %s at 0x%lx: the first bytes before the hook "
                                  "were not the known ones", r.name, s->name, static_cast<unsigned long>(s->address));
                    *why = buf;
                    return false;
                }
                core_log("reimpl: %s: its callee %s at 0x%lx has a hook of the game layer's own, which runs in both "
                         "sides", r.name, s->name, static_cast<unsigned long>(s->address));
            }
            else if (!Committed(GamePtr(s->address), 8, false) || !SameBytes(s->address, s->expect)) {
                std::snprintf(buf, sizeof(buf), "\"%s\": its callee %s at 0x%lx: the first bytes are not the known "
                              "ones", r.name, s->name, static_cast<unsigned long>(s->address));
                *why = buf;
                return false;
            }
            continue;
        }
        if (c.kind == CalleeKind::kEffect) {
            const core::site::Site *s = c.site;
            if (!s || !s->name) {
                *why = std::string("\"") + r.name + "\": callee " + std::to_string(k) + " has no site";
                return false;
            }
            if (r.impl.kind != Kind::kOnce) {
                *why = std::string("\"") + r.name + "\" calls " + s->name + " as an Effect: only a once-only "
                       "registration may (a function with such a callee cannot be run twice)";
                return false;
            }
            bool ways = c.convention.args >= 0 && c.convention.args <= kMaxArgs && c.recordCount == c.convention.args;
            for (int a = 0; ways && a < c.recordCount; ++a) {
                ways = c.record[a].kind != Rec::kBytes || (c.record[a].bytes > 0 && c.record[a].bytes <= kMaxRecordBytes);
            }
            if (!ways) {
                std::snprintf(buf, sizeof(buf), "\"%s\": its Effect callee %s needs one way of recording per argument "
                              "(Value, Bytes(1..%lu) or Ignore), at most %d arguments", r.name, s->name,
                              static_cast<unsigned long>(kMaxRecordBytes), kMaxArgs);
                *why = buf;
                return false;
            }
            for (int j = 0; j < count; ++j) {
                if (list[j]->address == s->address) {
                    *why = std::string("\"") + r.name + "\": " + s->name + " is the replaced function \"" +
                           list[j]->name + "\" of this build (Ours, not Effect)";
                    return false;
                }
            }
            if (!Committed(GamePtr(s->address), 8, false) || !SameBytes(s->address, s->expect)) {
                std::snprintf(buf, sizeof(buf), "\"%s\": its callee %s at 0x%lx: the first bytes are not the known "
                              "ones (or hooked)", r.name, s->name, static_cast<unsigned long>(s->address));
                *why = buf;
                return false;
            }
            if (core_hook_is_installed(GamePtr(s->address))) {
                std::snprintf(buf, sizeof(buf), "\"%s\": its Effect callee %s at 0x%lx is hooked already: its calls "
                              "cannot be recorded at its entry", r.name, s->name,
                              static_cast<unsigned long>(s->address));
                *why = buf;
                return false;
            }
            continue;
        }
        if (c.kind != CalleeKind::kOurs || !c.replaced) {
            *why = std::string("\"") + r.name + "\": callee " + std::to_string(k) + " is neither Twice, Ours nor "
                   "Effect";
            return false;
        }
        const Replaced &in = *c.replaced;
        bool listed = false;
        for (int j = 0; j < count; ++j) {
            listed |= list[j] == &in;
        }
        if (!listed) {
            *why = std::string("\"") + r.name + "\": its callee \"" + (in.name ? in.name : "") + "\" is not a "
                   "replaced function of this build";
            return false;
        }
        if (&in == &r) {
            *why = std::string("\"") + r.name + "\" names itself as a callee";
            return false;
        }
        if (in.impl.kind == Kind::kOnce && r.impl.kind != Kind::kOnce) {
            *why = std::string("\"") + r.name + "\" calls the once-only \"" + in.name + "\": it must be once-only "
                   "itself (it cannot be run twice either)";
            return false;
        }
        if (in.impl.kind != Kind::kPure) {
            if (r.impl.kind == Kind::kPure) {
                *why = std::string("\"") + r.name + "\" is pure but calls \"" + in.name + "\", which writes memory";
                return false;
            }
            unsigned long long missing = 0;
            if (!Covers(r, in, &missing)) {
                std::snprintf(buf, sizeof(buf), "\"%s\": the memory of its callee \"%s\" is not all inside its own "
                              "(0x%llx is not)", r.name, in.name, missing);
                *why = buf;
                return false;
            }
        }
    }
    return true;
}

// The registrations themselves (every one of the build, whatever is switched on).
bool CheckList(const Replaced *const *list, int count, std::string *why)
{
    char buf[200];
    for (int i = 0; i < count; ++i) {
        const Replaced &r = *list[i];
        if (!ValidName(r.name)) {
            *why = std::string("the switch name \"") + (r.name ? r.name : "") + "\" is not lowercase letters, digits "
                   "and '_'";
            return false;
        }
        for (int j = 0; j < i; ++j) {
            if (std::strcmp(list[j]->name, r.name) == 0 || list[j]->address == r.address) {
                *why = std::string("\"") + r.name + "\" and \"" + list[j]->name + "\": the same name or address";
                return false;
            }
        }
        if (r.convention.args < 0 || r.convention.args > kMaxArgs || !r.impl.fn || r.branches.count < 0 ||
            r.branches.count > 4096) {
            *why = std::string("\"") + r.name + "\": its convention, implementation or branch count cannot be used";
            return false;
        }
        if (r.impl.kind == Kind::kPure ? r.impl.writeCount != 0
                                        : r.impl.kind == Kind::kStateful ? r.impl.writeCount < 0 ||
                                                                               (r.impl.writeCount == 0) != !r.impl.writes
                                                                         : r.impl.writeCount < 0) {
            *why = std::string("\"") + r.name + "\": a pure function declares no memory, a stateful one its regions "
                   "(none only through StatefulBuffers)";
            return false;
        }
        if (r.impl.kind != Kind::kOnce ? r.impl.recordCount != -1
                                        : r.impl.recordCount != -1 && r.impl.recordCount != r.convention.args) {
            *why = std::string("\"") + r.name + "\": the ways of recording its own arguments are not one per argument "
                   "(or it is not once-only)";
            return false;
        }
        for (int a = 0; r.impl.kind == Kind::kOnce && a < r.impl.recordCount; ++a) {
            if (r.impl.record[a].kind == Rec::kBytes &&
                (r.impl.record[a].bytes == 0 || r.impl.record[a].bytes > kMaxRecordBytes)) {
                *why = std::string("\"") + r.name + "\": Bytes(n) of one of its own arguments is not 1 .. " +
                       std::to_string(kMaxRecordBytes);
                return false;
            }
        }
        for (int k = 0; k < r.impl.writeCount; ++k) {
            const Region &g = r.impl.writes[k];
            const unsigned long long span =
                static_cast<unsigned long long>(g.stride) * (g.count ? g.count - 1 : 0) + g.size;
            if (g.size == 0 || g.count == 0 || (g.count > 1 && g.stride < g.size) || span > (64ull << 20) ||
                !Committed(GamePtr(g.address), static_cast<std::size_t>(span), true)) {
                std::snprintf(buf, sizeof(buf), "\"%s\": region %d (0x%lx, %lu bytes x %lu) is not writable memory",
                              r.name, k, static_cast<unsigned long>(g.address), static_cast<unsigned long>(g.size),
                              static_cast<unsigned long>(g.count));
                *why = buf;
                return false;
            }
        }
        if (core::site::g_largerLayout && !PlacedWritable(r, why)) {
            return false;
        }
        if (!Committed(GamePtr(r.address), 8, false) || !SameBytes(r.address, r.expect)) {
            std::snprintf(buf, sizeof(buf), "\"%s\" at 0x%lx: the first bytes are not the known ones", r.name,
                          static_cast<unsigned long>(r.address));
            *why = buf;
            return false;
        }
        if (core_hook_is_installed(GamePtr(r.address))) {
            std::snprintf(buf, sizeof(buf), "\"%s\" at 0x%lx is hooked already", r.name,
                          static_cast<unsigned long>(r.address));
            *why = buf;
            return false;
        }
        if (!CheckCalls(r, list, count, why)) {
            return false;
        }
    }
    return EffectSiteRules(list, count, why);
}

bool Hex8(const std::string &s, BYTE out[8])
{
    if (s.size() != 16) {
        return false;
    }
    for (int i = 0; i < 8; ++i) {
        char pair[3] = {s[2 * i], s[2 * i + 1], 0};
        char *end = nullptr;
        const long v = std::strtol(pair, &end, 16);
        if (*end || !std::isxdigit(static_cast<unsigned char>(pair[0])) ||
            !std::isxdigit(static_cast<unsigned char>(pair[1]))) {
            return false;
        }
        out[i] = static_cast<BYTE>(v);
    }
    return true;
}

bool ReadFileText(const wchar_t *path, std::string *out)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(h, &size) && size.QuadPart < (1 << 20);
    if (ok) {
        out->resize(static_cast<std::size_t>(size.QuadPart));
        DWORD got = 0;
        ok = out->empty() || (ReadFile(h, out->data(), static_cast<DWORD>(out->size()), &got, nullptr) &&
                              got == out->size());
    }
    CloseHandle(h);
    return ok;
}

struct CountLine {
    DWORD address;
    BYTE expect[8];
    std::string name;
};

bool ParseCountList(const std::string &text, const Replaced *const *list, int count, std::vector<CountLine> *out,
                    std::string *why)
{
    int lineNo = 0;
    for (std::string line : Split(text, '\n')) {
        ++lineNo;
        const std::size_t hash = line.find('#');
        if (hash != std::string::npos) {
            line = Trim(line.substr(0, hash));
        }
        if (line.empty()) {
            continue;
        }
        std::vector<std::string> w;
        for (const std::string &x : Split(line, ' ')) {
            if (!x.empty()) {
                w.push_back(x);
            }
        }
        CountLine c{};
        char *end = nullptr;
        const unsigned long a = std::strtoul(w[0].c_str(), &end, 16);
        if (w.size() < 2 || w.size() > 3 || w[0].rfind("0x", 0) != 0 || *end || a == 0 || !Hex8(w[1], c.expect)) {
            *why = "line " + std::to_string(lineNo) + " is not <0xaddress> <16 hex digits> [name]";
            return false;
        }
        c.address = static_cast<DWORD>(a);
        c.name = w.size() == 3 ? w[2] : "";
        for (const CountLine &o : *out) {
            if (o.address == c.address) {
                *why = "line " + std::to_string(lineNo) + ": the address is listed twice";
                return false;
            }
        }
        for (int i = 0; i < count; ++i) {
            if (list[i]->address == c.address) {
                *why = "line " + std::to_string(lineNo) + ": the address is a registration's";
                return false;
            }
        }
        if (!Committed(GamePtr(c.address), 8, false) || !SameBytes(c.address, c.expect)) {
            *why = "line " + std::to_string(lineNo) + ": the first bytes at " + w[0] + " are not the ones listed";
            return false;
        }
        if (core_hook_is_installed(GamePtr(c.address))) {
            *why = "line " + std::to_string(lineNo) + ": " + w[0] + " is hooked already";
            return false;
        }
        out->push_back(c);
    }
    if (out->empty()) {
        *why = "no address in the list";
        return false;
    }
    return true;
}

std::string Utf8(const wchar_t *w)
{
    if (!w) {
        return std::string();
    }
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) {
        WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    }
    return s;
}

// A variable's value without its trailing spaces: a test runner pads the values to one fixed length, because the
// game's C runtime copies every environment string into its own heap at start-up, so another length would move
// the game's own allocations between two runs that are compared. Set but empty (only spaces) reads as "" and is
// refused by the caller. A value is read whatever its length (the system allows up to 32,767 characters); one that is
// set and cannot be read is not taken as "not set": the caller refuses the whole run and says why, so that a long list
// never quietly switches nothing on.
enum class EnvRead { kUnset, kSet, kUnreadable };
EnvRead Env(const wchar_t *name, std::wstring *out)
{
    out->clear();
    SetLastError(ERROR_SUCCESS);
    const DWORD need = GetEnvironmentVariableW(name, nullptr, 0);
    if (need == 0) {
        return GetLastError() == ERROR_ENVVAR_NOT_FOUND || GetLastError() == ERROR_SUCCESS ? EnvRead::kUnset
                                                                                           : EnvRead::kUnreadable;
    }
    if (need == 1) {
        return EnvRead::kUnset; // set to "": taken as not set, as it always was
    }
    std::vector<wchar_t> buf(need + 1);
    const DWORD n = GetEnvironmentVariableW(name, buf.data(), need + 1);
    if (n == 0 || n > need) {
        return EnvRead::kUnreadable; // changed between the two reads, or cannot be read
    }
    out->assign(buf.data(), n);
    while (!out->empty() && out->back() == L' ') {
        out->pop_back();
    }
    return EnvRead::kSet;
}

bool WriteSlot(void **slot, void *value)
{
    DWORD old = 0;
    if (!VirtualProtect(slot, sizeof(void *), PAGE_READWRITE, &old)) {
        return false;
    }
    *slot = value;
    DWORD unused = 0;
    VirtualProtect(slot, sizeof(void *), old, &unused);
    return true;
}

// Puts every import slot back as it was.
void RemoveTripwire()
{
    core::reimpl::g_ownEntry = nullptr;
    TripRow(0);
    for (Slot &s : g_slots) {
        if (s.slot && s.thunk && *s.slot == s.thunk && !WriteSlot(s.slot, s.original)) {
            core_log("reimpl: the import slot of %s could not be put back", s.name.c_str());
        }
    }
    g_slots.clear();
    g_tripCounts.reset();
    g_tripInstalled = false;
}

bool HarmlessName(const std::string &name)
{
    const std::size_t bang = name.find('!');
    if (bang == std::string::npos) {
        return false;
    }
    std::string dll = name.substr(0, bang);
    for (char &ch : dll) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    const std::string fn = name.substr(bang + 1);
    for (std::size_t i = 0; i < sizeof(kHarmless) / sizeof(kHarmless[0]); ++i) {
        if (fn == kHarmless[i] && dll == kHarmlessDll[i]) {
            return true;
        }
    }
    return false;
}

// The exe's import table in this process: every slot with its "DLL!name". False with why when it cannot be read.
bool ExeImports(std::vector<Slot> *out, std::string *why)
{
    auto *base = reinterpret_cast<BYTE *>(GetModuleHandleW(nullptr));
    auto *dos = reinterpret_cast<IMAGE_DOS_HEADER *>(base);
    if (!base || dos->e_magic != IMAGE_DOS_SIGNATURE) {
        *why = "the exe's headers cannot be read";
        return false;
    }
    auto *nt = reinterpret_cast<IMAGE_NT_HEADERS32 *>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        *why = "the exe's headers cannot be read";
        return false;
    }
    const IMAGE_DATA_DIRECTORY &dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress || !dir.Size) {
        *why = "the exe has no import table";
        return false;
    }
    for (auto *d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(base + dir.VirtualAddress); d->Name; ++d) {
        const char *dll = reinterpret_cast<const char *>(base + d->Name);
        if (!d->FirstThunk) {
            *why = std::string("the imports of ") + dll + " have no address table";
            return false;
        }
        auto *addrs = reinterpret_cast<IMAGE_THUNK_DATA32 *>(base + d->FirstThunk);
        auto *names = d->OriginalFirstThunk ? reinterpret_cast<IMAGE_THUNK_DATA32 *>(base + d->OriginalFirstThunk)
                                            : nullptr;
        for (int k = 0; addrs[k].u1.Function; ++k) {
            Slot s;
            s.slot = reinterpret_cast<void **>(&addrs[k].u1.Function);
            std::string fn;
            if (!names) {
                fn = "slot " + std::to_string(k);
            }
            else if (IMAGE_SNAP_BY_ORDINAL32(names[k].u1.Ordinal)) {
                fn = "#" + std::to_string(IMAGE_ORDINAL32(names[k].u1.Ordinal));
            }
            else {
                fn = reinterpret_cast<const char *>(
                    reinterpret_cast<IMAGE_IMPORT_BY_NAME *>(base + names[k].u1.AddressOfData)->Name);
            }
            s.name = std::string(dll) + "!" + fn;
            out->push_back(s);
        }
    }
    return true;
}

// Every slot of the import table through an entry of ours (ImportThunk), plus the row for our DirectDraw. All or
// nothing: "" or why it was refused (then nothing is changed).
std::string InstallTripwire()
{
    std::vector<Slot> slots;
    std::string why;
    if (g_testSlots) {
        for (int i = 0; i < g_testSlotCount; ++i) {
            Slot s;
            s.slot = &g_testSlots[i];
            s.name = g_testNames[i];
            slots.push_back(s);
        }
    }
    else if (g_testing) {
        // an offline test without a table of its own: only our DirectDraw's row
    }
    else if (!ExeImports(&slots, &why)) {
        return "the tripwire: " + why;
    }
    for (Slot &s : slots) {
        s.original = *s.slot;
        MEMORY_BASIC_INFORMATION mbi{};
        const DWORD exec = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if (!s.original || !VirtualQuery(s.original, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
            !(mbi.Protect & exec) || (mbi.Protect & PAGE_GUARD)) {
            return "the tripwire: the import slot of " + s.name + " does not lead to code";
        }
        if (g_code && static_cast<BYTE *>(s.original) >= g_code && static_cast<BYTE *>(s.original) < g_code + g_codeSize) {
            return "the tripwire: the import slot of " + s.name + " leads to an entry of ours already";
        }
        s.harmless = HarmlessName(s.name);
    }
    Slot own;
    own.name = kOwnDirectDraw;
    slots.push_back(own);
    const std::size_t n = slots.size();
    g_tripCounts.reset(new volatile LONG[kTripRows * n]());
    g_slots = std::move(slots);
    for (std::size_t i = 0; i + 1 < n; ++i) {
        g_slots[i].thunk = ImportThunk(static_cast<int>(i), static_cast<int>(n));
        if (!g_slots[i].thunk) {
            g_slots.clear();
            g_tripCounts.reset();
            return "the tripwire: no memory for the entries";
        }
    }
    for (std::size_t i = 0; i + 1 < n; ++i) {
        if (!WriteSlot(g_slots[i].slot, g_slots[i].thunk)) {
            const std::string name = g_slots[i].name;
            RemoveTripwire();
            return "the tripwire: the import slot of " + name + " cannot be written";
        }
    }
    g_tripInstalled = true;
    core::reimpl::g_ownEntry = &OwnEntryCount;
    int harmless = 0;
    for (const Slot &s : g_slots) {
        harmless += s.harmless;
    }
    core_log("reimpl: tripwire: %d import slot(s) of the exe (%d harmless) and our DirectDraw, counted during each "
             "side of a comparison%s", static_cast<int>(n - 1), harmless,
             g_observe ? " and inside the tick (observe:imports)" : "");
    TripRow(IdleRow());
    return std::string();
}

void RemoveAll()
{
    RemoveTripwire();
    for (auto &e : g_entries) {
        core_hook_remove(GamePtr(e->address));
    }
    for (auto &c : g_counted) {
        core_hook_remove(GamePtr(c->address));
    }
    for (auto &s : g_effectSites) {
        if (s->trampoline) {
            core_hook_remove(GamePtr(s->address));
        }
    }
    g_entries.clear();
    g_counted.clear();
    g_effectSites.clear();
    g_onceNotCompared.clear();
    g_onceRunCount = 0;
    g_onceQuiet = 0;
}

void FreeAudit()
{
    if (g_audit1) {
        VirtualFree(g_audit1, 0, MEM_RELEASE);
    }
    if (g_audit2) {
        VirtualFree(g_audit2, 0, MEM_RELEASE);
    }
    g_audit1 = g_audit2 = nullptr;
}

void TraceDone()
{
    g_traceEnded = true;
    for (auto &e : g_entries) {
        e->atEnd[0] = e->c.calls[0], e->atEnd[1] = e->c.calls[1];
        e->atEndSet = true;
    }
    for (auto &c : g_counted) {
        c->atEnd[0] = c->counts[0], c->atEnd[1] = c->counts[1];
        c->atEndSet = true;
    }
}

// The registrations the game layer gave for the larger layout (core::reimpl::Game::larger).
const Replaced *const *g_largerList = nullptr;
int g_largerListCount = 0;

// The tables lie in the larger layout: a registration that is not on the game layer's list for it computes its
// records from the old places and counts (past them it would read and write the wrong table), so it stays the game's
// own. The log names each one: those asked for by their own name (the run proves nothing about them), and how many
// "all" left out.
void LargerOnly(const Replaced *const *list, int count, const std::string *reimpl, std::vector<Mode> *modes)
{
    std::string byName, byAll;
    int left = 0, kept = 0;
    for (int i = 0; i < count; ++i) {
        if ((*modes)[i] == Mode::kOriginal) {
            continue;
        }
        bool listed = false;
        for (int k = 0; k < g_largerListCount && !listed; ++k) {
            listed = g_largerList[k] == list[i];
        }
        if (listed) {
            ++kept;
            continue;
        }
        (*modes)[i] = Mode::kOriginal;
        bool named = false;
        if (reimpl) { // the name as one item of the variable's lists (mode:name,name;...)
            const std::string &s = *reimpl;
            const std::string n = list[i]->name;
            for (std::size_t at = s.find(n); at != std::string::npos && !named; at = s.find(n, at + 1)) {
                const char before = at ? s[at - 1] : ':', after = at + n.size() < s.size() ? s[at + n.size()] : ';';
                named = (before == ':' || before == ',') && (after == ',' || after == ';' || after == ' ');
            }
        }
        std::string &to = named ? byName : byAll;
        if (to.size() < 600) {
            to += (to.empty() ? "" : ", ") + std::string(list[i]->name);
        }
        ++left;
    }
    core_log("reimpl: the larger layout: %d asked for and on the list for it, %d left the game's own", kept, left);
    if (!byName.empty()) {
        core_log("reimpl: LARGER LAYOUT, NOT ON THE LIST, asked for by name (the game's own runs): %s", byName.c_str());
    }
    if (!byAll.empty()) {
        core_log("reimpl: the larger layout, not on the list (\"all\" leaves them the game's own): %s", byAll.c_str());
    }
}

// Installs what the environment asks for; on any refusal nothing stays installed.
bool Install(const Replaced *const *list, int count, const std::string *reimpl, const std::wstring *countPath)
{
    std::string why;
    std::vector<Mode> modes(count, Mode::kOriginal);
    std::vector<CountLine> lines;
    if (!g_envWhy.empty()) {
        why = g_envWhy;
    }
    else if (reimpl && !ParseModes(*reimpl, list, count, &modes, &g_audit, &g_observe, &g_onceNotCompared, &why)) {
        why = "IMPRESSIONS_REIMPL: " + why;
    }
    else if ((reimpl || countPath) && !CheckList(list, count, &why)) {
        why = "the registrations: " + why;
    }
    else if (countPath) {
        std::string text;
        if (!ReadFileText(countPath->c_str(), &text)) {
            why = "IMPRESSIONS_REIMPL_COUNT: the list cannot be read";
        }
        else if (!ParseCountList(text, list, count, &lines, &why)) {
            why = "IMPRESSIONS_REIMPL_COUNT: " + why;
        }
        else {
            g_countSha = core::diag::trace::FileSha256(countPath->c_str());
        }
    }
    if (why.empty() && core::site::g_largerLayout) {
        LargerOnly(list, count, reimpl, &modes);
    }
    if (why.empty() && g_audit > 0) {
        if (g_dataSize == 0 || !CommittedGame(DataGameLow(), g_dataSize)) {
            why = "audit: the game's .data is not known";
        }
        else {
            FindTails(); // the grown tables' room: audited after .data (nothing in it without the larger layout)
            const std::size_t copy = g_dataSize + g_tailBytes;
            g_audit1 = static_cast<BYTE *>(VirtualAlloc(nullptr, copy, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
            g_audit2 = static_cast<BYTE *>(VirtualAlloc(nullptr, copy, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
            if (!g_audit1 || !g_audit2) {
                why = "audit: no memory for two copies of .data";
            }
        }
    }
    for (int i = 0; why.empty() && i < count; ++i) {
        if (modes[i] == Mode::kOriginal) {
            continue;
        }
        auto e = std::make_unique<Entry>();
        e->r = list[i];
        e->address = list[i]->address;
        e->mode = modes[i];
        e->featureName = std::string("replaced function ") + list[i]->name + " (core/reimpl)";
        e->feature.name = e->featureName.c_str();
        e->c.branches.assign(list[i]->branches.count, 0);
        if (core::site::g_largerLayout) {
            int grown = 0;
            if (!PlaceRegions(*list[i], &e->spans, &grown, &why)) {
                break;
            }
            if (grown > 0) {
                core_log("reimpl: %s: %d region(s) grow with their table in the larger layout", list[i]->name, grown);
            }
        }
        for (int k = 0; !core::site::g_largerLayout && k < list[i]->impl.writeCount; ++k) {
            const Region &g = list[i]->impl.writes[k];
            for (DWORD n = 0; n < g.count; ++n) {
                e->spans.push_back({GamePtr(g.address + n * g.stride), g.size, k, n});
            }
        }
        std::size_t bytes = 0;
        for (const Span &s : e->spans) {
            bytes += s.size;
        }
        e->backup.assign(bytes, 0);
        e->ours.assign(bytes, 0);
        e->onceHash = kHashStart;
        e->first.reserve(kFirstRecorded);
        Entry *raw = e.get();
        g_entries.push_back(std::move(e));
        raw->thunk = EntryThunk(raw);
        if (!raw->thunk) {
            why = "no memory for an entry";
        }
        else if (!core_hook_install(raw->r->name, GamePtr(raw->r->address), raw->thunk, &raw->trampoline)) {
            why = std::string("the hook of \"") + raw->r->name + "\" cannot be installed";
            g_entries.pop_back();
        }
    }
    for (const CountLine &l : lines) {
        if (!why.empty()) {
            break;
        }
        auto c = std::make_unique<CountEntry>();
        c->address = l.address;
        c->name = l.name;
        CountEntry *raw = c.get();
        g_counted.push_back(std::move(c));
        raw->thunk = CountThunk(raw);
        char name[64];
        std::snprintf(name, sizeof(name), "count 0x%lx", static_cast<unsigned long>(l.address));
        if (!raw->thunk) {
            why = "no memory for a count-only entry";
        }
        else if (!core_hook_install(name, GamePtr(l.address), raw->thunk, &raw->trampoline)) {
            why = std::string("the count-only hook at ") + name + " cannot be installed";
            g_counted.pop_back();
        }
    }
    // The Effect callees of the once-only functions switched on: one entry per address.
    for (std::size_t i = 0; why.empty() && i < g_entries.size(); ++i) {
        Entry &e = *g_entries[i];
        for (int k = 0; why.empty() && k < e.r->calls.count; ++k) {
            const Callee &c = e.r->calls.list[k];
            if (c.kind != CalleeKind::kEffect) {
                continue;
            }
            EffectSite *site = nullptr;
            for (auto &s : g_effectSites) {
                if (s->address == c.site->address) {
                    site = s.get();
                }
            }
            if (!site) {
                auto s = std::make_unique<EffectSite>();
                s->address = c.site->address;
                s->name = c.site->name;
                s->convention = c.convention;
                std::memcpy(s->record, c.record, sizeof(s->record));
                site = s.get();
                g_effectSites.push_back(std::move(s));
                site->thunk = EffectThunk(site);
                const std::string hookName = "effect " + site->name;
                if (!site->thunk) {
                    why = "no memory for an Effect callee's entry";
                }
                else if (!core_hook_install(hookName.c_str(), GamePtr(site->address), site->thunk, &site->trampoline)) {
                    site->trampoline = nullptr;
                    why = "the entry of the Effect callee " + site->name + " cannot be hooked";
                }
            }
            e.effects.push_back(EffectUse{site, k, 0, kHashStart});
        }
    }
    bool anyCompare = false;
    for (int i = 0; i < count; ++i) {
        anyCompare |= modes[i] == Mode::kCompare;
    }
    if (why.empty() && (anyCompare || g_observe)) {
        why = InstallTripwire();
    }
    if (!why.empty()) {
        RemoveAll();
        FreeAudit();
        core_log("reimpl: REFUSED, nothing installed: %s", why.c_str());
        SetInvalid("refused: " + why);
        core::diag::trace::Stop("reimpl: the replaced functions asked for were refused");
        return false;
    }
    // The switches on, for the trace's header and the report.
    std::vector<std::string> on;
    if (g_observe) {
        on.push_back("imports=observe");
    }
    for (auto &e : g_entries) {
        for (int k = 0; k < e->r->calls.count; ++k) {
            const Callee &c = e->r->calls.list[k];
            if (c.kind != CalleeKind::kOurs) {
                continue;
            }
            bool inOn = false;
            for (auto &x : g_entries) {
                inOn |= x->r == c.replaced;
            }
            if (!inOn) {
                e->innerOff.push_back(c.replaced->name);
                core_log("reimpl: %s calls %s, which is not switched on: both sides run its original (\"all ours\" "
                         "is not compared through this call)", e->r->name, c.replaced->name);
            }
        }
        on.push_back(std::string(e->r->name) + "=" + ModeName(e->mode));
        core_log("reimpl: %s at 0x%lx: %s (%s, %d argument(s), eax compared 0x%08lx, %d branch mark(s), %d span(s) "
                 "of memory)", e->r->name, static_cast<unsigned long>(e->r->address), ModeName(e->mode),
                 KindName(e->r->impl.kind), e->r->convention.args,
                 static_cast<unsigned long>(e->r->compare.mask), e->r->branches.count,
                 static_cast<int>(e->spans.size()));
    }
    std::sort(on.begin(), on.end());
    g_switches.clear();
    for (const std::string &s : on) {
        g_switches += (g_switches.empty() ? "" : ",") + s;
    }
    for (auto &c : g_counted) {
        core_log("reimpl: count-only at 0x%lx %s", static_cast<unsigned long>(c->address), c->name.c_str());
    }
    for (auto &s : g_effectSites) {
        core_log("reimpl: Effect callee %s at 0x%lx: its calls recorded while a once-only function that names it runs",
                 s->name.c_str(), static_cast<unsigned long>(s->address));
    }
    if (!g_onceNotCompared.empty()) {
        std::string names;
        for (const std::string &n : g_onceNotCompared) {
            names += (names.empty() ? "" : ", ") + n;
        }
        core_log("reimpl: once-only, NOT COMPARED (compare:all leaves them the original; ours: or record: names "
                 "them): %s", names.c_str());
    }
    core::diag::trace::SetReimplFields(g_switches, g_countSha, g_audit);
    core::diag::trace::SetDoneHook(&TraceDone);
    core_log("reimpl: %d function(s) replaced (%s), %d count-only address(es), audit %ld", static_cast<int>(g_entries.size()),
             g_switches.empty() ? "none" : g_switches.c_str(), static_cast<int>(g_counted.size()), g_audit);
    return !g_entries.empty() || !g_counted.empty() || g_tripInstalled;
}

// --- the report

std::string Json(const std::string &s)
{
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
            o += static_cast<char>(c);
        }
        else if (c < 0x20) {
            char b[8];
            std::snprintf(b, sizeof(b), "\\u%04x", c);
            o += b;
        }
        else {
            o += static_cast<char>(c);
        }
    }
    return o + "\"";
}

std::string Num(long long v)
{
    return std::to_string(v);
}

std::string Hex(const BYTE *b, int n)
{
    std::string s;
    char x[4];
    for (int i = 0; i < n; ++i) {
        std::snprintf(x, sizeof(x), "%02x", b[i]);
        s += x;
    }
    return s;
}

// The bits of edx compared, only for a registration that compares any (the others' report is unchanged).
std::string EdxMaskJson(const Replaced &r)
{
    return r.compare.edxMask ? ",\"edx_mask\":" + Num(r.compare.edxMask) : std::string();
}

std::string RegsJson(const CoreReimplRegs &r)
{
    return "[" + Num(r.eax) + "," + Num(r.edx) + "," + Num(r.ecx) + "," + Num(r.flags) + "]";
}

std::string Hash16(std::uint64_t h)
{
    char x[24];
    std::snprintf(x, sizeof(x), "%016llx", static_cast<unsigned long long>(h));
    return x;
}

// A once-only function's record (null for any other registration). The checkpoints: [the span's first tick, the
// calls recorded up to its end, the hash then, the effect calls up to then]; the last one is the span still open.
std::string OnceJson(const Entry &e)
{
    if (e.r->impl.kind != Kind::kOnce) {
        return "null";
    }
    std::string b = "{\"recorded\":" + Num(e.onceRecorded) + ",\"hash\":" + Json(Hash16(e.onceHash)) +
                    ",\"effect_calls\":" + Num(e.onceEffectCalls) + ",\"inside_comparison\":" +
                    Num(e.onceInsideComparison) + ",\"own_ways\":[";
    const auto way = [](const ArgRecord &a) {
        return a.kind == Rec::kValue ? std::string("value")
               : a.kind == Rec::kIgnore ? std::string("ignore") : "bytes " + std::to_string(a.bytes);
    };
    for (int k = 0; k < e.r->convention.args; ++k) {
        b += (k ? "," : "") + Json(e.r->impl.recordCount < 0 ? "value" : way(e.r->impl.record[k]));
    }
    b += "],\"effects\":[";
    for (std::size_t k = 0; k < e.effects.size(); ++k) {
        const EffectUse &u = e.effects[k];
        b += (k ? "," : "") + std::string("{\"name\":") + Json(u.site->name) + ",\"address\":" +
             Num(u.site->address) + ",\"calls\":" + Num(u.calls) + ",\"hash\":" + Json(Hash16(u.hash)) + ",\"ways\":[";
        for (int a = 0; a < u.site->convention.args; ++a) {
            b += (a ? "," : "") + Json(way(u.site->record[a]));
        }
        b += "]}";
    }
    b += "],\"checkpoint_ticks\":" + Num(kCheckpointTicks) + ",\"checkpoints_dropped\":" + Num(e.checkpointsDropped) +
         ",\"checkpoints\":[";
    std::vector<Checkpoint> points = e.checkpoints;
    if (e.onceRecorded > 0) {
        points.push_back({e.onceSpan * kCheckpointTicks, e.onceRecorded, e.onceEffectCalls, e.onceHash});
    }
    for (std::size_t k = 0; k < points.size(); ++k) {
        b += (k ? "," : "") + std::string("[") + Num(points[k].tick) + "," + Num(points[k].calls) + "," +
             Json(Hash16(points[k].hash)) + "," + Num(points[k].effectCalls) + "]";
    }
    b += "],\"first\":[";
    const auto list = [](const std::vector<std::string> &v) {
        std::string s = "[";
        for (std::size_t i = 0; i < v.size(); ++i) {
            s += (i ? "," : "") + Json(v[i]);
        }
        return s + "]";
    };
    for (std::size_t k = 0; k < e.first.size(); ++k) {
        const FirstCall &c = e.first[k];
        b += (k ? "," : "") + std::string("{\"tick\":") + Num(c.tick) + ",\"args\":" + list(c.args) + ",\"eax\":" +
             (c.returned ? Num(c.eax) : std::string("null")) +
             (e.r->compare.edxMask ? ",\"edx\":" + (c.returned ? Num(c.edx) : std::string("null")) : std::string()) +
             ",\"effects\":[";
        for (std::size_t i = 0; i < c.effects.size(); ++i) {
            b += (i ? "," : "") + std::string("[") + Num(c.effects[i].use) + "," + list(c.effects[i].args) + "]";
        }
        b += "]";
        if (c.effectsDropped) {
            b += ",\"effects_dropped\":" + Num(c.effectsDropped);
        }
        b += "}";
    }
    return b + "]}";
}

bool AnyCompare()
{
    for (auto &e : g_entries) {
        if (e->mode == Mode::kCompare) {
            return true;
        }
    }
    return false;
}

std::string VerdictNow()
{
    // A run that asked for compare mode has a verdict even when it was refused (then nothing is installed).
    const bool asked = g_envReimplSet && g_envReimpl.find("compare") != std::string::npos;
    if (!AnyCompare() && !asked) {
        return std::string();
    }
    if (!g_invalid.empty()) {
        return "SHADOW: INVALID (" + g_invalid + ")";
    }
    long compared = 0, diffs = 0, outside = 0;
    for (auto &e : g_entries) {
        if (e->mode == Mode::kCompare) {
            compared += e->c.compared;
            diffs += e->c.differences;
            outside += e->c.outsideOurs + e->c.outsideOriginal;
        }
    }
    if (diffs > 0) {
        return "SHADOW: DIFFERENT (" + Num(diffs) + " differences in " + Num(compared) + " compared calls)";
    }
    if (compared == 0) {
        return "SHADOW: INVALID (nothing compared)";
    }
    if (outside > 0) {
        return "SHADOW: INVALID (range: " + Num(outside) + " byte(s) written outside the declared memory before the "
               "known differences are applied)";
    }
    return "SHADOW: SAME (" + Num(compared) + " compared calls, 0 differences)";
}

std::string BuildReport(bool final)
{
    Lock l;
    LARGE_INTEGER freq{};
    QueryPerformanceFrequency(&freq);
    std::string h = "{\"format\":1,\"game\":" + Json(g_game);
    h += ",\"exe_sha256\":" + Json(g_exeSha) + ",\"dll_sha256\":" + Json(g_dllSha);
    h += ",\"save\":" + Json(g_savePath) + ",\"save_sha256\":" + Json(g_saveSha);
    h += ",\"settings_sha256\":" + Json(g_settingsSha);
    h += ",\"reimpl_env\":" + (g_envReimplSet ? Json(g_envReimpl) : std::string("null"));
    h += ",\"count_env\":" + (g_envCountSet ? Json(g_envCount) : std::string("null"));
    h += ",\"reimpl\":" + Json(g_switches) + ",\"reimpl_count\":" + Json(g_countSha);
    h += ",\"reimpl_audit\":" + Num(g_audit);
    h += std::string(",\"tripwire\":") + (g_tripInstalled ? "true" : "false") + ",\"observe\":" +
         (g_observe ? "true" : "false") + ",\"import_slots\":" + Num(g_slots.empty() ? 0 : g_slots.size() - 1);
    h += ",\"state\":" + Json(g_invalid.empty() ? "ok" : "INVALID") + ",\"why\":" + Json(g_invalid);
    h += std::string(",\"final\":") + (final ? "true" : "false") + ",\"verdict\":" + Json(VerdictNow());
    h += ",\"once_not_compared\":[";
    for (std::size_t i = 0; i < g_onceNotCompared.size(); ++i) {
        h += (i ? "," : "") + Json(g_onceNotCompared[i]);
    }
    h += "],\"entries\":[";
    for (std::size_t i = 0; i < g_entries.size(); ++i) {
        const Entry &e = *g_entries[i];
        h += (i ? "," : "") + std::string("{\"switch\":") + Json(e.r->name) + ",\"mode\":" + Json(ModeName(e.mode)) +
             ",\"mask\":" + Num(e.r->compare.mask) + EdxMaskJson(*e.r) + "}";
    }
    h += "]}\n";
    std::string b = "{\"trace_ended\":" + std::string(g_traceEnded ? "true" : "false") + ",\"functions\":[";
    for (std::size_t i = 0; i < g_entries.size(); ++i) {
        const Entry &e = *g_entries[i];
        const Counts &c = e.c;
        b += i ? "," : "";
        b += "{\"switch\":" + Json(e.r->name) + ",\"address\":" + Num(e.r->address) + ",\"mode\":" +
             Json(ModeName(e.mode)) + ",\"kind\":" + Json(KindName(e.r->impl.kind)) +
             ",\"mask\":" + Num(e.r->compare.mask) + EdxMaskJson(*e.r) + ",\"args\":" + Num(e.r->convention.args);
        b += ",\"calls\":[" + Num(c.calls[0]) + "," + Num(c.calls[1]) + "],\"calls_at_trace_end\":" +
             (e.atEndSet ? "[" + Num(e.atEnd[0]) + "," + Num(e.atEnd[1]) + "]" : std::string("null"));
        b += ",\"compared\":" + Num(c.compared) + ",\"nested\":" + Num(c.nested) + ",\"other_thread\":" +
             Num(c.otherThread) + ",\"differences\":" + Num(c.differences) + ",\"edx_differences\":" +
             Num(c.edxDifferences) + ",\"ecx_differences\":" + Num(c.ecxDifferences) + ",\"flags_differences\":" +
             Num(c.flagsDifferences) + ",\"audits\":" + Num(c.audits) + ",\"outside_ours\":" + Num(c.outsideOurs) +
             ",\"outside_original\":" + Num(c.outsideOriginal) + ",\"exceptions\":" + Num(c.exceptions) +
             ",\"convention_errors\":" + Num(c.conventionErrors) + ",\"seconds\":" +
             std::to_string(freq.QuadPart ? static_cast<double>(e.qpc) / freq.QuadPart : 0.0);
        b += ",\"callees\":[";
        for (int k = 0; k < e.r->calls.count; ++k) {
            const Callee &cl = e.r->calls.list[k];
            const bool site = cl.kind != CalleeKind::kOurs;
            b += (k ? "," : "") + std::string("{\"kind\":") +
                 Json(cl.kind == CalleeKind::kTwice ? "twice" : site ? "effect" : "ours") + ",\"name\":" +
                 Json(site ? cl.site->name : cl.replaced->name) + ",\"address\":" +
                 Num(site ? cl.site->address : cl.replaced->address) + "}";
        }
        b += "],\"inner_off\":[";
        for (std::size_t k = 0; k < e.innerOff.size(); ++k) {
            b += (k ? "," : "") + Json(e.innerOff[k]);
        }
        b += "],\"outside_calls\":" + Num(e.trip.outsideCalls) + ",\"outside_first\":" + Json(e.trip.first) +
             ",\"import_count_differences\":" + Num(e.trip.countDifferences);
        b += ",\"branches\":[";
        for (std::size_t k = 0; k < c.branches.size(); ++k) {
            b += (k ? "," : "") + Num(c.branches[k]);
        }
        b += "],\"branch_out_of_range\":" + Num(c.branchOutOfRange) + ",\"arg_min\":";
        if (c.argSeen) {
            std::string mn = "[", mx = "[";
            for (int k = 0; k < e.r->convention.args; ++k) {
                mn += (k ? "," : "") + Num(c.argMin[k]);
                mx += (k ? "," : "") + Num(c.argMax[k]);
            }
            b += mn + "],\"arg_max\":" + mx + "]";
        }
        else {
            b += "null,\"arg_max\":null";
        }
        if (e.r->convention.conv == Conv::kThiscall) { // (only these have the field: the others' report is unchanged)
            b += ",\"this_range\":" + (c.thisSeen ? "[" + Num(static_cast<long long>(c.thisMin)) + "," +
                                                        Num(static_cast<long long>(c.thisMax)) + "]"
                                                  : std::string("null"));
        }
        b += ",\"diffs\":[";
        for (std::size_t k = 0; k < e.diffs.size(); ++k) {
            const Diff &d = e.diffs[k];
            b += (k ? "," : "") + std::string("{\"call\":") + Num(d.call) + ",\"tick\":" + Num(d.tick) +
                 ",\"in_tick\":" + (d.inTick ? "true" : "false") + ",\"from\":" + Num(d.from) + ",\"args\":[";
            for (int a = 0; a < d.nargs; ++a) {
                b += (a ? "," : "") + Num(static_cast<std::int32_t>(d.args[a]));
            }
            b += "],\"ours\":" + RegsJson(d.ours) + ",\"orig\":" + RegsJson(d.original) + ",\"eax_differs\":" +
                 (d.eaxDiffers ? "true" : "false") +
                 (e.r->compare.edxMask ? std::string(",\"edx_differs\":") + (d.edxDiffers ? "true" : "false")
                                       : std::string()) +
                 ",\"bytes\":" + Num(d.bytes) + ",\"segments\":[";
            for (std::size_t s = 0; s < d.segments.size(); ++s) {
                const Segment &g = d.segments[s];
                b += (s ? "," : "") + std::string("{\"address\":") + Num(g.address) + ",\"region\":" + Num(g.region) +
                     ",\"record\":" + Num(g.record) + ",\"offset\":" + Num(g.offset) + ",\"bytes\":" + Num(g.bytes) +
                     ",\"ours\":" + Json(Hex(g.ours, g.shown)) + ",\"orig\":" + Json(Hex(g.original, g.shown)) +
                     "}";
            }
            b += "],\"import\":" + Json(d.import) + ",\"import_calls\":[" + Num(d.importOurs) + "," +
                 Num(d.importOriginal) + "]}";
        }
        b += "],\"outside\":[";
        for (std::size_t k = 0; k < e.outside.size(); ++k) {
            const Outside &o = e.outside[k];
            b += (k ? "," : "") + std::string("{\"side\":") + Json(o.ours ? "ours" : "orig") + ",\"call\":" +
                 Num(o.call) + ",\"address\":" + Num(o.address) + ",\"bytes\":" + Num(o.bytes) +
                 (o.table ? ",\"table\":" + Num(o.table) + ",\"offset\":" + Num(o.offset) : std::string()) + "}";
        }
        b += "],\"once\":" + OnceJson(e) + "}";
    }
    b += "],\"counted\":[";
    for (std::size_t i = 0; i < g_counted.size(); ++i) {
        const CountEntry &c = *g_counted[i];
        b += (i ? "," : "") + std::string("{\"address\":") + Num(c.address) + ",\"name\":" + Json(c.name) +
             ",\"calls\":[" + Num(c.counts[0]) + "," + Num(c.counts[1]) + "],\"calls_at_trace_end\":" +
             (c.atEndSet ? "[" + Num(c.atEnd[0]) + "," + Num(c.atEnd[1]) + "]" : std::string("null")) + "}";
    }
    b += "],\"observed\":[";
    if (g_observe && g_tripCounts) {
        bool firstOne = true;
        const std::size_t n = g_slots.size();
        for (std::size_t i = 0; i < n; ++i) {
            const long v = g_tripCounts[3 * n + i];
            b += (firstOne ? "" : ",") + std::string("{\"import\":") + Json(g_slots[i].name) + ",\"in_tick\":" +
                 Num(v) + ",\"harmless\":" + (g_slots[i].harmless ? "true" : "false") + "}";
            firstOne = false;
        }
    }
    b += "],\"scans\":[";
    std::vector<const Scan *> scans;
    for (auto &s : g_scansDone) {
        scans.push_back(s.get());
    }
    if (g_scan) {
        scans.push_back(g_scan.get());
    }
    for (std::size_t i = 0; i < scans.size(); ++i) {
        const Scan &s = *scans[i];
        char hash[24];
        std::snprintf(hash, sizeof(hash), "%016llx", static_cast<unsigned long long>(s.hash));
        b += (i ? "," : "") + std::string("{\"switch\":") + Json(s.name) + ",\"spec\":" + Json(s.spec) +
             ",\"state\":" + Json(s.state) + ",\"why\":" + Json(s.why) + ",\"combinations\":" + Num(s.total) +
             ",\"done\":" + Num(s.done) + ",\"differences\":" + Num(s.diffs) + ",\"original_hash\":" + Json(hash) +
             ",\"ms\":" + std::to_string(s.ms) + ",\"first\":[";
        for (std::size_t k = 0; k < s.first.size(); ++k) {
            b += (k ? "," : "") + std::string("{");
            if (s.thiscall) { // (only a __thiscall scan has it: the others' report is unchanged)
                b += "\"this\":" + Num(static_cast<long long>(s.first[k].self)) + ",";
            }
            b += "\"args\":[";
            for (std::size_t a = 0; a < s.values.size(); ++a) {
                b += (a ? "," : "") + Num(s.first[k].args[a]);
            }
            b += "],\"ours\":" + Num(s.first[k].ours) + ",\"orig\":" + Num(s.first[k].original) +
                 (s.edx ? ",\"ours_edx\":" + Num(s.first[k].oursEdx) + ",\"orig_edx\":" +
                                                Num(s.first[k].originalEdx)
                                          : std::string()) +
                 "}";
        }
        b += "]}";
    }
    b += "]}\n";
    return h + b;
}

bool WriteReport(bool final)
{
    if (g_report.empty()) {
        return true;
    }
    const std::string text = BuildReport(final);
    const std::wstring tmp = g_report + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    bool ok = h != INVALID_HANDLE_VALUE;
    if (ok) {
        DWORD put = 0;
        ok = WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &put, nullptr) && put == text.size();
        CloseHandle(h);
    }
    ok = ok && MoveFileExW(tmp.c_str(), g_report.c_str(), MOVEFILE_REPLACE_EXISTING);
    if (!ok) {
        core_log("reimpl: the report %ls cannot be written (error %lu); no more reports, the run is invalid",
                 g_report.c_str(), GetLastError());
        g_report.clear();
        SetInvalid("the report could not be written");
    }
    return ok;
}

DWORD WINAPI Writer(void *)
{
    for (int round = 1; WaitForSingleObject(g_writerStop, 60000) == WAIT_TIMEOUT; ++round) {
        WriteReport(false);
        if (round % 5 == 0) {
            std::string line;
            for (auto &e : g_entries) {
                line += " " + std::string(e->r->name) + " " + Num(e->c.calls[0] + e->c.calls[1]) + "/" +
                        Num(e->c.compared) + "/" + Num(e->c.differences);
            }
            for (auto &c : g_counted) {
                line += " 0x" + [&] {
                    char x[12];
                    std::snprintf(x, sizeof(x), "%lx", static_cast<unsigned long>(c->address));
                    return std::string(x);
                }() + " " + Num(c->counts[0] + c->counts[1]);
            }
            core_log("reimpl: calls/compared/differences:%s", line.c_str());
        }
    }
    return 0;
}

void Identify()
{
    g_exeSha = core::diag::trace::ModuleSha256(nullptr);
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&Identify), &self);
    g_dllSha = core::diag::trace::ModuleSha256(self);
    core::diag::trace::SaveOnCommandLine(&g_savePath, &g_saveSha);
    g_settingsSha = core::diag::trace::FileSha256(g_settings.c_str());
}

// --- the scan

bool ParseSpec(const std::string &s, std::vector<std::int32_t> *out)
{
    out->clear();
    for (const std::string &item : Split(s, ',')) {
        const std::size_t dots = item.find("..");
        char *end = nullptr;
        if (dots == std::string::npos) {
            const long long v = std::strtoll(item.c_str(), &end, 0);
            if (item.empty() || *end || v < INT32_MIN || v > INT32_MAX) {
                return false;
            }
            out->push_back(static_cast<std::int32_t>(v));
            continue;
        }
        const std::string a = item.substr(0, dots), b = item.substr(dots + 2);
        const long long lo = std::strtoll(a.c_str(), &end, 0);
        if (a.empty() || *end) {
            return false;
        }
        const long long hi = std::strtoll(b.c_str(), &end, 0);
        if (b.empty() || *end || lo > hi || lo < INT32_MIN || hi > INT32_MAX || hi - lo > 100000) {
            return false;
        }
        for (long long v = lo; v <= hi; ++v) {
            out->push_back(static_cast<std::int32_t>(v));
        }
    }
    return !out->empty() && out->size() <= 200000;
}

// The values of this for a __thiscall scan, comma-separated items: a fixed address, or objects of an array written
// <base>+<stride>*<a>..<b> (base + stride * i for i from a to b). A pointer is not an integer: a plain range a..b
// (every byte address) is refused, and so is 0 (a function that does not read this is scanned with "none").
bool ParseThis(const std::string &s, std::vector<std::uint32_t> *out)
{
    out->clear();
    auto number = [](const std::string &t, unsigned long long *v) {
        char *end = nullptr;
        if (t.empty() || t[0] == '-' || t[0] == '+') {
            return false;
        }
        *v = std::strtoull(t.c_str(), &end, 0);
        return !*end && *v <= 0xffffffffull;
    };
    for (const std::string &item : Split(s, ',')) {
        const std::size_t plus = item.find('+'), star = item.find('*');
        if (plus == std::string::npos && star == std::string::npos) {
            unsigned long long v = 0;
            if (!number(item, &v) || v == 0) { // (a..b is not a number: refused)
                return false;
            }
            out->push_back(static_cast<std::uint32_t>(v));
            continue;
        }
        if (plus == std::string::npos || star == std::string::npos || star < plus) {
            return false;
        }
        const std::string range = item.substr(star + 1);
        const std::size_t dots = range.find("..");
        unsigned long long base = 0, stride = 0, lo = 0, hi = 0;
        if (dots == std::string::npos || !number(item.substr(0, plus), &base) ||
            !number(item.substr(plus + 1, star - plus - 1), &stride) || !number(range.substr(0, dots), &lo) ||
            !number(range.substr(dots + 2), &hi) || base == 0 || stride == 0 || lo > hi || hi - lo > 100000 ||
            base + stride * hi > 0xffffffffull) {
            return false;
        }
        for (unsigned long long i = lo; i <= hi; ++i) {
            out->push_back(static_cast<std::uint32_t>(base + stride * i));
        }
    }
    return !out->empty() && out->size() <= 200000;
}

struct ScanCtx {
    Scan *s;
    LARGE_INTEGER until;
};

void ScanBody(void *p)
{
    ScanCtx &c = *static_cast<ScanCtx *>(p);
    Scan &s = *c.s;
    Entry &e = *s.e;
    const int n = static_cast<int>(s.values.size());
    Frame f{};
    BranchCounters *prevBranches = t_branches;
    t_branches = nullptr; // a scan's calls are not the game's: no branch counts
    LARGE_INTEGER now;
    int sinceClock = 0;
    while (s.done < s.total) {
        for (int a = 0; a < n; ++a) {
            f.args[a] = static_cast<std::uint32_t>(s.values[a][s.at[a]]);
        }
        f.ecx = s.thiscall ? s.selves[s.selfAt] : 0;
        // eax and edx come in different on every call (the same in both sides), so that leaving one as it came is
        // told apart from returning a constant.
        f.eax = 0x9e3779b9u * static_cast<std::uint32_t>(s.done + 1);
        f.edx = 0x85ebca6bu * static_cast<std::uint32_t>(s.done + 1);
        CoreReimplRegs ro{}, rg{};
        const EntryRegs entry{f.eax, f.ecx, f.edx};
        t_entry = &entry; // (put back by ScanStep, also after a fault)
        CallWith(e.r->impl.fn, &f, n, &ro);
        t_entry = nullptr;
        CallWith(e.trampoline, &f, n, &rg);
        for (int k = 0; k < 4; ++k) {
            s.hash = (s.hash ^ ((rg.eax >> (8 * k)) & 0xff)) * 1099511628211ull;
        }
        for (int k = 0; e.r->compare.edxMask && k < 4; ++k) {
            s.hash = (s.hash ^ (((rg.edx & e.r->compare.edxMask) >> (8 * k)) & 0xff)) * 1099511628211ull;
        }
        if (((ro.eax ^ rg.eax) & e.r->compare.mask) || ((ro.edx ^ rg.edx) & e.r->compare.edxMask)) {
            if (s.diffs < kMaxDiffs) {
                ScanDiff d{};
                for (int a = 0; a < n; ++a) {
                    d.args[a] = static_cast<std::int32_t>(f.args[a]);
                }
                d.ours = ro.eax, d.original = rg.eax;
                d.oursEdx = ro.edx, d.originalEdx = rg.edx;
                d.self = f.ecx;
                s.first.push_back(d);
            }
            ++s.diffs;
        }
        ++s.done;
        int a = n - 1;
        for (; a >= 0; --a) { // the last argument moves fastest
            if (++s.at[a] < s.values[a].size()) {
                break;
            }
            s.at[a] = 0;
        }
        if (a < 0 && s.thiscall) { // every argument went round: the next this
            ++s.selfAt;
            if (s.selfAt == s.selves.size()) {
                s.selfAt = 0;
            }
        }
        if (++sinceClock == 4096) {
            sinceClock = 0;
            QueryPerformanceCounter(&now);
            if (now.QuadPart >= c.until.QuadPart) {
                break;
            }
        }
    }
    t_branches = prevBranches;
}

void FinishScan(const char *state, const std::string &why)
{
    g_scan->state = state;
    g_scan->why = why;
    char hash[24];
    std::snprintf(hash, sizeof(hash), "%016llx", static_cast<unsigned long long>(g_scan->hash));
    core_log("reimpl: scan %s (%s): %s%s%s, %llu of %llu combinations, %llu difference(s), original results %s, %.0f ms",
             g_scan->name.c_str(), g_scan->spec.c_str(), state, why.empty() ? "" : ": ", why.c_str(), g_scan->done,
             g_scan->total, g_scan->diffs, hash, g_scan->ms);
    if (std::strcmp(state, "invalid") == 0) {
        SetInvalid("the scan of " + g_scan->name + ": " + why);
    }
    Lock l;
    g_scansDone.push_back(std::move(g_scan));
}

} // namespace

bool PlacedRegions(const Replaced &r, std::vector<Region> *out, std::string *why)
{
    std::vector<Span> spans;
    int grown = 0;
    out->clear();
    if (!PlaceRegions(r, &spans, &grown, why)) {
        return false;
    }
    const auto game = [](const BYTE *p) { return static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(p)) -
                                                 core::site::g_imageShift; };
    for (std::size_t i = 0; i < spans.size();) {
        std::size_t j = i;
        while (j + 1 < spans.size() && spans[j + 1].region == spans[i].region) {
            ++j;
        }
        const DWORD n = static_cast<DWORD>(j - i + 1);
        const DWORD stride = n > 1 ? game(spans[i + 1].p) - game(spans[i].p) : spans[i].size;
        bool even = stride > 0;
        for (std::size_t k = i; even && k <= j; ++k) {
            even = game(spans[k].p) == game(spans[i].p) + static_cast<DWORD>(k - i) * stride &&
                   spans[k].size == spans[i].size;
        }
        if (even) {
            out->push_back(Region(game(spans[i].p), spans[i].size, stride, n));
        }
        else {
            for (std::size_t k = i; k <= j; ++k) {
                out->push_back(Region(game(spans[k].p), spans[k].size));
            }
        }
        i = j + 1;
    }
    return true;
}

bool StartScan(const std::vector<std::string> &words, std::string *why)
{
    if (g_scan) {
        *why = "another scan is running";
        return false;
    }
    if (words.empty()) {
        *why = "no switch named";
        return false;
    }
    Entry *e = nullptr;
    for (auto &x : g_entries) {
        if (words[0] == x->r->name) {
            e = x.get();
        }
    }
    if (!e) {
        *why = "\"" + words[0] + "\" is not switched on (compare or ours) in this run";
        return false;
    }
    if (e->r->impl.kind != Kind::kPure) {
        *why = "only pure functions are scanned";
        return false;
    }
    const bool thiscall = e->r->convention.conv == Conv::kThiscall;
    if (static_cast<int>(words.size()) - 1 != e->r->convention.args + (thiscall ? 1 : 0)) {
        *why = thiscall ? "one spec for this (first) and one per argument: " +
                              std::to_string(e->r->convention.args + 1) + " expected"
                        : "one spec per argument: " + std::to_string(e->r->convention.args) + " expected";
        return false;
    }
    if (!core::diag::Enabled(e->feature) || !core::diag::Enabled(g_scanFeature)) {
        *why = "the function or the scan is switched off after a fault";
        return false;
    }
    auto s = std::make_unique<Scan>();
    s->name = words[0];
    s->e = e;
    s->edx = e->r->compare.edxMask != 0;
    s->total = 1;
    std::size_t first = 1;
    if (thiscall) {
        s->thiscall = true;
        if (words[1] == "none") {
            s->noThis = VirtualAlloc(nullptr, kNoThisSize, MEM_RESERVE, PAGE_NOACCESS);
            if (!s->noThis) {
                *why = "the memory for \"none\" cannot be reserved";
                return false;
            }
            s->selves.push_back(static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(s->noThis)) +
                                static_cast<std::uint32_t>(kNoThisSize / 2));
        }
        else if (!ParseThis(words[1], &s->selves)) {
            *why = "this spec \"" + words[1] + "\" cannot be read (an address, <base>+<stride>*<a>..<b>, or none)";
            return false;
        }
        s->spec = words[1];
        s->total = s->selves.size();
        first = 2;
    }
    for (std::size_t i = first; i < words.size(); ++i) {
        std::vector<std::int32_t> v;
        if (!ParseSpec(words[i], &v)) {
            *why = "spec \"" + words[i] + "\" cannot be read";
            return false;
        }
        s->spec += (i > 1 ? " " : "") + words[i];
        s->total *= v.size();
        s->values.push_back(std::move(v));
    }
    s->at.assign(s->values.size(), 0);
    core_log("reimpl: scan %s (%s): %llu combinations", s->name.c_str(), s->spec.c_str(), s->total);
    g_scan = std::move(s);
    return true;
}

void ScanStep(unsigned long budgetMs)
{
    if (!g_scan) {
        return;
    }
    LARGE_INTEGER t0, freq;
    QueryPerformanceCounter(&t0);
    QueryPerformanceFrequency(&freq);
    ScanCtx c{g_scan.get(), {}};
    c.until.QuadPart = t0.QuadPart + freq.QuadPart * static_cast<long long>(budgetMs) / 1000;
    const EntryRegs *prevEntry = t_entry;
    const bool ok = Guarded(g_scanFeature, &ScanBody, &c);
    t_entry = prevEntry;
    LARGE_INTEGER t1;
    QueryPerformanceCounter(&t1);
    g_scan->ms += 1000.0 * static_cast<double>(t1.QuadPart - t0.QuadPart) / static_cast<double>(freq.QuadPart);
    if (!ok) {
        FinishScan("invalid", "an exception during the scan (ours or the original)");
    }
    else if (g_scan->done >= g_scan->total) {
        FinishScan("done", "");
    }
}

const char *ScanState()
{
    if (g_scan) {
        return "running";
    }
    if (g_scansDone.empty()) {
        return "off";
    }
    return g_scansDone.back()->state.c_str();
}

namespace {

bool AttachWith(const core::reimpl::Game &game, const char *reimpl, const wchar_t *countPath, const wchar_t *report)
{
    g_game = game.name ? game.name : "";
    g_dataLow = game.dataLow;
    g_dataSize = game.dataSize;
    g_gameTicks = game.gameTicks;
    g_notify = game.notify;
    g_settings = game.settings;
    g_largerList = game.larger;
    g_largerListCount = game.larger ? game.largerCount : 0;
    g_knownHooks = game.hooks;
    g_knownHookCount = game.hooks ? game.hookCount : 0;
    g_mainThread = GetCurrentThreadId();
    g_envReimplSet = reimpl != nullptr;
    g_envReimpl = reimpl ? reimpl : "";
    g_envCountSet = countPath != nullptr;
    g_envCount = countPath ? Utf8(countPath) : "";
    if (!reimpl && !countPath) {
        return false; // nothing asked for: nothing installed, nothing written
    }
    if (!g_lockReady) {
        InitializeCriticalSection(&g_lock);
        g_lockReady = true;
    }
    g_attached = true;
    g_report = report ? report : L"";
    Identify();
    const std::wstring countCopy = countPath ? countPath : L"";
    const bool on = Install(game.list, game.count, reimpl ? &g_envReimpl : nullptr, countPath ? &countCopy : nullptr);
    core::diag::autorun::SetScanHooks({&StartScan, &ScanStep, &ScanState});
    WriteReport(false);
    return on;
}

} // namespace

namespace {

// The three variables as Attach reads them. A variable that is set but cannot be read refuses the whole run (it is
// never taken as not set): the log and the report say which one. An unreadable report path also refuses, and the
// report then goes to the default place, where the refusal can be seen.
bool AttachFromEnvironment(const core::reimpl::Game &game, const std::wstring &defaultReport, bool *asked)
{
    std::wstring reimpl, count, report;
    const EnvRead r = Env(L"IMPRESSIONS_REIMPL", &reimpl);
    const EnvRead c = Env(L"IMPRESSIONS_REIMPL_COUNT", &count);
    *asked = r != EnvRead::kUnset || c != EnvRead::kUnset;
    if (!*asked) {
        return false;
    }
    if (core::site::g_largerLayout && game.largerCount == 0) {
        // The replacements compute addresses from the game's own counts and places (core/hook/limit_table.h): past them
        // they would read and write the wrong table. None is on the game layer's list for the larger layout, so nothing
        // of them is installed and such a run proves nothing.
        core_log("reimpl: nothing installed: the game's tables lie in the larger layout (core/hook/relocate) and no "
                 "replaced function is on the list for it");
        *asked = false;
        return false;
    }
    const EnvRead p = Env(L"IMPRESSIONS_REIMPL_REPORT", &report);
    g_envWhy.clear();
    for (const auto &[state, name] : {std::pair{r, "IMPRESSIONS_REIMPL"}, std::pair{c, "IMPRESSIONS_REIMPL_COUNT"},
                                      std::pair{p, "IMPRESSIONS_REIMPL_REPORT"}}) {
        if (state == EnvRead::kUnreadable && g_envWhy.empty()) {
            g_envWhy = std::string(name) + " is set but cannot be read";
        }
    }
    if (!g_envWhy.empty()) {
        core_log("reimpl: %s: nothing is installed", g_envWhy.c_str());
    }
    if (p != EnvRead::kSet || report.empty()) {
        report = defaultReport;
    }
    const std::string text = Utf8(reimpl.c_str());
    return AttachWith(game, r != EnvRead::kUnset ? text.c_str() : nullptr,
                      c != EnvRead::kUnset ? count.c_str() : nullptr, report.c_str());
}

} // namespace

bool Attach(const core::reimpl::Game &game)
{
    bool asked = false;
    const bool on = AttachFromEnvironment(game, std::wstring(core_files_folder()) + L"reimpl_report.json", &asked);
    if (!asked) {
        return false;
    }
    g_writerStop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_writer = g_writerStop ? CreateThread(nullptr, 0, &Writer, nullptr, 0, nullptr) : nullptr;
    if (!g_writer) {
        core_log("reimpl: no thread for the report every 60 s (only the final one is written)");
    }
    return on;
}

void SetInTick(bool on)
{
    g_inTick = on ? 1 : 0;
    if (g_tripInstalled && t_phase == Phase::kNone && GetCurrentThreadId() == g_mainThread) {
        TripRow(IdleRow());
    }
}

void GameEnded()
{
    if (!g_attached || g_finalWritten) {
        return;
    }
    if (g_writerStop) {
        SetEvent(g_writerStop);
    }
    if (g_writer) {
        WaitForSingleObject(g_writer, 5000);
    }
    g_finalWritten = true;
    WriteReport(true);
    const std::string v = VerdictNow();
    core_log("reimpl: the game ended: final report written%s%s", v.empty() ? "" : "; ", v.c_str());
}

std::string Verdict()
{
    Lock l;
    return VerdictNow();
}

std::string InvalidWhy()
{
    Lock l;
    return g_invalid;
}

BranchProbe::BranchProbe(int n) : counts_(n, 0)
{
    c_ = BranchCounters{counts_.data(), n, &outOfRange_};
    prev_ = t_branches;
    t_branches = &c_;
}

BranchProbe::~BranchProbe()
{
    t_branches = prev_;
}

long BranchProbe::Count(int k) const
{
    return k >= 0 && k < static_cast<int>(counts_.size()) ? counts_[k] : -1;
}

std::vector<int> BranchProbe::Unreached() const
{
    std::vector<int> out;
    for (std::size_t k = 0; k < counts_.size(); ++k) {
        if (counts_[k] == 0) {
            out.push_back(static_cast<int>(k));
        }
    }
    return out;
}

bool CountsFor(const char *name, Counts *out)
{
    for (auto &e : g_entries) {
        if (std::strcmp(e->r->name, name) == 0) {
            *out = e->c;
            return true;
        }
    }
    return false;
}

std::string RegistrationRules(const Replaced *const *list, int count)
{
    std::string why;
    for (int i = 0; i < count; ++i) {
        if (!KindRules(*list[i], &why)) {
            return why;
        }
    }
    EffectSiteRules(list, count, &why);
    return why;
}

bool OnceFor(const char *name, OnceCounts *out)
{
    Lock l;
    for (auto &e : g_entries) {
        if (std::strcmp(e->r->name, name) == 0 && e->r->impl.kind == Kind::kOnce) {
            out->recorded = e->onceRecorded;
            out->hash = e->onceHash;
            out->effectCalls = e->onceEffectCalls;
            out->effectCallsBy.clear();
            out->effectHashBy.clear();
            for (const EffectUse &u : e->effects) {
                out->effectCallsBy.push_back(u.calls);
                out->effectHashBy.push_back(u.hash);
            }
            out->checkpoints = static_cast<int>(e->checkpoints.size());
            out->insideComparison = e->onceInsideComparison;
            return true;
        }
    }
    return false;
}

bool TripwireFor(const char *name, TripwireCounts *out)
{
    for (auto &e : g_entries) {
        if (std::strcmp(e->r->name, name) == 0) {
            *out = e->trip;
            return true;
        }
    }
    return false;
}

long ObservedCalls(const char *import)
{
    if (!g_observe || !g_tripCounts) {
        return -1;
    }
    const std::size_t n = g_slots.size();
    for (std::size_t i = 0; i < n; ++i) {
        if (g_slots[i].name == import) {
            return g_tripCounts[3 * n + i];
        }
    }
    return -1;
}

void ImportTableForTest(void **slots, const char *const *names, int n)
{
    g_testSlots = slots;
    g_testNames = names;
    g_testSlotCount = slots ? n : 0;
}

bool CountOnly(DWORD address, long *outside, long *inside, long *outsideAtTraceEnd, long *insideAtTraceEnd)
{
    for (auto &c : g_counted) {
        if (c->address == address) {
            *outside = c->counts[0], *inside = c->counts[1];
            *outsideAtTraceEnd = c->atEndSet ? c->atEnd[0] : -1;
            *insideAtTraceEnd = c->atEndSet ? c->atEnd[1] : -1;
            return true;
        }
    }
    return false;
}

std::string ReportText(bool final)
{
    return BuildReport(final);
}

bool AttachForTest(const core::reimpl::Game &game, const char *reimpl, const wchar_t *countList, const wchar_t *report)
{
    g_testing = true;
    return AttachWith(game, reimpl, countList, report);
}

bool AttachFromEnvironmentForTest(const core::reimpl::Game &game, const wchar_t *defaultReport)
{
    g_testing = true;
    bool asked = false;
    return AttachFromEnvironment(game, defaultReport ? defaultReport : L"", &asked);
}

bool WriteReportForTest(bool final)
{
    return WriteReport(final);
}

void ResetForTest()
{
    RemoveAll();
    g_scan.reset();
    g_scansDone.clear();
    g_scanFeature.off = false;
    g_invalid.clear();
    g_envWhy.clear();
    g_switches.clear();
    g_countSha.clear();
    g_audit = 0;
    g_observe = false;
    FreeAudit();
    g_codeUsed = 0; // every entry of ours is out of use now (the hooks are removed, the slots put back)
    g_attached = false;
    g_traceEnded = false;
    g_finalWritten = false;
    g_inTick = 0;
    g_report.clear();
    core::diag::trace::SetReimplFields("", "", 0);
    core::diag::trace::SetDoneHook(nullptr);
    core::diag::autorun::SetScanHooks({nullptr, nullptr, nullptr});
}

void SetMainThreadForTest(DWORD id)
{
    g_mainThread = id;
}

void TraceDoneForTest()
{
    TraceDone();
}

} // namespace core::reimpl
