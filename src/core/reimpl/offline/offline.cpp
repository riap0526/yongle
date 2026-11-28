// The offline comparison (offline.h): the image at its own base, the calls in and out, the comparison, the verdict and
// the report.
#include "core/reimpl/offline/offline.h"

#include "core/platform/exe_identity.h"

#include <shellapi.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>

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

LONG CALLBACK Handler(EXCEPTION_POINTERS *e)
{
    if (!g_offlineInCall || GetCurrentThreadId() != g_workerThread) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const EXCEPTION_RECORD *r = e->ExceptionRecord;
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

// The watchdog: a call that runs longer than the limit is ended (moved to the landing) from the controlling thread.
volatile LONG g_callSeq = 0;
volatile LONGLONG g_callStart = 0;
DWORD g_timeoutMs = 2000;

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
        if ((Now() - start) * 1000 / Freq() < static_cast<LONGLONG>(g_timeoutMs)) {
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
    if (!g_stubCode || slots.size() > 4096) {
        if (!g_stubCode) {
            g_stubCode = static_cast<u8 *>(VirtualAlloc(nullptr, 4096 * 10, MEM_RESERVE | MEM_COMMIT,
                                                        PAGE_EXECUTE_READWRITE));
        }
        if (!g_stubCode || slots.size() > 4096) {
            *why = "no memory for the import stubs";
            return false;
        }
    }
    for (size_t i = 0; i < slots.size(); ++i) {
        u8 *s = g_stubCode + 10 * i;
        s[0] = 0xb8;
        const u32 slot = static_cast<u32>(i);
        std::memcpy(s + 1, &slot, 4);
        s[5] = 0xe9;
        const u32 rel = reinterpret_cast<u32>(&OfflineImportHit) - (reinterpret_cast<u32>(s) + 10);
        std::memcpy(s + 6, &rel, 4);
        const u32 target = reinterpret_cast<u32>(s);
        std::memcpy(reinterpret_cast<void *>(static_cast<std::uintptr_t>(slots[i])), &target, 4);
    }
    FlushInstructionCache(GetCurrentProcess(), g_stubCode, 4096 * 10);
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
    s32 argMin[kMaxArgs], argMax[kMaxArgs];
    std::vector<Diff> diffs;
    std::vector<long> comparedByPhase, diffsByPhase; // phase 0: synthetic, k: snapshot k
    std::vector<std::string> rangeErrors;
    double seconds = 0;
    u32 tailSentinel = kSentinel;
};

struct Fn {
    const Replaced *reg;
    Generate synthetic, real;
    Stats st;
};

struct GameRange {
    std::string file;
    bool argSeen = false;
    int args = 0; // how many arguments the report gives a range for
    s32 argMin[kMaxArgs] = {}, argMax[kMaxArgs] = {};
    std::vector<long> branches;
};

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
    u32 tailSentinel = kSentinel;

    static constexpr size_t kGuard = 64;

    bool Init(DWORD base_, DWORD size_)
    {
        base = base_;
        size = size_;
        img = reinterpret_cast<u8 *>(static_cast<std::uintptr_t>(base));
        shadowStore.assign(size + 2 * kGuard, 0xa5);
        shadow = shadowStore.data() + kGuard;
        std::memcpy(shadow, img, size);
        initial.assign(img, img + size);
        watchBuf.resize(size / kPage + 1);
        return true;
    }

    bool SentinelsOk() const
    {
        if (headSentinel != kSentinel || tailSentinel != kSentinel) {
            return false;
        }
        for (size_t i = 0; i < kGuard; ++i) {
            if (shadowStore[i] != 0xa5 || shadowStore[kGuard + size + i] != 0xa5) {
                return false;
            }
        }
        for (const Fn &f : fns) {
            if (f.st.headSentinel != kSentinel || f.st.tailSentinel != kSentinel) {
                return false;
            }
        }
        return true;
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
        if (std::memcmp(img, shadow, size) != 0) {
            for (DWORD i = 0; i < size; ++i) {
                if (img[i] != shadow[i]) {
                    Fail("the image was not put back (first at " + Hex(base + i) + ")");
                    break;
                }
            }
        }
        if (!SentinelsOk()) {
            Fail("a sentinel of the tool's own state was overwritten");
        }
    }

    void Commit(DWORD address, DWORD n)
    {
        if (address < base || address + n > base + size || address + n < address) {
            Fail("a generator committed memory outside the image (" + Hex(address) + ")");
            return;
        }
        std::memcpy(shadow + (address - base), img + (address - base), n);
    }

    void Reset()
    {
        std::memcpy(img, initial.data(), size);
        std::memcpy(shadow, initial.data(), size);
    }

    void Pages(std::vector<u32> *out)
    {
        ULONG_PTR n = watchBuf.size();
        DWORD gran = 0;
        out->clear();
        if (GetWriteWatch(0, img, size, watchBuf.data(), &n, &gran) != 0) {
            Fail("the write watch cannot be read");
            return;
        }
        for (ULONG_PTR i = 0; i < n; ++i) {
            out->push_back((reinterpret_cast<u32>(watchBuf[i]) - base) / kPage);
        }
    }

    void RestorePages(const std::vector<u32> &pages)
    {
        for (u32 p : pages) {
            std::memcpy(img + p * kPage, shadow + p * kPage, kPage);
        }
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
        c.eaxIn = 0xa5a5a5a5u;
        c.ecxIn = cv.conv == Conv::kThiscall ? in.self : 0xc1c1c1c1u;
        c.edxIn = 0xd2d2d2d2u;
        c.flagsIn = 0x246;
        c.ebxIn = 0xb3b3b3b3u;
        c.esiIn = 0x51515151u;
        c.ediIn = 0xd1d1d1d1u;
        c.ebpIn = 0xbebebebeu;
        c.outcome = kNormal;
        g_fault = {};
        BranchCounters bc{};
        if (ours) {
            std::fill(perCall->begin(), perCall->end(), 0);
            bc = {perCall->data(), static_cast<int>(perCall->size()), oor};
            t_branches = &bc;
        }
        ResetWriteWatch(img, size);
        InterlockedExchange64(&g_callStart, Now());
        InterlockedIncrement(&g_callSeq);
        OfflineCall();
        t_branches = nullptr;
        side->call = c;
        side->fault = g_fault;
        Pages(&side->pages);
    }

    bool InDeclared(DWORD a) const
    {
        const Implementation &im = cur->reg->impl;
        for (int i = 0; i < im.writeCount; ++i) {
            const Region &r = im.writes[i];
            if (a < r.address) {
                continue;
            }
            const DWORD off = a - r.address;
            if (r.stride ? (off / r.stride < r.count && off % r.stride < r.size) : off < r.size) {
                return true;
            }
        }
        return false;
    }

    bool PageHasDeclared(u32 p) const
    {
        const Implementation &im = cur->reg->impl;
        const DWORD lo = base + p * kPage, hi = lo + kPage;
        for (int i = 0; i < im.writeCount; ++i) {
            const Region &r = im.writes[i];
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
            const u8 *now = contents[i], *was = shadow + p * kPage;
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
            std::snprintf(b, sizeof(b), "eax %08lx", s.call.eaxOut);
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

    void Record(const Input &in, const char *what, const Side &so, const Side &sn, DWORD addr)
    {
        Stats &st = cur->st;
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
        t += "; " + phase + ", seed " + std::to_string(seed) + ", input " + std::to_string(seq);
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

    bool Compare(const Input &in)
    {
        if (!invalid.empty() || reproDone) {
            return false;
        }
        Stats &st = cur->st;
        const long mySeq = seq++;
        const bool repro = !reproName.empty();
        if (repro && (reproName != cur->reg->name || reproPhase != phaseIndex || reproSeq != mySeq)) {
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
            if (std::memcmp(img + p * kPage, shadow + p * kPage, kPage) != 0) {
                Fail("a generator changed the image without committing it (page " + Hex(base + p * kPage) + ")");
                return false;
            }
        }
        ++st.calls;
        static Side so, sn;
        const int nm = cur->reg->branches.count;
        static std::vector<long> perCall;
        perCall.assign(static_cast<size_t>(nm), 0);
        long oor = 0;
        RunSide(cur->reg->address, in, &so, false, nullptr, nullptr);
        saved.resize(so.pages.size() * kPage);
        for (size_t i = 0; i < so.pages.size(); ++i) {
            std::memcpy(&saved[i * kPage], img + so.pages[i] * kPage, kPage);
        }
        RestorePages(so.pages);
        RunSide(reinterpret_cast<DWORD>(cur->reg->impl.fn), in, &sn, true, &perCall, &oor);
        // The union of the written pages: the original's content (kept) against ours (in the image now).
        std::vector<u32> all = so.pages;
        all.insert(all.end(), sn.pages.begin(), sn.pages.end());
        std::sort(all.begin(), all.end());
        all.erase(std::unique(all.begin(), all.end()), all.end());
        DWORD stateDiff = 0;
        for (u32 p : all) {
            const u8 *o = shadow + p * kPage;
            for (size_t i = 0; i < so.pages.size(); ++i) {
                if (so.pages[i] == p) {
                    o = &saved[i * kPage];
                    break;
                }
            }
            const u8 *n = img + p * kPage;
            if (std::memcmp(o, n, kPage) != 0) {
                for (DWORD k = 0; k < kPage; ++k) {
                    if (o[k] != n[k]) {
                        stateDiff = base + p * kPage + k;
                        break;
                    }
                }
                break;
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
        const DWORD outO = OutsideDeclared(so.pages, oc.data(), &sameO);
        const DWORD outN = OutsideDeclared(sn.pages, nc.data(), &sameN);
        st.sameValuePages += sameO;
        st.pagesWritten += static_cast<long>(so.pages.size());
        if (skipRestoreOnce && !sn.pages.empty() &&
            std::memcmp(img + sn.pages[0] * kPage, shadow + sn.pages[0] * kPage, kPage) != 0) {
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
            if (std::memcmp(img + p * kPage, shadow + p * kPage, kPage) != 0) {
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
            Record(in, "the memory written differs", so, sn, stateDiff);
            differs = true;
        }
        else if (oo == kNormal) {
            const std::string ce = ConventionError(so), cn = ConventionError(sn);
            const u32 mask = cur->reg->compare.mask;
            if (!ce.empty() || !cn.empty()) {
                Record(in, (ce.empty() ? ("ours: " + cn) : ("the original: " + ce)).c_str(), so, sn, 0);
                differs = true;
            }
            else if ((so.call.eaxOut ^ sn.call.eaxOut) & mask) {
                Record(in, "eax differs", so, sn, 0);
                differs = true;
            }
            if ((so.call.eaxOut ^ sn.call.eaxOut) & ~mask) {
                ++st.eaxOutsideMask;
            }
            st.ecxDiffs += so.call.ecxOut != sn.call.ecxOut;
            st.edxDiffs += so.call.edxOut != sn.call.edxOut;
            st.flagsDiffs += ((so.call.flagsOut ^ sn.call.flagsOut) & 0xcd5u) != 0; // OF DF SF ZF AF PF CF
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
        if (oo == kNormal && on == kNormal) {
            ++st.compared;
            if (st.comparedByPhase.size() <= static_cast<size_t>(phaseIndex)) {
                st.comparedByPhase.resize(static_cast<size_t>(phaseIndex) + 1, 0);
            }
            ++st.comparedByPhase[static_cast<size_t>(phaseIndex)];
            ++(in.inDomain ? st.comparedInDomain : st.comparedOutOfDomain);
            const int na = std::min(cur->reg->convention.args, kMaxArgs);
            for (int i = 0; i < na; ++i) {
                if (!st.argSeen || in.args[i] < st.argMin[i]) {
                    st.argMin[i] = in.args[i];
                }
                if (!st.argSeen || in.args[i] > st.argMax[i]) {
                    st.argMax[i] = in.args[i];
                }
            }
            st.argSeen = st.argSeen || na > 0;
            if (!differs) {
                for (int k = 0; k < nm; ++k) {
                    st.marks[static_cast<size_t>(k)] += perCall[static_cast<size_t>(k)];
                }
            }
        }
        else if (oo == kFault && on == kFault && !differs) {
            ++st.bothFault;
        }
        else if (oo == kImport && on == kImport && !differs) {
            ++st.truncated;
        }
        if (repro) {
            notes.push_back(std::string("input ") + std::to_string(mySeq) + " of " + cur->reg->name + ": original " +
                            OutcomeText(so) + ", ours " + OutcomeText(sn) +
                            (stateDiff ? ", first different byte " + Hex(stateDiff) : ", the memory written the same"));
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
bool Feed::Compare(const Input &in)
{
    return s_->Compare(in);
}
void Feed::Reset()
{
    s_->Reset();
}

namespace {

// The generic generator: every argument from fixed classes, the state as it is.
void Generic(Feed &f)
{
    const int n = 20000 * f.Scale();
    for (int i = 0; i < n; ++i) {
        Input in;
        for (int a = 0; a < kMaxArgs; ++a) {
            switch (f.Rnd(0, 9)) {
            case 0: in.args[a] = f.Rnd(-1, 1); break;
            case 1: in.args[a] = f.Rnd(0, 1) ? 0x7fffffff : static_cast<s32>(0x80000000u); break;
            case 2: in.args[a] = static_cast<s32>(f.Bits()); break;
            case 3: in.args[a] = f.Rnd(3990, 4010); break;
            case 4: in.args[a] = f.Rnd(-300, 300); break;
            default: in.args[a] = f.Rnd(0, 255); break;
            }
        }
        in.inDomain = false; // a generic input is not known to be in any domain
        if (!f.Compare(in)) {
            return;
        }
    }
}

struct Snapshot {
    std::wstring path;
    std::string sha;
    DWORD address = 0, size = 0, tick = 0;
    std::vector<u8> bytes;
};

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
};

Verdict Decide(Session &s, const RunConfig &cfg, std::string *text, std::string *json)
{
    std::string out;
    char line[512];
    std::snprintf(line, sizeof(line), "%-31s %-8s %9s %9s %9s %9s %6s %7s %6s %6s %7s %8s\n", "function", "kind",
                  "calls", "compared", "in-domain", "outside", "diffs", "b-fault", "trunc", "void", "marks",
                  "same-pg");
    out += line;
    long totalMarks = 0, reachedMarks = 0, totalCompared = 0, totalDiffs = 0;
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
                      f.reg->name, f.reg->impl.kind == Kind::kPure ? "pure" : "stateful", st.calls, st.compared,
                      st.comparedInDomain, st.comparedOutOfDomain, st.differences, st.bothFault, st.truncated,
                      st.voided, reached, nm, st.sameValuePages);
        out += line;
        std::string unreached;
        for (int k = 0; k < nm; ++k) {
            if (!st.marks[static_cast<size_t>(k)]) {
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
        if (st.compared == 0) {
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
        if (st.eaxOutsideMask || st.ecxDiffs || st.edxDiffs || st.flagsDiffs) {
            std::snprintf(line, sizeof(line),
                          "  %s: counted apart: eax outside the mask %ld, ecx %ld, edx %ld, flags %ld\n", f.reg->name,
                          st.eaxOutsideMask, st.ecxDiffs, st.edxDiffs, st.flagsDiffs);
            details.push_back(std::string(line, std::strlen(line) - 1));
        }
        // The game's argument ranges and marks: what the game's reports gave, all of them together, against what was
        // compared here.
        int rangeFiles = 0, markFiles = 0;
        bool anyRange = false;
        s32 gameMin[kMaxArgs], gameMax[kMaxArgs];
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
            if (g.second.argSeen) {
                ++rangeFiles;
                for (int i = 0; i < f.reg->convention.args && i < kMaxArgs; ++i) {
                    gameMin[i] = anyRange ? std::min(gameMin[i], g.second.argMin[i]) : g.second.argMin[i];
                    gameMax[i] = anyRange ? std::max(gameMax[i], g.second.argMax[i]) : g.second.argMax[i];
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
            for (int i = 0; i < f.reg->convention.args && i < kMaxArgs; ++i) {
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
            if (g.second.argSeen && g.second.args == f.reg->convention.args) {
                for (int i = 0; i < f.reg->convention.args && i < kMaxArgs; ++i) {
                    const bool outside = !st.argSeen || g.second.argMin[i] < st.argMin[i] ||
                                         g.second.argMax[i] > st.argMax[i];
                    if (outside) {
                        std::snprintf(line, sizeof(line),
                                      "  %s: OUTSIDE THE GENERATED RANGE: argument %d in the game %ld .. %ld, "
                                      "generated %ld .. %ld (%s)",
                                      f.reg->name, i + 1, static_cast<long>(g.second.argMin[i]),
                                      static_cast<long>(g.second.argMax[i]),
                                      st.argSeen ? static_cast<long>(st.argMin[i]) : 0L,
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
    s.Check();
    std::snprintf(line, sizeof(line), "marks: %ld of %ld reached in compared calls (%zu functions)\n", reachedMarks,
                  totalMarks, s.fns.size());
    out += line;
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
                 " compared calls, 0 differences, every mark reached)";
    }
    out += v.line + "\n";
    *text = out;
    if (json) {
        std::string j = "{\"format\":1,\"complete\":true";
        j += ",\"exe_sha256\":" + JsonString(cfg.exeSha);
        j += ",\"seed\":" + std::to_string(s.seed) + ",\"scale\":" + std::to_string(s.scale);
        j += ",\"reserved\":" + JsonString(cfg.reserved);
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
        j += "],\"verdict\":" + JsonString(v.line) + ",\"functions\":[";
        for (size_t i = 0; i < s.fns.size(); ++i) {
            const Fn &f = s.fns[i];
            const Stats &st = f.st;
            j += std::string(i ? "," : "") + "{\"switch\":" + JsonString(f.reg->name);
            j += ",\"address\":" + std::to_string(f.reg->address);
            j += ",\"kind\":" + JsonString(f.reg->impl.kind == Kind::kPure ? "pure" : "stateful");
            j += ",\"calls\":" + std::to_string(st.calls) + ",\"compared\":" + std::to_string(st.compared);
            j += ",\"compared_in_domain\":" + std::to_string(st.comparedInDomain);
            j += ",\"compared_outside_domain\":" + std::to_string(st.comparedOutOfDomain);
            j += ",\"differences\":" + std::to_string(st.differences);
            j += ",\"both_fault\":" + std::to_string(st.bothFault) + ",\"truncated\":" + std::to_string(st.truncated);
            j += ",\"voided\":" + std::to_string(st.voided);
            j += ",\"eax_outside_mask\":" + std::to_string(st.eaxOutsideMask) +
                 ",\"ecx_differences\":" + std::to_string(st.ecxDiffs) +
                 ",\"edx_differences\":" + std::to_string(st.edxDiffs) +
                 ",\"flags_differences\":" + std::to_string(st.flagsDiffs);
            j += ",\"pages_written\":" + std::to_string(st.pagesWritten) +
                 ",\"same_value_pages\":" + std::to_string(st.sameValuePages);
            j += ",\"outside_declared_outside_domain\":" + std::to_string(st.rangeOutsideOutOfDomain);
            j += ",\"seconds\":" + std::to_string(st.seconds);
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
            j += "],\"diffs\":[";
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

void RunFunctions(Session &s, const RunConfig &cfg)
{
    for (Fn &f : s.fns) {
        f.st.marks.assign(static_cast<size_t>(f.reg->branches.count), 0);
        f.st.marksAny.assign(static_cast<size_t>(f.reg->branches.count), 0);
    }
    // The first bytes of every registration, before anything runs.
    for (Fn &f : s.fns) {
        if (std::memcmp(reinterpret_cast<const void *>(static_cast<std::uintptr_t>(f.reg->address)), f.reg->expect,
                        8) != 0) {
            s.Fail(std::string(f.reg->name) + ": the first bytes at " + Hex(f.reg->address) +
                   " are not the registration's");
        }
    }
    if (!s.invalid.empty()) {
        return;
    }
    Feed feed(&s);
    auto runPhase = [&](Fn &f, Generate g, int phaseIndex, const std::string &phase) {
        s.cur = &f;
        s.phase = phase;
        s.phaseIndex = phaseIndex;
        s.seq = 0;
        s.rng.seed(s.seed ^ Fnv(f.reg->name) ^ (static_cast<u32>(phaseIndex) * 0x9e3779b9u));
        const LONGLONG t0 = Now();
        (g ? g : Generic)(feed);
        f.st.seconds += static_cast<double>(Now() - t0) / static_cast<double>(Freq());
        s.Check();
    };
    for (Fn &f : s.fns) {
        if (!s.invalid.empty() || s.reproDone) {
            return;
        }
        s.snapshot = false;
        s.Reset();
        runPhase(f, f.synthetic, 0, "synthetic");
    }
    for (size_t i = 0; i < cfg.snapshots.size(); ++i) {
        const Snapshot &sn = cfg.snapshots[i];
        for (Fn &f : s.fns) {
            if (!s.invalid.empty() || s.reproDone) {
                return;
            }
            s.snapshot = true;
            s.Reset();
            std::memcpy(s.img + (sn.address - s.base), sn.bytes.data(), sn.size);
            s.Commit(sn.address, sn.size);
            runPhase(f, f.real, static_cast<int>(i) + 1, "snapshot " + std::to_string(i + 1));
        }
    }
    s.snapshot = false;
    s.Reset();
}

} // namespace

Verdict RunForTest(DWORD base, DWORD size, const TestOptions &o, std::string *text)
{
    // On the heap, above this program's image: nothing of the tool's state lies where a stray low pointer could reach it.
    const auto owned = std::make_unique<Session>();
    Session &s = *owned;
    s.Init(base, size);
    s.skipRestoreOnce = o.skipRestoreOnce;
    s.breakSentinel = o.breakSentinel;
    for (const TestFunction &t : o.functions) {
        s.fns.push_back(Fn{t.reg, t.synthetic, nullptr, Stats{}});
    }
    const auto cfgOwned = std::make_unique<RunConfig>();
    RunConfig &cfg = *cfgOwned;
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
    RunWatched([&] { RunFunctions(s, cfg); });
    g_timeoutMs = keep;
    std::string t;
    Verdict v = Decide(s, cfg, &t, nullptr);
    // The image must be as it was at the start.
    if (std::memcmp(s.img, s.initial.data(), size) != 0) {
        v.kind = Verdict::kInvalid;
        v.line = "OFFLINE: INVALID (the image is not as it was at the start)";
    }
    *text = t;
    return v;
}

namespace {

constexpr DWORD kSelfTestBase = 0x400000, kSelfTestSize = 0x20000;

void Usage()
{
    std::printf(
        "usage: offline_compare --exe <the game's exe> [--snapshot <file>]... [--game-report <file>]...\n"
        "                       [--report <file.json>] [--seed <n>] [--scale <n>] [--only <switch>] [--timeout <ms>]\n"
        "                       [--repro <switch> <phase> <input> [--save <file>]]\n"
        "       offline_compare --self-test\n"
        "       offline_compare --launch-test <n> --exe <the game's exe>\n"
        "The exe is read only. The verdict is the last line; the exit code 0 SAME, 1 DIFFERENT, 2 INCOMPLETE,\n"
        "3 INVALID, 4 usage.\n");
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
int StartChild(DWORD base, DWORD size, bool quiet)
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
    WaitForSingleObject(pi.hProcess, INFINITE);
    if (job) {
        CloseHandle(job);
    }
    DWORD code = 3;
    GetExitCodeProcess(pi.hProcess, &code);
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

int RunReal(const Game &game, const std::vector<std::wstring> &args)
{
    std::wstring exe, report, only, save;
    std::vector<std::wstring> snaps, reports;
    unsigned seed = 1;
    int scale = 1;
    std::string reproName;
    int reproPhase = -1;
    long reproSeq = -1;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::wstring &a = args[i];
        auto next = [&]() -> std::wstring { return i + 1 < args.size() ? args[++i] : L""; };
        if (a == L"--exe") exe = next();
        else if (a == L"--snapshot") snaps.push_back(next());
        else if (a == L"--game-report") reports.push_back(next());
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
    cfg.reserved = ReservedSummary();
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
    s.Init(base, size);
    s.seed = seed;
    s.scale = scale;
    s.reproName = reproName;
    s.reproPhase = reproPhase;
    s.reproSeq = reproSeq;
    s.reproSave = save;
    for (int i = 0; i < game.count; ++i) {
        const Replaced *r = game.list[i];
        if (!only.empty() && Narrow(only) != r->name) {
            continue;
        }
        Generate syn = nullptr, real = nullptr;
        for (int k = 0; k < game.inputCount; ++k) {
            if (std::strcmp(game.inputs[k].name, r->name) == 0) {
                syn = game.inputs[k].synthetic;
                real = game.inputs[k].real;
            }
        }
        s.fns.push_back(Fn{r, syn, real, Stats{}});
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
    }
    std::fflush(stdout);
    RunWatched([&] { RunFunctions(s, cfg); });
    std::string text, json;
    const Verdict v = Decide(s, cfg, &text, report.empty() ? nullptr : &json);
    std::fputs(text.c_str(), stdout);
    std::fflush(stdout);
    if (!report.empty() && !WriteText(report, json)) {
        std::printf("the report could not be written\n");
        return 3;
    }
    if (!reproName.empty()) {
        return 0;
    }
    switch (v.kind) {
    case Verdict::kSame: return 0;
    case Verdict::kDifferent: return 1;
    case Verdict::kIncomplete: return 2;
    default: return 3;
    }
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
    if (child) {
        AddVectoredExceptionHandler(1, Handler);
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
    if (selfTest) {
        return StartChild(kSelfTestBase, kSelfTestSize, false);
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
    return StartChild(base, size, false);
}

} // namespace core::reimpl::offline
