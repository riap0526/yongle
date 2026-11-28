// The offline comparison's own counter-examples (--self-test; no game's exe needed): every kind of fault the tool says
// it finds, each on fake functions of this program's own (written with the real calling conventions) and a small fake
// PE image of its own, put at a fixed base the parent reserved for it. Every row must give the result it names; the
// image must be as it was after every run.
#include "core/reimpl/offline/offline.h"

#include "core/platform/exe_identity.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace core::reimpl::offline {

namespace {

using u8 = std::uint8_t;
using u32 = std::uint32_t;

// The fake image: headers at 0x400000, code at +0x1000, the import table at +0x2000, data from +0x3000.
constexpr DWORD kBase = 0x400000, kSize = 0x20000;
constexpr DWORD kCode = kBase + 0x1000, kImports = kBase + 0x2000, kData = kBase + 0x3000;
constexpr DWORD kIat = kImports + 0x100; // two slots: fake.dll!alpha, fake.dll!beta
constexpr DWORD kOtherPage = kData + 0x4000; // a page with nothing declared in it

volatile u32 *D()
{
    return reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kData));
}

void Put16(std::vector<u8> &f, size_t at, unsigned v)
{
    f[at] = static_cast<u8>(v);
    f[at + 1] = static_cast<u8>(v >> 8);
}
void Put32(std::vector<u8> &f, size_t at, u32 v)
{
    std::memcpy(&f[at], &v, 4);
}

// A PE image of three sections, its code hand-assembled:
//   +0x1000 image_add (__cdecl, 2): mov eax, [esp+4]; add eax, [esp+8]; ret
//   +0x1010 image_call (__cdecl, 1): mov eax, [esp+4]; test eax, eax; jnz +6; call [alpha]; ret
std::vector<u8> FakeExe()
{
    std::vector<u8> f(0x800, 0);
    f[0] = 'M';
    f[1] = 'Z';
    Put32(f, 0x3c, 0x80);
    Put32(f, 0x80, 0x4550);
    Put16(f, 0x84, 0x14c);
    Put16(f, 0x86, 3);      // sections
    Put16(f, 0x94, 0xe0);   // optional header size
    Put16(f, 0x96, 0x10f);  // characteristics: no relocations, executable, 32-bit
    const size_t o = 0x98;  // optional header
    Put16(f, o, 0x10b);
    Put32(f, o + 28, kBase);
    Put32(f, o + 32, 0x1000);
    Put32(f, o + 36, 0x200);
    Put32(f, o + 56, kSize);
    Put32(f, o + 60, 0x200);
    Put32(f, o + 92, 16);
    Put32(f, o + 96 + 8, kImports - kBase); // the import directory
    Put32(f, o + 96 + 12, 40);
    struct Sec {
        const char *name;
        u32 va, vsize, raw;
    } secs[3] = {{".text", 0x1000, 0x200, 0x200}, {".rdata", 0x2000, 0x200, 0x400}, {".data", 0x3000, kSize - 0x3000, 0x600}};
    for (int i = 0; i < 3; ++i) {
        const size_t s = o + 0xe0 + 40 * i;
        std::memcpy(&f[s], secs[i].name, std::strlen(secs[i].name));
        Put32(f, s + 8, secs[i].vsize);
        Put32(f, s + 12, secs[i].va);
        Put32(f, s + 16, 0x200);
        Put32(f, s + 20, secs[i].raw);
    }
    const u8 add[] = {0x8b, 0x44, 0x24, 0x04, 0x03, 0x44, 0x24, 0x08, 0xc3};
    std::memcpy(&f[0x200], add, sizeof(add));
    u8 call[] = {0x8b, 0x44, 0x24, 0x04, 0x85, 0xc0, 0x75, 0x06, 0xff, 0x15, 0, 0, 0, 0, 0xc3};
    const u32 slot = kIat;
    std::memcpy(call + 10, &slot, 4);
    std::memcpy(&f[0x210], call, sizeof(call));
    // .rdata: one descriptor (lookup +0x80, name +0x60, slots +0x100), then the names.
    const size_t r = 0x400;
    Put32(f, r + 0, 0x2080);
    Put32(f, r + 12, 0x2060);
    Put32(f, r + 16, 0x2100);
    std::memcpy(&f[r + 0x60], "fake.dll", 8);
    Put32(f, r + 0x80, 0x20a0);
    Put32(f, r + 0x84, 0x20b0);
    std::memcpy(&f[r + 0xa2], "alpha", 5);
    std::memcpy(&f[r + 0xb2], "beta", 4);
    Put32(f, r + 0x100, 0x20a0);
    Put32(f, r + 0x104, 0x20b0);
    return f;
}

