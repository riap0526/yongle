// Offline test of core/reimpl (not the game): replaced functions on fake game functions of this test, each written in
// its own calling convention (the originals without optimization, so that their first bytes can be hooked).
//   environment   no variable: nothing installed, the original runs as before; every kind of mistake (unknown mode,
//                 unknown switch, a switch in two modes, "all" with others, a bad audit, audit without compare, first
//                 bytes that do not match, an address hooked already) refuses everything and the report says INVALID
//   pure          the same result: 0 differences, SAME; a wrong value: one difference with the arguments and both
//                 values, the caller gets the original's; only bits outside the mask differ: a difference with the
//                 full mask, none with ReturnMask(0xff); edx and ecx returned are the original's; ours writing its own
//                 argument slots does not change what the original gets; a convention that does not fit: INVALID
//   stateful      the same: SAME, the memory as with the original alone; a byte less, a byte more: a difference at
//                 the right record and offset, the memory the original's; ours writing outside its memory, the
//                 original writing outside the declared memory: INVALID (range) with the address when audited, and
//                 not found (the report says 0 audits) when not; a random state not declared: found by the audit,
//                 declared: the same state as the original alone
//   faults        ours faults half way (compare and ours modes): its memory put back, the original runs, the state as
//                 with the original alone, the function off from then on, INVALID, the player told once
//   nesting       a stateful function inside another's comparison follows the outer side; counted apart; the same
//                 function re-entered (compare and ours) leaves the outer call's backup alone
//   threads       another thread runs the original only (counted apart)
//   nothing       compare mode but never called: INVALID (nothing compared), never SAME
//   count-only    N calls counted inside and outside the tick, the registers and flags unchanged, the counts at the
//                 trace's end kept; a list naming an address hooked already, bytes that do not match: refused
//   scan          0 differences when equal; the one combination that differs is reported; a fault of the original
//                 during the scan: invalid
//   branches      the marks of ours counted in the report; a probe lists the marks a test did not reach
//   report        the file: header, final mark, verdict
//   twice         a callee that is still the original runs once in each side: the same gives 0 differences and the
//                 original alone's memory, with the callee run twice as often; ours calling it once less, once more,
//                 with another argument or in an order that matters: one difference each; in an order that changes
//                 nothing: none; its memory not declared: INVALID (range) when audited, not found otherwise; a
//                 random state it draws, not declared: found; the callee re-entering the outer one: only the
//                 outermost compared; a callee whose bytes do not match, hooked already, or a registration of the
//                 build, and a pure function with such a callee: refused
//   inner         a replaced callee switched on follows each side (a pure one in "ours" mode too, its arguments
//                 recorded); off: its original in both, the report says so;
//                 the outer memory not covering it, or not a registration of the build: refused
//   tripwire      (a fake import table) an import outside the list in ours, only in the original, our DirectDraw:
//                 INVALID (outside effect) naming it and the side, the function the original from then on, the
//                 player told once; a harmless one called as often: nothing, more often: one difference; another
//                 thread's calls and calls outside a comparison: not counted, the registers, flags and stack as
//                 without the entry; the slots put back; the last error code the original reads and leaves as
//                 without us; a slot that does not lead to code: refused, nothing changed; "ours" only: none;
//                 observe:imports counts the game thread's calls inside the tick by import
//   leave out     "all,-x" leaves x the original or free for another mode (in either order); a name that is not a
//                 registration, not after "all", twice, a bare "-", x named in two modes: refused; a variable of
//                 6,011 characters read from the environment (not taken as not set), a mistake at its end refused
//   return regs   ReturnEdx: the same edx is SAME, another is one difference (edx_differs), only above the mask is
//                 counted apart, ours mode gives the caller ours' edx; without it edx is only counted and the report
//                 has no edx fields; a 64-bit result is edx:eax in __cdecl, __stdcall and __thiscall, and a callee
//                 called as returning 64 bits gives ours its edx
//   entry regs    an original that leaves eax as it came: ours giving EntryRegisters().eax back is the same (the whole
//                 eax compared), ours returning 0 there is one difference, also in ours mode and in a scan (eax and
//                 edx different on every call); outside a run 0, inside an EntryScope its values
#include "core/diag/autorun.h"
#include "core/diag/guard.h"
#include "core/diag/trace.h"
#include "core/hook/hook.h"
#include "core/hook/limit_table.h"
#include "core/log.h"
#include "core/reimpl/own_entry.h"
#include "core/reimpl/reimpl.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace core::output { // core/platform/exe_identity (linked for the SHA-256)
void SetNoticeFromFirstFrame(const char *, unsigned) {}
} // namespace core::output

namespace core::diag::autorun { // the script's side (core/reimpl only hands it its scan; tested here directly)
void SetScanHooks(const ScanHooks &) {}
} // namespace core::diag::autorun

extern "C" const wchar_t *core_files_folder(void) // core/platform/files (only the real Attach uses it)
{
    return L".\\";
}

struct CoreReimplCallSpec {
    const void *fn;
    std::uint32_t eax, ecx, edx;
    const std::uint32_t *args;
    int n;
};
struct CoreReimplRegs {
    std::uint32_t eax, edx, ecx, flags, espBefore, espAfter;
};
extern "C" void __cdecl CoreReimplCallCapture(const CoreReimplCallSpec *spec, CoreReimplRegs *out);

namespace ri = core::reimpl;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("  %-96s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

// The "game's" .data for the audit, and the memory the stateful fakes write.
alignas(4096) BYTE g_data[65536];
constexpr DWORD kRecords = 10;
BYTE *const kW = g_data + 1000;     // 10 records of 1 byte, 4 bytes apart
BYTE *const kOut = g_data + 3000;   // outside every declared region
std::uint32_t *const kRng = reinterpret_cast<std::uint32_t *>(g_data + 2000);
BYTE *const kB = g_data + 5000;     // the inner function's byte
BYTE *const kA = g_data + 5100;     // the outer function's byte
int g_calledOurs = 0, g_calledOriginal = 0;
std::vector<std::string> g_notes;

long g_tick = 4242;
long Ticks()
{
    return g_tick;
}

void Note(const char *text)
{
    g_notes.push_back(text);
}

DWORD Addr(const void *p)
{
    return reinterpret_cast<DWORD>(p);
}

// The fakes' first bytes as they were before any hook (main reads them first): a registration built while another
// scenario's hook is still in would otherwise take the hook's bytes.
struct Known {
    const void *fn;
    BYTE bytes[8];
};
std::vector<Known> g_known;

void Remember(const void *fn)
{
    Known k{fn, {}};
    std::memcpy(k.bytes, fn, 8);
    g_known.push_back(k);
}

void Bytes(const void *fn, BYTE out[8])
{
    for (const Known &k : g_known) {
        if (k.fn == fn) {
            std::memcpy(out, k.bytes, 8);
            return;
        }
    }
    std::memcpy(out, fn, 8);
}

// Calls a (hooked) function as the game would: the registers it returns.
CoreReimplRegs CallAsGame(const void *fn, std::vector<std::uint32_t> args, std::uint32_t ecx = 0x11111111,
                          std::uint32_t edx = 0x22222222, std::uint32_t eax = 0x33333333)
{
    CoreReimplCallSpec s{fn, eax, ecx, edx, args.data(), static_cast<int>(args.size())};
    CoreReimplRegs r{};
    CoreReimplCallCapture(&s, &r);
    return r;
}

// --- pure fakes (__cdecl, 4 arguments): only al is set; eax's other bits are the first argument, ecx the third, edx
// b + d.
extern "C" __attribute__((naked, noinline)) int __cdecl FakeDirection(int, int, int, int)
{
    asm volatile(".intel_syntax noprefix\n"
                 "mov eax, [esp+4]\n"
                 "mov ecx, [esp+12]\n"
                 "mov edx, [esp+8]\n"
                 "add edx, [esp+16]\n"
                 "mov al, dl\n"
                 "ret\n"
                 ".att_syntax prefix\n");
}
std::uint32_t Expected(int a, int b, int, int d)
{
    return (static_cast<std::uint32_t>(a) & 0xffffff00u) | (static_cast<std::uint32_t>(b + d) & 0xffu);
}
int __cdecl OursDirection(int a, int b, int c, int d)
{
    ri::Branch(static_cast<unsigned>(b + d) & 1u);
    return static_cast<int>(Expected(a, b, c, d));
}
int __cdecl OursDirectionWrongAt(int a, int b, int c, int d) // wrong for one combination only
{
    const std::uint32_t r = Expected(a, b, c, d);
    return static_cast<int>(a == 3 && b == 1 && c == 2 && d == 0 ? r ^ 1u : r);
}
int __cdecl OursDirectionLowOnly(int, int b, int, int d) // only al right: the other bits 0
{
    return static_cast<int>(static_cast<std::uint32_t>(b + d) & 0xffu);
}
// Writes its own argument slots before it returns the right value: the original must still see the arguments.
extern "C" __attribute__((naked, noinline)) int __cdecl OursDirectionScribbles(int, int, int, int)
{
    asm volatile(".intel_syntax noprefix\n"
                 "mov eax, [esp+4]\n"
                 "mov edx, [esp+8]\n"
                 "add edx, [esp+16]\n"
                 "mov al, dl\n"
                 "mov dword ptr [esp+4], 0x7777\n"
                 "mov dword ptr [esp+8], 0x7777\n"
                 "mov dword ptr [esp+16], 0x7777\n"
                 "ret\n"
                 ".att_syntax prefix\n");
}
// The right eax, but ecx and edx other than the original's.
extern "C" __attribute__((naked, noinline)) int __cdecl OursDirectionOtherRegs(int, int, int, int)
{
    asm volatile(".intel_syntax noprefix\n"
                 "mov eax, [esp+4]\n"
                 "mov edx, [esp+8]\n"
                 "add edx, [esp+16]\n"
                 "mov al, dl\n"
                 "mov ecx, 0x5a5a5a5a\n"
                 "mov edx, 0x6b6b6b6b\n"
                 "ret\n"
                 ".att_syntax prefix\n");
}
// A __stdcall function (the callee removes its 4 arguments): registered as __cdecl, the stack does not fit.
extern "C" __attribute__((naked, noinline)) int __stdcall FakeStd(int, int, int, int)
{
    asm volatile(".intel_syntax noprefix\n"
                 "mov eax, [esp+4]\n"
                 "add eax, [esp+8]\n"
                 "nop\n"
                 "ret 16\n"
                 ".att_syntax prefix\n");
}
int __cdecl OursStdAsCdecl(int a, int b, int, int)
{
    return a + b;
}
// A __thiscall function: this in ecx, one stack argument the callee removes; eax = [this] + the argument, ecx and edx
// left as they came.
extern "C" __attribute__((naked, noinline)) int FakeThis()
{
    asm volatile(".intel_syntax noprefix\n"
                 "mov eax, [ecx]\n"
                 "add eax, [esp+4]\n"
                 "ret 4\n"
                 ".att_syntax prefix\n");
}
int __thiscall OursThis(void *self, int a)
{
    ri::Branch(a & 1 ? 1u : 0u);
    return *static_cast<const int *>(self) + a;
}
int __thiscall OursThisWrongField(void *self, int a) // reads the dword after the one this points to
{
    return static_cast<const int *>(self)[1] + a;
}
int __cdecl OursThisAsCdecl(int a) // leaves its argument on the stack
{
    return a;
}

// --- the registers a function returns besides eax, and the ones it came in with.
// FakeDirection's edx is b + d: ours gives it as the upper half of a 64-bit result.
std::uint64_t __cdecl OursDirectionEdx(int a, int b, int c, int d)
{
    return ri::EaxEdx(Expected(a, b, c, d), static_cast<std::uint32_t>(b + d));
}
std::uint64_t __cdecl OursDirectionEdxHigh(int a, int b, int c, int d) // edx wrong only above its low byte
{
    return ri::EaxEdx(Expected(a, b, c, d), static_cast<std::uint32_t>(b + d) ^ 0x100u);
}
// A __stdcall function returning in edx:eax: eax = a + b, edx = a - b; the callee removes its 2 arguments.
extern "C" __attribute__((naked, noinline)) int __stdcall FakeStdEdx(int, int)
{
    asm volatile(".intel_syntax noprefix\n"
                 "mov eax, [esp+4]\n"
                 "mov edx, eax\n"
                 "add eax, [esp+8]\n"
                 "sub edx, [esp+8]\n"
                 "ret 8\n"
                 ".att_syntax prefix\n");
}
std::uint64_t __stdcall OursStdEdx(int a, int b)
{
    return ri::EaxEdx(static_cast<std::uint32_t>(a + b), static_cast<std::uint32_t>(a - b));
}
std::uint64_t __stdcall OursStdEdxWrong(int a, int b)
{
    return ri::EaxEdx(static_cast<std::uint32_t>(a + b), static_cast<std::uint32_t>(b - a));
}
// FakeThis leaves edx as it came: ours gives the entry's edx back.
std::uint64_t __thiscall OursThisEdx(void *self, int a)
{
    return ri::EaxEdx(static_cast<std::uint32_t>(*static_cast<const int *>(self) + a), ri::EntryRegisters().edx);
}
std::uint64_t __thiscall OursThisEdxZero(void *self, int a)
{
    return ri::EaxEdx(static_cast<std::uint32_t>(*static_cast<const int *>(self) + a), 0);
}
// Leaves eax as it came when its argument is 0 (returns at once), else returns the argument + 1.
extern "C" __attribute__((naked, noinline)) int __cdecl FakePass(int)
{
    asm volatile(".intel_syntax noprefix\n"
                 "mov ecx, [esp+4]\n"
                 "test ecx, ecx\n"
                 "je 1f\n"
                 "lea eax, [ecx+1]\n"
                 "1:\n"
                 "ret\n"
                 ".att_syntax prefix\n");
}
int __cdecl OursPass(int a)
{
    return a == 0 ? static_cast<int>(ri::EntryRegisters().eax) : a + 1;
}
int __cdecl OursPassZero(int a) // returns 0 where the original leaves eax as it came
{
    return a == 0 ? 0 : a + 1;
}
int g_thisObject[2] = {1000, 77};
// a / b (idiv): faults when b is 0.
extern "C" __attribute__((naked, noinline)) int __cdecl FakeDivide(int, int)
{
    asm volatile(".intel_syntax noprefix\n"
                 "mov eax, [esp+4]\n"
                 "cdq\n"
                 "idiv dword ptr [esp+8]\n"
                 "ret\n"
                 ".att_syntax prefix\n");
}
int __cdecl OursDivide(int a, int b)
{
    return b == 0 ? 0 : a / b;
}
// For count-only: changes no register and no flag.
extern "C" __attribute__((naked, noinline)) void __cdecl FakeQuiet()
{
    asm volatile(".intel_syntax noprefix\n"
                 "push ebp\n"
                 "mov ebp, esp\n"
                 "nop\n"
                 "nop\n"
                 "nop\n"
                 "pop ebp\n"
                 "ret\n"
                 ".att_syntax prefix\n");
}

// --- stateful fakes (__cdecl, no arguments)

__attribute__((noinline, optnone)) int __cdecl OrigState()
{
    for (DWORD i = 0; i < kRecords; ++i) {
        kW[i * 4] = static_cast<BYTE>(kW[i * 4] + i + 1);
    }
    ++g_calledOriginal;
    return 7;
}
int __cdecl OursState()
{
    ++g_calledOurs;
    for (DWORD i = 0; i < kRecords; ++i) {
        kW[i * 4] = static_cast<BYTE>(kW[i * 4] + i + 1);
    }
    return 7;
}
int __cdecl OursStateLess() // record 6 not written
{
    for (DWORD i = 0; i < kRecords; ++i) {
        if (i != 6) {
            kW[i * 4] = static_cast<BYTE>(kW[i * 4] + i + 1);
        }
    }
    return 7;
}
int __cdecl OursStateMore() // record 3 written twice
{
    OursState();
    kW[3 * 4] = static_cast<BYTE>(kW[3 * 4] + 1);
    return 7;
}
int __cdecl OursStateOutside() // also writes outside its memory
{
    OursState();
    ++*kOut;
    return 7;
}
// A table of the "game's" .data moved to memory of our own (core/hook/relocate.h): kT is where the game names it, the
// moved place is g_movedTable. A write into it outside the declared memory must be found at the new place and reported
// by the game's own address.
BYTE *const kT = g_data + 8192; // one page, wholly inside .data
alignas(4096) BYTE g_movedTable[4096];
core::site::MovedRange g_movedRange{};
int __cdecl OursStateMovedOutside()
{
    OursState();
    ++*core::site::At<BYTE>(Addr(kT) + 16); // the table's byte 16, at its new place
    return 7;
}
void MoveTable(bool on)
{
    namespace cs = core::site;
    g_movedRange = cs::MovedRange{Addr(kT), Addr(kT) + 4096, Addr(g_movedTable) - Addr(kT)};
    cs::g_moved = on ? &g_movedRange : nullptr;
    cs::g_movedCount = on ? 1 : 0;
    cs::g_movedLow = on ? Addr(kT) : 0;
    cs::g_movedHigh = on ? Addr(kT) + 4096 : 0;
    cs::g_movedNewLow = on ? Addr(g_movedTable) : 0;
    cs::g_movedNewHigh = on ? Addr(g_movedTable) + 4096 : 0;
}

int __cdecl OursStateFault() // writes half, then faults
{
    for (DWORD i = 0; i < kRecords / 2; ++i) {
        kW[i * 4] = static_cast<BYTE>(kW[i * 4] + 50);
    }
    *static_cast<volatile int *>(nullptr) = 1;
    return 7;
}
__attribute__((noinline, optnone)) int __cdecl OrigOutside() // writes its memory and one byte more
{
    for (DWORD i = 0; i < kRecords; ++i) {
        kW[i * 4] = static_cast<BYTE>(kW[i * 4] + i + 1);
    }
    *kOut = static_cast<BYTE>(*kOut + 1);
    return 7;
}
int __cdecl OursOutsideToo()
{
    OursState();
    ++*kOut;
    return 7;
}
__attribute__((noinline, optnone)) int __cdecl OrigRandom() // draws a random number into record 0
{
    *kRng = *kRng * 1103515245u + 12345u;
    kW[0] = static_cast<BYTE>(*kRng >> 24);
    return 1;
}
int __cdecl OursRandom()
{
    *kRng = *kRng * 1103515245u + 12345u;
    kW[0] = static_cast<BYTE>(*kRng >> 24);
    return 1;
}
// Nested: A writes its byte and calls B; B writes its byte.
int g_bOurs = 0, g_bOriginal = 0;
__attribute__((noinline, optnone)) int __cdecl OrigB()
{
    ++*kB;
    ++g_bOriginal;
    return 2;
}
int __cdecl OursB()
{
    ++*kB;
    ++g_bOurs;
    return 2;
}
__attribute__((noinline, optnone)) int __cdecl OrigA()
{
    ++*kA;
    return OrigB();
}
int __cdecl OursA()
{
    ++*kA;
    return reinterpret_cast<int(__cdecl *)()>(&OrigB)(); // the game's B (hooked)
}

// A stateful function with arguments: record i of kW gets v added. The outer one (no arguments) calls it twice
// through the game's address (hooked), so its arguments are seen nested.
__attribute__((noinline, optnone)) int __cdecl OrigAdd(int i, int v)
{
    kW[i * 4] = static_cast<BYTE>(kW[i * 4] + v);
    return i + v;
}
int __cdecl OursAdd(int i, int v)
{
    kW[i * 4] = static_cast<BYTE>(kW[i * 4] + v);
    return i + v;
}
__attribute__((noinline, optnone)) int __cdecl OrigAddOuter()
{
    ++*kA;
    return OrigAdd(2, 5) + OrigAdd(7, 1);
}
int __cdecl OursAddOuter()
{
    ++*kA;
    const auto add = reinterpret_cast<int(__cdecl *)(int, int)>(&OrigAdd); // the game's (hooked)
    return add(2, 5) + add(7, 1);
}

// Re-entry: R writes its byte and calls itself once (through the game's address, hooked).
BYTE *const kR = g_data + 5200;
int g_rDepth = 0;
__attribute__((noinline, optnone)) int __cdecl OrigR()
{
    *kR = static_cast<BYTE>(*kR + 1);
    if (g_rDepth == 0) {
        g_rDepth = 1;
        OrigR();
        g_rDepth = 0;
    }
    return 3;
}
int __cdecl OursR()
{
    *kR = static_cast<BYTE>(*kR + 1);
    if (g_rDepth == 0) {
        g_rDepth = 1;
        reinterpret_cast<int(__cdecl *)()>(&OrigR)(); // the game's R (hooked)
        g_rDepth = 0;
    }
    return 3;
}
const ri::Region kRRegion[] = {{Addr(kR), 1}};

const ri::Region kWRegion[] = {{Addr(kW), 1, 4, kRecords}};
const ri::Region kWShort[] = {{Addr(kW), 1, 4, kRecords}}; // the same, used with OrigOutside: kOut not declared
const ri::Region kWRandom[] = {{Addr(kW), 1, 4, kRecords}, {Addr(kRng), 4}};
const ri::Region kBRegion[] = {{Addr(kB), 1}};
const ri::Region kARegion[] = {{Addr(kA), 1}, {Addr(kB), 1}};

// The list for the larger layout the next MakeGame gives (the larger layout's tests set it; none otherwise).
const ri::Replaced *const *g_larger = nullptr;
int g_largerCount = 0;
// The hooks a callee may have the next MakeGame gives (none otherwise).
const ri::KnownHook *g_hooks = nullptr;
int g_hookCount = 0;

ri::Game MakeGame(const ri::Replaced *const *list, int n)
{
    return ri::Game{"test", list, n, Addr(g_data), sizeof(g_data), &Ticks, &Note, L"", g_larger, g_largerCount, g_hooks,
                    g_hookCount};
}

ri::Replaced PureReg(const char *name, const void *fn, ri::Implementation impl,
                     ri::ReturnCompare mask = ri::ReturnCompare{0xffffffffu}, int branches = 0)
{
    BYTE b[8];
    Bytes(fn, b);
    return ri::Replaced(name, Addr(fn), b, ri::Cdecl(4), impl, mask, ri::Branches(branches));
}

template <typename F, std::size_t N>
ri::Replaced StateReg(const char *name, F *orig, F *ours, const ri::Region (&w)[N])
{
    BYTE b[8];
    Bytes(reinterpret_cast<const void *>(orig), b);
    return ri::Replaced(name, Addr(reinterpret_cast<const void *>(orig)), b, ri::Cdecl(0), ri::Stateful(ours, w),
                        ri::Branches(0));
}

template <typename F, std::size_t N>
ri::Replaced StateRegArgs(const char *name, F *orig, F *ours, int args, const ri::Region (&w)[N])
{
    BYTE b[8];
    Bytes(reinterpret_cast<const void *>(orig), b);
    return ri::Replaced(name, Addr(reinterpret_cast<const void *>(orig)), b, ri::Cdecl(args), ri::Stateful(ours, w),
                        ri::Branches(0));
}

ri::Counts CountsOf(const char *name)
{
    ri::Counts c{};
    if (!ri::CountsFor(name, &c)) {
        std::printf("    (no counts for %s)\n", name);
    }
    return c;
}

bool Starts(const std::string &s, const char *prefix)
{
    return s.rfind(prefix, 0) == 0;
}

void Reset()
{
    ri::ResetForTest();
    g_notes.clear();
    std::memset(g_data, 0, sizeof(g_data));
    for (int i = 0; i < 64; ++i) {
        g_data[1000 + i] = static_cast<BYTE>(i * 3);
    }
    *kRng = 12345;
    g_calledOurs = g_calledOriginal = g_bOurs = g_bOriginal = 0;
}

int CallState(const void *fn)
{
    return static_cast<int>(CallAsGame(fn, {}).eax);
}

// What the memory is after one call of the original alone (nothing installed).
std::vector<BYTE> OriginalAlone(const void *fn)
{
    Reset();
    CallState(fn);
    return std::vector<BYTE>(g_data, g_data + sizeof(g_data));
}

bool SameAs(const std::vector<BYTE> &v)
{
    return std::memcmp(v.data(), g_data, sizeof(g_data)) == 0;
}

// --- scenarios

void Environment()
{
    std::printf("environment\n");
    ri::Replaced r = PureReg("direction", reinterpret_cast<const void *>(&FakeDirection), ri::Pure(&OursDirection));
    const ri::Replaced *list[] = {&r};
    Reset();
    Check(!ri::AttachForTest(MakeGame(list, 1), nullptr, nullptr, nullptr), "no variable: Attach installs nothing");
    Check(!core_hook_is_installed(reinterpret_cast<const void *>(&FakeDirection)), "no variable: no hook");
    Check(CallAsGame(reinterpret_cast<const void *>(&FakeDirection), {5, 1, 2, 3}).eax == Expected(5, 1, 2, 3),
          "no variable: the original runs as before");
    Check(ri::Verdict().empty() && ri::ReportText(false).find("\"entries\":[]") != std::string::npos,
          "no variable: no verdict, no entry");
    const char *bad[] = {"compare:nothere", "compare:direction;ours:direction", "replace:direction",
                         "compare:all,direction", "compare:direction;audit:0", "compare:direction;audit:x",
                         "audit:5", "compare:direction;", "compare:direction,direction", "compare:direction audit:1"};
    for (const char *b : bad) {
        Reset();
        const bool on = ri::AttachForTest(MakeGame(list, 1), b, nullptr, nullptr);
        char what[160];
        std::snprintf(what, sizeof(what), "refused, nothing installed, report INVALID: \"%s\"", b);
        Check(!on && !core_hook_is_installed(reinterpret_cast<const void *>(&FakeDirection)) &&
                  !ri::InvalidWhy().empty() && ri::ReportText(false).find("\"state\":\"INVALID\"") != std::string::npos,
              what);
    }
    // First bytes that are not the function's.
    BYTE wrong[8];
    Bytes(reinterpret_cast<const void *>(&FakeDirection), wrong);
    wrong[7] ^= 0xff;
    ri::Replaced w("direction", Addr(reinterpret_cast<const void *>(&FakeDirection)), wrong, ri::Cdecl(4),
                   ri::Pure(&OursDirection), ri::Branches(0));
    const ri::Replaced *wl[] = {&r, &w};
    const ri::Replaced *wl1[] = {&w};
    Reset();
    Check(!ri::AttachForTest(MakeGame(wl1, 1), "compare:all", nullptr, nullptr) &&
              ri::InvalidWhy().find("first bytes") != std::string::npos,
          "registration whose first bytes do not match: refused");
    Reset();
    Check(!ri::AttachForTest(MakeGame(wl, 2), "compare:direction", nullptr, nullptr),
          "two registrations of the same name or address: refused");
    // An address hooked already (as the game layer's own hooks).
    Reset();
    void *tramp = nullptr;
    core_hook_install("test other", reinterpret_cast<void *>(&FakeQuiet), reinterpret_cast<void *>(&FakeQuiet), &tramp);
    BYTE qb[8];
    Bytes(reinterpret_cast<const void *>(&FakeQuiet), qb);
    ri::Replaced q("quiet", Addr(reinterpret_cast<const void *>(&FakeQuiet)), qb, ri::Cdecl(0),
                   ri::Pure(&FakeQuiet), ri::Branches(0));
    const ri::Replaced *ql[] = {&q};
    Check(!ri::AttachForTest(MakeGame(ql, 1), "compare:quiet", nullptr, nullptr),
          "registration at an address hooked already: refused (its first bytes are the hook's)");
    core_hook_remove(reinterpret_cast<void *>(&FakeQuiet));
}

void PureCompare()
{
    std::printf("pure\n");
    const void *fn = reinterpret_cast<const void *>(&FakeDirection);
    {
        ri::Replaced r = PureReg("direction", fn, ri::Pure(&OursDirection), ri::ReturnCompare{0xffffffffu}, 2);
        const ri::Replaced *list[] = {&r};
        Reset();
        Check(ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr), "compare: installed");
        bool ok = true;
        for (int a = 0; a < 6; ++a) {
            const CoreReimplRegs g = CallAsGame(fn, {static_cast<std::uint32_t>(a * 1000 + 7), 3,
                                                     static_cast<std::uint32_t>(a), 9});
            ok = ok && g.eax == Expected(a * 1000 + 7, 3, a, 9) && g.ecx == static_cast<std::uint32_t>(a) &&
                 g.edx == 12u;
        }
        const ri::Counts c = CountsOf("direction");
        Check(ok, "the caller gets the original's eax, ecx and edx (ours leaves others)");
        Check(c.calls[0] == 6 && c.compared == 6 && c.differences == 0, "the same result: 6 compared, 0 differences");
        Check(Starts(ri::Verdict(), "SHADOW: SAME (6 compared calls"), "verdict SAME");
        Check(c.argSeen && c.argMin[0] == 7 && c.argMax[0] == 5007 && c.argMin[2] == 0 && c.argMax[2] == 5,
              "the arguments' smallest and largest values recorded");
        Check(c.branches.size() == 2 && c.branches[0] + c.branches[1] == 6 && c.branches[0] == 6,
              "branch marks counted (b + d even every time: mark 1 never reached)");
        Check(ri::ReportText(false).find("\"branches\":[6,0]") != std::string::npos,
              "the report lists every mark, the one never reached as 0");
    }
    {
        ri::Replaced r = PureReg("direction", fn, ri::Pure(&OursDirectionWrongAt));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr);
        CallAsGame(fn, {1, 1, 2, 0});
        const CoreReimplRegs g = CallAsGame(fn, {3, 1, 2, 0});
        const ri::Counts c = CountsOf("direction");
        const std::string rep = ri::ReportText(false);
        Check(g.eax == Expected(3, 1, 2, 0), "a wrong value: the caller still gets the original's");
        Check(c.compared == 2 && c.differences == 1, "a wrong value: one difference in two calls");
        Check(rep.find("\"call\":1,") != std::string::npos && rep.find("\"args\":[3,1,2,0]") != std::string::npos &&
                  rep.find("\"tick\":4242") != std::string::npos,
              "the difference: which call, the arguments, the game tick");
        char both[80];
        std::snprintf(both, sizeof(both), "\"ours\":[%lu,", static_cast<unsigned long>(Expected(3, 1, 2, 0) ^ 1u));
        Check(rep.find(both) != std::string::npos, "the difference: ours's eax as it was");
        Check(Starts(ri::Verdict(), "SHADOW: DIFFERENT (1 differences"), "verdict DIFFERENT");
        Check(g_notes.size() == 1 && g_notes[0].find("direction") != std::string::npos,
              "the player told once, with the function's name");
        CallAsGame(fn, {3, 1, 2, 0});
        Check(g_notes.size() == 1, "not told again for a second difference");
    }
    {
        ri::Replaced full = PureReg("direction", fn, ri::Pure(&OursDirectionLowOnly));
        const ri::Replaced *list[] = {&full};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr);
        CallAsGame(fn, {0x1234500, 1, 2, 3});
        Check(CountsOf("direction").differences == 1, "only eax's bits above al differ, full mask: a difference");
        ri::Replaced low = PureReg("direction", fn, ri::Pure(&OursDirectionLowOnly), ri::ReturnMask(0xff));
        const ri::Replaced *list2[] = {&low};
        Reset();
        ri::AttachForTest(MakeGame(list2, 1), "compare:direction", nullptr, nullptr);
        CallAsGame(fn, {0x1234500, 1, 2, 3});
        Check(CountsOf("direction").differences == 0 &&
                  ri::ReportText(false).find("\"mask\":255") != std::string::npos,
              "the same with ReturnMask(0xff): no difference, the report shows the mask");
    }
    {
        ri::Replaced r = PureReg("direction", fn, ri::Pure(&OursDirectionOtherRegs));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr);
        const CoreReimplRegs g = CallAsGame(fn, {0x600, 2, 5, 3});
        CallAsGame(fn, {0x600, 2, 5, 3});
        const ri::Counts c = CountsOf("direction");
        Check(g.ecx == 5 && g.edx == 5 && c.ecxDifferences == 2 && c.edxDifferences == 2 && c.differences == 0 &&
                  Starts(ri::Verdict(), "SHADOW: SAME"),
              "ours returns other ecx and edx: the caller gets the original's; counted apart, not in the verdict");
    }
    {
        ri::Replaced r = PureReg("direction", fn, ri::Pure(&OursDirectionScribbles));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr);
        const CoreReimplRegs g = CallAsGame(fn, {0x500, 4, 6, 8});
        Check(g.eax == Expected(0x500, 4, 6, 8) && g.ecx == 6 && CountsOf("direction").differences == 0,
              "ours writes its argument slots: the original still gets the arguments");
    }
    {
        BYTE b[8];
        Bytes(reinterpret_cast<const void *>(&FakeStd), b);
        ri::Replaced r("stdfn", Addr(reinterpret_cast<const void *>(&FakeStd)), b, ri::Cdecl(4),
                       ri::Pure(&OursStdAsCdecl), ri::Branches(0));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:stdfn", nullptr, nullptr);
        CallAsGame(reinterpret_cast<const void *>(&FakeStd), {1, 2, 3, 4});
        Check(CountsOf("stdfn").conventionErrors > 0 && Starts(ri::Verdict(), "SHADOW: INVALID"),
              "a __stdcall function registered as __cdecl: the stack does not fit, INVALID");
    }
    {
        ri::Replaced r = PureReg("direction", fn, ri::Pure(&OursDirection));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr);
        const std::string v = ri::Verdict();
        Check(Starts(v, "SHADOW: INVALID (nothing compared)"), "never called: INVALID (nothing compared)");
        if (!Starts(v, "SHADOW: INVALID (nothing compared)")) {
            std::printf("    verdict: %s; %s\n", v.c_str(), ri::InvalidWhy().c_str());
        }
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "ours:direction", nullptr, nullptr);
        const CoreReimplRegs g = CallAsGame(fn, {0x700, 1, 1, 1});
        Check(g.eax == Expected(0x700, 1, 1, 1) && CountsOf("direction").calls[0] == 1 &&
                  CountsOf("direction").compared == 0 && ri::Verdict().empty(),
              "ours mode: ours's result, counted, not compared, no SHADOW verdict");
    }
}

