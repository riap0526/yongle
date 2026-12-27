// The offline comparison (offline.h): the image at its own base, the calls in and out, the comparison, the verdict and
// the report.
#include "core/reimpl/offline/offline.h"

#include "core/hook/relocate.h"
#include "core/platform/exe_identity.h"
#include "core/reimpl/offline/code_map.h"
#include "core/reimpl/offline/end_table.h"

#include <MinHook.h>
#include <shellapi.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <new>
#include <unordered_set>

namespace core::reimpl::offline {

namespace {

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using s32 = std::int32_t;

constexpr DWORD kPage = 0x1000;
constexpr DWORD kGranularity = 0x10000;
constexpr int kKeepDiffs = 20;
constexpr long kCheckEvery = 2048; // compared calls between two whole-image checks
constexpr u32 kSentinel = 0x5eed5eedu;
// The game's argument ranges (offline.h): compared calls each bucket needs per unit of the scale, how many buckets an
// argument has, and how many combinations of the game's end values are fed at most (a function whose every combination
// would be more gets the pairwise ones instead; pairwise ones that are still more are INCOMPLETE, not fed).
constexpr long kBucketCalls = 20;
constexpr int kBuckets = 64;
// The values whose ranges are checked: the stack arguments, then this (by the object's number) for a registration
// with ThisObjects.
constexpr int kSlots = kMaxArgs + 1;
constexpr unsigned long long kMaxEndCombos = 1ull << 21;
unsigned long long g_maxEndCombos = kMaxEndCombos; // a self-test row may lower it

// A 32-bit value's bucket, in the order of the values: 0 for -2^31, 31 for -1, 32 for 0, 33 for 1, 63 for
// 2^30 .. 2^31 - 1.
int BucketOf(std::int32_t v)
{
    if (v == 0) {
        return 32;
    }
    if (v > 0) {
        return 33 + (31 - __builtin_clz(static_cast<u32>(v)));
    }
    return 31 - (31 - __builtin_clz(0u - static_cast<u32>(v)));
}
void BucketRange(int b, long long *lo, long long *hi)
{
    if (b == 32) {
        *lo = *hi = 0;
    }
    else if (b > 32) {
        *lo = 1ll << (b - 33);
        *hi = (1ll << (b - 32)) - 1;
    }
    else {
        const int k = 31 - b;
        *lo = std::max(-((1ll << (k + 1)) - 1), -2147483648ll);
        *hi = -(1ll << k);
    }
}

// --- the calls in and out (the layout is the assembly's below)

struct CallBlock {
    DWORD target;                               // 0
    DWORD nargs;                                // 4
    DWORD args[kMaxArgs];                       // 8
    DWORD eaxIn, ecxIn, edxIn, flagsIn;         // 72
    DWORD ebxIn, esiIn, ediIn, ebpIn;           // 88
    DWORD espBefore;                            // 104: esp right before the call (the arguments pushed)
    DWORD eaxOut, ecxOut, edxOut, flagsOut;     // 108
    DWORD ebxOut, esiOut, ediOut, ebpOut;       // 124
    DWORD espOut;                               // 140: esp right after the call returned
    DWORD outcome;                              // 144: Outcome
    DWORD importSlot;                           // 148
    DWORD hostEsp;                              // 152
};
static_assert(offsetof(CallBlock, eaxIn) == 72 && offsetof(CallBlock, ebxIn) == 88 &&
              offsetof(CallBlock, espBefore) == 104 && offsetof(CallBlock, eaxOut) == 108 &&
              offsetof(CallBlock, ebxOut) == 124 && offsetof(CallBlock, espOut) == 140 &&
              offsetof(CallBlock, outcome) == 144 && offsetof(CallBlock, importSlot) == 148 &&
              offsetof(CallBlock, hostEsp) == 152);

enum Outcome : DWORD { kNormal = 0, kFault = 1, kTimeout = 2, kImport = 3 };

} // namespace
} // namespace core::reimpl::offline

extern "C" {
core::reimpl::offline::CallBlock g_offlineCall;
volatile LONG g_offlineInCall = 0;
void OfflineCall();
void OfflineLanding();
void OfflineImportHit();
void OfflineCodeEnd();
}

// OfflineCall: the arguments pushed, the entry registers and flags set, the target called, everything it returns
// with recorded; the stack below is filled with a fixed pattern first (a read of an uninitialised local reads the same
// in both sides). OfflineLanding: where a fault, a stuck call or an import ends the call (the exception handler or the
// watchdog moves the thread there). g_offlineInCall is set only while the host's esp is saved.
__asm__(".text\n"
        ".globl _OfflineCall\n"
        "_OfflineCall:\n"
        " push %ebp\n push %ebx\n push %esi\n push %edi\n"
        " mov %esp, _g_offlineCall+152\n"
        " movl $1, _g_offlineInCall\n"
        " cld\n"
        " lea -0x2000(%esp), %edi\n mov $0x800, %ecx\n mov $0x5a5a5a5a, %eax\n rep stosl\n"
        " mov _g_offlineCall+4, %ecx\n"
        "1: test %ecx, %ecx\n jz 2f\n dec %ecx\n pushl _g_offlineCall+8(,%ecx,4)\n jmp 1b\n"
        "2: mov %esp, _g_offlineCall+104\n"
        " pushl _g_offlineCall+84\n popfl\n"
        " mov _g_offlineCall+88, %ebx\n mov _g_offlineCall+92, %esi\n mov _g_offlineCall+96, %edi\n"
        " mov _g_offlineCall+100, %ebp\n"
        " mov _g_offlineCall+72, %eax\n mov _g_offlineCall+76, %ecx\n mov _g_offlineCall+80, %edx\n"
        " call *_g_offlineCall\n"
        " mov %eax, _g_offlineCall+108\n mov %ecx, _g_offlineCall+112\n mov %edx, _g_offlineCall+116\n"
        " mov %esp, _g_offlineCall+140\n"
        " mov _g_offlineCall+152, %esp\n lea -64(%esp), %esp\n"
        " pushfl\n popl _g_offlineCall+120\n"
        " mov %ebx, _g_offlineCall+124\n mov %esi, _g_offlineCall+128\n mov %edi, _g_offlineCall+132\n"
        " mov %ebp, _g_offlineCall+136\n"
        " movl $0, _g_offlineCall+144\n"
        " mov _g_offlineCall+152, %esp\n"
        " movl $0, _g_offlineInCall\n"
        " cld\n pop %edi\n pop %esi\n pop %ebx\n pop %ebp\n ret\n"
        ".globl _OfflineLanding\n"
        "_OfflineLanding:\n"
        " mov _g_offlineCall+152, %esp\n"
        " movl $0, _g_offlineInCall\n"
        " cld\n pop %edi\n pop %esi\n pop %ebx\n pop %ebp\n ret\n"
        ".globl _OfflineImportHit\n"
        "_OfflineImportHit:\n"
        " mov %eax, _g_offlineCall+148\n"
        " movl $3, _g_offlineCall+144\n"
        " jmp _OfflineLanding\n"
        ".globl _OfflineCodeEnd\n"
        "_OfflineCodeEnd:\n");

namespace core::reimpl::offline {

namespace {

// The fault of the last call (set by the exception handler).
struct FaultInfo {
    DWORD code, access, address, eip;
};
FaultInfo g_fault{};
DWORD g_workerThread = 0;
DWORD g_ownBase = 0, g_ownEnd = 0;

// --- what a call does besides its result: the callees it enters and the imports it reaches, in order

constexpr int kEventArgs = kMaxArgs;
// How many entries one call's record holds (--max-events). A call that makes more is not compared: its run is INVALID,
// never a comparison of the first entries only. The default is large enough for a call that puts several thousand
// loads into storage one at a time (each one enters a few callees); the largest a run may ask for keeps the two
// records under about 170 MB.
constexpr size_t kDefaultMaxEvents = 65536;
constexpr size_t kLargestMaxEvents = size_t{1} << 20;
size_t g_maxEvents = kDefaultMaxEvents;
struct Event {
    u8 kind;  // 0: a callee entered; 1: an import reached
    u8 count; // the arguments recorded
    u16 id;   // the callee's entry patch, or the import slot
    u32 args[kEventArgs];
    u32 result; // an import with a model: what it gave back
    u32 top;    // a callee: the first address above its stack arguments
    u32 held;   // a callee: the bytes in its caller buffers it may read first, as a hash (BufferArg)
    u32 heldThis; // ... and those of the object this points to, when that is one
};
struct EventLog {
    size_t n = 0, dropped = 0;
    size_t cap = 0;     // entries e holds
    Event *e = nullptr; // store's entries
    std::vector<Event> store;
    // Sized before a call runs (the stubs that record never allocate: they run inside the call).
    void Size(size_t want)
    {
        if (cap != want) {
            store.assign(want, Event{});
            e = store.data();
            cap = want;
        }
    }
};
EventLog *g_log = nullptr; // the running side's (null: nothing is recorded)

// An entry of the image's code patched to pass through a stub of ours: a callee whose calls are recorded, and every
// registration (so that, in the pass where everything is ours, the game's address leads to our implementation).
constexpr int kMaxPatches = 1024; // the size of two tables only: a run with more entries than this is invalid
struct Patch {
    DWORD address = 0;
    std::string name;
    int args = -1;         // stack arguments recorded (-1: only that it was entered)
    bool thiscall = false; // ecx is recorded after them
    const void *ours = nullptr; // a registration's implementation
    void *trampoline = nullptr;
    bool record = false; // a callee of the function being compared
    bool effect = false; // an Effect callee: each argument recorded as its way says; what it writes counted apart
    ArgRecord ways[kMaxArgs] = {};
    DWORD bufferSize[kMaxArgs] = {};  // each stack argument that is a caller buffer (BufferArg): its size, or 0
    bool bufferRead[kMaxArgs] = {};   // ... and the callee may read it before it writes it
    int bufferCount[kMaxArgs] = {};   // ... and which argument is its number of entries, from 1 (0: none)
    DWORD bufferEach[kMaxArgs] = {};  // ... of how many bytes
    DWORD thisBuffer = 0;             // this is a caller buffer (always one it may read first): its size, or 0
    int hook = -1;                    // the larger layout's hook in front of the function (LargerHook), by number
    const void *detour = nullptr;     // ... and where it is
    // Where the entry leads when it does not lead to ours: the original past the patch, through the hook when there is
    // one (the hook goes on to the trampoline itself).
    void *Onward() const
    {
        return detour ? const_cast<void *>(detour) : trampoline;
    }
    u8 patched[8] = {};  // the entry's bytes with the patch in
};

// The bytes of the caller buffer that is argument k of an entry with these stack arguments (BufferArg::countArg).
DWORD BufferBytes(const Patch &p, int k, const u32 *args)
{
    const DWORD size = p.bufferSize[k];
    if (size == 0 || p.bufferCount[k] == 0) {
        return size;
    }
    const u32 count = args[p.bufferCount[k] - 1];
    return count == 0 || count > size / p.bufferEach[k] ? size : count * p.bufferEach[k];
}

// Whether size bytes at a lie in the frame of the call c, seen from an entry whose stack arguments end at top: above
// them and below the call's return address, or in the call's own argument slots.
bool InCallFrame(u32 a, u32 size, u32 top, const CallBlock &c)
{
    const u32 back = c.espBefore - 4, slotsEnd = c.espBefore + 4 * c.nargs;
    return (a >= top && a <= back && size <= back - a) || (a >= c.espBefore && a <= slotsEnd && size <= slotsEnd - a);
}

// Effect callees (of once-only registrations). What such a callee writes while it runs need not be in the caller's
// declared memory: it is counted, not judged. So the written pages are taken at each entry of an outermost Effect
// callee and at its return (the write watch read and reset there): the stretches outside are judged as any call is,
// against the pages as the last Effect callee left them. The return is caught by putting an address of ours in place
// of the callee's return address at its entry. Nothing here allocates: it runs inside the call.
constexpr int kFxMaxDepth = 64, kFxMaxRef = 256;
constexpr size_t kFxMaxPages = 8192;

// The dwords of the game's StackAddress list, followed through one side: their value as each stretch ended, and who
// changed them last.
constexpr int kMaxStackAddresses = 16;
struct LeftAddress {
    u32 last = 0;   // the dword as the last stretch ended (at first: as the side started)
    int patch = -1; // the outermost Effect callee during which it was changed last (-1: by the function, or not at all)
    u32 entry = 0;  // the stack pointer that callee was entered with (its return address is there)
};
std::vector<StackAddress> g_stackAddresses; // at most kMaxStackAddresses
u32 g_stackLow = 0;                         // the lowest address of the thread's stack reservation

struct Fx {
    bool on = false;   // the run patches an Effect callee
    int depth = 0;     // Effect callees running now, one inside the other
    long entered = 0;  // outermost Effect callees entered in this side
    bool overflow = false;
    DWORD outside = 0; // the first byte written outside the declared memory in a stretch that is the function's own
    long samePages = 0;
    long effectBytes = 0; // bytes the Effect callees changed outside the declared memory
    int outer = -1;       // the outermost Effect callee running (or the last one that ran): its entry patch
    u32 outerEntry = 0;   // the stack pointer it was entered with
    LeftAddress leftAt[kMaxStackAddresses];
    u32 returns[kFxMaxDepth];
    size_t pageCount = 0;
    u32 pages[kFxMaxPages]; // every page written in this side so far
    int refCount = 0;
    u32 refPage[kFxMaxRef]; // pages an Effect callee wrote, with their content when it returned
    u8 *ref = nullptr;
};
Fx g_fx;
void (*g_fxStretch)(bool effect) = nullptr; // the run's: the stretch that just ended, judged or counted
u8 *g_fxReturnStub = nullptr;
std::vector<Patch> g_patches;
constexpr int kMaxHooks = 8;
long g_hookEntered[kMaxHooks] = {}; // entries of the running side that led through each hook
long g_ledToOurs = 0; // entries that went on into our implementation (the pass where everything is ours)
void *g_patchTarget[kMaxPatches]; // where each stub goes on: the trampoline (the original), or ours
u8 *g_patchCode = nullptr;

// The imports of the image, by slot.
struct Import {
    std::string name;  // "DLL!function" as the image has it
    int bytes = -1;    // its stack arguments in bytes (-1: no source; it can only end the call)
    int model = -1;    // into g_models (-1: it ends the call)
};
struct Model {
    ImportModel::Kind kind;
    std::string name;
    u32 value;
};
std::vector<Import> g_imports;
std::vector<Model> g_models;
volatile u32 g_importReturn = 0;

// The allocation model: blocks handed out one after the other from the same start in each side.
constexpr int kMaxBlocks = 256;
struct Heap {
    DWORD low = 0, end = 0, next = 0;
    int n = 0;
    Buffer blocks[kMaxBlocks];
};
Heap g_heap;

// A trial (--trial): the exe's own function against itself, or against itself with a few bytes of its code changed
// while "ours" runs (--trial-patch), with no implementation of ours at all. It answers whether this program can compare
// a function at all, and whether it sees a change in it; it has no marks and no declared memory, so its last line is
// a TRIAL line of its own and none of the four verdicts.
struct TrialSpec {
    bool on = false;
    DWORD address = 0;
    Convention convention{};
    bool patch = false;
    DWORD patchAt = 0;
    std::vector<u8> oldBytes, newBytes;
    std::vector<std::pair<int, DWORD>> pointers; // (argument, size): scratch memory handed in as that argument
    std::vector<DWORD> cover;                    // more code to measure in a coverage run (callees of the function)
};
TrialSpec g_trial;

DWORD Allocate(u32 size)
{
    const u32 want = (std::max<u32>(size, 1) + 15u) & ~15u;
    if (!g_heap.low || want > g_heap.end - g_heap.next || g_heap.n >= kMaxBlocks || want < size) {
        return 0;
    }
    const DWORD a = g_heap.next;
    g_heap.next += want + 16; // 16 bytes nobody was given between two blocks
    g_heap.blocks[g_heap.n].address = a;
    g_heap.blocks[g_heap.n].size = want;
    ++g_heap.n;
    return a;
}

// The original's code measured (a coverage run): a breakpoint at the start of every straight run, taken out when
// it is first reached.
struct CoverBlock {
    DWORD start = 0, size = 0;
    int row = 0;       // which line of the table
    u8 original = 0;   // the byte the breakpoint replaced
    int state = 0;     // 0 never reached; 1 only in calls that did not return; 2 in a call that returned
    bool armed = false;
};
std::vector<CoverBlock> g_cover; // by address
std::vector<int> g_coverHits;    // reached in the running call
u8 *g_coverShadow = nullptr;     // the committed state's copy of the image (the breakpoint is taken out of both)
DWORD g_coverBase = 0;

bool CoverageHit(DWORD address)
{
    size_t lo = 0, hi = g_cover.size();
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (g_cover[mid].start < address) {
            lo = mid + 1;
        }
        else {
            hi = mid;
        }
    }
    if (lo >= g_cover.size() || g_cover[lo].start != address || !g_cover[lo].armed) {
        return false;
    }
    CoverBlock &b = g_cover[lo];
    b.armed = false;
    *reinterpret_cast<u8 *>(static_cast<std::uintptr_t>(address)) = b.original;
    g_coverShadow[address - g_coverBase] = b.original;
    if (g_coverHits.size() < g_coverHits.capacity()) {
        g_coverHits.push_back(static_cast<int>(lo));
    }
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(static_cast<std::uintptr_t>(address)), 1);
    return true;
}

// A larger run: the pages that lie wholly past the records the game has room for in a grown table, guarded while the
// original runs. The first access of each of them (a read or a write, by the original or a callee it calls) takes
// its guard off (the system does) and is let go on as it would; the first of all is noted. The guards are put on
// before the write watch is reset and taken off after it is read: a change of protection must not fall between the
// two, where it could count as a write.
struct PastPages {
    DWORD lo, hi;
};
std::vector<PastPages> g_pastPages;
volatile LONG g_pastArmed = 0;
DWORD g_pastHit = 0; // the address of the first access in the running call (0: none)

void DisarmPast()
{
    for (const PastPages &p : g_pastPages) {
        DWORD old = 0;
        VirtualProtect(reinterpret_cast<void *>(static_cast<std::uintptr_t>(p.lo)), p.hi - p.lo, PAGE_READWRITE, &old);
    }
    g_pastArmed = 0;
}

// False when a page could not be guarded (the run cannot count what it reaches).
bool ArmPast()
{
    g_pastHit = 0;
    bool ok = true;
    for (const PastPages &p : g_pastPages) {
        DWORD old = 0;
        ok = VirtualProtect(reinterpret_cast<void *>(static_cast<std::uintptr_t>(p.lo)), p.hi - p.lo,
                            PAGE_READWRITE | PAGE_GUARD, &old) &&
             ok;
    }
    g_pastArmed = 1;
    return ok;
}

// Whether an address of code lies in this program itself (the hooks, ours), not in the game's image.
bool InThisProgram(DWORD eip)
{
    HMODULE module = nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              reinterpret_cast<LPCWSTR>(static_cast<std::uintptr_t>(eip)), &module) &&
           module == GetModuleHandleW(nullptr);
}

// Whether the declared memory holds all of a region.
bool Declares(const core::reimpl::Implementation &impl, const Region &all)
{
    for (int i = 0; i < impl.writeCount; ++i) {
        const Region &r = impl.writes[i];
        const DWORD at = all.address - r.address, record = r.stride ? at / r.stride : 0;
        const DWORD in = r.stride ? at % r.stride : at;
        if (all.address >= r.address && record < r.count &&
            (r.stride == r.size ? all.size <= r.size * r.count - at : in <= r.size && all.size <= r.size - in)) {
            return true;
        }
    }
    return false;
}

LONG CALLBACK Handler(EXCEPTION_POINTERS *e)
{
    if (!g_offlineInCall || GetCurrentThreadId() != g_workerThread) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const EXCEPTION_RECORD *r = e->ExceptionRecord;
    if (r->ExceptionCode == STATUS_GUARD_PAGE_VIOLATION && g_pastArmed && r->NumberParameters >= 2) {
        const DWORD at = static_cast<DWORD>(r->ExceptionInformation[1]);
        for (const PastPages &p : g_pastPages) {
            if (at >= p.lo && at < p.hi) {
                if (!g_pastHit) {
                    g_pastHit = at;
                }
                // Taking a guard off counts as a write to the write watch. A read is the first access of its page in
                // this call (any earlier one would have met the guard), so nothing was written there before it.
                if (r->ExceptionInformation[0] == 0) {
                    ResetWriteWatch(reinterpret_cast<void *>(static_cast<std::uintptr_t>(at & ~(kPage - 1))), kPage);
                }
                return EXCEPTION_CONTINUE_EXECUTION; // (the guard of that page is gone: the access is done again)
            }
        }
    }
    if (r->ExceptionCode == EXCEPTION_BREAKPOINT && !g_cover.empty()) {
        const DWORD at = static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(r->ExceptionAddress));
        if (CoverageHit(at)) {
            e->ContextRecord->Eip = at; // the instruction itself now
            return EXCEPTION_CONTINUE_EXECUTION;
        }
    }
    g_fault.code = r->ExceptionCode;
    g_fault.access = r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2
                         ? static_cast<DWORD>(r->ExceptionInformation[0])
                         : 0xffffffffu;
    g_fault.address = r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2
                          ? static_cast<DWORD>(r->ExceptionInformation[1])
                          : 0;
    g_fault.eip = e->ContextRecord->Eip;
    g_offlineCall.outcome = kFault;
    e->ContextRecord->Eip = reinterpret_cast<DWORD>(&OfflineLanding);
    return EXCEPTION_CONTINUE_EXECUTION;
}

// From a patched entry's stub, with everything the callee was entered with saved and put back around it. frame:
// the eight registers as pushad leaves them (edi first, ecx at [6]), the flags, the return address, the arguments.
__attribute__((force_align_arg_pointer)) void __cdecl CalleeEntered(u32 i, const u32 *frame)
{
    const Patch &p = g_patches[i];
    EventLog *l = g_log;
    if (p.ours && g_patchTarget[i] == p.ours) {
        ++g_ledToOurs;
    }
    else if (p.hook >= 0) {
        ++g_hookEntered[p.hook];
    }
    if (p.effect && g_fxStretch && g_fxReturnStub) {
        if (g_fx.depth >= kFxMaxDepth) {
            g_fx.overflow = true;
        }
        else {
            if (g_fx.depth == 0) {
                g_fxStretch(false); // what was written up to here is the function's own
                ++g_fx.entered;
                g_fx.outer = static_cast<int>(i);
                g_fx.outerEntry = static_cast<u32>(reinterpret_cast<std::uintptr_t>(frame + 9));
            }
            g_fx.returns[g_fx.depth++] = frame[9];
            const_cast<u32 *>(frame)[9] = reinterpret_cast<u32>(g_fxReturnStub);
        }
    }
    if (!p.record || !l) {
        return;
    }
    if (l->n >= l->cap) {
        ++l->dropped;
        return;
    }
    Event &e = l->e[l->n];
    e.kind = 0;
    e.id = static_cast<u16>(i);
    int n = 0;
    for (; n < p.args && n < kEventArgs - 1; ++n) {
        e.args[n] = frame[10 + n];
        if (p.effect && p.ways[n].kind == Rec::kIgnore) {
            e.args[n] = 0;
        }
        else if (p.effect && p.ways[n].kind == Rec::kBytes) {
            // The bytes the argument points to, as a hash (the pointer itself may differ between the sides); memory
            // that cannot be read is recorded as that.
            const u8 *at = reinterpret_cast<const u8 *>(static_cast<std::uintptr_t>(frame[10 + n]));
            MEMORY_BASIC_INFORMATION m{};
            const DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                                   PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
            u32 h = 0xffffffffu;
            if (VirtualQuery(at, &m, sizeof(m)) && m.State == MEM_COMMIT && (m.Protect & readable) &&
                !(m.Protect & PAGE_GUARD) &&
                static_cast<const u8 *>(m.BaseAddress) + m.RegionSize - at >= static_cast<std::ptrdiff_t>(p.ways[n].bytes)) {
                h = 2166136261u;
                for (u32 k = 0; k < p.ways[n].bytes; ++k) {
                    h = (h ^ at[k]) * 16777619u;
                }
            }
            e.args[n] = h;
        }
    }
    e.top = static_cast<u32>(reinterpret_cast<std::uintptr_t>(frame + 10 + std::max(p.args, 0)));
    e.held = 2166136261u;
    for (int k = 0; k < n; ++k) {
        const u32 at = frame[10 + k];
        const DWORD bytes = BufferBytes(p, k, frame + 10);
        if (p.bufferRead[k] && InCallFrame(at, bytes, e.top, g_offlineCall)) {
            for (u32 b = 0; b < bytes; ++b) {
                e.held = (e.held ^ *reinterpret_cast<const u8 *>(static_cast<std::uintptr_t>(at + b))) * 16777619u;
            }
        }
    }
    e.heldThis = 2166136261u;
    if (p.thiscall) {
        const u32 self = frame[6];
        if (p.thisBuffer && InCallFrame(self, p.thisBuffer, e.top, g_offlineCall)) {
            for (u32 b = 0; b < p.thisBuffer; ++b) {
                e.heldThis =
                    (e.heldThis ^ *reinterpret_cast<const u8 *>(static_cast<std::uintptr_t>(self + b))) * 16777619u;
            }
        }
        e.args[n++] = self;
    }
    e.count = static_cast<u8>(n);
    e.result = 0;
    ++l->n;
}

// From the stub an Effect callee returns to: the stretch that ended is the callee's; gives back where the callee was
// to return.
__attribute__((force_align_arg_pointer)) u32 __cdecl EffectReturned()
{
    if (g_fx.depth <= 0) {
        g_fx.overflow = true; // (never: every return here was put in by an entry)
        return 0;
    }
    const u32 to = g_fx.returns[--g_fx.depth];
    if (g_fx.depth == 0 && g_fxStretch) {
        g_fxStretch(true);
    }
    return to;
}

// From an import slot's stub. 1: the import has a model, g_importReturn is what it gives back and the stub returns
// to the caller taking the arguments off the stack; 0: the call ends here.
__attribute__((force_align_arg_pointer)) int __cdecl ImportEntered(u32 slot, const u32 *frame)
{
    const Import &im = g_imports[slot];
    Event *e = nullptr;
    if (EventLog *l = g_log) {
        if (l->n >= l->cap) {
            ++l->dropped;
        }
        else {
            e = &l->e[l->n++];
            e->kind = 1;
            e->id = static_cast<u16>(slot);
            int n = 0;
            for (; im.bytes > 0 && n < im.bytes / 4 && n < kEventArgs; ++n) {
                e->args[n] = frame[10 + n];
            }
            e->count = static_cast<u8>(n);
            e->result = 0;
            e->top = 0;
            e->held = 0;
        }
    }
    if (im.bytes < 0 || im.model < 0) {
        return 0;
    }
    const Model &m = g_models[static_cast<size_t>(im.model)];
    u32 value = m.value;
    if (m.kind == ImportModel::kAllocate) {
        if (static_cast<int>(m.value) >= im.bytes / 4) {
            return 0;
        }
        value = Allocate(frame[10 + m.value]);
        if (!value) {
            return 0; // no room: not something the model can stand for
        }
        if (m.value >= 1 && (frame[10 + m.value - 1] & 8u)) { // HEAP_ZERO_MEMORY, the argument before the size
            std::memset(reinterpret_cast<void *>(static_cast<std::uintptr_t>(value)), 0,
                        (std::max<u32>(frame[10 + m.value], 1) + 15u) & ~15u);
        }
    }
    else if (m.kind == ImportModel::kFree) {
        value = 1;
    }
    g_importReturn = value;
    if (e) {
        e->result = value;
    }
    return 1;
}

// The watchdog: a call that runs longer than the limit is ended (moved to the landing) from the controlling thread.
volatile LONG g_callSeq = 0;
volatile LONGLONG g_callStart = 0;
DWORD g_timeoutMs = 2000;
volatile LONG g_callLimitMs = 2000; // the running call's own limit

LONGLONG Now()
{
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return c.QuadPart;
}
LONGLONG Freq()
{
    static LONGLONG f = [] {
        LARGE_INTEGER x;
        QueryPerformanceFrequency(&x);
        return x.QuadPart;
    }();
    return f;
}

// Runs work on a thread of its own (a stack committed in full, created after the ranges were reserved) while this
// thread watches for stuck calls.
DWORD WINAPI WorkerMain(void *p)
{
    g_workerThread = GetCurrentThreadId();
    MEMORY_BASIC_INFORMATION stack{};
    g_stackLow = VirtualQuery(&stack, &stack, sizeof(stack))
                     ? static_cast<u32>(reinterpret_cast<std::uintptr_t>(stack.AllocationBase))
                     : 0xffffffffu; // (no address is then in the stack: nothing is allowed)
    (*static_cast<const std::function<void()> *>(p))();
    return 0;
}

void RunWatched(const std::function<void()> &work)
{
    HANDLE t = CreateThread(nullptr, 8u << 20, WorkerMain, const_cast<std::function<void()> *>(&work),
                            CREATE_SUSPENDED, nullptr);
    if (!t) {
        std::printf("cannot start the worker thread: %lu\n", GetLastError());
        std::fflush(stdout);
        ExitProcess(3);
    }
    ResumeThread(t);
    LONG lastSeq = -1;
    for (;;) {
        if (WaitForSingleObject(t, 20) == WAIT_OBJECT_0) {
            break;
        }
        const LONG seq = g_callSeq;
        if (!g_offlineInCall || seq == lastSeq) {
            continue;
        }
        const LONGLONG start = InterlockedCompareExchange64(&g_callStart, 0, 0); // one read of all 64 bits
        if ((Now() - start) * 1000 / Freq() < static_cast<LONGLONG>(g_callLimitMs)) {
            continue;
        }
        if (SuspendThread(t) == static_cast<DWORD>(-1)) {
            continue;
        }
        CONTEXT c{};
        c.ContextFlags = CONTEXT_CONTROL;
        // Never while the thread is in the call code itself (its entry, or its exit after the call returned): only a
        // thread that is in the function being called is moved.
        const auto inThunk = [&] {
            return c.Eip >= reinterpret_cast<DWORD>(&OfflineCall) && c.Eip < reinterpret_cast<DWORD>(&OfflineCodeEnd);
        };
        if (g_offlineInCall && g_callSeq == seq && GetThreadContext(t, &c) && !inThunk()) {
            g_offlineCall.outcome = kTimeout;
            c.Eip = reinterpret_cast<DWORD>(&OfflineLanding);
            SetThreadContext(t, &c);
            lastSeq = seq;
        }
        ResumeThread(t);
    }
    CloseHandle(t);
}

// --- the image

u8 *g_stubCode = nullptr; // the import stubs, in executable memory of this program's own

std::string Narrow(const std::wstring &w);

bool ReadFileBytes(const std::wstring &path, std::vector<u8> *out)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER size{};
    GetFileSizeEx(h, &size);
    out->resize(static_cast<size_t>(size.QuadPart));
    DWORD got = 0;
    const BOOL ok = out->empty() || ReadFile(h, out->data(), static_cast<DWORD>(out->size()), &got, nullptr);
    CloseHandle(h);
    return ok && got == out->size();
}

template <typename T> T Get(const std::vector<u8> &f, size_t at)
{
    T v{};
    if (at + sizeof(T) <= f.size()) {
        std::memcpy(&v, &f[at], sizeof(T));
    }
    return v;
}

// The image's base and size from its PE headers; false when it is not a 32-bit PE image.
bool Geometry(const std::vector<u8> &f, DWORD *base, DWORD *size, std::string *why)
{
    const u32 pe = Get<u32>(f, 0x3c);
    if (f.size() < 0x40 || Get<u16>(f, 0) != 0x5a4d || pe + 0xf8 > f.size() || Get<u32>(f, pe) != 0x4550 ||
        Get<u16>(f, pe + 4) != 0x14c || Get<u16>(f, pe + 24) != 0x10b) {
        *why = "not a 32-bit PE image";
        return false;
    }
    *base = Get<u32>(f, pe + 24 + 28);
    *size = Get<u32>(f, pe + 24 + 56);
    if (*base % kGranularity || !*size) {
        *why = "the image base or size cannot be used";
        return false;
    }
    return true;
}

// "KERNEL32.dll!HeapAlloc" -> "kernel32!HeapAlloc".
std::string ImportKey(const std::string &name)
{
    const size_t bang = name.find('!');
    std::string dll = name.substr(0, bang == std::string::npos ? 0 : bang);
    for (char &c : dll) {
        c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    }
    if (dll.size() > 4 && dll.compare(dll.size() - 4, 4, ".dll") == 0) {
        dll.resize(dll.size() - 4);
    }
    return dll + (bang == std::string::npos ? "!" + name : name.substr(bang));
}

// The bytes of arguments in a decorated __stdcall name ("_name@12"); -1 when the name has none.
int BytesInName(const std::string &name)
{
    const size_t at = name.rfind('@');
    if (at == std::string::npos || at + 1 >= name.size() || name.find('!') > at) {
        return -1;
    }
    int v = 0;
    for (size_t i = at + 1; i < name.size(); ++i) {
        if (name[i] < '0' || name[i] > '9' || v > 4096) {
            return -1;
        }
        v = v * 10 + (name[i] - '0');
    }
    return v % 4 == 0 ? v : -1;
}

// The table the build made from the toolchain's 32-bit import libraries: "dll!function" and the N of the library's
// "_function@N" symbol, sorted by name.
struct ImportArgs {
    const char *name;
    int bytes;
};
const ImportArgs kImportArgs[] = {
#include "import_args.inc"
};

int BytesInTable(const std::string &key)
{
    size_t lo = 0, hi = sizeof kImportArgs / sizeof kImportArgs[0];
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        const int c = std::strcmp(kImportArgs[mid].name, key.c_str());
        if (c == 0) {
            return kImportArgs[mid].bytes;
        }
        if (c < 0) {
            lo = mid + 1;
        }
        else {
            hi = mid;
        }
    }
    return -1;
}

// The imports this program lets a call go on from, and why each is safe to stand for: what the real one gives back
// is either fixed here or does not depend on anything outside the call.
//   HeapAlloc    a block of the size asked, from the allocation model (the same address in both sides)
//   HeapFree     success; the block is not handed out again
//   GetTickCount, timeGetTime   one fixed time: both sides read the same clock
//   GetLastError 0: no import here ever fails
// Every other import ends the call where it is reached.
const ImportModel kOwnModels[] = {
    {ImportModel::kAllocate, "kernel32!HeapAlloc", 2}, {ImportModel::kFree, "kernel32!HeapFree", 0},
    {ImportModel::kValue, "kernel32!GetTickCount", 0x00a00000u},
    {ImportModel::kValue, "winmm!timeGetTime", 0x00a00000u}, {ImportModel::kValue, "kernel32!GetLastError", 0},
};

void ResolveModels(const std::vector<ImportModel> &extra)
{
    g_models.clear();
    for (const ImportModel &m : kOwnModels) {
        g_models.push_back({m.kind, m.name, m.value});
    }
    for (const ImportModel &m : extra) {
        g_models.push_back({m.kind, m.name, m.value});
    }
    for (Import &im : g_imports) {
        im.model = -1;
        const std::string key = ImportKey(im.name);
        for (size_t k = 0; k < g_models.size(); ++k) {
            if (g_models[k].name == key) {
                im.model = static_cast<int>(k);
            }
        }
    }
}

} // namespace

bool ImageRangeReady(DWORD base, DWORD size, std::string *why)
{
    MEMORY_BASIC_INFORMATION m{};
    if (!VirtualQuery(reinterpret_cast<void *>(static_cast<std::uintptr_t>(base)), &m, sizeof(m)) ||
        m.AllocationBase != reinterpret_cast<void *>(static_cast<std::uintptr_t>(base)) || m.State != MEM_COMMIT ||
        m.Type != MEM_PRIVATE || m.Protect != PAGE_EXECUTE_READWRITE || m.RegionSize < size) {
        char b[200];
        std::snprintf(b, sizeof(b), "the range at 0x%lx (0x%lx bytes) is not reserved for the image", base, size);
        *why = b;
        return false;
    }
    std::vector<void *> pages(16);
    ULONG_PTR n = pages.size();
    DWORD gran = 0;
    if (GetWriteWatch(0, reinterpret_cast<void *>(static_cast<std::uintptr_t>(base)), size, pages.data(), &n,
                      &gran) != 0) {
        *why = "the image's range has no write watching";
        return false;
    }
    return true;
}

bool LoadImage(const std::vector<std::uint8_t> &f, const char *expectSha256, DWORD *base, DWORD *size,
               std::vector<std::string> *names, std::string *why)
{
    char hex[65];
    core::exe::Sha256(f.data(), f.size(), hex);
    if (std::strcmp(hex, expectSha256) != 0) {
        *why = std::string("the exe's SHA-256 is ") + hex + ", not " + expectSha256;
        return false;
    }
    if (!Geometry(f, base, size, why) || !ImageRangeReady(*base, *size, why)) {
        return false;
    }
    u8 *img = reinterpret_cast<u8 *>(static_cast<std::uintptr_t>(*base));
    std::memset(img, 0, *size);
    const u32 pe = Get<u32>(f, 0x3c);
    const u32 headers = Get<u32>(f, pe + 24 + 60);
    std::memcpy(img, f.data(), std::min<size_t>({headers, f.size(), *size}));
    const u16 nsec = Get<u16>(f, pe + 6);
    const u16 opt = Get<u16>(f, pe + 20);
    for (u32 i = 0, s = pe + 24 + opt; i < nsec; ++i, s += 40) {
        const u32 vsize = Get<u32>(f, s + 8), va = Get<u32>(f, s + 12), rsize = Get<u32>(f, s + 16),
                  raw = Get<u32>(f, s + 20);
        const u32 n = std::min(rsize, vsize ? vsize : rsize);
        if (va + n > *size || raw + n > f.size()) {
            *why = "a section lies outside the image or the file";
            return false;
        }
        std::memcpy(img + va, &f[raw], n);
    }
    // The import slots: each to its own stub (mov eax, slot; jmp OfflineImportHit).
    names->clear();
    std::vector<DWORD> slots;
    const u32 impRva = Get<u32>(f, pe + 24 + 96 + 8);
    for (u32 d = impRva; impRva && d + 20 <= *size; d += 20) {
        u32 desc[5];
        std::memcpy(desc, img + d, 20);
        if (!desc[0] && !desc[3] && !desc[4]) {
            break;
        }
        const char *dll = desc[3] < *size ? reinterpret_cast<const char *>(img + desc[3]) : "?";
        const u32 lookup = desc[0] ? desc[0] : desc[4];
        for (u32 i = 0;; ++i) {
            if (lookup + 4 * i + 4 > *size || desc[4] + 4 * i + 4 > *size) {
                *why = "the import table cannot be read";
                return false;
            }
            u32 t;
            std::memcpy(&t, img + lookup + 4 * i, 4);
            if (!t) {
                break;
            }
            std::string name = std::string(dll) + "!";
            if (t & 0x80000000u) {
                name += "#" + std::to_string(t & 0xffff);
            }
            else if (t + 2 < *size) {
                name += reinterpret_cast<const char *>(img + t + 2);
            }
            names->push_back(name);
            slots.push_back(*base + desc[4] + 4 * i);
        }
    }
    constexpr size_t kStub = 64, kMaxSlots = 4096;
    if (!g_stubCode) {
        g_stubCode = static_cast<u8 *>(VirtualAlloc(nullptr, kMaxSlots * kStub, MEM_RESERVE | MEM_COMMIT,
                                                    PAGE_EXECUTE_READWRITE));
    }
    if (!g_stubCode || slots.size() > kMaxSlots) {
        *why = "no memory for the import stubs";
        return false;
    }
    // How many bytes of arguments each import takes off the stack: from its own name when that ends in "@N", and
    // from the toolchain's import libraries (the table the build made). Where both say, they must agree.
    g_imports.assign(slots.size(), Import{});
    for (size_t i = 0; i < slots.size(); ++i) {
        Import &im = g_imports[i];
        im.name = (*names)[i];
        // (A decorated name is looked up by its plain name: "_HeapFree@8" as "HeapFree".)
        const int own = BytesInName(im.name);
        std::string key = ImportKey(im.name);
        if (own >= 0) {
            const size_t bang = key.find('!'), at = key.rfind('@');
            key = key.substr(0, bang + 1) + key.substr(bang + 1 + (key[bang + 1] == '_' ? 1 : 0),
                                                       at - bang - 1 - (key[bang + 1] == '_' ? 1 : 0));
        }
        const int listed = BytesInTable(key);
        if (own >= 0 && listed >= 0 && own != listed) {
            *why = "the import " + im.name + " takes " + std::to_string(own) + " bytes by its name and " +
                   std::to_string(listed) + " by the import library";
            return false;
        }
        im.bytes = own >= 0 ? own : listed;
    }
    ResolveModels({});
    // Each slot to its own stub: everything saved, the import recorded (ImportEntered), everything put back; then,
    // for an import with a model, eax its value, ecx and edx fixed (a real one leaves them undefined) and a return
    // that takes the arguments off the stack; for any other, the call ends there (OfflineImportHit).
    for (size_t i = 0; i < slots.size(); ++i) {
        u8 *s = g_stubCode + kStub * i;
        u8 *p = s;
        const auto b = [&](std::initializer_list<int> bytes) {
            for (int x : bytes) {
                *p++ = static_cast<u8>(x);
            }
        };
        const auto d = [&](u32 v) {
            std::memcpy(p, &v, 4);
            p += 4;
        };
        const auto relTo = [&](const void *target) { d(reinterpret_cast<u32>(target) - (reinterpret_cast<u32>(p) + 4)); };
        b({0x9c, 0x60, 0xfc, 0x54, 0x68}); // pushfd; pushad; cld; push esp; push slot
        d(static_cast<u32>(i));
        b({0xe8});
        relTo(reinterpret_cast<const void *>(&ImportEntered));
        b({0x83, 0xc4, 0x08, 0x85, 0xc0, 0x74, 20}); // add esp, 8; test eax, eax; jz over the next 20 bytes
        b({0x61, 0x9d, 0xa1});                       // popad; popfd; mov eax, [g_importReturn]
        d(reinterpret_cast<u32>(&g_importReturn));
        b({0xb9});
        d(0xc1c10001u);
        b({0xba});
        d(0xd2d20002u);
        const int bytes = g_imports[i].bytes < 0 ? 0 : g_imports[i].bytes;
        b({0xc2, bytes & 0xff, (bytes >> 8) & 0xff}); // ret N
        b({0x61, 0x9d, 0xb8});                        // popad; popfd; mov eax, slot
        d(static_cast<u32>(i));
        b({0xe9});
        relTo(reinterpret_cast<const void *>(&OfflineImportHit));
        const u32 target = reinterpret_cast<u32>(s);
        std::memcpy(reinterpret_cast<void *>(static_cast<std::uintptr_t>(slots[i])), &target, 4);
    }
    FlushInstructionCache(GetCurrentProcess(), g_stubCode, kMaxSlots * kStub);
    return true;
}

DWORD ReservedNoAccess()
{
    for (DWORD a = kGranularity; a < g_ownBase;) {
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(reinterpret_cast<void *>(static_cast<std::uintptr_t>(a)), &m, sizeof(m))) {
            break;
        }
        if (m.State == MEM_RESERVE && m.AllocationProtect == PAGE_NOACCESS && m.Type == MEM_PRIVATE &&
            m.RegionSize >= kGranularity && m.AllocationBase == m.BaseAddress) {
            return a;
        }
        a = static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(m.BaseAddress) + m.RegionSize);
    }
    return 0;
}

namespace {

// --- one run

std::string Hex(u32 v)
{
    char b[16];
    std::snprintf(b, sizeof(b), "0x%08lx", static_cast<unsigned long>(v));
    return b;
}

std::string JsonString(const std::string &s)
{
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
            o += c;
        }
        else if (static_cast<unsigned char>(c) < 0x20) {
            char b[8];
            std::snprintf(b, sizeof(b), "\\u%04x", c);
            o += b;
        }
        else {
            o += c;
        }
    }
    return o + "\"";
}

u32 Fnv(const char *s)
{
    u32 h = 2166136261u;
    for (; *s; ++s) {
        h = (h ^ static_cast<u8>(*s)) * 16777619u;
    }
    return h;
}

struct Side {
    CallBlock call;
    FaultInfo fault;
    std::vector<u32> pages; // page indices (from the image's base)
    EventLog log;           // the callees entered and the imports reached
    int blockCount = 0;     // what the allocation model handed out in this side
    Buffer blocks[kMaxBlocks];
    // A side in which an Effect callee ran: judged stretch by stretch while it ran (Fx).
    bool fx = false;
    DWORD fxOutside = 0;
    long fxSamePages = 0, fxEffectBytes = 0, fxEntered = 0;
    LeftAddress fxLeft[kMaxStackAddresses];
    u32 fxOuterEntry = 0;
    DWORD pastHit = 0; // a larger run, the original's side: its first access past the game's records (0: none)
    long hookEntered[kMaxHooks] = {}, hookOther[kMaxHooks] = {}; // through each hook; of those, its other way
};

struct Diff {
    std::string text;
};

struct Stats {
    u32 headSentinel = kSentinel;
    long calls = 0, compared = 0, comparedInDomain = 0, comparedOutOfDomain = 0;
    long differences = 0, bothFault = 0, truncated = 0, voided = 0;
    long eaxOutsideMask = 0, ecxDiffs = 0, edxDiffs = 0, flagsDiffs = 0;
    long rangeOutsideOutOfDomain = 0, oursOutsideSameValue = 0, sameValuePages = 0, pagesWritten = 0;
    long markOutOfRange = 0;
    std::vector<long> marks, marksAny; // reached in a compared call without a difference; in any call of ours
    bool argSeen = false;
    s32 argMin[kSlots], argMax[kSlots];
    std::vector<long> buckets; // compared calls by argument (slot) and bucket (kBuckets per argument)
    std::vector<Diff> diffs;
    std::vector<long> comparedByPhase, diffsByPhase; // phase 0: synthetic, k: snapshot k
    std::vector<std::string> rangeErrors;
    double seconds = 0;
    // The calls a call makes: how often each callee of the registration's Calls was entered in compared calls
    // without a difference, how many calls went on past an import, and how many calls differed in nothing but the
    // calls they made.
    std::vector<long> calleeEntered;
    long importsPassed = 0, callsOnlyDifferences = 0, ledToOurs = 0;
    // Effect callees: how many the original entered (outermost), and the bytes they changed outside the declared
    // memory (counted, not judged).
    long effectEntered = 0, effectBytes = 0;
    // By entry of the game's StackAddress list: the calls in which the dword differed and counted as the same.
    long stackLeft[kMaxStackAddresses] = {};
    // By callee (its entry patch): the entries whose caller buffers were at other addresses and counted as the same
    // (BufferArg).
    std::map<u16, long> frameEntries;
    // A coverage run: the calls of the original, by how they ended.
    long coverCalls = 0, coverReturned = 0;
    // A larger run (--larger): the compared calls that went past the game's own counts, and of them, how many by a
    // listed argument and how many (without one) by the original reaching the memory past the game's records.
    long pastCount = 0, pastByArg = 0, pastByReach = 0;
    // The compared calls that went through each hook of the larger layout, and in which it went its other way.
    long hookCalls[kMaxHooks] = {}, hookOther[kMaxHooks] = {};
    u32 tailSentinel = kSentinel;
};

struct CalleeInfo {
    int patch = -1; // its entry patch
    std::string name;
    int args = -1; // the stack arguments recorded (-1: only that it was entered)
    CalleeThis self = CalleeThis::kNone; // a Twice callee's this (CalleeArgs)
    bool readsBuffer = false; // it may read one of its caller buffers before it writes it (BufferArg)
};

struct Fn {
    const Replaced *reg;
    Generate synthetic, real;
    Stats st;
    Stats all;                 // the pass where every registration is ours in ours' side
    std::vector<CalleeInfo> callees; // each callee of reg->calls
    int ownPatch = -1;               // the patch at its own entry, when the run patches entries
    bool tryOut = false;             // a try-out ends its inputs once it is caught (Session::TryOutDone)
    bool oursCallee = false;         // one of its callees is a registration
    // The game's end values (offline.h), counted apart: in the first pass, and in the pass where every registration
    // is ours.
    Stats ends, endsAll;
    EndTable endValues;            // the combinations, the registration's arguments each
    std::vector<char> endCompared; // each combination compared in the first pass
    // Each combination with an argument outside the game's range on which both sides faulted the same way in the
    // first pass (offline.h: not taken as not compared when it is never compared).
    std::vector<char> endFaultOutside;
    // The game layer's judgement of the state for the end values (EndsDomain; null: none). With one: each combination
    // whose arguments are inside the game's range, and whether it was compared in the domain in the first pass; the end
    // values inside the game's range it took out of the domain, by phase (0: synthetic, k: snapshot k).
    StateInDomain endsDomain = nullptr;
    std::vector<char> endInside, endInDomain;
    std::vector<long> endsOutByState;
    // Arguments the game only gives together (PairedArgs; null: none): each combination whose paired arguments are
    // one of the rows; each whose are in none on which both sides faulted the same way in the first pass (as one
    // outside the game's range: not taken as not compared); the combinations fed for the rows, and those past the
    // limit; the game's smallest and largest values of a paired argument in no row.
    const PairedArgs *paired = nullptr;
    // Each stack argument given as an entry of a table (ArgEntries; null: a plain number).
    const ArgEntries *entries[kMaxArgs] = {};
    // Each stack argument with a declared range (ArgRange; null: none).
    const ArgRange *ranges[kMaxArgs] = {};
    std::vector<char> endPaired, endFaultUnpaired;
    unsigned long long pairedTooMany = 0;
    bool pairedPairwise = false;
    std::vector<std::string> pairedMissing;
    unsigned long long endsTooMany = 0; // a report's combinations when there were more than this program feeds
    // What the ranges for the end values only leave out: of so many combinations of the reports' (one that two reports
    // give counted twice), so many are not fed.
    unsigned long long endsLeftOut = 0, endsLeftOutOf = 0;
    unsigned long long endsPairwiseOf = 0; // every combination (all reports), when that was too many: pairwise instead
    int endReports = 0;
    bool gameRange = false; // the union of the reports' ranges, for the domain of the end values
    s32 gameMin[kSlots] = {}, gameMax[kSlots] = {};
    // Where this may point (Game::objects; empty: nowhere declared) and how many objects that is; the caller buffers
    // (Game::bufferArgs) and where each is in the phase being run.
    std::vector<ThisObjects> objects;
    long objectTotal = 0;
    std::vector<BufferArg> buffers;
    std::vector<DWORD> bufferAt;
    // The values whose ranges are checked (the arguments, then this by number when there are objects), and which of
    // them are buffers (their range not checked).
    int slots = 0;
    bool bufferSlot[kSlots] = {};
    // Reports this function's game range could not be read from: without this_range although it has objects, or
    // with a this that is on none of them.
    std::vector<std::string> thisProblems;
    // A larger run: the declared memory where it is placed now (core/reimpl PlacedRegions), and the arguments that
    // are record numbers.
    bool placedOn = false;
    std::vector<Region> placed;
    std::vector<LargerArg> largerArgs;
    // The heap objects it is given (HeapUse: every row of each kind named), and over its phases how many objects and
    // bytes were put in place and in how many calls both sides faulted in that memory (a read past an object's end).
    std::vector<const HeapObjects *> heap;
    std::vector<std::string> heapKinds;
    long heapObjects = 0, heapFaults = 0;
    unsigned long long heapBytes = 0;
    // The phases it had the game's own objects in (a snapshot with a .heap): how many objects, bytes and pages, how
    // many pages not wholly the objects', how many pointers whose memory was not kept, and in how many calls both
    // sides faulted in that memory.
    long realPhases = 0, realObjects = 0, realPages = 0, realPartial = 0, realUnkept = 0, realFaults = 0;
    unsigned long long realBytes = 0;
};

// The entries of each callee whose caller buffers counted as the same at other addresses, in f's calls: with only f
// ours, and with every registration ours (the game's end values in both). Read after the run, when the patches are gone:
// what the report says of a callee is from f.callees.
struct FrameUse {
    std::string name;
    bool reads;
    long own, all;
};
std::vector<FrameUse> FrameUses(const Fn &f)
{
    struct Count {
        long own = 0, all = 0;
    };
    std::map<u16, Count> uses;
    const auto take = [&](const Stats &st, long Count::*to) {
        for (const auto &[id, n] : st.frameEntries) {
            if (n == 0) {
                continue;
            }
            uses[id].*to += n;
        }
    };
    take(f.st, &Count::own);
    take(f.ends, &Count::own);
    take(f.all, &Count::all);
    take(f.endsAll, &Count::all);
    std::vector<FrameUse> list;
    for (const auto &[id, u] : uses) {
        FrameUse use{"?", false, u.own, u.all};
        for (const CalleeInfo &c : f.callees) {
            if (c.patch == id) {
                use.name = c.name;
                use.reads = c.readsBuffer;
            }
        }
        list.push_back(use);
    }
    return list;
}

struct GameRange {
    std::string file;
    bool argSeen = false;
    int args = 0; // how many arguments the report gives a range for
    s32 argMin[kMaxArgs] = {}, argMax[kMaxArgs] = {};
    bool thisSeen = false; // "this_range": the smallest and largest this the game gave (a __thiscall registration)
    DWORD thisMin = 0, thisMax = 0;
    long long calls = -1; // the function's calls in the game, all of them (-1: not in the report as [a, b])
    std::vector<long> branches;
};

// The k-th object of a function's ThisObjects, and the number of the object at an address (-1: on none).
DWORD ObjectAddress(const Fn &f, long k)
{
    for (const ThisObjects &o : f.objects) {
        if (k < o.count) {
            return o.base + o.stride * static_cast<DWORD>(k);
        }
        k -= o.count;
    }
    return 0;
}
long ObjectNumber(const Fn &f, DWORD a)
{
    long before = 0;
    for (const ThisObjects &o : f.objects) {
        if (a >= o.base) {
            const DWORD off = a - o.base;
            if (o.stride == 0 ? off == 0 : (off % o.stride == 0 && off / o.stride < static_cast<DWORD>(o.count))) {
                return before + static_cast<long>(o.stride == 0 ? 0 : off / o.stride);
            }
        }
        before += o.count;
    }
    return -1;
}
bool HasThisSlot(const Fn &f)
{
    return !f.objects.empty();
}
// An argument given as an entry of a table (ArgEntries): its number (-1 for 0 when 0 is allowed), kNoEntry for any
// other value; and the value of a number.
constexpr s32 kNoEntry = -2;
s32 EntryNumber(const ArgEntries &e, s32 v)
{
    const DWORD a = static_cast<DWORD>(v);
    if (a == 0 && e.zero) {
        return -1;
    }
    if (a >= e.base && (a - e.base) % e.stride == 0 && (a - e.base) / e.stride < static_cast<DWORD>(e.count)) {
        return static_cast<s32>((a - e.base) / e.stride);
    }
    return kNoEntry;
}
s32 EntryValue(const ArgEntries &e, s32 k)
{
    return k < 0 ? 0 : static_cast<s32>(e.base + e.stride * static_cast<DWORD>(k));
}

// An input with an argument outside its declared range (ArgRange): what to say (in a buffer of its own), else null.
// ends: it is one of the game's end values (a range for those only does not hold the others).
const char *OutsideDeclaredRange(const Fn &f, const Input &in, bool ends)
{
    static char line[200];
    for (int a = 0; a < f.reg->convention.args && a < kMaxArgs; ++a) {
        const ArgRange *r = f.ranges[a];
        if (r && (ends || !r->endsOnly) && (in.args[a] < r->lo || in.args[a] > r->hi)) {
            std::snprintf(line, sizeof(line), "an input gives argument %d %ld, outside its declared range %ld .. %ld",
                          a + 1, static_cast<long>(in.args[a]), static_cast<long>(r->lo), static_cast<long>(r->hi));
            return line;
        }
    }
    return nullptr;
}

// The value of slot k of an input: an argument (an entry's number for one given as an entry), or this's object
// number.
s32 SlotValue(const Fn &f, const Input &in, int k)
{
    if (k < f.reg->convention.args) {
        return k < kMaxArgs && f.entries[k] ? EntryNumber(*f.entries[k], in.args[k]) : in.args[k];
    }
    return static_cast<s32>(ObjectNumber(f, in.self));
}

// A report's range of each slot of f. 0: the report gives none for f (it did not call it, or its argument count is
// another: that is reported where the arguments are); 1: lo and hi hold it; -1: it called f and has no range of this,
// or one whose ends are on none of the objects (why says which).
int ReportSlots(const Fn &f, const GameRange &g, s32 *lo, s32 *hi, std::string *why)
{
    const int args = f.reg->convention.args;
    if (args > 0 && (!g.argSeen || g.args != args)) {
        return 0;
    }
    if (!HasThisSlot(f)) {
        if (args == 0) {
            return 0;
        }
    }
    else if (!g.thisSeen) {
        // Passed over only when the report shows the game never called it (both counts 0); a report that does not
        // say, or one of another form, is not taken as that.
        if (g.calls == 0 && !g.argSeen) {
            return 0;
        }
        *why = "THE REPORT HAS NO RANGE OF THIS (" + g.file + ")";
        return -1;
    }
    for (int a = 0; a < args && a < kMaxArgs; ++a) {
        lo[a] = g.argMin[a];
        hi[a] = g.argMax[a];
        if (f.entries[a]) {
            // (0 lies below every entry, so the smallest and largest value are the smallest and largest number.)
            lo[a] = EntryNumber(*f.entries[a], g.argMin[a]);
            hi[a] = EntryNumber(*f.entries[a], g.argMax[a]);
            if (lo[a] == kNoEntry || hi[a] == kNoEntry) {
                char line[200];
                std::snprintf(line, sizeof(line), "ARGUMENT %d IS NOT ON A DECLARED ENTRY: 0x%08lx (%s)", a + 1,
                              static_cast<unsigned long>(static_cast<DWORD>(lo[a] == kNoEntry ? g.argMin[a]
                                                                                               : g.argMax[a])),
                              g.file.c_str());
                *why = line;
                return -1;
            }
        }
    }
    if (HasThisSlot(f)) {
        const long a = ObjectNumber(f, g.thisMin), b = ObjectNumber(f, g.thisMax);
        if (a < 0 || b < 0) {
            char line[200];
            std::snprintf(line, sizeof(line), "THIS IS NOT ON A DECLARED OBJECT: 0x%lx (%s)",
                          static_cast<unsigned long>(a < 0 ? g.thisMin : g.thisMax), g.file.c_str());
            *why = line;
            return -1;
        }
        lo[args] = static_cast<s32>(a);
        hi[args] = static_cast<s32>(b);
    }
    return 1;
}

// How a slot is named in the output: "argument 2", "this (object number)".
std::string SlotName(const Fn &f, int k)
{
    return k < f.reg->convention.args ? "argument " + std::to_string(k + 1) : std::string("this (object number)");
}

} // namespace

class Session {
public:
    u32 headSentinel = kSentinel;
    DWORD base = 0, size = 0;
    u8 *img = nullptr;
    std::vector<u8> shadowStore; // the committed state, with sentinels before and after
    u8 *shadow = nullptr;
    std::vector<u8> initial; // the image as loaded
    std::vector<Fn> fns;
    std::vector<void *> watchBuf;
    std::vector<u8> saved; // the original's written pages
    std::mt19937 rng;
    unsigned seed = 1;
    int scale = 1;
    bool snapshot = false;
    std::string phase = "synthetic";
    int phaseIndex = 0;
    long seq = 0; // the input's number in this function and phase
    Fn *cur = nullptr;
    long sinceCheck = 0;
    std::string invalid; // why the run is invalid ("" while it is not)
    bool skipRestoreOnce = false, breakSentinel = false;
    std::vector<std::string> notes;
    // --repro
    std::string reproName;
    int reproPhase = -1;
    long reproSeq = -1;
    std::wstring reproSave;
    bool reproDone = false;
    // The memory after the image (offline.h: scratch, then the allocation model's): arena 0 when there is none.
    // span: from the image's base to the arena's end; the committed state and the loaded state cover all of it (the
    // gap between the two is never read).
    DWORD arena = 0, arenaSize = 0, span = 0, scratchNext = 0;
    // The memory for the larger tables (offline.h LargerBase): asked for with largerSize before Init, found there by
    // Init (extra 0: none); larger: the run compares in the larger layout (the state renumbered, the arguments moved).
    DWORD largerSize = 0, extra = 0, extraSize = 0;
    bool larger = false;
    std::vector<LargerHook> hooks; // of the larger layout, in front of the game's functions
    // The heap objects' memory (offline.h HeapObjects): asked for with heapAsked before Init (heapAt: elsewhere than
    // kHeapBase, for the self-test), found by Init (heapBase 0: none; heapProblem: why). Its blocks committed for the
    // function being compared (each the pages of an object or of a packed row, a page nobody may read after each),
    // heapEnd past the last; the pointers and counts written into the image for them, part of the committed state
    // while they are in place.
    bool heapAsked = false;
    DWORD heapAt = 0, heapBase = 0, heapOff = 0, heapEnd = 0;
    std::string heapProblem;
    struct HeapBlock {
        DWORD at, size;
    };
    std::vector<HeapBlock> heapBlocks;
    // The game's own heap objects (offline.h HeapFile): the snapshots' .heap files, given before Init; the ranges the
    // parent reserved for them (found and checked by Init; realProblem: why not); their committed and loaded state
    // after everything else (realOff, room for the snapshot with the most pages). While a function's objects of one
    // are in place (heapReal): each run of pages and the offset of its state (realMaps, by address), and the reserved
    // ranges that hold them (the ones watched). curHeap: the .heap of the phase being prepared (nullptr: none).
    std::vector<const HeapFile *> realFiles;
    std::vector<std::pair<DWORD, DWORD>> realRanges;
    std::string realProblem;
    DWORD realOff = 0, realRoom = 0;
    struct RealMap {
        DWORD lo, size, soff;
    };
    std::vector<RealMap> realMaps;
    std::vector<std::pair<DWORD, DWORD>> realWatch;
    const HeapFile *curHeap = nullptr;
    const HeapFile *testHeap = nullptr; // the self-test's (as on a snapshot with heapAsSnapshot)
    bool heapReal = false;
    long heapFlipAt = -1;
    bool heapLoseCell = false, heapAsSnapshot = false;
    void (*renumber)(unsigned char *(*at)(DWORD)) = nullptr;
    bool curPast = false; // the running input gives a record number past the game's count
    // A larger run: the old places of the moved tables (nobody's: from core::site's moved ranges, or the self-test's),
    // and the memory past the records the game has in each grown table (whose whole pages are guarded while the
    // original runs: g_pastPages).
    std::vector<std::pair<DWORD, DWORD>> oldPlaces, pastRanges;
    void SetPast(const std::vector<std::pair<DWORD, DWORD>> &old, const std::vector<std::pair<DWORD, DWORD>> &past)
    {
        oldPlaces = old;
        pastRanges = past;
        g_pastPages.clear();
        for (const auto &r : past) {
            const DWORD lo = (r.first + kPage - 1) / kPage * kPage, hi = r.second / kPage * kPage;
            if (hi > lo) {
                g_pastPages.push_back({lo, hi});
            }
        }
    }
    bool InOldPlace(DWORD a) const
    {
        for (const auto &r : oldPlaces) {
            if (a >= r.first && a < r.second) {
                return true;
            }
        }
        return false;
    }
    // Bytes of the image that are not the exe's while the run is on: the callees' entry patches and a coverage
    // run's breakpoints. They are part of the committed state and come back whenever the image is put back whole.
    struct OverlayByte {
        DWORD address;
        u8 value;
    };
    std::vector<OverlayByte> overlay;
    std::vector<OverlayByte> heapOverlay; // the heap objects' pointers and counts (while they are in place)
    bool dropPatches = false, skewAllocation = false, noAllOurs = false;
    bool noLeadToOurs = false; // a test switch: the second pass leaves the entries leading to the original
    long losePatchAt = 0;      // a test switch: the image's entry patches taken out at this call of a function
    bool endPass = false;      // the game's end values are being fed (their own counts)
    bool allOurs = false;  // the pass being run
    bool coverage = false; // a coverage run: only the original runs
    bool farInputs = false;
    int inputMode = 0;     // 0: the game layer's generators; 1: the generic one; 2: the one that reads the code
    long stopAfter = 0;    // a function's inputs end after this many differences (0: never)
    std::vector<std::string> tryOut; // a try-out: the functions whose inputs end once they are caught (TryOutDone)
    unsigned long long roomExtra = 0; // a test switch: this much more asked for by the check of the address space
    bool skewPatch = false;           // a test switch: the first entry patch leads one byte past its stub
    bool endUnlisted = false;         // a test switch: the table of end values lacks the first argument's values
    int newMarks = 0;
    std::vector<CodeMap> coverMaps; // a coverage run: the code of each row
    std::vector<std::string> coverRows;
    std::vector<int> coverRowFn;
    std::vector<DWORD> coverEntries;
    // The imports the original reached, by slot, and those that ended its call; a trial's outcomes seen so far.
    std::vector<long> importReached, importEnded;
    std::unordered_set<u32> trialSeen;
    // A trial: where the original's faults were (near 0, the image, the memory after it, below this program
    // elsewhere, this program or above), and the kind of access (read, write, execute).
    long faultWhere[5] = {}, faultAccess[3] = {};
    u32 tailSentinel = kSentinel;

    static constexpr size_t kGuard = 64;

    bool Init(DWORD base_, DWORD size_)
    {
        base = base_;
        size = size_;
        img = reinterpret_cast<u8 *>(static_cast<std::uintptr_t>(base));
        span = size;
        // The arena, when the parent reserved it: its second part filled with a pattern (memory a real allocation
        // would hand out is not zero; a field one side forgets to set then shows).
        const DWORD at = ArenaBase(base, size);
        MEMORY_BASIC_INFORMATION m{};
        std::vector<void *> probe(4);
        ULONG_PTR pn = probe.size();
        DWORD gran = 0;
        if (VirtualQuery(reinterpret_cast<void *>(static_cast<std::uintptr_t>(at)), &m, sizeof(m)) &&
            m.AllocationBase == reinterpret_cast<void *>(static_cast<std::uintptr_t>(at)) && m.State == MEM_COMMIT &&
            m.RegionSize >= kArenaSize && GapClosed(at) &&
            GetWriteWatch(0, reinterpret_cast<void *>(static_cast<std::uintptr_t>(at)), kArenaSize, probe.data(), &pn,
                          &gran) == 0) {
            arena = at;
            arenaSize = kArenaSize;
            span = at + kArenaSize - base;
            std::memset(reinterpret_cast<void *>(static_cast<std::uintptr_t>(arena)), 0, kArenaScratch);
            std::memset(reinterpret_cast<void *>(static_cast<std::uintptr_t>(arena + kArenaScratch)), 0xcd,
                        kArenaSize - kArenaScratch);
            g_heap.low = arena + kArenaScratch;
            g_heap.end = arena + kArenaSize;
        }
        else {
            g_heap = Heap{};
        }
        // The larger tables' memory, when asked for and the parent reserved it (its contents are the tables' already).
        const DWORD lat = LargerBase(base, size);
        MEMORY_BASIC_INFORMATION lm{};
        pn = probe.size();
        if (arena && largerSize &&
            VirtualQuery(reinterpret_cast<void *>(static_cast<std::uintptr_t>(lat)), &lm, sizeof(lm)) &&
            lm.AllocationBase == reinterpret_cast<void *>(static_cast<std::uintptr_t>(lat)) &&
            lm.State == MEM_COMMIT && lm.RegionSize >= largerSize && GapClosed(lat) &&
            GetWriteWatch(0, reinterpret_cast<void *>(static_cast<std::uintptr_t>(lat)), largerSize, probe.data(), &pn,
                          &gran) == 0) {
            extra = lat;
            extraSize = largerSize;
            span = lat + largerSize - base;
        }
        // The heap objects' memory, when asked for: it must not overlap anything above (nor the range a this
        // without objects faults in), and the parent must have reserved it with write watching, nothing committed. Its
        // committed state and loaded state follow the rest's (not at its own distance from the image: a gap of
        // hundreds of megabytes would be in them).
        heapBase = 0;
        if (heapAsked) {
            const DWORD at = heapAt ? heapAt : kHeapBase;
            const unsigned long long hiEnd = static_cast<unsigned long long>(at) + kHeapSize;
            const unsigned long long ownEnd = static_cast<unsigned long long>(LargerBase(base, size)) + kLargerRoom;
            MEMORY_BASIC_INFORMATION hm{};
            if (at % kGranularity || largerSize > kLargerRoom || (at < ownEnd && hiEnd > base) ||
                (at < kNoThis + kNoThisReach && hiEnd > kNoThis - kNoThisReach)) {
                heapProblem = "the heap objects' memory at " + Hex(at) +
                              " overlaps the image, the memory after it or the range a this without objects faults in";
            }
            else if (!VirtualQuery(reinterpret_cast<void *>(static_cast<std::uintptr_t>(at)), &hm, sizeof(hm)) ||
                     hm.AllocationBase != reinterpret_cast<void *>(static_cast<std::uintptr_t>(at)) ||
                     hm.State != MEM_RESERVE || hm.RegionSize < kHeapSize) {
                heapProblem = "the heap objects' memory at " + Hex(at) + " is not reserved";
            }
            else {
                heapBase = at;
                heapOff = (span + kPage - 1) / kPage * kPage;
                span = heapOff + kHeapSize;
            }
        }
        // The game's own heap objects: the ranges of every .heap, each apart from the tool's memory and reserved by
        // the parent for them (write watching, nothing committed, all of it one allocation).
        realRanges.clear();
        realProblem.clear();
        size_t watchPages = 0;
        if (!realFiles.empty()) {
            for (const auto &r : HeapFileRanges(realFiles)) {
                const std::string what = "the snapshots' heap objects at " + Hex(r.first) + " .. " + Hex(r.second);
                MEMORY_BASIC_INFORMATION lo{}, hi{};
                std::vector<void *> one(1);
                ULONG_PTR n1 = 1;
                DWORD g1 = 0;
                if (OverOwnMemory(r.first, r.second)) {
                    realProblem = what + " overlap the image, the memory after it, the larger tables', the made-up "
                                         "objects', the range a this without objects faults in, or this program";
                }
                else if (!VirtualQuery(reinterpret_cast<void *>(static_cast<std::uintptr_t>(r.first)), &lo, sizeof(lo)) ||
                         !VirtualQuery(reinterpret_cast<void *>(static_cast<std::uintptr_t>(r.second - 1)), &hi, sizeof(hi)) ||
                         lo.State != MEM_RESERVE || hi.State != MEM_RESERVE || lo.Type != MEM_PRIVATE ||
                         lo.AllocationProtect != PAGE_READWRITE || lo.AllocationBase != hi.AllocationBase ||
                         GetWriteWatch(0, reinterpret_cast<void *>(static_cast<std::uintptr_t>(r.first)),
                                       r.second - r.first, one.data(), &n1, &g1) != 0) {
                    realProblem = what + " are not reserved for them (something else is there)";
                }
                if (!realProblem.empty()) {
                    realRanges.clear();
                    break;
                }
                realRanges.push_back(r);
            }
            if (realProblem.empty()) {
                for (const HeapFile *f : realFiles) {
                    std::vector<DWORD> pages;
                    for (const HeapFileBlock &b : f->blocks) {
                        for (unsigned long long p = b.address / kPage; b.length && p * kPage < static_cast<unsigned long long>(b.address) + b.length; ++p) {
                            pages.push_back(static_cast<DWORD>(p));
                        }
                    }
                    std::sort(pages.begin(), pages.end());
                    const DWORD n = static_cast<DWORD>(std::unique(pages.begin(), pages.end()) - pages.begin());
                    realRoom = std::max(realRoom, n * kPage);
                }
                realOff = (span + kPage - 1) / kPage * kPage;
                span = realOff + realRoom;
                for (const auto &r : realRanges) {
                    watchPages = std::max<size_t>(watchPages, (r.second - r.first) / kPage);
                }
            }
        }
        scratchNext = arena;
        shadowStore.assign(span + 2 * kGuard, 0xa5);
        shadow = shadowStore.data() + kGuard;
        initial.assign(span, 0);
        ForRegions([&](DWORD off, DWORD soff, DWORD n) {
            std::memcpy(shadow + soff, img + off, n);
            std::memcpy(initial.data() + soff, img + off, n);
        });
        watchBuf.resize(std::max<size_t>(span / kPage + 1, watchPages + 1));
        return true;
    }

    // Where an address's byte of the committed and the loaded state is: the image, the arena and the larger tables'
    // memory at their distance from the image's base; the heap objects' memory after them.
    DWORD Soff(DWORD address) const
    {
        if (!realMaps.empty() && address >= realMaps.front().lo &&
            static_cast<unsigned long long>(address) < static_cast<unsigned long long>(realMaps.back().lo) + realMaps.back().size) {
            auto it = std::upper_bound(realMaps.begin(), realMaps.end(), address,
                                       [](DWORD a, const RealMap &m) { return a < m.lo; });
            if (it != realMaps.begin() && address - (it - 1)->lo < (it - 1)->size) {
                return (it - 1)->soff + (address - (it - 1)->lo);
            }
        }
        return heapBase && address >= heapBase ? heapOff + (address - heapBase) : address - base;
    }
    // The committed state of a page (by its number from the image's base, as Pages gives it).
    u8 *Shad(u32 page) const
    {
        return shadow + Soff(base + page * kPage);
    }

    // Nothing committed in the gap before the arena (a write past the image's end must fault).
    static bool GapClosed(DWORD arenaAt)
    {
        for (DWORD a = arenaAt - kArenaGap; a < arenaAt;) {
            MEMORY_BASIC_INFORMATION g{};
            if (!VirtualQuery(reinterpret_cast<void *>(static_cast<std::uintptr_t>(a)), &g, sizeof(g)) ||
                g.State == MEM_COMMIT) {
                return false;
            }
            a = static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(g.BaseAddress) + g.RegionSize);
        }
        return true;
    }

    // The ranges this run owns: the image, the arena, the larger tables' memory, and the heap objects' blocks in place;
    // each as its offset from the image's base, the offset of its committed and loaded state (Soff), and its size.
    template <typename F> void ForRegions(F f) const
    {
        f(0, 0, size);
        if (arena) {
            f(arena - base, arena - base, arenaSize);
        }
        if (extra) {
            f(extra - base, extra - base, extraSize);
        }
        for (const HeapBlock &b : heapBlocks) {
            f(b.at - base, Soff(b.at), b.size);
        }
    }

    // The section of the image an address lies in, from the headers the image was loaded with.
    bool SectionOf(DWORD address, DWORD *lo, DWORD *hi, DWORD *characteristics) const
    {
        if (initial.size() < 0x400 || address < base || address >= base + size) {
            return false;
        }
        const auto get32 = [&](size_t at) {
            u32 v = 0;
            if (at + 4 <= size) {
                std::memcpy(&v, initial.data() + at, 4);
            }
            return v;
        };
        const auto get16 = [&](size_t at) { return static_cast<u16>(get32(at) & 0xffffu); };
        const u32 pe = get32(0x3c);
        const u16 nsec = get16(pe + 6), opt = get16(pe + 20);
        for (u32 i = 0, s = pe + 24 + opt; i < nsec && s + 40 <= size; ++i, s += 40) {
            const u32 vsize = get32(s + 8), va = get32(s + 12), rsize = get32(s + 16);
            const u32 n = vsize ? vsize : rsize;
            if (address - base >= va && address - base < va + n) {
                *lo = base + va;
                *hi = base + va + n;
                *characteristics = get32(s + 36);
                return true;
            }
        }
        return false;
    }

    bool Owned(DWORD address, DWORD n) const
    {
        const DWORD end = address + n;
        if (end < address) {
            return false;
        }
        if ((address >= base && end <= base + size) || (arena && address >= arena && end <= arena + arenaSize) ||
            (extra && address >= extra && end <= extra + extraSize)) {
            return true;
        }
        for (const HeapBlock &b : heapBlocks) {
            if (address >= b.at && end <= b.at + b.size) {
                return true;
            }
        }
        return false;
    }
    // An address in the heap objects' memory (in place or not).
    bool InHeap(DWORD address) const
    {
        for (const auto &r : realRanges) {
            if (address >= r.first && address < r.second) {
                return true;
            }
        }
        return heapBase && address >= heapBase && address - heapBase < kHeapSize;
    }

    bool SentinelsOk() const
    {
        if (headSentinel != kSentinel || tailSentinel != kSentinel) {
            return false;
        }
        for (size_t i = 0; i < kGuard; ++i) {
            if (shadowStore[i] != 0xa5 || shadowStore[kGuard + span + i] != 0xa5) {
                return false;
            }
        }
        for (const Fn &f : fns) {
            for (const Stats *st : {&f.st, &f.all, &f.ends, &f.endsAll}) {
                if (st->headSentinel != kSentinel || st->tailSentinel != kSentinel) {
                    return false;
                }
            }
        }
        return true;
    }

    // The overlay's bytes into the image and the committed state.
    void ApplyOverlay()
    {
        for (const OverlayByte &o : overlay) {
            img[o.address - base] = o.value;
            shadow[o.address - base] = o.value;
        }
        for (const CoverBlock &b : g_cover) {
            if (b.armed) {
                img[b.start - base] = 0xcc;
                shadow[b.start - base] = 0xcc;
            }
        }
    }

    // Every entry patch is in the image (a patch lost when the image was put back would leave both sides' records
    // of the calls empty, and empty records are equal).
    void CheckPatches()
    {
        for (const Patch &p : g_patches) {
            if (std::memcmp(reinterpret_cast<const void *>(static_cast<std::uintptr_t>(p.address)), p.patched, 8) !=
                0) {
                Fail("the entry patch of " + p.name + " is not in place");
                return;
            }
        }
    }

    // Whether [lo, hi) overlaps this tool's own memory: the image and the memory after it, the larger tables', the
    // made-up objects', the range a this without objects faults in, or this program.
    bool OverOwnMemory(DWORD lo, DWORD hi) const
    {
        const auto overlaps = [lo, hi](unsigned long long a, unsigned long long b) { return lo < b && hi > a; };
        const DWORD heapAtNow = heapAt ? heapAt : kHeapBase;
        return overlaps(base, static_cast<unsigned long long>(ArenaBase(base, size)) + kArenaSize) ||
               (largerSize && overlaps(LargerBase(base, size),
                                       static_cast<unsigned long long>(LargerBase(base, size)) + largerSize)) ||
               (heapAsked && overlaps(heapAtNow, static_cast<unsigned long long>(heapAtNow) + kHeapSize)) ||
               overlaps(kNoThis - kNoThisReach, static_cast<unsigned long long>(kNoThis) + kNoThisReach) ||
               hi > g_ownBase;
    }

    void Fail(const std::string &why)
    {
        if (invalid.empty()) {
            invalid = why;
        }
    }

    // The whole image against the committed state, and the sentinels.
    void Check()
    {
        sinceCheck = 0;
        ForRegions([&](DWORD off, DWORD soff, DWORD n) {
            if (std::memcmp(img + off, shadow + soff, n) != 0) {
                for (DWORD i = 0; i < n; ++i) {
                    if (img[off + i] != shadow[soff + i]) {
                        Fail("the image was not put back (first at " + Hex(base + off + i) + ")");
                        break;
                    }
                }
            }
        });
        if (!SentinelsOk()) {
            Fail("a sentinel of the tool's own state was overwritten");
        }
        if (!g_patches.empty() && cur) {
            CheckPatches();
        }
    }

    void Commit(DWORD address, DWORD n)
    {
        if (core::site::g_movedCount > 0) {
            // A game address range as the generators name it: each part in a moved table at its new place (as
            // core::site::CopyFromGame reads it).
            const DWORD end = address + n;
            for (DWORD at = address; at < end && at >= address;) {
                DWORD next = end;
                for (int i = 0; i < core::site::g_movedCount; ++i) {
                    const core::site::MovedRange &m = core::site::g_moved[i];
                    next = m.from > at && m.from < next ? m.from : next;
                    next = m.to > at && m.to < next ? m.to : next;
                }
                CommitPlaced(Feed::Place(at), next - at);
                at = next;
            }
            return;
        }
        CommitPlaced(address, n);
    }

    void CommitPlaced(DWORD address, DWORD n)
    {
        if (!Owned(address, n)) {
            Fail("a generator committed memory outside the image (" + Hex(address) + ")");
            return;
        }
        std::memcpy(shadow + Soff(address), img + (address - base), n);
    }

    void Reset()
    {
        ForRegions([&](DWORD off, DWORD soff, DWORD n) {
            std::memcpy(img + off, initial.data() + soff, n);
            std::memcpy(shadow + soff, initial.data() + soff, n);
        });
        if (!dropPatches) {
            ApplyOverlay();
        }
        for (const OverlayByte &o : heapOverlay) {
            img[o.address - base] = o.value;
            shadow[o.address - base] = o.value;
        }
    }

    // The watched ranges, each as its offset from the image's base and its size: the image, the arena, the larger
    // tables' memory, and the heap objects' memory up to the last block in place (one range: its pages nobody
    // committed are never written).
    template <typename F> void ForWatched(F f) const
    {
        f(0, size);
        if (arena) {
            f(arena - base, arenaSize);
        }
        if (extra) {
            f(extra - base, extraSize);
        }
        if (heapReal) {
            for (const auto &r : realWatch) {
                f(r.first - base, r.second - r.first);
            }
        }
        else if (!heapBlocks.empty()) {
            f(heapBase - base, heapEnd - heapBase);
        }
    }

    void Pages(std::vector<u32> *out)
    {
        out->clear();
        ForWatched([&](DWORD off, DWORD len) {
            ULONG_PTR n = watchBuf.size();
            DWORD gran = 0;
            if (GetWriteWatch(0, img + off, len, watchBuf.data(), &n, &gran) != 0) {
                Fail("the write watch cannot be read");
                return;
            }
            for (ULONG_PTR i = 0; i < n; ++i) {
                out->push_back((reinterpret_cast<u32>(watchBuf[i]) - base) / kPage);
            }
        });
    }

    void ResetWatch()
    {
        ForWatched([&](DWORD off, DWORD len) { ResetWriteWatch(img + off, len); });
    }

    void RestorePages(const std::vector<u32> &pages)
    {
        for (u32 p : pages) {
            std::memcpy(img + p * kPage, Shad(p), kPage);
        }
    }

    // The heap objects in place: each pointer written and the value it must keep, and the first object (for the
    // test switch that changes it while ours' side runs).
    std::vector<std::pair<DWORD, DWORD>> heapCells;
    DWORD heapFirst = 0;

    // Takes the heap objects away: their blocks decommitted (a read there faults again), their pointers and counts no
    // longer part of the committed state (the next Reset puts the image's own back).
    void RemoveHeap()
    {
        for (const HeapBlock &b : heapBlocks) {
            VirtualFree(reinterpret_cast<void *>(static_cast<std::uintptr_t>(b.at)), b.size, MEM_DECOMMIT);
        }
        heapBlocks.clear();
        heapOverlay.clear();
        heapCells.clear();
        heapEnd = 0;
        heapFirst = 0;
        realMaps.clear();
        realWatch.clear();
        heapReal = false;
    }

    // Every pointer of the heap objects leads to its object, in the image and in the committed state.
    void CheckHeapCells(const Fn &f, const char *when)
    {
        for (const auto &c : heapCells) {
            u32 now = 0, kept = 0;
            std::memcpy(&now, img + (c.first - base), 4);
            std::memcpy(&kept, shadow + Soff(c.first), 4);
            if (now != c.second || kept != c.second) {
                Fail(std::string(f.reg->name) + ": the pointer at " + Hex(c.first) + " does not lead to its heap object (" +
                     when + ")");
                return;
            }
        }
    }

    // Puts f's heap objects of the phase's .heap in place (offline.h HeapFile): each of f's rows is the .heap's row of
    // the same shape, each cell's pointer in the snapshot must be the address of the .heap's block for it and its
    // count that block's elements; the blocks' pages committed at their own addresses (the rest of each page 0), the
    // bytes copied. The snapshot's pointers and counts stay as they are (kept through a generator's Reset as the
    // made-up objects' are).
    void PlaceRealHeap(Fn &f)
    {
        heapReal = true;
        if (!realProblem.empty()) {
            Fail(std::string(f.reg->name) + ": it is given heap objects, but " + realProblem);
            return;
        }
        // A run keeps only each .heap's table (the child's memory is mostly reserved, and the snapshots fill much of
        // the rest): its bytes are read again here, and must be the same file.
        HeapFile again;
        if (curHeap->bytes.empty()) {
            std::vector<u8> b;
            std::string why;
            if (!ReadFileBytes(curHeap->path, &b) || !ParseHeapFile(std::move(b), "", &again, &why) ||
                again.sha != curHeap->sha) {
                Fail("the snapshot's heap objects " + Narrow(curHeap->path) + " cannot be read again or changed");
                return;
            }
        }
        const HeapFile &hf = curHeap->bytes.empty() ? again : *curHeap;
        const auto read = [&](DWORD a) {
            u32 v = 0;
            std::memcpy(&v, img + (a - base), 4);
            return v;
        };
        const auto keep = [&](DWORD a, u32 v) {
            u8 b[4];
            std::memcpy(b, &v, 4);
            for (DWORD i = 0; i < 4; ++i) {
                heapOverlay.push_back({a + i, b[i]});
            }
        };
        std::vector<const HeapFileBlock *> use;
        long unkept = 0;
        for (const HeapObjects *h : f.heap) {
            int fr = -1;
            for (size_t r = 0; r < hf.rows.size(); ++r) {
                const HeapFileRow &w = hf.rows[r];
                if (w.kind == h->kind && w.cell == h->cell && w.cellStride == h->cellStride &&
                    w.cells == static_cast<DWORD>(h->cells) && w.countAt == h->countAt &&
                    w.countStride == h->countStride && w.each == h->each && w.maxCount == h->maxCount) {
                    fr = static_cast<int>(r);
                }
            }
            if (fr < 0) {
                Fail(std::string(f.reg->name) + ": the snapshot's .heap has no row " + h->kind + " at " + Hex(h->cell) +
                     " of the declared shape (it was written for other heap objects)");
                return;
            }
            std::vector<const HeapFileBlock *> byCell(static_cast<size_t>(h->cells), nullptr);
            for (const HeapFileBlock &b : hf.blocks) {
                if (b.row == static_cast<DWORD>(fr)) {
                    if (byCell[b.cell]) {
                        Fail(std::string(f.reg->name) + ": the snapshot's .heap has two objects for one pointer");
                        return;
                    }
                    byCell[b.cell] = &b;
                }
            }
            for (int k = 0; k < h->cells; ++k) {
                const DWORD cell = h->cell + h->cellStride * static_cast<DWORD>(k);
                const DWORD countAt = h->countAt ? h->countAt + h->countStride * static_cast<DWORD>(k) : 0;
                const u32 p = read(cell);
                const HeapFileBlock *b = byCell[static_cast<size_t>(k)];
                if (!p) {
                    if (b) {
                        Fail(std::string(f.reg->name) + ": the snapshot's .heap has an object for the pointer at " +
                             Hex(cell) + ", which is 0 in the snapshot (it goes with another snapshot)");
                        return;
                    }
                    continue;
                }
                if (!b || b->address != p) {
                    Fail(std::string(f.reg->name) + ": the pointer at " + Hex(cell) + " is not the one in the " +
                         "snapshot's .heap (it goes with another snapshot)");
                    return;
                }
                heapCells.push_back({cell, p});
                keep(cell, p);
                if (b->flags & 1) {
                    ++unkept; // nothing kept: a read there faults (or reads 0 on a page another object has)
                    continue;
                }
                const u32 n = countAt ? read(countAt) : 1;
                if (countAt) {
                    keep(countAt, n);
                }
                if (n > h->maxCount || static_cast<unsigned long long>(n) * h->each != b->length) {
                    Fail(std::string(f.reg->name) + ": the snapshot's .heap object at " + Hex(p) + " has " +
                         std::to_string(b->length) + " bytes, not the snapshot's count " + std::to_string(n) +
                         " times " + std::to_string(h->each));
                    return;
                }
                use.push_back(b);
            }
        }
        // Their pages, as runs of whole pages, each in a reserved range.
        std::vector<DWORD> pages;
        for (const HeapFileBlock *b : use) {
            for (unsigned long long q = b->address / kPage; q * kPage < static_cast<unsigned long long>(b->address) + b->length; ++q) {
                pages.push_back(static_cast<DWORD>(q));
            }
        }
        std::sort(pages.begin(), pages.end());
        pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
        DWORD soff = realOff;
        for (size_t i = 0; i < pages.size();) {
            size_t j = i + 1;
            while (j < pages.size() && pages[j] == pages[j - 1] + 1) {
                ++j;
            }
            const DWORD at = pages[i] * kPage, n = static_cast<DWORD>(j - i) * kPage;
            const std::pair<DWORD, DWORD> *range = nullptr;
            for (const auto &r : realRanges) {
                if (at >= r.first && at + n <= r.second) {
                    range = &r;
                }
            }
            if (!range || soff + n - realOff > realRoom) {
                Fail(std::string(f.reg->name) + ": the snapshot's heap objects at " + Hex(at) +
                     " are not in the memory reserved for them");
                return;
            }
            // The ranges were checked against the tool's memory when they were reserved; checked again here, before
            // anything is committed or copied: copying over the tool's own memory would break the tool itself.
            if (OverOwnMemory(at, at + n)) {
                Fail(std::string(f.reg->name) + ": the snapshot's heap objects at " + Hex(at) +
                     " would be copied over this tool's own memory");
                return;
            }
            if (!VirtualAlloc(reinterpret_cast<void *>(static_cast<std::uintptr_t>(at)), n, MEM_COMMIT, PAGE_READWRITE)) {
                Fail("the snapshot's heap objects at " + Hex(at) + " cannot be committed");
                return;
            }
            heapBlocks.push_back({at, n});
            realMaps.push_back({at, n, soff});
            soff += n;
            if (std::find(realWatch.begin(), realWatch.end(), *range) == realWatch.end()) {
                realWatch.push_back(*range);
            }
            i = j;
        }
        // The bytes, and how many pages are not wholly the objects' (the rest of such a page is 0, not the game's).
        std::vector<std::pair<DWORD, DWORD>> spans;
        for (const HeapFileBlock *b : use) {
            std::memcpy(reinterpret_cast<void *>(static_cast<std::uintptr_t>(b->address)), hf.bytes.data() + b->at,
                        b->length);
            if (b->length) {
                spans.push_back({b->address, b->address + b->length});
            }
            f.realBytes += b->length;
        }
        std::sort(spans.begin(), spans.end());
        long partial = 0;
        for (DWORD q : pages) {
            const unsigned long long lo = static_cast<unsigned long long>(q) * kPage, hi = lo + kPage;
            unsigned long long covered = 0, upTo = lo;
            for (const auto &sp : spans) {
                const unsigned long long a = std::max<unsigned long long>(sp.first, upTo), b = std::min<unsigned long long>(sp.second, hi);
                if (b > a) {
                    covered += b - a;
                    upTo = b;
                }
            }
            partial += covered < kPage;
        }
        for (const HeapFileBlock *b : use) {
            if (b->length) {
                heapFirst = b->address;
                if (heapFlipAt >= 0 && static_cast<unsigned long long>(heapFlipAt) >= b->length) {
                    Fail("the test switch's byte " + std::to_string(heapFlipAt) + " is not in the first heap object");
                }
                break;
            }
        }
        ++f.realPhases;
        f.realObjects += static_cast<long>(use.size());
        f.realPages += static_cast<long>(pages.size());
        f.realPartial += partial;
        f.realUnkept += unkept;
        for (const HeapBlock &b : heapBlocks) {
            std::memcpy(shadow + Soff(b.at), img + (b.at - base), b.size);
            std::memcpy(initial.data() + Soff(b.at), img + (b.at - base), b.size);
        }
        for (const OverlayByte &o : heapOverlay) {
            shadow[o.address - base] = o.value;
        }
        if (heapLoseCell && !heapCells.empty()) {
            // The test switch: the first pointer 0, in the image and the committed state alike.
            const DWORD cell = heapCells[0].first;
            u32 zero = 0;
            std::memcpy(img + (cell - base), &zero, 4);
            std::memcpy(shadow + (cell - base), &zero, 4);
            heapOverlay.erase(std::remove_if(heapOverlay.begin(), heapOverlay.end(),
                                             [&](const OverlayByte &o) { return o.address - cell < 4; }),
                              heapOverlay.end());
        }
        CheckHeapCells(f, "when they were put in place");
    }

    // Puts f's heap objects in place (offline.h HeapObjects) on the state as it is now: the exe's own data, or a
    // snapshot over it. What was in place before is taken away first.
    void PlaceHeap(Fn &f)
    {
        RemoveHeap();
        if (f.heap.empty()) {
            return;
        }
        if (curHeap) {
            PlaceRealHeap(f);
            return;
        }
        if (!heapBase) {
            Fail(std::string(f.reg->name) + ": it is given heap objects, but " +
                 (heapProblem.empty() ? std::string("the heap objects' memory is not reserved") : heapProblem));
            return;
        }
        const auto read = [&](DWORD a) {
            u32 v = 0;
            std::memcpy(&v, img + (a - base), 4);
            return v;
        };
        const auto put = [&](DWORD a, u32 v) {
            u8 b[4];
            std::memcpy(b, &v, 4);
            for (DWORD i = 0; i < 4; ++i) {
                img[a + i - base] = b[i];
                heapOverlay.push_back({a + i, b[i]});
            }
        };
        DWORD next = heapBase;
        // A block for bytes: its pages committed, a page left after it; the address where an object of those bytes
        // begins so that it ends with the block (0 when the memory is full).
        const auto block = [&](DWORD bytes) -> DWORD {
            const DWORD pages = (bytes + kPage - 1) / kPage;
            if (static_cast<unsigned long long>(next - heapBase) + (pages + 1ull) * kPage > kHeapSize) {
                Fail(std::string(f.reg->name) + ": its heap objects take more than the " + Hex(kHeapSize) +
                     " bytes of their memory");
                return 0;
            }
            const DWORD at = next;
            next = at + (pages + 1) * kPage;
            if (pages) {
                if (!VirtualAlloc(reinterpret_cast<void *>(static_cast<std::uintptr_t>(at)), pages * kPage, MEM_COMMIT,
                                  PAGE_READWRITE)) {
                    Fail("the heap objects' memory at " + Hex(at) + " cannot be committed");
                    return 0;
                }
                heapBlocks.push_back({at, pages * kPage});
            }
            return at + pages * kPage - bytes;
        };
        struct Obj {
            size_t row;
            int cell;
            DWORD count, at;
        };
        std::vector<Obj> objs;
        for (size_t i = 0; i < f.heap.size() && invalid.empty();) {
            const char *kind = f.heap[i]->kind;
            size_t j = i;
            while (j < f.heap.size() && std::strcmp(f.heap[j]->kind, kind) == 0) {
                ++j;
            }
            const size_t first = objs.size();
            // Which cells have an object and of how many elements: the layout on the exe's own data (the counts then
            // written), the snapshot's pointer and count on a snapshot.
            for (size_t r = i; r < j && invalid.empty(); ++r) {
                const HeapObjects &h = *f.heap[r];
                std::mt19937 rng(seed ^ Fnv(kind) ^ (static_cast<u32>(r - i + 1) * 0x85ebca6bu));
                for (int k = 0; k < h.cells; ++k) {
                    const DWORD cell = h.cell + h.cellStride * static_cast<DWORD>(k);
                    const DWORD countAt = h.countAt ? h.countAt + h.countStride * static_cast<DWORD>(k) : 0;
                    bool present = false;
                    DWORD n = 0;
                    if (snapshot || heapAsSnapshot) {
                        present = read(cell) != 0;
                        n = present ? (countAt ? read(countAt) : 1) : 0;
                    }
                    else {
                        n = h.layout(rng, k);
                        present = n != 0;
                        if (countAt && read(countAt) != n) {
                            put(countAt, n);
                        }
                    }
                    if (n > h.maxCount) {
                        Fail(std::string(f.reg->name) + ": the heap object of the pointer at " + Hex(cell) + " has " +
                             std::to_string(n) + " elements, more than the " + std::to_string(h.maxCount) +
                             " declared");
                        break;
                    }
                    if (present) {
                        objs.push_back({r, k, n, 0});
                    }
                }
            }
            // Their places: a packed row's objects together, any other each on its own pages.
            for (size_t r = i; r < j && invalid.empty(); ++r) {
                const HeapObjects &h = *f.heap[r];
                if (h.packed) {
                    DWORD n = 0;
                    for (size_t o = first; o < objs.size(); ++o) {
                        n += objs[o].row == r;
                    }
                    DWORD at = n ? block(n * h.each) : 0;
                    for (size_t o = first; o < objs.size() && at; ++o) {
                        if (objs[o].row == r) {
                            objs[o].at = at;
                            at += h.each;
                        }
                    }
                }
                else {
                    for (size_t o = first; o < objs.size() && invalid.empty(); ++o) {
                        if (objs[o].row == r) {
                            objs[o].at = block(objs[o].count * h.each);
                        }
                    }
                }
            }
            if (!invalid.empty()) {
                break;
            }
            for (size_t o = first; o < objs.size(); ++o) {
                const HeapObjects &h = *f.heap[objs[o].row];
                const DWORD cell = h.cell + h.cellStride * static_cast<DWORD>(objs[o].cell);
                put(cell, objs[o].at);
                heapCells.push_back({cell, objs[o].at});
            }
            // The contents, once every pointer and count of the kind is in place.
            for (size_t o = first; o < objs.size(); ++o) {
                const HeapObjects &h = *f.heap[objs[o].row];
                std::mt19937 rng(seed ^ Fnv(kind) ^ (static_cast<u32>(objs[o].row - i + 1) * 0x85ebca6bu) ^
                                 (static_cast<u32>(objs[o].cell) * 0x9e3779b9u));
                h.fill(rng, objs[o].cell, reinterpret_cast<unsigned char *>(static_cast<std::uintptr_t>(objs[o].at)),
                       objs[o].count, h.each);
                f.heapBytes += static_cast<unsigned long long>(objs[o].count) * h.each;
            }
            i = j;
        }
        heapEnd = next;
        f.heapObjects += static_cast<long>(objs.size());
        for (const Obj &o : objs) {
            if (o.count) {
                heapFirst = o.at;
                if (heapFlipAt >= 0 && static_cast<unsigned long long>(heapFlipAt) >=
                                           static_cast<unsigned long long>(o.count) * f.heap[o.row]->each) {
                    Fail("the test switch's byte " + std::to_string(heapFlipAt) + " is not in the first heap object");
                }
                break;
            }
        }
        // The objects and the pointers and counts are the committed state (and the objects the loaded one, so that a
        // generator's Reset keeps them).
        for (const HeapBlock &b : heapBlocks) {
            std::memcpy(shadow + Soff(b.at), img + (b.at - base), b.size);
            std::memcpy(initial.data() + Soff(b.at), img + (b.at - base), b.size);
        }
        for (const OverlayByte &o : heapOverlay) {
            shadow[o.address - base] = o.value;
        }
        if (heapLoseCell && !heapCells.empty()) {
            // The test switch: the first pointer back as it was, in the image and the committed state alike.
            const DWORD cell = heapCells[0].first;
            u32 zero = 0;
            std::memcpy(img + (cell - base), &zero, 4);
            std::memcpy(shadow + (cell - base), &zero, 4);
            heapOverlay.erase(std::remove_if(heapOverlay.begin(), heapOverlay.end(),
                                             [&](const OverlayByte &o) { return o.address - cell < 4; }),
                              heapOverlay.end());
        }
        CheckHeapCells(f, "when they were put in place");
    }

    // The first written page of the heap objects' memory (0: none).
    DWORD HeapWritten(const std::vector<u32> &pages) const
    {
        for (u32 p : pages) {
            if (InHeap(base + p * kPage)) {
                return base + p * kPage;
            }
        }
        return 0;
    }

    void RunSide(DWORD target, const Input &in, Side *side, bool ours, std::vector<long> *perCall, long *oor)
    {
        const Convention &cv = cur->reg->convention;
        CallBlock &c = g_offlineCall;
        std::memset(&c, 0, sizeof(c));
        c.target = target;
        c.nargs = static_cast<DWORD>(cv.args);
        for (int i = 0; i < cv.args && i < kMaxArgs; ++i) {
            c.args[i] = static_cast<DWORD>(in.args[i]);
        }
        // eax and edx come in different from one input to the next (the same in both sides, taken from the input), so
        // that an original which leaves one of them as it came is compared against ours doing the same
        // (EntryRegisters), not against a constant ours could return by chance.
        std::uint32_t mix = 0x811c9dc5u ^ in.self;
        for (int i = 0; i < cv.args && i < kMaxArgs; ++i) {
            mix = (mix ^ static_cast<std::uint32_t>(in.args[i])) * 0x01000193u;
        }
        c.eaxIn = 0xa5a5a5a5u ^ mix;
        c.ecxIn = cv.conv == Conv::kThiscall ? in.self : 0xc1c1c1c1u;
        c.edxIn = 0xd2d2d2d2u ^ (mix * 0x9e3779b9u);
        c.flagsIn = 0x246;
        c.ebxIn = 0xb3b3b3b3u;
        c.esiIn = 0x51515151u;
        c.ediIn = 0xd1d1d1d1u;
        c.ebpIn = 0xbebebebeu;
        c.outcome = kNormal;
        g_fault = {};
        BranchCounters bc{};
        if (ours && !allOurs) {
            // (In the pass where every registration is ours, an inner one's marks would be counted as this
            // function's: that pass counts no marks.)
            std::fill(perCall->begin(), perCall->end(), 0);
            bc = {perCall->data(), static_cast<int>(perCall->size()), oor};
            t_branches = &bc;
        }
        // Each side starts with nothing allocated and nothing recorded; in the pass where everything is ours, the
        // game's address of every registration leads to our implementation while ours runs.
        g_heap.next = g_heap.low + (ours && skewAllocation ? 32u : 0u);
        g_heap.n = 0;
        g_fx.depth = 0;
        g_fx.entered = 0;
        g_fx.overflow = false;
        g_fx.outside = 0;
        g_fx.samePages = 0;
        g_fx.effectBytes = 0;
        g_fx.outer = -1;
        g_fx.outerEntry = 0;
        for (size_t i = 0; i < g_stackAddresses.size(); ++i) {
            g_fx.leftAt[i] = {};
            g_fx.leftAt[i].last = DwordAt(g_stackAddresses[i].address);
        }
        g_fx.pageCount = 0;
        g_fx.refCount = 0;
        fxSelf = this;
        g_fxStretch = g_fx.on ? &FxStretchOf : nullptr;
        side->log.n = 0;
        side->log.dropped = 0;
        g_log = &side->log;
        g_coverHits.clear();
        g_ledToOurs = 0;
        long otherBefore[kMaxHooks] = {};
        for (size_t i = 0; i < hooks.size(); ++i) {
            g_hookEntered[i] = 0;
            otherBefore[i] = hooks[i].otherWay();
        }
        if (ours && allOurs && !noLeadToOurs) {
            for (size_t i = 0; i < g_patches.size(); ++i) {
                if (g_patches[i].ours) {
                    g_patchTarget[i] = const_cast<void *>(g_patches[i].ours);
                }
            }
        }
        // The time limit. Ours is given four times what the original took on top of it: an original that needed
        // nearly the whole limit must not make ours "stuck" for being a little slower.
        InterlockedExchange(&g_callLimitMs, static_cast<LONG>(g_timeoutMs) + (ours ? 4 * originalMs : 0));
        // A larger run: what the original reaches past the game's records (nothing of the tool's touches those pages
        // while they are guarded).
        const bool armPast = larger && !ours && !g_pastPages.empty();
        if (armPast && !ArmPast()) {
            Fail("the pages past the game's records cannot be guarded");
        }
        ResetWatch();
        const LONGLONG began = Now();
        InterlockedExchange64(&g_callStart, began);
        InterlockedIncrement(&g_callSeq);
        const EntryRegs entry{c.eaxIn, c.ecxIn, c.edxIn};
        t_entry = ours ? &entry : nullptr;
        OfflineCall();
        side->pastHit = armPast ? g_pastHit : 0;
        if (!ours) {
            originalMs = static_cast<LONG>((Now() - began) * 1000 / Freq());
        }
        t_entry = nullptr;
        t_branches = nullptr;
        g_log = nullptr;
        for (size_t i = 0; i < g_patches.size(); ++i) {
            g_patchTarget[i] = g_patches[i].Onward();
        }
        for (size_t i = 0; i < hooks.size(); ++i) {
            side->hookEntered[i] = g_hookEntered[i];
            side->hookOther[i] = hooks[i].otherWay() - otherBefore[i];
        }
        side->call = c;
        side->fault = g_fault;
        side->blockCount = g_heap.n;
        std::memcpy(side->blocks, g_heap.blocks, sizeof(Buffer) * static_cast<size_t>(g_heap.n));
        side->fx = g_fx.on && g_fx.entered > 0;
        if (side->fx) {
            // The last stretch: the callee's own when the call ended inside it (a fault, an import, the time limit).
            FxStretch(g_fx.depth > 0);
            side->pages.assign(g_fx.pages, g_fx.pages + g_fx.pageCount);
            std::sort(side->pages.begin(), side->pages.end());
            side->fxOutside = g_fx.outside;
            side->fxSamePages = g_fx.samePages;
            side->fxEffectBytes = g_fx.effectBytes;
            side->fxEntered = g_fx.entered;
            std::copy(g_fx.leftAt, g_fx.leftAt + kMaxStackAddresses, side->fxLeft);
            side->fxOuterEntry = g_fx.outerEntry;
            if (g_fx.overflow) {
                Fail(std::string(cur->reg->name) + ": more Effect callees inside one another, or more pages written "
                     "around them, than the tool follows");
            }
            if (c.outcome == kNormal && g_fx.depth > 0) {
                // It left without its return (which is how its end is caught): what the function wrote afterwards was
                // counted as the callee's, so nothing of this call can be judged.
                Fail(std::string(cur->reg->name) + ": an Effect callee was left without its return");
            }
        }
        else {
            Pages(&side->pages);
        }
        if (armPast) {
            DisarmPast();
        }
        g_fxStretch = nullptr;
    }

    // --- Effect callees: the stretches of a side (Fx)
    static inline Session *fxSelf = nullptr;
    std::vector<u32> fxPages;
    static void FxStretchOf(bool effect)
    {
        fxSelf->FxStretch(effect);
    }
    // (During the call the side's blocks are still the allocation model's own.)
    bool InDeclaredNow(DWORD a) const
    {
        if (InDeclared(a)) {
            return true;
        }
        for (int i = 0; i < g_heap.n; ++i) {
            if (a >= g_heap.blocks[i].address && a - g_heap.blocks[i].address < g_heap.blocks[i].size) {
                return true;
            }
        }
        return false;
    }
    bool PageHasDeclaredNow(u32 p) const
    {
        if (PageHasDeclared(p)) {
            return true;
        }
        const DWORD lo = base + p * kPage, hi = lo + kPage;
        for (int i = 0; i < g_heap.n; ++i) {
            if (g_heap.blocks[i].address < hi && g_heap.blocks[i].address + g_heap.blocks[i].size > lo) {
                return true;
            }
        }
        return false;
    }
    // The pages written since the last stretch ended. The function's own stretch: every byte changed must be
    // declared, and no page written is wholly undeclared (as OutsideDeclared, against the pages as the last Effect
    // callee left them). An Effect callee's stretch: the bytes it changed outside the declared memory are counted,
    // and the pages as it left them are what the next stretch is judged against.
    void FxStretch(bool effect)
    {
        Pages(&fxPages); // (reserved before the run: no allocation here)
        for (u32 p : fxPages) {
            bool known = false;
            for (size_t i = 0; i < g_fx.pageCount && !known; ++i) {
                known = g_fx.pages[i] == p;
            }
            if (!known) {
                if (g_fx.pageCount < kFxMaxPages) {
                    g_fx.pages[g_fx.pageCount++] = p;
                }
                else {
                    g_fx.overflow = true;
                }
            }
            int slot = -1;
            for (int i = 0; i < g_fx.refCount; ++i) {
                if (g_fx.refPage[i] == p) {
                    slot = i;
                }
            }
            const u8 *now = img + p * kPage;
            const u8 *was = slot >= 0 ? g_fx.ref + static_cast<size_t>(slot) * kPage : Shad(p);
            if (!effect) {
                if (std::memcmp(now, was, kPage) == 0) {
                    ++g_fx.samePages;
                    if (!PageHasDeclaredNow(p) && !g_fx.outside) {
                        g_fx.outside = base + p * kPage;
                    }
                    continue;
                }
                for (DWORD k = 0; k < kPage && !g_fx.outside; ++k) {
                    if (now[k] != was[k] && !InDeclaredNow(base + p * kPage + k)) {
                        g_fx.outside = base + p * kPage + k;
                    }
                }
                continue;
            }
            for (DWORD k = 0; k < kPage; ++k) {
                g_fx.effectBytes += now[k] != was[k] && !InDeclaredNow(base + p * kPage + k);
            }
            if (slot < 0 && g_fx.refCount < kFxMaxRef) {
                slot = g_fx.refCount++;
                g_fx.refPage[slot] = p;
            }
            if (slot < 0) {
                g_fx.overflow = true;
                continue;
            }
            std::memcpy(g_fx.ref + static_cast<size_t>(slot) * kPage, now, kPage);
        }
        for (size_t i = 0; i < g_stackAddresses.size(); ++i) {
            LeftAddress &l = g_fx.leftAt[i];
            const u32 now = DwordAt(g_stackAddresses[i].address);
            if (now != l.last) {
                l.last = now;
                l.patch = effect ? g_fx.outer : -1;
                l.entry = effect ? g_fx.outerEntry : 0;
            }
        }
        ResetWatch();
    }

    u32 DwordAt(DWORD address) const
    {
        u32 v = 0;
        std::memcpy(&v, img + (address - base), 4);
        return v;
    }
    // A value in the frame of a callee entered with the stack pointer entry, or below it.
    static bool InOwnFrame(u32 value, u32 entry)
    {
        return value >= g_stackLow && value < entry;
    }
    // The entry of the game's StackAddress list whose dword holds the byte at a and counts as the same although it
    // differs (every condition of StackAddress); -1 when there is none.
    int AllowedStackAddress(DWORD a, const Side &so, const Side &sn) const
    {
        if (cur->reg->impl.kind != Kind::kOnce) {
            return -1;
        }
        if (!so.fx || !sn.fx) {
            return -1; // (fxLeft is then an earlier call's)
        }
        if (so.call.outcome != kNormal || sn.call.outcome != kNormal) {
            return -1;
        }
        for (size_t i = 0; i < g_stackAddresses.size(); ++i) {
            const StackAddress &s = g_stackAddresses[i];
            if (a < s.address || a - s.address >= 4) {
                continue;
            }
            const LeftAddress &o = so.fxLeft[i], &n = sn.fxLeft[i];
            const bool callee = o.patch >= 0 && o.patch == n.patch &&
                                g_patches[static_cast<size_t>(o.patch)].name == s.effect;
            if (callee && InOwnFrame(o.last, o.entry) && InOwnFrame(n.last, n.entry) &&
                o.last - o.entry == n.last - n.entry) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    // Memory that is the call's own besides the registration's: what the input handed in, and what the allocation
    // model gave this side during the call.
    const Input *curInput = nullptr;
    const Side *curSide = nullptr;
    LONG originalMs = 0; // how long the original took on the running input
    bool InExtra(DWORD a) const
    {
        for (int i = 0; curInput && i < curInput->bufferCount; ++i) {
            if (a >= curInput->buffers[i].address && a - curInput->buffers[i].address < curInput->buffers[i].size) {
                return true;
            }
        }
        for (int i = 0; curSide && i < curSide->blockCount; ++i) {
            if (a >= curSide->blocks[i].address && a - curSide->blocks[i].address < curSide->blocks[i].size) {
                return true;
            }
        }
        return false;
    }
    bool PageHasExtra(u32 p) const
    {
        const DWORD lo = base + p * kPage, hi = lo + kPage;
        for (int i = 0; curInput && i < curInput->bufferCount; ++i) {
            if (curInput->buffers[i].address < hi && curInput->buffers[i].address + curInput->buffers[i].size > lo) {
                return true;
            }
        }
        for (int i = 0; curSide && i < curSide->blockCount; ++i) {
            if (curSide->blocks[i].address < hi && curSide->blocks[i].address + curSide->blocks[i].size > lo) {
                return true;
            }
        }
        return false;
    }

    // The declared regions as they lie in this run (moved for the larger layout): one place for all that ask, so that a
    // page taken as a whole and a byte asked by itself cannot go by different ones.
    std::pair<const Region *, int> DeclaredWrites() const
    {
        const Implementation &im = cur->reg->impl;
        return cur->placedOn ? std::pair<const Region *, int>(cur->placed.data(), static_cast<int>(cur->placed.size()))
                             : std::pair<const Region *, int>(im.writes, im.writeCount);
    }

    bool InDeclared(DWORD a) const
    {
        if (InExtra(a)) {
            return true;
        }
        const auto [ws, wn] = DeclaredWrites();
        for (int i = 0; i < wn; ++i) {
            if (RegionHasByte(ws[i], a)) {
                return true;
            }
        }
        return false;
    }

    // One declared region, caller buffer or block of this side's has the whole page: then InDeclared is true for each
    // of its bytes. (False says nothing: the bytes are asked one by one.)
    bool PageInOneDeclared(u32 p) const
    {
        const DWORD at = base + p * kPage;
        for (int i = 0; curInput && i < curInput->bufferCount; ++i) {
            if (RegionHasPage({curInput->buffers[i].address, curInput->buffers[i].size}, at)) {
                return true;
            }
        }
        for (int i = 0; curSide && i < curSide->blockCount; ++i) {
            if (RegionHasPage({curSide->blocks[i].address, curSide->blocks[i].size}, at)) {
                return true;
            }
        }
        const auto [ws, wn] = DeclaredWrites();
        for (int i = 0; i < wn; ++i) {
            if (RegionHasPage(ws[i], at)) {
                return true;
            }
        }
        return false;
    }

    bool PageHasDeclared(u32 p) const
    {
        if (PageHasExtra(p)) {
            return true;
        }
        const auto [ws, wn] = DeclaredWrites();
        const DWORD lo = base + p * kPage, hi = lo + kPage;
        for (int i = 0; i < wn; ++i) {
            const Region &r = ws[i];
            for (DWORD k = 0; k < r.count; ++k) {
                const DWORD a = r.address + k * r.stride;
                if (a < hi && a + r.size > lo) {
                    return true;
                }
                if (a >= hi) {
                    break;
                }
            }
        }
        return false;
    }

    // Every byte a side changed in its pages is declared, and no page it wrote is wholly undeclared; returns the first
    // address that is not (0: none).
    DWORD OutsideDeclared(const std::vector<u32> &pages, const u8 *const *contents, long *samePages)
    {
        const bool pure = cur->reg->impl.kind == Kind::kPure;
        DWORD first = 0;
        for (size_t i = 0; i < pages.size(); ++i) {
            const u32 p = pages[i];
            const u8 *now = contents[i], *was = Shad(p);
            const bool same = std::memcmp(now, was, kPage) == 0;
            if (same) {
                ++*samePages;
            }
            if (pure) {
                if (!first) {
                    first = base + p * kPage;
                    if (!same) {
                        for (DWORD k = 0; k < kPage; ++k) {
                            if (now[k] != was[k]) {
                                first += k;
                                break;
                            }
                        }
                    }
                }
                continue;
            }
            if (same) {
                if (!PageHasDeclared(p) && !first) {
                    first = base + p * kPage;
                }
                continue;
            }
            if (PageInOneDeclared(p)) {
                continue; // (a function that fills a large table would have thousands of bytes asked for nothing)
            }
            for (DWORD k = 0; k < kPage; ++k) {
                if (now[k] != was[k] && !InDeclared(base + p * kPage + k)) {
                    if (!first) {
                        first = base + p * kPage + k;
                    }
                    break;
                }
            }
        }
        return first;
    }

    static std::string OutcomeText(const Side &s)
    {
        char b[160];
        switch (s.call.outcome) {
        case kNormal:
            std::snprintf(b, sizeof(b), "eax %08lx edx %08lx", s.call.eaxOut, s.call.edxOut);
            break;
        case kFault:
            if (s.fault.code == EXCEPTION_ACCESS_VIOLATION) {
                std::snprintf(b, sizeof(b), "fault (%s %08lx at eip %08lx)",
                              s.fault.access == 0 ? "read" : s.fault.access == 1 ? "write" : "execute",
                              s.fault.address, s.fault.eip);
            }
            else {
                std::snprintf(b, sizeof(b), "exception %08lx at eip %08lx", s.fault.code, s.fault.eip);
            }
            break;
        case kTimeout:
            std::snprintf(b, sizeof(b), "stuck (time limit)");
            break;
        default:
            std::snprintf(b, sizeof(b), "import slot %lu", s.call.importSlot);
            break;
        }
        return b;
    }

    std::string ConventionError(const Side &s) const
    {
        const Convention &cv = cur->reg->convention;
        const DWORD expect = s.call.espBefore + (cv.conv == Conv::kCdecl ? 0u : 4u * static_cast<DWORD>(cv.args));
        if (s.call.espOut != expect) {
            return "esp after the call " + Hex(s.call.espOut - s.call.espBefore) + " from the arguments";
        }
        if (s.call.ebxOut != s.call.ebxIn || s.call.esiOut != s.call.esiIn || s.call.ediOut != s.call.ediIn ||
            s.call.ebpOut != s.call.ebpIn) {
            return "a register the callee must keep (ebx, esi, edi, ebp) changed";
        }
        return "";
    }

    // A try-out only (--try-out; its result is no evidence): whether this pass of a named function needs no more
    // inputs. Its own pass: a difference is there. The pass with every registration ours: a call was compared, and one
    // of its callees was entered as ours; until then it goes on, to the last input when that never comes, because the
    // verdict is then INVALID and not a difference found. Nothing is excused for having stopped early: what Decide
    // refuses about a function (compared 0 times, stuck too often) is not so at the time it stops.
    bool TryOutDone(const Fn &f, bool everyOurs) const
    {
        if (!f.tryOut || f.st.differences == 0 || f.st.compared == 0 || f.st.voided * 100 > f.st.calls) {
            return false;
        }
        return !everyOurs || (f.all.compared > 0 && f.all.voided * 100 <= f.all.calls &&
                              (!f.oursCallee || f.all.ledToOurs > 0));
    }

    Stats &CurStats()
    {
        return endPass ? (allOurs ? cur->endsAll : cur->ends) : (allOurs ? cur->all : cur->st);
    }

    std::string EventText(const Event &e) const
    {
        std::string t = e.kind == 0 ? (e.id < g_patches.size() ? g_patches[e.id].name : "?")
                                    : (e.id < g_imports.size() ? g_imports[e.id].name : "?");
        t += "(";
        for (int i = 0; i < e.count; ++i) {
            t += (i ? ", " : "") + std::to_string(static_cast<s32>(e.args[i]));
        }
        return t + ")";
    }

    // Whether two entries of the same callee whose arguments differ count as the same: every argument that differs is
    // the address of a caller buffer (every condition of BufferArg).
    bool SameButFrame(const Event &a, const Event &b, const CallBlock &ca, const CallBlock &cb) const
    {
        if (a.kind != 0 || a.id >= g_patches.size()) {
            return false;
        }
        const Patch &p = g_patches[a.id];
        if (p.effect || p.args < 0) {
            return false;
        }
        // (this, when recorded, comes after them.)
        const int stack = std::min(p.args, static_cast<int>(a.count) - (p.thiscall ? 1 : 0));
        const auto size = [&](int i) { return i < stack ? BufferBytes(p, i, a.args) : p.thisBuffer; };
        for (int i = 0; i < stack; ++i) {
            if (BufferBytes(p, i, a.args) != BufferBytes(p, i, b.args)) {
                return false;
            }
        }
        for (int i = 0; i < a.count; ++i) {
            if (a.args[i] == b.args[i]) {
                continue;
            }
            if (!size(i) || !InCallFrame(a.args[i], size(i), a.top, ca) ||
                !InCallFrame(b.args[i], size(i), b.top, cb)) {
                return false;
            }
        }
        for (int i = 0; i < a.count; ++i) {
            for (int k = i + 1; size(i) && k < a.count; ++k) {
                const auto apart = [&](const Event &e) {
                    return e.args[i] + size(i) <= e.args[k] || e.args[k] + size(k) <= e.args[i];
                };
                if (size(k) && !(apart(a) && apart(b)) && a.args[k] - a.args[i] != b.args[k] - b.args[i]) {
                    return false;
                }
            }
        }
        return a.held == b.held && a.heldThis == b.heldThis;
    }

    // "" when the two sides entered the same callees and reached the same imports, in the same order with the same
    // arguments; otherwise what differs first. framed: the callees of the entries that count as the same by
    // SameButFrame.
    std::string EventsDiffer(const Side &so, const Side &sn, std::vector<u16> *framed) const
    {
        const EventLog &o = so.log, &n = sn.log;
        const size_t common = std::min(o.n, n.n);
        for (size_t i = 0; i < common; ++i) {
            const Event &a = o.e[i], &b = n.e[i];
            const bool same = a.kind == b.kind && a.id == b.id && a.count == b.count;
            const bool sameArgs = same && std::memcmp(a.args, b.args, sizeof(u32) * a.count) == 0;
            // (The copies this points to may lie at the same place by chance: what is in them is compared all the same.)
            if (sameArgs && (a.kind != 0 || a.heldThis == b.heldThis)) {
                continue;
            }
            if (same && SameButFrame(a, b, so.call, sn.call)) {
                framed->push_back(a.id);
            }
            else {
                return "call " + std::to_string(i + 1) + ": the original " + EventText(a) + ", ours " + EventText(b) +
                       (sameArgs ? ", something else in the object this points to" : "");
            }
        }
        if (o.n != n.n || o.dropped != n.dropped) {
            std::string t = "the original made " + std::to_string(o.n + o.dropped) + " call(s), ours " +
                            std::to_string(n.n + n.dropped);
            if (o.n != n.n) {
                const EventLog &more = o.n > n.n ? o : n;
                t += std::string("; the first one only ") + (o.n > n.n ? "the original" : "ours") + " made: " +
                     EventText(more.e[common]);
            }
            return t;
        }
        return "";
    }

    void Record(const Input &in, const char *what, const Side &so, const Side &sn, DWORD addr)
    {
        Stats &st = CurStats();
        ++st.differences;
        if (st.diffsByPhase.size() <= static_cast<size_t>(phaseIndex)) {
            st.diffsByPhase.resize(static_cast<size_t>(phaseIndex) + 1, 0);
        }
        ++st.diffsByPhase[static_cast<size_t>(phaseIndex)];
        if (st.diffs.size() >= static_cast<size_t>(kKeepDiffs)) {
            return;
        }
        std::string t = std::string(what) + ": args";
        for (int i = 0; i < cur->reg->convention.args; ++i) {
            t += " " + std::to_string(in.args[i]);
        }
        if (cur->reg->convention.conv == Conv::kThiscall) {
            t += " this " + Hex(in.self);
        }
        t += std::string(in.inDomain ? " (in the domain)" : " (outside the domain)");
        t += "; original " + OutcomeText(so) + ", ours " + OutcomeText(sn);
        if (addr) {
            t += "; first different byte " + Hex(addr);
        }
        t += "; " + phase + (allOurs ? ", every registration ours" : "") +
             (endPass ? ", the game's end values" : "") + ", seed " + std::to_string(seed) +
             ", input " + std::to_string(seq - 1);
        st.diffs.push_back({t});
    }

    void SaveSnapshot()
    {
        // The image's state right before the call, as a snapshot file of the whole image (magic, input number, base,
        // size, then the bytes).
        HANDLE h = CreateFileW(reproSave.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            notes.push_back("the state could not be saved");
            return;
        }
        const u32 head[4] = {0x504e5354u, static_cast<u32>(seq), base, size};
        DWORD w = 0;
        WriteFile(h, head, sizeof(head), &w, nullptr);
        WriteFile(h, img, size, &w, nullptr);
        CloseHandle(h);
        notes.push_back("the state before the call was saved");
    }

    // --- a larger run (offline.h Larger)

    // The game's memory through the image, and through the committed state, for the renumbering.
    static inline Session *largerSelf = nullptr;
    static unsigned char *ImageAt(DWORD a)
    {
        return largerSelf->img + (a - largerSelf->base);
    }
    static unsigned char *ShadowAt(DWORD a)
    {
        return largerSelf->shadow + (a - largerSelf->base);
    }
    void RenumberBoth()
    {
        if (!renumber) {
            return;
        }
        largerSelf = this;
        renumber(&ImageAt);
        renumber(&ShadowAt);
        largerSelf = nullptr;
    }
    // The first byte of the pages that is in the old place of a moved table and is not as it was loaded (the
    // pattern); 0: none. contents: each page's bytes (nullptr: the image's).
    DWORD OldPlaceChanged(const std::vector<u32> &pages, const u8 *const *contents) const
    {
        for (size_t i = 0; i < pages.size(); ++i) {
            const DWORD lo = base + pages[i] * kPage, hi = lo + kPage;
            const u8 *now = contents ? contents[i] : img + pages[i] * kPage;
            for (const auto &m : oldPlaces) {
                const DWORD from = std::max(lo, m.first), to = std::min(hi, m.second);
                for (DWORD a = from; a < to; ++a) {
                    if (now[a - lo] != initial[a - base]) {
                        return a;
                    }
                }
            }
        }
        return 0;
    }

    // One comparison. In a larger run: the generator's state as it committed it, renumbered (image and committed state
    // alike), the record numbers among the arguments moved the same way; renumbered back afterwards.
    bool Compare(const Input &in)
    {
        if (TryOutDone(*cur, allOurs)) {
            return false;
        }
        if (!larger) {
            return CompareOne(in);
        }
        if (!invalid.empty() || reproDone) {
            return false;
        }
        static std::vector<u32> written;
        Pages(&written);
        for (u32 p : written) {
            if (std::memcmp(img + p * kPage, Shad(p), kPage) != 0) {
                Fail("a generator changed the image without committing it (page " + Hex(base + p * kPage) + ")");
                return false;
            }
        }
        if (const DWORD a = OldPlaceChanged(written, nullptr)) {
            Fail(std::string(cur->reg->name) + ": the old place of a moved table changed before a call (at " + Hex(a) +
                 "): a generator wrote it");
            return false;
        }
        curPast = false;
        if (in.asItIs) {
            return CompareOne(in);
        }
        Input moved = in;
        for (const LargerArg &l : cur->largerArgs) {
            if (l.arg < 0) {
                continue; // (a row without an argument: the function reaches the records through the state)
            }
            s32 &v = moved.args[l.arg];
            v = v >= 1 && v < l.count ? v + l.shift : v > l.shift && v < l.shift + l.count ? v - l.shift : v;
            curPast = curPast || v >= l.count;
        }
        RenumberBoth();
        const bool ok = CompareOne(moved);
        RenumberBoth();
        curPast = false;
        return ok;
    }

    bool CompareOne(const Input &in)
    {
        if (!invalid.empty() || reproDone) {
            return false;
        }
        Stats &st = CurStats();
        newMarks = 0;
        if (stopAfter > 0 && st.differences >= stopAfter) {
            return false;
        }
        const long mySeq = seq++;
        const bool repro = !reproName.empty();
        if (repro && (allOurs || reproName != cur->reg->name || reproPhase != phaseIndex || reproSeq != mySeq)) {
            return true;
        }
        if (repro && !reproSave.empty()) {
            SaveSnapshot();
        }
        // Every page written since the last call (by the generator, or by the putting back) is the committed state:
        // otherwise the original would start from a state ours does not see.
        static std::vector<u32> pending;
        Pages(&pending);
        for (u32 p : pending) {
            if (std::memcmp(img + p * kPage, Shad(p), kPage) != 0) {
                Fail("a generator changed the image without committing it (page " + Hex(base + p * kPage) + ")");
                return false;
            }
        }
        // This on one of the declared objects; each caller buffer handed in where the tool put it.
        if (HasThisSlot(*cur) && ObjectNumber(*cur, in.self) < 0) {
            Fail(std::string(cur->reg->name) + ": an input's this " + Hex(in.self) + " is on none of its declared objects");
            return false;
        }
        // An argument given as an entry: in the domain, 0 (when allowed) or an entry.
        for (int a = 0; in.inDomain && a < cur->reg->convention.args && a < kMaxArgs; ++a) {
            if (cur->entries[a] && EntryNumber(*cur->entries[a], in.args[a]) == kNoEntry) {
                Fail(std::string(cur->reg->name) + ": an input in the domain gives argument " + std::to_string(a + 1) +
                     " " + Hex(static_cast<DWORD>(in.args[a])) + ", which is neither 0 nor one of its declared entries");
                return false;
            }
        }
        // An argument with a declared range: inside it, in the domain or not (the declaration says the game gives
        // nothing else, so a generator that does disagrees with it).
        if (const char *why = OutsideDeclaredRange(*cur, in, endPass)) {
            Fail(std::string(cur->reg->name) + ": " + why);
            return false;
        }
        for (size_t i = 0; i < cur->buffers.size(); ++i) {
            const BufferArg &b = cur->buffers[i];
            const DWORD at = cur->bufferAt[i];
            const DWORD given = b.arg < 0 ? in.self : static_cast<DWORD>(in.args[b.arg]);
            bool handed = false;
            for (int k = 0; k < in.bufferCount; ++k) {
                handed = handed || (in.buffers[k].address == at && in.buffers[k].size == b.size);
            }
            if (!at || given != at || !handed) {
                Fail(std::string(cur->reg->name) + ": an input does not hand in its caller buffer " +
                     (b.arg < 0 ? std::string("this") : "argument " + std::to_string(b.arg + 1)) +
                     " (Feed::Buffers)");
                return false;
            }
        }
        ++st.calls;
        if (losePatchAt && !allOurs && !endPass && st.calls == losePatchAt) {
            // The test switch: the entry patches in the image are gone from here on, from the image and from the
            // committed state alike (so that nothing but the check of the patches can see it).
            for (const OverlayByte &o : overlay) {
                img[o.address - base] = initial[o.address - base];
                shadow[o.address - base] = initial[o.address - base];
            }
            FlushInstructionCache(GetCurrentProcess(), img, size);
        }
        static Side so, sn;
        so.log.Size(g_maxEvents);
        sn.log.Size(g_maxEvents);
        const int nm = cur->reg->branches.count;
        static std::vector<long> perCall;
        perCall.assign(static_cast<size_t>(nm), 0);
        long oor = 0;
        curInput = &in;
        // The original: at its address; when its entry is patched (for the other functions' calls of it), past the
        // patch, so that nothing of ours runs on the stack the original is about to use. A hooked function compared
        // with itself is entered at its address by both sides alike (and so counted as led through its hook).
        const Patch *own = cur->ownPatch >= 0 ? &g_patches[static_cast<size_t>(cur->ownPatch)] : nullptr;
        const DWORD original = own && own->hook < 0 ? reinterpret_cast<DWORD>(own->trampoline) : cur->reg->address;
        RunSide(original, in, &so, false, nullptr, nullptr);
        for (size_t i = 0; i < so.log.n; ++i) {
            if (so.log.e[i].kind == 1 && so.log.e[i].id < importReached.size()) {
                ++importReached[so.log.e[i].id];
            }
        }
        if (so.call.outcome == kImport && so.call.importSlot < importEnded.size()) {
            ++importEnded[so.call.importSlot];
        }
        if (g_trial.on && so.call.outcome == kFault) {
            const DWORD a = so.fault.address;
            ++faultWhere[a < kGranularity ? 0
                         : a >= base && a < base + size ? 1
                         : arena && a >= arena && a < arena + arenaSize ? 2
                         : a < g_ownBase ? 3
                                         : 4];
            if (so.fault.access <= 1 || so.fault.access == 8) {
                ++faultAccess[so.fault.access == 8 ? 2 : so.fault.access];
            }
        }
        if (g_trial.on) {
            // (A trial has no marks: for the generator that keeps what leads somewhere new, an input on which the
            // original ended in a way not seen before is new. It depends on the original's side alone, so a trial
            // with its code changed is given the very same inputs as one without.)
            u32 h = 2166136261u;
            // Only what is the same in every start of this program: not the fault's addresses, not an eax that is an
            // address of this program's own (a stack address: the stacks are not at fixed places), and only the
            // pages of the image's writable sections (a coverage run writes its breakpoints into the code pages).
            DWORD dataPages = 0;
            for (u32 p : so.pages) {
                DWORD lo = 0, hi = 0, ch = 0;
                dataPages += SectionOf(base + p * kPage, &lo, &hi, &ch) && (ch & 0x80000000u) != 0;
            }
            // A byte of eax left as it came is taken as the fixed 0xa5 it was before eax came in different per input:
            // otherwise a function that never writes eax would look like a new outcome on every input.
            DWORD left = so.call.eaxOut;
            for (int k = 0; k < 32; k += 8) {
                if (((so.call.eaxOut ^ so.call.eaxIn) >> k & 0xffu) == 0) {
                    left = (left & ~(0xffu << k)) | (0xa5u << k);
                }
            }
            const DWORD eax = so.call.eaxOut >= g_ownBase ? 0xffffffffu : left;
            for (DWORD x : {so.call.outcome, eax, so.fault.code, so.fault.access, dataPages,
                            static_cast<DWORD>(so.log.n), so.call.importSlot}) {
                h = (h ^ x) * 16777619u;
            }
            newMarks = trialSeen.size() < (1u << 20) && trialSeen.insert(h).second ? 1 : 0;
        }
        if (coverage) {
            // Only the original runs. A run of code counts as reached when the call it was reached in returned; one
            // reached only in calls that did not gets its breakpoint back.
            ++st.coverCalls;
            st.coverReturned += so.call.outcome == kNormal;
            for (int i : g_coverHits) {
                CoverBlock &b = g_cover[static_cast<size_t>(i)];
                if (so.call.outcome == kNormal) {
                    b.state = 2;
                }
                else if (b.state < 2) {
                    b.state = 1;
                    b.armed = true;
                    img[b.start - base] = 0xcc;
                    shadow[b.start - base] = 0xcc;
                }
            }
            RestorePages(so.pages);
            if (so.call.outcome == kTimeout) {
                ++st.voided;
            }
            if (st.voided >= 8 && st.voided * 100 > st.coverCalls) {
                Fail(std::string(cur->reg->name) + ": the original was stuck in more than 1% of the calls");
            }
            if (++sinceCheck >= kCheckEvery) {
                Check();
            }
            return invalid.empty();
        }
        if (so.call.outcome == kTimeout) {
            // A stuck original: the input is void, ours is not run for it. When this is more than the odd input the
            // function's inputs are not ones it can be compared on, and going on would take the time limit for
            // every one of them: the run ends here.
            RestorePages(so.pages);
            ++st.voided;
            if (st.voided >= 8 && st.voided * 100 > st.calls) {
                Fail(std::string(cur->reg->name) + ": the original was stuck in more than 1% of the calls");
            }
            return invalid.empty();
        }
        saved.resize(so.pages.size() * kPage);
        for (size_t i = 0; i < so.pages.size(); ++i) {
            std::memcpy(&saved[i * kPage], img + so.pages[i] * kPage, kPage);
        }
        RestorePages(so.pages);
        // A trial with its code changed: the change is in the image only while ours' side runs (before the write
        // watch is reset for it, so that it is not one of the pages that side wrote), and never in the committed state.
        if (g_trial.patch) {
            std::memcpy(img + (g_trial.patchAt - base), g_trial.newBytes.data(), g_trial.newBytes.size());
            FlushInstructionCache(GetCurrentProcess(), img + (g_trial.patchAt - base), g_trial.newBytes.size());
        }
        // The test switch: a byte of the first heap object changed while ours' side runs (in the same way: before the
        // write watch is reset, never in the committed state).
        const bool flip = heapFlipAt >= 0 && heapFirst;
        if (flip) {
            img[heapFirst + static_cast<DWORD>(heapFlipAt) - base] ^= 0x5a;
        }
        RunSide(reinterpret_cast<DWORD>(cur->reg->impl.fn), in, &sn, true, &perCall, &oor);
        if (flip) {
            img[heapFirst + static_cast<DWORD>(heapFlipAt) - base] ^= 0x5a;
        }
        if (g_trial.patch) {
            std::memcpy(img + (g_trial.patchAt - base), g_trial.oldBytes.data(), g_trial.oldBytes.size());
            FlushInstructionCache(GetCurrentProcess(), img + (g_trial.patchAt - base), g_trial.oldBytes.size());
        }
        // The heap objects are read-only: a write into them by either side is not one the tool can judge.
        if (!heapBlocks.empty()) {
            if (const DWORD w = HeapWritten(so.pages)) {
                Fail(std::string(cur->reg->name) + ": the original wrote into the heap objects at " + Hex(w) +
                     " (range)");
            }
            else if (const DWORD v = HeapWritten(sn.pages)) {
                Fail(std::string(cur->reg->name) + ": ours wrote into the heap objects at " + Hex(v) + " (range)");
            }
        }
        // The union of the written pages: the original's content (kept) against ours (in the image now).
        std::vector<u32> all = so.pages;
        all.insert(all.end(), sn.pages.begin(), sn.pages.end());
        std::sort(all.begin(), all.end());
        all.erase(std::unique(all.begin(), all.end()), all.end());
        DWORD stateDiff = 0;
        u32 allowed = 0; // the entries of the StackAddress list that differ and count as the same (a bit each)
        std::string looksLeft;
        for (u32 p : all) {
            const u8 *o = Shad(p);
            for (size_t i = 0; i < so.pages.size(); ++i) {
                if (so.pages[i] == p) {
                    o = &saved[i * kPage];
                    break;
                }
            }
            const u8 *n = img + p * kPage;
            if (std::memcmp(o, n, kPage) != 0) {
                for (DWORD k = 0; k < kPage; ++k) {
                    if (o[k] == n[k]) {
                        continue;
                    }
                    const int entry = AllowedStackAddress(base + p * kPage + k, so, sn);
                    if (entry >= 0) {
                        allowed |= 1u << entry;
                        continue;
                    }
                    stateDiff = base + p * kPage + k;
                    // Said with the difference, never allowed: the dword holds in each side an address in the last
                    // Effect callee's frame, at the same distance from its entry. (A hint only: an earlier callee's, or
                    // one not aligned, is not recognized.)
                    const DWORD at = k & ~3u;
                    u32 vo = 0, vn = 0;
                    std::memcpy(&vo, o + at, 4);
                    std::memcpy(&vn, n + at, 4);
                    if (so.fx && sn.fx && InOwnFrame(vo, so.fxOuterEntry) && InOwnFrame(vn, sn.fxOuterEntry) &&
                        vo - so.fxOuterEntry == vn - sn.fxOuterEntry) {
                        const bool listed =
                            std::any_of(g_stackAddresses.begin(), g_stackAddresses.end(),
                                        [&](const StackAddress &s) { return s.address == base + p * kPage + at; });
                        looksLeft = " (a stack address an Effect callee left at " + Hex(base + p * kPage + at) + "? " +
                                    (listed ? "listed, but not every condition holds)" : "not in the list)");
                    }
                    break;
                }
                if (stateDiff) {
                    break;
                }
            }
        }
        // The declared memory: the original's writes decide whether the declaration covers the domain; ours alone
        // outside it is ours being wrong.
        std::vector<const u8 *> oc(so.pages.size()), nc(sn.pages.size());
        for (size_t i = 0; i < so.pages.size(); ++i) {
            oc[i] = &saved[i * kPage];
        }
        for (size_t i = 0; i < sn.pages.size(); ++i) {
            nc[i] = img + sn.pages[i] * kPage;
        }
        long sameO = 0, sameN = 0;
        curSide = &so;
        const DWORD outO = so.fx ? so.fxOutside : OutsideDeclared(so.pages, oc.data(), &sameO);
        curSide = &sn;
        const DWORD outN = sn.fx ? sn.fxOutside : OutsideDeclared(sn.pages, nc.data(), &sameN);
        curSide = nullptr;
        // A larger run: the old places of the moved tables are nobody's. The original writing one is an address of its
        // code that was not moved (the tool cannot compare); ours writing one is ours being wrong.
        DWORD oldN = 0;
        if (larger) {
            if (const DWORD oldO = OldPlaceChanged(so.pages, oc.data())) {
                Fail(std::string(cur->reg->name) + ": the original wrote the old place of a moved table at " +
                     Hex(oldO));
            }
            oldN = OldPlaceChanged(sn.pages, nc.data());
        }
        if (so.fx) {
            sameO = so.fxSamePages;
            st.effectEntered += so.fxEntered;
            st.effectBytes += so.fxEffectBytes;
        }
        // The allocation model must have given the two sides the same block for the same request: anything else is
        // the model's error, and what the sides wrote through those addresses was not compared.
        for (size_t i = 0; i < so.log.n && i < sn.log.n; ++i) {
            const Event &a = so.log.e[i], &b = sn.log.e[i];
            if (a.kind != b.kind || a.id != b.id || a.count != b.count ||
                (std::memcmp(a.args, b.args, sizeof(u32) * a.count) != 0 && !SameButFrame(a, b, so.call, sn.call))) {
                break;
            }
            if (a.kind == 1 && a.result != b.result) {
                Fail("the import model of " + g_imports[a.id].name + " gave the two sides different values (" +
                     Hex(a.result) + ", " + Hex(b.result) + ")");
                break;
            }
        }
        if (so.log.dropped || sn.log.dropped) {
            Fail(std::string(cur->reg->name) + ": a call made more calls than the record holds (" +
                 std::to_string(so.log.cap) + "): they were not compared");
        }
        // The memory an input hands in must be scratch memory this function's inputs were given.
        for (int i = 0; i < in.bufferCount; ++i) {
            const Buffer &b = in.buffers[i];
            if (!arena || b.address < arena || b.address + b.size > scratchNext || b.address + b.size < b.address) {
                Fail(std::string(cur->reg->name) + ": an input hands in memory that is not scratch memory (" +
                     Hex(b.address) + ")");
            }
        }
        std::vector<u16> framed;
        const std::string eventsDiffer = EventsDiffer(so, sn, &framed);
        st.sameValuePages += sameO;
        st.pagesWritten += static_cast<long>(so.pages.size());
        if (skipRestoreOnce && !sn.pages.empty() &&
            std::memcmp(img + sn.pages[0] * kPage, Shad(sn.pages[0]), kPage) != 0) {
            skipRestoreOnce = false;
            std::vector<u32> less(sn.pages.begin() + 1, sn.pages.end());
            RestorePages(less);
        }
        else {
            RestorePages(sn.pages);
        }
        // Every page either side wrote is the committed state again (a page left as a side wrote it would be the
        // next call's starting state: refused here, before it can show as a difference).
        for (u32 p : all) {
            if (std::memcmp(img + p * kPage, Shad(p), kPage) != 0) {
                Fail("the image was not put back (page " + Hex(base + p * kPage) + ")");
                break;
            }
        }
        if (breakSentinel) {
            breakSentinel = false;
            cur->st.tailSentinel = 0;
        }
        st.markOutOfRange += oor;
        for (int k = 0; k < nm; ++k) {
            if (perCall[static_cast<size_t>(k)]) {
                ++st.marksAny[static_cast<size_t>(k)];
            }
        }
        // The outcome.
        const DWORD oo = so.call.outcome, on = sn.call.outcome;
        bool differs = false;
        // In the game an exception inside a hook switches it off and the call goes on; here it ends the call in both
        // sides alike, which would pass for a fault of the game's own. (A call that went through no hook can still end
        // in this program, e.g. out of stack where its entry is recorded: that is no hook's.)
        bool throughHook = false;
        for (size_t i = 0; i < hooks.size(); ++i) {
            throughHook = throughHook || so.hookEntered[i] > 0;
        }
        if (oo == kFault && throughHook && InThisProgram(so.fault.eip)) {
            Fail(std::string(cur->reg->name) + ": an exception inside a hook of the larger layout, at " +
                 Hex(so.fault.eip) + " (" + phase + ", input " + std::to_string(mySeq) + ")");
        }
        if (oo == kTimeout) {
            ++st.voided;
        }
        else if (on == kTimeout) {
            Record(in, "ours is stuck, the original is not", so, sn, 0);
            differs = true;
        }
        else if (oo != on) {
            Record(in, "different outcomes", so, sn, stateDiff);
            differs = true;
        }
        else if (oo == kFault &&
                 (so.fault.code != sn.fault.code || so.fault.access != sn.fault.access ||
                  so.fault.address != sn.fault.address)) {
            Record(in, "both fault, at different places", so, sn, stateDiff);
            differs = true;
        }
        else if (oo == kImport && so.call.importSlot != sn.call.importSlot) {
            Record(in, "both reach an import, different ones", so, sn, stateDiff);
            differs = true;
        }
        else if (stateDiff) {
            // (A byte in the old place of a moved table: the original leaves it, so that is ours writing there.)
            Record(in,
                   ("the memory written differs" +
                    (larger && InOldPlace(stateDiff) ? std::string(" (in the old place of a moved table)") : looksLeft))
                       .c_str(),
                   so, sn, stateDiff);
            differs = true;
        }
        else if (oo == kNormal) {
            const std::string ce = ConventionError(so), cn = ConventionError(sn);
            const u32 mask = cur->reg->compare.mask, edxMask = cur->reg->compare.edxMask;
            if (!ce.empty() || !cn.empty()) {
                Record(in, (ce.empty() ? ("ours: " + cn) : ("the original: " + ce)).c_str(), so, sn, 0);
                differs = true;
            }
            else if ((so.call.eaxOut ^ sn.call.eaxOut) & mask) {
                Record(in, "eax differs", so, sn, 0);
                differs = true;
            }
            else if ((so.call.edxOut ^ sn.call.edxOut) & edxMask) {
                Record(in, "edx differs", so, sn, 0);
                differs = true;
            }
            if ((so.call.eaxOut ^ sn.call.eaxOut) & ~mask) {
                ++st.eaxOutsideMask;
            }
            st.ecxDiffs += so.call.ecxOut != sn.call.ecxOut;
            st.edxDiffs += ((so.call.edxOut ^ sn.call.edxOut) & ~edxMask) != 0; // (outside the compared bits)
            st.flagsDiffs += ((so.call.flagsOut ^ sn.call.flagsOut) & 0xcd5u) != 0; // OF DF SF ZF AF PF CF
        }
        if (!differs && !eventsDiffer.empty()) {
            // Everything the call left is the same, and yet the two sides did not make the same calls.
            Record(in, ("the calls made differ, the result is the same (" + eventsDiffer + ")").c_str(), so, sn, 0);
            ++st.callsOnlyDifferences;
            differs = true;
        }
        for (size_t i = 0; oo == kNormal && i < hooks.size() && !differs; ++i) {
            if (so.hookEntered[i] != sn.hookEntered[i] || so.hookOther[i] != sn.hookOther[i]) {
                Record(in,
                       ("the original went through the hook of " + std::string(hooks[i].name) + " " +
                        std::to_string(so.hookEntered[i]) + " time(s) (" + std::to_string(so.hookOther[i]) +
                        " its other way), ours " + std::to_string(sn.hookEntered[i]) + " (" +
                        std::to_string(sn.hookOther[i]) + "), the result is the same")
                           .c_str(),
                       so, sn, 0);
                differs = true;
            }
        }
        if (oo != kTimeout && oldN && !differs) {
            Record(in, "ours wrote the old place of a moved table", so, sn, oldN);
            differs = true;
        }
        if (oo != kTimeout && outN && !outO && !differs) {
            // Ours wrote outside its declared memory where the original did not write (the same value).
            if (in.inDomain) {
                Record(in, "ours wrote outside the declared memory", so, sn, outN);
                differs = true;
            }
            else {
                ++st.oursOutsideSameValue;
            }
        }
        if (oo != kTimeout && outO) {
            if (in.inDomain) {
                if (st.rangeErrors.size() < 5) {
                    st.rangeErrors.push_back("the original wrote outside the declared memory at " + Hex(outO) +
                                             " (" + phase + ", input " + std::to_string(mySeq) + ")");
                }
                Fail(std::string("range: ") + cur->reg->name + " wrote outside its declared memory at " + Hex(outO));
            }
            else {
                ++st.rangeOutsideOutOfDomain;
            }
        }
        for (size_t i = 0; i < g_stackAddresses.size(); ++i) {
            st.stackLeft[i] += (allowed >> i) & 1u;
        }
        for (const u16 id : framed) {
            st.frameEntries[id] += !differs; // (a call that differs in anything counts none)
        }
        if (oo == kNormal && on == kNormal) {
            ++st.compared;
            if (st.comparedByPhase.size() <= static_cast<size_t>(phaseIndex)) {
                st.comparedByPhase.resize(static_cast<size_t>(phaseIndex) + 1, 0);
            }
            ++st.comparedByPhase[static_cast<size_t>(phaseIndex)];
            ++(in.inDomain ? st.comparedInDomain : st.comparedOutOfDomain);
            // A larger run: the call went past the game's counts by a listed argument, or the original reached the
            // memory past the game's records.
            st.pastCount += larger && (curPast || so.pastHit);
            st.pastByArg += larger && curPast;
            st.pastByReach += larger && !curPast && so.pastHit;
            for (size_t i = 0; i < hooks.size(); ++i) {
                st.hookCalls[i] += so.hookEntered[i] > 0;
                st.hookOther[i] += so.hookOther[i] > 0;
            }
            st.ledToOurs += g_ledToOurs; // (of ours' side, which ran last; also when the call differs)
            const int na = std::min(cur->slots, kSlots);
            for (int i = 0; i < na; ++i) {
                const s32 v = SlotValue(*cur, in, i);
                if (!st.argSeen || v < st.argMin[i]) {
                    st.argMin[i] = v;
                }
                if (!st.argSeen || v > st.argMax[i]) {
                    st.argMax[i] = v;
                }
                ++st.buckets[static_cast<size_t>(i) * kBuckets + static_cast<size_t>(BucketOf(v))];
            }
            st.argSeen = st.argSeen || na > 0;
            if (!differs) {
                for (int k = 0; k < nm; ++k) {
                    newMarks += perCall[static_cast<size_t>(k)] && !st.marks[static_cast<size_t>(k)];
                    st.marks[static_cast<size_t>(k)] += perCall[static_cast<size_t>(k)];
                }
                for (size_t i = 0; i < so.log.n; ++i) {
                    const Event &e = so.log.e[i];
                    if (e.kind == 1) {
                        ++st.importsPassed;
                        continue;
                    }
                    for (size_t k = 0; k < cur->callees.size(); ++k) {
                        if (cur->callees[k].patch == e.id) {
                            ++st.calleeEntered[k];
                        }
                    }
                }
            }
        }
        else if (oo == kFault && on == kFault && !differs) {
            ++st.bothFault;
            (heapReal ? cur->realFaults : cur->heapFaults) += !heapBlocks.empty() && InHeap(so.fault.address);
        }
        else if (oo == kImport && on == kImport && !differs) {
            ++st.truncated;
        }
        if (repro) {
            notes.push_back(std::string("input ") + std::to_string(mySeq) + " of " + cur->reg->name + ": original " +
                            OutcomeText(so) + ", ours " + OutcomeText(sn) +
                            (stateDiff ? ", first different byte " + Hex(stateDiff)
                             : allowed ? ", the memory written the same but for a listed stack address"
                                       : ", the memory written the same"));
            reproDone = true;
            Check();
            return false;
        }
        if (++sinceCheck >= kCheckEvery) {
            Check();
        }
        return invalid.empty();
    }
};

int Feed::Scale() const
{
    return s_->scale;
}
bool Feed::Snapshot() const
{
    return s_->snapshot;
}
std::mt19937 &Feed::Rng()
{
    return s_->rng;
}
int Feed::Rnd(int lo, int hi)
{
    return std::uniform_int_distribution<int>(lo, hi)(s_->rng);
}
std::uint32_t Feed::Bits()
{
    return static_cast<std::uint32_t>(s_->rng());
}
void Feed::Commit(DWORD address, DWORD size)
{
    s_->Commit(address, size);
}
// As core::site::Map, written out here: the program links our implementations' own objects, and an inline function of
// core/hook/site.h that is not inlined in them is one copy in the whole program, taken from the first object that has
// one. The tool's objects must not be that object (the comparison is of the DLL's code).
DWORD Feed::Place(DWORD address)
{
    for (int i = 0; i < core::site::g_movedCount; ++i) {
        const core::site::MovedRange &m = core::site::g_moved[i];
        if (address >= m.from && address < m.to) {
            return address + m.shift;
        }
    }
    return address;
}

bool Feed::Compare(const Input &in)
{
    return s_->Compare(in);
}
void Feed::Reset()
{
    s_->Reset();
}
DWORD Feed::Scratch(DWORD size)
{
    const DWORD want = (std::max<DWORD>(size, 1) + 15u) & ~15u;
    if (!s_->arena || want < size || want > s_->arena + kArenaScratch - s_->scratchNext) {
        return 0;
    }
    const DWORD a = s_->scratchNext;
    s_->scratchNext += want + 16;
    return a;
}
int Feed::Objects() const
{
    return static_cast<int>(s_->cur->objectTotal);
}
DWORD Feed::Object(int k) const
{
    return ObjectAddress(*s_->cur, k);
}
void Feed::KeepDeclaredRanges(Input &in) const
{
    for (int a = 0; a < s_->cur->reg->convention.args && a < kMaxArgs; ++a) {
        if (const ArgRange *r = s_->cur->ranges[a]; r && !r->endsOnly) {
            const std::uint32_t span = static_cast<std::uint32_t>(r->hi) - static_cast<std::uint32_t>(r->lo) + 1u;
            const std::uint32_t off = static_cast<std::uint32_t>(in.args[a]) - static_cast<std::uint32_t>(r->lo);
            in.args[a] = static_cast<s32>(static_cast<std::uint32_t>(r->lo) + (span ? off % span : off));
        }
    }
}
void Feed::Buffers(Input &in)
{
    Fn &f = *s_->cur;
    for (size_t i = 0; i < f.buffers.size() && i < f.bufferAt.size(); ++i) {
        const BufferArg &b = f.buffers[i];
        const DWORD at = f.bufferAt[i];
        if (!at || in.bufferCount >= kMaxBuffers) {
            continue; // (the input is then refused: Session::Compare)
        }
        if (b.fill) {
            b.fill(*this, at, b.size);
        }
        else {
            for (DWORD o = 0; o + 4 <= b.size; o += 4) {
                *At<s32>(at + o) = Rnd(0, 3) ? Rnd(0, 227) : Rnd(-2, 300);
            }
        }
        Commit(at, b.size);
        if (b.arg < 0) {
            in.self = at;
        }
        else {
            in.args[b.arg] = static_cast<s32>(at);
        }
        in.buffers[in.bufferCount].address = at;
        in.buffers[in.bufferCount].size = b.size;
        ++in.bufferCount;
    }
}
DWORD Feed::ImageBase() const
{
    return s_->base;
}
DWORD Feed::ImageSize() const
{
    return s_->size;
}
const Replaced *Feed::Registration() const
{
    return s_->cur->reg;
}
int Feed::NewMarks() const
{
    return s_->newMarks;
}
bool Feed::Far() const
{
    return s_->farInputs;
}
void Feed::Note(const std::string &text)
{
    s_->notes.push_back(text);
}
bool Feed::WideArguments() const
{
    return s_->inputMode == 3;
}
const unsigned char *Feed::LoadedImage() const
{
    return s_->initial.data();
}
bool Feed::Writable(DWORD address) const
{
    DWORD lo = 0, hi = 0, characteristics = 0;
    return s_->SectionOf(address, &lo, &hi, &characteristics) && (characteristics & 0x80000000u) != 0;
}

namespace {

// One argument from fixed classes. A function that writes memory gets no argument that could be an address far
// away (an index it multiplies would lead its writes anywhere, also into this program's own memory, which nothing
// here can watch).
s32 GenericArgument(Feed &f, bool writes)
{
    switch (f.Rnd(0, 9)) {
    case 0: return f.Rnd(-1, 1);
    case 1: return writes ? f.Rnd(-2, 2) : (f.Rnd(0, 1) ? 0x7fffffff : static_cast<s32>(0x80000000u));
    case 2: return writes ? f.Rnd(-300, 300) : static_cast<s32>(f.Bits());
    case 3: return f.Rnd(3990, 4010);
    case 4: return f.Rnd(-300, 300);
    default: return f.Rnd(0, 255);
    }
}

// A trial's pointer arguments (--trial-pointer): scratch memory for each, given out once for a function's inputs in a
// phase; before every input it gets small values (map coordinates and the like) and is handed in as that argument.
std::vector<DWORD> g_trialBuffers;
void TrialPointersBegin(Feed &f)
{
    g_trialBuffers.clear();
    for (const auto &p : g_trial.pointers) {
        g_trialBuffers.push_back(f.Scratch(p.second));
    }
}
void TrialPointers(Feed &f, Input &in)
{
    for (size_t k = 0; k < g_trial.pointers.size() && k < g_trialBuffers.size(); ++k) {
        const DWORD at = g_trialBuffers[k], size = g_trial.pointers[k].second;
        if (!at || in.bufferCount >= kMaxBuffers) {
            continue;
        }
        for (DWORD o = 0; o + 4 <= size; o += 4) {
            *f.At<s32>(at + o) = f.Rnd(0, 3) ? f.Rnd(0, 227) : f.Rnd(-2, 300);
        }
        f.Commit(at, size);
        in.args[g_trial.pointers[k].first] = static_cast<s32>(at);
        in.buffers[in.bufferCount].address = at;
        in.buffers[in.bufferCount].size = size;
        ++in.bufferCount;
    }
}

// This for a generic input of a __thiscall registration: one of its declared objects (now and then the first or the
// last), or kNoThis without objects; then its caller buffers. Nothing for other registrations.
void GenericThis(Feed &f, Input &in)
{
    if (f.Registration()->convention.conv == Conv::kThiscall) {
        const int n = f.Objects();
        if (n > 0) {
            const int pick = f.Rnd(0, 7);
            in.self = f.Object(pick == 0 ? 0 : pick == 1 ? n - 1 : f.Rnd(0, n - 1));
        }
        else {
            in.self = kNoThis;
        }
    }
    f.Buffers(in);
}

// The generic generator: every argument from fixed classes, the state as it is.
void Generic(Feed &f)
{
    const int n = 20000 * f.Scale();
    const bool writes = f.Registration()->impl.kind != Kind::kPure && !f.WideArguments();
    TrialPointersBegin(f);
    for (int i = 0; i < n; ++i) {
        Input in;
        for (int a = 0; a < kMaxArgs; ++a) {
            in.args[a] = GenericArgument(f, writes);
        }
        TrialPointers(f, in);
        GenericThis(f, in);
        f.KeepDeclaredRanges(in);
        in.inDomain = false; // a generic input is not known to be in any domain
        if (!f.Compare(in)) {
            return;
        }
    }
}

// The generator that reads the code: the absolute addresses the original's instructions name (its own and those of
// the functions it calls directly, two levels down) are where it reads its state from. Each round changes a few bytes
// at or after one of them and compares one generic input; a change that led to a mark not reached before is kept, the
// others are taken back most of the time. Nothing it gives is known to be in a domain.
void FromCode(Feed &f)
{
    const Replaced *reg = f.Registration();
    const DWORD low = f.ImageBase(), high = low + f.ImageSize();
    std::vector<CodeRef> refs;
    std::vector<DWORD> todo{reg->address}, seen;
    for (int depth = 0; depth < 3 && !todo.empty(); ++depth) {
        std::vector<DWORD> next;
        for (DWORD fn : todo) {
            if (std::find(seen.begin(), seen.end(), fn) != seen.end() || fn < low || fn >= high) {
                continue;
            }
            seen.push_back(fn);
            const CodeMap m = MapFunction(fn, low, high, f.LoadedImage()); // (the image itself may have patches)
            refs.insert(refs.end(), m.refs.begin(), m.refs.end());
            next.insert(next.end(), m.calls.begin(), m.calls.end());
        }
        todo = next;
    }
    // Only addresses in the image that are not code of the functions read (their own bytes are not state).
    std::vector<CodeRef> use;
    for (const CodeRef &r : refs) {
        if (r.address < high - 0x100 && f.Writable(r.address)) {
            use.push_back(r);
        }
    }
    const bool writes = reg->impl.kind != Kind::kPure;
    const int n = 20000 * f.Scale();
    struct Undo {
        DWORD address;
        u8 old[8];
    };
    std::vector<CodeRef> arrays;
    for (const CodeRef &r : use) {
        if (r.indexed) {
            arrays.push_back(r);
        }
    }
    TrialPointersBegin(f);
    f.Note(std::string(reg->name) + ": inputs from the code: " + std::to_string(use.size()) +
           " address(es) its code and its callees' name in the exe's data, " + std::to_string(arrays.size()) +
           " of them an array's base; " + std::to_string(seen.size()) + " function(s) read");
    for (int i = 0; i < n; ++i) {
        // Now and then a whole stretch after an array's base gets values of one kind (a grid or a table of records
        // filled, rather than one cell of it): kept, whatever it leads to.
        if (!arrays.empty() && i % 250 == 0) {
            const CodeRef &r = arrays[static_cast<size_t>(f.Rnd(0, static_cast<int>(arrays.size()) - 1))];
            const DWORD room = std::min<DWORD>(high - 0x100 - r.address, 0x40000);
            const int width = 1 << f.Rnd(0, 2);
            const int kind = f.Rnd(0, 4);
            u8 *p = f.At<u8>(r.address);
            for (DWORD k = 0; k + 4 <= room; k += static_cast<DWORD>(width)) {
                const s32 v = kind == 0 ? f.Rnd(0, 3)
                                        : kind == 1 ? f.Rnd(0, 40)
                                                    : kind == 2 ? f.Rnd(-2, 600) : kind == 3 ? f.Rnd(0, 255) : 0;
                std::memcpy(p + k, &v, static_cast<size_t>(width));
            }
            f.Commit(r.address, room);
        }
        std::vector<Undo> undo;
        const int changes = use.empty() ? 0 : f.Rnd(0, 3);
        for (int c = 0; c < changes; ++c) {
            const CodeRef &r = use[static_cast<size_t>(f.Rnd(0, static_cast<int>(use.size()) - 1))];
            // One variable: the dword itself. An array's base: a few bytes somewhere in its first part.
            DWORD at = r.address;
            if (r.indexed) {
                const DWORD room = std::min<DWORD>(high - 0x100 - r.address, 0x120000);
                at += f.Bits() % room;
            }
            Undo u{at, {}};
            u8 *p = f.At<u8>(at);
            std::memcpy(u.old, p, 8);
            undo.push_back(u);
            const s32 v = GenericArgument(f, true);
            switch (f.Rnd(0, 3)) {
            case 0: p[0] = static_cast<u8>(v); break;
            case 1: std::memcpy(p, &v, 2); break;
            default: std::memcpy(p, &v, 4); break;
            }
            f.Commit(at, 8);
        }
        Input in;
        for (int a = 0; a < kMaxArgs; ++a) {
            in.args[a] = GenericArgument(f, writes);
        }
        TrialPointers(f, in);
        GenericThis(f, in);
        f.KeepDeclaredRanges(in);
        in.inDomain = false;
        const bool go = f.Compare(in);
        if (!f.NewMarks() && f.Rnd(0, 9)) {
            for (size_t k = undo.size(); k-- > 0;) {
                std::memcpy(f.At<u8>(undo[k].address), undo[k].old, 8);
                f.Commit(undo[k].address, 8);
            }
        }
        if (!go) {
            return;
        }
    }
}

struct Snapshot {
    std::wstring path;
    std::string sha;
    DWORD address = 0, size = 0, tick = 0;
    std::vector<u8> bytes;
    std::shared_ptr<HeapFile> heap; // its .heap, read only for a run with heap objects (nullptr: none)
};

// A snapshot's .heap: <name>.<tick>.heap next to <name>.<tick>.snap.
std::wstring HeapPathOf(const std::wstring &snap)
{
    const size_t n = snap.size();
    if (n > 5 && snap.compare(n - 5, 5, L".snap") == 0) {
        return snap.substr(0, n - 5) + L".heap";
    }
    return snap + L".heap";
}

std::string Narrow(const std::wstring &w)
{
    std::string s;
    for (wchar_t c : w) {
        s += c < 0x80 ? static_cast<char>(c) : '?';
    }
    return s;
}

// The game's report file (two JSON lines: a header, then the functions): each function's argument range and marks.
bool ReadGameReport(const std::string &text, const std::string &file, std::vector<std::pair<std::string, GameRange>> *out)
{
    const size_t nl = text.find('\n');
    if (nl == std::string::npos || text.substr(0, nl).find("\"final\":true") == std::string::npos) {
        return false; // not a report the game wrote at its end
    }
    const std::string body = text.substr(nl + 1);
    // The numbers of "key":[...] (false when the key is missing or its value is not a list, e.g. null).
    auto numbers = [](const std::string &s, const char *key, std::vector<long long> *v) {
        v->clear();
        const std::string k = std::string("\"") + key + "\":[";
        const size_t at = s.find(k);
        if (at == std::string::npos) {
            return false;
        }
        size_t i = at + k.size() - 1;
        const size_t end = s.find(']', i);
        if (end == std::string::npos) {
            return false;
        }
        for (++i; i < end;) {
            char *e = nullptr;
            const long long x = std::strtoll(s.c_str() + i, &e, 10);
            if (e == s.c_str() + i) {
                ++i;
                continue;
            }
            v->push_back(x);
            i = static_cast<size_t>(e - s.c_str());
        }
        return true;
    };
    const std::string key = "{\"switch\":\"";
    for (size_t p = body.find(key); p != std::string::npos;) {
        const size_t nameEnd = body.find('"', p + key.size());
        const size_t next = body.find(key, p + 1);
        const std::string obj = body.substr(p, next == std::string::npos ? std::string::npos : next - p);
        GameRange g;
        g.file = file;
        std::vector<long long> lo, hi, br;
        const bool haveMin = numbers(obj, "arg_min", &lo), haveMax = numbers(obj, "arg_max", &hi);
        if (haveMin != haveMax || lo.size() != hi.size() || lo.size() > static_cast<size_t>(kMaxArgs)) {
            return false; // a range this program cannot read: refused, not skipped
        }
        if (haveMin && !lo.empty()) {
            g.argSeen = true;
            g.args = static_cast<int>(lo.size());
            for (size_t i = 0; i < lo.size(); ++i) {
                g.argMin[i] = static_cast<s32>(lo[i]);
                g.argMax[i] = static_cast<s32>(hi[i]);
            }
        }
        {
            // "calls": [outside the tick, inside it] (the game counts them apart): the sum.
            std::vector<long long> calls;
            if (numbers(obj, "calls", &calls) && calls.size() == 2 && calls[0] >= 0 && calls[1] >= 0) {
                g.calls = calls[0] + calls[1];
            }
        }
        std::vector<long long> th;
        if (numbers(obj, "this_range", &th)) {
            if (th.size() != 2 || th[0] < 0 || th[1] < th[0] || th[1] > 0xffffffffll) {
                return false; // (refused, not skipped)
            }
            g.thisSeen = true;
            g.thisMin = static_cast<DWORD>(th[0]);
            g.thisMax = static_cast<DWORD>(th[1]);
        }
        if (numbers(obj, "branches", &br)) {
            for (long long x : br) {
                g.branches.push_back(static_cast<long>(x));
            }
        }
        out->push_back({body.substr(p + key.size(), nameEnd - p - key.size()), g});
        p = next;
    }
    return true;
}

struct RunConfig {
    std::vector<Snapshot> snapshots;
    std::vector<std::pair<std::string, GameRange>> gameRanges;
    std::vector<std::string> gameReportFiles;
    std::string exeSha;
    std::vector<std::string> importNames;
    std::string reserved;
    std::vector<CalleeArgs> calleeArgs;
    std::vector<StackAddress> stackAddresses;
    std::vector<ThisObjects> objects;
    std::vector<BufferArg> bufferArgs;
    std::vector<EndsDomain> endsDomain;
    std::vector<PairedArgs> pairedArgs;
    std::vector<ArgEntries> argEntries;
    std::vector<ArgRange> argRanges;
    std::vector<UnreachedMark> unreachedMarks;
    std::vector<const Replaced *> registrations; // every registration of the build (also those not compared now)
    bool kindRules = true; // the registrations' kinds judged as the game's install judges them
    std::vector<LargerArg> largerArgs; // a larger run (Session::larger): the arguments that are record numbers
    std::vector<LargerHook> hooks;     // ... the hooks in front of the game's functions
    bool (*hooksHold)(std::string *why) = nullptr;
    bool probes = false; // the functions compared are hooked ones, each with itself (--larger-hooks)
    std::vector<HeapObjects> heapObjects;
    std::vector<HeapUse> heapUses;
};

Verdict Decide(Session &s, const RunConfig &cfg, std::string *text, std::string *json)
{
    std::string out;
    char line[512];
    std::snprintf(line, sizeof(line), "%-31s %-8s %9s %9s %9s %9s %6s %7s %6s %6s %7s %8s\n", "function", "kind",
                  "calls", "compared", "in-domain", "outside", "diffs", "b-fault", "trunc", "void", "marks",
                  "same-pg");
    out += line;
    long totalMarks = 0, reachedMarks = 0, totalCompared = 0, totalDiffs = 0, allOursCompared = 0;
    int allOursFunctions = 0, approvedMarks = 0;
    std::vector<std::string> incomplete, details;
    for (const Fn &f : s.fns) {
        const Stats &st = f.st;
        const int nm = f.reg->branches.count;
        int reached = 0;
        for (int k = 0; k < nm; ++k) {
            reached += st.marks[static_cast<size_t>(k)] > 0;
        }
        totalMarks += nm;
        reachedMarks += reached;
        totalCompared += st.compared;
        totalDiffs += st.differences;
        std::snprintf(line, sizeof(line), "%-31s %-8s %9ld %9ld %9ld %9ld %6ld %7ld %6ld %6ld %3d/%-3d %8ld\n",
                      f.reg->name,
                      f.reg->impl.kind == Kind::kPure ? "pure" : f.reg->impl.kind == Kind::kOnce ? "once" : "stateful",
                      st.calls, st.compared,
                      st.comparedInDomain, st.comparedOutOfDomain, st.differences, st.bothFault, st.truncated,
                      st.voided, reached, nm, st.sameValuePages);
        out += line;
        // The game layer's list of approved marks: a listed one not reached is left out of the unreached ones; a
        // listed one reached, or one this registration does not have, means the list is out of date.
        const auto listed = [&](int k) {
            return std::any_of(cfg.unreachedMarks.begin(), cfg.unreachedMarks.end(), [&](const UnreachedMark &u) {
                return std::strcmp(u.function, f.reg->name) == 0 && u.mark == k;
            });
        };
        std::string approved, stale;
        for (const UnreachedMark &u : cfg.unreachedMarks) {
            if (std::strcmp(u.function, f.reg->name) != 0) {
                continue;
            }
            if (u.mark < 0 || u.mark >= nm || st.marks[static_cast<size_t>(u.mark)]) {
                stale += (stale.empty() ? "" : " ") + std::to_string(u.mark);
            }
            else {
                approved += (approved.empty() ? "" : " ") + std::to_string(u.mark);
                ++approvedMarks;
            }
        }
        if (!approved.empty()) {
            details.push_back(std::string("  ") + f.reg->name + ": marks approved as not reachable, not reached: " +
                              approved);
        }
        if (!stale.empty()) {
            details.push_back(std::string("  ") + f.reg->name +
                              ": marks listed as not reachable that were reached or do not exist: " + stale);
            incomplete.push_back(std::string(f.reg->name) + " approved marks");
        }
        std::string unreached;
        for (int k = 0; k < nm; ++k) {
            if (!st.marks[static_cast<size_t>(k)] && !listed(k)) {
                unreached += (unreached.empty() ? "" : " ") + std::to_string(k);
                if (st.marksAny[static_cast<size_t>(k)]) {
                    unreached += "(only in calls not compared)";
                }
            }
        }
        if (!unreached.empty()) {
            details.push_back(std::string("  ") + f.reg->name + ": marks not reached in a compared call: " +
                              unreached);
            incomplete.push_back(std::string(f.reg->name) + " marks");
        }
        if (st.comparedInDomain == 0) {
            details.push_back(std::string("  ") + f.reg->name + ": no compared call in the domain");
            incomplete.push_back(std::string(f.reg->name) + " domain");
        }
        // (A run that ends a function's inputs at its first differences has, for a function with a difference,
        // compared little on purpose: the checks that something was compared at all are not for it.)
        const bool cutShort = s.stopAfter > 0 && (st.differences || f.all.differences);
        if (st.compared == 0 && !cutShort) {
            s.Fail(std::string(f.reg->name) + " was compared 0 times");
        }
        if (st.markOutOfRange) {
            s.Fail(std::string(f.reg->name) + " reached a mark outside its Branches(n)");
        }
        if (st.calls && st.voided * 100 > st.calls) {
            s.Fail(std::string(f.reg->name) + ": the original was stuck in more than 1% of the calls");
        }
        for (const Diff &d : st.diffs) {
            details.push_back(std::string("  ") + f.reg->name + ": " + d.text);
        }
        for (const std::string &r : st.rangeErrors) {
            details.push_back(std::string("  ") + f.reg->name + ": " + r);
        }
        if (st.rangeOutsideOutOfDomain || st.oursOutsideSameValue) {
            details.push_back(std::string("  ") + f.reg->name + ": outside the domain, writes outside the declared " +
                              "memory: original " + std::to_string(st.rangeOutsideOutOfDomain) +
                              " call(s), ours alone with the same value " + std::to_string(st.oursOutsideSameValue));
        }
        if (st.effectEntered || st.effectBytes) {
            details.push_back(std::string("  ") + f.reg->name + ": Effect callees: the original entered " +
                              std::to_string(st.effectEntered) + "; they changed " + std::to_string(st.effectBytes) +
                              " byte(s) outside the declared memory (counted, not judged; the two sides' bytes are "
                              "compared as all others, but for a stack address left, below)");
        }
        for (size_t i = 0; i < g_stackAddresses.size(); ++i) {
            const long own = st.stackLeft[i] + f.ends.stackLeft[i];
            const long all = f.all.stackLeft[i] + f.endsAll.stackLeft[i];
            if (own || all) {
                details.push_back(std::string("  ") + f.reg->name + ": STACK ADDRESS LEFT at " +
                                  Hex(g_stackAddresses[i].address) + " by " + g_stackAddresses[i].effect +
                                  ": differs and counts as the same (the same local of its frame) in " +
                                  std::to_string(own) + " call(s), with every registration ours " + std::to_string(all));
            }
        }
        for (const FrameUse &u : FrameUses(f)) {
            details.push_back(std::string("  ") + f.reg->name + ": CALLER BUFFER of " + u.name +
                              ": at another place of the frame and counts as the same (" +
                              (u.reads ? "what was in those it may read first was compared" : "written before it is read") + ") in " +
                              std::to_string(u.own) + " entry(ies), with every registration ours " +
                              std::to_string(u.all));
        }
        if (st.eaxOutsideMask || st.ecxDiffs || st.edxDiffs || st.flagsDiffs) {
            std::snprintf(line, sizeof(line),
                          "  %s: counted apart: eax outside the mask %ld, ecx %ld, edx %ld, flags %ld\n", f.reg->name,
                          st.eaxOutsideMask, st.ecxDiffs, st.edxDiffs, st.flagsDiffs);
            details.push_back(std::string(line, std::strlen(line) - 1));
        }
        // The calls: each callee of the registration must have been entered in a compared call (a callee never
        // entered was not compared at all), and the pass where every registration is ours must have compared.
        if (f.reg->calls.count) {
            std::string c = std::string("  ") + f.reg->name + ": callees entered in compared calls:";
            for (size_t k = 0; k < f.callees.size(); ++k) {
                const CalleeInfo &p = f.callees[k];
                c += " " + p.name + " " + std::to_string(st.calleeEntered[k]) +
                     (p.args < 0 ? " (order and number only)"
                                 : " (with " + std::to_string(p.args) + " arguments" +
                                       (p.self == CalleeThis::kCompared  ? " and this"
                                        : p.self == CalleeThis::kNotRead ? ", this not read"
                                                                          : "") +
                                       ")");
                if (!st.calleeEntered[k]) {
                    incomplete.push_back(std::string(f.reg->name) + " callees");
                }
            }
            details.push_back(c);
            if (s.noAllOurs) {
                details.push_back(std::string("  ") + f.reg->name +
                                  ": the pass with every registration ours was not run");
                incomplete.push_back(std::string(f.reg->name) + " every registration ours not run");
            }
            else {
                std::snprintf(line, sizeof(line),
                              "  %s: every registration ours: %ld compared calls, %ld differences; entries of "
                              "registrations that led to our implementations: %ld",
                              f.reg->name, f.all.compared, f.all.differences, f.all.ledToOurs);
                details.push_back(line);
                if (f.all.compared == 0 && !cutShort) {
                    s.Fail(std::string(f.reg->name) + " was compared 0 times with every registration ours");
                }
                // A callee that is a registration must have been entered as ours in that pass: otherwise the pass
                // ran the original inside and compared nothing new.
                bool oursCallee = false;
                for (int k = 0; k < f.reg->calls.count; ++k) {
                    oursCallee = oursCallee || f.reg->calls.list[k].kind == CalleeKind::kOurs;
                }
                if (oursCallee && f.all.ledToOurs == 0 && !cutShort) {
                    s.Fail(std::string(f.reg->name) +
                           ": with every registration ours, no entry led to our implementation of a callee");
                }
                for (const Diff &d : f.all.diffs) {
                    details.push_back(std::string("  ") + f.reg->name + ": " + d.text);
                }
                totalDiffs += f.all.differences;
                allOursCompared += f.all.compared;
                ++allOursFunctions;
            }
        }
        if (st.importsPassed) {
            details.push_back(std::string("  ") + f.reg->name + ": imports the calls went on from: " +
                              std::to_string(st.importsPassed));
        }
        if (!f.heap.empty()) {
            // Made-up objects: on a snapshot with them the state is not the game's own.
            std::string kinds;
            for (const std::string &k : f.heapKinds) {
                kinds += (kinds.empty() ? "" : ", ") + k;
            }
            details.push_back(std::string("  ") + f.reg->name + ": heap objects (" + kinds +
                              (f.realPhases ? ", made up, on the exe's data and the snapshots without a .heap): "
                                            : ", made up, also on the snapshots): ") +
                              std::to_string(f.heapObjects) + " put in place over its phases, " +
                              std::to_string(f.heapBytes) + " bytes; calls on which both sides faulted in their " +
                              "memory (a read past an object): " + std::to_string(f.heapFaults));
            if (f.realPhases) {
                // The game's own objects (the snapshots' .heap): the state is the game's, but for the rest of a page.
                details.push_back(std::string("  ") + f.reg->name + ": heap objects (" + kinds + ", the game's own, " +
                                  "from the snapshots' .heap) in " + std::to_string(f.realPhases) + " phases: " +
                                  std::to_string(f.realObjects) + " objects, " + std::to_string(f.realBytes) +
                                  " bytes on " + std::to_string(f.realPages) + " pages (" +
                                  std::to_string(f.realPartial) + " not wholly kept: their rest 0); pointers whose " +
                                  "memory was not kept: " + std::to_string(f.realUnkept) + "; calls on which both " +
                                  "sides faulted in that memory: " + std::to_string(f.realFaults));
            }
        }
        if (st.voided || f.all.voided) {
            // An input the original was stuck on was not compared at all.
            details.push_back(std::string("  ") + f.reg->name + ": inputs on which the original was stuck, not " +
                              "compared: " + std::to_string(st.voided + f.all.voided));
            incomplete.push_back(std::string(f.reg->name) + " stuck inputs");
        }
        if (f.all.calls && f.all.voided * 100 > f.all.calls) {
            s.Fail(std::string(f.reg->name) + ": the original was stuck in more than 1% of the calls");
        }
        if (st.callsOnlyDifferences || f.all.callsOnlyDifferences) {
            details.push_back(std::string("  ") + f.reg->name +
                              ": THE CALLS MADE DIFFER WHILE THE RESULT IS THE SAME in " +
                              std::to_string(st.callsOnlyDifferences + f.all.callsOnlyDifferences) + " call(s)");
        }
        // The game's argument ranges and marks: what the game's reports gave, all of them together, against what was
        // compared here.
        int rangeFiles = 0, markFiles = 0;
        bool anyRange = false;
        s32 gameMin[kSlots], gameMax[kSlots], rlo[kSlots], rhi[kSlots];
        std::vector<long> gameMarks(static_cast<size_t>(nm), 0);
        for (const auto &g : cfg.gameRanges) {
            if (g.first != f.reg->name) {
                continue;
            }
            if (g.second.argSeen && g.second.args != f.reg->convention.args) {
                details.push_back(std::string("  ") + f.reg->name + ": the game's report " + g.second.file +
                                  " gives " + std::to_string(g.second.args) + " argument range(s), the registration " +
                                  std::to_string(f.reg->convention.args) + " arguments");
                incomplete.push_back(std::string(f.reg->name) + " arguments");
                continue;
            }
            std::string why;
            const int got = ReportSlots(f, g.second, rlo, rhi, &why);
            if (got < 0) {
                details.push_back(std::string("  ") + f.reg->name + ": " + why);
                incomplete.push_back(std::string(f.reg->name) + (why.rfind("ARGUMENT", 0) == 0 ? " entries" : " this"));
            }
            else if (got > 0) {
                ++rangeFiles;
                for (int i = 0; i < f.slots; ++i) {
                    gameMin[i] = anyRange ? std::min(gameMin[i], rlo[i]) : rlo[i];
                    gameMax[i] = anyRange ? std::max(gameMax[i], rhi[i]) : rhi[i];
                }
                anyRange = true;
            }
            if (!g.second.branches.empty()) {
                ++markFiles;
                for (size_t k = 0; k < g.second.branches.size() && k < gameMarks.size(); ++k) {
                    gameMarks[k] += g.second.branches[k];
                }
            }
        }
        if (anyRange) {
            std::string r = std::string("  ") + f.reg->name + ": the game's arguments (" + std::to_string(rangeFiles) +
                            " report(s)) against the compared ones:";
            for (int i = 0; i < f.slots; ++i) {
                if (i == f.reg->convention.args) {
                    r += " this";
                }
                std::snprintf(line, sizeof(line), " [%ld .. %ld in %ld .. %ld]", static_cast<long>(gameMin[i]),
                              static_cast<long>(gameMax[i]), st.argSeen ? static_cast<long>(st.argMin[i]) : 0L,
                              st.argSeen ? static_cast<long>(st.argMax[i]) : 0L);
                r += line;
            }
            details.push_back(r);
        }
        else if (cfg.gameReportFiles.size()) {
            details.push_back(std::string("  ") + f.reg->name + ": no argument range in the game's reports");
        }
        // By bucket: every bucket from the game's smallest to its largest value of each argument had enough
        // compared calls of the function's own inputs.
        if (anyRange) {
            const long need = kBucketCalls * s.scale;
            for (int i = 0; i < f.slots; ++i) {
                if (f.bufferSlot[i]) {
                    continue; // (a stack address in the game: printed with the buffers)
                }
                const std::string slot = SlotName(f, i);
                const int b0 = BucketOf(gameMin[i]), b1 = BucketOf(gameMax[i]);
                long fewest = -1;
                int shown = 0, thin = 0;
                for (int b = b0; b <= b1; ++b) {
                    const long n = st.buckets.empty() ? 0 : st.buckets[static_cast<size_t>(i) * kBuckets + b];
                    fewest = fewest < 0 ? n : std::min(fewest, n);
                    if (n < need) {
                        ++thin;
                        if (shown++ < 8) {
                            long long lo = 0, hi = 0;
                            BucketRange(b, &lo, &hi);
                            std::snprintf(line, sizeof(line),
                                          "  %s: TOO FEW COMPARED CALLS IN A BUCKET OF THE GAME'S RANGE: %s, "
                                          "%lld .. %lld: %ld (at least %ld)",
                                          f.reg->name, slot.c_str(), lo, hi, n, need);
                            details.push_back(line);
                        }
                    }
                }
                std::snprintf(line, sizeof(line),
                              "  %s: %s by bucket: %d bucket(s) in the game's %ld .. %ld, the fewest compared "
                              "calls in one %ld (at least %ld)%s",
                              f.reg->name, slot.c_str(), b1 - b0 + 1, static_cast<long>(gameMin[i]),
                              static_cast<long>(gameMax[i]), fewest, need,
                              thin ? (", " + std::to_string(thin) + " with fewer").c_str() : "");
                details.push_back(line);
                if (thin) {
                    incomplete.push_back(std::string(f.reg->name) + (i < f.reg->convention.args ? " argument buckets"
                                                                                                : " this buckets"));
                }
            }
        }
        // The caller buffers: their contents come from the generator only (the game records none).
        for (const BufferArg &b : f.buffers) {
            details.push_back(std::string("  ") + f.reg->name + ": " +
                              (b.arg < 0 ? std::string("this") : "argument " + std::to_string(b.arg + 1)) +
                              " is a buffer of " + std::to_string(b.size) +
                              " bytes: its contents are the generator's only; its range in the game is not checked");
        }
        // Arguments given as entries: counted by the entry's number.
        for (int a = 0; a < f.reg->convention.args && a < kMaxArgs; ++a) {
            if (const ArgEntries *e = f.entries[a]) {
                details.push_back(std::string("  ") + f.reg->name + ": argument " + std::to_string(a + 1) +
                                  " is " + (e->zero ? "0 (number -1) or " : "") + "one of " +
                                  std::to_string(e->count) + " entries from " + Hex(e->base) + " (stride " +
                                  std::to_string(e->stride) + " bytes): its ranges, buckets and end values are of the entry's number");
            }
        }
        // Arguments with a declared range: the declaration, its call sites, the game's range against it.
        for (int a = 0; a < f.reg->convention.args && a < kMaxArgs; ++a) {
            if (const ArgRange *r = f.ranges[a]) {
                std::string sites;
                for (int i = 0; i < r->siteCount; ++i) {
                    sites += (i ? ", " : "") + Hex(r->sites[i].address);
                }
                details.push_back(std::string("  ") + f.reg->name + ": argument " + std::to_string(a + 1) +
                                  " declared " + std::to_string(r->lo) + " .. " + std::to_string(r->hi) + " (" +
                                  std::to_string(r->siteCount) + " call site(s): " + sites + "); " +
                                  (f.gameRange ? "the game's " + std::to_string(f.gameMin[a]) + " .. " +
                                                     std::to_string(f.gameMax[a]) + " inside it"
                                               : std::string("no report of the game's gives it")) +
                                  "; end values kept inside it" +
                                  (!r->endsOnly ? std::string()
                                   : f.st.argSeen ? " (the function's own inputs are not: " + std::to_string(f.st.argMin[a]) +
                                                        " .. " + std::to_string(f.st.argMax[a]) + ")"
                                                  : std::string(" (the function's own inputs are not; it had none)")));
            }
        }
        if (f.endsLeftOut) {
            details.push_back(std::string("  ") + f.reg->name + ": END VALUES LEFT OUT: " + std::to_string(f.endsLeftOut) +
                              " of the reports' " + std::to_string(f.endsLeftOutOf) +
                              " combination(s), outside the ranges declared for the end values only (one that two "
                              "reports give counted twice)");
        }
        // The game's end values: every combination compared at least once (in the first pass).
        if (f.endsPairwiseOf) {
            std::snprintf(line, sizeof(line),
                          "  %s: the game's end values: every combination would be %llu, past the %llu this program "
                          "feeds: pairwise instead (every two arguments' end values in every pairing, all smallest, all "
                          "largest)",
                          f.reg->name, f.endsPairwiseOf, g_maxEndCombos);
            details.push_back(line);
        }
        if (f.endsTooMany) {
            std::snprintf(line, sizeof(line),
                          "  %s: the game's end values: %llu combinations in a report that took them past the %llu this "
                          "program feeds",
                          f.reg->name, f.endsTooMany, g_maxEndCombos);
            details.push_back(line);
            incomplete.push_back(std::string(f.reg->name) + " end values");
        }
        if (f.paired && f.endReports == 0 && !cfg.gameRanges.empty()) {
            // Rows declared but no report of the game's gives the arguments: no row was fed.
            details.push_back(std::string("  ") + f.reg->name +
                              ": PAIRED ARGUMENTS: no report of the game's gives its arguments, so no declared row was "
                              "fed");
            incomplete.push_back(std::string(f.reg->name) + " end values paired");
        }
        if (!f.endCompared.empty()) {
            const int n = f.slots; // (the last one this's object number, when there are objects)
            size_t compared = 0, faultedOutside = 0, faultedUnpaired = 0;
            std::string missing, faulted, faultedNoRow;
            int shown = 0, shownFaulted = 0, shownNoRow = 0;
            auto values = [&](size_t k) {
                std::string s = "(";
                for (int a = 0; a < n; ++a) {
                    s += (a ? ", " : "") + std::to_string(f.endValues.At(k, a));
                }
                return s + ")";
            };
            for (size_t k = 0; k < f.endCompared.size(); ++k) {
                if (f.endCompared[k]) {
                    ++compared;
                }
                else if (f.endFaultOutside[k]) {
                    // Outside the game's range and faulting the same way in both: the original cannot run it.
                    ++faultedOutside;
                    if (shownFaulted++ < 5) {
                        faulted += std::string(faulted.empty() ? "" : ", ") + values(k);
                    }
                }
                else if (f.paired && f.endFaultUnpaired[k]) {
                    // Paired arguments in no row, faulting the same way in both: the game never calls it so.
                    ++faultedUnpaired;
                    if (shownNoRow++ < 5) {
                        faultedNoRow += std::string(faultedNoRow.empty() ? "" : ", ") + values(k);
                    }
                }
                else if (shown++ < 5) {
                    missing += std::string(missing.empty() ? "" : ", ") + values(k);
                }
            }
            std::snprintf(line, sizeof(line),
                          "  %s: the game's end values: %zu combination(s) from %d report(s), %zu compared, "
                          "%ld differences",
                          f.reg->name, f.endCompared.size(), f.endReports, compared,
                          f.ends.differences + f.endsAll.differences);
            details.push_back(line);
            if (faultedOutside) {
                details.push_back(std::string("  ") + f.reg->name +
                                  ": the game's end values outside its range on which both sides fault at the same "
                                  "place (the original cannot run them; not compared, counted apart): " +
                                  std::to_string(faultedOutside) + ", e.g. " + faulted);
            }
            if (faultedUnpaired) {
                details.push_back(std::string("  ") + f.reg->name +
                                  ": the game's end values inside its range whose paired arguments are in no row, on "
                                  "which both sides fault at the same place (no call of the game's; not compared, "
                                  "counted apart): " +
                                  std::to_string(faultedUnpaired) + ", e.g. " + faultedNoRow);
            }
            if (compared + faultedOutside + faultedUnpaired < f.endCompared.size()) {
                details.push_back(std::string("  ") + f.reg->name + ": END VALUES NOT COMPARED: " +
                                  std::to_string(f.endCompared.size() - compared - faultedOutside - faultedUnpaired) +
                                  " of " + std::to_string(f.endCompared.size()) + ", e.g. " + missing);
                incomplete.push_back(std::string(f.reg->name) + " end values");
            }
            if (f.paired) {
                // The rows: how many combinations have one (only those can be in the domain), and every end value of
                // the game's on a paired argument in some row.
                size_t withRow = 0;
                for (char c : f.endPaired) {
                    withRow += c != 0;
                }
                std::string args;
                for (int i = 0; i < f.paired->argCount; ++i) {
                    args += (i ? ", " : "") + std::to_string(f.paired->args[i] + 1);
                }
                details.push_back(std::string("  ") + f.reg->name + ": the game's end values: arguments " + args +
                                  " paired, " + std::to_string(f.paired->rowCount) + " row(s) declared; " +
                                  std::to_string(withRow) + " combination(s) with a row" +
                                  (f.pairedPairwise ? " (pairwise)" : "") + ", the other " +
                                  std::to_string(f.endCompared.size() - withRow) +
                                  " out of the domain");
                if (!f.pairedMissing.empty()) {
                    std::string m;
                    for (size_t i = 0; i < f.pairedMissing.size() && i < 5; ++i) {
                        m += (i ? "; " : "") + f.pairedMissing[i];
                    }
                    details.push_back(std::string("  ") + f.reg->name + ": PAIRED ARGUMENTS: " +
                                      std::to_string(f.pairedMissing.size()) +
                                      " end value(s) of the game's in no declared row, e.g. " + m);
                    incomplete.push_back(std::string(f.reg->name) + " end values paired");
                }
                if (f.pairedTooMany) {
                    std::snprintf(line, sizeof(line),
                                  "  %s: the game's end values with the declared rows: %llu combinations in a report "
                                  "that took them past the %llu this program feeds",
                                  f.reg->name, f.pairedTooMany, g_maxEndCombos);
                    details.push_back(line);
                    incomplete.push_back(std::string(f.reg->name) + " end values paired");
                }
            }
            if (f.endsDomain || f.paired) {
                // The state judged: how many end values inside the game's range it took out of the domain, by phase;
                // every combination inside the game's range (with a row, when arguments are paired) compared in the
                // domain at least once, and at least one such combination.
                std::string by;
                for (size_t p = 0; p < f.endsOutByState.size(); ++p) {
                    by += std::string(p ? ", " : "") + (p ? "snapshot " + std::to_string(p) : std::string("synthetic")) +
                          " " + std::to_string(f.endsOutByState[p]);
                }
                if (f.endsDomain) {
                    details.push_back(std::string("  ") + f.reg->name +
                                      ": the game's end values with arguments inside its range taken out of the "
                                      "domain by the state: " + by);
                }
                size_t inside = 0, never = 0;
                std::string neverText;
                for (size_t k = 0; k < f.endCompared.size(); ++k) {
                    inside += f.endInside[k] != 0;
                    if (f.endInside[k] && !f.endInDomain[k]) {
                        if (never++ < 5) {
                            neverText += std::string(neverText.empty() ? "" : ", ") + "(";
                            for (int a = 0; a < n; ++a) {
                                neverText +=
                                    (a ? ", " : "") + std::to_string(f.endValues.At(k, a));
                            }
                            neverText += ")";
                        }
                    }
                }
                if (never) {
                    details.push_back(std::string("  ") + f.reg->name + ": END VALUES NEVER COMPARED IN THE DOMAIN: " +
                                      std::to_string(never) + " of " + std::to_string(inside) +
                                      " inside the game's range, e.g. " + neverText);
                    incomplete.push_back(std::string(f.reg->name) + " end values domain");
                }
                if (f.paired && !inside) {
                    details.push_back(std::string("  ") + f.reg->name +
                                      ": PAIRED ARGUMENTS: no combination with a declared row inside the game's range");
                    incomplete.push_back(std::string(f.reg->name) + " end values paired");
                }
            }
        }
        for (const Stats *e : {&f.ends, &f.endsAll}) {
            for (const Diff &d : e->diffs) {
                details.push_back(std::string("  ") + f.reg->name + ": " + d.text);
            }
            for (const std::string &r : e->rangeErrors) {
                details.push_back(std::string("  ") + f.reg->name + ": " + r);
            }
            if (e->markOutOfRange) {
                s.Fail(std::string(f.reg->name) + " reached a mark outside its Branches(n)");
            }
            if (e->voided) {
                details.push_back(std::string("  ") + f.reg->name + ": end values on which the original was stuck, " +
                                  "not compared: " + std::to_string(e->voided));
                incomplete.push_back(std::string(f.reg->name) + " stuck inputs");
            }
            if (e->callsOnlyDifferences) {
                details.push_back(std::string("  ") + f.reg->name +
                                  ": THE CALLS MADE DIFFER WHILE THE RESULT IS THE SAME in " +
                                  std::to_string(e->callsOnlyDifferences) + " call(s) of the game's end values");
            }
            totalDiffs += e->differences;
        }
        if (markFiles) {
            int reachedInGame = 0, alsoHere = 0;
            for (size_t k = 0; k < gameMarks.size(); ++k) {
                if (gameMarks[k] > 0) {
                    ++reachedInGame;
                    alsoHere += st.marks[k] > 0;
                }
            }
            details.push_back(std::string("  ") + f.reg->name + ": marks reached in the game (" +
                              std::to_string(markFiles) + " report(s)): " + std::to_string(reachedInGame) + " of " +
                              std::to_string(nm) + ", all of them here too: " +
                              (alsoHere == reachedInGame ? "yes" : "NO"));
        }
        for (const auto &g : cfg.gameRanges) {
            if (g.first != f.reg->name) {
                continue;
            }
            std::string why;
            if (ReportSlots(f, g.second, rlo, rhi, &why) > 0) {
                for (int i = 0; i < f.slots; ++i) {
                    if (f.bufferSlot[i]) {
                        continue;
                    }
                    const bool outside = !st.argSeen || rlo[i] < st.argMin[i] || rhi[i] > st.argMax[i];
                    if (outside) {
                        std::snprintf(line, sizeof(line),
                                      "  %s: OUTSIDE THE GENERATED RANGE: %s in the game %ld .. %ld, "
                                      "generated %ld .. %ld (%s)",
                                      f.reg->name, SlotName(f, i).c_str(), static_cast<long>(rlo[i]),
                                      static_cast<long>(rhi[i]), st.argSeen ? static_cast<long>(st.argMin[i]) : 0L,
                                      st.argSeen ? static_cast<long>(st.argMax[i]) : 0L, g.second.file.c_str());
                        details.push_back(line);
                        incomplete.push_back(std::string(f.reg->name) + " arguments");
                    }
                }
            }
            for (size_t k = 0; k < g.second.branches.size() && k < static_cast<size_t>(nm); ++k) {
                if (g.second.branches[k] > 0 && st.marks[k] == 0) {
                    details.push_back(std::string("  ") + f.reg->name + ": mark " + std::to_string(k) +
                                      " reached in the game (" + g.second.file + ") but not here");
                }
            }
        }
    }
    // A snapshot on which a function was never compared (every call faulted or was cut short in both sides) leaves that
    // snapshot's result for the function empty.
    for (const Fn &f : s.fns) {
        for (size_t p = 1; p <= cfg.snapshots.size(); ++p) {
            if ((p < f.st.comparedByPhase.size() ? f.st.comparedByPhase[p] : 0) == 0) {
                details.push_back(std::string("  ") + f.reg->name + ": no compared call on the snapshot " +
                                  Narrow(cfg.snapshots[p - 1].path));
                incomplete.push_back(std::string(f.reg->name) + " snapshots");
            }
        }
    }
    // A function of the game's reports that is not compared here (another build's, or left out with --only).
    for (const auto &g : cfg.gameRanges) {
        bool known = false;
        for (const Fn &f : s.fns) {
            known = known || g.first == f.reg->name;
        }
        if (!known && std::find(s.notes.begin(), s.notes.end(), "the game's reports name " + g.first +
                                                                     ", not compared here") == s.notes.end()) {
            s.notes.push_back("the game's reports name " + g.first + ", not compared here");
        }
    }
    // A larger run: how many compared calls of each function went past the game's own counts, by a record number among
    // the listed arguments or by the original reaching the memory past the game's records (none: the larger layout was
    // not tried, whatever else was compared).
    for (const Fn &f : s.fns) {
        if (!s.larger) {
            break;
        }
        details.push_back(std::string("  ") + f.reg->name + ": " + std::to_string(f.st.pastCount) + " of " +
                          std::to_string(f.st.compared) +
                          " compared calls with a record number past the game's count (the larger tables: " +
                          std::to_string(f.st.pastByArg) + " by an argument, " + std::to_string(f.st.pastByReach) +
                          " by the original reaching a page past the game's records)");
        if (f.st.pastCount == 0 && !cfg.probes) {
            incomplete.push_back(std::string(f.reg->name) + " past the game's count");
        }
        // A hook looks at the records past the game's counts by itself: with a record number among the arguments, only
        // such a number past the count shows that the function takes one.
        const bool byNumber = std::any_of(f.largerArgs.begin(), f.largerArgs.end(),
                                          [](const LargerArg &l) { return l.arg >= 0; });
        if (!s.hooks.empty() && byNumber && f.st.pastCount != 0 && f.st.pastByArg == 0 && !cfg.probes) {
            incomplete.push_back(std::string(f.reg->name) + " with a record number past the game's count");
        }
        const auto declares = [&](size_t i) {
            bool all = s.hooks[i].markCount > 0;
            for (int m = 0; m < s.hooks[i].markCount; ++m) {
                all = all && Declares(f.reg->impl, s.hooks[i].marks[m]);
            }
            return all;
        };
        bool marked = false, reached = false;
        for (size_t i = 0; i < s.hooks.size() && !cfg.probes; ++i) {
            marked = marked || declares(i);
            reached = reached || (declares(i) && f.st.hookCalls[i] > 0);
        }
        if (marked && !reached) {
            details.push_back(std::string("  ") + f.reg->name + ": it declares what the hooks of the larger layout "
                              "write, and no compared call went through one of them");
            incomplete.push_back(std::string(f.reg->name) + " through a hook whose memory it declares");
        }
        for (size_t i = 0; i < s.hooks.size(); ++i) {
            // (Never through it: said when the function declares what the hook writes. Another hook with the same
            // memory may be the one it goes through, so that alone decides nothing.)
            if (!f.st.hookCalls[i] && !cfg.probes && !declares(i)) {
                continue;
            }
            if (cfg.probes && f.reg->address != s.hooks[i].address) {
                continue;
            }
            details.push_back(std::string("  ") + f.reg->name + ": through the hook of " + s.hooks[i].name + " in " +
                              std::to_string(f.st.hookCalls[i]) + " compared calls, " +
                              std::to_string(f.st.hookOther[i]) + " of them its other way");
            if (f.st.hookOther[i] == 0 && ((s.hooks[i].needed && f.st.hookCalls[i]) || cfg.probes)) {
                incomplete.push_back(std::string(f.reg->name) + " through the hook of " + s.hooks[i].name +
                                     ", never its other way");
            }
        }
    }
    for (const std::string &d : details) {
        out += d + "\n";
    }
    // Every phase: the compared calls and differences of all functions together.
    for (size_t p = 0; p <= cfg.snapshots.size(); ++p) {
        long c = 0, d = 0;
        for (const Fn &f : s.fns) {
            c += p < f.st.comparedByPhase.size() ? f.st.comparedByPhase[p] : 0;
            d += p < f.st.diffsByPhase.size() ? f.st.diffsByPhase[p] : 0;
        }
        const std::string what = p == 0 ? std::string("synthetic states") : "snapshot " + Narrow(cfg.snapshots[p - 1].path);
        std::snprintf(line, sizeof(line), "  %s: %ld compared calls, %ld differences\n", what.c_str(), c, d);
        out += line;
    }
    for (const std::string &n : s.notes) {
        out += "  note: " + n + "\n";
    }
    // The imports the original reached (in every call, compared or not), and how often one ended its call.
    {
        std::string imp;
        for (size_t i = 0; i < s.importReached.size() && i < g_imports.size(); ++i) {
            if (s.importReached[i] || s.importEnded[i]) {
                imp += (imp.empty() ? "" : ", ") + g_imports[i].name + " " + std::to_string(s.importReached[i]) +
                       (s.importEnded[i] ? " (ended the call " + std::to_string(s.importEnded[i]) + ")" : "") +
                       (g_imports[i].model >= 0 && g_imports[i].bytes >= 0 ? " [model]" : "");
            }
        }
        if (!imp.empty()) {
            out += "  imports the original reached: " + imp + "\n";
        }
    }
    if (g_trial.on) {
        std::snprintf(line, sizeof(line),
                      "  the original's faults: near 0 %ld, in the image %ld, in the memory after it %ld, below this "
                      "program elsewhere %ld, this program or above %ld; read %ld, write %ld, execute %ld\n",
                      s.faultWhere[0], s.faultWhere[1], s.faultWhere[2], s.faultWhere[3], s.faultWhere[4],
                      s.faultAccess[0], s.faultAccess[1], s.faultAccess[2]);
        out += line;
    }
    if (s.farInputs) {
        incomplete.push_back("inputs that may reach outside the image (a run that need not repeat)");
    }
    s.Check();
    std::snprintf(line, sizeof(line), "marks: %ld of %ld reached in compared calls (%zu functions)\n", reachedMarks,
                  totalMarks, s.fns.size());
    out += line;
    if (allOursFunctions) {
        std::snprintf(line, sizeof(line),
                      "every registration ours: %d function(s) that call others, %ld compared calls\n",
                      allOursFunctions, allOursCompared);
        out += line;
    }
    Verdict v;
    if (!s.invalid.empty()) {
        v.kind = Verdict::kInvalid;
        v.line = "OFFLINE: INVALID (" + s.invalid + ")";
    }
    else if (totalDiffs) {
        v.kind = Verdict::kDifferent;
        std::string fs;
        for (const Fn &f : s.fns) {
            if (f.st.differences) {
                fs += (fs.empty() ? "" : ", ") + std::string(f.reg->name) + " " + std::to_string(f.st.differences);
            }
            if (f.all.differences) {
                fs += (fs.empty() ? "" : ", ") + std::string(f.reg->name) + " with every registration ours " +
                      std::to_string(f.all.differences);
            }
            if (f.ends.differences + f.endsAll.differences) {
                fs += (fs.empty() ? "" : ", ") + std::string(f.reg->name) + " with the game's end values " +
                      std::to_string(f.ends.differences + f.endsAll.differences);
            }
        }
        v.line = "OFFLINE: DIFFERENT (" + std::to_string(totalDiffs) + " differences in " +
                 std::to_string(totalCompared) + " compared calls: " + fs + ")";
    }
    else if (!incomplete.empty()) {
        v.kind = Verdict::kIncomplete;
        std::sort(incomplete.begin(), incomplete.end());
        incomplete.erase(std::unique(incomplete.begin(), incomplete.end()), incomplete.end());
        std::string w;
        for (const std::string &i : incomplete) {
            w += (w.empty() ? "" : ", ") + i;
        }
        v.line = "OFFLINE: INCOMPLETE (" + w + ")";
    }
    else {
        v.kind = Verdict::kSame;
        v.line = "OFFLINE: SAME (" + std::to_string(s.fns.size()) + " functions, " + std::to_string(totalCompared) +
                 " compared calls, 0 differences, " +
                 (approvedMarks == 0 ? std::string("every mark reached")
                                     : "every mark reached but " + std::to_string(approvedMarks) +
                                           " approved as not reachable") +
                 ")";
    }
    // A try-out's verdict line is its own, so that whatever reads a run's verdict finds none.
    if (!s.tryOut.empty()) {
        v.line = "TRY-OUT" + v.line.substr(std::strlen("OFFLINE"));
    }
    out += v.line + "\n";
    *text = out;
    if (json) {
        std::string j = std::string("{\"format\":1,\"complete\":") + (s.tryOut.empty() ? "true" : "false,\"try_out\":true");
        j += ",\"exe_sha256\":" + JsonString(cfg.exeSha);
        j += ",\"seed\":" + std::to_string(s.seed) + ",\"scale\":" + std::to_string(s.scale);
        j += ",\"reserved\":" + JsonString(cfg.reserved);
        if (s.larger) {
            j += ",\"larger\":{\"at\":" + std::to_string(s.extra) + ",\"bytes\":" + std::to_string(s.extraSize) +
                 ",\"moved_ranges\":" + std::to_string(core::site::g_movedCount) + "}";
        }
        j += ",\"snapshots\":[";
        for (size_t i = 0; i < cfg.snapshots.size(); ++i) {
            j += std::string(i ? "," : "") + "{\"file\":" + JsonString(Narrow(cfg.snapshots[i].path)) +
                 ",\"sha256\":" + JsonString(cfg.snapshots[i].sha) + ",\"tick\":" +
                 std::to_string(cfg.snapshots[i].tick) + "}";
        }
        j += "],\"game_reports\":[";
        for (size_t i = 0; i < cfg.gameReportFiles.size(); ++i) {
            j += std::string(i ? "," : "") + JsonString(cfg.gameReportFiles[i]);
        }
        // The imports the original reached, by slot (the text's line in its order), so that the results of
        // runs on parts of the functions can be put together into the one a single run gives.
        j += "],\"imports_reached\":[";
        bool firstImport = true;
        for (size_t i = 0; i < s.importReached.size() && i < g_imports.size(); ++i) {
            if (s.importReached[i] || s.importEnded[i]) {
                j += std::string(firstImport ? "" : ",") + "{\"slot\":" + std::to_string(i) + ",\"name\":" +
                     JsonString(g_imports[i].name) + ",\"reached\":" + std::to_string(s.importReached[i]) +
                     ",\"ended\":" + std::to_string(s.importEnded[i]) + ",\"model\":" +
                     (g_imports[i].model >= 0 && g_imports[i].bytes >= 0 ? "true" : "false") + "}";
                firstImport = false;
            }
        }
        j += "],\"verdict\":" + JsonString(v.line) + ",\"functions\":[";
        for (size_t i = 0; i < s.fns.size(); ++i) {
            const Fn &f = s.fns[i];
            const Stats &st = f.st;
            j += std::string(i ? "," : "") + "{\"switch\":" + JsonString(f.reg->name);
            j += ",\"address\":" + std::to_string(f.reg->address);
            j += ",\"kind\":" + JsonString(f.reg->impl.kind == Kind::kPure   ? "pure"
                                            : f.reg->impl.kind == Kind::kOnce ? "once"
                                                                              : "stateful");
            j += ",\"calls\":" + std::to_string(st.calls) + ",\"compared\":" + std::to_string(st.compared);
            j += ",\"compared_in_domain\":" + std::to_string(st.comparedInDomain);
            j += ",\"compared_outside_domain\":" + std::to_string(st.comparedOutOfDomain);
            j += ",\"differences\":" + std::to_string(st.differences);
            j += ",\"all_ours_compared\":" + std::to_string(f.all.compared) +
                 ",\"all_ours_differences\":" + std::to_string(f.all.differences);
            j += ",\"calls_only_differences\":" +
                 std::to_string(st.callsOnlyDifferences + f.all.callsOnlyDifferences);
            j += ",\"imports_passed\":" + std::to_string(st.importsPassed);
            j += ",\"callees\":[";
            for (size_t k = 0; k < f.callees.size(); ++k) {
                const CalleeInfo &p = f.callees[k];
                j += std::string(k ? "," : "") + "{\"name\":" + JsonString(p.name) + ",\"entered\":" +
                     std::to_string(st.calleeEntered[k]) + ",\"arguments\":" + std::to_string(p.args) + "}";
            }
            j += "]";
            j += ",\"both_fault\":" + std::to_string(st.bothFault) + ",\"truncated\":" + std::to_string(st.truncated);
            j += ",\"voided\":" + std::to_string(st.voided);
            j += ",\"eax_outside_mask\":" + std::to_string(st.eaxOutsideMask) +
                 ",\"ecx_differences\":" + std::to_string(st.ecxDiffs) +
                 ",\"edx_differences\":" + std::to_string(st.edxDiffs) +
                 ",\"flags_differences\":" + std::to_string(st.flagsDiffs);
            j += ",\"pages_written\":" + std::to_string(st.pagesWritten) +
                 ",\"same_value_pages\":" + std::to_string(st.sameValuePages);
            j += ",\"outside_declared_outside_domain\":" + std::to_string(st.rangeOutsideOutOfDomain);
            j += ",\"effect_entered\":" + std::to_string(st.effectEntered) +
                 ",\"effect_outside_declared_bytes\":" + std::to_string(st.effectBytes);
            j += ",\"stack_addresses_left\":[";
            for (size_t k = 0; k < g_stackAddresses.size(); ++k) {
                j += std::string(k ? "," : "") + "{\"address\":" + std::to_string(g_stackAddresses[k].address) +
                     ",\"effect\":" + JsonString(g_stackAddresses[k].effect) +
                     ",\"calls\":" + std::to_string(st.stackLeft[k] + f.ends.stackLeft[k]) +
                     ",\"all_ours_calls\":" + std::to_string(f.all.stackLeft[k] + f.endsAll.stackLeft[k]) + "}";
            }
            j += "]";
            j += ",\"caller_buffers_moved\":[";
            const std::vector<FrameUse> uses = FrameUses(f);
            for (size_t k = 0; k < uses.size(); ++k) {
                j += std::string(k ? "," : "") + "{\"callee\":" + JsonString(uses[k].name) +
                     ",\"entries\":" + std::to_string(uses[k].own) +
                     ",\"all_ours_entries\":" + std::to_string(uses[k].all) + "}";
            }
            j += "]";
            j += ",\"seconds\":" + std::to_string(st.seconds);
            j += ",\"all_ours_seconds\":" + std::to_string(f.all.seconds);
            if (s.larger) {
                j += ",\"past_count\":" + std::to_string(st.pastCount) +
                     ",\"past_by_arg\":" + std::to_string(st.pastByArg) +
                     ",\"past_by_reach\":" + std::to_string(st.pastByReach);
            }
            j += ",\"marks\":[";
            for (size_t k = 0; k < st.marks.size(); ++k) {
                j += std::string(k ? "," : "") + std::to_string(st.marks[k]);
            }
            j += "],\"arg_min\":[";
            for (int a = 0; st.argSeen && a < f.reg->convention.args; ++a) {
                j += std::string(a ? "," : "") + std::to_string(st.argMin[a]);
            }
            j += "],\"arg_max\":[";
            for (int a = 0; st.argSeen && a < f.reg->convention.args; ++a) {
                j += std::string(a ? "," : "") + std::to_string(st.argMax[a]);
            }
            if (HasThisSlot(f)) {
                const int k = f.slots - 1;
                j += "],\"this_number_min\":" + std::string(st.argSeen ? std::to_string(st.argMin[k]) : "null") +
                     ",\"this_number_max\":" + std::string(st.argSeen ? std::to_string(st.argMax[k]) : "null") +
                     ",\"this_buckets\":[";
                for (int b = 0; b < kBuckets; ++b) {
                    const long n = st.buckets.empty() ? 0 : st.buckets[static_cast<size_t>(k) * kBuckets + b];
                    j += std::string(b ? "," : "") + std::to_string(n);
                }
            }
            j += "],\"buckets\":[";
            for (int a = 0; a < f.reg->convention.args && a < kMaxArgs; ++a) {
                j += std::string(a ? "," : "") + "[";
                for (int b = 0; b < kBuckets; ++b) {
                    const long n = st.buckets.empty() ? 0 : st.buckets[static_cast<size_t>(a) * kBuckets + b];
                    j += std::string(b ? "," : "") + std::to_string(n);
                }
                j += "]";
            }
            size_t endsCompared = 0, endsFaultedOutside = 0;
            for (size_t k = 0; k < f.endCompared.size(); ++k) {
                endsCompared += f.endCompared[k] != 0;
                endsFaultedOutside += !f.endCompared[k] && f.endFaultOutside[k];
            }
            j += "],\"end_values\":{\"combinations\":" + std::to_string(f.endCompared.size()) + ",\"compared\":" +
                 std::to_string(endsCompared) + ",\"faulted_outside\":" + std::to_string(endsFaultedOutside) +
                 ",\"reports\":" + std::to_string(f.endReports) + ",\"too_many\":" +
                 std::to_string(f.endsTooMany) + ",\"pairwise_of\":" + std::to_string(f.endsPairwiseOf) +
                 (f.endsLeftOut ? ",\"left_out\":" + std::to_string(f.endsLeftOut) + ",\"left_out_of\":" +
                                      std::to_string(f.endsLeftOutOf)
                                : std::string()) +
                 ",\"differences\":" +
                 std::to_string(f.ends.differences + f.endsAll.differences) + "}";
            j += ",\"diffs\":[";
            for (size_t k = 0; k < st.diffs.size(); ++k) {
                j += std::string(k ? "," : "") + JsonString(st.diffs[k].text);
            }
            j += "]}";
        }
        j += "]}\n";
        *json = j;
    }
    return v;
}

// The stub of entry patch i: everything saved, the entry recorded (CalleeEntered), everything put back, then on to
// where the patch leads now (g_patchTarget[i]: the original past the patch, or our implementation).
void WritePatchStub(u8 *s, int i)
{
    u8 *p = s;
    const auto b = [&](std::initializer_list<int> bytes) {
        for (int x : bytes) {
            *p++ = static_cast<u8>(x);
        }
    };
    const auto d = [&](u32 v) {
        std::memcpy(p, &v, 4);
        p += 4;
    };
    b({0x9c, 0x60, 0xfc, 0x54, 0x68}); // pushfd; pushad; cld; push esp; push i
    d(static_cast<u32>(i));
    b({0xe8});
    d(reinterpret_cast<u32>(&CalleeEntered) - (reinterpret_cast<u32>(p) + 4));
    b({0x83, 0xc4, 0x08, 0x61, 0x9d, 0xff, 0x25}); // add esp, 8; popad; popfd; jmp [g_patchTarget + 4 i]
    d(reinterpret_cast<u32>(&g_patchTarget[i]));
}

// Whether the code at an entry jumps to the stub: a near jump, or a short one to a near jump just before the entry.
bool LeadsTo(const u8 *entry, const u8 *stub)
{
    const u8 *at = entry;
    if (at[0] == 0xeb) {
        at += 2 + static_cast<signed char>(at[1]);
    }
    if (at[0] != 0xe9) {
        return false;
    }
    std::int32_t rel = 0;
    std::memcpy(&rel, at + 1, 4);
    return at + 5 + rel == stub;
}

// Patches the entry of every callee named in a registration's Calls, and of every registration, when any function
// of the run calls others. The patches become part of the committed state (the overlay).
void InstallPatches(Session &s, const RunConfig &cfg)
{
    g_patches.clear();
    g_stackAddresses.clear();
    bool any = false;
    for (const Fn &f : s.fns) {
        any = any || f.reg->calls.count > 0;
    }
    any = any || !cfg.hooks.empty();
    if (!any || s.coverage) {
        return;
    }
    // What needs no memory to judge: the kinds of the registrations and of their callees (as the game's install).
    if (cfg.kindRules) {
        std::vector<const Replaced *> every = cfg.registrations;
        for (const Fn &f : s.fns) {
            if (std::find(every.begin(), every.end(), f.reg) == every.end()) {
                every.push_back(f.reg);
            }
        }
        const std::string why = RegistrationRules(every.data(), static_cast<int>(every.size()));
        if (!why.empty()) {
            s.Fail("the registrations: " + why);
        }
    }
    g_fx.on = false;
    const auto add = [&](DWORD address, const char *name, int args, bool thiscall, const void *ours) {
        for (size_t i = 0; i < g_patches.size(); ++i) {
            if (g_patches[i].address == address) {
                if (ours) {
                    g_patches[i].ours = ours;
                }
                if (args >= 0) {
                    g_patches[i].args = args;
                    g_patches[i].thiscall = thiscall;
                }
                return static_cast<int>(i);
            }
        }
        Patch p;
        p.address = address;
        p.name = name;
        p.args = args;
        p.thiscall = thiscall;
        p.ours = ours;
        g_patches.push_back(p);
        return static_cast<int>(g_patches.size()) - 1;
    };
    const auto bytesMatch = [&](const char *name, DWORD address, const BYTE *expect) {
        BYTE now[8]; // (with moved tables, the known bytes with the rewritten fields: core/hook/site.h)
        core::site::Expected(address, expect, now, sizeof now);
        if (std::memcmp(reinterpret_cast<const void *>(static_cast<std::uintptr_t>(address)), now, 8) != 0) {
            s.Fail(std::string(name) + ": the first bytes at " + Hex(address) + " are not the registration's");
        }
    };
    for (Fn &f : s.fns) {
        f.callees.clear();
        for (int k = 0; k < f.reg->calls.count; ++k) {
            const Callee &c = f.reg->calls.list[k];
            CalleeInfo info;
            if (c.kind == CalleeKind::kOurs) {
                const Replaced *r = c.replaced;
                bytesMatch(r->name, r->address, r->expect);
                info.name = r->name;
                info.args = r->convention.args;
                info.patch = add(r->address, r->name, info.args, r->convention.conv == Conv::kThiscall, nullptr);
                bool known = false;
                for (const Replaced *all : cfg.registrations) {
                    known = known || all == r;
                }
                if (!known) {
                    s.Fail(std::string(f.reg->name) + ": its callee " + r->name +
                           " is not one of the build's registrations (it could not be made ours)");
                }
            }
            else if (c.kind == CalleeKind::kEffect) {
                // Its arguments and how each is compared come from the registration.
                bytesMatch(c.site->name, c.site->address, c.site->expect);
                info.name = c.site->name;
                info.args = c.convention.args;
                info.patch = add(c.site->address, c.site->name, info.args, c.convention.conv == Conv::kThiscall,
                                 nullptr);
                for (const Replaced *r : cfg.registrations) {
                    if (r->address == c.site->address) {
                        // (The game's install refuses it: an Effect callee is the original.)
                        s.Fail(std::string(f.reg->name) + ": its Effect callee " + c.site->name +
                               " is a registration of the build (" + r->name + ")");
                    }
                }
                Patch &p = g_patches[static_cast<size_t>(info.patch)];
                p.effect = true;
                std::memcpy(p.ways, c.record, sizeof(p.ways));
                g_fx.on = true;
            }
            else {
                bytesMatch(c.site->name, c.site->address, c.site->expect);
                info.name = c.site->name;
                bool thisCompared = false;
                for (const CalleeArgs &a : cfg.calleeArgs) {
                    if (info.name == a.name) {
                        info.args = a.args;
                        thisCompared = a.self == CalleeThis::kCompared;
                        info.self = a.self;
                    }
                }
                info.patch = add(c.site->address, c.site->name, info.args, thisCompared, nullptr);
            }
            f.callees.push_back(info);
        }
    }
    for (const Replaced *r : cfg.registrations) {
        bytesMatch(r->name, r->address, r->expect);
        add(r->address, r->name, -1, false, r->impl.fn);
    }
    // The larger layout's hooks. The game refuses a replacement on a hooked function, so a build that has one is not
    // what this run would compare; nor can an Effect callee be hooked (its entry is watched here).
    s.hooks.clear();
    for (const LargerHook &h : cfg.hooks) {
        bytesMatch(h.name, h.address, h.expect);
        const int i = add(h.address, h.name, -1, false, nullptr);
        Patch &p = g_patches[static_cast<size_t>(i)];
        if ((p.ours && !cfg.probes) || p.effect || p.hook >= 0 || !h.detour || !h.original || !h.otherWay ||
            s.hooks.size() >= static_cast<size_t>(kMaxHooks)) {
            s.Fail(std::string("a hook of the larger layout is on ") + p.name +
                   (p.ours ? ", which is a registration of the build"
                    : p.effect ? ", which is an Effect callee"
                               : ", which has one already, or it is not complete, or there are too many"));
            continue;
        }
        p.hook = static_cast<int>(s.hooks.size());
        s.hooks.push_back(h);
    }
    // The callees' caller buffers. (Declare checks the rows of the functions being compared; a run of every function
    // checks them all.)
    for (const BufferArg &b : cfg.bufferArgs) {
        const auto take = [&](const Replaced *r) {
            for (Patch &p : g_patches) {
                if (std::strcmp(r->name, b.name) != 0 || p.address != r->address) {
                    continue;
                }
                if (b.arg >= 0 && b.arg < kMaxArgs) {
                    p.bufferSize[b.arg] = b.size;
                    p.bufferRead[b.arg] = !b.writeOnly;
                    if (b.countArg >= 0 && b.countArg < r->convention.args && b.countArg < kEventArgs - 1 && b.each) {
                        p.bufferCount[b.arg] = b.countArg + 1;
                        p.bufferEach[b.arg] = b.each;
                    }
                }
                else if (b.arg == -1) {
                    p.thisBuffer = b.size;
                }
            }
        };
        for (const Replaced *r : cfg.registrations) {
            take(r);
        }
        for (const Fn &f : s.fns) {
            take(f.reg);
        }
    }
    for (Fn &f : s.fns) {
        for (CalleeInfo &c : f.callees) {
            const Patch &p = g_patches[static_cast<size_t>(c.patch)];
            c.readsBuffer = p.thisBuffer != 0 ||
                            std::any_of(std::begin(p.bufferRead), std::end(p.bufferRead), [](bool b) { return b; });
        }
    }
    // The dwords a stack address may be left in: each in the image, its callee an Effect callee of a registration (a
    // mistyped name would otherwise allow nothing without a word). One that is not is not followed. The same dword may
    // be listed for two callees; two dwords that share bytes may not.
    for (const StackAddress &a : cfg.stackAddresses) {
        bool named = false;
        const auto look = [&](const Replaced *r) {
            for (int k = 0; k < r->calls.count; ++k) {
                const Callee &c = r->calls.list[k];
                named = named || (c.kind == CalleeKind::kEffect && std::strcmp(c.site->name, a.effect) == 0);
            }
        };
        for (const Replaced *r : cfg.registrations) {
            look(r);
        }
        for (const Fn &f : s.fns) {
            look(f.reg);
        }
        if (!named) {
            s.Fail(std::string("a stack address is allowed for ") + a.effect + ", which is no registration's Effect callee");
        }
        else if (a.address < s.base || a.address - s.base > s.size - 4) {
            s.Fail("a stack address is allowed at " + Hex(a.address) + ", which is not in the image");
        }
        else if (std::any_of(g_stackAddresses.begin(), g_stackAddresses.end(), [&](const StackAddress &b) {
                     return a.address != b.address && a.address - b.address + 3u < 7u;
                 })) {
            s.Fail("a stack address is allowed at " + Hex(a.address) + ", which shares bytes with another one listed");
        }
        else if (g_stackAddresses.size() >= static_cast<size_t>(kMaxStackAddresses)) {
            s.Fail("more stack addresses are allowed than the tool follows");
        }
        else {
            g_stackAddresses.push_back(a);
        }
    }
    // An argument count given for a callee no registration names is a mistake (a mistyped name would otherwise
    // leave that callee's arguments uncompared without a word).
    for (const CalleeArgs &a : cfg.calleeArgs) {
        bool named = false;
        const auto look = [&](const Replaced *r) {
            for (int k = 0; k < r->calls.count; ++k) {
                const Callee &c = r->calls.list[k];
                named = named || (c.kind == CalleeKind::kTwice && std::strcmp(c.site->name, a.name) == 0);
            }
        };
        for (const Replaced *r : cfg.registrations) {
            look(r);
        }
        for (const Fn &f : s.fns) {
            look(f.reg);
        }
        if (!named) {
            s.Fail(std::string("an argument count is given for ") + a.name + ", which no registration calls");
        }
    }
    for (Fn &f : s.fns) { // (a run of some of the build's functions: they are registrations too)
        f.ownPatch = add(f.reg->address, f.reg->name, -1, false, f.reg->impl.fn);
    }
    const auto giveUp = [&] {
        g_patches.clear();
        for (Fn &f : s.fns) {
            f.ownPatch = -1;
        }
    };
    if (!s.invalid.empty()) {
        giveUp();
        return;
    }
    if (!g_patchCode) {
        g_patchCode = static_cast<u8 *>(VirtualAlloc(nullptr, kMaxPatches * 32, MEM_RESERVE | MEM_COMMIT,
                                                     PAGE_EXECUTE_READWRITE));
    }
    if (g_fx.on && !g_fxReturnStub) {
        // Where an Effect callee returns to: a slot for the real return address, everything saved, EffectReturned
        // (the address into the slot), everything put back, ret.
        g_fxReturnStub = static_cast<u8 *>(VirtualAlloc(nullptr, 64, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
        g_fx.ref = static_cast<u8 *>(VirtualAlloc(nullptr, static_cast<size_t>(kFxMaxRef) * kPage,
                                                  MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (g_fxReturnStub && g_fx.ref) {
            u8 *p = g_fxReturnStub;
            for (int x : {0x6a, 0x00, 0x9c, 0x60, 0xfc, 0xe8}) { // push 0; pushfd; pushad; cld; call
                *p++ = static_cast<u8>(x);
            }
            const u32 rel = reinterpret_cast<u32>(&EffectReturned) - (reinterpret_cast<u32>(p) + 4);
            std::memcpy(p, &rel, 4);
            p += 4;
            for (int x : {0x89, 0x44, 0x24, 0x24, 0x61, 0x9d, 0xc3}) { // mov [esp+36], eax; popad; popfd; ret
                *p++ = static_cast<u8>(x);
            }
            FlushInstructionCache(GetCurrentProcess(), g_fxReturnStub, 64);
        }
        else {
            s.Fail("no memory for the Effect callees' return");
        }
    }
    s.fxPages.reserve(s.watchBuf.size());
    if (g_patches.size() > static_cast<size_t>(kMaxPatches)) {
        s.Fail("the build has " + std::to_string(g_patches.size()) + " entries to patch (its registrations and the "
               "callees that are still the original), the tool patches at most " + std::to_string(kMaxPatches));
        giveUp();
        return;
    }
    const MH_STATUS init = MH_Initialize();
    if (!g_patchCode || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED)) {
        s.Fail("the entry patches could not be set up");
        giveUp();
        return;
    }
    const std::vector<u8> before(s.img, s.img + s.size);
    for (size_t i = 0; i < g_patches.size(); ++i) {
        Patch &p = g_patches[i];
        u8 *stub = g_patchCode + 32 * i;
        WritePatchStub(stub, static_cast<int>(i));
        void *target = reinterpret_cast<void *>(static_cast<std::uintptr_t>(p.address));
        if (MH_CreateHook(target, stub, &p.trampoline) != MH_OK || MH_QueueEnableHook(target) != MH_OK) {
            s.Fail("the entry of " + p.name + " at " + Hex(p.address) + " could not be patched");
            break;
        }
        if (p.hook >= 0) {
            const LargerHook &h = s.hooks[static_cast<size_t>(p.hook)];
            *h.original = p.trampoline;
            p.detour = h.detour;
        }
        g_patchTarget[i] = p.Onward();
    }
    // All of them in one go: MinHook lists every thread of the machine once for each time it is told to write, and
    // one entry at a time that list took nearly all of a short run's time. Each entry is looked at afterwards.
    if (s.invalid.empty() && MH_ApplyQueued() != MH_OK) {
        s.Fail("the entry patches could not be written");
    }
    if (s.skewPatch && s.invalid.empty() && s.Owned(g_patches[0].address, 8)) {
        ++s.img[g_patches[0].address - s.base + 1];
    }
    for (size_t i = 0; s.invalid.empty() && i < g_patches.size(); ++i) {
        Patch &p = g_patches[i];
        const u8 *target = reinterpret_cast<const u8 *>(static_cast<std::uintptr_t>(p.address));
        std::memcpy(p.patched, target, 8);
        if (!LeadsTo(target, g_patchCode + 32 * i)) {
            s.Fail("the entry of " + p.name + " does not start with the patch's jump");
        }
    }
    FlushInstructionCache(GetCurrentProcess(), g_patchCode, kMaxPatches * 32);
    for (DWORD k = 0; k < s.size; ++k) {
        if (s.img[k] != before[k]) {
            s.overlay.push_back({s.base + k, s.img[k]});
        }
    }
    s.ApplyOverlay();
    s.CheckPatches();
}

void RemovePatches(Session &s)
{
    const auto target = [](const Patch &p) { return reinterpret_cast<void *>(static_cast<std::uintptr_t>(p.address)); };
    for (const Patch &p : g_patches) {
        MH_QueueDisableHook(target(p));
    }
    MH_ApplyQueued();
    for (const Patch &p : g_patches) {
        MH_RemoveHook(target(p));
        if (p.detour) {
            *s.hooks[static_cast<size_t>(p.hook)].original = nullptr;
        }
    }
    g_patches.clear();
    g_fx.on = false;
    for (Fn &f : s.fns) {
        f.ownPatch = -1;
    }
    s.overlay.clear();
}

// A coverage run: the straight runs of each registration's code, and of each of its callees that is still the
// original, each with a breakpoint while that function's inputs run.
void MapCoverage(Session &s)
{
    g_cover.clear();
    s.coverMaps.clear();
    s.coverRows.clear();
    s.coverEntries.clear();
    s.coverRowFn.clear();
    const auto addRow = [&](const std::string &name, DWORD entry, int fn) {
        DWORD lo = 0, hi = 0, characteristics = 0;
        if (!s.SectionOf(entry, &lo, &hi, &characteristics)) {
            s.Fail(name + ": its code is not in the image (coverage needs the image's code)");
            return;
        }
        const int row = static_cast<int>(s.coverRows.size());
        s.coverRows.push_back(name);
        s.coverEntries.push_back(entry);
        s.coverRowFn.push_back(fn);
        s.coverMaps.push_back(MapFunction(entry, lo, hi));
        for (const CodeBlock &b : s.coverMaps.back().blocks) {
            bool known = false;
            for (const CoverBlock &c : g_cover) {
                known = known || c.start == b.start;
            }
            if (known) {
                continue; // code two rows share is measured in the first
            }
            CoverBlock c;
            c.start = b.start;
            c.size = b.size;
            c.row = row;
            c.original = s.initial[b.start - s.base];
            g_cover.push_back(c);
        }
    };
    for (size_t i = 0; i < s.fns.size(); ++i) {
        const Replaced *r = s.fns[i].reg;
        addRow(r->name, r->address, static_cast<int>(i));
        for (int k = 0; k < r->calls.count; ++k) {
            const Callee &c = r->calls.list[k];
            if (c.kind == CalleeKind::kTwice) {
                addRow(std::string(r->name) + " > " + c.site->name, c.site->address, static_cast<int>(i));
            }
        }
    }
    for (DWORD a : g_trial.cover) {
        if (!s.fns.empty()) {
            addRow(std::string(s.fns[0].reg->name) + " > " + Hex(a), a, 0);
        }
    }
    std::sort(g_cover.begin(), g_cover.end(),
              [](const CoverBlock &a, const CoverBlock &b) { return a.start < b.start; });
    g_coverHits.reserve(g_cover.size() + 1);
    g_coverShadow = s.shadow;
    g_coverBase = s.base;
}

// The combinations of the game's end values of a registration (offline.h): each report's smallest and largest value of
// each argument, each plus and minus one (those that are 32-bit values), every combination; the same combination from
// two reports once. When every combination of the reports would be more than this program feeds (a report that
// alone is more, or the reports one after another going past it), each report gets the pairwise combinations instead
// (PairwiseEnds); pairwise ones going past it are left out and the function's end values are INCOMPLETE.
void PrepareEnds(Session &s, Fn &f, const RunConfig &cfg)
{
    const int n = std::min(f.slots, kSlots);
    EndTable &combos = f.endValues;
    combos.Start(n);
    struct Report {
        std::string file;
        std::vector<std::vector<s32>> values;
        std::vector<s32> lo, hi;
        unsigned long long count = 1; // every combination (at most the limit plus one)
        unsigned long long all = 1;   // every combination (at most 2^62)
        unsigned long long open = 1;  // the same without the ranges for the end values only
    };
    std::vector<Report> reports;
    s32 glo[kSlots], ghi[kSlots];
    for (const auto &g : cfg.gameRanges) {
        std::string why;
        if (g.first != f.reg->name || n == 0 || ReportSlots(f, g.second, glo, ghi, &why) <= 0) {
            continue; // (a report that called it without a range of this is INCOMPLETE: Decide)
        }
        ++f.endReports;
        Report r;
        r.file = g.second.file;
        std::vector<std::vector<s32>> &values = r.values;
        values.resize(static_cast<size_t>(n));
        unsigned long long &count = r.count;
        for (int a = 0; a < n; ++a) {
            size_t leftOut = 0; // the values a range for the end values only takes away
            if (f.bufferSlot[a]) {
                // A caller buffer: one value, replaced by the buffer when fed.
                glo[a] = ghi[a] = 0;
                values[static_cast<size_t>(a)].push_back(0);
            }
            else {
                // (this's object number: one object below and above each end, on the objects.)
                // (An argument given as an entry: one entry below and above each end, on the entries and 0 when
                // allowed.)
                const bool self = a >= f.reg->convention.args;
                const ArgEntries *e = !self && a < kMaxArgs ? f.entries[a] : nullptr;
                // (An argument with a declared range: kept inside it.)
                const ArgRange *ranged = !self && a < kMaxArgs ? f.ranges[a] : nullptr;
                std::vector<long long> left;
                for (long long base : {static_cast<long long>(glo[a]), static_cast<long long>(ghi[a])}) {
                    for (long long d = -1; d <= 1; ++d) {
                        const long long v = base + d;
                        if (self     ? (v >= 0 && v < f.objectTotal)
                            : e      ? (v >= (e->zero ? -1 : 0) && v < e->count)
                            : ranged ? (v >= ranged->lo && v <= ranged->hi)
                                     : (v >= -2147483648ll && v <= 2147483647ll)) {
                            values[static_cast<size_t>(a)].push_back(static_cast<s32>(v));
                        }
                        else if (ranged && ranged->endsOnly && v >= -2147483648ll && v <= 2147483647ll) {
                            left.push_back(v);
                        }
                    }
                }
                std::sort(left.begin(), left.end());
                leftOut = static_cast<size_t>(std::unique(left.begin(), left.end()) - left.begin());
            }
            auto &v = values[static_cast<size_t>(a)];
            std::sort(v.begin(), v.end());
            v.erase(std::unique(v.begin(), v.end()), v.end());
            r.open = std::min<unsigned long long>(r.open * (v.size() + leftOut), 1ull << 62);
            count = std::min<unsigned long long>(count * v.size(), g_maxEndCombos + 1);
            r.all = std::min<unsigned long long>(r.all * v.size(), 1ull << 62);
            r.lo.push_back(glo[a]);
            r.hi.push_back(ghi[a]);
            if (!f.gameRange) {
                f.gameMin[a] = glo[a];
                f.gameMax[a] = ghi[a];
            }
            else {
                f.gameMin[a] = std::min(f.gameMin[a], glo[a]);
                f.gameMax[a] = std::max(f.gameMax[a], ghi[a]);
            }
        }
        f.gameRange = true;
        reports.push_back(std::move(r));
    }
    // Would every combination be fed? (The reports one after another, as they are fed below.)
    bool pairwise = false;
    unsigned long long fed = 0, every = 0;
    for (const Report &r : reports) {
        every = std::min<unsigned long long>(every + r.all, 1ull << 62);
        if (r.open != r.all) {
            f.endsLeftOut = std::min<unsigned long long>(f.endsLeftOut + (r.open - r.all), 1ull << 62);
            f.endsLeftOutOf = std::min<unsigned long long>(f.endsLeftOutOf + r.open, 1ull << 62);
        }
        if (r.count > g_maxEndCombos || fed + r.count > g_maxEndCombos) {
            pairwise = true;
        }
        else {
            fed += r.count;
        }
    }
    if (pairwise) {
        f.endsPairwiseOf = every;
    }
    // The values each argument can have in the table: the reports', and the paired arguments' cells' ends (below).
    for (int a = s.endUnlisted ? 1 : 0; a < n; ++a) {
        for (const Report &r : reports) {
            combos.Values(a, r.values[static_cast<size_t>(a)]);
        }
    }
    for (int i = 0; f.paired && !reports.empty() && i < f.paired->argCount; ++i) {
        std::vector<s32> ends;
        for (int k = 0; k < f.paired->rowCount; ++k) {
            const PairedValue &c = f.paired->rows[static_cast<size_t>(k) * static_cast<size_t>(f.paired->argCount) +
                                                  static_cast<size_t>(i)];
            ends.push_back(c.lo);
            ends.push_back(c.hi);
        }
        combos.Values(f.paired->args[i], ends);
    }
    // Every combination of the values, the last argument's changing first.
    const auto each = [n](const std::vector<std::vector<s32>> &values, unsigned long long count, const auto &feed) {
        std::vector<size_t> at(static_cast<size_t>(n), 0);
        std::vector<s32> c(static_cast<size_t>(n));
        for (unsigned long long k = 0; k < count; ++k) {
            for (int a = 0; a < n; ++a) {
                c[static_cast<size_t>(a)] = values[static_cast<size_t>(a)][at[static_cast<size_t>(a)]];
            }
            feed(c);
            for (int a = n - 1; a >= 0; --a) {
                if (++at[static_cast<size_t>(a)] < values[static_cast<size_t>(a)].size()) {
                    break;
                }
                at[static_cast<size_t>(a)] = 0;
            }
        }
    };
    for (const Report &r : reports) {
        const std::vector<std::vector<s32>> &values = r.values;
        if (pairwise) {
            const std::vector<std::vector<s32>> rows = PairwiseEnds(values, r.lo, r.hi);
            if (combos.Rows() + rows.size() > g_maxEndCombos) {
                f.endsTooMany = std::max<unsigned long long>(f.endsTooMany, rows.size());
                continue;
            }
            for (const std::vector<s32> &c : rows) {
                combos.Add(c);
            }
            continue;
        }
        // The same end values as an earlier report's: the same combinations, which the unique below would take out again.
        // Left out here, because the program's address space is short (many reports of one save have equal ranges).
        const Report *const end = &r;
        if (std::any_of(static_cast<const Report *>(reports.data()), end,
                        [&values](const Report &earlier) { return earlier.values == values; })) {
            continue;
        }
        each(values, r.count, [&combos](const std::vector<s32> &c) { combos.Add(c); });
    }
    // Paired arguments: besides the combinations above, each report's end values with the paired arguments one of the
    // rows. A row's range of values (a cell lo .. hi) gives its two ends and the report's end values of that argument
    // inside it, in every combination over the row's cells (its sub-rows). The first paired argument stands for the
    // sub-row (its number), the others for nothing, so that the pairwise combinations keep the sub-rows whole; each put
    // in after.
    const PairedArgs *p = f.paired;
    const auto cell = [p](int row, int i) {
        return p->rows[static_cast<size_t>(row) * static_cast<size_t>(p->argCount) + static_cast<size_t>(i)];
    };
    std::vector<std::vector<s32>> sub; // (of the report being prepared)
    const auto subValue = [&sub](int row, int i) { return sub[static_cast<size_t>(row)][static_cast<size_t>(i)]; };
    if (p) {
        for (const Report &r : reports) {
            for (int i = 0; i < p->argCount; ++i) {
                const int a = p->args[i];
                for (int end = 0; end < 2; ++end) {
                    const s32 v = end ? r.hi[static_cast<size_t>(a)] : r.lo[static_cast<size_t>(a)];
                    bool found = false;
                    for (int k = 0; k < p->rowCount && !found; ++k) {
                        found = cell(k, i).lo <= v && v <= cell(k, i).hi;
                    }
                    if (!found) {
                        f.pairedMissing.push_back(r.file + ": argument " + std::to_string(a + 1) + "'s " +
                                                  (end ? "largest" : "smallest") + " value " + std::to_string(v));
                    }
                }
            }
            sub.clear();
            for (int k = 0; k < p->rowCount; ++k) {
                std::vector<std::vector<s32>> cells(static_cast<size_t>(p->argCount));
                for (int i = 0; i < p->argCount; ++i) {
                    auto &c = cells[static_cast<size_t>(i)];
                    c = {cell(k, i).lo, cell(k, i).hi};
                    for (s32 v : r.values[static_cast<size_t>(p->args[i])]) {
                        if (cell(k, i).lo <= v && v <= cell(k, i).hi) {
                            c.push_back(v);
                        }
                    }
                    std::sort(c.begin(), c.end());
                    c.erase(std::unique(c.begin(), c.end()), c.end());
                }
                std::vector<size_t> at(static_cast<size_t>(p->argCount), 0);
                for (;;) {
                    std::vector<s32> one(static_cast<size_t>(p->argCount));
                    for (int i = 0; i < p->argCount; ++i) {
                        one[static_cast<size_t>(i)] = cells[static_cast<size_t>(i)][at[static_cast<size_t>(i)]];
                    }
                    sub.push_back(std::move(one));
                    int i = p->argCount - 1;
                    for (; i >= 0; --i) {
                        if (++at[static_cast<size_t>(i)] < cells[static_cast<size_t>(i)].size()) {
                            break;
                        }
                        at[static_cast<size_t>(i)] = 0;
                    }
                    if (i < 0) {
                        break;
                    }
                }
            }
            std::sort(sub.begin(), sub.end());
            sub.erase(std::unique(sub.begin(), sub.end()), sub.end());
            if (sub.empty()) {
                continue; // no row to feed (a list without rows is refused before this; kept safe all the same)
            }
            std::vector<std::vector<s32>> values = r.values;
            std::vector<s32> lo = r.lo, hi = r.hi;
            for (int i = 0; i < p->argCount; ++i) {
                auto &v = values[static_cast<size_t>(p->args[i])];
                v.assign(1, 0);
                lo[static_cast<size_t>(p->args[i])] = hi[static_cast<size_t>(p->args[i])] = 0;
            }
            auto &rowsOf = values[static_cast<size_t>(p->args[0])];
            for (size_t k = 1; k < sub.size(); ++k) {
                rowsOf.push_back(static_cast<s32>(k));
            }
            hi[static_cast<size_t>(p->args[0])] = static_cast<s32>(sub.size()) - 1;
            unsigned long long count = 1;
            for (const auto &v : values) {
                count = std::min<unsigned long long>(count * v.size(), g_maxEndCombos + 1);
            }
            const auto put = [&combos, &subValue, p](std::vector<s32> c) {
                const int row = c[static_cast<size_t>(p->args[0])];
                for (int i = 0; i < p->argCount; ++i) {
                    c[static_cast<size_t>(p->args[i])] = subValue(row, i);
                }
                combos.Add(c);
            };
            if (combos.Rows() + count <= g_maxEndCombos) {
                each(values, count, put);
            }
            else {
                f.pairedPairwise = true;
                const std::vector<std::vector<s32>> rows = PairwiseEnds(values, lo, hi);
                if (combos.Rows() + rows.size() > g_maxEndCombos) {
                    f.pairedTooMany = std::max<unsigned long long>(f.pairedTooMany, rows.size());
                    continue;
                }
                for (const std::vector<s32> &c : rows) {
                    put(c);
                }
            }
        }
    }
    if (combos.Bad()) {
        s.Fail(std::string(f.reg->name) + ": the table of its end values could not hold one of them");
        combos.Start(n);
    }
    combos.SortUnique();
    if (p) {
        f.endPaired.assign(combos.Rows(), 0);
        f.endFaultUnpaired.assign(combos.Rows(), 0);
        for (size_t k = 0; k < combos.Rows(); ++k) {
            for (int row = 0; row < p->rowCount && !f.endPaired[k]; ++row) {
                bool same = true;
                for (int i = 0; i < p->argCount && same; ++i) {
                    const s32 v = combos.At(k, p->args[i]);
                    same = cell(row, i).lo <= v && v <= cell(row, i).hi;
                }
                f.endPaired[k] = same;
            }
        }
    }
    f.endCompared.assign(combos.Rows(), 0);
    f.endFaultOutside.assign(combos.Rows(), 0);
    f.endInside.assign(combos.Rows(), 0);
    f.endInDomain.assign(combos.Rows(), 0);
    f.endsOutByState.assign(cfg.snapshots.size() + 1, 0);
}

// The game's end values as inputs, after the function's own (counted apart: Session::endPass). An input inside the
// union of the game's ranges is in the domain; one outside it is not.
void RunEnds(Session &s, Fn &f)
{
    const int n = std::min(f.slots, kSlots);
    if (f.endCompared.empty() || !s.invalid.empty() || s.reproDone) {
        return;
    }
    s.endPass = true;
    Stats &st = s.CurStats();
    Feed feed(&s);
    const bool thiscall = f.reg->convention.conv == Conv::kThiscall;
    for (size_t k = 0; k < f.endCompared.size(); ++k) {
        Input in;
        if (thiscall) {
            in.self = kNoThis; // (without objects; a buffer for this replaces it below)
        }
        bool inside = true;
        for (int a = 0; a < n; ++a) {
            const s32 v = f.endValues.At(k, a);
            if (a < f.reg->convention.args) {
                in.args[a] = a < kMaxArgs && f.entries[a] ? EntryValue(*f.entries[a], v) : v;
            }
            else {
                in.self = ObjectAddress(f, v);
            }
            inside = inside && (f.bufferSlot[a] || (v >= f.gameMin[a] && v <= f.gameMax[a]));
        }
        feed.Buffers(in);
        // Paired arguments in no row: not a call the game makes, out of the domain (and not judged).
        const bool unpaired = f.paired && !f.endPaired[k];
        // The state judged too, before the call (Session::Compare refuses a change it made to the memory), with this
        // and the caller buffers already in place.
        bool state = true;
        if (inside && !unpaired && f.endsDomain) {
            Feed feed(&s);
            state = f.endsDomain(feed, in);
            if (!state && !s.allOurs) {
                ++f.endsOutByState[static_cast<size_t>(s.phaseIndex)];
            }
        }
        in.inDomain = inside && state && !unpaired;
        if ((f.endsDomain || f.paired) && inside && !unpaired) {
            f.endInside[k] = 1;
        }
        const long before = st.compared, faultsBefore = st.bothFault;
        const bool go = s.Compare(in);
        if (!s.allOurs && st.compared > before) {
            f.endCompared[k] = 1;
            if ((f.endsDomain || f.paired) && in.inDomain) {
                f.endInDomain[k] = 1;
            }
        }
        if (!s.allOurs && !inside && st.bothFault > faultsBefore) {
            f.endFaultOutside[k] = 1;
        }
        if (!s.allOurs && inside && unpaired && st.bothFault > faultsBefore) {
            f.endFaultUnpaired[k] = 1;
        }
        if (!go) {
            break;
        }
    }
    s.endPass = false;
}

// The range around kNoThis holds no memory and none can be given out there while the run is on: every page of it
// reserved and not committed (the parent reserves every free range below this program as no-access; a free page
// could be handed to an allocation during the run). False with the first address that is not so.
bool NoThisRangeEmpty(DWORD *at)
{
    for (DWORD a = kNoThis - kNoThisReach; a < kNoThis + kNoThisReach;) {
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(reinterpret_cast<void *>(static_cast<std::uintptr_t>(a)), &m, sizeof(m))) {
            *at = a;
            return false;
        }
        if (m.State != MEM_RESERVE) {
            *at = std::max(a, static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(m.BaseAddress)));
            return false;
        }
        const DWORD next = static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(m.BaseAddress) + m.RegionSize);
        if (next <= a) {
            *at = a;
            return false;
        }
        a = next;
    }
    return true;
}

void CheckNoThisRange(Session &s);

// The game layer's ThisObjects and BufferArgs onto the functions of the run, each checked (a mistake there must not
// pass as faults on both sides or as inputs nobody compares): a row naming no registration of the build, objects for a
// function that is not __thiscall, rows out of order or overlapping, an object outside the exe's writable sections, a
// buffer argument the function does not have, a buffer for this besides objects or marked writeOnly.
void Declare(Session &s, const RunConfig &cfg)
{
    for (const BufferArg &b : cfg.bufferArgs) {
        if (b.arg == -1 && b.writeOnly) {
            s.Fail(std::string(b.name) + ": this as a caller buffer is always compared by what is in it (writeOnly)");
        }
        if (b.countArg != -1 || b.each != 0) {
            const auto r = std::find_if(cfg.registrations.begin(), cfg.registrations.end(),
                                        [&](const Replaced *one) { return std::strcmp(one->name, b.name) == 0; });
            if (b.arg < 0 || b.countArg < 0 || b.countArg == b.arg || b.countArg >= kEventArgs - 1 || b.each == 0 ||
                b.each > b.size || (r != cfg.registrations.end() && b.countArg >= (*r)->convention.args)) {
                s.Fail(std::string(b.name) + ": a caller buffer's number of entries is no other argument of it, or "
                                             "its entries have no size");
            }
        }
    }
    const auto known = [&](const char *name) {
        for (const Replaced *r : cfg.registrations) {
            if (std::strcmp(r->name, name) == 0) {
                return true;
            }
        }
        for (const Fn &f : s.fns) {
            if (std::strcmp(f.reg->name, name) == 0) {
                return true;
            }
        }
        return false;
    };
    for (const ThisObjects &o : cfg.objects) {
        if (!known(o.name)) {
            s.Fail(std::string("objects are declared for ") + o.name + ", which is no registration of the build");
        }
    }
    for (const BufferArg &b : cfg.bufferArgs) {
        if (!known(b.name)) {
            s.Fail(std::string("a caller buffer is declared for ") + b.name + ", which is no registration of the build");
        }
    }
    // The heap objects' rows, each checked (a pointer or a count outside the exe's writable data, or a shape the tool
    // cannot place, would compare nothing or the wrong thing), and onto the functions that are given their kinds.
    const auto writable = [&](DWORD a, unsigned long long bytes) {
        DWORD lo = 0, hi = 0, ch = 0;
        return s.SectionOf(a, &lo, &hi, &ch) && (ch & 0x80000000u) && a + bytes <= hi;
    };
    for (const HeapObjects &h : cfg.heapObjects) {
        const unsigned long long cells = h.cells > 0 ? static_cast<unsigned long long>(h.cells) : 0;
        const unsigned long long cellBytes = h.cellStride * (cells ? cells - 1 : 0) + 4;
        const unsigned long long countBytes = h.countStride * (cells ? cells - 1 : 0) + 4;
        std::string why;
        if (!h.kind || !h.layout || !h.fill || cells == 0 || (h.cellStride == 0 && cells != 1) ||
            (h.cellStride && h.cellStride < 4)) {
            why = "no kind, layout or fill, or no cells";
        }
        else if (h.each == 0 || h.each % 4 || h.maxCount == 0 ||
                 static_cast<unsigned long long>(h.each) * h.maxCount > kHeapSize) {
            why = "elements of " + std::to_string(h.each) + " bytes, at most " + std::to_string(h.maxCount);
        }
        else if (!writable(h.cell, cellBytes)) {
            why = "the pointers are not inside a section of the image the exe writes";
        }
        else if (h.countAt && (!writable(h.countAt, countBytes) || (h.countStride == 0 && cells != 1))) {
            why = "the counts are not inside a section of the image the exe writes, one for each pointer";
        }
        else if (h.packed && (h.countAt || h.maxCount != 1)) {
            why = "packed, but with a count";
        }
        if (!why.empty()) {
            s.Fail(std::string("the heap objects ") + (h.kind ? h.kind : "(none)") + " at " + Hex(h.cell) + ": " + why);
        }
    }
    for (const HeapUse &u : cfg.heapUses) {
        bool kind = false;
        for (const HeapObjects &h : cfg.heapObjects) {
            kind = kind || (h.kind && std::strcmp(h.kind, u.kind) == 0);
        }
        if (!known(u.name) || !kind) {
            s.Fail(std::string("heap objects ") + u.kind + " are given to " + u.name + ", which is no registration of " +
                   "the build or no declared kind");
        }
    }
    for (Fn &f : s.fns) {
        f.heap.clear();
        f.heapKinds.clear();
        for (const HeapUse &u : cfg.heapUses) {
            if (std::strcmp(u.name, f.reg->name) != 0) {
                continue;
            }
            if (std::find(f.heapKinds.begin(), f.heapKinds.end(), std::string(u.kind)) != f.heapKinds.end()) {
                s.Fail(std::string(f.reg->name) + ": heap objects " + u.kind + " given twice");
                continue;
            }
            f.heapKinds.push_back(u.kind);
            for (const HeapObjects &h : cfg.heapObjects) {
                if (h.kind && std::strcmp(h.kind, u.kind) == 0) {
                    f.heap.push_back(&h);
                }
            }
        }
    }
    for (Fn &f : s.fns) {
        const char *name = f.reg->name;
        const bool thiscall = f.reg->convention.conv == Conv::kThiscall;
        f.objects.clear();
        f.buffers.clear();
        f.objectTotal = 0;
        for (const ThisObjects &o : cfg.objects) {
            if (std::strcmp(o.name, name) != 0) {
                continue;
            }
            const DWORD each = o.stride ? o.stride : 4;
            const unsigned long long end = static_cast<unsigned long long>(o.base) +
                                           static_cast<unsigned long long>(each) * static_cast<unsigned long long>(
                                               o.count > 0 ? o.count : 0);
            DWORD lo = 0, hi = 0, ch = 0;
            if (!thiscall) {
                s.Fail(std::string(name) + ": objects are declared for this, but it is not __thiscall");
            }
            else if (o.count <= 0 || (o.stride == 0 && o.count != 1)) {
                s.Fail(std::string(name) + ": declared objects at " + Hex(o.base) + ": a count of " +
                       std::to_string(o.count) + (o.stride ? "" : " with stride 0 (one object)"));
            }
            else if (!s.SectionOf(o.base, &lo, &hi, &ch) || !(ch & 0x80000000u) || end > hi) {
                s.Fail(std::string(name) + ": declared objects at " + Hex(o.base) +
                       " are not inside a section of the image the exe writes");
            }
            else if (!f.objects.empty()) {
                const ThisObjects &p = f.objects.back();
                const unsigned long long pend =
                    static_cast<unsigned long long>(p.base) +
                    static_cast<unsigned long long>(p.stride ? p.stride : 4) * static_cast<unsigned long long>(p.count);
                if (o.base < pend) {
                    s.Fail(std::string(name) + ": declared objects at " + Hex(o.base) +
                           " are not after the ones before them");
                }
            }
            f.objects.push_back(o);
            f.objectTotal += o.count > 0 ? o.count : 0;
        }
        for (const BufferArg &b : cfg.bufferArgs) {
            if (std::strcmp(b.name, name) != 0) {
                continue;
            }
            if (b.arg >= f.reg->convention.args || b.arg < -1 || (b.arg == -1 && !thiscall) || b.size == 0 ||
                b.size > kArenaScratch / 4) {
                s.Fail(std::string(name) + ": a caller buffer for " +
                       (b.arg < 0 ? std::string("this") : "argument " + std::to_string(b.arg + 1)) +
                       ", which it does not have (or of " + std::to_string(b.size) + " bytes)");
            }
            else if (b.arg == -1 && !f.objects.empty()) {
                s.Fail(std::string(name) + ": this is declared both on objects and as a caller buffer");
            }
            for (const BufferArg &c : f.buffers) {
                if (c.arg == b.arg) {
                    s.Fail(std::string(name) + ": two caller buffers for the same argument");
                }
            }
            f.buffers.push_back(b);
        }
        f.bufferAt.assign(f.buffers.size(), 0);
        f.slots = std::min(f.reg->convention.args, kMaxArgs) + (HasThisSlot(f) ? 1 : 0);
        std::fill(std::begin(f.bufferSlot), std::end(f.bufferSlot), false);
        for (const BufferArg &b : f.buffers) {
            if (b.arg >= 0 && b.arg < kSlots) {
                f.bufferSlot[b.arg] = true;
            }
        }
    }
    CheckNoThisRange(s);
}

// A run with a __thiscall function: the memory around kNoThis must hold nothing (checked before and after the run).
void CheckNoThisRange(Session &s)
{
    for (const Fn &f : s.fns) {
        DWORD at = 0;
        if (f.reg->convention.conv == Conv::kThiscall && !NoThisRangeEmpty(&at)) {
            s.Fail("the memory at " + Hex(at) + " is not reserved no-access, in the range a this without objects (" +
                   Hex(kNoThis) + ") must fault in");
            break;
        }
    }
}

// Where the exe as loaded (before any patch) reaches target: each direct call or jump (E8 or E9 with a rel32 that
// lands on it) in its executable sections, and each place in any section that holds it as a 32-bit value. Every byte
// is tried as an instruction's start, as a disassembler that keeps to instruction boundaries would miss nothing that
// this finds; a site that is no real instruction only makes the list refuse more.
void ExeReferences(const Session &s, DWORD target, std::vector<DWORD> *calls, std::vector<DWORD> *values)
{
    const std::vector<u8> &m = s.initial;
    const auto get32 = [&](size_t at) {
        u32 v = 0;
        if (at + 4 <= m.size() && at + 4 <= s.size) {
            std::memcpy(&v, m.data() + at, 4);
        }
        return v;
    };
    const u32 pe = get32(0x3c);
    const u32 nsec = get32(pe + 6) & 0xffffu, opt = get32(pe + 20) & 0xffffu;
    for (u32 i = 0, h = pe + 24 + opt; i < nsec && h + 40 <= s.size; ++i, h += 40) {
        const u32 vsize = get32(h + 8), va = get32(h + 12), rsize = get32(h + 16), ch = get32(h + 36);
        const u32 n = std::min<u32>(vsize ? vsize : rsize, va < s.size ? s.size - va : 0);
        for (u32 k = 0; k + 4 <= n; ++k) {
            if (get32(va + k) == target) {
                values->push_back(s.base + va + k);
            }
            if ((ch & 0x20000000u) && k >= 1 && (m[va + k - 1] == 0xe8 || m[va + k - 1] == 0xe9) &&
                s.base + va + k + 4 + get32(va + k) == target) {
                calls->push_back(s.base + va + k - 1);
            }
        }
    }
}

// The declared argument ranges (ArgRange), each checked against the exe and the game's reports, onto the functions.
void DeclareRanges(Session &s, const RunConfig &cfg)
{
    for (const ArgRange &r : cfg.argRanges) {
        bool known = false;
        for (const Replaced *reg : cfg.registrations) {
            known = known || std::strcmp(reg->name, r.name) == 0;
        }
        if (!known) {
            s.Fail(std::string("an argument range is declared for ") + r.name + ", which is no registration of the build");
        }
        for (Fn &f : s.fns) {
            if (std::strcmp(f.reg->name, r.name) != 0) {
                continue;
            }
            const std::string arg = "argument " + std::to_string(r.arg + 1);
            bool otherWay = false;
            for (const PairedArgs &p : cfg.pairedArgs) {
                for (int i = 0; std::strcmp(p.name, r.name) == 0 && i < p.argCount && i < kMaxArgs; ++i) {
                    otherWay = otherWay || p.args[i] == r.arg;
                }
            }
            for (const LargerArg &l : cfg.largerArgs) {
                otherWay = otherWay || (std::strcmp(l.name, r.name) == 0 && l.arg == r.arg);
            }
            std::string why;
            std::vector<DWORD> calls, values;
            if (r.arg < 0 || r.arg >= f.reg->convention.args || r.arg >= kMaxArgs) {
                why = "argument number " + std::to_string(r.arg) + " (from 0), of " +
                      std::to_string(f.reg->convention.args);
            }
            else if (f.ranges[r.arg]) {
                why = arg + " declared twice";
            }
            else if (otherWay || f.bufferSlot[r.arg] || f.entries[r.arg]) {
                why = arg + " is also declared another way (a caller buffer, entries, paired or a record number)";
            }
            else if (r.lo > r.hi) {
                why = std::to_string(r.lo) + " .. " + std::to_string(r.hi) + " holds no value";
            }
            else if (!r.sites || r.siteCount <= 0) {
                why = "no call sites (each call site of the function must be listed with how it was read)";
            }
            else {
                ExeReferences(s, f.reg->address, &calls, &values);
            }
            for (int i = 0; why.empty() && i < r.siteCount; ++i) {
                const CallSite &c = r.sites[i];
                bool twice = false;
                for (int j = 0; j < i; ++j) {
                    twice = twice || r.sites[j].address == c.address;
                }
                if (!c.reading || !*c.reading) {
                    why = "the call site " + Hex(c.address) + " is listed without how it was read";
                }
                else if (twice) {
                    why = "the call site " + Hex(c.address) + " is listed twice";
                }
                else if (std::find(calls.begin(), calls.end(), c.address) == calls.end()) {
                    why = "the listed call site " + Hex(c.address) + " is no direct call or jump to " +
                          Hex(f.reg->address) + " in the exe";
                }
            }
            for (size_t i = 0; why.empty() && i < calls.size(); ++i) {
                bool listed = false;
                for (int j = 0; j < r.siteCount; ++j) {
                    listed = listed || r.sites[j].address == calls[i];
                }
                if (!listed) {
                    why = "the exe calls " + Hex(f.reg->address) + " at " + Hex(calls[i]) +
                          " too, which the list of call sites leaves out";
                }
            }
            if (why.empty() && !values.empty()) {
                why = "the exe holds " + Hex(f.reg->address) + " as a value at " + Hex(values[0]) +
                      " (a call through a pointer, which a list of call sites cannot show)";
            }
            if (!why.empty()) {
                s.Fail(std::string("the argument range of ") + r.name + ": " + why);
                continue;
            }
            f.ranges[r.arg] = &r;
            // The game's reports: inside the declared range, else the declaration is too narrow.
            for (const auto &g : cfg.gameRanges) {
                const GameRange &gr = g.second;
                if (g.first != r.name || !gr.argSeen || gr.args != f.reg->convention.args) {
                    continue;
                }
                if (gr.argMin[r.arg] < r.lo || gr.argMax[r.arg] > r.hi) {
                    s.Fail(std::string("the argument range of ") + r.name + ": the game gave " + arg + " " +
                           std::to_string(gr.argMin[r.arg]) + " .. " + std::to_string(gr.argMax[r.arg]) + " (" +
                           gr.file + "), outside the declared " + std::to_string(r.lo) + " .. " +
                           std::to_string(r.hi));
                }
            }
        }
    }
}

// Whether what a run still takes once everything is read can be had: the two records of a call's entries, and room for
// everything small. Tried, not computed: the free address space is in pieces. extra: a test switch.
bool RoomLeft(unsigned long long extra)
{
    if (extra > 0x7fffffffu) {
        return false;
    }
    const DWORD record = static_cast<DWORD>(g_maxEvents * sizeof(Event)) + (1u << 16);
    void *got[3] = {};
    bool all = true;
    int k = 0;
    for (DWORD n : {record, record, (4u << 20) + static_cast<DWORD>(extra)}) {
        got[k] = VirtualAlloc(nullptr, n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        all = all && got[k++];
    }
    for (void *p : got) {
        if (p) {
            VirtualFree(p, 0, MEM_RELEASE);
        }
    }
    return all;
}

// The largest free piece of this process's address space, in MB.
unsigned LargestFreeMb()
{
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    const std::uintptr_t end = reinterpret_cast<std::uintptr_t>(si.lpMaximumApplicationAddress);
    std::size_t most = 0;
    MEMORY_BASIC_INFORMATION m{};
    for (std::uintptr_t a = 0; a < end && VirtualQuery(reinterpret_cast<void *>(a), &m, sizeof(m));) {
        if (m.State == MEM_FREE) {
            most = std::max<std::size_t>(most, m.RegionSize);
        }
        const std::uintptr_t next = reinterpret_cast<std::uintptr_t>(m.BaseAddress) + m.RegionSize;
        if (next <= a) {
            break;
        }
        a = next;
    }
    return static_cast<unsigned>(most >> 20);
}

// Memory that cannot be had ends the run with a verdict (without this the program ended without a word).
void OutOfMemory()
{
    std::printf("OFFLINE: INVALID (this program ran out of address space)\n");
    std::fflush(stdout);
    ExitProcess(3);
}

void RunFunctions(Session &s, const RunConfig &cfg)
{
    Declare(s, cfg);
    // The game layer's judgements of the state for the end values, onto the functions; one for a name no registration
    // of the build has is a mistake (a mistyped name would otherwise leave its function without one, without a word).
    for (const EndsDomain &d : cfg.endsDomain) {
        bool known = false;
        for (const Replaced *r : cfg.registrations) {
            known = known || std::strcmp(r->name, d.name) == 0;
        }
        for (Fn &f : s.fns) {
            if (std::strcmp(f.reg->name, d.name) == 0) {
                known = true;
                if (f.endsDomain) {
                    s.Fail(std::string("two judgements of the state for the end values of ") + d.name);
                }
                f.endsDomain = d.inDomain;
            }
        }
        if (!known || !d.inDomain) {
            s.Fail(std::string("a judgement of the state for the end values is given for ") + d.name +
                   (known ? ", without a function" : ", which is no registration of the build"));
        }
    }
    // The arguments given as entries of a table, onto the functions: a name no registration has is a mistake, as are
    // an argument the function does not take as a stack value, two for one argument, and a table without entries.
    for (const ArgEntries &e : cfg.argEntries) {
        bool known = false;
        for (const Replaced *r : cfg.registrations) {
            known = known || std::strcmp(r->name, e.name) == 0;
        }
        if (!known) {
            s.Fail(std::string("an argument given as entries is declared for ") + e.name +
                   ", which is no registration of the build");
        }
        for (Fn &f : s.fns) {
            if (std::strcmp(f.reg->name, e.name) != 0) {
                continue;
            }
            std::string why;
            if (e.arg < 0 || e.arg >= f.reg->convention.args || e.arg >= kMaxArgs) {
                why = "argument number " + std::to_string(e.arg) + " (from 0), of " +
                      std::to_string(f.reg->convention.args);
            }
            else if (f.entries[e.arg]) {
                why = "argument " + std::to_string(e.arg + 1) + " declared twice";
            }
            else if (f.bufferSlot[e.arg]) {
                why = "argument " + std::to_string(e.arg + 1) + " is a caller buffer";
            }
            else if (e.stride == 0 || e.count <= 0 ||
                     static_cast<unsigned long long>(e.base) +
                             static_cast<unsigned long long>(e.stride) * static_cast<unsigned long long>(e.count) >
                         0x80000000ull ||
                     e.base == 0) {
                why = "the table (" + Hex(e.base) + ", stride " + std::to_string(e.stride) + ", " +
                      std::to_string(e.count) + " entries) is empty or not below 0x80000000";
            }
            if (!why.empty()) {
                s.Fail(std::string("the entries of ") + e.name + ": " + why);
            }
            else {
                f.entries[e.arg] = &e;
            }
        }
    }
    DeclareRanges(s, cfg);
    // The paired arguments, onto the functions: as for the judgements, a name no registration has is a mistake; so is
    // a list without rows (nothing would be in the domain) or arguments the function does not take as stack values.
    for (const PairedArgs &p : cfg.pairedArgs) {
        bool known = false;
        for (const Replaced *r : cfg.registrations) {
            known = known || std::strcmp(r->name, p.name) == 0;
        }
        if (!known) {
            s.Fail(std::string("paired arguments are given for ") + p.name + ", which is no registration of the build");
        }
        for (Fn &f : s.fns) {
            if (std::strcmp(f.reg->name, p.name) != 0) {
                continue;
            }
            if (f.paired) {
                s.Fail(std::string("two lists of paired arguments for ") + p.name);
            }
            std::string why;
            if (p.argCount < 2 || p.argCount > f.reg->convention.args || p.argCount > kMaxArgs) {
                why = std::to_string(p.argCount) + " argument(s) paired, of " +
                      std::to_string(f.reg->convention.args);
            }
            for (int i = 0; why.empty() && i < p.argCount; ++i) {
                const int a = p.args[i];
                if (a < 0 || a >= f.reg->convention.args || (i > 0 && a <= p.args[i - 1])) {
                    why = "argument number " + std::to_string(a) + " (from 0, ascending, each once)";
                }
                else if (f.bufferSlot[a]) {
                    why = "argument " + std::to_string(a + 1) + " is a caller buffer";
                }
                else if (f.entries[a]) {
                    why = "argument " + std::to_string(a + 1) + " is given as entries";
                }
            }
            if (why.empty() && (!p.rows || p.rowCount <= 0)) {
                why = "no rows";
            }
            for (int k = 0; why.empty() && k < p.rowCount; ++k) {
                for (int i = 0; why.empty() && i < p.argCount; ++i) {
                    const PairedValue &c = p.rows[static_cast<size_t>(k) * static_cast<size_t>(p.argCount) +
                                                  static_cast<size_t>(i)];
                    if (c.lo > c.hi) {
                        why = "row " + std::to_string(k + 1) + ", argument " + std::to_string(p.args[i] + 1) + ": " +
                              std::to_string(c.lo) + " .. " + std::to_string(c.hi) + " holds no value";
                    }
                }
            }
            if (!why.empty()) {
                s.Fail(std::string("the paired arguments of ") + p.name + ": " + why);
            }
            else {
                f.paired = &p;
            }
        }
    }
    for (Fn &f : s.fns) {
        for (Stats *st : {&f.st, &f.all, &f.ends, &f.endsAll}) {
            st->marks.assign(static_cast<size_t>(f.reg->branches.count), 0);
            st->marksAny.assign(static_cast<size_t>(f.reg->branches.count), 0);
            st->calleeEntered.assign(static_cast<size_t>(f.reg->calls.count), 0);
            st->buckets.assign(static_cast<size_t>(kSlots) * kBuckets, 0);
        }
        if (!s.coverage) {
            PrepareEnds(s, f, cfg);
        }
    }
    s.importReached.assign(g_imports.size(), 0);
    s.importEnded.assign(g_imports.size(), 0);
    // A larger run: each function's declared memory where it lies now, and its arguments that are record numbers (each
    // a stack argument of the function, or none: a row with -1; a function without a row is not for this run).
    for (Fn &f : s.fns) {
        if (!s.larger) {
            break;
        }
        std::string why;
        f.placedOn = PlacedRegions(*f.reg, &f.placed, &why);
        if (!f.placedOn) {
            s.Fail(std::string(f.reg->name) + ": its declared memory cannot be placed in the larger layout: " + why);
        }
        for (const LargerArg &l : cfg.largerArgs) {
            if (std::strcmp(l.name, f.reg->name) != 0) {
                continue;
            }
            if (l.arg < -1 ||
                (l.arg >= 0 &&
                 (l.arg >= f.reg->convention.args || l.arg >= kMaxArgs || l.count < 1 || l.shift < l.count))) {
                s.Fail(std::string("the record number of ") + l.name + ": argument " + std::to_string(l.arg) +
                       " (from 0) of " + std::to_string(f.reg->convention.args) + ", count " + std::to_string(l.count) +
                       ", shift " + std::to_string(l.shift));
            }
            f.largerArgs.push_back(l);
        }
        if (f.largerArgs.empty()) {
            s.Fail(std::string(f.reg->name) + ": compared in the larger layout without a row of the list for it (an "
                                              "argument that is a record number, or none)");
        }
    }
    // The first bytes of every registration, before anything runs.
    for (Fn &f : s.fns) {
        BYTE now[8];
        core::site::Expected(f.reg->address, f.reg->expect, now, sizeof now);
        if (std::memcmp(reinterpret_cast<const void *>(static_cast<std::uintptr_t>(f.reg->address)), now, 8) != 0) {
            s.Fail(std::string(f.reg->name) + ": the first bytes at " + Hex(f.reg->address) +
                   " are not the registration's");
        }
    }
    for (const std::string &name : s.tryOut) {
        bool known = false;
        for (Fn &f : s.fns) {
            if (name == f.reg->name) {
                known = f.tryOut = true;
            }
        }
        for (const Replaced *r : cfg.registrations) {
            known = known || name == r->name; // (compared by another process of the same run)
        }
        if (!known) {
            s.Fail("a try-out of " + name + ", which is no registration of the build");
        }
    }
    for (Fn &f : s.fns) {
        for (int k = 0; k < f.reg->calls.count; ++k) {
            f.oursCallee = f.oursCallee || f.reg->calls.list[k].kind == CalleeKind::kOurs;
        }
    }
    if (!s.invalid.empty()) {
        return;
    }
    if (!RoomLeft(s.roomExtra)) {
        s.Fail("not enough address space left for the comparison (the largest free piece " +
               std::to_string(LargestFreeMb()) + " MB): nothing was compared");
    }
    if (!s.invalid.empty()) {
        return;
    }
    InstallPatches(s, cfg);
    g_cover.clear();
    if (s.coverage) {
        MapCoverage(s);
    }
    Feed feed(&s);
    // The state a function's inputs start from: the image as loaded (with the overlay), a snapshot over it.
    // A function given heap objects has them put in place on that state (every other function's phase has none).
    const auto prepare = [&](Fn &f, int phaseIndex) {
        s.snapshot = phaseIndex > 0;
        s.trialSeen.clear();
        s.Reset();
        s.curHeap = phaseIndex == 0 && s.heapAsSnapshot ? s.testHeap : nullptr;
        if (phaseIndex > 0) {
            const Snapshot &sn = cfg.snapshots[static_cast<size_t>(phaseIndex) - 1];
            std::memcpy(s.img + (sn.address - s.base), sn.bytes.data(), sn.size);
            s.Commit(sn.address, sn.size);
            s.curHeap = sn.heap.get();
        }
        s.scratchNext = s.arena;
        s.PlaceHeap(f);
    };
    const auto runPhase = [&](Fn &f, Generate g, int phaseIndex, const std::string &phase) {
        // Once with only this function ours; then, for a function that calls others, once more with every
        // registration ours in ours' side (the same inputs: the same seed).
        for (int pass = 0; pass < 2; ++pass) {
            if (pass == 1 && (!f.reg->calls.count || s.noAllOurs || s.coverage || g_patches.empty())) {
                break;
            }
            if (!s.invalid.empty() || s.reproDone) {
                break;
            }
            if (s.TryOutDone(f, pass == 1)) {
                continue;
            }
            prepare(f, phaseIndex);
            s.allOurs = pass == 1;
            s.cur = &f;
            // The caller buffers first (the same addresses in both passes and every phase of the function).
            for (size_t i = 0; i < f.buffers.size(); ++i) {
                f.bufferAt[i] = feed.Scratch(f.buffers[i].size);
                if (!f.bufferAt[i]) {
                    s.Fail(std::string(f.reg->name) + ": no scratch memory left for its caller buffers");
                }
            }
            s.phase = phase;
            s.phaseIndex = phaseIndex;
            s.seq = 0;
            s.rng.seed(s.seed ^ Fnv(f.reg->name) ^ (static_cast<u32>(phaseIndex) * 0x9e3779b9u));
            for (Patch &p : g_patches) {
                p.record = false;
            }
            for (const CalleeInfo &c : f.callees) {
                g_patches[static_cast<size_t>(c.patch)].record = true;
            }
            if (!g_patches.empty()) {
                s.CheckPatches();
            }
            for (CoverBlock &b : g_cover) {
                b.armed = b.state < 2 && &s.fns[static_cast<size_t>(s.coverRowFn[static_cast<size_t>(b.row)])] == &f;
            }
            if (!s.dropPatches) {
                s.ApplyOverlay();
            }
            Generate run = g ? g : Generic;
            if (s.inputMode == 1 || s.inputMode == 3) {
                run = Generic;
            }
            else if (s.inputMode == 2) {
                run = phaseIndex == 0 ? FromCode : Generic;
            }
            const LONGLONG t0 = Now();
            if (s.invalid.empty()) {
                run(feed);
            }
            // (On the state the function's own inputs left: committed, as every input's.)
            RunEnds(s, f);
            (s.allOurs ? f.all : f.st).seconds += static_cast<double>(Now() - t0) / static_cast<double>(Freq());
            for (CoverBlock &b : g_cover) {
                if (b.armed) {
                    b.armed = false;
                    s.img[b.start - s.base] = b.original;
                    s.shadow[b.start - s.base] = b.original;
                }
            }
            s.Check();
            s.CheckHeapCells(f, "after its inputs");
            s.RemoveHeap();
        }
        s.allOurs = false;
    };
    for (Fn &f : s.fns) {
        runPhase(f, f.synthetic, 0, "synthetic");
    }
    for (size_t i = 0; i < cfg.snapshots.size(); ++i) {
        for (Fn &f : s.fns) {
            runPhase(f, f.real, static_cast<int>(i) + 1, "snapshot " + std::to_string(i + 1));
        }
    }
    RemovePatches(s);
    std::string offWhy;
    if (!s.hooks.empty() && cfg.hooksHold && !cfg.hooksHold(&offWhy)) {
        s.Fail("the hooks of the larger layout did not hold to the end: " + offWhy);
    }
    s.snapshot = false;
    s.Reset();
    CheckNoThisRange(s);
}

// A coverage run's table: for each registration's code (and each callee that is still the original), how many of its
// straight runs the inputs reached in a call that returned. A measurement: its line is not one of the four verdicts.
Verdict DecideCoverage(Session &s, std::string *text, std::string *json)
{
    std::string out, j = "{\"format\":1,\"complete\":true,\"coverage\":[";
    char line[512];
    std::snprintf(line, sizeof(line), "%-52s %7s %7s %9s %6s %7s %8s %9s %10s\n", "code", "runs", "reached",
                  "no-return", "never", "bytes", "reached", "returned", "unknown");
    out += line;
    long allRuns = 0, allReached = 0;
    std::vector<std::string> details;
    for (size_t r = 0; r < s.coverRows.size(); ++r) {
        const CodeMap &m = s.coverMaps[r];
        long runs = 0, reached = 0, abnormal = 0, never = 0, bytes = 0, reachedBytes = 0;
        std::string missing, abnormalList, every;
        for (const CoverBlock &b : g_cover) {
            if (b.row != static_cast<int>(r)) {
                continue;
            }
            {
                char t[40];
                std::snprintf(t, sizeof(t), "%s0x%06lx+%lu", every.empty() ? "" : " ", b.start, b.size);
                every += t;
            }
            ++runs;
            bytes += b.size;
            if (b.state == 2) {
                ++reached;
                reachedBytes += b.size;
            }
            else {
                char t[40];
                std::snprintf(t, sizeof(t), " 0x%06lx+%lu", b.start, b.size);
                (b.state == 1 ? abnormalList : missing) += t;
                ++(b.state == 1 ? abnormal : never);
            }
        }
        const Fn &f = s.fns[static_cast<size_t>(s.coverRowFn[r])];
        const int unknown = m.indirectJumps + m.undecoded;
        std::snprintf(line, sizeof(line), "%-52s %7ld %7ld %9ld %6ld %7ld %8ld %9ld %10d\n", s.coverRows[r].c_str(),
                      runs, reached, abnormal, never, bytes, reachedBytes, f.st.coverReturned, unknown);
        out += line;
        allRuns += runs;
        allReached += reached;
        if (!missing.empty()) {
            details.push_back("  " + s.coverRows[r] + ": never reached:" + missing);
        }
        if (!abnormalList.empty()) {
            details.push_back("  " + s.coverRows[r] + ": reached only in calls that did not return:" + abnormalList);
        }
        if (unknown) {
            details.push_back("  " + s.coverRows[r] + ": " + std::to_string(m.indirectJumps) +
                              " jump(s) whose targets are not known and " + std::to_string(m.undecoded) +
                              " place(s) that could not be read: code behind them is not in this table");
        }
        if (f.st.coverReturned == 0) {
            s.Fail(s.coverRows[r] + ": no call of the original returned");
        }
        j += std::string(r ? "," : "") + "{\"code\":" + JsonString(s.coverRows[r]) + ",\"runs\":" +
             std::to_string(runs) + ",\"reached\":" + std::to_string(reached) + ",\"no_return_only\":" +
             std::to_string(abnormal) + ",\"never\":" + std::to_string(never) + ",\"bytes\":" + std::to_string(bytes) +
             ",\"reached_bytes\":" + std::to_string(reachedBytes) + ",\"unknown\":" + std::to_string(unknown) +
             ",\"entry\":" + std::to_string(m.blocks.empty() ? 0 : s.coverEntries[r]) + ",\"runs_list\":" +
             JsonString(every) + ",\"never_list\":" + JsonString(missing) + ",\"no_return_list\":" + JsonString(abnormalList) + "}";
    }
    for (const std::string &d : details) {
        out += d + "\n";
    }
    for (const Fn &f : s.fns) {
        if (f.st.coverCalls && f.st.voided * 100 > f.st.coverCalls) {
            s.Fail(std::string(f.reg->name) + ": the original was stuck in more than 1% of the calls");
        }
    }
    s.Check();
    Verdict v;
    if (!s.invalid.empty()) {
        v.kind = Verdict::kInvalid;
        v.line = "COVERAGE: INVALID (" + s.invalid + ")";
    }
    else {
        v.kind = Verdict::kSame;
        v.line = "COVERAGE: MEASURED (" + std::to_string(allReached) + " of " + std::to_string(allRuns) +
                 " straight runs of the original's code reached in a call that returned, " +
                 std::to_string(s.coverRows.size()) + " rows)";
    }
    out += v.line + "\n";
    *text = out;
    if (json) {
        *json = j + "],\"verdict\":" + JsonString(v.line) + "}\n";
    }
    return v;
}

Session *g_session = nullptr;

} // namespace

DWORD ToolStateForTest()
{
    return g_session ? reinterpret_cast<DWORD>(&g_session->tailSentinel) : 0;
}

Verdict RunForTest(DWORD base, DWORD size, const TestOptions &o, std::string *text)
{
    // On the heap, above this program's image: nothing of the tool's state lies where a stray low pointer could reach it.
    const auto owned = std::make_unique<Session>();
    Session &s = *owned;
    if (o.larger) {
        s.largerSize = kSelfTestLargerSize;
    }
    s.heapAsked = !o.heapObjects.empty();
    s.heapAt = o.heapBase;
    s.heapFlipAt = o.heapFlipAt;
    s.heapLoseCell = o.heapLoseCell;
    s.heapAsSnapshot = o.heapAsSnapshot;
    HeapFile testHeap;
    if (!o.realHeap.empty()) {
        std::string why;
        if (!ParseHeapFile(o.realHeap, "", &testHeap, &why)) {
            *text = "";
            Verdict v;
            v.line = "OFFLINE: INVALID (the test's heap objects cannot be used: " + why + ")";
            return v;
        }
        s.testHeap = &testHeap;
        s.realFiles.push_back(&testHeap);
    }
    std::vector<std::pair<DWORD, DWORD>> keptDwords;
    for (const auto &d : o.imageDwords) {
        DWORD *p = reinterpret_cast<DWORD *>(static_cast<std::uintptr_t>(d.first));
        keptDwords.push_back({d.first, *p});
        *p = d.second;
    }
    // (Put back when the run is over, whichever way it ends.)
    struct PutBack {
        std::vector<std::pair<DWORD, DWORD>> &kept;
        ~PutBack()
        {
            for (const auto &d : kept) {
                *reinterpret_cast<DWORD *>(static_cast<std::uintptr_t>(d.first)) = d.second;
            }
        }
    } putBack{keptDwords};
    s.Init(base, size);
    g_session = &s;
    if (!s.realProblem.empty()) {
        g_session = nullptr;
        *text = "";
        Verdict v;
        v.line = "OFFLINE: INVALID (" + s.realProblem + ")";
        return v;
    }
    if (o.larger && !s.extra) {
        g_session = nullptr;
        *text = "";
        Verdict v;
        v.line = "OFFLINE: INVALID (the range for the larger tables is not reserved)";
        return v;
    }
    s.larger = !o.largerArgs.empty();
    s.SetPast(o.largerOld, o.largerPast);
    s.skipRestoreOnce = o.skipRestoreOnce;
    s.breakSentinel = o.breakSentinel;
    s.dropPatches = o.dropPatches;
    s.skewAllocation = o.skewAllocation;
    s.coverage = o.coverage;
    s.noAllOurs = o.noAllOurs;
    s.noLeadToOurs = o.noLeadToOurs;
    s.losePatchAt = o.losePatchAt;
    s.tryOut = o.tryOut;
    s.roomExtra = o.roomExtra;
    s.skewPatch = o.skewPatch;
    s.endUnlisted = o.endUnlisted;
    s.inputMode = o.generic ? 1 : 0;
    if (!s.arena) {
        // As in a real run: without the memory after the image (or with memory in the gap before it) nothing is
        // compared.
        g_session = nullptr;
        *text = "";
        Verdict v;
        v.line = "OFFLINE: INVALID (the range after the image is not reserved)";
        return v;
    }
    ResolveModels(o.models);
    for (const TestFunction &t : o.functions) {
        s.fns.push_back(Fn{t.reg, t.synthetic, nullptr, Stats{}, Stats{}, {}});
    }
    const auto cfgOwned = std::make_unique<RunConfig>();
    RunConfig &cfg = *cfgOwned;
    cfg.calleeArgs = o.calleeArgs;
    cfg.stackAddresses = o.stackAddresses;
    cfg.objects = o.objects;
    cfg.bufferArgs = o.bufferArgs;
    cfg.endsDomain = o.endsDomain;
    cfg.pairedArgs = o.pairedArgs;
    cfg.argEntries = o.argEntries;
    cfg.argRanges = o.argRanges;
    cfg.unreachedMarks = o.unreachedMarks;
    cfg.kindRules = o.kindRules;
    cfg.largerArgs = o.largerArgs;
    cfg.hooks = o.hooks;
    cfg.hooksHold = o.hooksHold;
    cfg.heapObjects = o.heapObjects;
    cfg.heapUses = o.heapUses;
    if (!s.heapProblem.empty()) {
        s.Fail(s.heapProblem);
    }
    for (const TestFunction &t : o.functions) {
        cfg.registrations.push_back(t.reg);
    }
    cfg.registrations.insert(cfg.registrations.end(), o.alsoRegistered.begin(), o.alsoRegistered.end());
    if (!o.gameRanges.empty()) {
        if (!ReadGameReport(o.gameRanges, "test report", &cfg.gameRanges)) {
            *text = "";
            Verdict v;
            v.line = "OFFLINE: INVALID (the game's report test report cannot be read)";
            return v;
        }
        cfg.gameReportFiles.push_back("test report");
    }
    const DWORD keep = g_timeoutMs;
    g_timeoutMs = o.timeoutMs;
    const size_t keepEvents = g_maxEvents;
    g_maxEvents = o.maxEvents ? o.maxEvents : kDefaultMaxEvents;
    const unsigned long long keepEndCombos = g_maxEndCombos;
    g_maxEndCombos = o.maxEndCombos ? o.maxEndCombos : kMaxEndCombos;
    const TrialSpec keepTrial = g_trial;
    if (o.trial && !o.functions.empty()) {
        g_trial = TrialSpec{};
        g_trial.on = true;
        g_trial.address = o.functions[0].reg->address;
        g_trial.convention = o.functions[0].reg->convention;
        g_trial.patch = o.trialPatchAt != 0;
        g_trial.patchAt = o.trialPatchAt;
        g_trial.oldBytes = o.trialOld;
        g_trial.newBytes = o.trialNew;
    }
    void *noThisPage = nullptr;
    if (o.commitInNoThis) {
        noThisPage = VirtualAlloc(reinterpret_cast<void *>(static_cast<std::uintptr_t>(o.commitInNoThis)), kPage,
                                  MEM_COMMIT, PAGE_READWRITE);
    }
    RunWatched([&] { RunFunctions(s, cfg); });
    if (noThisPage) {
        VirtualFree(noThisPage, kPage, MEM_DECOMMIT);
    }
    g_trial = keepTrial;
    g_timeoutMs = keep;
    g_maxEvents = keepEvents;
    std::string t;
    Verdict v = s.coverage ? DecideCoverage(s, &t, nullptr) : Decide(s, cfg, &t, nullptr);
    g_maxEndCombos = keepEndCombos; // after the verdict, which prints it
    // The image (and the memory after it) must be as it was at the start.
    bool asAtStart = true;
    s.ForRegions([&](DWORD off, DWORD soff, DWORD n) {
        asAtStart = asAtStart && std::memcmp(s.img + off, s.initial.data() + soff, n) == 0;
    });
    if (!asAtStart) {
        v.kind = Verdict::kInvalid;
        v.line = "OFFLINE: INVALID (the image is not as it was at the start)";
    }
    g_session = nullptr;
    g_cover.clear();
    ResolveModels({});
    *text = t;
    return v;
}

namespace {

constexpr DWORD kSelfTestBase = 0x400000, kSelfTestSize = 0x20000;
DWORD g_maxSeconds = 7200; // --max-seconds (0: no limit)

void Usage()
{
    std::printf(
        "usage: offline_compare --exe <the game's exe> [--snapshot <file>]... [--game-report <file>]...\n"
        "                       [--report <file.json>] [--seed <n>] [--scale <n>] [--only <switch>] [--timeout <ms>]\n"
        "                       [--repro <switch> <phase> <input> [--save <file>]] [--max-seconds <n>]\n"
        "                       [--coverage] [--inputs own|generic|generic-wide|code] [--far] [--no-all-ours] [--stop-after <n>]\n"
        "                       [--max-events <n>] [--list-registrations] [--larger] [--try-out <switch>[,<switch>]...]\n"
        "                       [--game-reports-from <file>]\n"
        "       offline_compare --self-test\n"
        "       offline_compare --hang-test\n"
        "--only takes one switch or several with commas. --coverage measures which of the original's code the\n"
        "inputs run instead of comparing (its last line is COVERAGE: ...). --inputs generic or code leaves the\n"
        "hand-written inputs out (generic-wide gives far arguments also to functions that write memory: they may then\n"
        "write anywhere, this program's memory included; for finding out why a run does not end). --max-seconds ends a run that does not end (default 7200; the run is INVALID).\n"
        "--max-events is how many callee entries and import calls one call's record holds (default 65536); a call\n"
        "that makes more makes the run INVALID.\n"
        "--game-reports-from names a UTF-8 file that lists the game's reports: \"game reports: <n>\", then n lines, a path\n"
        "each (as --game-report for each, in that order; no limit on their number).\n"
        "--try-out is for trying a deliberately wrong build: the inputs of the functions named end as soon as each is\n"
        "caught (a difference, and for one that calls others an entry into a callee of ours; the other functions run to\n"
        "their ends). Its last line is TRY-OUT: ..., the exit code 10 more than the verdict's: it is no evidence.\n"
        "--larger compares the game layer's list for it with the tables moved into the larger layout and record\n"
        "numbers past the game's counts (no --snapshot, --game-report, --coverage, --far, --inputs, --trial).\n"
        "--larger --larger-hooks compares the functions the larger layout hooks, each with itself: the hook run twice\n"
        "from the same state must do the same.\n"
        "--larger-break run|counts tests its checks: the move given no memory, or the tables moved with the\n"
        "game's own counts (each must end INVALID).\n"
        "       offline_compare --exe <the game's exe> --trial <address>:<cdecl|stdcall|thiscall>:<n>\n"
        "                       [--trial-patch <address>:<old hex>:<new hex>] [--trial-pointer <argument>:<size>]...\n"
        "                       [--trial-cover <address>]... [--model <dll>!<function>=<value>]... (and the above)\n"
        "                       [--trial-objects <kind>[,<kind>]...] [--trial-this <address>:<stride>:<count>]\n"
        "A trial compares the exe's function at <address> with itself, or with itself with the bytes at the\n"
        "patch's address changed while the second side runs (no implementation of ours); its last line is\n"
        "TRIAL: NO DIFFERENCE, DIFFERENT or INVALID (exit code 0, 1, 3). Nothing the game layer declares for its\n"
        "registrations applies to it; --trial-objects gives it the game layer's heap objects of those kinds, and\n"
        "--trial-this a this on <count> objects of <stride> bytes from <address> (thiscall; the address and the\n"
        "stride in hex, the count in decimal).\n"
        "       offline_compare --launch-test <n> --exe <the game's exe>\n"
        "The exe is read only. The verdict is the last line; the exit code 0 SAME, 1 DIFFERENT, 2 INCOMPLETE,\n"
        "3 INVALID, 4 usage, 5 a coverage run that measured.\n");
}

std::wstring OwnPath()
{
    wchar_t b[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, b, static_cast<DWORD>(std::size(b)));
    return std::wstring(b, n);
}

// Starts this program again, suspended; reserves the image's range (committed, write-watched) and every free range
// below this program's own image (no access); lets it run and waits. Returns its exit code (3 when the range could
// not be reserved).
// Whether a run has heap objects (the parent reserves their memory then, and only then: nothing else ever sees it):
// a trial given kinds, or a build that gives some registration a kind.
bool HeapWanted(const Game &game, const std::vector<std::wstring> &args)
{
    return game.heapUseCount > 0 || std::find(args.begin(), args.end(), L"--trial-objects") != args.end();
}

int StartChild(DWORD base, DWORD size, bool quiet, DWORD largerBytes = 0, bool heap = false,
               const std::vector<std::pair<DWORD, DWORD>> &real = {})
{
    std::wstring cmd = GetCommandLineW();
    cmd += L" --offline-child";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(OwnPath().c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr,
                        &si, &pi)) {
        std::printf("OFFLINE: INVALID (this program could not be started again: error %lu)\n", GetLastError());
        return 3;
    }
    void *p = VirtualAllocEx(pi.hProcess, reinterpret_cast<void *>(static_cast<std::uintptr_t>(base)), size,
                             MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_EXECUTE_READWRITE);
    if (p != reinterpret_cast<void *>(static_cast<std::uintptr_t>(base))) {
        const DWORD e = GetLastError();
        TerminateProcess(pi.hProcess, 3);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        if (!quiet) {
            std::printf("OFFLINE: INVALID (the range 0x%lx + 0x%lx could not be reserved: error %lu)\n", base, size, e);
        }
        return 3;
    }
    // The memory after the image (scratch and the allocation model's), watched as the image is; the gap before it
    // is left to the loop below, which makes it no-access.
    const DWORD arena = ArenaBase(base, size);
    void *q = VirtualAllocEx(pi.hProcess, reinterpret_cast<void *>(static_cast<std::uintptr_t>(arena)), kArenaSize,
                             MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
    if (q != reinterpret_cast<void *>(static_cast<std::uintptr_t>(arena))) {
        const DWORD e = GetLastError();
        TerminateProcess(pi.hProcess, 3);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        if (!quiet) {
            std::printf("OFFLINE: INVALID (the range 0x%lx + 0x%lx after the image could not be reserved: error %lu)\n",
                        arena, kArenaSize, e);
        }
        return 3;
    }
    // The memory for the larger tables (--larger, and the self-test), watched as the image is, after a gap of its own.
    if (largerBytes) {
        const DWORD at = LargerBase(base, size);
        void *x = VirtualAllocEx(pi.hProcess, reinterpret_cast<void *>(static_cast<std::uintptr_t>(at)), largerBytes,
                                 MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
        if (x != reinterpret_cast<void *>(static_cast<std::uintptr_t>(at))) {
            const DWORD e = GetLastError();
            TerminateProcess(pi.hProcess, 3);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            if (!quiet) {
                std::printf("OFFLINE: INVALID (the range 0x%lx + 0x%lx for the larger tables could not be reserved: "
                            "error %lu)\n",
                            at, largerBytes, e);
            }
            return 3;
        }
    }
    // The heap objects' memory: reserved with write watching, nothing committed (the child commits each function's
    // objects in its phase).
    if (heap) {
        void *x = VirtualAllocEx(pi.hProcess, reinterpret_cast<void *>(static_cast<std::uintptr_t>(kHeapBase)),
                                 kHeapSize, MEM_RESERVE | MEM_WRITE_WATCH, PAGE_READWRITE);
        if (x != reinterpret_cast<void *>(static_cast<std::uintptr_t>(kHeapBase))) {
            const DWORD e = GetLastError();
            TerminateProcess(pi.hProcess, 3);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            if (!quiet) {
                std::printf("OFFLINE: INVALID (the range 0x%lx + 0x%lx for the heap objects could not be reserved: "
                            "error %lu)\n",
                            kHeapBase, kHeapSize, e);
            }
            return 3;
        }
    }
    // The game's own heap objects (the snapshots' .heap): their ranges at the addresses they had in the game, watched,
    // nothing committed. One that cannot be reserved (something of the child's is there) is not moved: the run is
    // invalid.
    for (const auto &r : real) {
        void *x = VirtualAllocEx(pi.hProcess, reinterpret_cast<void *>(static_cast<std::uintptr_t>(r.first)),
                                 r.second - r.first, MEM_RESERVE | MEM_WRITE_WATCH, PAGE_READWRITE);
        if (x != reinterpret_cast<void *>(static_cast<std::uintptr_t>(r.first))) {
            const DWORD e = GetLastError();
            TerminateProcess(pi.hProcess, 3);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            if (!quiet) {
                std::printf("OFFLINE: INVALID (the range 0x%lx .. 0x%lx of the snapshots' heap objects could not be "
                            "reserved: error %lu)\n",
                            r.first, r.second, e);
            }
            return 3;
        }
    }
    const DWORD own = static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)));
    for (DWORD a = kGranularity; a < own;) {
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQueryEx(pi.hProcess, reinterpret_cast<void *>(static_cast<std::uintptr_t>(a)), &m, sizeof(m))) {
            break;
        }
        const DWORD lo = static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(m.BaseAddress));
        DWORD hi = lo + static_cast<DWORD>(m.RegionSize);
        if (hi > own || hi < lo) {
            hi = own;
        }
        if (m.State == MEM_FREE) {
            const DWORD from = (lo + kGranularity - 1) / kGranularity * kGranularity;
            const DWORD to = hi / kGranularity * kGranularity;
            if (to > from) {
                VirtualAllocEx(pi.hProcess, reinterpret_cast<void *>(static_cast<std::uintptr_t>(from)), to - from,
                               MEM_RESERVE, PAGE_NOACCESS);
            }
        }
        a = hi;
    }
    // The child ends with this process (a driver's time limit that ends this one must not leave the child running).
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof(li));
        AssignProcessToJobObject(job, pi.hProcess);
    }
    ResumeThread(pi.hThread);
    // The whole run has a time limit of its own: a child that does not end (whatever the reason) is ended, and the
    // run is invalid rather than left without a verdict.
    bool ended = WaitForSingleObject(pi.hProcess, g_maxSeconds ? g_maxSeconds * 1000 : INFINITE) == WAIT_OBJECT_0;
    if (!ended) {
        TerminateProcess(pi.hProcess, 3);
        WaitForSingleObject(pi.hProcess, 10000);
        if (!quiet) {
            std::fflush(stdout);
            std::printf("OFFLINE: INVALID (the run did not end within %lu s and was ended)\n", g_maxSeconds);
            std::fflush(stdout);
        }
    }
    if (job) {
        CloseHandle(job);
    }
    DWORD code = 3;
    GetExitCodeProcess(pi.hProcess, &code);
    if (!ended) {
        code = 3;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}

// What this process has below its image: how much is reserved no-access, in how many ranges.
DWORD g_imageBase = 0, g_imageSize = 0;

std::string ReservedSummary()
{
    unsigned long long bytes = 0, writableBytes = 0;
    int ranges = 0, writableRanges = 0;
    for (DWORD a = kGranularity; a < g_ownBase;) {
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(reinterpret_cast<void *>(static_cast<std::uintptr_t>(a)), &m, sizeof(m))) {
            break;
        }
        if (m.State == MEM_RESERVE && m.AllocationProtect == PAGE_NOACCESS && m.Type == MEM_PRIVATE) {
            bytes += m.RegionSize;
            ++ranges;
        }
        // Writable memory below this program that is not the image: what the system set up before the ranges were
        // reserved (the first thread's stack, the process parameters). A stray write there would not fault.
        const DWORD lo = static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(m.BaseAddress));
        const bool image = lo >= g_imageBase && lo < g_imageBase + g_imageSize;
        const DWORD writable = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if (m.State == MEM_COMMIT && (m.Protect & writable) && !image) {
            writableBytes += m.RegionSize;
            ++writableRanges;
        }
        a = static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(m.BaseAddress) + m.RegionSize);
    }
    char b[200];
    std::snprintf(b, sizeof(b),
                  "%llu MB in %d ranges below 0x%08lx; writable there and not the image: %llu KB in %d ranges",
                  bytes >> 20, ranges, g_ownBase, writableBytes >> 10, writableRanges);
    return b;
}

// --larger: the memory the parent reserved for the moved tables, handed to core::relocate as its span.
DWORD g_largerAt = 0, g_largerBytes = 0, g_largerAsked = 0;
void *LargerReserve(DWORD bytes)
{
    g_largerAsked = bytes;
    return bytes <= g_largerBytes ? reinterpret_cast<void *>(static_cast<std::uintptr_t>(g_largerAt)) : nullptr;
}

bool OnLargerList(const Game &game, const char *name)
{
    for (int i = 0; game.larger && i < game.larger->argCount; ++i) {
        if (std::strcmp(game.larger->args[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

bool WriteText(const std::wstring &path, const std::string &text)
{
    const std::wstring tmp = path + L".part";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD w = 0;
    const BOOL ok = WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &w, nullptr);
    CloseHandle(h);
    return ok && w == text.size() && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

} // namespace

bool RegionHasByte(const Region &r, DWORD a)
{
    if (a < r.address) {
        return false;
    }
    const DWORD off = a - r.address;
    return r.stride ? (off / r.stride < r.count && off % r.stride < r.size) : off < r.size;
}

bool RegionHasPage(const Region &r, DWORD page)
{
    // Records with bytes between them that are not declared: asked byte by byte.
    if (r.stride > r.size) {
        return false;
    }
    const unsigned long long bytes = r.stride ? static_cast<unsigned long long>(r.stride) * r.count : r.size;
    return page >= r.address && static_cast<unsigned long long>(page - r.address) + kPage <= bytes;
}

bool ParseReportList(const std::vector<std::uint8_t> &b, std::vector<std::wstring> *reports, std::string *why)
{
    std::vector<std::string> lines;
    std::string line;
    for (u8 c : b) {
        if (c == '\n') {
            lines.push_back(line);
            line.clear();
        }
        else if (c != '\r') {
            line += static_cast<char>(c);
        }
    }
    const std::string head = "game reports: ";
    if (!line.empty() || lines.empty() || lines[0].rfind(head, 0) != 0 ||
        lines[0].substr(head.size()) != std::to_string(lines.size() - 1) || lines.size() < 2) {
        *why = "it is not \"game reports: <n>\" and n lines";
        return false;
    }
    for (size_t i = 1; i < lines.size(); ++i) {
        const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, lines[i].data(),
                                          static_cast<int>(lines[i].size()), nullptr, 0);
        if (n <= 0) {
            *why = "line " + std::to_string(i + 1) + " is empty or not UTF-8";
            return false;
        }
        std::wstring w(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, lines[i].data(), static_cast<int>(lines[i].size()), w.data(), n);
        reports->push_back(w);
    }
    return true;
}

namespace {

bool ReadReportList(const std::wstring &path, std::vector<std::wstring> *reports, std::string *why)
{
    std::vector<u8> b;
    if (!ReadFileBytes(path, &b)) {
        *why = "it cannot be read";
        return false;
    }
    return ParseReportList(b, reports, why);
}

int RunReal(const Game &game, const std::vector<std::wstring> &args)
{
    std::wstring exe, report, only, save;
    std::vector<std::wstring> snaps, reports;
    unsigned seed = 1;
    int scale = 1;
    std::string reproName;
    int reproPhase = -1;
    long reproSeq = -1;
    bool coverage = false, farInputs = false, noAllOurs = false, listRegistrations = false, largerRun = false;
    bool probes = false; // --larger-hooks (with --larger): the hooked functions, each with itself
    // --larger-break: a test of the checks before a larger run (run: the move is given too little memory and fails;
    // counts: the tables moved with the game's own counts). Either must end the run INVALID.
    int largerBreak = 0;
    long stopAfter = 0;
    std::vector<std::string> tryOut;
    bool roomBreak = false;
    int inputMode = 0;
    std::vector<ImportModel> models;
    std::vector<std::string> modelNames;
    std::string trialWhy;
    std::vector<std::string> trialKinds;
    ThisObjects trialThis{};
    bool trialThisGiven = false;
    const auto hexBytes = [](const std::string &h, std::vector<u8> *out) {
        out->clear();
        if (h.size() % 2 || h.empty()) {
            return false;
        }
        for (size_t k = 0; k < h.size(); k += 2) {
            char *e = nullptr;
            const std::string two = h.substr(k, 2);
            out->push_back(static_cast<u8>(std::strtoul(two.c_str(), &e, 16)));
            if (*e) {
                return false;
            }
        }
        return true;
    };
    for (size_t i = 0; i < args.size(); ++i) {
        const std::wstring &a = args[i];
        auto next = [&]() -> std::wstring { return i + 1 < args.size() ? args[++i] : L""; };
        if (a == L"--trial") {
            // <address>:<cdecl|stdcall|thiscall>:<stack arguments>
            const std::string t = Narrow(next());
            const size_t c1 = t.find(':'), c2 = t.find(':', c1 + 1);
            const std::string conv = c1 == std::string::npos || c2 == std::string::npos ? "" : t.substr(c1 + 1, c2 - c1 - 1);
            const int n = c2 == std::string::npos ? -1 : std::atoi(t.c_str() + c2 + 1);
            g_trial.on = true;
            g_trial.address = static_cast<DWORD>(std::strtoul(t.c_str(), nullptr, 16));
            if (n < 0 || n > kMaxArgs || (conv != "cdecl" && conv != "stdcall" && conv != "thiscall")) {
                trialWhy = "--trial takes <address>:<cdecl|stdcall|thiscall>:<stack arguments>";
            }
            g_trial.convention = conv == "stdcall" ? Stdcall(n) : conv == "thiscall" ? Thiscall(n) : Cdecl(n);
        }
        else if (a == L"--trial-patch") {
            // <address>:<the bytes there now>:<the bytes ours' side runs with>, in hex
            const std::string t = Narrow(next());
            const size_t c1 = t.find(':'), c2 = t.find(':', c1 + 1);
            g_trial.patch = true;
            g_trial.patchAt = static_cast<DWORD>(std::strtoul(t.c_str(), nullptr, 16));
            if (c1 == std::string::npos || c2 == std::string::npos ||
                !hexBytes(t.substr(c1 + 1, c2 - c1 - 1), &g_trial.oldBytes) ||
                !hexBytes(t.substr(c2 + 1), &g_trial.newBytes) || g_trial.oldBytes.size() != g_trial.newBytes.size()) {
                trialWhy = "--trial-patch takes <address>:<old bytes>:<new bytes> of the same length";
            }
        }
        else if (a == L"--trial-pointer") {
            // <argument from 0>:<size in bytes>
            const std::string t = Narrow(next());
            const int k = std::atoi(t.c_str());
            const size_t c = t.find(':');
            const DWORD size = c == std::string::npos ? 0 : static_cast<DWORD>(std::strtoul(t.c_str() + c + 1, nullptr, 0));
            if (k < 0 || k >= kMaxArgs || size == 0 || size > 0x10000) {
                trialWhy = "--trial-pointer takes <argument>:<size>";
            }
            g_trial.pointers.push_back({k, size});
        }
        else if (a == L"--trial-cover") {
            g_trial.cover.push_back(static_cast<DWORD>(std::wcstoul(next().c_str(), nullptr, 16)));
        }
        else if (a == L"--trial-objects") {
            // <kind>[,<kind>]...: the game layer's heap objects of those kinds
            const std::string t = Narrow(next());
            for (size_t from = 0; from <= t.size();) {
                const size_t comma = std::min(t.find(',', from), t.size());
                if (comma > from) {
                    trialKinds.push_back(t.substr(from, comma - from));
                }
                from = comma + 1;
            }
            if (trialKinds.empty()) {
                trialWhy = "--trial-objects takes <kind>[,<kind>]...";
            }
        }
        else if (a == L"--trial-this") {
            // <address>:<stride>:<count>, in hex, hex and decimal
            const std::string t = Narrow(next());
            const size_t c1 = t.find(':'), c2 = t.find(':', c1 + 1);
            trialThis.name = nullptr;
            trialThis.base = static_cast<DWORD>(std::strtoul(t.c_str(), nullptr, 16));
            trialThis.stride = c1 == std::string::npos ? 0 : static_cast<DWORD>(std::strtoul(t.c_str() + c1 + 1, nullptr, 16));
            trialThis.count = c2 == std::string::npos ? 0 : std::atoi(t.c_str() + c2 + 1);
            trialThisGiven = true;
            if (c1 == std::string::npos || c2 == std::string::npos || trialThis.count <= 0) {
                trialWhy = "--trial-this takes <address>:<stride>:<count>";
            }
        }
        else if (a == L"--model") {
            // <dll>!<function>=<the value eax gets>: an import the call goes on from (for a trial)
            const std::string t = Narrow(next());
            const size_t eq = t.find('=');
            if (eq == std::string::npos || t.find('!') == std::string::npos) {
                trialWhy = "--model takes <dll>!<function>=<value>";
            }
            else {
                modelNames.push_back(t.substr(0, eq));
                models.push_back({ImportModel::kValue, nullptr,
                                  static_cast<u32>(std::strtoul(t.c_str() + eq + 1, nullptr, 0))});
            }
        }
        else if (a == L"--exe") exe = next();
        else if (a == L"--snapshot") snaps.push_back(next());
        else if (a == L"--game-report") reports.push_back(next());
        else if (a == L"--game-reports-from") {
            const std::wstring from = next();
            std::string why;
            if (!ReadReportList(from, &reports, &why)) {
                std::printf("OFFLINE: INVALID (the list of the game's reports %s: %s)\n", Narrow(from).c_str(), why.c_str());
                return 3;
            }
        }
        else if (a == L"--room-break") roomBreak = true; // (a test: more memory asked for than there can be)
        else if (a == L"--try-out") {
            const std::string t = Narrow(next());
            for (size_t from = 0; from <= t.size();) {
                const size_t comma = std::min(t.find(',', from), t.size());
                tryOut.push_back(t.substr(from, comma - from));
                from = comma + 1;
            }
        }
        else if (a == L"--report") report = next();
        else if (a == L"--seed") seed = static_cast<unsigned>(std::wcstoul(next().c_str(), nullptr, 10));
        else if (a == L"--scale") scale = std::max(1, static_cast<int>(std::wcstol(next().c_str(), nullptr, 10)));
        else if (a == L"--only") only = next();
        else if (a == L"--timeout") g_timeoutMs = static_cast<DWORD>(std::wcstoul(next().c_str(), nullptr, 10));
        else if (a == L"--save") save = next();
        else if (a == L"--repro") {
            reproName = Narrow(next());
            reproPhase = static_cast<int>(std::wcstol(next().c_str(), nullptr, 10));
            reproSeq = std::wcstol(next().c_str(), nullptr, 10);
        }
        else if (a == L"--offline-child") {
        }
        else if (a == L"--max-seconds") next();
        else if (a == L"--coverage") coverage = true;
        else if (a == L"--list-registrations") listRegistrations = true;
        else if (a == L"--larger") largerRun = true;
        else if (a == L"--larger-hooks") probes = true;
        else if (a == L"--larger-break") {
            const std::wstring b = next();
            largerBreak = b == L"run" ? 1 : b == L"counts" ? 2 : -1;
        }
        else if (a == L"--far") farInputs = true;
        else if (a == L"--no-all-ours") noAllOurs = true;
        else if (a == L"--stop-after") stopAfter = std::wcstol(next().c_str(), nullptr, 10);
        else if (a == L"--max-events") {
            const unsigned long n = std::wcstoul(next().c_str(), nullptr, 10);
            if (n == 0 || n > kLargestMaxEvents) {
                std::printf("--max-events takes 1 .. %zu\n", kLargestMaxEvents);
                Usage();
                return 4;
            }
            g_maxEvents = n;
        }
        else if (a == L"--inputs") {
            const std::wstring m = next();
            inputMode = m == L"generic" ? 1 : m == L"code" ? 2 : m == L"generic-wide" ? 3 : m == L"own" ? 0 : -1;
            if (inputMode < 0) {
                Usage();
                return 4;
            }
        }
        else {
            std::printf("unknown argument %s\n", Narrow(a).c_str());
            Usage();
            return 4;
        }
    }
    if (exe.empty()) {
        Usage();
        return 4;
    }
    if (!tryOut.empty() && (coverage || farInputs || inputMode || noAllOurs || stopAfter || g_trial.on ||
                            !reproName.empty())) {
        std::printf("--try-out takes no --coverage, --far, --inputs, --no-all-ours, --stop-after, --trial or "
                    "--repro\n");
        Usage();
        return 4;
    }
    std::set_new_handler(&OutOfMemory);
    if (roomBreak) {
        void *volatile all = ::operator new(0x7ff00000);
        ::operator delete(all);
    }
    const auto cfgOwned = std::make_unique<RunConfig>();
    RunConfig &cfg = *cfgOwned;
    cfg.exeSha = game.exeSha256;
    std::vector<u8> file;
    std::string why;
    DWORD base = 0, size = 0;
    if (!ReadFileBytes(exe, &file)) {
        why = "the exe cannot be read";
    }
    else {
        LoadImage(file, game.exeSha256, &base, &size, &cfg.importNames, &why);
    }
    if (!why.empty()) {
        std::printf("OFFLINE: INVALID (%s)\n", why.c_str());
        return 3;
    }
    g_imageBase = base;
    g_imageSize = size;
    // --larger: the tables moved into the memory after the arena before anything else reads the image (the committed
    // and the loaded state are the moved ones); the old places and the room nobody uses hold the pattern.
    DWORD largerBytes = 0;
    std::vector<std::pair<DWORD, DWORD>> largerOld, largerPast;
    if (largerRun) {
        std::string refuse;
        if (!game.larger) {
            refuse = "--larger: this build has no larger tables";
        }
        else if (!snaps.empty() || !reports.empty()) {
            refuse = "--larger takes no --snapshot and no --game-report (both name the game's own records)";
        }
        else if (coverage || farInputs || inputMode || g_trial.on || !save.empty()) {
            refuse = "--larger takes no --coverage, --far, --inputs, --trial or --save";
        }
        else if (probes && (!only.empty() || !tryOut.empty() || !game.larger->probeCount)) {
            refuse = "--larger-hooks compares the game's list of hooked functions, all of it: no --only, no --try-out";
        }
        else if (largerBreak < 0) {
            refuse = "--larger-break takes run or counts";
        }
        if (!refuse.empty()) {
            std::printf("%s\n", refuse.c_str());
            Usage();
            return 4;
        }
        largerBytes = (game.larger->bytes() + kGranularity - 1) / kGranularity * kGranularity;
        const DWORD at = LargerBase(base, size);
        MEMORY_BASIC_INFORMATION m{};
        if (!largerBytes || !VirtualQuery(reinterpret_cast<void *>(static_cast<std::uintptr_t>(at)), &m, sizeof(m)) ||
            m.AllocationBase != reinterpret_cast<void *>(static_cast<std::uintptr_t>(at)) || m.State != MEM_COMMIT ||
            m.RegionSize < largerBytes) {
            std::printf("OFFLINE: INVALID (the range for the larger tables is not reserved)\n");
            return 3;
        }
        std::memset(reinterpret_cast<void *>(static_cast<std::uintptr_t>(at)), 0xcd, largerBytes);
        g_largerAt = at;
        g_largerBytes = largerBreak == 1 ? 0 : largerBytes; // (--larger-break run: nothing to move into)
        core::relocate::SetReserveForTest(&LargerReserve);
        std::string lwhy;
        const bool moved = game.larger->prepare(largerBreak == 2, &lwhy);
        core::relocate::SetReserveForTest(nullptr);
        if (!moved) {
            std::printf("OFFLINE: INVALID (%s; 0x%lx bytes asked for, 0x%lx reserved)\n", lwhy.c_str(), g_largerAsked,
                        g_largerBytes);
            return 3;
        }
        if (core::site::g_movedCount <= 0 || core::site::g_movedNewLow < at ||
            core::site::g_movedNewHigh > at + largerBytes) {
            std::printf("OFFLINE: INVALID (the moved tables are not in the memory reserved for them)\n");
            return 3;
        }
        for (int i = 0; i < core::site::g_movedCount; ++i) {
            const core::site::MovedRange &r = core::site::g_moved[i];
            if (r.from < base || r.to > base + size || r.to < r.from) {
                std::printf("OFFLINE: INVALID (a moved table's old place 0x%lx is not in the image)\n", r.from);
                return 3;
            }
            std::memset(reinterpret_cast<void *>(static_cast<std::uintptr_t>(r.from)), 0xcd, r.to - r.from);
            // The old place, and the room past the copied records (what the game has room for now beyond its own).
            largerOld.push_back({r.from, r.to});
            const DWORD copied = r.to - r.from, room = core::site::g_rangeRoom ? core::site::g_rangeRoom[i] : copied;
            if (room > copied) {
                largerPast.push_back({r.from + r.shift + copied, r.from + r.shift + room});
            }
        }
        if (largerPast.empty()) {
            std::printf("OFFLINE: INVALID (no moved table has room past the game's records)\n");
            return 3;
        }
    }
    cfg.reserved = ReservedSummary();
    const bool heapRun = HeapWanted(game, args);
    for (const std::wstring &p : snaps) {
        Snapshot sn;
        sn.path = p;
        std::vector<u8> b;
        if (!ReadFileBytes(p, &b) || b.size() < 16) {
            std::printf("OFFLINE: INVALID (the snapshot %s cannot be read)\n", Narrow(p).c_str());
            return 3;
        }
        u32 head[4];
        std::memcpy(head, b.data(), 16);
        if (head[0] != 0x504e5354u || head[2] < base || head[3] > size || head[2] - base > size - head[3] ||
            b.size() != 16u + head[3]) {
            std::printf("OFFLINE: INVALID (the snapshot %s is not a snapshot of this image)\n", Narrow(p).c_str());
            return 3;
        }
        char hex[65];
        core::exe::Sha256(b.data(), b.size(), hex);
        sn.sha = hex;
        sn.tick = head[1];
        sn.address = head[2];
        sn.size = head[3];
        sn.bytes.assign(b.begin() + 16, b.end());
        const std::wstring hp = HeapPathOf(p);
        if (heapRun && GetFileAttributesW(hp.c_str()) != INVALID_FILE_ATTRIBUTES) {
            std::vector<u8> hb;
            std::string why;
            auto hf = std::make_shared<HeapFile>();
            if (!ReadFileBytes(hp, &hb) || !ParseHeapFile(std::move(hb), sn.sha, hf.get(), &why)) {
                std::printf("OFFLINE: INVALID (the snapshot's heap objects %s cannot be used: %s)\n", Narrow(hp).c_str(),
                            why.empty() ? "it cannot be read" : why.c_str());
                return 3;
            }
            if (hf->tick != sn.tick) {
                std::printf("OFFLINE: INVALID (the snapshot's heap objects %s are of tick %lu, the snapshot of %lu)\n",
                            Narrow(hp).c_str(), hf->tick, sn.tick);
                return 3;
            }
            hf->path = hp;
            std::vector<u8>().swap(hf->bytes); // read again in each phase that puts its objects in place
            sn.heap = std::move(hf);
        }
        cfg.snapshots.push_back(std::move(sn));
    }
    for (const std::wstring &p : reports) {
        std::vector<u8> b;
        if (!ReadFileBytes(p, &b) ||
            !ReadGameReport(std::string(b.begin(), b.end()), Narrow(p), &cfg.gameRanges)) {
            std::printf("OFFLINE: INVALID (the game's report %s cannot be read)\n", Narrow(p).c_str());
            return 3;
        }
        cfg.gameReportFiles.push_back(Narrow(p));
    }
    const auto owned = std::make_unique<Session>(); // on the heap (as in RunForTest)
    Session &s = *owned;
    s.largerSize = largerBytes;
    s.heapAsked = heapRun;
    for (const Snapshot &sn : cfg.snapshots) {
        if (sn.heap) {
            s.realFiles.push_back(sn.heap.get());
        }
    }
    s.Init(base, size);
    if (s.heapAsked && !s.heapBase) {
        std::printf("OFFLINE: INVALID (%s)\n", s.heapProblem.c_str());
        return 3;
    }
    if (!s.realProblem.empty()) {
        std::printf("OFFLINE: INVALID (%s)\n", s.realProblem.c_str());
        return 3;
    }
    if (largerRun) {
        if (!s.extra) {
            std::printf("OFFLINE: INVALID (the range for the larger tables is not watched)\n");
            return 3;
        }
        s.larger = true;
        s.SetPast(largerOld, largerPast);
        s.renumber = game.larger->renumber;
        cfg.hooks.assign(game.larger->hooks, game.larger->hooks + game.larger->hookCount);
        cfg.hooksHold = game.larger->hooksHold;
        cfg.probes = probes;
        if (probes) {
            for (int i = 0; i < game.larger->probeCount; ++i) {
                cfg.largerArgs.push_back(game.larger->probes[i].arg);
            }
        }
        else {
            cfg.largerArgs.assign(game.larger->args, game.larger->args + game.larger->argCount);
        }
    }
    s.seed = seed;
    s.scale = scale;
    s.reproName = reproName;
    s.reproPhase = reproPhase;
    s.reproSeq = reproSeq;
    s.reproSave = save;
    s.coverage = coverage;
    s.farInputs = farInputs;
    s.noAllOurs = noAllOurs;
    s.stopAfter = stopAfter;
    s.tryOut = tryOut;
    s.inputMode = inputMode;
    g_session = &s;
    if (!s.arena) {
        std::printf("OFFLINE: INVALID (the range after the image is not reserved)\n");
        return 3;
    }
    for (int i = 0; i < game.stackAddressCount && !probes; ++i) {
        cfg.stackAddresses.push_back(game.stackAddresses[i]);
    }
    for (int i = 0; i < game.calleeArgCount && !probes; ++i) {
        cfg.calleeArgs.push_back(game.calleeArgs[i]);
    }
    // What the game layer declares for its registrations is not for a trial (whose one registration is made here):
    // each of them names a registration the trial's run does not have, which would make it invalid.
    for (int i = 0; i < game.objectCount && !g_trial.on && !probes; ++i) {
        cfg.objects.push_back(game.objects[i]);
    }
    for (int i = 0; i < game.bufferArgCount && !g_trial.on && !probes; ++i) {
        cfg.bufferArgs.push_back(game.bufferArgs[i]);
    }
    for (int i = 0; i < game.endsDomainCount && !g_trial.on && !probes; ++i) {
        cfg.endsDomain.push_back(game.endsDomain[i]);
    }
    for (int i = 0; i < game.pairedArgCount && !g_trial.on && !probes; ++i) {
        cfg.pairedArgs.push_back(game.pairedArgs[i]);
    }
    for (int i = 0; i < game.argEntryCount && !g_trial.on && !probes; ++i) {
        cfg.argEntries.push_back(game.argEntries[i]);
    }
    for (int i = 0; i < game.argRangeCount && !g_trial.on && !probes; ++i) {
        cfg.argRanges.push_back(game.argRanges[i]);
    }
    for (int i = 0; i < game.unreachedMarkCount && !g_trial.on && !probes; ++i) {
        cfg.unreachedMarks.push_back(game.unreachedMarks[i]);
    }
    for (int i = 0; i < game.heapUseCount && !g_trial.on && !probes; ++i) {
        cfg.heapUses.push_back(game.heapUses[i]);
    }
    for (int i = 0; i < game.heapObjectCount; ++i) {
        cfg.heapObjects.push_back(game.heapObjects[i]);
    }
    if (trialWhy.empty() && !g_trial.on && (g_trial.patch || !g_trial.pointers.empty() || !g_trial.cover.empty() ||
                                            !models.empty() || !trialKinds.empty() || trialThisGiven)) {
        trialWhy = "--trial-patch, --trial-pointer, --trial-cover, --trial-objects, --trial-this and --model are for a "
                   "trial (--trial) only";
    }
    if (!trialWhy.empty()) {
        std::printf("%s\n", trialWhy.c_str());
        Usage();
        return 4;
    }
    for (size_t k = 0; k < models.size(); ++k) {
        models[k].name = modelNames[k].c_str();
    }
    if (!models.empty()) {
        ResolveModels(models);
    }
    // A trial: one registration made here for the exe's own function, "ours" being the same address (with the
    // change of --trial-patch while ours' side runs). Nothing of the game layer's is compared.
    static std::unique_ptr<Replaced> trialReg;
    static std::string trialName;
    static std::vector<std::string> trialKindNames; // (kept: the run's HeapUse rows point into it)
    if (g_trial.on) {
        if (g_trial.address < base || g_trial.address + 8 > base + size ||
            (g_trial.patch && (g_trial.patchAt < base || g_trial.patchAt + g_trial.oldBytes.size() > base + size ||
                               std::memcmp(s.img + (g_trial.patchAt - base), g_trial.oldBytes.data(),
                                           g_trial.oldBytes.size()) != 0))) {
            std::printf("TRIAL: INVALID (the address or the bytes to change are not the image's)\n");
            return 3;
        }
        BYTE expect[8];
        std::memcpy(expect, s.img + (g_trial.address - base), 8);
        trialName = "trial_" + Hex(g_trial.address).substr(2);
        const Implementation im{Kind::kStateful,
                                reinterpret_cast<const void *>(static_cast<std::uintptr_t>(g_trial.address)), nullptr,
                                0};
        trialReg = std::make_unique<Replaced>(trialName.c_str(), g_trial.address, expect, g_trial.convention, im,
                                              Branches(0));
        cfg.registrations.push_back(trialReg.get());
        s.fns.push_back(Fn{trialReg.get(), nullptr, nullptr, Stats{}, Stats{}, {}});
        for (const std::string &k : trialKinds) {
            trialKindNames.push_back(k);
        }
        for (const std::string &k : trialKindNames) {
            cfg.heapUses.push_back({trialName.c_str(), k.c_str()});
        }
        if (trialThisGiven) {
            trialThis.name = trialName.c_str();
            cfg.objects.push_back(trialThis);
        }
    }
    if (listRegistrations) {
        // The registrations in the order a run compares them (a driver that runs parts of them puts the parts'
        // results together in this order).
        for (int i = 0; i < game.count; ++i) {
            if (!largerRun || OnLargerList(game, game.list[i]->name)) {
                std::printf("%s\n", game.list[i]->name);
            }
        }
        return 0;
    }
    // The hooked functions as registrations of this run alone: "ours" is the function's own address, which leads
    // through the hook as the original's side does.
    std::deque<Replaced> probeRegs;
    for (int i = 0; probes && i < game.larger->probeCount; ++i) {
        const HookProbe &p = game.larger->probes[i];
        const LargerHook *h = nullptr;
        for (int k = 0; k < game.larger->hookCount; ++k) {
            h = std::strcmp(game.larger->hooks[k].name, p.name) == 0 ? &game.larger->hooks[k] : h;
        }
        if (!h) {
            std::printf("OFFLINE: INVALID (--larger-hooks: %s is no hook of the game's list)\n", p.name);
            return 3;
        }
        const Implementation im{Kind::kStateful,
                                reinterpret_cast<const void *>(static_cast<std::uintptr_t>(h->address)), p.writes,
                                p.writeCount};
        BYTE expect[8];
        std::memcpy(expect, h->expect, sizeof expect);
        probeRegs.emplace_back(p.name, h->address, expect, p.convention, im, Branches(0));
        cfg.registrations.push_back(&probeRegs.back());
        s.fns.push_back(Fn{&probeRegs.back(), p.synthetic, nullptr, Stats{}, Stats{}, {}});
    }
    const std::string onlyList = "," + Narrow(only) + ",";
    for (int i = 0; i < game.count && !g_trial.on && !probes; ++i) {
        const Replaced *r = game.list[i];
        cfg.registrations.push_back(r);
        if (!only.empty() && onlyList.find(std::string(",") + r->name + ",") == std::string::npos) {
            continue;
        }
        if (largerRun && !OnLargerList(game, r->name)) {
            if (!only.empty()) {
                std::printf("OFFLINE: INVALID (--larger: %s is not on the game's list for the larger tables)\n",
                            r->name);
                return 3;
            }
            continue;
        }
        Generate syn = nullptr, real = nullptr;
        for (int k = 0; k < game.inputCount; ++k) {
            if (std::strcmp(game.inputs[k].name, r->name) == 0) {
                syn = game.inputs[k].synthetic;
                real = game.inputs[k].real;
            }
        }
        s.fns.push_back(Fn{r, syn, real, Stats{}, Stats{}, {}});
    }
    for (int k = 0; largerRun && !probes && k < game.larger->argCount; ++k) {
        bool known = false;
        for (int i = 0; i < game.count; ++i) {
            known = known || std::strcmp(game.list[i]->name, game.larger->args[k].name) == 0;
        }
        if (!known) {
            std::printf("OFFLINE: INVALID (the list for the larger tables names %s, which is no registration of the "
                        "build)\n",
                        game.larger->args[k].name);
            return 3;
        }
    }
    if (s.fns.empty()) {
        std::printf("OFFLINE: INVALID (no registration to compare)\n");
        return 3;
    }
    // (How much was reserved below this program varies from one start to the next: only the report has it, so that
    // two runs with the same seed print the same text.)
    std::printf("exe %s; seed %u, scale %d; %zu snapshot(s); %zu game report(s); %zu import slots\n", game.exeSha256,
                seed, scale, cfg.snapshots.size(), cfg.gameReportFiles.size(), cfg.importNames.size());
    for (const Snapshot &sn : cfg.snapshots) {
        std::printf("snapshot %s (tick %lu): %s\n", Narrow(sn.path).c_str(), sn.tick, sn.sha.c_str());
        if (sn.heap) {
            long kept = 0, unkept = 0;
            unsigned long long bytes = 0;
            for (const HeapFileBlock &b : sn.heap->blocks) {
                (b.flags & 1 ? unkept : kept) += 1;
                bytes += b.length;
            }
            std::printf("  with its heap objects (the game's own): %ld objects, %llu bytes, %ld not kept; %s\n", kept,
                        bytes, unkept, sn.heap->sha.c_str());
        }
    }
    std::fflush(stdout);
    // How many imports have a byte count for their arguments (and from where), and which have a model.
    {
        int counted = 0, modelled = 0;
        std::string without, models;
        for (const Import &im : g_imports) {
            counted += im.bytes >= 0;
            if (im.bytes < 0) {
                without += (without.empty() ? "" : ", ") + im.name;
            }
            if (im.model >= 0 && im.bytes >= 0) {
                ++modelled;
                models += (models.empty() ? "" : ", ") + im.name;
            }
        }
        std::printf("imports: %d of %zu with the size of their arguments known%s%s; %d a call goes on from%s%s\n",
                    counted, g_imports.size(), without.empty() ? "" : " (not: ", (without + (without.empty() ? "" : ")")).c_str(),
                    modelled, models.empty() ? "" : ": ", models.c_str());
        if (g_trial.on) {
            std::printf("this run: a trial of %s (%s, %d stack argument(s)), %s\n", Hex(g_trial.address).c_str(),
                        g_trial.convention.conv == Conv::kCdecl     ? "cdecl"
                        : g_trial.convention.conv == Conv::kStdcall ? "stdcall"
                                                                    : "thiscall",
                        g_trial.convention.args,
                        g_trial.patch ? ("ours with the code at " + Hex(g_trial.patchAt) + " changed").c_str()
                                      : "against itself");
        }
        if (coverage || farInputs || inputMode || noAllOurs || stopAfter) {
            std::printf("this run:%s%s%s%s%s\n", coverage ? " coverage of the original's code;" : "",
                        farInputs ? " inputs that may reach outside the image;" : "",
                        inputMode == 1   ? " the generic inputs;"
                        : inputMode == 2 ? " inputs from the code;"
                        : inputMode == 3 ? " the generic inputs, far arguments also for functions that write;"
                                         : "",
                        noAllOurs ? " without the pass where every registration is ours;" : "",
                        stopAfter ? " a function's inputs end after its first differences;" : "");
        }
        if (!tryOut.empty()) {
            std::printf("this run: a try-out, NOT EVIDENCE: the inputs of a named function end once it is caught\n");
        }
        if (largerRun) {
            if (probes) {
                std::printf("this run: the hooked functions of the larger layout, each with itself (the hook and the "
                            "function behind it, twice from the same state)\n");
            }
            std::printf("this run: the tables in the larger layout, %d moved ranges at 0x%lx .. 0x%lx (0x%lx bytes "
                        "watched from 0x%lx); before each call the state renumbered and the record numbers among the "
                        "arguments moved past the game's counts\n",
                        core::site::g_movedCount, core::site::g_movedNewLow, core::site::g_movedNewHigh, s.extraSize,
                        s.extra);
        }
        std::fflush(stdout);
    }
    RunWatched([&] { RunFunctions(s, cfg); });
    std::string text, json;
    const Verdict v = coverage ? DecideCoverage(s, &text, report.empty() ? nullptr : &json)
                               : Decide(s, cfg, &text, report.empty() ? nullptr : &json);
    std::fputs(text.c_str(), stdout);
    std::fflush(stdout);
    int trialCode = -1;
    if (g_trial.on && !coverage) {
        // The trial's own last line (the OFFLINE line above is INCOMPLETE at best: a trial has no marks and no
        // domain). NO DIFFERENCE, DIFFERENT, or INVALID when the tool could not compare.
        const Fn &f = s.fns[0];
        const long diffs = f.st.differences + f.ends.differences + f.endsAll.differences;
        char line[400];
        std::snprintf(line, sizeof(line),
                      "%ld calls, %ld compared, %ld both fault, %ld ended at an import, %ld void; %.1f pages written "
                      "a call",
                      f.st.calls, f.st.compared, f.st.bothFault, f.st.truncated, f.st.voided,
                      f.st.calls ? static_cast<double>(f.st.pagesWritten) / static_cast<double>(f.st.calls) : 0.0);
        // (No time in it: two runs with the same seed must print the same text.)
        std::string t;
        if (v.kind == Verdict::kInvalid) {
            t = "TRIAL: INVALID " + v.line.substr(std::min<size_t>(v.line.size(), 17));
            trialCode = 3;
        }
        else if (diffs) {
            t = "TRIAL: DIFFERENT (" + std::to_string(diffs) + " differences; " + line + ")";
            trialCode = 1;
        }
        else {
            t = std::string("TRIAL: NO DIFFERENCE (") + line + ")";
            trialCode = 0;
        }
        std::printf("%s\n", t.c_str());
        std::fflush(stdout);
    }
    if (!report.empty() && !WriteText(report, json)) {
        std::printf("the report could not be written\n");
        return 3;
    }
    if (!reproName.empty()) {
        return 0;
    }
    if (coverage && v.kind == Verdict::kSame) {
        return 5; // measured: not a verdict
    }
    if (trialCode >= 0) {
        return trialCode;
    }
    const int code = v.kind == Verdict::kSame ? 0 : v.kind == Verdict::kDifferent ? 1 : v.kind == Verdict::kIncomplete ? 2 : 3;
    return tryOut.empty() ? code : 10 + code;
}

} // namespace

int Main(const Game &game)
{
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) {
        args.push_back(argv[i]);
    }
    LocalFree(argv);
    g_ownBase = static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)));
    const bool child = std::find(args.begin(), args.end(), L"--offline-child") != args.end();
    const bool selfTest = std::find(args.begin(), args.end(), L"--self-test") != args.end();
    const bool hangTest = std::find(args.begin(), args.end(), L"--hang-test") != args.end();
    for (size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == L"--max-seconds") {
            g_maxSeconds = static_cast<DWORD>(std::wcstoul(args[i + 1].c_str(), nullptr, 10));
        }
    }
    if (child) {
        AddVectoredExceptionHandler(1, Handler);
        if (hangTest) {
            Sleep(INFINITE); // a child that never ends: its parent must end it
        }
        if (selfTest) {
            return SelfTest();
        }
        if (std::find(args.begin(), args.end(), L"--launch-test") != args.end()) {
            // The parent counts the starts: this one is good when the image's range is ready and something below
            // this program's image is reserved no-access.
            std::wstring exe;
            for (size_t i = 0; i + 1 < args.size(); ++i) {
                if (args[i] == L"--exe") {
                    exe = args[i + 1];
                }
            }
            std::vector<u8> file;
            DWORD base = 0, size = 0;
            std::string why;
            return ReadFileBytes(exe, &file) && Geometry(file, &base, &size, &why) &&
                           ImageRangeReady(base, size, &why) && ReservedNoAccess()
                       ? 0
                       : 3;
        }
        return RunReal(game, args);
    }
    if (hangTest) {
        // The whole run's time limit, on a child that never ends: it must be ended, and the run invalid.
        g_maxSeconds = 2;
        const LONGLONG t0 = Now();
        const int code = StartChild(kSelfTestBase, kSelfTestSize, false);
        const double took = static_cast<double>(Now() - t0) / static_cast<double>(Freq());
        const bool ok = code == 3 && took < 30;
        std::printf("%s a child that does not end is ended after the time limit, the run INVALID (%.0f s)\n",
                    ok ? "ok  " : "FAIL", took);
        std::printf("RESULT: %s (%d failure(s))\n", ok ? "PASS" : "FAIL", ok ? 0 : 1);
        return ok ? 0 : 1;
    }
    if (selfTest) {
        return StartChild(kSelfTestBase, kSelfTestSize, false, kSelfTestLargerSize, true,
                          {{kSelfTestRealHeap, kSelfTestRealHeap + kSelfTestRealHeapSize}});
    }
    std::wstring exe;
    long launches = 0;
    for (size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == L"--exe") {
            exe = args[i + 1];
        }
        if (args[i] == L"--launch-test") {
            launches = std::wcstol(args[i + 1].c_str(), nullptr, 10);
        }
    }
    std::vector<u8> file;
    DWORD base = 0, size = 0;
    std::string why;
    if (exe.empty()) {
        Usage();
        return 4;
    }
    if (!ReadFileBytes(exe, &file) || !Geometry(file, &base, &size, &why)) {
        std::printf("OFFLINE: INVALID (the exe cannot be read%s%s)\n", why.empty() ? "" : ": ", why.c_str());
        return 3;
    }
    if (launches > 0) {
        long ok = 0;
        for (long i = 0; i < launches; ++i) {
            ok += StartChild(base, size, true) == 0;
        }
        std::printf("launch test: %ld of %ld starts reserved the range 0x%lx + 0x%lx\n", ok, launches, base, size);
        return ok == launches ? 0 : 3;
    }
    if (std::find(args.begin(), args.end(), L"--larger") != args.end()) {
        if (!game.larger || !game.larger->bytes()) {
            std::printf("--larger: this build has no larger tables\n");
            Usage();
            return 4;
        }
        const DWORD bytes = (game.larger->bytes() + kGranularity - 1) / kGranularity * kGranularity;
        return StartChild(base, size, false, bytes, HeapWanted(game, args));
    }
    // The snapshots' .heap ranges, for a run with heap objects (the child reads and checks the files again).
    std::vector<std::pair<DWORD, DWORD>> real;
    if (HeapWanted(game, args)) {
        std::vector<std::unique_ptr<HeapFile>> files;
        std::vector<const HeapFile *> given;
        for (size_t i = 0; i + 1 < args.size(); ++i) {
            const std::wstring hp = args[i] == L"--snapshot" ? HeapPathOf(args[i + 1]) : std::wstring();
            if (hp.empty() || GetFileAttributesW(hp.c_str()) == INVALID_FILE_ATTRIBUTES) {
                continue;
            }
            std::vector<u8> hb;
            files.push_back(std::make_unique<HeapFile>());
            if (!ReadFileBytes(hp, &hb) || !ParseHeapFile(std::move(hb), "", files.back().get(), &why)) {
                std::printf("OFFLINE: INVALID (the snapshot's heap objects %s cannot be used: %s)\n", Narrow(hp).c_str(),
                            why.empty() ? "it cannot be read" : why.c_str());
                return 3;
            }
            given.push_back(files.back().get());
        }
        real = HeapFileRanges(given);
    }
    return StartChild(base, size, false, 0, HeapWanted(game, args), real);
}

namespace {

std::string HexOf(const std::uint8_t *p, std::size_t n)
{
    static const char d[] = "0123456789abcdef";
    std::string s;
    for (std::size_t i = 0; i < n; ++i) {
        s += d[p[i] >> 4];
        s += d[p[i] & 15];
    }
    return s;
}

bool BytesOfHex(const std::string &hex, std::uint8_t out[32])
{
    if (hex.size() != 64) {
        return false;
    }
    for (int i = 0; i < 32; ++i) {
        unsigned v = 0;
        if (std::sscanf(hex.c_str() + 2 * i, "%2x", &v) != 1) {
            return false;
        }
        out[i] = static_cast<std::uint8_t>(v);
    }
    return true;
}

constexpr std::uint32_t kHeapFileMagic = 0x50454854; // "THEP" (core/diag/trace.h kHeapMagic)
constexpr std::size_t kHeapHead = 20 + 32, kHeapRowBytes = 24 + 28, kHeapBlockHead = 20;

} // namespace

bool ParseHeapFile(std::vector<std::uint8_t> file, const std::string &snapshotSha, HeapFile *out,
                   std::string *why)
{
    *out = HeapFile{};
    const auto u32 = [&](std::size_t at) {
        std::uint32_t v = 0;
        std::memcpy(&v, file.data() + at, 4);
        return v;
    };
    if (file.size() < kHeapHead + 32 || u32(0) != kHeapFileMagic || u32(4) != 1) {
        *why = "not a .heap of version 1";
        return false;
    }
    char own[65];
    core::exe::Sha256(file.data(), file.size() - 32, own);
    if (HexOf(file.data() + file.size() - 32, 32) != own) {
        *why = "its SHA-256 is not the one at its end (cut short or changed)";
        return false;
    }
    if (!snapshotSha.empty() && HexOf(file.data() + 20, 32) != snapshotSha) {
        *why = "it was written with another snapshot (the snapshot's SHA-256 in it is " + HexOf(file.data() + 20, 32) +
               ")";
        return false;
    }
    const std::size_t end = file.size() - 32;
    const std::uint32_t rows = u32(12), blocks = u32(16);
    std::size_t at = kHeapHead;
    if (rows > 64 || static_cast<unsigned long long>(rows) * kHeapRowBytes > end - at) {
        *why = "its rows do not fit in it";
        return false;
    }
    for (std::uint32_t r = 0; r < rows; ++r, at += kHeapRowBytes) {
        HeapFileRow row;
        const char *k = reinterpret_cast<const char *>(file.data() + at);
        row.kind.assign(k, strnlen(k, 23));
        row.cell = u32(at + 24);
        row.cellStride = u32(at + 28);
        row.cells = u32(at + 32);
        row.countAt = u32(at + 36);
        row.countStride = u32(at + 40);
        row.each = u32(at + 44);
        row.maxCount = u32(at + 48);
        out->rows.push_back(row);
    }
    for (std::uint32_t b = 0; b < blocks; ++b) {
        if (end - at < kHeapBlockHead) {
            *why = "its blocks do not fit in it";
            return false;
        }
        HeapFileBlock k{u32(at), u32(at + 4), u32(at + 8), u32(at + 12), u32(at + 16), at + kHeapBlockHead};
        at += kHeapBlockHead;
        if (k.row >= rows || k.cell >= out->rows[k.row].cells || k.length > end - at ||
            static_cast<unsigned long long>(k.address) + k.length > 0x100000000ull || k.address == 0 ||
            ((k.flags & 1) && k.length)) {
            *why = "a block (row " + std::to_string(k.row) + ", cell " + std::to_string(k.cell) + ") is not one";
            return false;
        }
        at += k.length;
        out->blocks.push_back(k);
    }
    if (at != end) {
        *why = "bytes after its last block";
        return false;
    }
    out->tick = u32(8);
    out->sha = own;
    out->bytes = std::move(file);
    return true;
}

std::vector<std::pair<DWORD, DWORD>> HeapFileRanges(const std::vector<const HeapFile *> &files)
{
    std::vector<std::pair<DWORD, DWORD>> spans;
    for (const HeapFile *f : files) {
        for (const HeapFileBlock &b : f->blocks) {
            if (b.length) {
                const unsigned long long hi = (static_cast<unsigned long long>(b.address) + b.length + 0xffff) / 0x10000 * 0x10000;
                spans.push_back({b.address / 0x10000 * 0x10000, static_cast<DWORD>(hi > 0xffff0000ull ? 0xffff0000ull : hi)});
            }
        }
    }
    std::sort(spans.begin(), spans.end());
    std::vector<std::pair<DWORD, DWORD>> merged;
    for (const auto &s : spans) {
        if (!merged.empty() && s.first <= merged.back().second) {
            merged.back().second = std::max(merged.back().second, s.second);
        }
        else {
            merged.push_back(s);
        }
    }
    return merged;
}

std::vector<std::uint8_t> MakeHeapFileForTest(const std::vector<HeapFileRow> &rows,
                                              const std::vector<HeapFileBlock> &blocks,
                                              const std::vector<std::uint8_t> &contents,
                                              const std::string &snapshotSha, DWORD tick)
{
    std::vector<std::uint8_t> f;
    const auto put = [&](std::uint32_t v) {
        const std::uint8_t *p = reinterpret_cast<const std::uint8_t *>(&v);
        f.insert(f.end(), p, p + 4);
    };
    put(kHeapFileMagic);
    put(1);
    put(tick);
    put(static_cast<std::uint32_t>(rows.size()));
    put(static_cast<std::uint32_t>(blocks.size()));
    std::uint8_t sha[32] = {};
    BytesOfHex(snapshotSha, sha);
    f.insert(f.end(), sha, sha + 32);
    for (const HeapFileRow &r : rows) {
        char k[24] = {};
        std::strncpy(k, r.kind.c_str(), 23);
        f.insert(f.end(), k, k + 24);
        for (DWORD v : {r.cell, r.cellStride, r.cells, r.countAt, r.countStride, r.each, r.maxCount}) {
            put(v);
        }
    }
    std::size_t from = 0;
    for (const HeapFileBlock &b : blocks) {
        for (DWORD v : {b.row, b.cell, b.address, b.length, b.flags}) {
            put(v);
        }
        f.insert(f.end(), contents.begin() + static_cast<std::ptrdiff_t>(from),
                 contents.begin() + static_cast<std::ptrdiff_t>(from + b.length));
        from += b.length;
    }
    char own[65];
    core::exe::Sha256(f.data(), f.size(), own);
    std::uint8_t tail[32];
    BytesOfHex(own, tail);
    f.insert(f.end(), tail, tail + 32);
    return f;
}

std::vector<std::vector<std::int32_t>> PairwiseEnds(const std::vector<std::vector<std::int32_t>> &values,
                                                    const std::vector<std::int32_t> &lo,
                                                    const std::vector<std::int32_t> &hi)
{
    const size_t n = values.size();
    std::vector<std::vector<std::int32_t>> rows;
    if (n == 0 || lo.size() != n || hi.size() != n) {
        return rows;
    }
    for (const auto &v : values) {
        if (v.empty()) {
            return rows;
        }
    }
    const auto index = [&](size_t a, std::int32_t x) {
        const auto &v = values[a];
        return static_cast<size_t>(std::lower_bound(v.begin(), v.end(), x) - v.begin());
    };
    // covered[a * n + b] (a < b): one flag per pairing of a's value i and b's value j, at i * size(b) + j.
    std::vector<std::vector<char>> covered(n * n);
    long long open = 0;
    for (size_t a = 0; a < n; ++a) {
        for (size_t b = a + 1; b < n; ++b) {
            covered[a * n + b].assign(values[a].size() * values[b].size(), 0);
            open += static_cast<long long>(values[a].size() * values[b].size());
        }
    }
    const auto flag = [&](size_t a, size_t ia, size_t b, size_t ib) -> char & {
        return a < b ? covered[a * n + b][ia * values[b].size() + ib] : covered[b * n + a][ib * values[a].size() + ia];
    };
    const auto add = [&](const std::vector<size_t> &row) {
        std::vector<std::int32_t> out(n);
        for (size_t a = 0; a < n; ++a) {
            out[a] = values[a][row[a]];
            for (size_t b = a + 1; b < n; ++b) {
                char &c = flag(a, row[a], b, row[b]);
                if (!c) {
                    c = 1;
                    --open;
                }
            }
        }
        rows.push_back(std::move(out));
    };
    std::vector<size_t> row(n);
    for (const auto *ends : {&lo, &hi}) {
        for (size_t a = 0; a < n; ++a) {
            row[a] = std::min(index(a, (*ends)[a]), values[a].size() - 1);
        }
        add(row);
    }
    std::uint32_t seed = 1;
    const auto draw = [&seed](size_t k) {
        seed = seed * 1103515245u + 12345u;
        return static_cast<size_t>((seed >> 16) % k);
    };
    while (open > 0) {
        // The first pairing in no row yet (in the order of the arguments and their values).
        size_t fa = 0, fb = 0, fi = 0, fj = 0;
        bool found = false;
        for (size_t a = 0; a < n && !found; ++a) {
            for (size_t b = a + 1; b < n && !found; ++b) {
                for (size_t i = 0; i < values[a].size() && !found; ++i) {
                    for (size_t j = 0; j < values[b].size() && !found; ++j) {
                        if (!flag(a, i, b, j)) {
                            fa = a, fb = b, fi = i, fj = j;
                            found = true;
                        }
                    }
                }
            }
        }
        if (!found) {
            break; // cannot happen while open > 0
        }
        std::vector<long long> set(n, -1);
        set[fa] = static_cast<long long>(fi);
        set[fb] = static_cast<long long>(fj);
        for (size_t c = 0; c < n; ++c) {
            if (set[c] >= 0) {
                continue;
            }
            long best = -1;
            std::vector<size_t> ties;
            for (size_t ic = 0; ic < values[c].size(); ++ic) {
                long gain = 0;
                for (size_t d = 0; d < n; ++d) {
                    if (d != c && set[d] >= 0 && !flag(c, ic, d, static_cast<size_t>(set[d]))) {
                        ++gain;
                    }
                }
                if (gain > best) {
                    best = gain;
                    ties.clear();
                }
                if (gain == best) {
                    ties.push_back(ic);
                }
            }
            set[c] = static_cast<long long>(ties[draw(ties.size())]);
        }
        for (size_t a = 0; a < n; ++a) {
            row[a] = static_cast<size_t>(set[a]);
        }
        add(row);
    }
    return rows;
}

} // namespace core::reimpl::offline
