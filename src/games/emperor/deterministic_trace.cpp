// A trace of a deterministic run (deterministic_trace.h).
//
// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...3c0e):
// - The figure list 0x10315d8 keeps its figures through the array object at 0x10315dc: begin 0x10315e0, end 0x10315e4,
//   one Figure pointer per slot (0x47f1b0 returns begin + 4 n; 0x554c00 returns (end - begin) / 4).
// - The figures' tick loop in 0x4e27e0 (sim_tick 0x5371ce): figure_tick_index 0x10aeee4 is the slot; each pass runs
//   0x4e2902 mov eax, [esi]; add esp, 4 (0x4e26c0's argument); mov ecx, esi; call [eax + 0x28] -- the figure's update,
//   __thiscall with no stack arguments (nothing pushed for it), its result unused (0x4e290c reads [esi + 0x41]).
// - A figure's state is the byte at +0x12 (the loop at 0x4e283f; the handler table 0x84e788 is indexed by it).
#include "games/emperor/deterministic_trace.h"

#include "core/diag/guard.h"
#include "core/log.h"
#include "games/emperor/site.h"

#include <cstring>
#include <cwchar>
#include <vector>

namespace emperor::deterministic_trace {
namespace {

constexpr const wchar_t *kVariable = L"IMPRESSIONS_DETERMINISTIC_TRACE";
constexpr DWORD kListBegin = 0x10315e0;
constexpr DWORD kListEnd = 0x10315e4;
const Var<DWORD> kTickIndex{0x10aeee4};
constexpr DWORD kCall = 0x4e2902;
constexpr BYTE kCallCode[10] = {0x8b, 0x06, 0x83, 0xc4, 0x04, 0x8b, 0xce, 0xff, 0x50, 0x28};
constexpr DWORD kMaxSlots = 8000;    // the figure list's length with the larger tables (the game's own: 2,000)
constexpr int kOutsidePerTick = 50;  // kOutside records at most per tick
constexpr DWORD kBufferSize = 1 << 20;

core::diag::Feature g_feature{"deterministic run trace (games/emperor/deterministic_trace)"};
bool g_on = false;
HANDLE g_file = INVALID_HANDLE_VALUE;
std::vector<BYTE> g_buffer;
DWORD g_used = 0;
std::vector<BYTE> g_snapshot;          // every figure's object at the last tick's end
std::vector<const BYTE *> g_snapPtr;   // and its pointer
DWORD g_snapCount = 0;
bool g_haveSnapshot = false;
DWORD g_tick = 0;
DWORD g_frames = 0;
DWORD g_before = 0;
BYTE *g_thunk = nullptr;

DWORD Hash(const BYTE *p, DWORD n, DWORD h = 2166136261u) // FNV-1a
{
    for (DWORD i = 0; i < n; ++i) {
        h = (h ^ p[i]) * 16777619u;
    }
    return h;
}

void Flush()
{
    if (g_used && g_file != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        if (!WriteFile(g_file, g_buffer.data(), g_used, &written, nullptr) || written != g_used) {
            g_on = false;
            core_log("emperor: deterministic trace: writing the file failed (error %lu); trace off",
                     static_cast<unsigned long>(GetLastError()));
        }
    }
    g_used = 0;
}

void Put(const Record &r)
{
    if (g_used + sizeof(r) > g_buffer.size()) {
        Flush();
    }
    std::memcpy(g_buffer.data() + g_used, &r, sizeof(r));
    g_used += sizeof(r);
}

const BYTE *const *Slots(DWORD &count)
{
    auto begin = *core::site::At<const BYTE *const *>(kListBegin);
    auto end = *core::site::At<const BYTE *const *>(kListEnd);
    count = begin && end > begin ? static_cast<DWORD>(end - begin) : 0;
    if (count > kMaxSlots) {
        count = kMaxSlots;
    }
    return begin;
}

DWORD HashFigures()
{
    DWORD n = 0;
    const BYTE *const *s = Slots(n);
    DWORD h = 2166136261u;
    for (DWORD k = 0; k < n; ++k) {
        h = s[k] ? Hash(s[k], kObjectSize, h) : (h ^ 0xffu) * 16777619u;
    }
    return h;
}

struct TickCall {
    DWORD tick;
    const BYTE *random;
    DWORD randomSize;
    unsigned crt;
};

void EnterBody(void *p)
{
    const TickCall &c = *static_cast<TickCall *>(p);
    g_tick = c.tick;
    Put(Record{kEnter, 0, 0, c.tick, Hash(c.random, c.randomSize), c.crt, g_frames, HashFigures()});
    g_frames = 0;
    if (!g_haveSnapshot) {
        return;
    }
    DWORD n = 0;
    const BYTE *const *s = Slots(n);
    int put = 0;
    for (DWORD k = 0; k < n && k < g_snapCount && put < kOutsidePerTick; ++k) {
        const BYTE *was = g_snapshot.data() + k * kObjectSize;
        if (s[k] != g_snapPtr[k]) {
            Put(Record{kOutside, 0, static_cast<WORD>(k), c.tick, 0xffffffffu, 0, 0, 0});
            ++put;
            continue;
        }
        if (!s[k] || std::memcmp(s[k], was, kObjectSize) == 0) {
            continue;
        }
        DWORD first = kObjectSize, last = 0, bytes = 0;
        for (DWORD i = 0; i < kObjectSize; ++i) {
            if (s[k][i] != was[i]) {
                first = first < i ? first : i;
                last = i;
                ++bytes;
            }
        }
        DWORD at8 = 0;
        std::memcpy(&at8, s[k] + 8, 4);
        Put(Record{kOutside, s[k][0x12], static_cast<WORD>(k), c.tick, first, last, bytes, at8});
        ++put;
    }
}

void LeaveBody(void *p)
{
    const TickCall &c = *static_cast<TickCall *>(p);
    Put(Record{kLeave, 0, 0, c.tick, Hash(c.random, c.randomSize), c.crt, 0, HashFigures()});
    DWORD n = 0;
    const BYTE *const *s = Slots(n);
    for (DWORD k = 0; k < n; ++k) {
        g_snapPtr[k] = s[k];
        if (s[k]) {
            std::memcpy(g_snapshot.data() + k * kObjectSize, s[k], kObjectSize);
        }
    }
    g_snapCount = n;
    g_haveSnapshot = true;
}

void BeforeBody(void *p)
{
    g_before = Hash(static_cast<const BYTE *>(p), kObjectSize);
}

void AfterBody(void *p)
{
    const BYTE *f = static_cast<const BYTE *>(p);
    DWORD vtable = 0, at8 = 0;
    std::memcpy(&vtable, f, 4);
    std::memcpy(&at8, f + 8, 4);
    Put(Record{kUpdate, f[0x12], static_cast<WORD>(*kTickIndex), g_tick, vtable, g_before, Hash(f, kObjectSize), at8});
}

void Off(const char *why)
{
    g_on = false;
    core_log("emperor: deterministic trace: %s; trace off", why);
}

// The wrapper the figures' loop calls in place of its four instructions (the first, add esp, 4, stays at the site):
// push ebx; mov ebx, ecx; push ebx; mov eax, Before; call eax; add esp, 4; mov ecx, ebx; mov eax, [ecx];
// call [eax + 0x28]; push ebx; mov eax, After; call eax; add esp, 4; pop ebx; ret.
bool MakeThunk()
{
    g_thunk = static_cast<BYTE *>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!g_thunk) {
        return false;
    }
    const DWORD before = reinterpret_cast<DWORD>(&Before), after = reinterpret_cast<DWORD>(&After);
    BYTE code[] = {0x53, 0x8b, 0xd9, 0x53, 0xb8, 0, 0, 0, 0, 0xff, 0xd0, 0x83, 0xc4, 0x04, 0x8b, 0xcb, 0x8b, 0x01,
                   0xff, 0x50, 0x28, 0x53, 0xb8, 0, 0, 0, 0, 0xff, 0xd0, 0x83, 0xc4, 0x04, 0x5b, 0xc3};
    std::memcpy(code + 5, &before, 4);
    std::memcpy(code + 23, &after, 4);
    std::memcpy(g_thunk, code, sizeof(code));
    FlushInstructionCache(GetCurrentProcess(), g_thunk, sizeof(code));
    return true;
}

} // namespace