// A __thiscall registration through the game's entry: this reaches both sides in ecx, the callee's stack cleanup is
// checked, and a wrong field of this or a wrong cleanup is not judged the same.
void ThiscallCompare()
{
    std::printf("thiscall\n");
    const void *fn = reinterpret_cast<const void *>(&FakeThis);
    const std::uint32_t self = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(g_thisObject));
    BYTE b[8];
    Bytes(fn, b);
    {
        ri::Replaced r("thisfn", Addr(fn), b, ri::Thiscall(1), ri::Pure(&OursThis), ri::Branches(2));
        const ri::Replaced *list[] = {&r};
        Reset();
        Check(ri::AttachForTest(MakeGame(list, 1), "compare:thisfn", nullptr, nullptr), "thiscall: installed");
        bool ok = true;
        for (std::uint32_t a = 0; a < 4; ++a) {
            const CoreReimplRegs g = CallAsGame(fn, {a}, self);
            ok = ok && g.eax == 1000u + a && g.ecx == self && g.espAfter == g.espBefore + 4;
        }
        const ri::Counts c = CountsOf("thisfn");
        Check(ok, "thiscall: the caller gets [this] + the argument, ecx as it was, 4 bytes taken off the stack");
        Check(c.compared == 4 && c.differences == 0 && c.conventionErrors == 0 && Starts(ri::Verdict(), "SHADOW: SAME"),
              "thiscall: this reaches both sides, 4 compared, 0 differences, SAME");
        Check(c.branches.size() == 2 && c.branches[0] == 2 && c.branches[1] == 2, "thiscall: ours's marks counted");
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "ours:thisfn", nullptr, nullptr);
        const CoreReimplRegs g = CallAsGame(fn, {5}, self);
        Check(g.eax == 1005u && g.espAfter == g.espBefore + 4 && CountsOf("thisfn").calls[0] == 1,
              "thiscall, ours mode: ours's result, the stack as the convention says");
    }
    {
        ri::Replaced r("thisfn", Addr(fn), b, ri::Thiscall(1), ri::Pure(&OursThisWrongField), ri::Branches(0));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:thisfn", nullptr, nullptr);
        const CoreReimplRegs g = CallAsGame(fn, {3}, self);
        Check(g.eax == 1003u && CountsOf("thisfn").differences == 1 && Starts(ri::Verdict(), "SHADOW: DIFFERENT"),
              "thiscall, ours reads another field of this: the caller gets the original's, DIFFERENT");
    }
    {
        ri::Replaced r("thisfn", Addr(fn), b, ri::Thiscall(1), ri::Pure(&OursThisAsCdecl), ri::Branches(0));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:thisfn", nullptr, nullptr);
        CallAsGame(fn, {1}, self);
        Check(CountsOf("thisfn").conventionErrors > 0 && Starts(ri::Verdict(), "SHADOW: INVALID"),
              "thiscall, ours leaves its argument on the stack: INVALID");
    }
    {
        ri::Replaced r("thisfn", Addr(fn), b, ri::Cdecl(1), ri::Pure(&OursThisAsCdecl), ri::Branches(0));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:thisfn", nullptr, nullptr);
        CallAsGame(fn, {1}, self);
        Check(CountsOf("thisfn").conventionErrors > 0 && Starts(ri::Verdict(), "SHADOW: INVALID"),
              "a __thiscall function registered as __cdecl: the stack does not fit, INVALID");
    }
}

DWORD WINAPI OtherThread(void *)
{
    CallAsGame(reinterpret_cast<const void *>(&FakeDirection), {9, 1, 1, 1});
    return 0;
}

void Threads()
{
    std::printf("threads\n");
    ri::Replaced r = PureReg("direction", reinterpret_cast<const void *>(&FakeDirection), ri::Pure(&OursDirectionLowOnly));
    const ri::Replaced *list[] = {&r};
    Reset();
    ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr);
    HANDLE t = CreateThread(nullptr, 0, &OtherThread, nullptr, 0, nullptr);
    WaitForSingleObject(t, 5000);
    CloseHandle(t);
    const ri::Counts c = CountsOf("direction");
    Check(c.otherThread == 1 && c.compared == 0 && c.differences == 0,
          "another thread: only the original runs, counted apart (ours, which differs, did not run)");
}

void StatefulCompare()
{
    std::printf("stateful\n");
    const void *orig = reinterpret_cast<const void *>(&OrigState);
    const std::vector<BYTE> alone = OriginalAlone(orig);
    {
        ri::Replaced r = StateReg("state", &OrigState, &OursState, kWRegion);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:state;audit:1", nullptr, nullptr);
        const int got = CallState(orig);
        const ri::Counts c = CountsOf("state");
        Check(got == 7 && c.compared == 1 && c.differences == 0 && c.audits == 1 && c.outsideOurs == 0 &&
                  c.outsideOriginal == 0,
              "the same: compared, audited, nothing outside");
        Check(g_calledOurs == 1 && g_calledOriginal == 1, "both sides ran once");
        Check(SameAs(alone), "the memory is what the original alone leaves (ours's writes put back)");
        Check(Starts(ri::Verdict(), "SHADOW: SAME (1 compared"), "verdict SAME");
    }
    struct Bad {
        int (__cdecl *ours)();
        const char *what;
        DWORD record;
        long bytes;
    } bads[] = {{&OursStateLess, "a byte less (record 6): a difference at record 6 offset 0", 6, 1},
                {&OursStateMore, "a byte more (record 3): a difference at record 3 offset 0", 3, 1}};
    for (const Bad &b : bads) {
        ri::Replaced r = StateReg("state", &OrigState, b.ours, kWRegion);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:state", nullptr, nullptr);
        CallState(orig);
        const std::string rep = ri::ReportText(false);
        char seg[120];
        std::snprintf(seg, sizeof(seg), "\"address\":%lu,\"region\":0,\"record\":%lu,\"offset\":0,\"bytes\":1",
                      static_cast<unsigned long>(Addr(kW + b.record * 4)), static_cast<unsigned long>(b.record));
        Check(CountsOf("state").differences == 1 && rep.find(seg) != std::string::npos &&
                  rep.find("\"bytes\":1,\"segments\"") != std::string::npos,
              b.what);
        Check(SameAs(alone), "  ... and the memory is the original's");
    }
    {
        ri::Replaced r = StateReg("state", &OrigState, &OursStateOutside, kWRegion);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:state;audit:1", nullptr, nullptr);
        CallState(orig);
        const ri::Counts c = CountsOf("state");
        char at[80];
        std::snprintf(at, sizeof(at), "{\"side\":\"ours\",\"call\":0,\"address\":%lu,\"bytes\":1}",
                      static_cast<unsigned long>(Addr(kOut)));
        Check(c.outsideOurs == 1 && c.outsideOriginal == 0 && ri::ReportText(false).find(at) != std::string::npos &&
                  Starts(ri::Verdict(), "SHADOW: INVALID (range"),
              "ours writes outside its memory, audited: INVALID (range) with the address");
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:state", nullptr, nullptr);
        CallState(orig);
        Check(CountsOf("state").outsideOurs == 0 && ri::ReportText(false).find("\"audits\":0") != std::string::npos &&
                  Starts(ri::Verdict(), "SHADOW: SAME"),
              "the same without the audit: not found, and the report says 0 audits");
    }
    {
        // A moved table (core/hook/relocate.h): ours writes into it outside its memory, at the new place.
        ri::Replaced r = StateReg("state", &OrigState, &OursStateMovedOutside, kWRegion);
        const ri::Replaced *list[] = {&r};
        MoveTable(true);
        std::memset(g_movedTable, 0, sizeof(g_movedTable));
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:state;audit:1", nullptr, nullptr);
        CallState(orig);
        const ri::Counts c = CountsOf("state");
        char at[80];
        std::snprintf(at, sizeof(at), "{\"side\":\"ours\",\"call\":0,\"address\":%lu,\"bytes\":1}",
                      static_cast<unsigned long>(Addr(kT) + 16));
        Check(c.outsideOurs == 1 && c.outsideOriginal == 0 && ri::ReportText(false).find(at) != std::string::npos &&
                  Starts(ri::Verdict(), "SHADOW: INVALID (range"),
              "a moved table: ours writes into it outside its memory: found at the new place, the old address named");
        Check(g_movedTable[16] == 1 && kT[16] == 0,
              "  ... ours's write stayed at the new place (not declared: not put back), the old place never written");
        MoveTable(false);
    }
    {
        const std::vector<BYTE> alone2 = OriginalAlone(reinterpret_cast<const void *>(&OrigOutside));
        ri::Replaced r = StateReg("state", &OrigOutside, &OursOutsideToo, kWShort);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:state;audit:1", nullptr, nullptr);
        CallState(reinterpret_cast<const void *>(&OrigOutside));
        const ri::Counts c = CountsOf("state");
        char at[80];
        std::snprintf(at, sizeof(at), "{\"side\":\"orig\",\"call\":0,\"address\":%lu,\"bytes\":1}",
                      static_cast<unsigned long>(Addr(kOut)));
        Check(c.outsideOriginal == 1 && ri::ReportText(false).find(at) != std::string::npos &&
                  Starts(ri::Verdict(), "SHADOW: INVALID (range"),
              "the original writes outside the declared memory (declared too little), audited: INVALID (range)");
        Check(!SameAs(alone2), "  ... (and the state is not the original alone's: ours's outside write stayed)");
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:state", nullptr, nullptr);
        CallState(reinterpret_cast<const void *>(&OrigOutside));
        Check(CountsOf("state").outsideOriginal == 0 && CountsOf("state").audits == 0,
              "the same without the audit: not found (0 audits)");
    }
    {
        const void *rnd = reinterpret_cast<const void *>(&OrigRandom);
        const std::vector<BYTE> alone3 = OriginalAlone(rnd);
        ri::Replaced r = StateReg("random", &OrigRandom, &OursRandom, kWRegion);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:random;audit:1", nullptr, nullptr);
        CallState(rnd);
        const ri::Counts c = CountsOf("random");
        Check(c.outsideOurs == 4 || c.outsideOurs > 0, "a random state not declared: the audit finds ours's draw");
        Check(c.outsideOriginal > 0 && !SameAs(alone3),
              "  ... and the original's, which drew from a state moved once already (not the original alone's)");
        ri::Replaced r2 = StateReg("random", &OrigRandom, &OursRandom, kWRandom);
        const ri::Replaced *list2[] = {&r2};
        Reset();
        ri::AttachForTest(MakeGame(list2, 1), "compare:random;audit:1", nullptr, nullptr);
        CallState(rnd);
        const ri::Counts c2 = CountsOf("random");
        Check(c2.outsideOurs == 0 && c2.outsideOriginal == 0 && c2.differences == 0 && SameAs(alone3),
              "the random state declared: nothing outside, the same, the state the original alone's");
    }
}