// --- fake originals and ours (this program's code)

int __cdecl PAdd(int a, int b)
{
    return a + b;
}
int __cdecl PAddOurs(int a, int b)
{
    Branch(a & 1 ? 0 : 1);
    return a + b;
}
int __cdecl PAddWrong(int a, int b)
{
    Branch(a & 1 ? 0 : 1);
    return a + b + (a == 5 ? 1 : 0);
}
int __cdecl PAddHigh(int a, int b)
{
    Branch(a & 1 ? 0 : 1);
    return (a + b) ^ 0x100;
}
int __cdecl PAddMarks3(int a, int b)
{
    Branch(a & 1 ? 0 : 1); // mark 2 never
    return a + b;
}
int __stdcall SSub(int a, int b)
{
    return a - b;
}
int __stdcall SSubOurs(int a, int b)
{
    Branch(0);
    return a - b;
}
void __cdecl W(int a)
{
    D()[a & 15] = static_cast<u32>(a);
}
void __cdecl WOurs(int a)
{
    Branch(0);
    D()[a & 15] = static_cast<u32>(a);
}
void __cdecl WLess(int a)
{
    Branch(0);
    if (a != 3) {
        D()[a & 15] = static_cast<u32>(a);
    }
}
void __cdecl WMore(int a)
{
    Branch(0);
    D()[a & 15] = static_cast<u32>(a);
    D()[(a + 1) & 15] = 7;
}
void __cdecl WWrongByte(int a)
{
    Branch(0);
    D()[a & 15] = static_cast<u32>(a) ^ (a == 4 ? 0x100u : 0u);
}
void __cdecl WOutsideOurs(int a)
{
    Branch(0);
    D()[a & 15] = static_cast<u32>(a);
    D()[100] = static_cast<u32>(a) + 1;
}
// Ours writes the value already there into a page with nothing declared (the content does not change; only the
// declared-memory check can see it).
void __cdecl WOursSameOutside(int a)
{
    Branch(0);
    D()[a & 15] = static_cast<u32>(a);
    volatile u32 *p = reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kOtherPage));
    *p = *p;
}
void __cdecl WOutsideBoth(int a)
{
    D()[a & 15] = static_cast<u32>(a);
    D()[200] = static_cast<u32>(a) + 1;
}
void __cdecl WOutsideBothOurs(int a)
{
    Branch(0);
    D()[a & 15] = static_cast<u32>(a);
    D()[200] = static_cast<u32>(a) + 1;
}
int __cdecl PSameValue(int a)
{
    volatile u32 *p = reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kOtherPage));
    *p = *p;
    return a;
}
int __cdecl PSameValueOurs(int a)
{
    Branch(0);
    volatile u32 *p = reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kOtherPage));
    *p = *p;
    return a;
}
// The same value into a byte that is not declared, in a page that has declared bytes (the only write of the call).
void __cdecl WSameInDeclaredPage(int)
{
    D()[20] = D()[20];
}
void __cdecl WSameInDeclaredPageOurs(int)
{
    Branch(0);
    D()[20] = D()[20];
}
int ReadAt(DWORD a)
{
    return *reinterpret_cast<volatile int *>(static_cast<std::uintptr_t>(a));
}
int __cdecl FOrig(int a)
{
    return a == 0 ? ReadAt(0x20) : a;
}
int __cdecl FOursSame(int a)
{
    if (a == 0) {
        return ReadAt(0x20);
    }
    Branch(a & 1);
    return a;
}
int __cdecl FOursElsewhere(int a)
{
    if (a == 0) {
        return ReadAt(0x24);
    }
    Branch(a & 1);
    return a;
}
int __cdecl FOursFaults(int a)
{
    Branch(0);
    return a == 3 ? ReadAt(0x20) : (a == 0 ? ReadAt(0x20) : a);
}
int __cdecl FOursMarkInFault(int a)
{
    if (a == 0) {
        Branch(2);
        return ReadAt(0x20);
    }
    Branch(a & 1);
    return a;
}
int __cdecl NoFault(int a)
{
    return a;
}
int __cdecl NoFaultOurs(int a)
{
    Branch(0);
    return a;
}
DWORD g_reserved = 0;
void __cdecl WReserved(int a)
{
    if (a == 0) {
        *reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(g_reserved)) = 1;
    }
}
void __cdecl WReservedOurs(int a)
{
    Branch(0);
    if (a == 0) {
        *reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(g_reserved)) = 1;
    }
}
using Fn0 = void(__cdecl *)();
int __cdecl ImportOurs(int a)
{
    Branch(0);
    if (a == 0) {
        reinterpret_cast<Fn0>(*reinterpret_cast<u32 *>(static_cast<std::uintptr_t>(kIat)))();
    }
    return a;
}
int __cdecl ImportOtherOurs(int a)
{
    Branch(0);
    if (a == 0) {
        reinterpret_cast<Fn0>(*reinterpret_cast<u32 *>(static_cast<std::uintptr_t>(kIat + 4)))();
    }
    return a;
}

} // namespace
} // namespace core::reimpl::offline