bool Attach()
{
    Close();
    constexpr DWORD kChars = 1024; // a test runner pads its variables to one length
    static wchar_t path[kChars];
    const DWORD n = GetEnvironmentVariableW(kVariable, path, kChars);
    if (n == 0) {
        return false;
    }
    if (n >= kChars) {
        core_log("emperor: deterministic trace: %ls is too long; no trace", kVariable);
        return false;
    }
    std::size_t len = std::wcslen(path);
    while (len > 0 && path[len - 1] == L' ') {
        path[--len] = 0;
    }
    if (len == 0) {
        return false;
    }
    if (std::memcmp(core::site::At<BYTE>(kCall), kCallCode, sizeof(kCallCode)) != 0) {
        core_log("emperor: deterministic trace: the figures' update call is not the known one; no trace");
        return false;
    }
    g_file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (g_file == INVALID_HANDLE_VALUE) {
        core_log("emperor: deterministic trace: %ls cannot be written (error %lu); no trace", path,
                 static_cast<unsigned long>(GetLastError()));
        return false;
    }
    g_buffer.assign(kBufferSize, 0);
    g_snapshot.assign(kMaxSlots * kObjectSize, 0);
    g_snapPtr.assign(kMaxSlots, nullptr);
    if (!MakeThunk()) {
        Close();
        core_log("emperor: deterministic trace: no memory for the wrapper; no trace");
        return false;
    }
    BYTE site[10] = {0x83, 0xc4, 0x04, 0x8b, 0xce, 0xe8, 0, 0, 0, 0};
    const DWORD rel = reinterpret_cast<DWORD>(g_thunk) - (kCall + g_imageShift + sizeof(site));
    std::memcpy(site + 6, &rel, 4);
    if (!PatchCode(kCall + g_imageShift, site, sizeof(site))) {
        Close();
        core_log("emperor: deterministic trace: the figures' update call could not be wrapped; no trace");
        return false;
    }
    g_on = true;
    core_log("emperor: deterministic trace: on, to %ls (%u B a record)", path, static_cast<unsigned>(sizeof(Record)));
    return true;
}