void Faults()
{
    std::printf("faults\n");
    const void *orig = reinterpret_cast<const void *>(&OrigState);
    const std::vector<BYTE> alone = OriginalAlone(orig);
    for (const char *mode : {"compare:state", "ours:state"}) {
        ri::Replaced r = StateReg("state", &OrigState, &OursStateFault, kWRegion);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), mode, nullptr, nullptr);
        const int got = CallState(orig);
        char what[120];
        std::snprintf(what, sizeof(what), "%s: ours faults half way: memory put back, the original ran, the state "
                      "the original alone's", mode);
        Check(got == 7 && SameAs(alone) && g_calledOriginal == 1, what);
        const ri::Counts c = CountsOf("state");
        Check(c.exceptions == 1 && !ri::InvalidWhy().empty() && g_notes.size() == 1,
              "  ... counted, the run invalid, the player told once");
        const std::vector<BYTE> before(g_data, g_data + sizeof(g_data));
        g_calledOriginal = 0;
        CallState(orig);
        Check(g_calledOriginal == 1 && CountsOf("state").exceptions == 1 && g_notes.size() == 1,
              "  ... the next call runs the original only");
        if (std::strcmp(mode, "compare:state") == 0) {
            Check(Starts(ri::Verdict(), "SHADOW: INVALID (an exception"), "  ... verdict INVALID");
        }
        (void)before;
    }
}

void Nesting()
{
    std::printf("nesting\n");
    const void *a = reinterpret_cast<const void *>(&OrigA);
    const std::vector<BYTE> alone = OriginalAlone(a);
    ri::Replaced ra = StateReg("outer", &OrigA, &OursA, kARegion);
    ri::Replaced rb = StateReg("inner", &OrigB, &OursB, kBRegion);
    const ri::Replaced *list[] = {&ra, &rb};
    Reset();
    ri::AttachForTest(MakeGame(list, 2), "compare:all", nullptr, nullptr);
    CallState(a);
    const ri::Counts ca = CountsOf("outer"), cb = CountsOf("inner");
    Check(ca.compared == 1 && ca.differences == 0, "the outer one compared once, the same");
    Check(cb.nested == 2 && cb.compared == 0, "the inner one twice inside it, not compared on its own (counted)");
    Check(g_bOurs == 1 && g_bOriginal == 1, "the inner one followed the outer side: ours inside ours, the original "
          "inside the original");
    Check(SameAs(alone), "the state is the original alone's");

    // Re-entry: the same function inside its own comparison follows the outer side too, and leaves the outer
    // call's backup alone (the outer call puts its memory back).
    const void *r = reinterpret_cast<const void *>(&OrigR);
    const std::vector<BYTE> aloneR = OriginalAlone(r);
    ri::Replaced rr = StateReg("reentrant", &OrigR, &OursR, kRRegion);
    const ri::Replaced *listR[] = {&rr};
    for (const char *mode : {"compare:reentrant", "ours:reentrant"}) {
        Reset();
        ri::AttachForTest(MakeGame(listR, 1), mode, nullptr, nullptr);
        CallState(r);
        const ri::Counts c = CountsOf("reentrant");
        char what[120];
        std::snprintf(what, sizeof(what), "%s: re-entered once: nested 1 (2 in compare: once in each side), the "
                      "state the original alone's", mode);
        const bool compare = std::strcmp(mode, "compare:reentrant") == 0;
        Check(c.nested == (compare ? 2 : 1) && c.differences == 0 && c.compared == (compare ? 1 : 0) &&
                  SameAs(aloneR), what);
    }
}

// The arguments' smallest and largest values of a stateful function: recorded as for a pure one (compare, ours,
// nested in either side); none for a function without arguments. The verdicts and counts are those of before.
void StatefulArgRanges()
{
    std::printf("stateful argument ranges\n");
    const void *add = reinterpret_cast<const void *>(&OrigAdd);
    ri::Replaced r = StateRegArgs("add_state", &OrigAdd, &OursAdd, 2, kWRegion);
    const ri::Replaced *list[] = {&r};
    const std::uint32_t calls[][2] = {{3, 4}, {8, 2}, {0, 9}};
    for (const char *mode : {"compare:add_state", "ours:add_state"}) {
        Reset();
        ri::AttachForTest(MakeGame(list, 1), mode, nullptr, nullptr);
        bool ok = true;
        for (const auto &a : calls) {
            ok = ok && CallAsGame(add, {a[0], a[1]}).eax == a[0] + a[1];
        }
        const ri::Counts c = CountsOf("add_state");
        const bool compare = std::strcmp(mode, "compare:add_state") == 0;
        char what[160];
        std::snprintf(what, sizeof(what), "%s: three calls, the arguments' range 0..8 and 2..9 recorded (and in the "
                      "report), %s", mode, compare ? "3 compared, 0 differences, SAME" : "none compared");
        Check(ok && c.calls[0] == 3 && c.compared == (compare ? 3 : 0) && c.differences == 0 && c.argSeen &&
                  c.argMin[0] == 0 && c.argMax[0] == 8 && c.argMin[1] == 2 && c.argMax[1] == 9 &&
                  ri::ReportText(false).find("\"arg_min\":[0,2],\"arg_max\":[8,9]") != std::string::npos &&
                  (!compare || Starts(ri::Verdict(), "SHADOW: SAME (3 compared")),
              what);
    }
    {
        ri::Replaced s = StateReg("state", &OrigState, &OursState, kWRegion);
        const ri::Replaced *list0[] = {&s};
        Reset();
        ri::AttachForTest(MakeGame(list0, 1), "compare:state", nullptr, nullptr);
        CallState(reinterpret_cast<const void *>(&OrigState));
        const ri::Counts c = CountsOf("state");
        Check(c.compared == 1 && !c.argSeen &&
                  ri::ReportText(false).find("\"arg_min\":null,\"arg_max\":null") != std::string::npos,
              "a stateful function without arguments: no range, null in the report (as before)");
    }
    const void *outer = reinterpret_cast<const void *>(&OrigAddOuter);
    const std::vector<BYTE> alone = OriginalAlone(outer);
    const ri::Region kOuter[] = {{Addr(kA), 1}, {Addr(kW), 1, 4, kRecords}}; // its own byte and the inner one's
    ri::Replaced o = StateReg("add_outer", &OrigAddOuter, &OursAddOuter, kOuter);
    ri::Replaced in = StateRegArgs("add_state", &OrigAdd, &OursAdd, 2, kWRegion);
    const ri::Replaced *listN[] = {&o, &in};
    for (const char *mode : {"compare:all", "ours:all"}) {
        Reset();
        ri::AttachForTest(MakeGame(listN, 2), mode, nullptr, nullptr);
        CallState(outer);
        const ri::Counts co = CountsOf("add_outer"), ci = CountsOf("add_state");
        const bool compare = std::strcmp(mode, "compare:all") == 0;
        char what[160];
        std::snprintf(what, sizeof(what), "%s: the inner one nested %d times (%s), its range 2..7 and 1..5 recorded; "
                      "the outer one %s", mode, compare ? 4 : 2, compare ? "twice in each side" : "inside ours",
                      compare ? "compared once, the same, the state the original alone's" : "not compared");
        Check(ci.nested == (compare ? 4 : 2) && ci.compared == 0 && ci.argSeen && ci.argMin[0] == 2 &&
                  ci.argMax[0] == 7 && ci.argMin[1] == 1 && ci.argMax[1] == 5 && co.compared == (compare ? 1 : 0) &&
                  co.differences == 0 && !co.argSeen && (!compare || SameAs(alone)),
              what);
    }
}

bool WriteText(const wchar_t *path, const std::string &text)
{
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD put = 0;
    WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &put, nullptr);
    CloseHandle(h);
    return put == text.size();
}

std::string ReadText(const wchar_t *path)
{
    std::string s;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return s;
    }
    char buf[4096];
    DWORD got = 0;
    while (ReadFile(h, buf, sizeof(buf), &got, nullptr) && got > 0) {
        s.append(buf, got);
    }
    CloseHandle(h);
    return s;
}

std::string CountLine(const void *fn, const char *name, bool wrongBytes = false)
{
    BYTE b[8];
    Bytes(fn, b);
    if (wrongBytes) {
        b[0] ^= 0xff;
    }
    char line[96];
    std::snprintf(line, sizeof(line), "0x%lx %02x%02x%02x%02x%02x%02x%02x%02x %s\n",
                  static_cast<unsigned long>(Addr(fn)), b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], name);
    return line;
}

void CountOnlyTests()
{
    std::printf("count-only\n");
    const wchar_t *list = L"test_reimpl_count.txt";
    const void *quiet = reinterpret_cast<const void *>(&FakeQuiet);
    const void *dir = reinterpret_cast<const void *>(&FakeDirection);
    const CoreReimplRegs before = CallAsGame(quiet, {}, 0xabc, 0xdef, 0x123);
    WriteText(list, "# a comment\n" + CountLine(quiet, "quiet") + CountLine(dir, "direction"));
    Reset();
    Check(ri::AttachForTest(MakeGame(nullptr, 0), nullptr, list, nullptr), "a list of two addresses: installed");
    for (int i = 0; i < 5; ++i) {
        CallAsGame(quiet, {});
    }
    ri::SetInTick(true);
    for (int i = 0; i < 3; ++i) {
        CallAsGame(quiet, {});
    }
    CallAsGame(dir, {1, 2, 3, 4});
    ri::SetInTick(false);
    const CoreReimplRegs after = CallAsGame(quiet, {}, 0xabc, 0xdef, 0x123);
    long o = 0, in = 0, oe = 0, ie = 0;
    ri::CountOnly(Addr(quiet), &o, &in, &oe, &ie);
    Check(o == 6 && in == 3, "5 + 1 calls outside the tick, 3 inside: counted so");
    Check(after.eax == before.eax && after.ecx == before.ecx && after.edx == before.edx &&
              after.flags == before.flags && after.espAfter - after.espBefore == before.espAfter - before.espBefore,
          "every register, the flags and the stack as without the count");
    ri::CountOnly(Addr(dir), &o, &in, &oe, &ie);
    Check(o == 0 && in == 1 && CallAsGame(dir, {5, 1, 2, 3}).eax == Expected(5, 1, 2, 3),
          "the second address counted on its own; the original's result");
    ri::TraceDoneForTest();
    CallAsGame(quiet, {});
    ri::CountOnly(Addr(quiet), &o, &in, &oe, &ie);
    Check(o == 7 && oe == 6 && ie == 3, "the counts at the trace's end kept apart from the later calls");
    Check(ri::ReportText(false).find("\"calls\":[7,3],\"calls_at_trace_end\":[6,3]") != std::string::npos,
          "both in the report");
    Check(ri::Verdict().empty(), "count-only: no SHADOW verdict");
    // Refusals.
    void *tramp = nullptr;
    Reset();
    const std::string original = CountLine(quiet, "quiet"); // its bytes before the other hook
    core_hook_install("test other", const_cast<void *>(quiet), const_cast<void *>(quiet), &tramp);
    WriteText(list, CountLine(dir, "direction") + original);
    // The hook's bytes are not the function's any more: build the line from the hooked bytes to show the second rule.
    BYTE hooked[8];
    std::memcpy(hooked, quiet, 8); // as they are now
    char line[96];
    std::snprintf(line, sizeof(line), "0x%lx %02x%02x%02x%02x%02x%02x%02x%02x quiet\n",
                  static_cast<unsigned long>(Addr(quiet)), hooked[0], hooked[1], hooked[2], hooked[3], hooked[4],
                  hooked[5], hooked[6], hooked[7]);
    Check(!ri::AttachForTest(MakeGame(nullptr, 0), nullptr, list, nullptr) &&
              !core_hook_is_installed(dir),
          "an address hooked already (its original bytes): the whole list refused, the other address not hooked");
    Reset();
    WriteText(list, CountLine(dir, "direction") + line);
    Check(!ri::AttachForTest(MakeGame(nullptr, 0), nullptr, list, nullptr) &&
              ri::InvalidWhy().find("hooked already") != std::string::npos && !core_hook_is_installed(dir),
          "the same address listed with the hook's bytes: refused as hooked already");
    core_hook_remove(const_cast<void *>(quiet));
    Reset();
    WriteText(list, CountLine(dir, "direction", true));
    Check(!ri::AttachForTest(MakeGame(nullptr, 0), nullptr, list, nullptr) &&
              ri::ReportText(false).find("\"state\":\"INVALID\"") != std::string::npos,
          "bytes that do not match: refused, report INVALID");
    Reset();
    WriteText(list, "0x401000 zz\n");
    Check(!ri::AttachForTest(MakeGame(nullptr, 0), nullptr, list, nullptr), "a line that cannot be read: refused");
    DeleteFileW(list);
}

void ScanTests()
{
    std::printf("scan\n");
    const void *fn = reinterpret_cast<const void *>(&FakeDirection);
    auto run = [](std::vector<std::string> w, std::string *why) {
        if (!ri::StartScan(w, why)) {
            return std::string("not started");
        }
        for (int i = 0; i < 10000 && std::strcmp(ri::ScanState(), "running") == 0; ++i) {
            ri::ScanStep(50);
        }
        return std::string(ri::ScanState());
    };
    std::string why;
    {
        ri::Replaced r = PureReg("direction", fn, ri::Pure(&OursDirection), ri::ReturnCompare{0xffffffffu}, 2);
        const ri::Replaced *list[] = {&r};
        Reset();
        Check(run({"direction", "0..7", "0..7", "0..7", "0..7"}, &why) == "not started",
              "a function not switched on cannot be scanned");
        ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr);
        Check(run({"direction", "0..15", "-1,0..15,228", "0..15", "0..3"}, &why) == "done" &&
                  ri::ReportText(false).find("\"combinations\":18432,\"done\":18432,\"differences\":0") !=
                      std::string::npos,
              "equal: 18432 combinations, 0 differences");
        Check(CountsOf("direction").calls[0] == 0 && CountsOf("direction").branches.size() == 2 &&
                  CountsOf("direction").branches[0] == 0 && CountsOf("direction").branches[1] == 0,
              "the scan's calls are not counted as the game's (calls, branch marks)");
        Check(run({"direction", "0..3", "0..3"}, &why) == "not started", "one spec per argument");
    }
    {
        ri::Replaced r = PureReg("direction", fn, ri::Pure(&OursDirectionWrongAt));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr);
        Check(run({"direction", "0..7", "0..7", "0..7", "0..7"}, &why) == "done" &&
                  ri::ReportText(false).find("\"differences\":1,") != std::string::npos &&
                  ri::ReportText(false).find("\"args\":[3,1,2,0]") != std::string::npos,
              "one combination differs: reported with its arguments");
    }
    {
        BYTE b[8];
        Bytes(reinterpret_cast<const void *>(&FakeDivide), b);
        ri::Replaced r("divide", Addr(reinterpret_cast<const void *>(&FakeDivide)), b, ri::Cdecl(2),
                       ri::Pure(&OursDivide), ri::Branches(0));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:divide", nullptr, nullptr);
        Check(run({"divide", "1..9", "-2..2"}, &why) == "invalid" && !ri::InvalidWhy().empty() &&
                  ri::ReportText(false).find("\"state\":\"invalid\"") != std::string::npos,
              "the original faults during the scan: invalid (not 0 differences)");
    }
}

// --- __thiscall in the scan and in the report: fakes of their own (this in ecx, the callee removes its arguments)

// Objects of an array, 8 bytes apart: the first dword of each is read.
alignas(16) int g_scanObjects[16] = {5, -1, 9, -1, 13, -1, 2, -1, 40, -1, 7, -1, 0, -1, 11, -1};
// eax = [this] * 3 + the argument.
extern "C" __attribute__((naked, noinline)) int FakeScanField()
{
    asm volatile(".intel_syntax noprefix\n"
                 "mov eax, [ecx]\n"
                 "lea eax, [eax + eax * 2]\n"
                 "add eax, [esp+4]\n"
                 "ret 4\n"
                 ".att_syntax prefix\n");
}
int __thiscall OursScanField(void *self, int a)
{
    return *static_cast<const int *>(self) * 3 + a;
}
int __thiscall OursScanFieldNoThis(void *, int a) // does not read this: differs wherever [this] is not 0
{
    return a;
}
// Reads far from this (2 MB on): a function said not to read this, which does.
extern "C" __attribute__((naked, noinline)) int FakeScanFar()
{
    asm volatile(".intel_syntax noprefix\n"
                 "mov eax, [ecx + 0x200000]\n"
                 "add eax, [esp+4]\n"
                 "ret 4\n"
                 ".att_syntax prefix\n");
}
int __thiscall OursScanFar(void *, int a)
{
    return a;
}
// Does not read this: eax = the argument * 2.
extern "C" __attribute__((naked, noinline)) int FakeScanPlain()
{
    asm volatile(".intel_syntax noprefix\n"
                 "mov eax, [esp+4]\n"
                 "add eax, eax\n"
                 "ret 4\n"
                 ".att_syntax prefix\n");
}
int __thiscall OursScanPlain(void *, int a)
{
    return a * 2;
}
// No stack argument: eax = [this].
extern "C" __attribute__((naked, noinline)) int FakeScanZero()
{
    asm volatile(".intel_syntax noprefix\n"
                 "mov eax, [ecx]\n"
                 "nop\n" // (the hook's jump needs 5 bytes of this function)
                 "nop\n"
                 "nop\n"
                 "nop\n"
                 "ret\n"
                 ".att_syntax prefix\n");
}
int __thiscall OursScanZero(void *self)
{
    return *static_cast<const int *>(self);
}

ri::Replaced ThisReg(const char *name, const void *fn, ri::Implementation impl, int args)
{
    BYTE b[8];
    Bytes(fn, b);
    return ri::Replaced(name, Addr(fn), b, ri::Thiscall(args), impl, ri::Branches(0));
}

std::string ScanRun(std::vector<std::string> w)
{
    std::string why;
    if (!ri::StartScan(w, &why)) {
        return "not started";
    }
    for (int i = 0; i < 10000 && std::strcmp(ri::ScanState(), "running") == 0; ++i) {
        ri::ScanStep(50);
    }
    return std::string(ri::ScanState());
}

bool Has(const std::string &s, const std::string &part)
{
    return s.find(part) != std::string::npos;
}