// Fakes that C++ cannot write: __thiscall (ecx: this), a callee-saved register changed, the stack not cleaned as the
// convention says, a loop that never ends.
extern "C" {
int TOrig();
int TOurs();
int BadEbx();
int BadStack();
int Forever();
int ForeverOn3();
int TBadRet();
int TWrongThis();
int BadEbp();
}
__asm__(".text\n"
        ".globl _TOrig\n_TOrig:\n mov (%ecx), %eax\n add 4(%esp), %eax\n ret $4\n"
        ".globl _TOurs\n_TOurs:\n mov (%ecx), %eax\n add 4(%esp), %eax\n ret $4\n"
        ".globl _BadEbx\n_BadEbx:\n mov 4(%esp), %eax\n add 8(%esp), %eax\n mov $1, %ebx\n ret\n"
        ".globl _BadStack\n_BadStack:\n mov 4(%esp), %eax\n sub 8(%esp), %eax\n ret\n"
        ".globl _Forever\n_Forever:\n jmp _Forever\n"
        ".globl _ForeverOn3\n_ForeverOn3:\n mov 4(%esp), %eax\n cmp $3, %eax\n je _Forever\n ret\n"
        ".globl _TBadRet\n_TBadRet:\n mov (%ecx), %eax\n add 4(%esp), %eax\n ret\n"
        ".globl _TWrongThis\n_TWrongThis:\n mov 4(%ecx), %eax\n add 4(%esp), %eax\n ret $4\n"
        ".globl _BadEbp\n_BadEbp:\n mov 4(%esp), %eax\n add 8(%esp), %eax\n mov $2, %ebp\n ret\n");