bool On()
{
    return g_on;
}

void Frame()
{
    ++g_frames;
}

void Enter(DWORD tick, const BYTE *random, DWORD randomSize, unsigned crt)
{
    TickCall c{tick, random, randomSize, crt};
    if (g_on && !core::diag::Guarded(g_feature, &EnterBody, &c)) {
        Off("an error at a tick's start");
    }
}

void Leave(DWORD tick, const BYTE *random, DWORD randomSize, unsigned crt)
{
    TickCall c{tick, random, randomSize, crt};
    if (g_on && !core::diag::Guarded(g_feature, &LeaveBody, &c)) {
        Off("an error at a tick's end");
    }
    if (g_on) {
        Flush(); // a tick's records reach the file at its end: a run that ends at any time keeps whole ticks
    }
}

void __cdecl Before(const BYTE *figure)
{
    if (g_on && !core::diag::Guarded(g_feature, &BeforeBody, const_cast<BYTE *>(figure))) {
        Off("an error before a figure's update");
    }
}

void __cdecl After(const BYTE *figure)
{
    if (g_on && !core::diag::Guarded(g_feature, &AfterBody, const_cast<BYTE *>(figure))) {
        Off("an error after a figure's update");
    }
}

void Close()
{
    Flush();
    if (g_file != INVALID_HANDLE_VALUE) {
        CloseHandle(g_file);
        g_file = INVALID_HANDLE_VALUE;
    }
    g_on = false;
    g_used = 0;
    g_haveSnapshot = false;
    g_snapCount = 0;
    g_tick = 0;
    g_frames = 0;
}

} // namespace emperor::deterministic_trace