void ScanThisTests()
{
    std::printf("scan and report, __thiscall\n");
    for (const void *fn : {reinterpret_cast<const void *>(&FakeScanField), reinterpret_cast<const void *>(&FakeScanFar),
                           reinterpret_cast<const void *>(&FakeScanPlain), reinterpret_cast<const void *>(&FakeScanZero)}) {
        Remember(fn);
    }
    const DWORD base = Addr(g_scanObjects);
    const std::string objects = std::to_string(base) + "+8*0..7"; // the 8 objects, written in decimal
    char hexObjects[48];
    std::snprintf(hexObjects, sizeof(hexObjects), "0x%lx+0x8*0..7", static_cast<unsigned long>(base));
    const void *field = reinterpret_cast<const void *>(&FakeScanField);
    {
        ri::Replaced r = ThisReg("sfield", field, ri::Pure(&OursScanField), 1);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:sfield", nullptr, nullptr);
        Check(ScanRun({"sfield", objects, "-3..3"}) == "done" &&
                  Has(ri::ReportText(false), "\"combinations\":56,\"done\":56,\"differences\":0"),
              "this from the objects: 8 objects x 7 values, 0 differences");
        Check(ScanRun({"sfield", hexObjects, "0"}) == "done" &&
                  Has(ri::ReportText(false), "\"combinations\":8,\"done\":8,\"differences\":0"),
              "the objects written in hex: the same 8");
        Check(ScanRun({"sfield", std::to_string(base + 32), "0,1"}) == "done" &&
                  Has(ri::ReportText(false), "\"combinations\":2,\"done\":2,\"differences\":0"),
              "one fixed address for this");
        Check(ScanRun({"sfield", "-3..3"}) == "not started", "no spec for this: refused");
        Check(ScanRun({"sfield", objects, "0", "0"}) == "not started", "one spec too many: refused");
        bool refusedAll = true;
        for (const std::string &bad :
             {std::string("0..7"), std::string("0"), std::string("x+8*0..7"), std::string("0x1000+0*0..3"),
              std::string("0x1000+8*3..1"), std::string("0x1000*8+0..3"), std::string("0x1000+8*0"),
              std::string("-8+8*0..3"), std::string("0xfffffff0+0x10*0..1"), std::string("0+8*0..3")}) {
            const bool refused = ScanRun({"sfield", bad, "0"}) == "not started";
            if (!refused) {
                std::printf("    accepted: %s\n", bad.c_str());
            }
            refusedAll = refusedAll && refused;
        }
        Check(refusedAll, "this specs that are not objects or an address (a plain range, 0, stride 0, overflow): refused");
    }
    {
        ri::Replaced r = ThisReg("sfield", field, ri::Pure(&OursScanFieldNoThis), 1);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:sfield", nullptr, nullptr);
        const std::string first = "{\"this\":" + std::to_string(base) + ",\"args\":[0],\"ours\":0,\"orig\":15}";
        Check(ScanRun({"sfield", objects, "0"}) == "done" && Has(ri::ReportText(false), "\"differences\":7,") &&
                  Has(ri::ReportText(false), first),
              "ours ignores this: the 7 objects whose field is not 0 differ, this in each difference");
    }
    {
        ri::Replaced r = ThisReg("sfar", reinterpret_cast<const void *>(&FakeScanFar), ri::Pure(&OursScanFar), 1);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:sfar", nullptr, nullptr);
        Check(ScanRun({"sfar", "none", "0..3"}) == "invalid" && !ri::InvalidWhy().empty(),
              "none, while the original reads this + 2 MB: invalid (not 0 differences)");
    }
    {
        ri::Replaced r =
            ThisReg("splain", reinterpret_cast<const void *>(&FakeScanPlain), ri::Pure(&OursScanPlain), 1);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:splain", nullptr, nullptr);
        Check(ScanRun({"splain", "none", "-50..50"}) == "done" &&
                  Has(ri::ReportText(false), "\"spec\":\"none -50..50\"") &&
                  Has(ri::ReportText(false), "\"combinations\":101,\"done\":101,\"differences\":0") &&
                  ri::InvalidWhy().empty(),
              "none, a function that does not read this: done, 0 differences");
    }
    // The report: the range of this for __thiscall registrations (also without stack arguments), no field for others.
    {
        ri::Replaced r = ThisReg("sfield", field, ri::Pure(&OursScanField), 1);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:sfield", nullptr, nullptr);
        Check(Has(ri::ReportText(false), "\"this_range\":null"), "__thiscall, not called yet: this_range null");
        bool ok = true;
        for (int k : {3, 1, 6}) {
            ok = ok && CallAsGame(field, {2}, base + 8u * k).eax ==
                           static_cast<std::uint32_t>(g_scanObjects[2 * k] * 3 + 2);
        }
        const ri::Counts c = CountsOf("sfield");
        Check(ok && c.thisSeen && c.thisMin == base + 8 && c.thisMax == base + 48 &&
                  Has(ri::ReportText(false), "\"this_range\":[" + std::to_string(base + 8) + "," +
                                                 std::to_string(base + 48) + "]"),
              "__thiscall: this_range is the smallest and largest this the game gave (decimal)");
    }
    {
        const void *plain = reinterpret_cast<const void *>(&FakeScanPlain);
        ri::Replaced r = ThisReg("splain", plain, ri::Pure(&OursScanPlain), 1);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:splain", nullptr, nullptr);
        CallAsGame(plain, {1}, 0x90000000u);
        CallAsGame(plain, {1}, 0x10u);
        Check(Has(ri::ReportText(false), "\"this_range\":[16,2415919104]"),
              "this past 2 GB: compared and written as an address (unsigned)");
    }
    {
        const void *zero = reinterpret_cast<const void *>(&FakeScanZero);
        ri::Replaced r = ThisReg("szero", zero, ri::Pure(&OursScanZero), 0);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:szero", nullptr, nullptr);
        const CoreReimplRegs g = CallAsGame(zero, {}, base + 16);
        const CoreReimplRegs g2 = CallAsGame(zero, {}, base + 40);
        const std::string t = ri::ReportText(false);
        Check(g.eax == 13u && g2.eax == 7u && Has(t, "\"arg_min\":null,\"arg_max\":null") &&
                  Has(t, "\"this_range\":[" + std::to_string(base + 16) + "," + std::to_string(base + 40) + "]"),
              "__thiscall without stack arguments: no argument range, this_range kept");
        Check(ri::Verdict().rfind("SHADOW: SAME", 0) == 0, "__thiscall without stack arguments: compared, SAME");
    }
    {
        const ri::Replaced r = PureReg("direction", reinterpret_cast<const void *>(&FakeDirection), ri::Pure(&OursDirection));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr);
        CallAsGame(reinterpret_cast<const void *>(&FakeDirection), {5, 1, 2, 3});
        Check(!Has(ri::ReportText(false), "this_range"), "not __thiscall: no this_range in the report");
    }
}

void Branches()
{
    std::printf("branches\n");
    ri::BranchProbe p(2);
    OursDirection(0, 1, 0, 1); // b + d even: mark 0
    Check(p.Count(0) == 1 && p.Unreached() == std::vector<int>{1}, "a probe lists the mark a test did not reach");
    ri::Branch(5);
    Check(p.OutOfRange() == 1, "a mark past the declared count is counted as such");
}

void Report()
{
    std::printf("report\n");
    const wchar_t *path = L"test_reimpl_report.json";
    DeleteFileW(path);
    ri::Replaced r = PureReg("direction", reinterpret_cast<const void *>(&FakeDirection), ri::Pure(&OursDirection));
    const ri::Replaced *list[] = {&r};
    Reset();
    ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, path);
    std::string t = ReadText(path);
    Check(t.find("\"final\":false") != std::string::npos && t.find("\"reimpl\":\"direction=compare\"") != std::string::npos &&
              t.find("\"reimpl_env\":\"compare:direction\"") != std::string::npos,
          "written at attach: not final, the switches and the variable as given");
    CallAsGame(reinterpret_cast<const void *>(&FakeDirection), {1, 2, 3, 4});
    ri::WriteReportForTest(true);
    t = ReadText(path);
    Check(t.find("\"final\":true") != std::string::npos &&
              t.find("\"verdict\":\"SHADOW: SAME (1 compared calls, 0 differences)\"") != std::string::npos,
          "the final report: marked final, the verdict");
    DeleteFileW(path);
}

// --- non-leaf functions: callees that run twice, replaced callees, the tripwire

// The original callee C: not commutative (the order of two calls changes the result). D: commutative.
std::uint32_t *const kC = reinterpret_cast<std::uint32_t *>(g_data + 6000);
BYTE *const kD = g_data + 6100;   // 4 bytes
BYTE *const kA2 = g_data + 6200;  // the outer function's byte
std::uint32_t *const kErrSeen = reinterpret_cast<std::uint32_t *>(g_data + 6300);
int g_cCalls = 0;
__attribute__((noinline, optnone)) int __cdecl OrigC(int k)
{
    *kC = *kC * 3 + static_cast<std::uint32_t>(k);
    ++g_cCalls;
    return 0;
}
__attribute__((noinline, optnone)) int __cdecl OrigD(int k)
{
    kD[k] = static_cast<BYTE>(kD[k] + 1);
    return 0;
}
__attribute__((noinline, optnone)) int __cdecl OrigRandC(int k) // draws a random number, writes C with it
{
    *kRng = *kRng * 1103515245u + 12345u;
    *kC = *kC + (*kRng >> 16) + static_cast<std::uint32_t>(k);
    return 0;
}
using CallC = int(__cdecl *)(int);
CallC GameC()
{
    return reinterpret_cast<CallC>(&OrigC); // the game's address (our implementation calls it as the game does)
}
__attribute__((noinline, optnone)) int __cdecl OrigOuter()
{
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    OrigC(1);
    OrigC(2);
    return 5;
}
int __cdecl OursOuter()
{
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    GameC()(1);
    GameC()(2);
    return 5;
}
int __cdecl OursOuterLess()
{
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    GameC()(1);
    return 5;
}
int __cdecl OursOuterMore()
{
    OursOuter();
    GameC()(2);
    return 5;
}
int __cdecl OursOuterArg()
{
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    GameC()(1);
    GameC()(3);
    return 5;
}
int __cdecl OursOuterSwap()
{
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    GameC()(2);
    GameC()(1);
    return 5;
}
// A hook in front of OrigD that does more than hand the call on, from the game's memory alone.
CallC o_HookD = nullptr;
int g_hookDRuns = 0;
int __cdecl HookD(int k)
{
    ++g_hookDRuns;
    if (kD[k] == 0) {
        kD[k] = 10;
    }
    return o_HookD(k);
}
int __cdecl HookDToo(int k)
{
    return o_HookD(k);
}
__attribute__((noinline, optnone)) int __cdecl OrigOuterD()
{
    OrigD(1);
    OrigD(2);
    return 6;
}
int __cdecl OursOuterDSwap()
{
    reinterpret_cast<CallC>(&OrigD)(2);
    reinterpret_cast<CallC>(&OrigD)(1);
    return 6;
}
__attribute__((noinline, optnone)) int __cdecl OrigOuterRand()
{
    OrigRandC(1);
    return 8;
}
int __cdecl OursOuterRand()
{
    reinterpret_cast<CallC>(&OrigRandC)(1);
    return 8;
}
// Re-entry through a callee that runs twice: E calls the outer one again once.
int g_eDepth = 0;
__attribute__((noinline, optnone)) int __cdecl OrigOuterE();
__attribute__((noinline, optnone)) int __cdecl OrigE(int)
{
    if (g_eDepth == 0) {
        g_eDepth = 1;
        OrigOuterE();
        g_eDepth = 0;
    }
    return 0;
}
__attribute__((noinline, optnone)) int __cdecl OrigOuterE()
{
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    OrigE(0);
    return 4;
}
int __cdecl OursOuterE()
{
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    reinterpret_cast<CallC>(&OrigE)(0);
    return 4;
}
// A replaced callee: OuterB writes its byte and calls B (registered: OrigB / OursB above).
__attribute__((noinline, optnone)) int __cdecl OrigOuterB()
{
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    return OrigB();
}
int __cdecl OursOuterB()
{
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    return reinterpret_cast<int(__cdecl *)()>(&OrigB)();
}

// A pure callee: OuterP keeps the low byte of FakeDirection's result (FakeDirection is registered, in "ours" mode,
// with an implementation that is wrong).
__attribute__((noinline, optnone)) int __cdecl OrigOuterP()
{
    kA2[1] = static_cast<BYTE>(FakeDirection(1, 2, 3, 4));
    return 3;
}
int __cdecl OursOuterP()
{
    kA2[1] = static_cast<BYTE>(reinterpret_cast<int(__cdecl *)(int, int, int, int)>(&FakeDirection)(1, 2, 3, 4));
    return 3;
}
int __cdecl OursPureWrong(int, int, int, int)
{
    return 0x99;
}

// The fake import table: two functions standing in for Windows (one outside the harmless list, one on it) and one
// that returns what its registers and argument make (to see that the entry leaves them alone).
int g_fakeTick = 0, g_fakeDebug = 0;
int __stdcall FakeTick()
{
    ++g_fakeTick;
    return 1;
}
int __stdcall FakeDebug()
{
    ++g_fakeDebug;
    return 0;
}
// Returns with every register it got (eax, ecx untouched) and the flags it got in edx: an entry in front of it that
// changed eax or the flags (or the stack) shows in what the caller gets back.
extern "C" __attribute__((naked, noinline)) void __cdecl FakeRegs()
{
    __asm__ volatile(".intel_syntax noprefix\n"
                     "pushfd\n"
                     "pop edx\n"
                     "ret\n"
                     ".att_syntax prefix\n");
}
void *g_iat[3];
const char *const kIatNames[] = {"KERNEL32.dll!GetTickCount", "KERNEL32.dll!OutputDebugStringA", "TEST.dll!Regs"};
int CallIat(int i)
{
    return reinterpret_cast<int(__stdcall *)()>(g_iat[i])();
}
void FakeTable()
{
    g_iat[0] = reinterpret_cast<void *>(&FakeTick);
    g_iat[1] = reinterpret_cast<void *>(&FakeDebug);
    g_iat[2] = reinterpret_cast<void *>(&FakeRegs);
    ri::ImportTableForTest(g_iat, kIatNames, 3);
}
// T: writes its byte; the variants call the fake imports.
__attribute__((noinline, optnone)) int __cdecl OrigT()
{
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    return 9;
}
__attribute__((noinline, optnone)) int __cdecl OrigTTick()
{
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    CallIat(0);
    return 9;
}
__attribute__((noinline, optnone)) int __cdecl OrigTDebug()
{
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    CallIat(1);
    return 9;
}
int __cdecl OursT() // each of ours counts in g_calledOurs
{
    ++g_calledOurs;
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    return 9;
}
int __cdecl OursTTick()
{
    ++g_calledOurs;
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    CallIat(0);
    return 9;
}
int __cdecl OursTDebug()
{
    ++g_calledOurs;
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    CallIat(1);
    return 9;
}
int __cdecl OursTDebugTwice()
{
    OursTDebug();
    CallIat(1);
    return 9;
}
int __cdecl OursTOwnEntry()
{
    ++g_calledOurs;
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    core::reimpl::OwnEntry(); // as a method of our DirectDraw
    return 9;
}
DWORD WINAPI ThreadTick(void *)
{
    CallIat(0);
    return 0;
}
int __cdecl OursTThread()
{
    ++g_calledOurs;
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    HANDLE h = CreateThread(nullptr, 0, &ThreadTick, nullptr, 0, nullptr);
    WaitForSingleObject(h, 5000);
    CloseHandle(h);
    return 9;
}
// The last error code: the original reads what the caller left and leaves one of its own.
__attribute__((noinline, optnone)) int __cdecl OrigErr()
{
    *kErrSeen = GetLastError();
    SetLastError(0x1234);
    return 1;
}
int __cdecl OursErr()
{
    *kErrSeen = GetLastError();
    SetLastError(0x5678); // ours leaves another one: the game must still get the original's
    return 1;
}

const ri::Region kOuterWrites[] = {{Addr(kA2), 1}, {Addr(kC), 4}};
const ri::Region kOuterOnlyA[] = {{Addr(kA2), 1}};
const ri::Region kOuterDWrites[] = {{Addr(kD), 4}};
const ri::Region kOuterRandNoState[] = {{Addr(kC), 4}};
const ri::Region kOuterRand[] = {{Addr(kC), 4}, {Addr(kRng), 4}};
const ri::Region kOuterBWrites[] = {{Addr(kA2), 1}, {Addr(kB), 1}};
const ri::Region kErrWrites[] = {{Addr(kErrSeen), 4}};

core::site::Site SiteOf(const char *name, const void *fn)
{
    core::site::Site s{name, Addr(fn), {}};
    Bytes(fn, s.expect);
    return s;
}

template <typename F, std::size_t N, std::size_t M>
ri::Replaced CallingReg(const char *name, F *orig, F *ours, const ri::Region (&w)[N], const ri::Callee (&calls)[M])
{
    BYTE b[8];
    Bytes(reinterpret_cast<const void *>(orig), b);
    return ri::Replaced(name, Addr(reinterpret_cast<const void *>(orig)), b, ri::Cdecl(0), ri::Stateful(ours, w),
                        ri::Calls(calls), ri::Branches(0));
}

ri::TripwireCounts TripOf(const char *name)
{
    ri::TripwireCounts t{0, 0, ""};
    ri::TripwireFor(name, &t);
    return t;
}