namespace core::reimpl::offline {

namespace {

std::deque<Replaced> g_regs; // the registrations of a row (kept alive while it runs)
std::deque<std::vector<Region>> g_regions;

template <typename F> const Replaced *Reg(const char *name, F *original, const void *ours, Convention cv, Kind kind,
                                          std::vector<Region> writes, std::uint32_t mask, int marks)
{
    BYTE expect[8];
    std::memcpy(expect, reinterpret_cast<const void *>(original), 8);
    g_regions.push_back(std::move(writes));
    const std::vector<Region> &w = g_regions.back();
    const Implementation im{kind, ours, w.empty() ? nullptr : w.data(), static_cast<int>(w.size())};
    g_regs.emplace_back(name, static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(original)), expect, cv, im,
                        ReturnCompare{mask}, Branches(marks));
    return &g_regs.back();
}
const Replaced *RegAt(const char *name, DWORD address, const void *ours, Convention cv, Kind kind, int marks)
{
    BYTE expect[8];
    std::memcpy(expect, reinterpret_cast<const void *>(static_cast<std::uintptr_t>(address)), 8);
    const Implementation im{kind, ours, nullptr, 0};
    g_regs.emplace_back(name, address, expect, cv, im, ReturnCompare{0xffffffffu}, Branches(marks));
    return &g_regs.back();
}

std::vector<Region> Declared()
{
    return {Region{kData, 64}};
}

// --- generators

int g_count = 200;
bool g_inDomain = true;

void GenAB(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[0] = i % 50;
        in.args[1] = f.Rnd(-100, 100);
        in.inDomain = g_inDomain;
        if (!f.Compare(in)) {
            return;
        }
    }
}
void GenThis(Feed &f)
{
    *f.At<u32>(kData + 0x100) = 7;
    f.Commit(kData + 0x100, 4);
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[0] = i;
        in.self = kData + 0x100;
        if (!f.Compare(in)) {
            return;
        }
    }
}
void GenFew(Feed &f)
{
    for (int i = 0; i < 4; ++i) {
        Input in;
        in.args[0] = i;
        if (!f.Compare(in)) {
            return;
        }
    }
}
void GenNone(Feed &) {}
// Changes the image without committing it (a generator's error the whole-image check must see).
void GenUncommitted(Feed &f)
{
    *f.At<u32>(kData + 0x800) = 1;
    GenAB(f);
}
// Every other input would be outside what a game's report says.
void GenSmall(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[0] = i % 100;
        in.args[1] = 0;
        if (!f.Compare(in)) {
            return;
        }
    }
}

int g_failed = 0, g_rows = 0;

void Row(const char *what, bool ok, const std::string &text)
{
    ++g_rows;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) {
        ++g_failed;
        std::printf("%s", text.c_str());
    }
}

bool Has(const std::string &t, const char *s)
{
    return t.find(s) != std::string::npos;
}

// A number of a function's row in the printed table (columns: name, kind, calls 2, compared 3, in the domain 4,
// outside 5, differences 6, both fault 7, truncated 8, voided 9, marks 10, same-value pages 11); -1 when not found.
long Column(const std::string &t, const char *name, int column)
{
    const std::string key = std::string("\n") + name + " ";
    const size_t at = ("\n" + t).find(key);
    if (at == std::string::npos) {
        return -1;
    }
    const size_t end = t.find('\n', at);
    const std::string row = t.substr(at, end == std::string::npos ? std::string::npos : end - at);
    size_t i = 0;
    for (int c = 0; c <= column; ++c) {
        while (i < row.size() && row[i] == ' ') {
            ++i;
        }
        const size_t from = i;
        while (i < row.size() && row[i] != ' ') {
            ++i;
        }
        if (c == column) {
            return std::strtol(row.substr(from, i - from).c_str(), nullptr, 10);
        }
    }
    return -1;
}

Verdict Run(std::vector<TestFunction> fns, std::string *text, TestOptions extra = {})
{
    extra.functions = std::move(fns);
    return RunForTest(kBase, kSize, extra, text);
}

} // namespace

