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
#include "core/diag/autorun.h"
#include "core/diag/guard.h"
#include "core/diag/trace.h"
#include "core/hook/hook.h"
#include "core/log.h"
#include "core/reimpl/reimpl.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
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

long Ticks()
{
    return 4242;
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

ri::Game MakeGame(const ri::Replaced *const *list, int n)
{
    return ri::Game{"test", list, n, Addr(g_data), sizeof(g_data), &Ticks, &Note, L""};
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

} // namespace

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    core_log_open(GetModuleHandleW(nullptr), "test_reimpl.log");
    core::diag::InstallExceptionLog();
    for (const void *fn : {reinterpret_cast<const void *>(&FakeDirection), reinterpret_cast<const void *>(&FakeStd),
                           reinterpret_cast<const void *>(&FakeDivide), reinterpret_cast<const void *>(&FakeQuiet),
                           reinterpret_cast<const void *>(&OrigState), reinterpret_cast<const void *>(&OrigOutside),
                           reinterpret_cast<const void *>(&OrigRandom), reinterpret_cast<const void *>(&OrigA),
                           reinterpret_cast<const void *>(&OrigB), reinterpret_cast<const void *>(&OrigR)}) {
        Remember(fn);
    }
    std::printf("test_reimpl: replaced functions on fake game functions\n");
    Environment();
    PureCompare();
    Threads();
    StatefulCompare();
    Faults();
    Nesting();
    CountOnlyTests();
    ScanTests();
    Branches();
    Report();
    ri::ResetForTest();
    std::printf("RESULT: %s (%d failure(s))\n", g_failures ? "FAILED" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