void Twice()
{
    std::printf("callees that run twice\n");
    const void *outer = reinterpret_cast<const void *>(&OrigOuter);
    const std::vector<BYTE> alone = OriginalAlone(outer);
    const core::site::Site siteC = SiteOf("callee_c", reinterpret_cast<const void *>(&OrigC));
    const ri::Callee calls[] = {ri::Twice(siteC)};
    {
        ri::Replaced r = CallingReg("outer", &OrigOuter, &OursOuter, kOuterWrites, calls);
        const ri::Replaced *list[] = {&r};
        Reset();
        g_cCalls = 0;
        CallState(outer);
        const int aloneCalls = g_cCalls;
        Reset();
        const bool on = ri::AttachForTest(MakeGame(list, 1), "compare:outer;audit:1", nullptr, nullptr);
        g_cCalls = 0;
        CallState(outer);
        const ri::Counts c = CountsOf("outer");
        Check(on && c.compared == 1 && c.differences == 0 && c.outsideOurs == 0 && c.outsideOriginal == 0 &&
                  Starts(ri::Verdict(), "SHADOW: SAME"),
              "the same, the callee run twice: 0 differences, nothing outside, SAME");
        Check(SameAs(alone), "  ... the memory is what the original alone leaves");
        Check(aloneCalls == 2 && g_cCalls == 4, "  ... the callee ran twice as often as with the original alone");
        Check(ri::ReportText(false).find("\"callees\":[{\"kind\":\"twice\",\"name\":\"callee_c\"") != std::string::npos,
              "  ... the report lists the callee and its kind");
    }
    struct Bad {
        int (__cdecl *ours)();
        const char *what;
    } bads[] = {{&OursOuterLess, "ours calls the callee once less: one difference, in the callee's memory"},
                {&OursOuterMore, "ours calls it once more: one difference"},
                {&OursOuterArg, "ours passes another argument: one difference"},
                {&OursOuterSwap, "ours calls it in the other order (the order matters): one difference"}};
    for (const Bad &b : bads) {
        ri::Replaced r = CallingReg("outer", &OrigOuter, b.ours, kOuterWrites, calls);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:outer", nullptr, nullptr);
        CallState(outer);
        char seg[80];
        std::snprintf(seg, sizeof(seg), "\"address\":%lu,\"region\":1", static_cast<unsigned long>(Addr(kC)));
        Check(CountsOf("outer").differences == 1 && ri::ReportText(false).find(seg) != std::string::npos &&
                  SameAs(alone) && Starts(ri::Verdict(), "SHADOW: DIFFERENT"),
              b.what);
    }
    {
        const core::site::Site siteD = SiteOf("callee_d", reinterpret_cast<const void *>(&OrigD));
        const ri::Callee callsD[] = {ri::Twice(siteD)};
        ri::Replaced r = CallingReg("outer_d", &OrigOuterD, &OursOuterDSwap, kOuterDWrites, callsD);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:outer_d", nullptr, nullptr);
        CallState(reinterpret_cast<const void *>(&OrigOuterD));
        Check(CountsOf("outer_d").differences == 0 && Starts(ri::Verdict(), "SHADOW: SAME"),
              "the other order where it changes nothing: 0 differences (the steps are not compared, the result is)");
    }
    {
        ri::Replaced r = CallingReg("outer", &OrigOuter, &OursOuter, kOuterOnlyA, calls);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:outer;audit:1", nullptr, nullptr);
        CallState(outer);
        ri::Counts c = CountsOf("outer");
        Check(c.outsideOurs > 0 && c.outsideOriginal > 0 && Starts(ri::Verdict(), "SHADOW: INVALID (range"),
              "the callee's memory not declared, audited: INVALID (range), both sides listed");
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:outer", nullptr, nullptr);
        CallState(outer);
        c = CountsOf("outer");
        Check(c.audits == 0 && ri::ReportText(false).find("\"audits\":0") != std::string::npos &&
                  Starts(ri::Verdict(), "SHADOW: SAME"),
              "the same, not audited: not found, the report shows 0 audits");
    }
    {
        const core::site::Site siteR = SiteOf("callee_rand", reinterpret_cast<const void *>(&OrigRandC));
        const ri::Callee callsR[] = {ri::Twice(siteR)};
        const void *o = reinterpret_cast<const void *>(&OrigOuterRand);
        const std::vector<BYTE> aloneR = OriginalAlone(o);
        ri::Replaced r = CallingReg("outer_rand", &OrigOuterRand, &OursOuterRand, kOuterRandNoState, callsR);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:outer_rand;audit:1", nullptr, nullptr);
        CallState(o);
        const ri::Counts c = CountsOf("outer_rand");
        Check(c.outsideOurs > 0 && c.outsideOriginal > 0 && !SameAs(aloneR),
              "the callee draws a random number, its state not declared: found by the audit, the state drawn twice");
        ri::Replaced r2 = CallingReg("outer_rand", &OrigOuterRand, &OursOuterRand, kOuterRand, callsR);
        const ri::Replaced *list2[] = {&r2};
        Reset();
        ri::AttachForTest(MakeGame(list2, 1), "compare:outer_rand;audit:1", nullptr, nullptr);
        CallState(o);
        const ri::Counts c2 = CountsOf("outer_rand");
        Check(c2.outsideOurs == 0 && c2.outsideOriginal == 0 && c2.differences == 0 && SameAs(aloneR),
              "  ... declared: nothing outside, 0 differences, the state the original alone's");
    }
    {
        const core::site::Site siteE = SiteOf("callee_e", reinterpret_cast<const void *>(&OrigE));
        const ri::Callee callsE[] = {ri::Twice(siteE)};
        const void *o = reinterpret_cast<const void *>(&OrigOuterE);
        const std::vector<BYTE> aloneE = OriginalAlone(o);
        ri::Replaced r = CallingReg("outer_e", &OrigOuterE, &OursOuterE, kOuterOnlyA, callsE);
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:outer_e", nullptr, nullptr);
        CallState(o);
        const ri::Counts c = CountsOf("outer_e");
        Check(c.compared == 1 && c.nested == 2 && c.differences == 0 && SameAs(aloneE),
              "the callee calls the outer function again: only the outermost call compared, the state the "
              "original alone's");
    }
    // the install's checks of the callees
    {
        BYTE wrong[8];
        Bytes(reinterpret_cast<const void *>(&OrigC), wrong);
        wrong[0] ^= 0xff;
        core::site::Site bad{"callee_c", Addr(reinterpret_cast<const void *>(&OrigC)), {}};
        std::memcpy(bad.expect, wrong, 8);
        const ri::Callee badCalls[] = {ri::Twice(bad)};
        ri::Replaced r = CallingReg("outer", &OrigOuter, &OursOuter, kOuterWrites, badCalls);
        const ri::Replaced *list[] = {&r};
        Reset();
        const bool on = ri::AttachForTest(MakeGame(list, 1), "compare:outer", nullptr, nullptr);
        Check(!on && !core_hook_is_installed(outer) && ri::InvalidWhy().find("callee_c") != std::string::npos,
              "a callee whose first bytes are not the known ones: refused, nothing installed");
    }
    {
        void *tramp = nullptr;
        core_hook_install("test callee", reinterpret_cast<void *>(&OrigD), reinterpret_cast<void *>(&FakeQuiet),
                          &tramp);
        const core::site::Site siteD = SiteOf("callee_d", reinterpret_cast<const void *>(&OrigD));
        const ri::Callee callsD[] = {ri::Twice(siteD)};
        ri::Replaced r = CallingReg("outer_d", &OrigOuterD, &OursOuterDSwap, kOuterDWrites, callsD);
        const ri::Replaced *list[] = {&r};
        Reset();
        const bool on = ri::AttachForTest(MakeGame(list, 1), "compare:outer_d", nullptr, nullptr);
        Check(!on && ri::InvalidWhy().find("callee_d") != std::string::npos,
              "a callee hooked already (a detour of ours would run in both sides): refused");
        core_hook_remove(reinterpret_cast<void *>(&OrigD));
    }
    {
        // a hook of the game layer's own on a callee (Game::hooks)
        void *const d = reinterpret_cast<void *>(&OrigD);
        const core::site::Site siteD = SiteOf("callee_d", d);
        core::site::Site otherBytes = siteD;
        otherBytes.expect[0] ^= 0xff;
        const ri::Callee callsD[] = {ri::Twice(siteD)}, callsOther[] = {ri::Twice(otherBytes)};
        const ri::Replaced r = CallingReg("outer_d", &OrigOuterD, &OursOuterDSwap, kOuterDWrites, callsD);
        const ri::Replaced ro = CallingReg("outer_d", &OrigOuterD, &OursOuterDSwap, kOuterDWrites, callsOther);
        const ri::Replaced *list[] = {&r}, *listOther[] = {&ro};
        const void *hook = reinterpret_cast<const void *>(&HookD);
        const ri::KnownHook known[] = {{Addr(d), hook}},
                            otherFunction[] = {{Addr(d), reinterpret_cast<const void *>(&HookDToo)}},
                            otherPlace[] = {{Addr(reinterpret_cast<const void *>(&OrigC)), hook}};
        const auto attach = [&](const ri::Replaced *const *l, const ri::KnownHook *h) {
            Reset();
            g_hookDRuns = 0;
            g_hooks = h;
            g_hookCount = h ? 1 : 0;
            const bool on = ri::AttachForTest(MakeGame(l, 1), "compare:outer_d", nullptr, nullptr);
            g_hooks = nullptr;
            g_hookCount = 0;
            return on;
        };
        const auto refused = [&](const char *part) {
            return ri::InvalidWhy().find("callee_d") != std::string::npos &&
                   ri::InvalidWhy().find(part) != std::string::npos &&
                   !core_hook_is_installed(reinterpret_cast<const void *>(&OrigOuterD));
        };
        core_hook_install("test callee", d, reinterpret_cast<void *>(&HookD), reinterpret_cast<void **>(&o_HookD));
        const void *found = nullptr;
        BYTE before[8];
        Check(core_hook_find(d, &found, before) && found == hook && std::memcmp(before, siteD.expect, 8) == 0,
              "what stands at a hooked function: the detour, and its first bytes from before the hook");
        const bool on = attach(list, known);
        CallState(reinterpret_cast<const void *>(&OrigOuterD));
        const ri::Counts c = CountsOf("outer_d");
        Check(on && c.compared == 1 && c.differences == 0 && g_hookDRuns == 4 && kD[1] == 11 && kD[2] == 11,
              "a callee with the hook the game layer names: accepted; the hook runs in both sides, the same");
        Check(!attach(list, otherFunction) && refused("is hooked"),
              "... the game layer names another function for it: refused");
        Check(!attach(list, otherPlace) && refused("is hooked"), "... names the hook at another place: refused");
        Check(!attach(list, nullptr) && refused("is hooked"), "... names none: refused");
        Check(!attach(listOther, known) && refused("before the hook"),
              "... its first bytes before the hook are not the known ones: refused");
        {
            ri::Replaced self("callee_d", Addr(d), siteD.expect, ri::Cdecl(1), ri::Stateful(&OrigD, kOuterDWrites),
                              ri::Branches(0));
            const ri::Replaced *own[] = {&self};
            Reset();
            g_hooks = known;
            g_hookCount = 1;
            Check(!ri::AttachForTest(MakeGame(own, 1), "compare:callee_d", nullptr, nullptr) &&
                      ri::InvalidWhy().find("callee_d") != std::string::npos,
                  "... the hooked function itself replaced: refused as before");
            g_hooks = nullptr;
            g_hookCount = 0;
        }
        DWORD was = 0;
        VirtualProtect(d, 8, PAGE_EXECUTE_READWRITE, &was);
        BYTE *const code = static_cast<BYTE *>(d);
        const BYTE kept = code[7];
        code[7] ^= 0xff; // (nothing calls it meanwhile)
        Check(!core_hook_find(d, &found, before) && !attach(list, known) && refused("is hooked"),
              "... something else wrote over its first bytes after the hook: refused");
        code[7] = kept;
        VirtualProtect(d, 8, was, &was);
        Reset();
        core_hook_remove(d);
        Check(!core_hook_find(d, &found, before) && attach(list, known) && ri::InvalidWhy().empty(),
              "... the hook not installed (the original's own limits): accepted as before");
        Reset();
    }
    {
        ri::Replaced rb = StateReg("inner", &OrigB, &OursB, kBRegion);
        const core::site::Site siteB = SiteOf("callee_b", reinterpret_cast<const void *>(&OrigB));
        const ri::Callee callsB[] = {ri::Twice(siteB)};
        ri::Replaced r = CallingReg("outer_b", &OrigOuterB, &OursOuterB, kOuterBWrites, callsB);
        const ri::Replaced *list[] = {&r, &rb};
        Reset();
        const bool on = ri::AttachForTest(MakeGame(list, 2), "compare:outer_b", nullptr, nullptr);
        Check(!on && ri::InvalidWhy().find("Ours, not Twice") != std::string::npos,
              "a callee named Twice that is a replaced function of the build: refused");
        BYTE b[8];
        Bytes(reinterpret_cast<const void *>(&FakeDirection), b);
        const ri::Callee callsC[] = {ri::Twice(siteC)};
        ri::Replaced pure("direction", Addr(reinterpret_cast<const void *>(&FakeDirection)), b, ri::Cdecl(4), ri::Pure(&OursDirection),
                          ri::Calls(callsC), ri::Branches(0));
        const ri::Replaced *listP[] = {&pure};
        Reset();
        Check(!ri::AttachForTest(MakeGame(listP, 1), "compare:direction", nullptr, nullptr) &&
                  ri::InvalidWhy().find("is pure but calls") != std::string::npos,
              "a pure function with a callee that runs twice: refused");
    }
}

void Inner()
{
    std::printf("replaced callees\n");
    const void *o = reinterpret_cast<const void *>(&OrigOuterB);
    const std::vector<BYTE> alone = OriginalAlone(o);
    ri::Replaced rb = StateReg("inner", &OrigB, &OursB, kBRegion);
    const ri::Callee calls[] = {ri::Ours(rb)};
    ri::Replaced r = CallingReg("outer_b", &OrigOuterB, &OursOuterB, kOuterBWrites, calls);
    const ri::Replaced *list[] = {&r, &rb};
    Reset();
    ri::AttachForTest(MakeGame(list, 2), "compare:all", nullptr, nullptr);
    CallState(o);
    const ri::Counts c = CountsOf("outer_b"), ci = CountsOf("inner");
    Check(c.compared == 1 && c.differences == 0 && ci.nested == 2 && ci.compared == 0 && g_bOurs == 1 &&
              g_bOriginal == 1 && SameAs(alone),
          "a replaced callee switched on: the outer compared once, the inner follows each side (nested), the state "
          "the original alone's");
    Check(ri::ReportText(false).find("\"inner_off\":[]") != std::string::npos, "  ... the report: no inner one off");
    Reset();
    ri::AttachForTest(MakeGame(list, 2), "compare:outer_b", nullptr, nullptr);
    CallState(o);
    Check(CountsOf("outer_b").compared == 1 && g_bOurs == 0 && g_bOriginal == 2 && SameAs(alone) &&
              ri::ReportText(false).find("\"inner_off\":[\"inner\"]") != std::string::npos,
          "the replaced callee not switched on: its original in both sides, the report says it is off");
    ri::Replaced narrow = CallingReg("outer_b", &OrigOuterB, &OursOuterB, kOuterOnlyA, calls);
    const ri::Replaced *list2[] = {&narrow, &rb};
    Reset();
    Check(!ri::AttachForTest(MakeGame(list2, 2), "compare:all", nullptr, nullptr) &&
              ri::InvalidWhy().find("not all inside its own") != std::string::npos && !core_hook_is_installed(o),
          "the outer memory does not cover the replaced callee's: refused, nothing installed");
    {
        // a pure replaced callee in "ours" mode inside a comparison follows the outer side too
        const void *op = reinterpret_cast<const void *>(&OrigOuterP);
        const std::vector<BYTE> aloneP = OriginalAlone(op);
        ri::Replaced inner = PureReg("inner_pure", reinterpret_cast<const void *>(&FakeDirection),
                                     ri::Pure(&OursPureWrong));
        const ri::Callee callsP[] = {ri::Ours(inner)};
        const ri::Region kPWrites[] = {{Addr(kA2 + 1), 1}};
        ri::Replaced outerP = CallingReg("outer_p", &OrigOuterP, &OursOuterP, kPWrites, callsP);
        const ri::Replaced *listP[] = {&outerP, &inner};
        Reset();
        ri::AttachForTest(MakeGame(listP, 2), "compare:outer_p;ours:inner_pure", nullptr, nullptr);
        CallState(op);
        const ri::Counts co = CountsOf("outer_p"), cin = CountsOf("inner_pure");
        Check(co.compared == 1 && co.differences == 1 && cin.nested == 2 && cin.argSeen && cin.argMin[0] == 1 &&
                  cin.argMax[3] == 4 && SameAs(aloneP),
              "a pure replaced callee in \"ours\" mode: ours inside ours (a difference), the original inside the "
              "original (the memory the original alone's); its arguments recorded");
    }
    ri::Replaced stray = StateReg("stray", &OrigB, &OursB, kBRegion); // not in the build's list
    const ri::Callee strayCalls[] = {ri::Ours(stray)};
    ri::Replaced r3 = CallingReg("outer_b", &OrigOuterB, &OursOuterB, kOuterBWrites, strayCalls);
    const ri::Replaced *list3[] = {&r3};
    Reset();
    Check(!ri::AttachForTest(MakeGame(list3, 1), "compare:all", nullptr, nullptr) &&
              ri::InvalidWhy().find("not a replaced function of this build") != std::string::npos,
          "a replaced callee that is not a registration of the build: refused");
}

void Tripwire()
{
    std::printf("tripwire\n");
    struct Case {
        int (__cdecl *orig)();
        int (__cdecl *ours)();
        const char *what;
        const char *verdict;
        const char *why;
    } cases[] = {
        {&OrigT, &OursTTick, "ours calls an import outside the list: INVALID (outside effect), the import and the side "
                             "named",
         "SHADOW: INVALID (outside effect: KERNEL32.dll!GetTickCount in ours", nullptr},
        {&OrigTTick, &OursT, "only the original calls it: INVALID too (the classification was wrong)",
         "SHADOW: INVALID (outside effect: KERNEL32.dll!GetTickCount in the original", nullptr},
        {&OrigT, &OursTOwnEntry, "ours enters our own DirectDraw: INVALID",
         "SHADOW: INVALID (outside effect: our DirectDraw in ours", nullptr},
        {&OrigTDebug, &OursTDebug, "a harmless import, the same number of calls: 0 differences", "SHADOW: SAME",
         nullptr},
        {&OrigTDebug, &OursTDebugTwice, "a harmless import, another number of calls: one difference",
         "SHADOW: DIFFERENT", "\"import\":\"KERNEL32.dll!OutputDebugStringA\",\"import_calls\":[2,1]"},
        {&OrigT, &OursTThread, "another thread calls an import during the comparison: not counted", "SHADOW: SAME",
         nullptr},
    };
    for (const Case &k : cases) {
        const void *orig = reinterpret_cast<const void *>(k.orig);
        BYTE b[8];
        Bytes(orig, b);
        ri::Replaced r("t", Addr(orig), b, ri::Cdecl(0), ri::Stateful(k.ours, kOuterOnlyA), ri::Branches(0));
        const ri::Replaced *list[] = {&r};
        Reset();
        FakeTable();
        g_fakeTick = g_fakeDebug = 0;
        ri::AttachForTest(MakeGame(list, 1), "compare:t", nullptr, nullptr);
        const bool thunked = g_iat[0] != reinterpret_cast<void *>(&FakeTick);
        g_notes.clear();
        CallState(orig);
        const std::string v = ri::Verdict();
        bool ok = thunked && Starts(v, k.verdict) && (!k.why || ri::ReportText(false).find(k.why) != std::string::npos);
        if (Starts(k.verdict, "SHADOW: INVALID")) {
            const int before = g_calledOurs;
            CallState(orig); // switched back to the original
            ok = ok && TripOf("t").outsideCalls == 1 && g_calledOurs == before && g_notes.size() == 1;
        }
        Check(ok, k.what);
        if (!ok) {
            std::printf("    (verdict: %s; notes %d)\n", v.c_str(), static_cast<int>(g_notes.size()));
        }
    }
    {
        BYTE b[8];
        Bytes(reinterpret_cast<const void *>(&OrigT), b);
        ri::Replaced r("t", Addr(reinterpret_cast<const void *>(&OrigT)), b, ri::Cdecl(0), ri::Stateful(&OursTTick, kOuterOnlyA), ri::Branches(0));
        const ri::Replaced *list[] = {&r};
        Reset();
        FakeTable();
        ri::AttachForTest(MakeGame(list, 1), "compare:t", nullptr, nullptr);
        const std::string rep = ri::ReportText(false);
        Check(rep.find("\"tripwire\":true") != std::string::npos && rep.find("\"import_slots\":3") != std::string::npos,
              "the report: the tripwire installed over the 3 slots");
        // not during a comparison: nothing counted; the registers, flags and stack as without the entry
        const CoreReimplRegs direct = CallAsGame(reinterpret_cast<const void *>(&FakeRegs), {7});
        const CoreReimplRegs through = CallAsGame(g_iat[2], {7});
        Check(through.eax == direct.eax && through.ecx == direct.ecx && through.edx == direct.edx &&
                  through.flags == direct.flags && through.espAfter - through.espBefore ==
                                                       direct.espAfter - direct.espBefore,
              "an import called outside a comparison: the registers, flags and stack as without the entry");
        CallIat(0);
        Check(TripOf("t").outsideCalls == 0 && ri::InvalidWhy().empty(),
              "  ... and not counted (not in a comparison)");
        ri::ResetForTest();
        Check(g_iat[0] == reinterpret_cast<void *>(&FakeTick) && g_iat[2] == reinterpret_cast<void *>(&FakeRegs),
              "removed: every slot holds what it held");
    }
    {
        // the last error code
        const void *orig = reinterpret_cast<const void *>(&OrigErr);
        Reset();
        SetLastError(0x777);
        reinterpret_cast<int(__cdecl *)()>(const_cast<void *>(orig))();
        const DWORD aloneAfter = GetLastError();
        const std::uint32_t aloneSeen = *kErrSeen;
        BYTE b[8];
        Bytes(orig, b);
        ri::Replaced r("err", Addr(orig), b, ri::Cdecl(0), ri::Stateful(&OursErr, kErrWrites), ri::Branches(0));
        const ri::Replaced *list[] = {&r};
        Reset();
        FakeTable();
        ri::AttachForTest(MakeGame(list, 1), "compare:err", nullptr, nullptr);
        *kErrSeen = 0;
        SetLastError(0x777);
        reinterpret_cast<int(__cdecl *)()>(const_cast<void *>(orig))();
        const DWORD after = GetLastError();
        Check(aloneSeen == 0x777 && aloneAfter == 0x1234 && *kErrSeen == aloneSeen && after == aloneAfter &&
                  CountsOf("err").differences == 0,
              "the last error code: the original reads the caller's, the caller gets the original's (as without us)");
    }
    {
        // a slot that does not lead to code: everything refused
        ri::Replaced r = StateReg("state", &OrigState, &OursState, kWRegion);
        const ri::Replaced *list[] = {&r};
        Reset();
        FakeTable();
        g_iat[1] = g_data; // data, not code
        const bool on = ri::AttachForTest(MakeGame(list, 1), "compare:state", nullptr, nullptr);
        Check(!on && !core_hook_is_installed(reinterpret_cast<const void *>(&OrigState)) &&
                  g_iat[0] == reinterpret_cast<void *>(&FakeTick) &&
                  ri::InvalidWhy().find("does not lead to code") != std::string::npos,
              "a slot that does not lead to code: refused, nothing installed, no slot changed");
    }
    {
        // ours mode only: no tripwire
        ri::Replaced r = StateReg("state", &OrigState, &OursState, kWRegion);
        const ri::Replaced *list[] = {&r};
        Reset();
        FakeTable();
        ri::AttachForTest(MakeGame(list, 1), "ours:state", nullptr, nullptr);
        Check(g_iat[0] == reinterpret_cast<void *>(&FakeTick) &&
                  ri::ReportText(false).find("\"tripwire\":false") != std::string::npos,
              "only \"ours\" mode: no tripwire installed");
    }
    {
        // observe:imports
        Reset();
        FakeTable();
        g_fakeTick = 0;
        const bool on = ri::AttachForTest(MakeGame(nullptr, 0), "observe:imports", nullptr, nullptr);
        CallIat(0);
        ri::SetInTick(true);
        CallIat(0);
        CallIat(0);
        CallIat(1);
        core::reimpl::OwnEntry();
        HANDLE h = CreateThread(nullptr, 0, &ThreadTick, nullptr, 0, nullptr);
        WaitForSingleObject(h, 5000);
        CloseHandle(h);
        const CoreReimplRegs direct = CallAsGame(reinterpret_cast<const void *>(&FakeRegs), {9});
        const CoreReimplRegs through = CallAsGame(g_iat[2], {9});
        ri::SetInTick(false);
        CallIat(1);
        Check(on && ri::ObservedCalls("KERNEL32.dll!GetTickCount") == 2 &&
                  ri::ObservedCalls("KERNEL32.dll!OutputDebugStringA") == 1 && ri::ObservedCalls("TEST.dll!Regs") == 1 &&
                  ri::ObservedCalls("our DirectDraw") == 1 && g_fakeTick == 4,
              "observe:imports: only the game thread's calls inside the tick counted, by import (and our DirectDraw)");
        Check(through.eax == direct.eax && through.flags == direct.flags && through.ecx == direct.ecx &&
                  through.edx == direct.edx && through.espAfter - through.espBefore == direct.espAfter - direct.espBefore,
              "  ... counting: the registers, flags and stack as without the entry");
        Check(ri::Verdict().empty() && ri::ReportText(false).find("\"reimpl\":\"imports=observe\"") != std::string::npos &&
                  ri::ReportText(false).find("{\"import\":\"KERNEL32.dll!GetTickCount\",\"in_tick\":2") !=
                      std::string::npos,
              "  ... no verdict; the switch in the header (the trace's too) and the counts in the report");
        Reset();
        Check(!ri::AttachForTest(MakeGame(nullptr, 0), "observe:all", nullptr, nullptr) &&
                  ri::InvalidWhy().find("observe:imports") != std::string::npos,
              "observe with another value: refused");
        Reset();
        ri::ImportTableForTest(nullptr, nullptr, 0);
    }
}