int SelfTest()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::string why, t;
    // The image's range: not ready anywhere else; a wrong SHA-256 refused before anything is placed.
    Row("a range nobody reserved is not ready for an image",
        !ImageRangeReady(0x7f000000u, 0x10000, &why) && Has(why, "not reserved"), why + "\n");
    const std::vector<u8> exe = FakeExe();
    char hex[65];
    core::exe::Sha256(exe.data(), exe.size(), hex);
    DWORD base = 0, size = 0;
    std::vector<std::string> names;
    Row("an exe whose SHA-256 is not the expected one is refused",
        !LoadImage(exe, "0000000000000000000000000000000000000000000000000000000000000000", &base, &size, &names,
                   &why) &&
            Has(why, "SHA-256"),
        why + "\n");
    const bool loaded = LoadImage(exe, hex, &base, &size, &names, &why);
    Row("the fake image is placed at its base from its headers, its two import slots named",
        loaded && base == kBase && size == kSize && names.size() == 2 && names[0] == "fake.dll!alpha" &&
            names[1] == "fake.dll!beta",
        why + "\n");
    if (!loaded) {
        std::printf("SELF-TEST: FAILED (the fake image could not be placed)\n");
        return 1;
    }
    g_reserved = ReservedNoAccess();
    Row("a range below this program is reserved no-access", g_reserved != 0, "");

    const DWORD imageAdd = kCode, imageCall = kCode + 0x10;
    Verdict v;
    // SAME: pure, stateful, the three conventions; the image as it was afterwards (RunForTest checks).
    v = Run({{Reg("pure_cdecl", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, {},
                  0xffffffffu, 2),
              GenAB},
             {Reg("stateful_cdecl", &W, reinterpret_cast<const void *>(&WOurs), Cdecl(1), Kind::kStateful,
                  Declared(), 0u, 1),
              GenAB},
             {Reg("pure_stdcall", &SSub, reinterpret_cast<const void *>(&SSubOurs), Stdcall(2), Kind::kPure, {},
                  0xffffffffu, 1),
              GenAB},
             {Reg("pure_thiscall", &TOrig, reinterpret_cast<const void *>(&TOurs), Thiscall(1), Kind::kPure, {},
                  0xffffffffu, 0),
              GenThis},
             {RegAt("image_code", imageAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, 2),
              GenAB}},
            &t);
    Row("the same functions (pure, stateful, __cdecl, __stdcall, __thiscall, code in the image): SAME",
        v.kind == Verdict::kSame, t);
    v = Run({{Reg("wrong_value", &PAdd, reinterpret_cast<const void *>(&PAddWrong), Cdecl(2), Kind::kPure, {},
                  0xffffffffu, 2),
              GenAB}},
            &t);
    Row("ours returns a wrong value: DIFFERENT, with the arguments and both values",
        v.kind == Verdict::kDifferent && Has(t, "eax differs: args 5 ") && Has(t, "(in the domain); original eax") &&
            Has(t, ", ours eax "),
        t);
    v = Run({{Reg("high_bits", &PAdd, reinterpret_cast<const void *>(&PAddHigh), Cdecl(2), Kind::kPure, {},
                  0xffffffffu, 2),
              GenAB}},
            &t);
    Row("only bits outside a mask differ, no mask registered: DIFFERENT", v.kind == Verdict::kDifferent, t);
    v = Run({{Reg("high_bits_masked", &PAdd, reinterpret_cast<const void *>(&PAddHigh), Cdecl(2), Kind::kPure, {},
                  0xffu, 2),
              GenAB}},
            &t);
    Row("the same with ReturnMask(0xff): SAME, the bits outside counted", v.kind == Verdict::kSame &&
                                                                              Has(t, "eax outside the mask 200"),
        t);
    v = Run({{Reg("writes_less", &W, reinterpret_cast<const void *>(&WLess), Cdecl(1), Kind::kStateful, Declared(),
                  0xffffffffu, 1),
              GenAB}},
            &t);
    Row("ours writes less: DIFFERENT at the address", v.kind == Verdict::kDifferent && Has(t, "byte 0x0040300c"), t);
    v = Run({{Reg("writes_more", &W, reinterpret_cast<const void *>(&WMore), Cdecl(1), Kind::kStateful, Declared(),
                  0xffffffffu, 1),
              GenAB}},
            &t);
    Row("ours writes more (in the declared memory): DIFFERENT at the address",
        v.kind == Verdict::kDifferent && Has(t, "the memory written differs") && Has(t, "byte 0x00403004"), t);
    v = Run({{Reg("ours_outside_same_value", &W, reinterpret_cast<const void *>(&WOursSameOutside), Cdecl(1),
                  Kind::kStateful, Declared(), 0u, 1),
              GenAB}},
            &t);
    Row("ours alone writes the same value outside the declared memory, in the domain: DIFFERENT",
        v.kind == Verdict::kDifferent && Has(t, "ours wrote outside the declared memory"), t);
    v = Run({{Reg("writes_wrong_byte", &W, reinterpret_cast<const void *>(&WWrongByte), Cdecl(1), Kind::kStateful,
                  Declared(), 0u, 1),
              GenAB}},
            &t);
    Row("ours writes one wrong byte: DIFFERENT at that byte", v.kind == Verdict::kDifferent &&
                                                                  Has(t, "byte 0x00403011"),
        t);
    v = Run({{Reg("ours_outside", &W, reinterpret_cast<const void *>(&WOutsideOurs), Cdecl(1), Kind::kStateful,
                  Declared(), 0u, 1),
              GenAB}},
            &t);
    Row("ours writes outside the declared memory, the original does not: DIFFERENT", v.kind == Verdict::kDifferent,
        t);
    v = Run({{Reg("both_outside", &WOutsideBoth, reinterpret_cast<const void *>(&WOutsideBothOurs), Cdecl(1),
                  Kind::kStateful, Declared(), 0u, 1),
              GenAB}},
            &t);
    Row("both write outside the declared memory, in the domain: INVALID (range)",
        v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range:"), t);
    g_inDomain = false;
    v = Run({{Reg("both_outside_domain", &WOutsideBoth, reinterpret_cast<const void *>(&WOutsideBothOurs), Cdecl(1),
                  Kind::kStateful, Declared(), 0u, 1),
              GenAB},
             {Reg("in_domain_too", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, {},
                  0xffffffffu, 2),
              GenAB}},
            &t);
    g_inDomain = true;
    Row("the same outside the domain: not invalid, counted (INCOMPLETE: nothing in the domain)",
        v.kind == Verdict::kIncomplete && Has(t, "writes outside the declared memory: original 200 call(s)") &&
            Has(t, "both_outside_domain: no compared call in the domain"),
        t);
    v = Run({{Reg("pure_same_value", &PSameValue, reinterpret_cast<const void *>(&PSameValueOurs), Cdecl(1),
                  Kind::kPure, {}, 0xffffffffu, 1),
              GenAB}},
            &t);
    Row("a pure registration, both write the same value: INVALID (range)",
        v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range:"), t);
    v = Run({{Reg("same_value_declared_page", &WSameInDeclaredPage,
                  reinterpret_cast<const void *>(&WSameInDeclaredPageOurs), Cdecl(1), Kind::kStateful, Declared(),
                  0u, 1),
              GenAB}},
            &t);
    Row("the same value written in a page that has declared memory: not seen (SAME), the page counted",
        v.kind == Verdict::kSame && Column(t, "same_value_declared_page", 11) == 200, t);
    v = Run({{Reg("ours_faults", &NoFault, reinterpret_cast<const void *>(&FOursFaults), Cdecl(1), Kind::kPure, {},
                  0xffffffffu, 1),
              GenAB}},
            &t);
    Row("ours faults, the original does not: DIFFERENT", v.kind == Verdict::kDifferent && Has(t, "different outcomes"),
        t);
    v = Run({{Reg("original_faults", &FOrig, reinterpret_cast<const void *>(&NoFaultOurs), Cdecl(1), Kind::kPure, {},
                  0xffffffffu, 1),
              GenAB}},
            &t);
    Row("the original faults, ours does not: DIFFERENT", v.kind == Verdict::kDifferent, t);
    v = Run({{Reg("both_fault", &FOrig, reinterpret_cast<const void *>(&FOursSame), Cdecl(1), Kind::kPure, {},
                  0xffffffffu, 2),
              GenAB}},
            &t);
    Row("both fault at the same place: counted apart (SAME)",
        v.kind == Verdict::kSame && Column(t, "both_fault", 7) == 4 && Column(t, "both_fault", 3) == 196, t);
    v = Run({{Reg("both_fault_elsewhere", &FOrig, reinterpret_cast<const void *>(&FOursElsewhere), Cdecl(1),
                  Kind::kPure, {}, 0xffffffffu, 2),
              GenAB}},
            &t);
    Row("both fault at different places: DIFFERENT", v.kind == Verdict::kDifferent &&
                                                         Has(t, "both fault, at different places"),
        t);
    v = Run({{Reg("bad_ebx", &PAdd, reinterpret_cast<const void *>(&BadEbx), Cdecl(2), Kind::kPure, {}, 0xffffffffu,
                  0),
              GenAB}},
            &t);
    Row("ours changes ebx: DIFFERENT", v.kind == Verdict::kDifferent && Has(t, "a register the callee must keep"), t);
    v = Run({{Reg("bad_stack", &SSub, reinterpret_cast<const void *>(&BadStack), Stdcall(2), Kind::kPure, {},
                  0xffffffffu, 0),
              GenAB}},
            &t);
    Row("ours leaves the stack as __cdecl for a __stdcall registration: DIFFERENT",
        v.kind == Verdict::kDifferent && Has(t, "esp after the call"), t);
    v = Run({{Reg("ours_stuck", &NoFault, reinterpret_cast<const void *>(&ForeverOn3), Cdecl(1), Kind::kPure, {},
                  0xffffffffu, 0),
              GenFew}},
            &t);
    Row("ours never returns: DIFFERENT (the time limit)", v.kind == Verdict::kDifferent && Has(t, "ours is stuck"), t);
    v = Run({{Reg("both_stuck", &Forever, reinterpret_cast<const void *>(&Forever), Cdecl(1), Kind::kPure, {},
                  0xffffffffu, 0),
              GenFew}},
            &t);
    Row("both never return: every input voided, INVALID", v.kind == Verdict::kInvalid, t);
    v = Run({{Reg("mark_never", &PAdd, reinterpret_cast<const void *>(&PAddMarks3), Cdecl(2), Kind::kPure, {},
                  0xffffffffu, 3),
              GenAB}},
            &t);
    Row("a mark never reached: INCOMPLETE, the mark named",
        v.kind == Verdict::kIncomplete && Has(t, "mark_never: marks not reached in a compared call: 2\n"), t);
    v = Run({{Reg("mark_in_fault", &FOrig, reinterpret_cast<const void *>(&FOursMarkInFault), Cdecl(1), Kind::kPure,
                  {}, 0xffffffffu, 3),
              GenAB}},
            &t);
    Row("a mark reached only in calls where both fault: INCOMPLETE",
        v.kind == Verdict::kIncomplete && Has(t, "2(only in calls not compared)"), t);
    g_inDomain = false;
    v = Run({{Reg("all_outside", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, {},
                  0xffffffffu, 2),
              GenAB}},
            &t);
    g_inDomain = true;
    Row("every input outside the domain: INCOMPLETE", v.kind == Verdict::kIncomplete &&
                                                          Has(t, "no compared call in the domain"),
        t);
    v = Run({{Reg("nothing", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, {}, 0xffffffffu,
                  2),
              GenNone}},
            &t);
    Row("nothing compared: INVALID", v.kind == Verdict::kInvalid && Has(v.line, "compared 0 times"), t);
    {
        TestOptions o;
        o.gameRanges = "{\"format\":1,\"final\":true}\n{\"functions\":[{\"switch\":\"game_range\",\"arg_min\":[-5,0],"
                       "\"arg_max\":[50,0],\"branches\":[1,1]},{\"switch\":\"other\",\"arg_min\":null}]}\n";
        v = Run({{Reg("game_range", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, {},
                      0xffffffffu, 2),
                  GenSmall}},
                &t, o);
        Row("the game's report has an argument outside what was generated: INCOMPLETE, the value printed",
            v.kind == Verdict::kIncomplete &&
                Has(t, "OUTSIDE THE GENERATED RANGE: argument 1 in the game -5 .. 50, generated 0 .. 99"),
            t);
    }
    {
        const Replaced *r = Reg("bad_bytes", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure,
                                {}, 0xffffffffu, 2);
        const_cast<Replaced *>(r)->expect[0] ^= 0xff;
        v = Run({{r, GenAB}}, &t);
        Row("a registration whose first bytes are not the code's: INVALID, nothing compared",
            v.kind == Verdict::kInvalid && Has(v.line, "first bytes") && Column(t, "bad_bytes", 2) == 0, t);
    }
    v = Run({{Reg("reserved_write", &WReserved, reinterpret_cast<const void *>(&WReservedOurs), Cdecl(1),
                  Kind::kStateful, Declared(), 0u, 1),
              GenAB}},
            &t);
    {
        MEMORY_BASIC_INFORMATION m{};
        VirtualQuery(reinterpret_cast<void *>(static_cast<std::uintptr_t>(g_reserved)), &m, sizeof(m));
        Row("a write into the reserved range faults in both sides (counted apart), nothing written there",
            v.kind == Verdict::kSame && Column(t, "reserved_write", 7) == 4 && m.State == MEM_RESERVE, t);
    }
    {
        TestOptions o;
        o.breakSentinel = true;
        v = Run({{Reg("sentinel", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, {},
                      0xffffffffu, 2),
                  GenAB}},
                &t, o);
        Row("a sentinel of the tool's state overwritten: INVALID", v.kind == Verdict::kInvalid &&
                                                                       Has(v.line, "sentinel"),
            t);
    }
    {
        TestOptions o;
        o.skipRestoreOnce = true;
        v = Run({{Reg("restore_skipped", &W, reinterpret_cast<const void *>(&WOurs), Cdecl(1), Kind::kStateful,
                      Declared(), 0u, 1),
                  GenAB}},
                &t, o);
        Row("a page not put back (a test switch): found after that call, INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "not put back"), t);
    }
    v = Run({{Reg("uncommitted", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, {},
                  0xffffffffu, 2),
              GenUncommitted}},
            &t);
    Row("a generator changes the image without committing it, a page nobody writes: INVALID",
        v.kind == Verdict::kInvalid && Has(v.line, "without committing it"), t);
    v = Run({{Reg("uncommitted_written", &W, reinterpret_cast<const void *>(&WOurs), Cdecl(1), Kind::kStateful,
                  Declared(), 0u, 1),
              GenUncommitted}},
            &t);
    Row("the same in a page the original writes (it would be put back unseen): INVALID",
        v.kind == Verdict::kInvalid && Has(v.line, "without committing it"), t);
    {
        TestOptions o;
        o.gameRanges = "{\"format\":1,\"final\":false}\n{\"functions\":[{\"switch\":\"game_range\",\"arg_min\":[0,0],"
                       "\"arg_max\":[1,0]}]}\n";
        v = Run({{Reg("not_final", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, {},
                      0xffffffffu, 2),
                  GenSmall}},
                &t, o);
        Row("a game's report not written at the game's end: INVALID", v.kind == Verdict::kInvalid, t);
    }
    v = Run({{Reg("this_bad_cleanup", &TOrig, reinterpret_cast<const void *>(&TBadRet), Thiscall(1), Kind::kPure, {},
                  0xffffffffu, 0),
              GenThis}},
            &t);
    Row("__thiscall, ours does not take its argument off the stack: DIFFERENT",
        v.kind == Verdict::kDifferent && Has(t, "esp after the call"), t);
    v = Run({{Reg("this_wrong_field", &TOrig, reinterpret_cast<const void *>(&TWrongThis), Thiscall(1), Kind::kPure,
                  {}, 0xffffffffu, 0),
              GenThis}},
            &t);
    Row("__thiscall, ours reads the wrong field of this: DIFFERENT", v.kind == Verdict::kDifferent &&
                                                                        Has(t, "eax differs"),
        t);
    v = Run({{Reg("bad_ebp", &PAdd, reinterpret_cast<const void *>(&BadEbp), Cdecl(2), Kind::kPure, {}, 0xffffffffu,
                  0),
              GenAB}},
            &t);
    Row("ours changes ebp: DIFFERENT", v.kind == Verdict::kDifferent && Has(t, "a register the callee must keep"), t);
    v = Run({{RegAt("import_same", imageCall, reinterpret_cast<const void *>(&ImportOurs), Cdecl(1), Kind::kPure, 1),
              GenAB}},
            &t);
    Row("both reach the same import: truncated, counted apart (SAME)",
        v.kind == Verdict::kSame && Column(t, "import_same", 8) == 4, t);
    v = Run({{RegAt("import_other", imageCall, reinterpret_cast<const void *>(&ImportOtherOurs), Cdecl(1),
                    Kind::kPure, 1),
              GenAB}},
            &t);
    Row("the two reach different imports: DIFFERENT", v.kind == Verdict::kDifferent &&
                                                          Has(t, "both reach an import, different ones"),
        t);
    std::printf("SELF-TEST: %s (%d of %d rows gave their result)\n", g_failed ? "FAILED" : "PASSED", g_rows - g_failed,
                g_rows);
    std::printf("RESULT: %s (%d failure(s))\n", g_failed ? "FAIL" : "PASS", g_failed);
    return g_failed ? 1 : 0;
}

} // namespace core::reimpl::offline