// --- once-only functions: never compared in the game; a record of the calls instead
//
// The effect: Post(id, arg, pointer to two ints) "shows a message": it counts, keeps the ids in order and writes a
// byte no registration declares. Warn(level): writes its byte; from level 3 posts 7 + level with a buffer on its own
// stack; from level 5 posts 100 after that; returns level * 3.
BYTE *const kPostByte = g_data + 7000; // written by the effect: declared by nobody
BYTE *const kWarnByte = g_data + 7100;
int g_posts = 0, g_postIds[64];
int g_warnOurs = 0, g_warnOriginal = 0;
__attribute__((noinline, optnone)) int __cdecl OrigPost(int id, int arg, const int *p)
{
    if (g_posts < 64) {
        g_postIds[g_posts] = id;
    }
    ++g_posts;
    *kPostByte = static_cast<BYTE>(*kPostByte + 1 + arg + (p ? p[0] : 0));
    return 0;
}
using PostFn = int(__cdecl *)(int, int, const int *);
PostFn GamePost()
{
    return reinterpret_cast<PostFn>(&OrigPost);
}
__attribute__((noinline, optnone)) int __cdecl OrigWarn(int level)
{
    ++g_warnOriginal;
    *kWarnByte = static_cast<BYTE>(*kWarnByte + level);
    if (level >= 3) {
        int buf[2] = {level, level * 2};
        OrigPost(7 + level, level, buf);
    }
    if (level >= 5) {
        int buf[2] = {1, 2};
        OrigPost(100, 0, buf);
    }
    return level * 3;
}
int g_oursBuf[2]; // ours hands the same two ints in from another place than the original's stack
template <int kIdAdd, int kExtra, bool kSwap, int kRetAdd> int __cdecl OursWarnAs(int level)
{
    ++g_warnOurs;
    *kWarnByte = static_cast<BYTE>(*kWarnByte + level);
    const auto first = [&] {
        if (level >= 3) {
            g_oursBuf[0] = level, g_oursBuf[1] = level * 2;
            for (int k = 0; k <= kExtra; ++k) {
                GamePost()(7 + level + kIdAdd, level, g_oursBuf);
            }
        }
    };
    const auto second = [&] {
        if (level >= 5) {
            int buf[2] = {1, 2};
            GamePost()(100, 0, buf);
        }
    };
    if (kSwap) {
        second();
        first();
    }
    else {
        first();
        second();
    }
    return level * 3 + kRetAdd;
}
int __cdecl OursWarn(int level)
{
    return OursWarnAs<0, 0, false, 0>(level);
}
int __cdecl OursWarnOtherId(int level) // the message's id one bit off
{
    return OursWarnAs<1, 0, false, 0>(level);
}
int __cdecl OursWarnTwice(int level) // posts its first message twice
{
    return OursWarnAs<0, 1, false, 0>(level);
}
int __cdecl OursWarnSwapped(int level) // the two messages in the other order
{
    return OursWarnAs<0, 0, true, 0>(level);
}
int __cdecl OursWarnOtherResult(int level)
{
    return OursWarnAs<0, 0, false, 1>(level);
}
int __cdecl OursWarnFault(int level) // writes its byte, posts, then faults
{
    *kWarnByte = static_cast<BYTE>(*kWarnByte + 50);
    int buf[2] = {level, level * 2};
    GamePost()(7 + level, level, buf);
    *static_cast<volatile int *>(nullptr) = 1;
    return 0;
}
// An effect that returns with every register it got and the flags in edx (long enough to be hooked).
extern "C" __attribute__((naked, noinline)) void __cdecl FakeEffectRegs()
{
    __asm__ volatile(".intel_syntax noprefix\n"
                     "pushfd\n"
                     "pop edx\n"
                     "nop\n"
                     "nop\n"
                     "nop\n"
                     "nop\n"
                     "ret\n"
                     ".att_syntax prefix\n");
}
// A function that is compared, and (wrongly: it is not in its registration) reaches the once-only one.
__attribute__((noinline, optnone)) int __cdecl OrigReaches()
{
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    return OrigWarn(5);
}
int __cdecl OursReaches()
{
    ++g_calledOurs;
    *kA2 = static_cast<BYTE>(*kA2 + 1);
    return reinterpret_cast<int(__cdecl *)(int)>(&OrigWarn)(5);
}
// A once-only function that posts and calls the other once-only one.
BYTE *const kOuterOnceByte = g_data + 7200;
__attribute__((noinline, optnone)) int __cdecl OrigOuterOnce(int level)
{
    *kOuterOnceByte = static_cast<BYTE>(*kOuterOnceByte + 1);
    int buf[2] = {9, 9};
    OrigPost(1, 0, buf);
    return OrigWarn(level) + 1;
}
int __cdecl OursOuterOnce(int level)
{
    *kOuterOnceByte = static_cast<BYTE>(*kOuterOnceByte + 1);
    int buf[2] = {9, 9};
    GamePost()(1, 0, buf);
    return reinterpret_cast<int(__cdecl *)(int)>(&OrigWarn)(level) + 1;
}
// A pointer argument of the once-only function itself: Reads(p) returns p[0] + p[1].
__attribute__((noinline, optnone)) int __cdecl OrigReads(const int *p)
{
    *kWarnByte = static_cast<BYTE>(*kWarnByte + 1);
    return p[0] + p[1];
}
int __cdecl OursReads(const int *p)
{
    *kWarnByte = static_cast<BYTE>(*kWarnByte + 1);
    return p[0] + p[1];
}

DWORD WINAPI OtherThreadWarn(void *)
{
    CallAsGame(reinterpret_cast<const void *>(&OrigWarn), {5});
    return 0;
}

const ri::Region kWarnWrites[] = {{Addr(kWarnByte), 1}};
const ri::Region kOuterOnceWrites[] = {{Addr(kOuterOnceByte), 1}, {Addr(kWarnByte), 1}};

template <typename F, std::size_t M>
ri::Replaced OnceReg(const char *name, F *orig, F *ours, int args, const ri::Callee (&calls)[M],
                     ri::Implementation impl)
{
    (void)ours;
    BYTE b[8];
    Bytes(reinterpret_cast<const void *>(orig), b);
    return ri::Replaced(name, Addr(reinterpret_cast<const void *>(orig)), b, ri::Cdecl(args), impl, ri::Calls(calls),
                        ri::Branches(0));
}

ri::OnceCounts OnceOf(const char *name)
{
    ri::OnceCounts c{};
    if (!ri::OnceFor(name, &c)) {
        std::printf("    (no record for %s)\n", name);
    }
    return c;
}

void ResetOnce()
{
    Reset();
    g_posts = 0;
    g_warnOurs = g_warnOriginal = 0;
    g_tick = 4242;
}

// The record of "warn" after the calls given, in the mode given, with ours as given and the effect's pointer argument
// recorded as how.
ri::OnceCounts WarnRecord(const char *env, int (__cdecl *ours)(int), ri::ArgRecord how, const std::vector<int> &levels)
{
    const core::site::Site post = SiteOf("post", reinterpret_cast<const void *>(&OrigPost));
    const ri::Callee calls[] = {ri::Effect(post, ri::Cdecl(3), ri::Value, ri::Value, how)};
    ri::Replaced r = OnceReg("warn", &OrigWarn, ours, 1, calls, ri::Once(ours, kWarnWrites));
    const ri::Replaced *list[] = {&r};
    ResetOnce();
    ri::AttachForTest(MakeGame(list, 1), env, nullptr, nullptr);
    for (int level : levels) {
        CallAsGame(reinterpret_cast<const void *>(&OrigWarn), {static_cast<std::uint32_t>(level)});
    }
    return OnceOf("warn");
}

void OnceOnly()
{
    std::printf("once-only functions\n");
    const void *warn = reinterpret_cast<const void *>(&OrigWarn);
    const void *postFn = reinterpret_cast<const void *>(&OrigPost);
    const core::site::Site post = SiteOf("post", postFn);
    const ri::Callee calls[] = {ri::Effect(post, ri::Cdecl(3), ri::Value, ri::Value, ri::Bytes(8))};
    ri::Replaced r = OnceReg("warn", &OrigWarn, &OursWarn, 1, calls, ri::Once(&OursWarn, kWarnWrites));
    ri::Replaced pure = PureReg("direction", reinterpret_cast<const void *>(&FakeDirection), ri::Pure(&OursDirection));
    const ri::Replaced *list[] = {&r, &pure};
    const ri::Replaced *onlyOnce[] = {&r};

    // the modes
    struct Refused {
        const char *env, *why, *what;
    } refused[] = {
        {"compare:warn", "cannot be compared", "a once-only function named in compare: refused, nothing installed"},
        {"compare:direction,warn", "cannot be compared", "  ... also among others"},
        {"record:direction", "once-only", "record naming a function that is not once-only: refused"},
        {"ours:all;record:all", "two modes", "ours:all with record:all: the once-only one in two modes, refused"},
        {"record:warn;ours:warn", "two modes", "record and ours for the same function: refused"},
        {"compare:all;audit:5;record:warn;record:all", "two modes", "named in record and again by record:all: refused"},
    };
    for (const Refused &x : refused) {
        ResetOnce();
        const bool on = ri::AttachForTest(MakeGame(list, 2), x.env, nullptr, nullptr);
        Check(!on && !core_hook_is_installed(warn) && !core_hook_is_installed(postFn) &&
                  ri::InvalidWhy().find(x.why) != std::string::npos,
              x.what);
    }
    {
        ResetOnce();
        const bool on = ri::AttachForTest(MakeGame(list, 2), "compare:all", nullptr, nullptr);
        CallAsGame(warn, {5});
        CallAsGame(reinterpret_cast<const void *>(&FakeDirection), {1, 2, 3, 4});
        const std::string rep = ri::ReportText(false);
        ri::OnceCounts none{};
        Check(on && !core_hook_is_installed(warn) && !core_hook_is_installed(postFn) && g_warnOriginal == 1 &&
                  g_warnOurs == 0 && g_posts == 2 && !ri::OnceFor("warn", &none),
              "compare:all leaves the once-only function out: not installed, its effect's entry untouched, the "
              "original ran once");
        Check(rep.find("\"once_not_compared\":[\"warn\"]") != std::string::npos &&
                  rep.find("\"reimpl\":\"direction=compare\"") != std::string::npos &&
                  CountsOf("direction").compared == 1 && Starts(ri::Verdict(), "SHADOW: SAME (1 compared"),
              "  ... the report lists it as not compared; the other function is compared as before");
        ResetOnce();
        ri::AttachForTest(MakeGame(onlyOnce, 1), "compare:all", nullptr, nullptr);
        CallAsGame(warn, {5});
        Check(Starts(ri::Verdict(), "SHADOW: INVALID (nothing compared)"),
              "compare:all in a build with only once-only functions: INVALID (nothing compared), never SAME");
        ResetOnce();
        const bool both = ri::AttachForTest(MakeGame(list, 2), "compare:all;ours:warn", nullptr, nullptr);
        CallAsGame(warn, {5});
        Check(both && g_warnOurs == 1 && g_warnOriginal == 0 && OnceOf("warn").recorded == 1 &&
                  ri::ReportText(false).find("\"once_not_compared\":[]") != std::string::npos,
              "compare:all;ours:<the once-only one>: not two modes; ours runs once, recorded");
        ResetOnce();
        const bool rec = ri::AttachForTest(MakeGame(list, 2), "compare:all;record:all", nullptr, nullptr);
        CallAsGame(warn, {5});
        Check(rec && g_warnOurs == 0 && g_warnOriginal == 1 && OnceOf("warn").recorded == 1 &&
                  ri::ReportText(false).find("\"reimpl\":\"direction=compare,warn=record\"") != std::string::npos,
              "compare:all;record:all: the once-only one recorded, the other compared");
        ResetOnce();
        ri::AttachForTest(MakeGame(list, 2), "ours:all", nullptr, nullptr);
        CallAsGame(warn, {5});
        Check(g_warnOurs == 1 && OnceOf("warn").recorded == 1 &&
                  ri::ReportText(false).find("\"reimpl\":\"direction=ours,warn=ours\"") != std::string::npos,
              "ours:all includes the once-only function");
    }

    // what may be registered
    {
        ri::Replaced st("state_fx", Addr(reinterpret_cast<const void *>(&OrigState)), r.expect, ri::Cdecl(0),
                        ri::Stateful(&OursState, kWRegion), ri::Calls(calls), ri::Branches(0));
        Bytes(reinterpret_cast<const void *>(&OrigState), st.expect);
        const ri::Replaced *l[] = {&st};
        ResetOnce();
        Check(!ri::AttachForTest(MakeGame(l, 1), "compare:all", nullptr, nullptr) &&
                  ri::InvalidWhy().find("only a once-only") != std::string::npos,
              "an Effect callee in a stateful registration: refused");
        ri::Replaced pf("direction", pure.address, pure.expect, ri::Cdecl(4), ri::Pure(&OursDirection),
                        ri::Calls(calls), ri::Branches(0));
        const ri::Replaced *lp[] = {&pf};
        ResetOnce();
        Check(!ri::AttachForTest(MakeGame(lp, 1), "ours:all", nullptr, nullptr) &&
                  ri::InvalidWhy().find("only a once-only") != std::string::npos,
              "an Effect callee in a pure registration: refused (also in ours mode)");
        const ri::Callee inner[] = {ri::Ours(r)};
        const ri::Region both[] = {{Addr(kA2), 1}, {Addr(kWarnByte), 1}};
        ri::Replaced outer = CallingReg("reaches", &OrigReaches, &OursReaches, both, inner);
        const ri::Replaced *lo[] = {&outer, &r};
        ResetOnce();
        Check(!ri::AttachForTest(MakeGame(lo, 2), "ours:all", nullptr, nullptr) &&
                  ri::InvalidWhy().find("must be once-only itself") != std::string::npos &&
                  !core_hook_is_installed(warn),
              "Ours(a once-only registration) in a stateful registration: refused");
        // the effect's site
        const ri::Callee twiceToo[] = {ri::Twice(post)};
        ri::Replaced outerTwice = CallingReg("reaches", &OrigReaches, &OursReaches, both, twiceToo);
        const ri::Replaced *lt[] = {&outerTwice, &r};
        ResetOnce();
        Check(!ri::AttachForTest(MakeGame(lt, 2), "ours:all", nullptr, nullptr) &&
                  ri::InvalidWhy().find("Effect") != std::string::npos,
              "a site that is Effect in one registration and Twice in another: refused");
        const ri::Callee otherWay[] = {ri::Effect(post, ri::Cdecl(3), ri::Value, ri::Value, ri::Value)};
        ri::Replaced r2 = OnceReg("outer_once", &OrigOuterOnce, &OursOuterOnce, 1, otherWay,
                                  ri::Once(&OursOuterOnce, kOuterOnceWrites));
        const ri::Replaced *l2[] = {&r, &r2};
        ResetOnce();
        Check(!ri::AttachForTest(MakeGame(l2, 2), "ours:all", nullptr, nullptr) &&
                  ri::InvalidWhy().find("recorded in two ways") != std::string::npos,
              "the same Effect site with two ways of recording: refused");
        const ri::Callee tooFew[] = {ri::Effect(post, ri::Cdecl(3), ri::Value, ri::Value)};
        ri::Replaced r3 = OnceReg("warn", &OrigWarn, &OursWarn, 1, tooFew, ri::Once(&OursWarn, kWarnWrites));
        const ri::Replaced *l3[] = {&r3};
        ResetOnce();
        Check(!ri::AttachForTest(MakeGame(l3, 1), "ours:all", nullptr, nullptr) &&
                  ri::InvalidWhy().find("one way of recording per argument") != std::string::npos,
              "an Effect with fewer ways than arguments: refused");
        const ri::Callee noBytes[] = {ri::Effect(post, ri::Cdecl(3), ri::Value, ri::Value, ri::Bytes(0))};
        ri::Replaced r4 = OnceReg("warn", &OrigWarn, &OursWarn, 1, noBytes, ri::Once(&OursWarn, kWarnWrites));
        const ri::Replaced *l4[] = {&r4};
        ResetOnce();
        Check(!ri::AttachForTest(MakeGame(l4, 1), "ours:all", nullptr, nullptr) &&
                  ri::InvalidWhy().find("one way of recording per argument") != std::string::npos,
              "Bytes(0): refused");
        ri::Replaced r5 = OnceReg("warn", &OrigWarn, &OursWarn, 1, calls,
                                  ri::Once(&OursWarn, kWarnWrites, ri::Value, ri::Value));
        const ri::Replaced *l5[] = {&r5};
        ResetOnce();
        Check(!ri::AttachForTest(MakeGame(l5, 1), "ours:all", nullptr, nullptr) &&
                  ri::InvalidWhy().find("its own arguments") != std::string::npos,
              "a once-only function with more ways than it has arguments: refused");
        void *tramp = nullptr;
        ResetOnce();
        core_hook_install("test effect", const_cast<void *>(postFn), reinterpret_cast<void *>(&FakeQuiet), &tramp);
        const bool on = ri::AttachForTest(MakeGame(onlyOnce, 1), "ours:all", nullptr, nullptr);
        Check(!on && !core_hook_is_installed(warn) && ri::InvalidWhy().find("post") != std::string::npos,
              "an Effect callee whose entry is hooked already: refused, nothing installed");
        const ri::KnownHook known[] = {{Addr(postFn), reinterpret_cast<const void *>(&FakeQuiet)}};
        ResetOnce();
        g_hooks = known;
        g_hookCount = 1;
        const bool named = ri::AttachForTest(MakeGame(onlyOnce, 1), "ours:all", nullptr, nullptr);
        g_hooks = nullptr;
        g_hookCount = 0;
        Check(!named && !core_hook_is_installed(warn) && ri::InvalidWhy().find("post") != std::string::npos,
              "... the game layer names that hook: still refused (its calls are recorded at its entry)");
        core_hook_remove(const_cast<void *>(postFn));
    }

    // record runs the original; ours runs ours; the game gets that side's result
    {
        ri::Replaced wrong = OnceReg("warn", &OrigWarn, &OursWarnOtherResult, 1, calls,
                                     ri::Once(&OursWarnOtherResult, kWarnWrites));
        const ri::Replaced *l[] = {&wrong};
        ResetOnce();
        CallAsGame(warn, {5});
        const std::vector<BYTE> alone(g_data, g_data + sizeof(g_data));
        ResetOnce();
        const bool on = ri::AttachForTest(MakeGame(l, 1), "record:warn", nullptr, nullptr);
        const CoreReimplRegs g = CallAsGame(warn, {5});
        const ri::OnceCounts c = OnceOf("warn");
        Check(on && g.eax == 15 && g_warnOriginal == 1 && g_warnOurs == 0 && g_posts == 2 && SameAs(alone),
              "record: the original runs once (ours, which returns another value, does not), the effect happens "
              "once, the memory as with the original alone");
        Check(c.recorded == 1 && c.effectCalls == 2 && c.effectCallsBy.size() == 1 && c.effectCallsBy[0] == 2 &&
                  ri::Verdict().empty() && ri::InvalidWhy().empty() &&
                  ri::ReportText(false).find("\"tripwire\":false") != std::string::npos,
              "  ... recorded: one call, two calls of its effect; no SHADOW verdict, no tripwire");
        Check(CountsOf("warn").argSeen && CountsOf("warn").argMin[0] == 5 && CountsOf("warn").calls[0] == 1,
              "  ... its calls and argument range counted as for any registration");
        ResetOnce();
        ri::AttachForTest(MakeGame(l, 1), "ours:warn", nullptr, nullptr);
        const CoreReimplRegs go = CallAsGame(warn, {5});
        Check(go.eax == 16 && g_warnOriginal == 0 && g_warnOurs == 1 && g_posts == 2 && OnceOf("warn").recorded == 1,
              "ours: ours runs once (the game gets its value), the effect happens once, recorded");
        Check(OnceOf("warn").hash != c.hash, "  ... a result that differs: the record's hash differs from record's");
    }

    // the record: the same in both modes when ours does what the original does; different otherwise
    {
        const std::vector<int> levels = {1, 5, 3, 7, 2, 5};
        const ri::OnceCounts rec = WarnRecord("record:warn", &OursWarn, ri::Bytes(8), levels);
        const ri::OnceCounts ours = WarnRecord("ours:warn", &OursWarn, ri::Bytes(8), levels);
        Check(rec.recorded == 6 && rec.effectCalls == 7 && ours.recorded == 6 && ours.effectCalls == 7 &&
                  rec.hash == ours.hash && rec.effectHashBy == ours.effectHashBy && rec.hash != 0,
              "the same calls in record and in ours: the same number of calls and the same hashes");
        const ri::OnceCounts again = WarnRecord("record:warn", &OursWarn, ri::Bytes(8), levels);
        Check(again.hash == rec.hash, "  ... and the same again in a second record run");
        const ri::OnceCounts id = WarnRecord("ours:warn", &OursWarnOtherId, ri::Bytes(8), levels);
        Check(id.effectCalls == rec.effectCalls && id.hash != rec.hash && id.effectHashBy != rec.effectHashBy,
              "an argument given to the effect one bit off: the same number of calls, another hash");
        const ri::OnceCounts twice = WarnRecord("ours:warn", &OursWarnTwice, ri::Bytes(8), levels);
        Check(twice.effectCalls == rec.effectCalls + 4 && twice.hash != rec.hash,
              "the effect called more often: another number of calls and another hash");
        const ri::OnceCounts swapped = WarnRecord("ours:warn", &OursWarnSwapped, ri::Bytes(8), levels);
        Check(swapped.effectCalls == rec.effectCalls && swapped.hash != rec.hash &&
                  swapped.effectHashBy != rec.effectHashBy,
              "the effect's calls in another order: the same number of calls, another hash");
        const ri::OnceCounts fewer = WarnRecord("ours:warn", &OursWarn, ri::Bytes(8), {1, 5, 3, 7, 2});
        Check(fewer.recorded == 5 && fewer.hash != rec.hash, "one call of the function less: another hash");
        const ri::OnceCounts order = WarnRecord("ours:warn", &OursWarn, ri::Bytes(8), {5, 1, 3, 7, 2, 5});
        Check(order.recorded == 6 && order.effectCalls == rec.effectCalls && order.hash != rec.hash,
              "the function's calls in another order: another hash");
        // a pointer argument: ours hands the same bytes in from another address
        const ri::OnceCounts recV = WarnRecord("record:warn", &OursWarn, ri::Value, levels);
        const ri::OnceCounts oursV = WarnRecord("ours:warn", &OursWarn, ri::Value, levels);
        Check(recV.hash != oursV.hash,
              "a pointer argument recorded by value: the hashes differ though the calls are the same (the pointer "
              "is another one)");
        Check(rec.hash == ours.hash, "  ... recorded as the bytes it points to: the same (above)");
        const ri::OnceCounts recI = WarnRecord("record:warn", &OursWarn, ri::Ignore, levels);
        const ri::OnceCounts oursI = WarnRecord("ours:warn", &OursWarn, ri::Ignore, levels);
        Check(recI.hash == oursI.hash && recI.hash != rec.hash, "  ... not recorded at all: the same too");
    }
    {
        // the function's own pointer argument
        const ri::Callee none[] = {ri::Effect(post, ri::Cdecl(3), ri::Value, ri::Value, ri::Bytes(8))};
        int a[2] = {3, 4}, b[2] = {3, 4};
        std::uint64_t h[2][2];
        for (int way = 0; way < 2; ++way) {
            ri::Replaced rr = OnceReg("reads", &OrigReads, &OursReads, 1, none,
                                      way ? ri::Once(&OursReads, kWarnWrites, ri::Bytes(8))
                                          : ri::Once(&OursReads, kWarnWrites));
            const ri::Replaced *l[] = {&rr};
            for (int run = 0; run < 2; ++run) {
                ResetOnce();
                ri::AttachForTest(MakeGame(l, 1), run ? "ours:reads" : "record:reads", nullptr, nullptr);
                CallAsGame(reinterpret_cast<const void *>(&OrigReads), {Addr(run ? a : b)});
                h[way][run] = OnceOf("reads").hash;
            }
        }
        Check(h[0][0] != h[0][1] && h[1][0] == h[1][1],
              "the function's own pointer argument: by value the two runs differ, as Bytes(8) they are the same");
        ri::Replaced rr = OnceReg("reads", &OrigReads, &OursReads, 1, none, ri::Once(&OursReads, kWarnWrites, ri::Bytes(8)));
        const ri::Replaced *l[] = {&rr};
        ResetOnce();
        ri::AttachForTest(MakeGame(l, 1), "record:reads", nullptr, nullptr);
        *kWarnByte = 0;
        // (the fake reads its argument, so the pointer must be readable for the call itself: 8 bytes are, the next
        // page is not)
        BYTE *page = static_cast<BYTE *>(VirtualAlloc(nullptr, 8192, MEM_RESERVE, PAGE_NOACCESS));
        VirtualAlloc(page, 4096, MEM_COMMIT, PAGE_READWRITE);
        CallAsGame(reinterpret_cast<const void *>(&OrigReads), {Addr(page + 4096 - 12)});
        const std::uint64_t readable = OnceOf("reads").hash;
        ri::Replaced r16 = OnceReg("reads", &OrigReads, &OursReads, 1, none, ri::Once(&OursReads, kWarnWrites, ri::Bytes(16)));
        const ri::Replaced *l16[] = {&r16};
        ResetOnce();
        ri::AttachForTest(MakeGame(l16, 1), "record:reads", nullptr, nullptr);
        const CoreReimplRegs g = CallAsGame(reinterpret_cast<const void *>(&OrigReads), {Addr(page + 4096 - 12)});
        Check(g.eax == 0 && OnceOf("reads").recorded == 1 && OnceOf("reads").hash != readable &&
                  ri::ReportText(false).find("unreadable") != std::string::npos,
              "Bytes(n) reaching memory that cannot be read: no fault, recorded as unreadable");
        VirtualFree(page, 0, MEM_RELEASE);
    }

    // only while the registration runs; another thread; the effect's entry leaves everything as it was
    {
        const core::site::Site regs = SiteOf("effect_regs", reinterpret_cast<const void *>(&FakeEffectRegs));
        const ri::Callee two[] = {ri::Effect(post, ri::Cdecl(3), ri::Value, ri::Value, ri::Bytes(8)),
                                  ri::Effect(regs, ri::Cdecl(0))};
        ri::Replaced rr = OnceReg("warn", &OrigWarn, &OursWarn, 1, two, ri::Once(&OursWarn, kWarnWrites));
        const ri::Replaced *l[] = {&rr};
        ResetOnce();
        const CoreReimplRegs direct = CallAsGame(reinterpret_cast<const void *>(&FakeEffectRegs), {7});
        ri::AttachForTest(MakeGame(l, 1), "ours:warn", nullptr, nullptr);
        const bool hooked = core_hook_is_installed(postFn) &&
                            core_hook_is_installed(reinterpret_cast<const void *>(&FakeEffectRegs));
        const CoreReimplRegs through = CallAsGame(reinterpret_cast<const void *>(&FakeEffectRegs), {7});
        int buf[2] = {1, 2};
        OrigPost(55, 1, buf); // another caller of the effect
        Check(hooked && g_posts == 1 && OnceOf("warn").effectCalls == 0 && OnceOf("warn").recorded == 0,
              "the effect called while the registration does not run: it happens, it is not recorded");
        Check(through.eax == direct.eax && through.ecx == direct.ecx && through.edx == direct.edx &&
                  through.flags == direct.flags &&
                  through.espAfter - through.espBefore == direct.espAfter - direct.espBefore,
              "the effect's entry: the registers, flags and stack as without it");
        HANDLE t = CreateThread(nullptr, 0, &OtherThreadWarn, nullptr, 0, nullptr);
        WaitForSingleObject(t, 5000);
        CloseHandle(t);
        Check(CountsOf("warn").otherThread == 1 && g_warnOriginal == 1 && g_warnOurs == 0 &&
                  OnceOf("warn").recorded == 0 && OnceOf("warn").effectCalls == 0,
              "another thread: the original runs, nothing recorded (counted apart)");
        CallAsGame(warn, {5});
        Check(OnceOf("warn").recorded == 1 && OnceOf("warn").effectCalls == 2 &&
                  OnceOf("warn").effectCallsBy == std::vector<long>({2, 0}),
              "  ... and inside the registration's run it is recorded, by callee");
        ri::ResetForTest();
        Check(!core_hook_is_installed(postFn) && !core_hook_is_installed(warn) &&
                  !core_hook_is_installed(reinterpret_cast<const void *>(&FakeEffectRegs)),
              "removed: the function's entry and the effects' entries are as they were");
    }

    // reached inside a comparison: that compared call is invalid
    {
        ri::Replaced outer = StateReg("reaches", &OrigReaches, &OursReaches, kOuterOnlyA);
        const ri::Replaced *l[] = {&outer, &r};
        for (const char *env : {"compare:reaches;ours:warn", "compare:all;record:all"}) {
            ResetOnce();
            g_notes.clear();
            ri::AttachForTest(MakeGame(l, 2), env, nullptr, nullptr);
            const CoreReimplRegs g = CallAsGame(reinterpret_cast<const void *>(&OrigReaches), {});
            const ri::Counts c = CountsOf("reaches");
            const std::string v = ri::Verdict();
            char what[200];
            std::snprintf(what, sizeof(what), "%s: a compared function reaches the once-only one: INVALID, not "
                          "compared, the player told once", env);
            Check(g.eax == 15 && c.compared == 0 && c.differences == 0 &&
                      Starts(v, "SHADOW: INVALID (a once-only function inside a comparison: warn") &&
                      g_notes.size() == 1 && OnceOf("warn").insideComparison == 2,
                  what);
            Check(g_warnOurs == 0 && OnceOf("warn").recorded == 0 && OnceOf("warn").effectCalls == 0,
                  "  ... the once-only one ran its original in both sides, nothing of it recorded");
            const int before = g_calledOurs;
            CallAsGame(reinterpret_cast<const void *>(&OrigReaches), {});
            Check(g_calledOurs == before && g_notes.size() == 1 && OnceOf("warn").recorded == 1,
                  "  ... the compared function runs the original from then on (the once-only one is then recorded "
                  "as usual)");
            if (!Starts(v, "SHADOW: INVALID (a once-only")) {
                std::printf("    (verdict: %s)\n", v.c_str());
            }
        }
    }

    // a once-only function that calls another one: each keeps its own record, the same in both modes
    {
        const ri::Callee outerCalls[] = {ri::Effect(post, ri::Cdecl(3), ri::Value, ri::Value, ri::Bytes(8)), ri::Ours(r)};
        ri::Replaced outer = OnceReg("outer_once", &OrigOuterOnce, &OursOuterOnce, 1, outerCalls,
                                     ri::Once(&OursOuterOnce, kOuterOnceWrites));
        const ri::Replaced *l[] = {&outer, &r};
        ri::OnceCounts o[2], w[2];
        for (int run = 0; run < 2; ++run) {
            ResetOnce();
            ri::AttachForTest(MakeGame(l, 2), run ? "ours:all" : "record:all", nullptr, nullptr);
            CallAsGame(reinterpret_cast<const void *>(&OrigOuterOnce), {5});
            CallAsGame(reinterpret_cast<const void *>(&OrigOuterOnce), {1});
            o[run] = OnceOf("outer_once");
            w[run] = OnceOf("warn");
        }
        Check(o[0].recorded == 2 && o[0].effectCalls == 2 && w[0].recorded == 2 && w[0].effectCalls == 2 &&
                  g_posts == 4,
              "a once-only function calling another: each call of the effect goes to the innermost one running "
              "(2 and 2 of 4)");
        Check(o[0].hash == o[1].hash && w[0].hash == w[1].hash && o[1].effectCalls == 2 && w[1].effectCalls == 2,
              "  ... the same in record and in ours");
        const ri::Region narrow[] = {{Addr(kOuterOnceByte), 1}};
        ri::Replaced outerNarrow = OnceReg("outer_once", &OrigOuterOnce, &OursOuterOnce, 1, outerCalls,
                                           ri::Once(&OursOuterOnce, narrow));
        const ri::Replaced *ln[] = {&outerNarrow, &r};
        ResetOnce();
        Check(!ri::AttachForTest(MakeGame(ln, 2), "ours:all", nullptr, nullptr) &&
                  ri::InvalidWhy().find("not all inside its own") != std::string::npos,
              "the outer one's memory does not cover the inner one's: refused");
    }

    // a fault of ours
    {
        ri::Replaced bad = OnceReg("warn", &OrigWarn, &OursWarnFault, 1, calls, ri::Once(&OursWarnFault, kWarnWrites));
        const ri::Replaced *l[] = {&bad};
        ResetOnce();
        CallAsGame(warn, {5});
        const BYTE aloneByte = *kWarnByte;
        ResetOnce();
        g_notes.clear();
        ri::AttachForTest(MakeGame(l, 1), "ours:warn", nullptr, nullptr);
        const CoreReimplRegs g = CallAsGame(warn, {5});
        Check(g.eax == 15 && *kWarnByte == aloneByte && g_warnOriginal == 1 && CountsOf("warn").exceptions == 1 &&
                  !ri::InvalidWhy().empty() && g_notes.size() == 1,
              "ours faults after its effect: its memory put back, the original runs, the run invalid, the player "
              "told once");
        Check(g_posts == 3, "  ... the effect happened once in ours and again in the original (as the report says)");
        const long recorded = OnceOf("warn").recorded;
        CallAsGame(warn, {5});
        Check(g_warnOriginal == 2 && OnceOf("warn").recorded == recorded && g_notes.size() == 1,
              "  ... the next call runs the original only, nothing more recorded");
    }

    // checkpoints and the first calls in full
    {
        ResetOnce();
        ri::AttachForTest(MakeGame(onlyOnce, 1), "record:warn", nullptr, nullptr);
        g_tick = 50;
        CallAsGame(warn, {5});
        g_tick = 99;
        CallAsGame(warn, {3});
        g_tick = 100;
        CallAsGame(warn, {1});
        g_tick = 730;
        for (int i = 0; i < 30; ++i) {
            CallAsGame(warn, {5});
        }
        const ri::OnceCounts c = OnceOf("warn");
        const std::string rep = ri::ReportText(false);
        Check(c.recorded == 33 && c.checkpoints == 2, "a checkpoint for each span of game ticks that had calls");
        Check(rep.find("\"checkpoint_ticks\":100") != std::string::npos && rep.find("\"checkpoints\":[[0,2,") != std::string::npos &&
                  rep.find(",[100,3,") != std::string::npos && rep.find(",[700,33,") != std::string::npos,
              "  ... the report: the calls so far and the hash at the end of each span (the open one last)");
        std::size_t firsts = 0;
        for (std::size_t at = rep.find("\"tick\":"); at != std::string::npos; at = rep.find("\"tick\":", at + 1)) {
            ++firsts;
        }
        Check(firsts == 20 && rep.find("{\"tick\":50,\"args\":[\"5\"],\"eax\":15,\"effects\":[[0,[\"12\",\"5\",\"0500"
                                       "00000a000000\"]],[0,[\"100\",\"0\",\"0100000002000000\"]]]}") !=
                                  std::string::npos,
              "  ... the first 20 calls in full: the tick, the arguments, eax, each effect call's arguments");
        Check(rep.find("\"kind\":\"once\"") != std::string::npos && rep.find("\"mode\":\"record\"") != std::string::npos &&
                  rep.find("{\"kind\":\"effect\",\"name\":\"post\"") != std::string::npos,
              "  ... the kind, the mode and the Effect callee as such");
    }
}

// "all" followed by "-<switch>" items, and a variable longer than any fixed buffer.
void LeaveOut()
{
    std::printf("leave out\n");
    ri::Replaced ra = StateReg("outer", &OrigA, &OursA, kARegion);
    ri::Replaced rb = StateReg("inner", &OrigB, &OursB, kBRegion);
    const ri::Replaced *list[] = {&ra, &rb};
    ri::Counts c{};
    Reset();
    Check(ri::AttachForTest(MakeGame(list, 2), "compare:all,-inner", nullptr, nullptr) &&
              ri::CountsFor("outer", &c) && !ri::CountsFor("inner", &c),
          "compare:all,-inner: the outer one compared, the inner one left the original (not installed)");
    Reset();
    Check(ri::AttachForTest(MakeGame(list, 2), "compare:all,-inner;ours:inner", nullptr, nullptr) &&
              ri::ReportText(false).find("{\"switch\":\"inner\",\"mode\":\"ours\"") != std::string::npos &&
              ri::ReportText(false).find("{\"switch\":\"outer\",\"mode\":\"compare\"") != std::string::npos,
          "compare:all,-inner;ours:inner: the left-out one free for another mode");
    Reset();
    Check(ri::AttachForTest(MakeGame(list, 2), "ours:inner;compare:all,-inner", nullptr, nullptr),
          "the other mode first, then all without it: the same");
    Reset();
    ri::AttachForTest(MakeGame(list, 2), "compare:all,-inner,-outer", nullptr, nullptr);
    Check(!ri::CountsFor("outer", &c) && !ri::CountsFor("inner", &c) && ri::InvalidWhy().find("refused") ==
              std::string::npos,
          "every one left out: nothing installed for them, not refused");
    const char *bad[] = {"compare:all,-nothere", "compare:all,inner", "compare:all,-inner,-inner",
                         "compare:outer,-inner", "compare:all;ours:inner", "compare:all,-", "compare:-inner",
                         "compare:all,-inner;compare:inner,outer"};
    for (const char *b : bad) {
        Reset();
        char what[160];
        std::snprintf(what, sizeof(what), "refused, report INVALID: \"%s\"", b);
        Check(!ri::AttachForTest(MakeGame(list, 2), b, nullptr, nullptr) && !ri::InvalidWhy().empty() &&
                  ri::ReportText(false).find("\"state\":\"INVALID\"") != std::string::npos,
              what);
    }

    // The variable read from the environment as the game reads it: longer than 4,095 characters (a long list, or
    // one padded by a test runner) is read, not taken as not set.
    std::wstring longValue = L"compare:all" + std::wstring(6000, L' ');
    SetEnvironmentVariableW(L"IMPRESSIONS_REIMPL_COUNT", nullptr);
    SetEnvironmentVariableW(L"IMPRESSIONS_REIMPL_REPORT", nullptr);
    SetEnvironmentVariableW(L"IMPRESSIONS_REIMPL", longValue.c_str());
    Reset();
    Check(ri::AttachFromEnvironmentForTest(MakeGame(list, 2), L"") && ri::CountsFor("outer", &c) &&
              ri::CountsFor("inner", &c),
          "IMPRESSIONS_REIMPL of 6,011 characters (padded): read, both installed");
    longValue = L"compare:all," + std::wstring(5000, L'x');
    SetEnvironmentVariableW(L"IMPRESSIONS_REIMPL", longValue.c_str());
    Reset();
    Check(!ri::AttachFromEnvironmentForTest(MakeGame(list, 2), L"") &&
              ri::InvalidWhy().find("after \"all\"") != std::string::npos,
          "a long variable with a mistake at its end: read to the end and refused (INVALID), not taken as not set");
    SetEnvironmentVariableW(L"IMPRESSIONS_REIMPL", L"");
    Reset();
    Check(!ri::AttachFromEnvironmentForTest(MakeGame(list, 2), L"") && ri::InvalidWhy().empty(),
          "IMPRESSIONS_REIMPL set to \"\": taken as not set (nothing installed, nothing invalid), as before");
    SetEnvironmentVariableW(L"IMPRESSIONS_REIMPL", L"compare:all");
    SetEnvironmentVariableW(L"IMPRESSIONS_REIMPL_REPORT", L"");
    Reset();
    Check(ri::AttachFromEnvironmentForTest(MakeGame(list, 2), L"") && ri::InvalidWhy().empty(),
          "IMPRESSIONS_REIMPL_REPORT set to \"\": the default report place, the run not refused");
    SetEnvironmentVariableW(L"IMPRESSIONS_REIMPL_REPORT", nullptr);
    SetEnvironmentVariableW(L"IMPRESSIONS_REIMPL", nullptr);
    Reset();
    Check(!ri::AttachFromEnvironmentForTest(MakeGame(list, 2), L"") && ri::InvalidWhy().empty(),
          "no variable: nothing installed, nothing invalid");
}

void ReturnRegisters()
{
    std::printf("return registers\n");
    const void *fn = reinterpret_cast<const void *>(&FakeDirection);
    {
        // The compiler's 64-bit return is edx:eax: a callee that is still the original, called through a function
        // type returning 64 bits, gives its edx to ours.
        const auto callee = reinterpret_cast<std::uint64_t(__cdecl *)(int, int, int, int)>(&FakeDirection);
        const std::uint64_t v = callee(5, 1, 2, 3);
        Check(static_cast<std::uint32_t>(v) == Expected(5, 1, 2, 3) && static_cast<std::uint32_t>(v >> 32) == 4u,
              "a callee called as returning 64 bits: its eax and edx");
    }
    {
        ri::Replaced r = PureReg("direction", fn, ri::Pure(&OursDirectionEdx), ri::ReturnEdx(0xffffffffu));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr);
        const CoreReimplRegs g = CallAsGame(fn, {5, 1, 2, 3});
        const ri::Counts c = CountsOf("direction");
        Check(g.eax == Expected(5, 1, 2, 3) && g.edx == 4u && c.compared == 1 && c.differences == 0 &&
                  c.edxDifferences == 0 && Starts(ri::Verdict(), "SHADOW: SAME"),
              "ReturnEdx, ours gives the same edx: SAME");
        Check(ri::ReportText(false).find("\"edx_mask\":4294967295") != std::string::npos,
              "the report names the edx bits compared");
    }
    {
        ri::Replaced r = PureReg("direction", fn, ri::Pure(&OursDirectionOtherRegs), ri::ReturnEdx(0xffffffffu));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr);
        const CoreReimplRegs g = CallAsGame(fn, {5, 1, 2, 3});
        const ri::Counts c = CountsOf("direction");
        Check(g.edx == 4u && c.differences == 1 && Starts(ri::Verdict(), "SHADOW: DIFFERENT") &&
                  ri::ReportText(false).find("\"edx_differs\":true") != std::string::npos,
              "ReturnEdx, another edx: one difference (edx_differs), the caller gets the original's");
    }
    {
        ri::Replaced r = PureReg("direction", fn, ri::Pure(&OursDirectionOtherRegs));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr);
        CallAsGame(fn, {5, 1, 2, 3});
        const ri::Counts c = CountsOf("direction");
        Check(c.differences == 0 && c.edxDifferences == 1 &&
                  ri::ReportText(false).find("edx_mask") == std::string::npos &&
                  ri::ReportText(false).find("edx_differs") == std::string::npos,
              "without ReturnEdx: edx only counted, the report as before (no edx fields)");
    }
    {
        ri::Replaced r = PureReg("direction", fn, ri::Pure(&OursDirectionEdxHigh), ri::ReturnEdx(0xffu));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr);
        CallAsGame(fn, {5, 1, 2, 3});
        const ri::Counts c = CountsOf("direction");
        Check(c.differences == 0 && c.edxDifferences == 1,
              "ReturnEdx(0xff), edx other only above the mask: no difference, counted apart");
    }
    {
        ri::Replaced r = PureReg("direction", fn, ri::Pure(&OursDirectionEdx), ri::ReturnEdx(0xffffffffu));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "ours:direction", nullptr, nullptr);
        const CoreReimplRegs g = CallAsGame(fn, {5, 1, 2, 3});
        Check(g.eax == Expected(5, 1, 2, 3) && g.edx == 4u, "ours mode: the caller gets ours' eax and edx");
    }
    // A once-only registration: the compared edx goes into its record (only with ReturnEdx).
    {
        BYTE b[8];
        Bytes(fn, b);
        auto record = [&](const char *mode, ri::Implementation impl, ri::ReturnCompare cmp) {
            ri::Replaced r("direction", Addr(fn), b, ri::Cdecl(4), impl, cmp, ri::Branches(0));
            const ri::Replaced *list[] = {&r};
            Reset();
            ri::AttachForTest(MakeGame(list, 1), mode, nullptr, nullptr);
            CallAsGame(fn, {5, 1, 2, 3});
            CallAsGame(fn, {7, 2, 0, 9});
            ri::OnceCounts c{};
            ri::OnceFor("direction", &c);
            return std::make_pair(c.hash, ri::ReportText(false));
        };
        const auto rec = record("record:direction", ri::Once(&OursDirectionEdx), ri::ReturnEdx(0xffffffffu));
        const auto same = record("ours:direction", ri::Once(&OursDirectionEdx), ri::ReturnEdx(0xffffffffu));
        const auto other = record("ours:direction", ri::Once(&OursDirectionEdxHigh), ri::ReturnEdx(0xffffffffu));
        Check(same.first == rec.first && other.first != rec.first && rec.second.find("\"edx\":4,") != std::string::npos,
              "once-only with ReturnEdx: the same edx gives the record's hash, another edx another hash; the first "
              "calls show edx");
        const auto recPlain = record("record:direction", ri::Once(&OursDirectionEdx), ri::ReturnCompare{0xffffffffu});
        const auto otherPlain =
            record("ours:direction", ri::Once(&OursDirectionEdxHigh), ri::ReturnCompare{0xffffffffu});
        Check(otherPlain.first == recPlain.first && recPlain.second.find("\"edx\":") == std::string::npos,
              "once-only without ReturnEdx: edx not in the record (the hash and the first calls as before)");
    }
    // __stdcall and __thiscall: the 64-bit result is edx:eax there too.
    {
        const void *sf = reinterpret_cast<const void *>(&FakeStdEdx);
        BYTE b[8];
        Bytes(sf, b);
        for (const bool right : {true, false}) {
            ri::Replaced r("stdedx", Addr(sf), b, ri::Stdcall(2), ri::Pure(right ? &OursStdEdx : &OursStdEdxWrong),
                           ri::ReturnEdx(0xffffffffu), ri::Branches(0));
            const ri::Replaced *list[] = {&r};
            Reset();
            ri::AttachForTest(MakeGame(list, 1), "compare:stdedx", nullptr, nullptr);
            const CoreReimplRegs g = CallAsGame(sf, {9, 4});
            const ri::Counts c = CountsOf("stdedx");
            Check(g.eax == 13u && g.edx == 5u && c.compared == 1 && c.conventionErrors == 0 &&
                      c.differences == (right ? 0 : 1),
                  right ? "__stdcall returning edx:eax: the same" : "__stdcall, edx other: one difference");
        }
    }
    {
        const void *tf = reinterpret_cast<const void *>(&FakeThis);
        BYTE b[8];
        Bytes(tf, b);
        int self = 40;
        for (const bool right : {true, false}) {
            ri::Replaced r("thisedx", Addr(tf), b, ri::Thiscall(1),
                           ri::Pure(right ? &OursThisEdx : &OursThisEdxZero), ri::ReturnEdx(0xffffffffu),
                           ri::Branches(0));
            const ri::Replaced *list[] = {&r};
            Reset();
            ri::AttachForTest(MakeGame(list, 1), "compare:thisedx", nullptr, nullptr);
            const CoreReimplRegs g = CallAsGame(tf, {2}, Addr(&self), 0x5eed1234u);
            const ri::Counts c = CountsOf("thisedx");
            Check(g.eax == 42u && g.edx == 0x5eed1234u && c.compared == 1 && c.conventionErrors == 0 &&
                      c.differences == (right ? 0 : 1),
                  right ? "__thiscall returning edx:eax, edx as it came (EntryRegisters): the same"
                        : "__thiscall, edx 0 where the original leaves it as it came: one difference");
        }
    }
}

void EntryRegisterTests()
{
    std::printf("entry registers\n");
    const void *fn = reinterpret_cast<const void *>(&FakePass);
    BYTE b[8];
    Bytes(fn, b);
    for (const bool right : {true, false}) {
        ri::Replaced r("pass", Addr(fn), b, ri::Cdecl(1), ri::Pure(right ? &OursPass : &OursPassZero),
                       ri::Branches(0));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:pass", nullptr, nullptr);
        const CoreReimplRegs g0 = CallAsGame(fn, {0}, 0x11111111u, 0x22222222u, 0x7a7a0001u);
        const CoreReimplRegs g1 = CallAsGame(fn, {6});
        const ri::Counts c = CountsOf("pass");
        Check(g0.eax == 0x7a7a0001u && g1.eax == 7u && c.compared == 2 && c.differences == (right ? 0 : 1),
              right ? "eax left as it came (EntryRegisters): the same, the whole eax compared"
                    : "eax not left as it came: one difference");
    }
    {
        ri::Replaced r("pass", Addr(fn), b, ri::Cdecl(1), ri::Pure(&OursPass), ri::Branches(0));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "ours:pass", nullptr, nullptr);
        Check(CallAsGame(fn, {0}, 0x11111111u, 0x22222222u, 0x0badf00du).eax == 0x0badf00du,
              "ours mode: the caller's eax given back by ours");
    }
    // The scan gives eax and edx a different value on every call.
    auto run = [](std::vector<std::string> w, std::string *why) {
        if (!ri::StartScan(w, why)) {
            return std::string("not started");
        }
        for (int i = 0; i < 10000 && std::strcmp(ri::ScanState(), "running") == 0; ++i) {
            ri::ScanStep(50);
        }
        return std::string(ri::ScanState());
    };
    std::string why;
    for (const bool right : {true, false}) {
        ri::Replaced r("pass", Addr(fn), b, ri::Cdecl(1), ri::Pure(right ? &OursPass : &OursPassZero),
                       ri::Branches(0));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:pass", nullptr, nullptr);
        const std::string state = run({"pass", "0..3"}, &why);
        const bool none =
            ri::ReportText(false).find("\"combinations\":4,\"done\":4,\"differences\":0") != std::string::npos;
        Check(state == "done" && none == right,
              right ? "scan: eax left as it came, 0 differences" : "scan: eax not left as it came: a difference");
    }
    {
        ri::Replaced r = PureReg("direction", reinterpret_cast<const void *>(&FakeDirection),
                                 ri::Pure(&OursDirectionEdxHigh), ri::ReturnEdx(0xffffffffu));
        const ri::Replaced *list[] = {&r};
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:direction", nullptr, nullptr);
        Check(run({"direction", "0..3", "0..3", "0..3", "0..3"}, &why) == "done" &&
                  ri::ReportText(false).find("\"differences\":256") != std::string::npos &&
                  ri::ReportText(false).find("\"ours_edx\":") != std::string::npos,
              "scan with ReturnEdx: every combination with another edx is a difference, both edx reported");
    }
    // Outside a run of core: all 0, or what an EntryScope gives.
    Reset();
    Check(OursPass(0) == 0, "outside a run: EntryRegisters gives 0");
    {
        const ri::EntryScope scope({0x1234u, 0, 0});
        Check(OursPass(0) == 0x1234, "inside an EntryScope: its eax");
    }
    Check(OursPass(0) == 0, "after the scope: 0 again");
}

} // namespace

// --- the larger layout (core/hook/relocate.h): the table at kT (256 records of 16 bytes, as the game names it) lies
// at g_largerTable with room for 512. A region of a field of every record grows to 512; the audit sees the room past
// the old records; a registration not on the game layer's list stays the original; a region across the table's end is
// refused.
alignas(4096) BYTE g_largerTable[8192];
constexpr DWORD kLargerOld = 4096, kLargerRoom = 8192, kLargerStride = 16;
core::site::MovedRange g_largerRange{};
DWORD g_largerRoom[1] = {kLargerRoom};

__attribute__((noinline, optnone)) int __cdecl OrigLarger() // record 300's field 4: past the game's own 256
{
    g_largerTable[300 * kLargerStride + 4] = static_cast<BYTE>(g_largerTable[300 * kLargerStride + 4] + 1);
    g_largerTable[4] = static_cast<BYTE>(g_largerTable[4] + 2);
    ++g_calledOriginal;
    return 7;
}
int __cdecl OursLarger()
{
    ++g_calledOurs;
    g_largerTable[300 * kLargerStride + 4] = static_cast<BYTE>(g_largerTable[300 * kLargerStride + 4] + 1);
    g_largerTable[4] = static_cast<BYTE>(g_largerTable[4] + 2);
    return 7;
}
int __cdecl OursLargerStray() // also field 5 of record 300, which no region declares
{
    OursLarger();
    ++g_largerTable[300 * kLargerStride + 5];
    return 7;
}

void LargerLayout(bool on)
{
    namespace cs = core::site;
    g_largerRange = cs::MovedRange{Addr(kT), Addr(kT) + kLargerOld, Addr(g_largerTable) - Addr(kT)};
    cs::g_moved = on ? &g_largerRange : nullptr;
    cs::g_movedCount = on ? 1 : 0;
    cs::g_movedLow = on ? Addr(kT) : 0;
    cs::g_movedHigh = on ? Addr(kT) + kLargerOld : 0;
    cs::g_movedNewLow = on ? Addr(g_largerTable) : 0;
    cs::g_movedNewHigh = on ? Addr(g_largerTable) + kLargerOld : 0;
    cs::g_rangeRoom = on ? g_largerRoom : nullptr;
    cs::g_largerLayout = on;
    std::memset(g_largerTable, 0, sizeof(g_largerTable));
}

const ri::Region kLargerField[] = {{Addr(kT) + 4, 1, kLargerStride, kLargerOld / kLargerStride}};
const ri::Region kLargerShort[] = {{Addr(kT) + 4, 1, kLargerStride, kLargerOld / kLargerStride - 1}};
const ri::Region kLargerAcross[] = {{Addr(kT) + kLargerOld - 8, 16}};

void LargerLayoutTests()
{
    const void *orig = reinterpret_cast<const void *>(&OrigLarger);
    {
        ri::Replaced r = StateReg("larger", &OrigLarger, &OursLarger, kLargerField);
        const ri::Replaced *list[] = {&r};
        g_larger = list;
        g_largerCount = 1;
        LargerLayout(true);
        Reset();
        Check(ri::AttachForTest(MakeGame(list, 1), "compare:larger;audit:1", nullptr, nullptr),
              "larger layout: on the list: installed");
        CallState(orig);
        const ri::Counts c = CountsOf("larger");
        Check(c.compared == 1 && c.differences == 0 && c.outsideOurs == 0 && c.outsideOriginal == 0 &&
                  Starts(ri::Verdict(), "SHADOW: SAME"),
              "  ... a field of every record grew to the room: record 300 is declared, SAME, nothing outside");
        Check(g_largerTable[300 * kLargerStride + 4] == 1 && g_largerTable[4] == 2,
              "  ... the original's writes stay (record 300 past the old records too)");
    }
    {
        ri::Replaced r = StateReg("larger", &OrigLarger, &OursLargerStray, kLargerField);
        const ri::Replaced *list[] = {&r};
        g_larger = list;
        g_largerCount = 1;
        LargerLayout(true);
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:larger;audit:1", nullptr, nullptr);
        CallState(orig);
        const ri::Counts c = CountsOf("larger");
        char at[96];
        std::snprintf(at, sizeof(at), ",\"bytes\":1,\"table\":%lu,\"offset\":%lu}", static_cast<unsigned long>(Addr(kT)),
                      static_cast<unsigned long>(300 * kLargerStride + 5));
        Check(c.outsideOurs == 1 && c.outsideOriginal == 0 && ri::ReportText(false).find(at) != std::string::npos &&
                  Starts(ri::Verdict(), "SHADOW: INVALID (range"),
              "larger layout: ours writes past the old records outside its memory: the audit finds it (the table and "
              "how far into it)");
    }
    {
        ri::Replaced r = StateReg("larger", &OrigLarger, &OursLarger, kLargerShort);
        const ri::Replaced *list[] = {&r};
        g_larger = list;
        g_largerCount = 1;
        LargerLayout(true);
        Reset();
        ri::AttachForTest(MakeGame(list, 1), "compare:larger;audit:1", nullptr, nullptr);
        CallState(orig);
        const ri::Counts c = CountsOf("larger");
        Check(c.outsideOurs == 1 && c.outsideOriginal == 1 && Starts(ri::Verdict(), "SHADOW: INVALID (range"),
              "larger layout: a region that stops before the last record does not grow: record 300 is outside");
    }
    {
        ri::Replaced r = StateReg("larger", &OrigLarger, &OursLarger, kLargerField);
        ri::Replaced other = StateReg("state", &OrigState, &OursState, kWRegion);
        const ri::Replaced *list[] = {&r, &other};
        const ri::Replaced *onList[] = {&r};
        g_larger = onList;
        g_largerCount = 1;
        LargerLayout(true);
        Reset();
        Check(ri::AttachForTest(MakeGame(list, 2), "compare:larger,state", nullptr, nullptr),
              "larger layout: one on the list, one not, both asked for: installed");
        ri::Counts c{};
        Check(ri::CountsFor("larger", &c) && !ri::CountsFor("state", &c),
              "  ... only the one on the list (the other stays the original)");
        g_larger = nullptr;
        g_largerCount = 0;
        Reset();
        Check(!ri::AttachForTest(MakeGame(list, 2), "compare:all", nullptr, nullptr),
              "larger layout: an empty list: nothing installed");
    }
    {
        ri::Replaced r = StateReg("larger", &OrigLarger, &OursLarger, kLargerAcross);
        const ri::Replaced *list[] = {&r};
        g_larger = list;
        g_largerCount = 1;
        LargerLayout(true);
        Reset();
        Check(!ri::AttachForTest(MakeGame(list, 1), "compare:larger", nullptr, nullptr),
              "larger layout: a region across the table's end: refused, nothing installed");
    }
    {
        // Not the larger layout (the table only moved): the region keeps the game's own 256 records, as always.
        ri::Replaced r = StateReg("larger", &OrigLarger, &OursLarger, kLargerField);
        const ri::Replaced *list[] = {&r};
        g_larger = nullptr;
        g_largerCount = 0;
        LargerLayout(true);
        core::site::g_largerLayout = false;
        core::site::g_rangeRoom = nullptr;
        Reset();
        Check(ri::AttachForTest(MakeGame(list, 1), "compare:larger", nullptr, nullptr),
              "only moved (not the larger layout): installed without a list");
    }
    g_larger = nullptr;
    g_largerCount = 0;
    LargerLayout(false);
    Reset();
}

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    core_log_open(GetModuleHandleW(nullptr), "test_reimpl.log");
    core::diag::InstallExceptionLog();
    for (const void *fn : {reinterpret_cast<const void *>(&FakeDirection), reinterpret_cast<const void *>(&FakeStd),
                           reinterpret_cast<const void *>(&FakeDivide), reinterpret_cast<const void *>(&FakeQuiet),
                           reinterpret_cast<const void *>(&OrigState), reinterpret_cast<const void *>(&OrigOutside),
                           reinterpret_cast<const void *>(&OrigRandom), reinterpret_cast<const void *>(&OrigA),
                           reinterpret_cast<const void *>(&OrigB), reinterpret_cast<const void *>(&OrigR),
                           reinterpret_cast<const void *>(&OrigC), reinterpret_cast<const void *>(&OrigD),
                           reinterpret_cast<const void *>(&OrigRandC), reinterpret_cast<const void *>(&OrigOuter),
                           reinterpret_cast<const void *>(&OrigOuterD), reinterpret_cast<const void *>(&OrigOuterRand),
                           reinterpret_cast<const void *>(&OrigE), reinterpret_cast<const void *>(&OrigOuterE),
                           reinterpret_cast<const void *>(&OrigOuterB), reinterpret_cast<const void *>(&OrigT),
                           reinterpret_cast<const void *>(&OrigTTick), reinterpret_cast<const void *>(&OrigTDebug),
                           reinterpret_cast<const void *>(&OrigErr), reinterpret_cast<const void *>(&OrigOuterP),
                           reinterpret_cast<const void *>(&OrigAdd), reinterpret_cast<const void *>(&OrigAddOuter),
                           reinterpret_cast<const void *>(&OrigPost), reinterpret_cast<const void *>(&OrigWarn),
                           reinterpret_cast<const void *>(&FakeEffectRegs),
                           reinterpret_cast<const void *>(&OrigReaches),
                           reinterpret_cast<const void *>(&OrigOuterOnce),
                           reinterpret_cast<const void *>(&OrigReads), reinterpret_cast<const void *>(&OrigLarger),
                           reinterpret_cast<const void *>(&FakeStdEdx), reinterpret_cast<const void *>(&FakePass)}) {
        Remember(fn);
    }
    std::printf("test_reimpl: replaced functions on fake game functions\n");
    Environment();
    PureCompare();
    ThiscallCompare();
    Threads();
    StatefulCompare();
    Faults();
    Nesting();
    StatefulArgRanges();
    CountOnlyTests();
    ScanTests();
    ScanThisTests();
    Branches();
    Report();
    Twice();
    Inner();
    Tripwire();
    OnceOnly();
    LeaveOut();
    ReturnRegisters();
    EntryRegisterTests();
    LargerLayoutTests();
    ri::ResetForTest();
    std::printf("RESULT: %s (%d failure(s))\n", g_failures ? "FAILED" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
