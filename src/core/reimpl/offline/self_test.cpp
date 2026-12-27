// The offline comparison's own counter-examples (--self-test; no game's exe needed): every kind of fault the tool says
// it finds, each on fake functions of this program's own (written with the real calling conventions) and a small fake
// PE image of its own, put at a fixed base the parent reserved for it. Every row must give the result it names; the
// image must be as it was after every run.
#include "core/reimpl/offline/offline.h"

#include "core/platform/exe_identity.h"
#include "core/reimpl/offline/end_table.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace core::reimpl::offline {

namespace {

using u8 = std::uint8_t;
using u32 = std::uint32_t;

// The fake image: headers at 0x400000, code at +0x1000, the import table at +0x2000, data from +0x3000.
constexpr DWORD kBase = 0x400000, kSize = 0x20000;
constexpr DWORD kCode = kBase + 0x1000, kImports = kBase + 0x2000, kData = kBase + 0x3000;
// The import slots: fake.dll!alpha, fake.dll!beta (no size known: they end a call), fake.dll!_gamma@8 (its size in
// its name), then KERNEL32.dll!HeapAlloc and HeapFree (their sizes from the build's table).
constexpr DWORD kIat = kImports + 0x100, kIatGamma = kIat + 8, kIatAlloc = kImports + 0x110;
constexpr DWORD kImageBranch = kCode + 0x30; // image_branch (below)
constexpr DWORD kImageIndex = kCode + 0x60;  // image_index (below)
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
//   +0x1030 image_branch (__cdecl, 1), five straight runs:
//           +0x30 mov eax, [esp+4]; cmp eax, 100; jl +0x3f
//           +0x39 mov eax, 1; ret                           (100 and more)
//           +0x3f test eax, eax; jnz +0x46
//           +0x43 mov eax, [eax]; ret                       (0: reads address 0, a fault)
//           +0x46 mov eax, 2; ret
// conflicting: HeapFree is imported as "_HeapFree@8" (the table says 12 bytes).
std::vector<u8> FakeExe(bool conflicting = false)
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
        u32 va, vsize, raw, characteristics; // (code: execute and read; .rdata: read; .data: read and write)
    } secs[3] = {{".text", 0x1000, 0x200, 0x200, 0x60000020u},
                 {".rdata", 0x2000, 0x200, 0x400, 0x40000040u},
                 {".data", 0x3000, kSize - 0x3000, 0x600, 0xc0000040u}};
    for (int i = 0; i < 3; ++i) {
        const size_t s = o + 0xe0 + 40 * i;
        std::memcpy(&f[s], secs[i].name, std::strlen(secs[i].name));
        Put32(f, s + 8, secs[i].vsize);
        Put32(f, s + 12, secs[i].va);
        Put32(f, s + 16, 0x200);
        Put32(f, s + 20, secs[i].raw);
        Put32(f, s + 36, secs[i].characteristics);
    }
    const u8 add[] = {0x8b, 0x44, 0x24, 0x04, 0x03, 0x44, 0x24, 0x08, 0xc3};
    std::memcpy(&f[0x200], add, sizeof(add));
    u8 call[] = {0x8b, 0x44, 0x24, 0x04, 0x85, 0xc0, 0x75, 0x06, 0xff, 0x15, 0, 0, 0, 0, 0xc3};
    const u32 slot = kIat;
    std::memcpy(call + 10, &slot, 4);
    std::memcpy(&f[0x210], call, sizeof(call));
    const u8 branch[] = {0x8b, 0x44, 0x24, 0x04, 0x83, 0xf8, 0x64, 0x7c, 0x06, 0xb8, 0x01, 0x00, 0x00, 0x00,
                         0xc3, 0x85, 0xc0, 0x75, 0x03, 0x8b, 0x00, 0xc3, 0xb8, 0x02, 0x00, 0x00, 0x00, 0xc3};
    std::memcpy(&f[0x230], branch, sizeof(branch));
    // +0x1060 image_index (__cdecl, 1): mov eax, [esp+4]; lea eax, [eax+eax*2+1]; ret (3 x index + 1, any index).
    const u8 index[] = {0x8b, 0x44, 0x24, 0x04, 0x8d, 0x44, 0x40, 0x01, 0xc3};
    std::memcpy(&f[0x260], index, sizeof(index));
    // Its two call sites, never run: +0x1100 push 0; call image_index (the call at +0x1102); +0x1110 push 3; call
    // image_index (at +0x1112). +0x1120: call image_branch, whose address .rdata also holds (+0x21f0).
    const auto callAt = [&f](size_t at, DWORD target) {
        f[at] = 0xe8;
        Put32(f, at + 1, target - (kBase + static_cast<DWORD>(at) + 0x1000 - 0x200 + 5));
    };
    f[0x300] = 0x6a;
    f[0x301] = 0x00;
    callAt(0x302, kImageIndex);
    f[0x310] = 0x6a;
    f[0x311] = 0x03;
    callAt(0x312, kImageIndex);
    callAt(0x320, kImageBranch);
    // +0x1130 push 7; push 0; call image_add (at +0x1134), never run either.
    f[0x330] = 0x6a;
    f[0x331] = 0x07;
    f[0x332] = 0x6a;
    f[0x333] = 0x00;
    callAt(0x334, kCode);
    // .rdata: two descriptors (fake.dll: lookup +0x80, name +0x60, slots +0x100; KERNEL32.dll: lookup +0x90, name
    // +0x70, slots +0x110), then the names.
    const size_t r = 0x400;
    Put32(f, r + 0, 0x2080);
    Put32(f, r + 12, 0x2060);
    Put32(f, r + 16, 0x2100);
    Put32(f, r + 20, 0x2090);
    Put32(f, r + 32, 0x2070);
    Put32(f, r + 36, 0x2110);
    std::memcpy(&f[r + 0x60], "fake.dll", 8);
    std::memcpy(&f[r + 0x70], "KERNEL32.dll", 12);
    const u32 fake[] = {0x20a0, 0x20b0, 0x20c0}, kernel[] = {0x20d0, 0x20e0};
    for (int i = 0; i < 3; ++i) {
        Put32(f, r + 0x80 + 4 * i, fake[i]);
        Put32(f, r + 0x100 + 4 * i, fake[i]);
    }
    for (int i = 0; i < 2; ++i) {
        Put32(f, r + 0x90 + 4 * i, kernel[i]);
        Put32(f, r + 0x110 + 4 * i, kernel[i]);
    }
    std::memcpy(&f[r + 0xa2], "alpha", 5);
    std::memcpy(&f[r + 0xb2], "beta", 4);
    std::memcpy(&f[r + 0xc2], "_gamma@8", 8);
    std::memcpy(&f[r + 0xd2], "HeapAlloc", 9);
    Put32(f, r + 0x1f0, kImageBranch); // (image_branch's address as a value: a call through a pointer)
    if (conflicting) {
        std::memcpy(&f[r + 0xe2], "_HeapFree@8", 11);
    }
    else {
        std::memcpy(&f[r + 0xe2], "HeapFree", 8);
    }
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
// Returns in edx:eax: eax = a + b, edx = a - b.
extern "C" __attribute__((naked, noinline)) int __cdecl PEdx(int, int)
{
    asm volatile(".intel_syntax noprefix\n"
                 "mov eax, [esp+4]\n"
                 "mov edx, eax\n"
                 "add eax, [esp+8]\n"
                 "sub edx, [esp+8]\n"
                 "ret\n"
                 ".att_syntax prefix\n");
}
std::uint64_t __cdecl PEdxOurs(int a, int b)
{
    Branch(a & 1 ? 0 : 1);
    return EaxEdx(static_cast<u32>(a + b), static_cast<u32>(a - b));
}
std::uint64_t __cdecl PEdxWrong(int a, int b) // edx wrong for one value of a
{
    Branch(a & 1 ? 0 : 1);
    return EaxEdx(static_cast<u32>(a + b), static_cast<u32>(a - b) ^ (a == 7 ? 0x10000u : 0u));
}
// Leaves eax as it came when a is 0, else returns a + b.
extern "C" __attribute__((naked, noinline)) int __cdecl PPass(int, int)
{
    asm volatile(".intel_syntax noprefix\n"
                 "mov ecx, [esp+4]\n"
                 "test ecx, ecx\n"
                 "je 1f\n"
                 "mov eax, ecx\n"
                 "add eax, [esp+8]\n"
                 "1:\n"
                 "ret\n"
                 ".att_syntax prefix\n");
}
int __cdecl PPassOurs(int a, int b)
{
    Branch(a == 0 ? 0 : 1);
    return a == 0 ? static_cast<int>(EntryRegisters().eax) : a + b;
}
int __cdecl PPassConst(int a, int b) // a constant where the original leaves eax as it came
{
    Branch(a == 0 ? 0 : 1);
    return a == 0 ? static_cast<int>(0xa5a5a5a5u) : a + b;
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
// The memory for the larger tables (offline.h LargerBase): what a moved table's records would be written into.
constexpr DWORD kLargerData = LargerBase(kBase, kSize) + 0x2000;
volatile u32 *X()
{
    return reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kLargerData));
}
void __cdecl XW(int a)
{
    X()[a & 15] = static_cast<u32>(a);
}
void __cdecl XWOurs(int a)
{
    Branch(0);
    X()[a & 15] = static_cast<u32>(a);
}
void __cdecl XWWrong(int a)
{
    Branch(0);
    X()[a & 15] = static_cast<u32>(a) ^ (a == 4 ? 0x100u : 0u);
}
// A larger run without a game: two pages of the larger tables' memory stand for the records past the game's count
// (TestOptions::largerPast), and 64 bytes of the image after D()'s for the old place of a moved table (largerOld).
constexpr DWORD kLargerPast = LargerBase(kBase, kSize) + 0x10000, kLargerPastEnd = kLargerPast + 0x2000;
constexpr DWORD kOldPlace = kData + 0x40, kOldPlaceEnd = kOldPlace + 0x40;
volatile u32 *P()
{
    return reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kLargerPast));
}
// Reads a record past the count (no record number among its arguments: as a function that scans the table) and
// writes what it read into its declared memory: a page only read must not count as written.
void __cdecl PastRead(int a)
{
    D()[a & 15] = P()[a & 15] + static_cast<u32>(a);
}
void __cdecl PastReadOurs(int a)
{
    Branch(0);
    D()[a & 15] = P()[a & 15] + static_cast<u32>(a);
}
// Reads only what lies before the records past the count.
u32 __cdecl NearRead(int a)
{
    return X()[a & 15] + static_cast<u32>(a);
}
u32 __cdecl NearReadOurs(int a)
{
    Branch(0);
    return X()[a & 15] + static_cast<u32>(a);
}
// Writes the old place of a moved table (both sides alike).
void __cdecl OldW(int a)
{
    D()[16 + (a & 15)] = static_cast<u32>(a) | 0x1000u;
}
void __cdecl OldWOurs(int a)
{
    Branch(0);
    D()[16 + (a & 15)] = static_cast<u32>(a) | 0x1000u;
}
// W, and ours writes the old place of a moved table too.
void __cdecl WAndOld(int a)
{
    Branch(0);
    D()[a & 15] = static_cast<u32>(a);
    D()[16 + (a & 15)] = static_cast<u32>(a) | 0x1000u;
}
// A hook of a larger layout in front of image_add (offline.h LargerHook). Where the dword kHookFree is 0 it goes another
// way first: it writes kHookFree and the dword after it, as the hook that hands out a number when the game has none.
constexpr int kHookFree = 20;
int(__cdecl *o_hooked)(int, int) = nullptr;
long g_hookOther = 0, g_hookRuns = 0;
bool g_hookHolds = true;
long HookOther()
{
    return g_hookOther;
}
bool HooksHold(std::string *why)
{
    *why = "the test's hook was switched off";
    return g_hookHolds;
}
int __cdecl HookFeeds(int a, int b)
{
    if (D()[kHookFree] == 0) {
        D()[kHookFree] = 0x700u + static_cast<u32>(a & 7);
        D()[kHookFree + 1] = 1;
        ++g_hookOther;
    }
    return o_hooked(a, b);
}
int __cdecl HookFaults(int a, int b) // stops where the state has its dword 0
{
    if (D()[kHookFree] == 0) {
        *reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(8)) = 1;
    }
    return o_hooked(a, b);
}
int __cdecl HookLooksPast(int a, int b) // reads a record past the game's count itself
{
    return o_hooked(a, b) + static_cast<int>(P()[1] & 0);
}
int __cdecl HookDrifts(int a, int b) // what it does depends on how often it ran
{
    D()[kHookFree] = static_cast<u32>(++g_hookRuns);
    ++g_hookOther;
    return o_hooked(a, b);
}
int __cdecl HookDriftsInEax(int a, int b)
{
    ++g_hookOther;
    return o_hooked(a, b) + static_cast<int>(++g_hookRuns & 1);
}
int __cdecl ViaAdd(int a, int b)
{
    return reinterpret_cast<int(__cdecl *)(int, int)>(static_cast<std::uintptr_t>(kCode))(a, b);
}
int __cdecl ViaAddOurs(int a, int b)
{
    Branch(0);
    return reinterpret_cast<int(__cdecl *)(int, int)>(static_cast<std::uintptr_t>(kCode))(a, b);
}
int __cdecl ViaAddOnItsOwn(int a, int b) // the same result, the hook never reached
{
    Branch(0);
    return a + b;
}
// Stops in half the calls by itself, where the state has the hook's dword 0, and never reaches the hook.
int __cdecl StopsItself(int a, int b)
{
    if (D()[kHookFree] == 0) {
        *reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(8)) = 1;
    }
    return a + b;
}
int __cdecl StopsItselfOurs(int a, int b)
{
    Branch(0);
    return StopsItself(a, b);
}
LargerHook TestHook(int(__cdecl *detour)(int, int), bool needed = true)
{
    static const BYTE kBytes[8] = {0x8b, 0x44, 0x24, 0x04, 0x03, 0x44, 0x24, 0x08};
    return {"image_add", kCode, kBytes, reinterpret_cast<const void *>(detour), reinterpret_cast<void **>(&o_hooked),
            &HookOther, needed};
}
// Arguments 1 .. 9 with the hook's dword 0 in every second call (or never).
void HookStates(Feed &f, bool empty, bool asItIs)
{
    for (int i = 0; i < 60; ++i) {
        *f.At<u32>(kData + kHookFree * 4) = empty && i % 2 ? 0u : 5u;
        f.Commit(kData + kHookFree * 4, 4);
        Input in;
        in.args[0] = 1 + i % 9;
        in.args[1] = i;
        in.asItIs = asItIs;
        f.Compare(in);
    }
}
void GenHookEmpty(Feed &f)
{
    HookStates(f, true, false);
}
void GenHookNever(Feed &f)
{
    HookStates(f, false, false);
}
void GenHookAsItIs(Feed &f)
{
    HookStates(f, true, true);
}
// Heap objects (offline.h HeapObjects): a pointer at kHeapCell to 16 elements of 8 bytes (the count at kHeapCount),
// and four pointers from kHeapCells, of which cells 1 and 3 lead to packed objects of 8 bytes.
constexpr DWORD kHeapCell = kData + 0x6000, kHeapCount = kData + 0x6010, kHeapCells = kData + 0x6020;
DWORD HeapLayout(std::mt19937 &, int)
{
    return 16;
}
DWORD HeapPackedLayout(std::mt19937 &, int cell)
{
    return cell % 2;
}
void HeapFill(std::mt19937 &rng, int, unsigned char *at, DWORD count, DWORD each)
{
    for (DWORD k = 0; k + 4 <= count * each; k += 4) {
        const u32 v = rng();
        std::memcpy(at + k, &v, 4);
    }
}
volatile u32 *HeapElement(int k)
{
    const u32 p = *reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kHeapCell));
    return reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(p + 8u * static_cast<u32>(k)));
}
u32 __cdecl HRead(int k)
{
    return HeapElement(k & 15)[1];
}
u32 __cdecl HReadOurs(int k)
{
    Branch(0);
    return HeapElement(k & 15)[1];
}
u32 __cdecl HReadWrongField(int k)
{
    Branch(0);
    return HeapElement(k & 15)[0]; // +0 for +4
}
u32 __cdecl HReadPast(int k)
{
    return HeapElement(k % 24)[1]; // elements 16 .. 23 lie past the object
}
u32 __cdecl HReadPastOurs(int k)
{
    Branch(0);
    return HeapElement(k % 24)[1];
}
void __cdecl HWrite(int k)
{
    HeapElement(k & 15)[1] = static_cast<u32>(k);
}
void __cdecl HWriteOurs(int k)
{
    Branch(0);
    HeapElement(k & 15)[1] = static_cast<u32>(k);
}
// Reads the heap objects' memory without being given them: there is nothing there in its phase.
u32 __cdecl HUngiven(int k)
{
    return k & 1 ? *reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kHeapBase + 0xff8)) : 0u;
}
u32 __cdecl HUngivenOurs(int k)
{
    Branch(k & 1 ? 0 : 1);
    return k & 1 ? *reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kHeapBase + 0xff8)) : 0u;
}
u32 __cdecl HPacked(int k)
{
    const u32 p = reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kHeapCells))[k & 3];
    return p ? reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(p))[1] : 7u;
}
u32 __cdecl HPackedOurs(int k)
{
    const u32 p = reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kHeapCells))[k & 3];
    Branch(p ? 0 : 1);
    return p ? reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(p))[1] : 7u;
}
std::vector<HeapObjects> SelfTestHeap()
{
    return {{"h_one", kHeapCell, 0, 1, kHeapCount, 0, 8, 64, false, &HeapLayout, &HeapFill},
            {"h_packed", kHeapCells, 4, 4, 0, 0, 8, 1, true, &HeapPackedLayout, &HeapFill}};
}
HeapObjects SelfTestHeapFull() // two objects (cells 1 and 3), each half of the memory
{
    return {"h_full", kHeapCells, 4, 4, 0, 0, kHeapSize / 2, 1, false, &HeapPackedLayout, &HeapFill};
}
HeapObjects SelfTestHeapLarge() // one object, declared to be at most one element more than the memory
{
    return {"h_large", kHeapCell, 0, 1, kHeapCount, 0, 8, kHeapSize / 8 + 1, false, &HeapLayout, &HeapFill};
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
// Two whole pages of data, every byte of them written with the argument's low bits (never the 0 that is there).
constexpr DWORD kTwoPages = kData + 0x8000;
volatile u8 *TwoPages()
{
    return reinterpret_cast<volatile u8 *>(static_cast<std::uintptr_t>(kTwoPages));
}
void __cdecl WTwoPages(int a)
{
    for (DWORD i = 0; i < 0x2000; ++i) {
        TwoPages()[i] = static_cast<u8>((a & 15) + 1);
    }
}
void __cdecl WTwoPagesOurs(int a)
{
    Branch(0);
    WTwoPages(a);
}
void __cdecl WTwoPagesWrong(int a)
{
    Branch(0);
    WTwoPages(a);
    TwoPages()[0x1234] = static_cast<u8>((a & 15) + 2);
}
// Only the last byte of the first page and the first of the second.
void __cdecl WPageEdge(int a)
{
    TwoPages()[0xfff] = static_cast<u8>((a & 15) + 1);
    TwoPages()[0x1000] = static_cast<u8>((a & 15) + 1);
}
void __cdecl WPageEdgeOurs(int a)
{
    Branch(0);
    WPageEdge(a);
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


// --- an Effect callee: Show(id, p) changes a word nobody declares by id + p[0] (p[1] is not read). The once-only
// function writes its declared word, shows a + 1 with two ints on its stack, writes another declared word.
__attribute__((noinline)) int __cdecl Show(int id, const int *p)
{
    D()[200] = D()[200] + static_cast<u32>(id + p[0]) + 1;
    return 0;
}
using ShowFn = int(__cdecl *)(int, const int *);
volatile ShowFn g_show = &Show;
int g_showBuf[2]; // ours hands the same ints in from here
template <int kOwnBefore, int kOwnAfter, int kOver> int __cdecl EOrigAs(int a)
{
    D()[a & 7] = static_cast<u32>(a);
    if (kOwnBefore) {
        D()[300] = static_cast<u32>(a) + 9;
    }
    volatile int buf[2];
    buf[0] = a;
    buf[1] = 2;
    g_show(a + 1, const_cast<const int *>(buf));
    if (kOwnAfter) {
        D()[300] = static_cast<u32>(a) + 9;
    }
    if (kOver) {
        D()[200] = D()[200] + 1;
    }
    D()[8 + (a & 7)] = 5;
    return a;
}
template <int kOwnBefore, int kOwnAfter, int kOver, int kIdAdd, int kSecond, int kTimes> int __cdecl EOursAs(int a)
{
    Branch(0);
    D()[a & 7] = static_cast<u32>(a);
    if (kOwnBefore) {
        D()[300] = static_cast<u32>(a) + 9;
    }
    g_showBuf[0] = a;
    g_showBuf[1] = kSecond;
    for (int k = 0; k < kTimes; ++k) {
        g_show(a + 1 + kIdAdd, g_showBuf);
    }
    if (kOwnAfter) {
        D()[300] = static_cast<u32>(a) + 9;
    }
    if (kOver) {
        D()[200] = D()[200] + 1;
    }
    D()[8 + (a & 7)] = 5;
    return a;
}
int __cdecl EOrig(int a)
{
    return EOrigAs<0, 0, 0>(a);
}
int __cdecl EOrigOwnBefore(int a)
{
    return EOrigAs<1, 0, 0>(a);
}
int __cdecl EOrigOwnAfter(int a)
{
    return EOrigAs<0, 1, 0>(a);
}
int __cdecl EOrigOwnOver(int a)
{
    return EOrigAs<0, 0, 1>(a);
}
int __cdecl EOurs(int a)
{
    return EOursAs<0, 0, 0, 0, 2, 1>(a);
}
int __cdecl EOursOwnBefore(int a)
{
    return EOursAs<1, 0, 0, 0, 2, 1>(a);
}
int __cdecl EOursOwnAfter(int a)
{
    return EOursAs<0, 1, 0, 0, 2, 1>(a);
}
int __cdecl EOursOwnOver(int a)
{
    return EOursAs<0, 0, 1, 0, 2, 1>(a);
}
int __cdecl EOursOtherId(int a)
{
    return EOursAs<0, 0, 0, 1, 2, 1>(a);
}
int __cdecl EOursOtherBytes(int a) // the int the callee does not read
{
    return EOursAs<0, 0, 0, 0, 3, 1>(a);
}
int __cdecl EOursTwice(int a)
{
    return EOursAs<0, 0, 0, 0, 2, 2>(a);
}
using EFn = int(__cdecl *)(int);
volatile EFn g_eInner = &EOrig;

// --- an Effect callee that leaves the address of a local of its own in a global (StackAddress)
//
// LeaveShow(id) stores it in D()[410] (declared by nobody) or D()[15] (declared). Ours calls it with the stack deeper
// than the original does, so the number left differs and is the same local. What it stores besides that is a mode the
// caller sets: each side can be given its own.
enum LeaveMode {
    kLeaveLocal,    // the address of its local
    kLeaveNext,     // ... plus 1
    kLeaveConstant, // a number that is no address
    kLeaveArgument, // the address of its own argument: the same distance from its entry in both sides, not in its frame
    // (The program is linked high and everything below its image is reserved as no-access, so its stacks are above
    // 0x60000000 and the subtraction does not wrap.)
    kLeaveFar,       // an address the same distance below its entry in both sides, under the thread's stack
    kLeaveNothing,   // nothing (only the other words)
    kLeaveMeasure,   // nothing at all: only g_leaveEntry is set
    kLeaveTwo,       // the address of its local in D()[412] as well
    kLeaveUnaligned, // ... in the four bytes over the end of the first data page instead (kLeaveAcross)
    kLeaveBelow,     // an address a fixed distance below its entry, the same for LeaveShow2
    kLeaveShifted,   // the address of its local plus g_leaveShift
};
constexpr DWORD kLeaveAcross = kData + 0xffe;
volatile int g_leaveMode = kLeaveLocal, g_leaveWhere = 410;
volatile u32 g_leaveEntry = 0, g_leaveShift = 0; // the address of the last call's argument (measured); an offset
// What ours makes different besides: 7 D()[409] and D()[411], 8 D()[411] alone, 9 a word of another page alone.
volatile u32 g_leaveOther = 0;
__attribute__((noinline)) int __cdecl LeaveShow(int id)
{
    volatile int local[4];
    local[0] = id;
    const u32 at = static_cast<u32>(reinterpret_cast<std::uintptr_t>(&local[0]));
    const u32 argument = static_cast<u32>(reinterpret_cast<std::uintptr_t>(&id));
    g_leaveEntry = argument;
    if (g_leaveMode == kLeaveMeasure) {
        return local[0];
    }
    if (g_leaveMode == kLeaveUnaligned) {
        std::memcpy(reinterpret_cast<void *>(static_cast<std::uintptr_t>(kLeaveAcross)), &at, 4);
    }
    else if (g_leaveMode != kLeaveNothing) {
        if (g_leaveMode == kLeaveTwo) {
            D()[412] = at;
        }
        D()[g_leaveWhere] = g_leaveMode == kLeaveLocal || g_leaveMode == kLeaveTwo ? at
                            : g_leaveMode == kLeaveShifted  ? at + g_leaveShift
                            : g_leaveMode == kLeaveBelow    ? argument - 40
                            : g_leaveMode == kLeaveNext     ? at + 1
                            : g_leaveMode == kLeaveConstant ? 0x1234u
                            : g_leaveMode == kLeaveArgument ? argument
                                                            : argument - 0x10000000u;
    }
    D()[409] = static_cast<u32>(id) + (g_leaveOther == 7 ? 7 : 0);
    D()[411] = static_cast<u32>(id) + (g_leaveOther == 7 || g_leaveOther == 8 ? 7 : 0);
    *reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kOtherPage)) =
        static_cast<u32>(id) + (g_leaveOther == 9 ? 9 : 0);
    return local[0];
}
__attribute__((noinline)) int __cdecl LeaveShow2(int id) // the same from another Effect callee
{
    volatile int local[4];
    local[0] = id + 1;
    D()[410] = g_leaveMode == kLeaveBelow ? static_cast<u32>(reinterpret_cast<std::uintptr_t>(&id)) - 40
                                          : static_cast<u32>(reinterpret_cast<std::uintptr_t>(&local[0]));
    if (g_leaveMode == kLeaveBelow) { // the other words as LeaveShow writes them: only the dword can differ
        D()[409] = static_cast<u32>(id);
        D()[411] = static_cast<u32>(id);
        *reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kOtherPage)) = static_cast<u32>(id);
    }
    return local[0];
}
using LeaveFn = int(__cdecl *)(int);
volatile LeaveFn g_leaveShow = &LeaveShow, g_leaveShow2 = &LeaveShow2;
// An Effect callee that calls another one, which leaves the address.
__attribute__((noinline)) int __cdecl LeaveOuter(int id)
{
    return g_leaveShow(id) + 1;
}
// Not an Effect callee: calls one (a function of the exe between the compared function and the Effect callee).
__attribute__((noinline)) int __cdecl LeaveBetween(int id)
{
    return g_leaveShow(id) + 2;
}
// Calls the Effect callee with the stack deeper than its caller would.
__attribute__((noinline)) int __cdecl LeaveDeeper(int id)
{
    volatile u8 pad[200];
    pad[id & 63] = 1;
    return g_leaveShow(id) + pad[id & 63];
}
// An Effect callee that leaves without its return.
void *g_leaveJump[5];
__attribute__((noinline)) int __cdecl LeaveEscape(int id)
{
    D()[409] = static_cast<u32>(id);
    __builtin_longjmp(g_leaveJump, 1);
}
volatile LeaveFn g_leaveOuter = &LeaveOuter, g_leaveBetween = &LeaveBetween, g_leaveEscape = &LeaveEscape;
__attribute__((noinline)) int __cdecl LeaveEscapeBody(int a)
{
    if (__builtin_setjmp(g_leaveJump) == 0) {
        g_leaveEscape(a);
    }
    D()[0] = 1;
    return 0;
}
int __cdecl LeaveEscapeOrig(int a)
{
    return LeaveEscapeBody(a);
}
int __cdecl LeaveEscapeOurs(int a)
{
    Branch(0);
    return LeaveEscapeBody(a);
}
// How much deeper LeaveDeeper enters LeaveShow than a direct call does.
u32 LeaveDepth()
{
    g_leaveMode = kLeaveMeasure;
    g_leaveShow(0);
    const u32 direct = g_leaveEntry;
    LeaveDeeper(0);
    return direct - g_leaveEntry;
}
// Not an Effect callee: leaves the address of its local in D()[15], which the caller declares.
__attribute__((noinline)) int __cdecl LeaveOwn(int id)
{
    volatile int local[4];
    local[0] = id + 2;
    D()[15] = static_cast<u32>(reinterpret_cast<std::uintptr_t>(&local[0]));
    return local[0];
}
volatile LeaveFn g_leaveOwn = &LeaveOwn;
// kOwn: 1 the function calls LeaveOwn first; 2 it changes the dword the callee left by 4; 3 it calls LeaveShow2, not
// LeaveShow; 4 it calls LeaveShow a second time, which leaves nothing; 5 the same, the second one deeper; 6 it calls
// LeaveOuter; 7 it reads address 0x20 afterwards for an odd a; 8 LeaveShow for an even a, LeaveOwn for an odd one (the
// first input, 0, enters the callee: what a later call without it finds left is this function's own, not an earlier
// test's); 9 it calls LeaveBetween; 10 it changes the dword by -1.
template <int kMode, int kOther, int kWhere, int kOwn> int __cdecl LeaveBody(int a)
{
    D()[a & 7] = static_cast<u32>(a);
    g_leaveMode = kMode;
    g_leaveOther = kOther;
    g_leaveWhere = kWhere;
    if (kOwn == 1) {
        g_leaveOwn(a);
    }
    if (kOwn == 3) {
        g_leaveShow2(a + 1);
    }
    else if (kOwn == 6) {
        g_leaveOuter(a + 1);
    }
    else if (kOwn == 9) {
        g_leaveBetween(a + 1);
    }
    else if (kOwn == 8 && (a & 1)) {
        g_leaveOwn(a);
    }
    else {
        g_leaveShow(a + 1);
    }
    if (kOwn == 2) {
        D()[kWhere] = D()[kWhere] + 4;
    }
    if (kOwn == 10) {
        D()[kWhere] = D()[kWhere] - 1;
    }
    if (kOwn == 4 || kOwn == 5) {
        g_leaveMode = kLeaveNothing;
        if (kOwn == 4) {
            g_leaveShow(a + 1);
        }
        else {
            LeaveDeeper(a + 1);
        }
    }
    if (kOwn == 7 && (a & 1)) {
        a += *reinterpret_cast<volatile int *>(static_cast<std::uintptr_t>(0x20));
    }
    return a;
}
template <int kMode, int kOther, int kWhere, int kOwn> __attribute__((noinline)) int __cdecl LeaveInner(int a)
{
    return LeaveBody<kMode, kOther, kWhere, kOwn>(a);
}
template <int kMode, int kOther, int kWhere, int kOwn> int __cdecl LeaveOrig(int a)
{
    return LeaveInner<kMode, kOther, kWhere, kOwn>(a);
}
template <int kMode, int kOther, int kWhere, int kOwn> int __cdecl LeaveOurs(int a)
{
    Branch(0);
    volatile u8 deeper[400];
    deeper[a & 63] = 1;
    return LeaveInner<kMode, kOther, kWhere, kOwn>(a) + deeper[a & 63] - 1;
}
int __cdecl EOuter(int a)
{
    return g_eInner(a) + 1;
}
int __cdecl EOuterOurs(int a)
{
    Branch(0);
    return g_eInner(a) + 1;
}

// --- the calls a function makes: a callee that is still the original (inner), entered through its address

__attribute__((noinline)) int __cdecl Inner(int a, int b)
{
    volatile int x = a * 3 + b;
    return x;
}
using InnerFn = int(__cdecl *)(int, int);
volatile InnerFn g_inner = &Inner;
int __cdecl OuterOrig(int a)
{
    int r = g_inner(a, 1);
    r += g_inner(a, 2);
    return r;
}
int __cdecl OuterOurs(int a)
{
    Branch(0);
    int r = g_inner(a, 1);
    r += g_inner(a, 2);
    return r;
}
// The same result with one more call (its result not used), with the two calls in the other order, and with other
// arguments (3a + 0 + 3a + 3 is 3a + 1 + 3a + 2).
int __cdecl OuterOursExtraCall(int a)
{
    Branch(0);
    int r = g_inner(a, 1);
    r += g_inner(a, 2);
    if (a == 7) {
        g_inner(a, 9);
    }
    return r;
}
int __cdecl OuterOursSwapped(int a)
{
    Branch(0);
    const int second = g_inner(a, 2);
    return g_inner(a, 1) + second;
}
int __cdecl OuterOursOtherArgs(int a)
{
    Branch(0);
    int r = g_inner(a, 0);
    r += g_inner(a, 3);
    return r;
}
int g_innerCalls = 2;
int __cdecl OuterMany(int a)
{
    int r = 0;
    for (int i = 0; i < g_innerCalls; ++i) {
        r += g_inner(a, i);
    }
    return r;
}
int __cdecl OuterManyOurs(int a)
{
    Branch(0);
    return OuterMany(a);
}
// The same result, but the call numbered g_lateCall (from 0) given b + 1 and its result one less: only the record of
// the calls can tell, and only at that entry.
int g_lateCall = 4500;
int __cdecl OuterManyOursLate(int a)
{
    Branch(0);
    int r = 0;
    for (int i = 0; i < g_innerCalls; ++i) {
        r += i == g_lateCall ? g_inner(a, i + 1) - 1 : g_inner(a, i);
    }
    return r;
}
int __cdecl OuterNoCall(int a)
{
    return a;
}
int __cdecl OuterNoCallOurs(int a)
{
    Branch(0);
    return a;
}
// The callee in the image (image_add): its entry patch is in the image, where putting the image back can lose it.
volatile InnerFn g_imageAdd = reinterpret_cast<InnerFn>(static_cast<std::uintptr_t>(kCode));
int __cdecl OuterImage(int a)
{
    return g_imageAdd(a, 1);
}
int __cdecl OuterImageOurs(int a)
{
    Branch(0);
    return g_imageAdd(a, 1);
}
// A callee that is a registration itself (its original InnerR; ours right, ours wrong for 5, ours with marks of its own).
__attribute__((noinline)) int __cdecl InnerR(int a, int b)
{
    volatile int x = a * 5 + b;
    return x;
}
__attribute__((noinline)) int __cdecl InnerROurs(int a, int b)
{
    volatile int x = a * 5 + b;
    return x;
}
__attribute__((noinline)) int __cdecl InnerROursWrong(int a, int b)
{
    volatile int x = a * 5 + b + (a == 5 ? 1 : 0);
    return x;
}
__attribute__((noinline)) int __cdecl InnerROursMarks(int a, int b)
{
    Branch(1);
    Branch(2);
    volatile int x = a * 5 + b;
    return x;
}
volatile InnerFn g_innerR = &InnerR;
int __cdecl OuterR(int a)
{
    return g_innerR(a, 1) + 1;
}
int __cdecl OuterROurs(int a)
{
    Branch(0);
    return g_innerR(a, 1) + 1;
}
// Deliberately wrong ones for the try-outs: on every input; the same without the callee; without it below 40 only.
int __cdecl TryWrong(int a)
{
    return g_innerR(a, 1) + 2;
}
int __cdecl TryWrongNoCall(int a)
{
    return a * 5 + 3;
}
int __cdecl TryWrongLateCall(int a)
{
    return a < 40 ? a * 5 + 3 : g_innerR(a, 1) + 2;
}
int __cdecl TryWrongAt4(int a)
{
    return a == 4 ? 99 : a;
}
int __cdecl TryFaults(int a)
{
    return a + *reinterpret_cast<volatile int *>(static_cast<std::uintptr_t>(0x10));
}

// --- imports a call goes on from

using Gamma = int(__stdcall *)(int, int);
using AllocFn = void *(__stdcall *)(void *, DWORD, DWORD);
Gamma GammaSlot()
{
    return reinterpret_cast<Gamma>(*reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kIatGamma)));
}
AllocFn AllocSlot()
{
    return reinterpret_cast<AllocFn>(*reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kIatAlloc)));
}
int __cdecl UsesGamma(int a)
{
    return a + GammaSlot()(a, 5);
}
int __cdecl UsesGammaOurs(int a)
{
    Branch(0);
    return a + GammaSlot()(a, 5);
}
int __cdecl UsesGammaOtherArg(int a)
{
    Branch(0);
    return a + GammaSlot()(a, a == 6 ? 4 : 5);
}
int __cdecl Allocates(int a)
{
    volatile int *p = static_cast<volatile int *>(AllocSlot()(nullptr, 0, 32));
    p[0] = a;
    return static_cast<int>(reinterpret_cast<std::uintptr_t>(p));
}
int __cdecl AllocatesOurs(int a)
{
    Branch(0);
    volatile int *p = static_cast<volatile int *>(AllocSlot()(nullptr, 0, 32));
    p[0] = a;
    return static_cast<int>(reinterpret_cast<std::uintptr_t>(p));
}
int __cdecl AllocatesWrong(int a)
{
    Branch(0);
    volatile int *p = static_cast<volatile int *>(AllocSlot()(nullptr, 0, 32));
    p[0] = a + (a == 3 ? 1 : 0);
    return static_cast<int>(reinterpret_cast<std::uintptr_t>(p));
}
// --- a callee that is given the addresses of its caller's own locals (BufferArg)

// How the callee is written, and what the caller hands in and does with it.
enum FrameCallee {
    kFrameWrites, // both cells written, then read
    kFrameReads,  // the first cell read before it is written (its result does not depend on it)
    kFrameLooks,  // neither cell touched: for addresses that must not be written to
};
enum FrameCaller {
    kFrameTwo,       // two locals
    kFrameOne,       // the same local twice
    kFrameSwapped,   // the two the other way round, the result made of both
    kFrameOther,     // two locals, the first with something else in it before
    kFrameUsed,      // two locals, the result made of both (the original of kFrameSwapped)
    kFrameSlot,      // the first is the caller's own argument slot
    kFrameReturn,    // the first is where the caller's return address is
    kFrameAbove,     // the first is right above the caller's argument slots
    kFrameBelow,     // the first is below the stack pointer
    kFrameStraddle,  // the first begins in the last argument slot and ends above it
    kFrameStatic,    // the first is no address on the stack
    kFrameKind,      // two locals, and another plain argument
    kFrameThis,      // two locals, and another this (a __thiscall callee)
    kFramePartial,   // the second begins inside the first
    kFrameAlloc,     // two locals, then an allocation whose address is not used
};
using FrameFn = int(__cdecl *)(int, volatile u32 *, volatile u32 *);
template <int kCallee> int FrameCalleeBody(int a, volatile u32 *x, volatile u32 *y)
{
    if (kCallee == kFrameLooks) {
        return a * 3;
    }
    if (kCallee == kFrameReads) {
        volatile u32 before = *x;
        (void)before;
    }
    *x = 0;
    *y = 0;
    *x = *x + static_cast<u32>(a) * 3u + 1u;
    *y = *y + static_cast<u32>(a) * 5u + 2u;
    return a * 3;
}
template <int kCallee> __attribute__((noinline)) int __cdecl FrameCalleeOrig(int a, volatile u32 *x, volatile u32 *y)
{
    return FrameCalleeBody<kCallee>(a, x, y);
}
template <int kCallee> __attribute__((noinline)) int __cdecl FrameCalleeOurs(int a, volatile u32 *x, volatile u32 *y)
{
    Branch(0);
    return FrameCalleeBody<kCallee>(a, x, y);
}
template <int kCallee> volatile FrameFn g_frameCallee = &FrameCalleeOrig<kCallee>;
// The same as a __thiscall callee.
__attribute__((noinline)) int __thiscall FrameThisOrig(void *self, int a, volatile u32 *x, volatile u32 *y)
{
    (void)self;
    return FrameCalleeBody<kFrameWrites>(a, x, y);
}
__attribute__((noinline)) int __thiscall FrameThisOurs(void *self, int a, volatile u32 *x, volatile u32 *y)
{
    (void)self;
    Branch(0);
    return FrameCalleeBody<kFrameWrites>(a, x, y);
}
using FrameThisFn = int(__thiscall *)(void *, int, volatile u32 *, volatile u32 *);
volatile FrameThisFn g_frameThis = &FrameThisOrig;
constexpr int kFrameByThis = 3; // as kCallee of a caller: the __thiscall one
template <int kCallee> int EnterFrameCallee(int self, int a, volatile u32 *x, volatile u32 *y)
{
    if constexpr (kCallee == kFrameByThis) {
        return g_frameThis(reinterpret_cast<void *>(static_cast<std::uintptr_t>(self)), a, x, y);
    }
    else {
        return g_frameCallee<kCallee>(a, x, y);
    }
}
volatile u32 g_frameStatic = 0;
// kDeep: more of the frame below the locals, so that they lie elsewhere than in the other side.
template <int kCallee, int kCaller, int kDeep> int FrameCallerBody(volatile u32 *slot, int a)
{
    volatile u32 cells[kDeep + 2];
    volatile u32 *x = &cells[0], *y = &cells[1];
    *x = kCaller == kFrameOther ? 6u : 5u;
    *y = 7u;
    if (kCaller == kFrameOne) {
        y = x;
    }
    if (kCaller == kFrameSwapped) {
        std::swap(x, y);
    }
    const u32 at = static_cast<u32>(reinterpret_cast<std::uintptr_t>(slot));
    const u32 first = kCaller == kFrameSlot       ? at
                      : kCaller == kFrameReturn   ? at - 4
                      : kCaller == kFrameAbove    ? at + 4
                      : kCaller == kFrameBelow    ? at - 0x1000
                      : kCaller == kFrameStraddle ? at + 2
                                                  : 0;
    if (first) {
        x = reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(first));
    }
    if (kCaller == kFrameStatic) {
        x = &g_frameStatic;
    }
    if (kCaller == kFramePartial) {
        y = reinterpret_cast<volatile u32 *>(reinterpret_cast<std::uintptr_t>(x) + 2);
    }
    const int r = EnterFrameCallee<kCallee>(kCaller == kFrameThis ? 0x2000 : 0x1000, a + (kCaller == kFrameKind ? 1 : 0),
                                            x, y);
    if (kCaller == kFrameAlloc) {
        AllocSlot()(nullptr, 0, 32);
    }
    if (kCaller == kFrameUsed || kCaller == kFrameSwapped) {
        return static_cast<int>(cells[0] + 1000u * cells[1]);
    }
    return kCaller == kFrameKind ? a : r - a * 2;
}
template <int kCallee, int kCaller> __attribute__((noinline)) int __cdecl FrameCallerOrig(int a)
{
    return FrameCallerBody<kCallee, kCaller, 0>(reinterpret_cast<volatile u32 *>(__builtin_dwarf_cfa()), a);
}
template <int kCallee, int kCaller> __attribute__((noinline)) int __cdecl FrameCallerOurs(int a)
{
    Branch(0);
    return FrameCallerBody<kCallee, kCaller, 60>(reinterpret_cast<volatile u32 *>(__builtin_dwarf_cfa()), a);
}

// A callee given a list and its number of entries (BufferArg::countArg): it returns the number alone, so that only
// the record of the entry can tell what the list held.
enum FrameList {
    kListSame,
    kListLast,  // something else in the last entry
    kListPast,  // something else right after the last entry
    kListMore,  // another number of entries, the result the same
    kListNone,  // no entries
};
__attribute__((noinline)) int __cdecl FrameListOrig(volatile u32 *list, int n)
{
    (void)list;
    return n;
}
__attribute__((noinline)) int __cdecl FrameListOurs(volatile u32 *list, int n)
{
    Branch(0);
    (void)list;
    return n;
}
using FrameListFn = int(__cdecl *)(volatile u32 *, int);
volatile FrameListFn g_frameList = &FrameListOrig;
template <int kKind, int kDeep> int FrameListBody(int a)
{
    volatile u32 cells[kDeep + 3];
    cells[0] = 5u;
    cells[1] = kKind == kListLast ? 6u : 7u;
    cells[2] = kKind == kListPast ? 8u : 9u;
    const int n = kKind == kListNone ? 0 : kKind == kListMore ? 3 : 2;
    return g_frameList(&cells[0], n) - n + a;
}
template <int kKind> __attribute__((noinline)) int __cdecl FrameListCallerOrig(int a)
{
    return FrameListBody<kKind, 0>(a);
}
template <int kKind> __attribute__((noinline)) int __cdecl FrameListCallerOurs(int a)
{
    Branch(0);
    return FrameListBody<kKind, 60>(a);
}

// The entry from inside another function, whose locals they are: only where that one's frame lies differs.
__attribute__((noinline)) int __cdecl FrameMiddle(int a)
{
    volatile u32 cells[2] = {5u, 7u};
    return g_frameCallee<kFrameWrites>(a, &cells[0], &cells[1]);
}
int __cdecl FrameNestOrig(int a)
{
    return FrameMiddle(a) + 1;
}
int __cdecl FrameNestOurs(int a)
{
    Branch(0);
    volatile u8 deeper[400];
    deeper[a & 63] = 1;
    return FrameMiddle(a) + deeper[a & 63];
}

// The callee's this a copy of 12 bytes among its caller's locals, and a second local for it to write. What is in the
// copy does not change the result: only the record tells.
enum ObjectCaller {
    kObjectCopy,
    kObjectStart,  // something else in its first byte
    kObjectMiddle, // ... in its second dword
    kObjectEnd,    // ... in its last byte
    kObjectPast,   // ... in the byte right after it
    kObjectStatic, // no address on the stack
    kObjectAbove,  // right above the caller's argument slots
    kObjectBelow,  // below the stack pointer
    kObjectShared, // the second local inside the copy
    kObjectKind,   // another plain argument
    kObjectNumber, // another number that is no address
    kObjectCell,   // something else in the second local
    kObjectReturn, // where the caller's return address is, its end past the frame
    kObjectPlace,  // a copy at a place that is the same in both sides
    kObjectPlaceEnd, // ... something else in its last byte
};
__attribute__((noinline)) int __thiscall ObjectCalleeOrig(void *self, int a, volatile u32 *x)
{
    (void)self;
    *x = 0;
    return a * 3 + static_cast<int>(*x);
}
__attribute__((noinline)) int __thiscall ObjectCalleeOurs(void *self, int a, volatile u32 *x)
{
    (void)self;
    Branch(0);
    *x = 0;
    return a * 3 + static_cast<int>(*x);
}
using ObjectFn = int(__thiscall *)(void *, int, volatile u32 *);
volatile ObjectFn g_objectCallee = &ObjectCalleeOrig;
volatile u32 g_objectStatic[3] = {5u, 6u, 8u};
template <int kCaller, int kDeep> int ObjectCallerBody(volatile u32 *slot, int a)
{
    volatile u32 cells[kDeep + 5];
    cells[0] = kCaller == kObjectStart ? 4u : 5u;
    cells[1] = kCaller == kObjectMiddle ? 7u : 6u;
    cells[2] = kCaller == kObjectEnd ? 0x01000008u : 8u;
    cells[3] = kCaller == kObjectPast ? 10u : 9u;
    cells[4] = kCaller == kObjectCell ? 8u : 7u;
    const u32 at = static_cast<u32>(reinterpret_cast<std::uintptr_t>(slot));
    const u32 copy = static_cast<u32>(reinterpret_cast<std::uintptr_t>(&cells[0]));
    const u32 self = kCaller == kObjectStatic   ? static_cast<u32>(reinterpret_cast<std::uintptr_t>(&g_objectStatic[0]))
                     : kCaller == kObjectAbove  ? at + 4
                     : kCaller == kObjectBelow  ? at - 0x1000
                     : kCaller == kObjectReturn ? at - 8
                     : kCaller == kObjectNumber ? 0x1000u + (kDeep ? 0x1000u : 0u)
                     : kCaller == kObjectPlace || kCaller == kObjectPlaceEnd ? at - 0x80
                                                                             : copy;
    if (kCaller == kObjectPlace || kCaller == kObjectPlaceEnd) {
        if (self < copy + 20 || self + 12 > copy + sizeof(cells)) {
            return kDeep; // (the place is not among the locals: the row must not pass)
        }
        volatile u32 *const place = reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(self));
        place[0] = 5u;
        place[1] = 6u;
        place[2] = kCaller == kObjectPlaceEnd ? 0x01000008u : 8u;
    }
    const int r = g_objectCallee(reinterpret_cast<void *>(static_cast<std::uintptr_t>(self)),
                                 a + (kCaller == kObjectKind ? 1 : 0), &cells[kCaller == kObjectShared ? 1 : 4]);
    return kCaller == kObjectKind ? a : r - a * 2;
}
// The original with as much on its stack as ours.
template <int kCaller> __attribute__((noinline)) int __cdecl ObjectCallerDeep(int a)
{
    return ObjectCallerBody<kCaller, 60>(reinterpret_cast<volatile u32 *>(__builtin_dwarf_cfa()), a);
}
// The entry from inside another function, among whose locals the copy is.
__attribute__((noinline)) int __cdecl ObjectMiddle(int a)
{
    volatile u32 cells[4] = {5u, 6u, 8u, 7u};
    return g_objectCallee(const_cast<u32 *>(&cells[0]), a, &cells[3]);
}
int __cdecl ObjectNestOrig(int a)
{
    return ObjectMiddle(a) + 1;
}
int __cdecl ObjectNestOurs(int a)
{
    Branch(0);
    volatile u8 deeper[400];
    deeper[a & 63] = 1;
    return ObjectMiddle(a) + deeper[a & 63];
}
template <int kCaller> __attribute__((noinline)) int __cdecl ObjectCallerOrig(int a)
{
    return ObjectCallerBody<kCaller, 0>(reinterpret_cast<volatile u32 *>(__builtin_dwarf_cfa()), a);
}
template <int kCaller> __attribute__((noinline)) int __cdecl ObjectCallerOurs(int a)
{
    Branch(0);
    return ObjectCallerBody<kCaller, 60>(reinterpret_cast<volatile u32 *>(__builtin_dwarf_cfa()), a);
}

// Writes into the memory after the image where nobody was handed a block.
void __cdecl WArena(int a)
{
    *reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(ArenaBase(kBase, kSize) + kArenaScratch + 0x8000)) =
        static_cast<u32>(a);
}
void __cdecl WArenaOurs(int a)
{
    Branch(0);
    WArena(a);
}

// --- a pointer argument: the function writes where its first argument points

void __cdecl Fills(int *out, int b)
{
    out[0] = b * 2;
    out[1] = b + 1;
}
void __cdecl FillsOurs(int *out, int b)
{
    Branch(0);
    out[0] = b * 2;
    out[1] = b + 1;
}
void __cdecl FillsWrong(int *out, int b)
{
    Branch(0);
    out[0] = b * 2;
    out[1] = b + (b == 9 ? 2 : 1);
}

// Two whole pages where the first argument points, and two whole pages of a block it allocates (g_blockBytes of them).
void __cdecl FillsPages(int *out, int b)
{
    std::memset(out, (b & 15) + 1, 0x2000);
}
void __cdecl FillsPagesOurs(int *out, int b)
{
    Branch(0);
    std::memset(out, (b & 15) + 1, 0x2000);
}
u32 g_blockBytes = 0x2000;
int __cdecl AllocatesPages(int b)
{
    void *const p = AllocSlot()(nullptr, 0, g_blockBytes);
    std::memset(p, (b & 15) + 1, 0x2000);
    return b;
}
int __cdecl AllocatesPagesOurs(int b)
{
    Branch(0);
    return AllocatesPages(b);
}

// --- the edges: just past the image's end, the tool's own memory, a far argument

void __cdecl WPastEnd(int a)
{
    if (a == 0) {
        *reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(kBase + kSize)) = 1;
    }
}
void __cdecl WPastEndOurs(int a)
{
    Branch(0);
    WPastEnd(a);
}
void __cdecl WToolState(int a)
{
    if (a == 3) {
        *reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(ToolStateForTest())) = 7;
    }
}
void __cdecl WToolStateOurs(int a)
{
    Branch(0);
    WToolState(a);
}
// A slow original (about two thirds of the self-test's time limit) and ours a little over the limit.
int Spin(DWORD ms, int a)
{
    const DWORD until = GetTickCount() + ms;
    volatile int x = a;
    while (static_cast<int>(GetTickCount() - until) < 0) {
        x = x + 1;
    }
    return a;
}
int __cdecl Slow(int a)
{
    return Spin(200, a);
}
int __cdecl SlowerOurs(int a)
{
    Branch(0);
    return Spin(380, a);
}
int __cdecl FarProbe(int a)
{
    return a > 100000 || a < -100000 ? ReadAt(0x20) : a;
}
int __cdecl FarProbeOurs(int a)
{
    if (a > 100000 || a < -100000) {
        return ReadAt(0x20);
    }
    Branch(0);
    return a;
}
// Ours wrong only for one value (one past a game's largest value in the rows below).
int __cdecl PAddWrongAt51(int a, int b)
{
    Branch(a & 1 ? 0 : 1);
    return a + b + (a == 51 ? 1 : 0);
}
// A write where a number held in memory says: D()[40] is the slot (0 .. 15 lies in the declared 64 bytes); a number
// out of that range writes outside them. Ours the same; ours wrong writes another value there when it is out of range.
void __cdecl WSlot(int a)
{
    D()[D()[40] & 0xff] = static_cast<u32>(a);
}
void __cdecl WSlotOurs(int a)
{
    Branch(0);
    D()[D()[40] & 0xff] = static_cast<u32>(a);
}
// A write where the argument says: 0 .. 15 in the declared 64 bytes, -1 (255) outside them.
void __cdecl WArgSlot(int a)
{
    D()[a & 0xff] = 1;
}
void __cdecl WArgSlotOurs(int a)
{
    Branch(0);
    D()[a & 0xff] = 1;
}
void __cdecl WSlotWrongOutside(int a)
{
    Branch(0);
    const u32 i = D()[40] & 0xff;
    D()[i] = static_cast<u32>(a) + (i >= 16 ? 1u : 0u);
}
// Two arguments the callers only give together: the dword where a table starts and its count. The tables of the rows
// below, (2, 8) and (12, 4), lie in the declared 64 bytes (dwords 0 .. 15); a table with another's count can write past
// them (12 with 8 to dword 19). A table at 3 faults (a read of nothing) in both, whatever the count.
void __cdecl WTable(int table, int count)
{
    if (table == 3) {
        D()[0] = static_cast<u32>(ReadAt(0x20));
    }
    for (int i = 0; i < count; ++i) {
        D()[table + i] = static_cast<u32>(i + 1);
    }
}
void __cdecl WTableOurs(int table, int count)
{
    Branch(0);
    if (table == 3) {
        D()[0] = static_cast<u32>(ReadAt(0x20));
    }
    for (int i = 0; i < count; ++i) {
        D()[table + i] = static_cast<u32>(i + 1);
    }
}
// Ours wrong on a pairing no call gives and the own inputs below never do (table 11 with 7): one more in its first
// dword.
void __cdecl WTableWrongUnpaired(int table, int count)
{
    Branch(0);
    if (table == 3) {
        D()[0] = static_cast<u32>(ReadAt(0x20));
    }
    for (int i = 0; i < count; ++i) {
        D()[table + i] = static_cast<u32>(i + 1) + (table == 11 && count == 7 && i == 0 ? 1u : 0u);
    }
}
// Ours wrong only on a row that is none of the game's end values and that the own inputs below never give (7, 5).
void __cdecl WTableWrongMidRow(int table, int count)
{
    Branch(0);
    if (table == 3) {
        D()[0] = static_cast<u32>(ReadAt(0x20));
    }
    for (int i = 0; i < count; ++i) {
        D()[table + i] = static_cast<u32>(i + 1) + (table == 7 && count == 5 && i == 0 ? 1u : 0u);
    }
}
// The same with two more arguments that only change the values written (0 .. 5 in the game).
void __cdecl WTable4(int table, int count, int x, int y)
{
    if (table == 3) {
        D()[0] = static_cast<u32>(ReadAt(0x20));
    }
    for (int i = 0; i < count; ++i) {
        D()[table + i] = static_cast<u32>(i + 1 + x * 16 + y * 256);
    }
}
void __cdecl WTable4Ours(int table, int count, int x, int y)
{
    Branch(0);
    if (table == 3) {
        D()[0] = static_cast<u32>(ReadAt(0x20));
    }
    for (int i = 0; i < count; ++i) {
        D()[table + i] = static_cast<u32>(i + 1 + x * 16 + y * 256);
    }
}
// A table, its count and a shift: count dwords from table + x. The call sites' rows: (2, 8) with x of 0 .. 4, (12, 4)
// with x 0; (12, 4) with x 1 writes past the declared 64 bytes.
void __cdecl WTableX(int table, int count, int x)
{
    for (int i = 0; i < count; ++i) {
        D()[table + x + i] = static_cast<u32>(i + 1);
    }
}
void __cdecl WTableXOurs(int table, int count, int x)
{
    Branch(0);
    for (int i = 0; i < count; ++i) {
        D()[table + x + i] = static_cast<u32>(i + 1);
    }
}
// An argument that is 0 or one of the 6 entries of 8 bytes at kData + 256: adds 1 to the entry's second dword.
constexpr DWORD kEntries = kData + 256;
void __cdecl WEntry(int p)
{
    if (p) {
        volatile u32 *at = reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(static_cast<u32>(p) + 4));
        *at = *at + 1;
    }
}
void __cdecl WEntryOurs(int p)
{
    Branch(p ? 0 : 1);
    if (p) {
        volatile u32 *at = reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(static_cast<u32>(p) + 4));
        *at = *at + 1;
    }
}
// The same argument read only: the entry's first dword (0 for 0).
int __cdecl PEntry(int p)
{
    return p ? static_cast<int>(*reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(static_cast<u32>(p))))
             : 0;
}
int __cdecl PEntryOurs(int p)
{
    Branch(p ? 0 : 1);
    return p ? static_cast<int>(*reinterpret_cast<volatile u32 *>(static_cast<std::uintptr_t>(static_cast<u32>(p))))
             : 0;
}
// An address as the tool prints it.
std::string HexOf(DWORD v)
{
    char b[16];
    std::snprintf(b, sizeof(b), "0x%08lx", static_cast<unsigned long>(v));
    return b;
}
// A block allocated with HEAP_ZERO_MEMORY (8) or without, read back before anything is written into it: zero with the
// flag, the allocation model's fill without. Ours allocates the same way and gives back a constant.
int __cdecl AllocZeroRead(int)
{
    volatile int *p = static_cast<volatile int *>(AllocSlot()(nullptr, 8, 32));
    return p[1];
}
int __cdecl AllocZeroReadOurs(int)
{
    Branch(0);
    AllocSlot()(nullptr, 8, 32);
    return 0;
}
int __cdecl AllocPlainRead(int)
{
    volatile int *p = static_cast<volatile int *>(AllocSlot()(nullptr, 0, 32));
    return p[1];
}
int __cdecl AllocPlainReadOurs(int)
{
    Branch(0);
    AllocSlot()(nullptr, 0, 32);
    return static_cast<int>(0xcdcdcdcdu);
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
int TObjOrig();
int TObjOurs();
int TObjWrong();
int TFarRead();
int TFarReadOurs();
int TInnerT();
// frame_looks (its address in g_frameLooksEntry) entered with (a, x, y): x the lowest dword above the arguments, y the
// next one; Below: x the place of the argument y.
__attribute__((used)) void *volatile g_frameLooksEntry = nullptr;
int __cdecl FrameEdgeOrig(int a);
int __cdecl FrameEdgeOurs(int a);
int __cdecl FrameEdgeOursBelow(int a);
int TOuterOrig();
int TOuterOurs();
int TOuterOursOtherThis();
int TObj0Orig();
int TObj0Ours();
}
// this->field (+4) with no argument (the padding: the entry is patched).
__asm__(".text\n"
        ".globl _TObj0Orig\n_TObj0Orig:\n mov 4(%ecx), %eax\n nop\n nop\n nop\n ret\n"
        ".globl _TObj0Ours\n_TObj0Ours:\n mov 4(%ecx), %eax\n nop\n nop\n nop\n ret\n");
// The objects: this->field (+4) plus the argument; ours reading +8 instead. TFarRead reads this + 0x403100 for an even
// argument: with this = 0 that is the fake image's data (no fault), with kNoThis memory that is not there. TInnerT
// (__thiscall, one argument) does not read ecx; the outer functions (__cdecl, one argument) call it with ecx
// 0x11111111, or ours with 0x22222222.
__asm__(".text\n"
        ".globl _TObjOrig\n_TObjOrig:\n mov 4(%ecx), %eax\n add 4(%esp), %eax\n ret $4\n"
        ".globl _TObjOurs\n_TObjOurs:\n mov 4(%ecx), %eax\n add 4(%esp), %eax\n ret $4\n"
        ".globl _TObjWrong\n_TObjWrong:\n mov 8(%ecx), %eax\n add 4(%esp), %eax\n ret $4\n"
        ".globl _TFarRead\n_TFarRead:\n testb $1, 4(%esp)\n jnz 1f\n mov 0x403100(%ecx), %eax\n1:\n ret $4\n"
        ".globl _TFarReadOurs\n_TFarReadOurs:\n testb $1, 4(%esp)\n jnz 1f\n mov 0x403100(%ecx), %eax\n1:\n ret $4\n"
        ".globl _FrameEdgeOrig\n_FrameEdgeOrig:\n sub $8, %esp\n lea 4(%esp), %eax\n push %eax\n"
        " lea 4(%esp), %ecx\n push %ecx\n pushl 20(%esp)\n call *_g_frameLooksEntry\n add $20, %esp\n ret\n"
        ".globl _FrameEdgeOurs\n_FrameEdgeOurs:\n sub $24, %esp\n lea 4(%esp), %eax\n push %eax\n"
        " lea 4(%esp), %ecx\n push %ecx\n pushl 36(%esp)\n call *_g_frameLooksEntry\n add $36, %esp\n ret\n"
        ".globl _FrameEdgeOursBelow\n_FrameEdgeOursBelow:\n sub $24, %esp\n lea 4(%esp), %eax\n push %eax\n"
        " mov %esp, %ecx\n push %ecx\n pushl 36(%esp)\n call *_g_frameLooksEntry\n add $36, %esp\n ret\n"
        ".globl _TInnerT\n_TInnerT:\n mov 4(%esp), %eax\n add %eax, %eax\n nop\n nop\n nop\n ret $4\n"
        ".globl _TOuterOrig\n_TOuterOrig:\n mov $0x11111111, %ecx\n pushl 4(%esp)\n call _TInnerT\n ret\n"
        ".globl _TOuterOurs\n_TOuterOurs:\n mov $0x11111111, %ecx\n pushl 4(%esp)\n call _TInnerT\n ret\n"
        ".globl _TOuterOursOtherThis\n_TOuterOursOtherThis:\n mov $0x22222222, %ecx\n pushl 4(%esp)\n call _TInnerT\n"
        " ret\n");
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
// OuterR, never ending on the first input of a try-out.
int __cdecl TryStuckOnFirst(int a)
{
    return a == 1 ? Forever() : OuterR(a);
}

std::deque<Replaced> g_regs; // the registrations of a row (kept alive while it runs)
std::deque<std::vector<Region>> g_regions;

template <typename F> const Replaced *Reg(const char *name, F *original, const void *ours, Convention cv, Kind kind,
                                          std::vector<Region> writes, std::uint32_t mask, int marks,
                                          std::uint32_t edxMask = 0)
{
    BYTE expect[8];
    std::memcpy(expect, reinterpret_cast<const void *>(original), 8);
    g_regions.push_back(std::move(writes));
    const std::vector<Region> &w = g_regions.back();
    const Implementation im{kind, ours, w.empty() ? nullptr : w.data(), static_cast<int>(w.size())};
    g_regs.emplace_back(name, static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(original)), expect, cv, im,
                        ReturnCompare{mask, edxMask}, Branches(marks));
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
std::vector<Region> LargerDeclared()
{
    return {Region{kLargerData, 64}};
}

// A registration whose Calls name callees: sites that are still the original, and other registrations.
std::deque<core::site::Site> g_sites;
std::deque<std::vector<Callee>> g_calleeLists;
const core::site::Site &SiteAt(const char *name, DWORD address)
{
    core::site::Site s{name, address, {}};
    std::memcpy(s.expect, reinterpret_cast<const void *>(static_cast<std::uintptr_t>(address)), 8);
    g_sites.push_back(s);
    return g_sites.back();
}
template <typename F> const Replaced *RegCalls(const char *name, F *original, const void *ours, Kind kind, int marks,
                                               std::vector<Callee> callees)
{
    BYTE expect[8];
    std::memcpy(expect, reinterpret_cast<const void *>(original), 8);
    g_calleeLists.push_back(std::move(callees));
    const std::vector<Callee> &c = g_calleeLists.back();
    const Implementation im{kind, ours, nullptr, 0};
    g_regs.emplace_back(name, static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(original)), expect, Cdecl(1), im,
                        ReturnCompare{0xffffffffu}, CalleeList{c.data(), static_cast<int>(c.size())}, Branches(marks));
    return &g_regs.back();
}
const void *V(int(__cdecl *f)(int))
{
    return reinterpret_cast<const void *>(f);
}
// The same with declared memory (one mark).
template <typename F> const Replaced *RegWritesCalls(const char *name, F *original, const void *ours, Kind kind,
                                                     std::vector<Region> writes, std::vector<Callee> callees,
                                                     Convention cv = Cdecl(1))
{
    BYTE expect[8];
    std::memcpy(expect, reinterpret_cast<const void *>(original), 8);
    g_calleeLists.push_back(std::move(callees));
    const std::vector<Callee> &c = g_calleeLists.back();
    g_regions.push_back(std::move(writes));
    const std::vector<Region> &w = g_regions.back();
    const Implementation im{kind, ours, w.data(), static_cast<int>(w.size())};
    g_regs.emplace_back(name, static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(original)), expect, cv, im,
                        ReturnCompare{0xffffffffu}, CalleeList{c.data(), static_cast<int>(c.size())}, Branches(1));
    return &g_regs.back();
}
DWORD A(int(__cdecl *f)(int, int))
{
    return static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(f));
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
// Only 0 as the first argument (a record number that no renumbering moves).
void GenZero(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[1] = f.Rnd(-100, 100);
        if (!f.Compare(in)) {
            return;
        }
    }
}
// As GenAB, on a state with records past the count (not zero there, as a renumbered city's).
void GenPast(Feed &f)
{
    for (int i = 0; i < 16; ++i) {
        f.At<u32>(kLargerPast)[i] = 0x100u + static_cast<u32>(i);
        f.At<u32>(kLargerData)[i] = 0x200u + static_cast<u32>(i);
    }
    f.Commit(kLargerPast, 64);
    f.Commit(kLargerData, 64);
    GenAB(f);
}
// Nine arguments, each -1 .. 11 (every bucket of a game range 0 .. 10 gets its compared calls).
void GenWide(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        for (int a = 0; a < 9; ++a) {
            in.args[a] = f.Rnd(-1, 11);
        }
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
// Eight objects of 16 bytes from kData + 0x200 (kObjects), their field +4 set; this on one of them (g_objectsFrom ..
// g_objectsTo, or only the first and the last), the argument -5 .. 5. g_offObject: a this between two objects.
constexpr DWORD kObjects = kData + 0x200;
int g_objectsFrom = 0, g_objectsTo = 7;
bool g_objectEnds = false, g_offObject = false;
void GenObjects(Feed &f)
{
    for (int k = 0; k < 8; ++k) {
        *f.At<u32>(kObjects + 16 * k + 4) = static_cast<u32>(k * 3);
        *f.At<u32>(kObjects + 16 * k + 8) = static_cast<u32>(k * 3 + (k == 4 ? 1 : 0));
    }
    f.Commit(kObjects, 128);
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[0] = f.Rnd(-5, 5);
        const int k = g_objectEnds ? (i % 2 ? 7 : 0) : f.Rnd(g_objectsFrom, g_objectsTo);
        in.self = g_offObject && i == 3 ? kObjects + 4 : f.Object(k);
        if (!f.Compare(in)) {
            return;
        }
    }
}
// The same objects for a function without arguments, every declared object in turn.
void GenObjects0(Feed &f)
{
    for (int k = 0; k < 8; ++k) {
        *f.At<u32>(kObjects + 16 * k + 4) = static_cast<u32>(k * 3);
    }
    f.Commit(kObjects, 128);
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.self = f.Object(i % f.Objects());
        if (!f.Compare(in)) {
            return;
        }
    }
}
// this as a caller's buffer (a this on the caller's stack): the argument -5 .. 5, the buffer handed in.
void GenThisBuffer(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[0] = f.Rnd(-5, 5);
        f.Buffers(in);
        if (!f.Compare(in)) {
            return;
        }
    }
}
// A hand-written generator of a function with a caller buffer that hands it in (or forgets to).
bool g_handBuffer = true;
void GenHandBuffer(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[1] = i % 50;
        if (g_handBuffer) {
            f.Buffers(in);
        }
        if (!f.Compare(in)) {
            return;
        }
    }
}
// The slot of WSlot: every input on a slot in range (0 .. 15, in the domain); after the last one the state is left with
// the slot at g_slotLeft (out of range unless set otherwise), committed: the game's end values run on that.
u32 g_slotLeft = 100;
void GenSlot(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        *f.At<u32>(kData + 160) = static_cast<u32>(i % 16);
        f.Commit(kData + 160, 4);
        Input in;
        in.args[0] = f.Rnd(0, 5);
        if (!f.Compare(in)) {
            return;
        }
    }
    *f.At<u32>(kData + 160) = g_slotLeft;
    f.Commit(kData + 160, 4);
}
// WTable's own inputs: every table 2 .. 12 (but 3) with a count of 4 .. 8 that stays in the declared memory, but
// (7, 5).
void GenTable(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        do {
            in.args[0] = f.Rnd(2, 12);
            in.args[1] = f.Rnd(4, std::min(8, 16 - in.args[0]));
        } while (in.args[0] == 3 || (in.args[0] == 7 && in.args[1] == 5));
        if (!f.Compare(in)) {
            return;
        }
    }
}
// WTable4's: the same tables and counts, the other two 0 .. 5.
void GenTable4(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        do {
            in.args[0] = f.Rnd(2, 12);
            in.args[1] = f.Rnd(4, std::min(8, 16 - in.args[0]));
        } while (in.args[0] == 3);
        in.args[2] = f.Rnd(0, 5);
        in.args[3] = f.Rnd(0, 5);
        if (!f.Compare(in)) {
            return;
        }
    }
}
// WTableX's: tables 2 .. 12, shifts 0 .. 4, counts 4 .. 8, all inside the declared memory.
void GenTableX(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        do {
            in.args[0] = f.Rnd(2, 12);
            in.args[2] = f.Rnd(0, 4);
        } while (in.args[0] + in.args[2] > 12);
        in.args[1] = f.Rnd(4, std::min(8, 16 - in.args[0] - in.args[2]));
        if (!f.Compare(in)) {
            return;
        }
    }
}
// WEntry's: 0 or each entry; with g_entryOff, one input in the domain 4 bytes into an entry.
bool g_entryOff = false;
void GenEntry(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        const int k = f.Rnd(-1, 5);
        in.args[0] = k < 0 ? 0 : static_cast<std::int32_t>(kEntries + 8 * static_cast<DWORD>(k));
        if (g_entryOff && i == 7) {
            in.args[0] = static_cast<std::int32_t>(kEntries + 4);
        }
        if (!f.Compare(in)) {
            return;
        }
    }
}
// image_index's ours: right for 0 .. 3 only (a table of four, 0 outside it, where the original goes on counting); and
// one wrong at 2.
int __cdecl IndexOurs(int i)
{
    static const int kTable[4] = {1, 4, 7, 10};
    return i < 0 || i > 3 ? 0 : kTable[i];
}
// image_add's sum, but wrong when its second argument is 11, which only an end value gives.
int __cdecl SumWrongAt11(int a, int b)
{
    Branch(0);
    return a + b + (b == 11);
}
int __cdecl SumRight(int a, int b)
{
    Branch(0);
    return a + b;
}
void GenSum(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[0] = f.Rnd(-2, 2);
        in.args[1] = f.Rnd(0, 10);
        if (!f.Compare(in)) {
            return;
        }
    }
}
int __cdecl IndexWrongAt2(int i)
{
    return i == 2 ? 0 : IndexOurs(i);
}
// image_index's inputs: 0 .. 3; with g_indexOut, one input of 4 as well.
bool g_indexOut = false;
void GenIndex(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[0] = g_indexOut && i == 7 ? 4 : f.Rnd(0, 3);
        if (!f.Compare(in)) {
            return;
        }
    }
}

// Judgements of the state: the slot in range; never; one that writes the memory (refused).
bool SlotInRange(Feed &f, const Input &)
{
    return *f.At<u32>(kData + 160) < 16;
}
bool AlwaysInDomain(Feed &, const Input &)
{
    return true;
}
bool NeverInDomain(Feed &, const Input &)
{
    return false;
}
bool WritesMemory(Feed &f, const Input &)
{
    *f.At<u32>(kData + 0x900) = 7;
    return true;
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

// Only two far values for the first argument (its generated range is wide, the values between are never given), the
// second always 0.
void GenFar(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[0] = i % 2 ? 1001 : -1000;
        if (!f.Compare(in)) {
            return;
        }
    }
}
// Every value of -60 .. 59, or of -60 .. 50, for the first argument, the second always 0.
void GenDense(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[0] = i % 120 - 60;
        if (!f.Compare(in)) {
            return;
        }
    }
}
void GenDenseTo50(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[0] = i % 111 - 60;
        if (!f.Compare(in)) {
            return;
        }
    }
}

// Arguments 1 .. 50 (never 0), and 1 .. 200.
void GenFrom1(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[0] = 1 + i % 50;
        if (!f.Compare(in)) {
            return;
        }
    }
}
void GenTo200(Feed &f)
{
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[0] = 1 + i;
        if (!f.Compare(in)) {
            return;
        }
    }
}
// A pointer argument: 64 bytes of scratch memory, handed to the function as its own for the call (or not: then the
// function's writes there are outside its declared memory).
bool g_declareBuffer = true, g_bufferInImage = false;
void GenBuffer(Feed &f)
{
    const DWORD at = f.Scratch(64);
    if (!at) {
        return;
    }
    for (int i = 0; i < 64; ++i) {
        f.At<u8>(at)[i] = static_cast<u8>(i);
    }
    f.Commit(at, 64);
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[0] = static_cast<std::int32_t>(at);
        in.args[1] = i % 50;
        if (g_bufferInImage) {
            in.args[0] = static_cast<std::int32_t>(kOtherPage);
            in.buffers[0].address = kOtherPage;
            in.buffers[0].size = 64;
            in.bufferCount = 1;
        }
        else if (g_declareBuffer) {
            in.buffers[0].address = at;
            in.buffers[0].size = 64;
            in.bufferCount = 1;
        }
        if (!f.Compare(in)) {
            return;
        }
    }
}

// The same with two whole pages, of which g_pageBuffer bytes are handed in as the call's own.
DWORD g_pageBuffer = 0x2000;
void GenPageBuffer(Feed &f)
{
    const DWORD got = f.Scratch(0x3000);
    if (!got) {
        return;
    }
    const DWORD at = (got + 0xfffu) & ~0xfffu;
    for (int i = 0; i < g_count; ++i) {
        Input in;
        in.args[0] = static_cast<std::int32_t>(at);
        in.args[1] = i % 50;
        in.buffers[0].address = at;
        in.buffers[0].size = g_pageBuffer;
        in.bufferCount = 1;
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
    // The list of the game's reports: its first line's count must be the lines that follow.
    {
        const auto list = [&why](const char *s) {
            std::vector<std::wstring> got;
            const std::string text = s;
            why.clear();
            const bool ok = ParseReportList(std::vector<u8>(text.begin(), text.end()), &got, &why);
            return ok ? static_cast<int>(got.size()) : -1;
        };
        const int whole = list("game reports: 2\na.json\r\nb.json\n");
        Row("a list of the game's reports: every line read", whole == 2, why + "\n");
        const int fewer = list("game reports: 3\na.json\nb.json\n"), more = list("game reports: 1\na.json\nb.json\n");
        Row("a list of the game's reports with fewer or more lines than its first says is refused",
            fewer == -1 && more == -1, why + "\n");
        const int cut = list("game reports: 2\na.json\nb.js");
        Row("a list of the game's reports cut inside its last line is refused", cut == -1, why + "\n");
        const int empty = list("game reports: 2\na.json\n\n"), none = list("game reports: 0\n");
        Row("a list of the game's reports with an empty line, or with no report, is refused", empty == -1 && none == -1,
            why + "\n");
    }
    {
        // A page taken as declared as a whole against its 4,096 bytes asked one by one: regions that begin and end one
        // byte before, at and after a page's ends, of one piece, of records side by side, overlapping or with gaps.
        long whole = 0, wrong = 0, missed = 0, cases = 0;
        const DWORD pages[] = {0x500000, 0xfffff000};
        for (int i = 0; i < 2 * 11 * 12 * 12 * 12; ++i) {
            // (the last page of all, no bytes, no records, and products past 32 bits too)
            const DWORD strides[] = {0, 1, 4, 7, 8, 9, 4095, 4096, 4097, 8192, 0x80000000};
            const DWORD sizes[] = {0, 1, 4, 7, 8, 4095, 4096, 4097, 8191, 8192, 8193, 0xffffffff};
            const DWORD counts[] = {0, 1, 2, 3, 511, 512, 513, 585, 586, 1024, 4096, 0xffffffff};
            const int froms[] = {-8192, -4097, -4096, -4095, -8, -7, -1, 0, 1, 7, 4095, 4096};
            const DWORD page = pages[i % 2];
            const DWORD stride = strides[i / 2 % 11], size = sizes[i / 22 % 12], count = counts[i / 264 % 12];
            const Region r{page + static_cast<DWORD>(froms[i / 3168]), size, stride, count};
            bool every = true;
            for (DWORD k = 0; every && k < 4096; ++k) {
                every = RegionHasByte(r, page + k);
            }
            const bool has = RegionHasPage(r, page);
            ++cases;
            whole += has;
            wrong += has && !every;
            missed += !has && every && stride <= size;
        }
        Row("a page taken as declared as a whole: only when each of its bytes is, and always for a region without gaps",
            whole > 0 && wrong == 0 && missed == 0,
            std::to_string(cases) + " cases, " + std::to_string(whole) + " whole, " + std::to_string(wrong) +
                " wrong, " + std::to_string(missed) + " missed\n");
    }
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
    {
        // An import whose two sources of its arguments' size disagree: refused.
        const std::vector<u8> bad = FakeExe(true);
        char badHex[65];
        core::exe::Sha256(bad.data(), bad.size(), badHex);
        Row("an import whose name says 8 bytes of arguments and the build's table 12: the exe is refused",
            !LoadImage(bad, badHex, &base, &size, &names, &why) && Has(why, "_HeapFree@8 takes 8 bytes by its name and 12"),
            why + "\n");
    }
    const bool loaded = LoadImage(exe, hex, &base, &size, &names, &why);
    Row("the fake image is placed at its base from its headers, its five import slots named",
        loaded && base == kBase && size == kSize && names.size() == 5 && names[0] == "fake.dll!alpha" &&
            names[1] == "fake.dll!beta" && names[2] == "fake.dll!_gamma@8" && names[3] == "KERNEL32.dll!HeapAlloc" &&
            names[4] == "KERNEL32.dll!HeapFree",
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
    // edx compared (ReturnEdx), and eax left as it came (EntryRegisters).
    v = Run({{Reg("edx_same", &PEdx, reinterpret_cast<const void *>(&PEdxOurs), Cdecl(2), Kind::kPure, {},
                  0xffffffffu, 2, 0xffffffffu),
              GenAB}},
            &t);
    Row("ReturnEdx, ours returns the same edx:eax: SAME", v.kind == Verdict::kSame, t);
    v = Run({{Reg("edx_wrong", &PEdx, reinterpret_cast<const void *>(&PEdxWrong), Cdecl(2), Kind::kPure, {},
                  0xffffffffu, 2, 0xffffffffu),
              GenAB}},
            &t);
    Row("ReturnEdx, edx wrong for one argument: DIFFERENT (edx differs, at that argument)",
        v.kind == Verdict::kDifferent && Has(t, "edx differs: args 7 ") && !Has(t, "eax differs"), t);
    v = Run({{Reg("edx_wrong_masked", &PEdx, reinterpret_cast<const void *>(&PEdxWrong), Cdecl(2), Kind::kPure, {},
                  0xffffffffu, 2, 0xffffu),
              GenAB}},
            &t);
    Row("ReturnEdx(0xffff), edx wrong only above it: SAME, counted apart",
        v.kind == Verdict::kSame && Has(t, "edx_wrong_masked: counted apart") && !Has(t, ", edx 0, flags"), t);
    v = Run({{Reg("edx_not_compared", &PEdx, reinterpret_cast<const void *>(&PEdxWrong), Cdecl(2), Kind::kPure, {},
                  0xffffffffu, 2),
              GenAB}},
            &t);
    Row("the same without ReturnEdx: SAME, edx only counted",
        v.kind == Verdict::kSame && Has(t, "edx_not_compared: counted apart") && !Has(t, ", edx 0, flags"), t);
    v = Run({{Reg("pass_same", &PPass, reinterpret_cast<const void *>(&PPassOurs), Cdecl(2), Kind::kPure, {},
                  0xffffffffu, 2),
              GenAB}},
            &t);
    Row("eax left as it came, ours gives EntryRegisters().eax back: SAME", v.kind == Verdict::kSame, t);
    v = Run({{Reg("pass_const", &PPass, reinterpret_cast<const void *>(&PPassConst), Cdecl(2), Kind::kPure, {},
                  0xffffffffu, 2),
              GenAB}},
            &t);
    Row("eax left as it came, ours returns the old fixed entry value: DIFFERENT (eax comes in different per input)",
        v.kind == Verdict::kDifferent && Has(t, "eax differs: args 0 "), t);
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
    {
        // Whole pages written, declared as a whole or not quite.
        const auto pages = [&](const char *name, const void *ours, const std::vector<Region> &declared) {
            v = Run({{Reg(name, &WTwoPages, ours, Cdecl(1), Kind::kStateful, declared, 0u, 1), GenAB}}, &t);
        };
        const void *const right = reinterpret_cast<const void *>(&WTwoPagesOurs);
        pages("pages_declared", right, {{kTwoPages, 0x2000}});
        Row("two whole pages written, declared: SAME", v.kind == Verdict::kSame, t);
        pages("pages_wrong_byte", reinterpret_cast<const void *>(&WTwoPagesWrong), {{kTwoPages, 0x2000}});
        Row("  ... ours writes one wrong byte in a page declared as a whole: DIFFERENT at that byte",
            v.kind == Verdict::kDifferent && Has(t, "byte 0x0040c234"), t);
        pages("pages_two_regions", right, {{kTwoPages, 0x1800}, {kTwoPages + 0x1800, 0x800}});
        Row("  ... declared by two regions that meet inside a page: SAME", v.kind == Verdict::kSame, t);
        pages("pages_end_short", right, {{kTwoPages, 0x1fff}});
        Row("  ... declared without the last page's last byte: INVALID (range) at that byte",
            v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range:") && Has(v.line, "0x0040cfff"), t);
        pages("pages_begin_late", right, {{kTwoPages + 1, 0x1fff}});
        Row("  ... declared without the first page's first byte: INVALID (range) at that byte",
            v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range:") && Has(v.line, "0x0040b000"), t);
        pages("pages_gaps", right, {{kTwoPages, 7, 8, 0x400}});
        Row("  ... declared as records with a byte between them: INVALID (range) at the first such byte",
            v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range:") && Has(v.line, "0x0040b007"), t);
        pages("pages_half", right, {{kTwoPages, 0x1000}, {kTwoPages + 0x1800, 0x800}});
        Row("  ... the second page declared in part: INVALID (range) at its first byte",
            v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range:") && Has(v.line, "0x0040c000"), t);
        v = Run({{Reg("page_edge", &WPageEdge, reinterpret_cast<const void *>(&WPageEdgeOurs), Cdecl(1),
                      Kind::kStateful, {{kTwoPages, 0x1000}}, 0u, 1),
                  GenAB}},
                &t);
        Row("a byte on each side of a page's end written, the first page declared: INVALID (range) at the second",
            v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range:") && Has(v.line, "0x0040c000"), t);
    }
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
    v = Run({{Reg("one_stuck", &ForeverOn3, reinterpret_cast<const void *>(&NoFaultOurs), Cdecl(1), Kind::kPure, {},
                  0xffffffffu, 1),
              GenTo200}},
            &t);
    Row("the original stuck on one input of 200 (under 1%, fewer than 8): INCOMPLETE, not SAME",
        v.kind == Verdict::kIncomplete && Has(v.line, "one_stuck stuck inputs") && Column(t, "one_stuck", 9) == 1 &&
            Column(t, "one_stuck", 3) == 199,
        t);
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
    // ---- the game's argument ranges by bucket, and its end values fed in
    {
        const auto report = [](const char *name, const char *lo, const char *hi) {
            return std::string("{\"format\":1,\"final\":true}\n{\"functions\":[{\"switch\":\"") + name +
                   "\",\"arg_min\":[" + lo + "],\"arg_max\":[" + hi + "]}]}\n";
        };
        TestOptions o;
        o.gameRanges = report("buckets_thin", "0,0", "50,0");
        v = Run({{Reg("buckets_thin", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, {},
                      0xffffffffu, 2),
                  GenFar}},
                &t, o);
        Row("only far values generated (their two ends cover the game's range): INCOMPLETE, the argument and its empty "
            "buckets named",
            v.kind == Verdict::kIncomplete && Has(v.line, "buckets_thin argument buckets") &&
                !Has(t, "OUTSIDE THE GENERATED RANGE") &&
                Has(t, "TOO FEW COMPARED CALLS IN A BUCKET OF THE GAME'S RANGE: argument 1, 0 .. 0: 0 (at least 20)") &&
                Has(t, "TOO FEW COMPARED CALLS IN A BUCKET OF THE GAME'S RANGE: argument 1, 32 .. 63: 0 (at least 20)") &&
                Has(t, "argument 2 by bucket: 1 bucket(s) in the game's 0 .. 0, the fewest compared calls in one 200") &&
                Has(t, "buckets_thin: the game's end values: 18 combination(s) from 1 report(s), 18 compared"),
            t);
        g_count = 4000;
        o.gameRanges = report("buckets_dense", "-5,0", "50,0");
        v = Run({{Reg("buckets_dense", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, {},
                      0xffffffffu, 2),
                  GenDense}},
                &t, o);
        Row("every value of the game's range generated: SAME, every bucket and every end value counted",
            v.kind == Verdict::kSame &&
                Has(t, "argument 1 by bucket: 10 bucket(s) in the game's -5 .. 50, the fewest compared calls in one 33") &&
                Has(t, "buckets_dense: the game's end values: 18 combination(s) from 1 report(s), 18 compared, 0 "
                       "differences"),
            t);
        o.gameRanges = report("ends_wrong", "-5,0", "50,0");
        v = Run({{Reg("ends_wrong", &PAdd, reinterpret_cast<const void *>(&PAddWrongAt51), Cdecl(2), Kind::kPure, {},
                      0xffffffffu, 2),
                  GenDenseTo50}},
                &t, o);
        Row("ours wrong only one past the game's largest value, which no input of the function's gives: DIFFERENT, by "
            "the end values",
            v.kind == Verdict::kDifferent && Has(v.line, "ends_wrong with the game's end values 3") &&
                Has(t, "eax differs: args 51 0 (outside the domain)") && Has(t, "the game's end values, seed 1") &&
                Column(t, "ends_wrong", 6) == 0,
            t);
        g_count = 2000;
        o.gameRanges = report("ends_fault", "1", "50");
        v = Run({{Reg("ends_fault", &FOrig, reinterpret_cast<const void *>(&FOursSame), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 2),
                  GenFrom1}},
                &t, o);
        Row("an end value one below the game's range on which both sides fault at the same place: counted apart and "
            "named, SAME",
            v.kind == Verdict::kSame &&
                Has(t, "ends_fault: the game's end values: 6 combination(s) from 1 report(s), 5 compared") &&
                Has(t, "ends_fault: the game's end values outside its range on which both sides fault at the same "
                       "place (the original cannot run them; not compared, counted apart): 1, e.g. (0)") &&
                !Has(t, "ends_fault: END VALUES NOT COMPARED"),
            t);
        // The same value inside the game's range (0 .. 50): it must be compared, faulting is not enough.
        g_count = 2000;
        o.gameRanges = report("ends_fault_inside", "0", "50");
        v = Run({{Reg("ends_fault_inside", &FOrig, reinterpret_cast<const void *>(&FOursSame), Cdecl(1), Kind::kPure,
                      {}, 0xffffffffu, 2),
                  GenFrom1}},
                &t, o);
        Row("an end value inside the game's range on which both sides fault: INCOMPLETE, the combination named",
            v.kind == Verdict::kIncomplete && Has(v.line, "ends_fault_inside end values") &&
                Has(t, "ends_fault_inside: END VALUES NOT COMPARED: 1 of 6, e.g. (0)") &&
                !Has(t, "ends_fault_inside: the game's end values outside its range"),
            t);
        // Outside the range, but the two fault at different places: DIFFERENT, not counted apart.
        g_count = 2000;
        o.gameRanges = report("ends_fault_elsewhere", "1", "50");
        v = Run({{Reg("ends_fault_elsewhere", &FOrig, reinterpret_cast<const void *>(&FOursElsewhere), Cdecl(1),
                      Kind::kPure, {}, 0xffffffffu, 2),
                  GenFrom1}},
                &t, o);
        Row("an end value outside the game's range on which the two fault at different places: DIFFERENT",
            v.kind == Verdict::kDifferent && Has(t, "both fault, at different places") &&
                !Has(t, "ends_fault_elsewhere: the game's end values outside its range"),
            t);
        g_count = 2000;
        // Three reports, the first two with equal ranges: every different combination is still fed, the third's too.
        o.gameRanges = "{\"format\":1,\"final\":true}\n{\"functions\":["
                       "{\"switch\":\"ends_equal\",\"arg_min\":[1],\"arg_max\":[50]},"
                       "{\"switch\":\"ends_equal\",\"arg_min\":[1],\"arg_max\":[50]},"
                       "{\"switch\":\"ends_equal\",\"arg_min\":[10],\"arg_max\":[40]}]}\n";
        v = Run({{Reg("ends_equal", &NoFault, reinterpret_cast<const void *>(&NoFaultOurs), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 1),
                  GenFrom1}},
                &t, o);
        Row("end values equal to an earlier report's: every different combination of the three reports compared, SAME",
            v.kind == Verdict::kSame &&
                Has(t, "ends_equal: the game's end values: 12 combination(s) from 3 report(s), 12 compared, 0 "
                       "differences"),
            t);
        // The same with a value the table was not given: never a shorter list in silence.
        o.endUnlisted = true;
        v = Run({{Reg("ends_equal", &NoFault, reinterpret_cast<const void *>(&NoFaultOurs), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 1),
                  GenFrom1}},
                &t, o);
        o.endUnlisted = false;
        Row("an end value the table of them was not given (a test switch): INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "the table of its end values could not hold one of them"), t);
        g_count = 2000;
        // Every combination of nine arguments' six values is 6^9 = 10,077,696, past the 2,097,152 fed: the pairwise
        // ones instead, each compared.
        o.gameRanges = report("ends_pairwise", "0,0,0,0,0,0,0,0,0", "10,10,10,10,10,10,10,10,10");
        v = Run({{Reg("ends_pairwise", &NoFault, reinterpret_cast<const void *>(&NoFaultOurs), Cdecl(9), Kind::kPure,
                      {}, 0xffffffffu, 1),
                  GenWide}},
                &t, o);
        {
            const std::vector<std::vector<std::int32_t>> rows =
                PairwiseEnds(std::vector<std::vector<std::int32_t>>(9, {-1, 0, 1, 9, 10, 11}),
                             std::vector<std::int32_t>(9, 0), std::vector<std::int32_t>(9, 10));
            const std::string n = std::to_string(rows.size());
            Row("every combination of end values more than this program feeds: the pairwise ones instead, each "
                "compared, SAME",
                v.kind == Verdict::kSame &&
                    Has(t, "ends_pairwise: the game's end values: every combination would be 10077696, past the "
                           "2097152 this program feeds: pairwise instead") &&
                    Has(t, ("ends_pairwise: the game's end values: " + n + " combination(s) from 1 report(s), " + n +
                            " compared, 0 differences").c_str()) &&
                    rows.size() > 36 && rows.size() < 200,
                t);
        }
        // The same with one argument's end values faulting in both sides (the first argument 0, inside the game's
        // range 0 .. 50): the pairwise ones with it are not compared, and that is not passed over.
        o.gameRanges = report("ends_pairwise_fault", "0,0,0,0,0,0,0,0,0", "50,10,10,10,10,10,10,10,10");
        g_count = 200;
        v = Run({{Reg("ends_pairwise_fault", &FOrig, reinterpret_cast<const void *>(&FOursSame), Cdecl(9),
                      Kind::kPure, {}, 0xffffffffu, 2),
                  GenFrom1}},
                &t, o);
        Row("an end value on which both sides fault, pairwise: INCOMPLETE, the combinations not compared named",
            v.kind == Verdict::kIncomplete && Has(v.line, "ends_pairwise_fault end values") &&
                Has(t, "ends_pairwise_fault: the game's end values: every combination would be") &&
                Has(t, "ends_pairwise_fault: END VALUES NOT COMPARED: ") && Has(t, "e.g. (0, "),
            t);
        // With the limit lowered to 20, even the pairwise ones are more: none fed.
        o.gameRanges = report("ends_too_many", "0,0,0,0,0,0,0,0,0", "10,10,10,10,10,10,10,10,10");
        o.maxEndCombos = 20;
        g_count = 2000;
        v = Run({{Reg("ends_too_many", &NoFault, reinterpret_cast<const void *>(&NoFaultOurs), Cdecl(9), Kind::kPure,
                      {}, 0xffffffffu, 1),
                  GenWide}},
                &t, o);
        o.maxEndCombos = 0;
        Row("more combinations of end values than this program feeds, the pairwise ones too: INCOMPLETE, none fed",
            v.kind == Verdict::kIncomplete && Has(v.line, "ends_too_many end values") &&
                Has(t, "ends_too_many: the game's end values: every combination would be 10077696, past the 20") &&
                Has(t, "combinations in a report that took them past the 20 this program feeds") &&
                !Has(t, "ends_too_many: the game's end values: 0 combination"),
            t);
        // Within the limit: every combination as before, no pairwise.
        o.gameRanges = report("ends_within", "0,0,0,0,0,0", "10,10,10,10,10,10");
        v = Run({{Reg("ends_within", &NoFault, reinterpret_cast<const void *>(&NoFaultOurs), Cdecl(6), Kind::kPure,
                      {}, 0xffffffffu, 1),
                  GenWide}},
                &t, o);
        g_count = 200;
        Row("end values within the limit (6^6 = 46656): every combination, no pairwise",
            v.kind == Verdict::kSame && !Has(t, "pairwise instead") &&
                Has(t, "ends_within: the game's end values: 46656 combination(s) from 1 report(s), 46656 compared"),
            t);
    }
    // ---- the pairwise combinations themselves: every pairing of two arguments' values in some row
    {
        // Every pairing of two arguments' values in some row, and only the arguments' own values.
        const auto covers = [](const std::vector<std::vector<std::int32_t>> &values,
                               const std::vector<std::vector<std::int32_t>> &rows, std::string *why) {
            for (const auto &r : rows) {
                for (size_t a = 0; a < values.size(); ++a) {
                    if (std::find(values[a].begin(), values[a].end(), r[a]) == values[a].end()) {
                        *why = "a value that is not the argument's";
                        return false;
                    }
                }
            }
            for (size_t a = 0; a < values.size(); ++a) {
                for (size_t b = a + 1; b < values.size(); ++b) {
                    for (std::int32_t x : values[a]) {
                        for (std::int32_t y : values[b]) {
                            bool in = false;
                            for (const auto &r : rows) {
                                in = in || (r[a] == x && r[b] == y);
                            }
                            if (!in) {
                                *why = "arguments " + std::to_string(a + 1) + " and " + std::to_string(b + 1) +
                                       ": the pairing " + std::to_string(x) + ", " + std::to_string(y) + " in no row";
                                return false;
                            }
                        }
                    }
                }
            }
            *why = std::to_string(rows.size()) + " rows";
            return true;
        };
        const auto check = [&covers](const std::vector<std::vector<std::int32_t>> &values, std::string *why) {
            std::vector<std::int32_t> lo, hi;
            for (const auto &v : values) {
                lo.push_back(v[v.size() > 1 ? 1 : 0]);
                hi.push_back(v[v.size() > 2 ? v.size() - 2 : v.size() - 1]);
            }
            const auto rows = PairwiseEnds(values, lo, hi);
            if (rows != PairwiseEnds(values, lo, hi)) {
                *why = "not the same rows twice";
                return false;
            }
            if (rows.size() < 2 || rows[0] != lo || rows[1] != hi) {
                *why = "the first two rows are not all smallest and all largest";
                return false;
            }
            return covers(values, rows, why);
        };
        // The table the combinations are kept in: the rows of a plain list, sorted, each once.
        {
            using Rows = std::vector<std::vector<std::int32_t>>;
            const Rows columns = {{-2147483647 - 1, -7, 0, 3, 2147483647}, {-1, 0, 1, 9, 10, 11}, {5}, {-300, 40000, 70000}};
            std::uint32_t seed = 1;
            const auto next = [&seed](std::size_t n) {
                seed = seed * 1664525u + 1013904223u;
                return (seed >> 8) % n;
            };
            std::string bad;
            for (const std::size_t count : {std::size_t{0}, std::size_t{1}, std::size_t{60}, EndTable::kPieceRows,
                                            EndTable::kPieceRows + 1, 3 * EndTable::kPieceRows + 77}) {
                // (The last column widened, so that most of the rows of the longer lists are different ones.)
                Rows wide = columns;
                for (std::int32_t v = 0; v < 900; ++v) {
                    wide[3].push_back(v * 7 - 3000);
                }
                EndTable table;
                table.Start(4);
                for (int c = 0; c < 4; ++c) {
                    table.Values(c, wide[static_cast<std::size_t>(c)]);
                }
                Rows plain;
                for (std::size_t k = 0; k < count; ++k) {
                    std::vector<std::int32_t> row;
                    for (const auto &c : wide) {
                        row.push_back(c[next(c.size())]);
                    }
                    if (k % 5 == 4) {
                        row = plain[next(plain.size())];
                    }
                    plain.push_back(row);
                    table.Add(row);
                }
                const std::size_t added = table.Rows();
                table.SortUnique();
                std::sort(plain.begin(), plain.end());
                plain.erase(std::unique(plain.begin(), plain.end()), plain.end());
                bool same = !table.Bad() && added == count && table.Rows() == plain.size();
                for (std::size_t k = 0; same && k < plain.size(); ++k) {
                    for (int c = 0; c < 4; ++c) {
                        same = same && table.At(k, c) == plain[k][static_cast<std::size_t>(c)];
                    }
                }
                if (!same) {
                    bad += " " + std::to_string(count);
                }
            }
            Row("the table of end values holds the rows of a plain list, sorted, each once (six lengths, two of them at "
                "the end of a piece)",
                bad.empty(), "wrong for the lengths" + bad);
            EndTable table;
            table.Start(4);
            for (int c = 0; c < 4; ++c) {
                table.Values(c, columns[static_cast<std::size_t>(c)]);
            }
            table.Add({0, 9, 5, 40000});
            const bool good = !table.Bad();
            table.Add({0, 8, 5, 40000});
            Row("  ... and a value its column was not given makes it bad (never left out in silence)", good && table.Bad(),
                "not bad");
        }
        const std::vector<std::int32_t> six = {-1, 0, 1, 9, 10, 11};
        struct Shape {
            const char *what;
            std::vector<std::vector<std::int32_t>> values;
        } shapes[] = {
            {"eight arguments of six values", std::vector<std::vector<std::int32_t>>(8, six)},
            {"nine arguments of six values", std::vector<std::vector<std::int32_t>>(9, six)},
            {"two arguments of six values", std::vector<std::vector<std::int32_t>>(2, six)},
            {"five arguments of 3, 4, 6, 6, 5 values",
             {{4, 5, 6}, {-2, -1, 0, 1}, six, {100, 101, 102, 200, 201, 202}, {7, 8, 9, 30, 31}}},
        };
        for (const Shape &sh : shapes) {
            std::string why;
            const bool ok = check(sh.values, &why);
            Row((std::string("the pairwise combinations of ") + sh.what + ": every pairing of two arguments' values "
                 "in a row, all smallest and all largest first, the same rows twice").c_str(),
                ok, why);
        }
        // The check sees a row missing: a row is added only for a pairing in no row yet, so without the last row that
        // pairing is in none.
        const std::vector<std::vector<std::int32_t>> v8(8, six);
        std::vector<std::vector<std::int32_t>> rows = PairwiseEnds(v8, std::vector<std::int32_t>(8, 0),
                                                                   std::vector<std::int32_t>(8, 10));
        rows.pop_back();
        std::string why;
        Row("the pairwise check sees a table one row short (eight arguments of six values, the last row left out)",
            !covers(v8, rows, &why), why);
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
    {
        // The memory for the larger tables (--larger) is watched, compared and put back as the image is.
        TestOptions o;
        o.larger = true;
        v = Run({{Reg("larger_same", &XW, reinterpret_cast<const void *>(&XWOurs), Cdecl(1), Kind::kStateful,
                      LargerDeclared(), 0u, 1),
                  GenAB}},
                &t, o);
        Row("larger tables' memory: both write the same there (declared): SAME", v.kind == Verdict::kSame, t);
        v = Run({{Reg("larger_wrong_byte", &XW, reinterpret_cast<const void *>(&XWWrong), Cdecl(1), Kind::kStateful,
                      LargerDeclared(), 0u, 1),
                  GenAB}},
                &t, o);
        Row("larger tables' memory: ours writes one wrong byte there: DIFFERENT at that byte",
            v.kind == Verdict::kDifferent && Has(t, "byte 0x") && Has(t, "larger_wrong_byte"), t);
        v = Run({{Reg("larger_undeclared", &XW, reinterpret_cast<const void *>(&XWOurs), Cdecl(1), Kind::kStateful,
                      Declared(), 0u, 1),
                  GenAB}},
                &t, o);
        Row("larger tables' memory: both write there, outside the declared memory: INVALID (range)",
            v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range:"), t);
        TestOptions skip = o;
        skip.skipRestoreOnce = true;
        v = Run({{Reg("larger_not_restored", &XW, reinterpret_cast<const void *>(&XWOurs), Cdecl(1), Kind::kStateful,
                      LargerDeclared(), 0u, 1),
                  GenAB}},
                &t, skip);
        Row("larger tables' memory: a page there not put back (a test switch): INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "not put back"), t);
        v = Run({{Reg("larger_unwatched", &XW, reinterpret_cast<const void *>(&XWWrong), Cdecl(1), Kind::kStateful,
                      Declared(), 0u, 1),
                  GenAB}},
                &t);
        Row("without that memory watched, the same wrong byte there is not seen (why it is watched): not DIFFERENT",
            v.kind != Verdict::kDifferent, t);
        // A record number moved past the game's count: counted per function; none is INCOMPLETE.
        TestOptions past = o;
        past.largerArgs = {{"larger_past", 0, 10, 10}};
        v = Run({{Reg("larger_past", &W, reinterpret_cast<const void *>(&WOurs), Cdecl(1), Kind::kStateful,
                      Declared(), 0u, 1),
                  GenAB}},
                &t, past);
        Row("larger run: arguments 1 .. 9 moved to 11 .. 19, compared calls past the count counted: SAME",
            v.kind == Verdict::kSame && Has(t, "larger_past: ") &&
                Has(t, "compared calls with a record number past the game's count") &&
                !Has(t, "larger_past: 0 of"),
            t);
        TestOptions zero = o;
        zero.largerArgs = {{"larger_zero", 0, 10, 10}};
        v = Run({{Reg("larger_zero", &W, reinterpret_cast<const void *>(&WOurs), Cdecl(1), Kind::kStateful,
                      Declared(), 0u, 1),
                  GenZero}},
                &t, zero);
        Row("larger run: no compared call past the count (only 0 given): INCOMPLETE",
            v.kind == Verdict::kIncomplete && Has(v.line, "larger_zero past the game's count") &&
                Has(t, "larger_zero: 0 of"),
            t);
        TestOptions none = o;
        none.largerArgs = {{"larger_other", 0, 10, 10}};
        v = Run({{Reg("larger_none", &W, reinterpret_cast<const void *>(&WOurs), Cdecl(1), Kind::kStateful,
                      Declared(), 0u, 1),
                  GenAB}},
                &t, none);
        Row("larger run: a function without a row of the list: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "without a row of the list for it"), t);
        // A row without a record number (-1): the call counts when the original reaches a page past the records.
        TestOptions reach = o;
        reach.largerPast = {{kLargerPast, kLargerPastEnd}};
        reach.largerOld = {{kOldPlace, kOldPlaceEnd}};
        reach.largerArgs = {{"larger_reads_past", -1, 0, 0}};
        v = Run({{Reg("larger_reads_past", &PastRead, reinterpret_cast<const void *>(&PastReadOurs), Cdecl(1),
                      Kind::kStateful, Declared(), 0u, 1),
                  GenPast}},
                &t, reach);
        Row("larger run, no record number among the arguments, the original reads past the count (and writes its "
            "declared memory): SAME, counted",
            v.kind == Verdict::kSame && Has(t, "larger_reads_past: ") && !Has(t, "larger_reads_past: 0 of") &&
                Has(t, " 0 by an argument, ") && !Has(t, " 0 by the original reaching"),
            t);
        reach.largerArgs = {{"larger_reads_near", -1, 0, 0}};
        v = Run({{Reg("larger_reads_near", &NearRead, reinterpret_cast<const void *>(&NearReadOurs), Cdecl(1),
                      Kind::kPure, {}, 0xffffffffu, 1),
                  GenPast}},
                &t, reach);
        Row("larger run, no record number, records past the count in the state but never reached: INCOMPLETE, 0",
            v.kind == Verdict::kIncomplete && Has(v.line, "larger_reads_near past the game's count") &&
                Has(t, "larger_reads_near: 0 of"),
            t);
        // The old place of a moved table: the original writing it cannot be compared; ours writing it is a difference.
        reach.largerArgs = {{"larger_old_original", -1, 0, 0}};
        v = Run({{Reg("larger_old_original", &OldW, reinterpret_cast<const void *>(&OldWOurs), Cdecl(1),
                      Kind::kStateful, {Region{kOldPlace, 64}}, 0u, 1),
                  GenPast}},
                &t, reach);
        Row("larger run: the original writes the old place of a moved table: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "the original wrote the old place of a moved table"), t);
        reach.largerArgs = {{"larger_old_ours", -1, 0, 0}};
        v = Run({{Reg("larger_old_ours", &W, reinterpret_cast<const void *>(&WAndOld), Cdecl(1), Kind::kStateful,
                      {Region{kData, 128}}, 0u, 1),
                  GenPast}},
                &t, reach);
        Row("larger run: ours writes the old place of a moved table too: DIFFERENT, said so",
            v.kind == Verdict::kDifferent && Has(t, "in the old place of a moved table"), t);
    }
    {
        // The larger layout's hooks in front of the game's functions (offline.h LargerHook).
        const std::vector<Region> fed{Region{kData + kHookFree * 4, 8}};
        const auto hooked = [&](const char *name, const void *ours, const LargerHook &hook, std::vector<Region> writes,
                                Generate g, std::vector<Callee> calls) {
            TestOptions o;
            o.larger = true;
            o.largerArgs = {{name, 0, 10, 10}};
            o.hooks = {hook};
            o.hooksHold = &HooksHold;
            g_hookOther = g_hookRuns = 0;
            const Replaced *reg =
                calls.empty() ? Reg(name, &ViaAdd, ours, Cdecl(2), Kind::kStateful, std::move(writes), 0xffffffffu, 1)
                              : RegWritesCalls(name, &ViaAdd, ours, Kind::kStateful, std::move(writes), std::move(calls),
                                               Cdecl(2));
            return Run({{reg, g}}, &t, o);
        };
        const void *ours = reinterpret_cast<const void *>(&ViaAddOurs);
        v = hooked("hook_same", ours, TestHook(&HookFeeds), fed, GenHookEmpty, {});
        Row("larger run: a hook in front of a function reached from the one compared, its other way in half the calls: "
            "SAME, counted",
            v.kind == Verdict::kSame && Has(t, "hook_same: through the hook of image_add in 60 compared calls, 30 of them "
                                               "its other way") &&
                o_hooked == nullptr,
            t);
        v = hooked("hook_callee", ours, TestHook(&HookFeeds), fed, GenHookEmpty, {Twice(SiteAt("image_add", kCode))});
        Row("... the same with the hooked function a callee of the registration: SAME, both passes",
            v.kind == Verdict::kSame && Has(t, "30 of them its other way") &&
                Has(t, "callees entered in compared calls: image_add 60"),
            t);
        v = hooked("hook_drifts", ours, TestHook(&HookDrifts), fed, GenHookEmpty, {});
        Row("a hook whose second run writes one more than its first: DIFFERENT",
            v.kind == Verdict::kDifferent && Has(t, "the memory written differs"), t);
        v = hooked("hook_drifts_eax", ours, TestHook(&HookDriftsInEax), fed, GenHookEmpty, {});
        Row("a hook whose second run gives back one more: DIFFERENT", v.kind == Verdict::kDifferent && Has(t, "eax differs"),
            t);
        v = hooked("hook_undeclared", ours, TestHook(&HookFeeds), {Region{kData + kHookFree * 4, 4}}, GenHookEmpty, {});
        Row("what a hook writes besides the original left out of the declared memory: INVALID (range)",
            v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range:"), t);
        v = hooked("hook_never", ours, TestHook(&HookFeeds), fed, GenHookNever, {});
        Row("a hook reached, its other way never taken: INCOMPLETE",
            v.kind == Verdict::kIncomplete && Has(v.line, "hook_never through the hook of image_add, never its other way"),
            t);
        v = hooked("hook_never_told", ours, TestHook(&HookFeeds, false), fed, GenHookNever, {});
        Row("... of a hook that does not ask for it: SAME, said", v.kind == Verdict::kSame && Has(t, " 0 of them its other way"),
            t);
        g_hookHolds = false;
        v = hooked("hook_off", ours, TestHook(&HookFeeds), fed, GenHookEmpty, {});
        g_hookHolds = true;
        Row("a hook switched off while the run was on: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "the test's hook was switched off"), t);
        v = hooked("hook_not_reached", reinterpret_cast<const void *>(&ViaAddOnItsOwn), TestHook(&HookFeeds, false), fed,
                   GenHookNever, {});
        Row("ours never reaches a hook the original goes through: DIFFERENT",
            v.kind == Verdict::kDifferent && Has(t, "the hook of image_add"), t);
        LargerHook moved = TestHook(&HookFeeds);
        static const BYTE kOther[8] = {0x90, 0x44, 0x24, 0x04, 0x03, 0x44, 0x24, 0x08};
        moved.expect = kOther;
        v = hooked("hook_other_bytes", ours, moved, fed, GenHookEmpty, {});
        Row("a hook whose function does not start with its bytes: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "the first bytes at"), t);
        {
            TestOptions o;
            o.larger = true;
            o.largerArgs = {{"hook_replaced", 0, 10, 10}};
            o.hooks = {TestHook(&HookFeeds)};
            const Replaced *add = RegAt("image_add", kCode, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2),
                                        Kind::kPure, 2);
            o.alsoRegistered = {add};
            v = Run({{Reg("hook_replaced", &ViaAdd, ours, Cdecl(2), Kind::kStateful, fed, 0xffffffffu, 1), GenHookEmpty}},
                    &t, o);
            Row("a hook on a function the build replaces: INVALID",
                v.kind == Verdict::kInvalid && Has(v.line, "a hook of the larger layout is on image_add"), t);
        }
        v = hooked("hook_faults", ours, TestHook(&HookFaults, false), fed, GenHookEmpty, {});
        Row("a hook that stops with an exception in some calls, in both sides alike: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "an exception inside a hook of the larger layout"), t);
        {
            // An exception in this program that is no hook's: the calls that stop went through none.
            TestOptions o;
            o.larger = true;
            o.largerArgs = {{"hook_not_in_it", 0, 10, 10}};
            o.hooks = {TestHook(&HookFeeds, false)};
            v = Run({{Reg("hook_not_in_it", &StopsItself, reinterpret_cast<const void *>(&StopsItselfOurs), Cdecl(2),
                          Kind::kStateful, fed, 0xffffffffu, 1),
                      GenHookEmpty}},
                    &t, o);
            Row("... an exception in calls that went through no hook, in both sides alike: SAME, counted as faults",
                v.kind == Verdict::kSame && Column(t, "hook_not_in_it", 7) == 30, t);
        }
        {
            // The records past the count are reached by the hook alone; no argument is ever one of them.
            TestOptions o;
            o.larger = true;
            o.largerPast = {{kLargerPast, kLargerPastEnd}};
            o.largerArgs = {{"hook_looks_past", 0, 10, 10}};
            o.hooks = {TestHook(&HookLooksPast, false)};
            const Replaced *reg = Reg("hook_looks_past", &ViaAdd, ours, Cdecl(2), Kind::kStateful, fed, 0xffffffffu, 1);
            v = Run({{reg, GenHookAsItIs}}, &t, o);
            Row("only the hook reaches the records past the count, no argument is one: INCOMPLETE",
                v.kind == Verdict::kIncomplete && Has(v.line, "with a record number past the game's count") &&
                    !Has(t, "hook_looks_past: 0 of"),
                t);
        }
        {
            // A function that declares what the hook writes, its inputs never leading to the hook (and one that does
            // not declare it).
            static const Region kMark[] = {Region{kData + kHookFree * 4, 8}};
            LargerHook marked = TestHook(&HookFeeds);
            marked.marks = kMark;
            marked.markCount = 1;
            const auto apart = [&](const char *name, std::vector<Region> writes) {
                TestOptions o;
                o.larger = true;
                o.largerArgs = {{name, 0, 10, 10}};
                o.hooks = {marked};
                return Run({{Reg(name, &W, reinterpret_cast<const void *>(&WOurs), Cdecl(1), Kind::kStateful,
                                 std::move(writes), 0u, 1),
                             GenAB}},
                           &t, o);
            };
            std::vector<Region> both = Declared();
            both.push_back(kMark[0]);
            v = apart("hook_never_reached", both);
            Row("what a hook writes declared, the hook never reached: INCOMPLETE",
                v.kind == Verdict::kIncomplete && Has(v.line, "through a hook whose memory it declares") &&
                    !Has(v.line, "never its other way") &&
                    Has(t, "hook_never_reached: through the hook of image_add in 0 compared calls"),
                t);
            v = apart("hook_not_its", Declared());
            Row("... not declared: SAME, the hook not named",
                v.kind == Verdict::kSame && !Has(t, "through the hook of image_add"), t);
            v = hooked("hook_marked", ours, marked, fed, GenHookEmpty, {});
            Row("... declared and reached: SAME", v.kind == Verdict::kSame, t);
        }
        v = hooked("hook_as_it_is", ours, TestHook(&HookFeeds), fed, GenHookAsItIs, {});
        Row("larger run: inputs given as they are: the record numbers among the arguments not moved",
            v.kind == Verdict::kIncomplete && Has(t, "hook_as_it_is: 0 of 60") && Has(t, "30 of them its other way"), t);
    }
    {
        // Heap objects: made for the function given them, in its phase, watched and read-only.
        TestOptions o;
        o.heapObjects = SelfTestHeap();
        o.heapUses = {{"heap_read", "h_one"}};
        v = Run({{Reg("heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 1),
                  GenAB}},
                &t, o);
        Row("heap objects: both read the same object: SAME, the objects counted",
            v.kind == Verdict::kSame && Column(t, "heap_read", 3) > 0 && Column(t, "heap_read", 7) == 0 &&
                Has(t, "heap_read: heap objects (h_one, made up, also on the snapshots): "),
            t);
        TestOptions wrong = o;
        wrong.heapUses = {{"heap_wrong_field", "h_one"}};
        v = Run({{Reg("heap_wrong_field", &HRead, reinterpret_cast<const void *>(&HReadWrongField), Cdecl(1),
                      Kind::kPure, {}, 0xffffffffu, 1),
                  GenAB}},
                &t, wrong);
        Row("heap objects: ours reads another field of the element (+0 for +4): DIFFERENT",
            v.kind == Verdict::kDifferent && Has(t, "heap_wrong_field"), t);
        TestOptions flip = o;
        flip.heapFlipAt = 8 * 3 + 4; // element 3's field +4
        v = Run({{Reg("heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 1),
                  GenAB}},
                &t, flip);
        Row("heap objects: a byte of the object changed while ours runs (a test switch): DIFFERENT",
            v.kind == Verdict::kDifferent, t);
        TestOptions past = o;
        past.heapUses = {{"heap_past", "h_one"}};
        v = Run({{Reg("heap_past", &HReadPast, reinterpret_cast<const void *>(&HReadPastOurs), Cdecl(1), Kind::kPure,
                      {}, 0xffffffffu, 1),
                  GenAB}},
                &t, past);
        Row("heap objects: a read past the object faults in both, counted apart: SAME",
            v.kind == Verdict::kSame && Column(t, "heap_past", 7) > 0 &&
                !Has(t, "faulted in their memory (a read past an object): 0\n"),
            t);
        TestOptions write = o;
        write.heapUses = {{"heap_write", "h_one"}};
        v = Run({{Reg("heap_write", &HWrite, reinterpret_cast<const void *>(&HWriteOurs), Cdecl(1), Kind::kStateful,
                      {Region{kHeapBase, kHeapSize}}, 0u, 1),
                  GenAB}},
                &t, write);
        Row("heap objects: both write into an object: INVALID (range)",
            v.kind == Verdict::kInvalid && Has(v.line, "wrote into the heap objects at 0x2") && Has(v.line, "(range)"),
            t);
        TestOptions oursWrite = o;
        oursWrite.heapUses = {{"heap_ours_writes", "h_one"}};
        v = Run({{Reg("heap_ours_writes", &HRead, reinterpret_cast<const void *>(&HWriteOurs), Cdecl(1),
                      Kind::kStateful, {Region{kHeapBase, kHeapSize}}, 0u, 1),
                  GenAB}},
                &t, oursWrite);
        Row("heap objects: ours alone writes into an object: INVALID (range)",
            v.kind == Verdict::kInvalid && Has(v.line, "ours wrote into the heap objects at 0x2"), t);
        // As on a snapshot: the image's pointer (not 0) and count decide the object.
        TestOptions snap = o;
        snap.heapAsSnapshot = true;
        snap.imageDwords = {{kHeapCell, 0x12345678u}, {kHeapCount, 3}};
        v = Run({{Reg("heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 1),
                  GenAB}},
                &t, snap);
        Row("heap objects as on a snapshot: the pointer replaced, 3 elements (reads past them fault in both): SAME",
            v.kind == Verdict::kSame && Column(t, "heap_read", 3) > 0 && Column(t, "heap_read", 7) > 0 &&
                Has(t, "heap_read: heap objects (h_one, made up, also on the snapshots): 1 put in place over its "
                       "phases, 24 bytes"),
            t);
        TestOptions snapMany = snap;
        snapMany.imageDwords = {{kHeapCell, 0x12345678u}, {kHeapCount, 100}};
        v = Run({{Reg("heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 1),
                  GenAB}},
                &t, snapMany);
        Row("heap objects as on a snapshot: a count above the declared most: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "more than the 64 declared"), t);
        TestOptions lose = o;
        lose.heapLoseCell = true;
        v = Run({{Reg("heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 1),
                  GenAB}},
                &t, lose);
        Row("heap objects: the pointer not leading to its object (a test switch): INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "does not lead to its heap object"), t);
        TestOptions ungiven = o;
        ungiven.heapUses = {{"heap_read", "h_one"}};
        v = Run({{Reg("heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 1),
                  GenAB},
                 {Reg("heap_ungiven", &HUngiven, reinterpret_cast<const void *>(&HUngivenOurs), Cdecl(1), Kind::kPure,
                      {}, 0xffffffffu, 2),
                  GenAB}},
                &t, ungiven);
        // (Its mark on the reading side is then never reached in a compared call: INCOMPLETE.)
        Row("heap objects: a function not given them reads their memory: both fault (nothing there in its phase)",
            v.kind == Verdict::kIncomplete && Has(v.line, "heap_ungiven marks") && Column(t, "heap_ungiven", 7) == 100 &&
                Column(t, "heap_read", 7) == 0,
            t);
        TestOptions packed = o;
        packed.heapUses = {{"heap_packed", "h_packed"}};
        v = Run({{Reg("heap_packed", &HPacked, reinterpret_cast<const void *>(&HPackedOurs), Cdecl(1), Kind::kPure,
                      {}, 0xffffffffu, 2),
                  GenAB}},
                &t, packed);
        Row("heap objects: a packed row (cells 1 and 3 with an object, 0 and 2 without): SAME, both marks",
            v.kind == Verdict::kSame && Has(t, "heap_packed: heap objects (h_packed, made up, also on the snapshots): 2 "),
            t);
        // Two objects of half the memory each: either fits, both with the page after them do not.
        TestOptions full = o;
        full.heapObjects.push_back(SelfTestHeapFull());
        full.heapUses = {{"heap_packed", "h_full"}};
        v = Run({{Reg("heap_packed", &HPacked, reinterpret_cast<const void *>(&HPackedOurs), Cdecl(1), Kind::kPure,
                      {}, 0xffffffffu, 2),
                  GenAB}},
                &t, full);
        Row("heap objects: together more than their memory holds: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "its heap objects take more than the"), t);
        TestOptions large = o;
        large.heapObjects.push_back(SelfTestHeapLarge());
        v = Run({{Reg("heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 1),
                  GenAB}},
                &t, large);
        Row("heap objects: a kind whose largest object is more than their memory: INVALID (refused)",
            v.kind == Verdict::kInvalid && Has(v.line, "the heap objects h_large") && Has(v.line, "at most"), t);
        TestOptions unknown = o;
        unknown.heapUses = {{"heap_read", "h_none"}};
        v = Run({{Reg("heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 1),
                  GenAB}},
                &t, unknown);
        Row("heap objects: a kind nobody declared given to a function: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "no declared kind"), t);
        TestOptions overlap = o;
        overlap.heapBase = ArenaBase(kBase, kSize);
        v = Run({{Reg("heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 1),
                  GenAB}},
                &t, overlap);
        Row("heap objects: their memory over the arena: INVALID (refused)",
            v.kind == Verdict::kInvalid && Has(v.line, "overlaps"), t);
        TestOptions noThis = o;
        noThis.heapBase = kNoThis;
        v = Run({{Reg("heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 1),
                  GenAB}},
                &t, noThis);
        Row("heap objects: their memory in the range a this without objects faults in: INVALID (refused)",
            v.kind == Verdict::kInvalid && Has(v.line, "overlaps"), t);
        TestOptions none;
        v = Run({{Reg("heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 1),
                  GenAB}},
                &t, none);
        Row("without heap objects the same function only faults (why they are made): INVALID (compared 0 times)",
            v.kind == Verdict::kInvalid && Has(v.line, "compared 0 times"), t);

        // The game's own objects (a snapshot's .heap): the object of h_one, 16 elements, ending where a page ends in
        // the memory the self-test's parent reserved for them.
        constexpr DWORD kRealAt = kSelfTestRealHeap + 0x2000 - 128;
        std::vector<std::uint8_t> realBytes(128);
        for (size_t i = 0; i < realBytes.size(); ++i) {
            realBytes[i] = static_cast<std::uint8_t>(i * 37 + 11);
        }
        const HeapFileRow realRow{"h_one", kHeapCell, 0, 1, kHeapCount, 0, 8, 64};
        const auto heapFile = [&](HeapFileRow row, DWORD at, DWORD length, DWORD flags) {
            return MakeHeapFileForTest({row}, {{0, 0, at, length, flags, 0}},
                                       std::vector<std::uint8_t>(realBytes.begin(), realBytes.begin() + length),
                                       std::string(64, 'a'), 1);
        };
        TestOptions real = o;
        real.heapAsSnapshot = true;
        real.imageDwords = {{kHeapCell, kRealAt}, {kHeapCount, 16}};
        real.realHeap = heapFile(realRow, kRealAt, 128, 0);
        const auto runReal = [&](const TestOptions &w, const char *name, u32 (__cdecl *orig)(int),
                                 const void *ours) {
            return Run({{Reg(name, orig, ours, Cdecl(1), Kind::kPure, {}, 0xffffffffu, 1), GenAB}}, &t, w);
        };
        v = runReal(real, "heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs));
        Row("game's heap objects (.heap): both read the game's object at its own address: SAME, counted",
            v.kind == Verdict::kSame && Column(t, "heap_read", 3) > 0 && Column(t, "heap_read", 7) == 0 &&
                Has(t, "heap_read: heap objects (h_one, the game's own, from the snapshots' .heap) in 1 phases: 1 "
                       "objects, 128 bytes on 1 pages (1 not wholly kept: their rest 0); pointers whose memory was "
                       "not kept: 0"),
            t);
        TestOptions realWrong = real;
        realWrong.heapUses = {{"heap_wrong_field", "h_one"}};
        v = runReal(realWrong, "heap_wrong_field", &HRead, reinterpret_cast<const void *>(&HReadWrongField));
        Row("game's heap objects: ours reads another field of the element: DIFFERENT",
            v.kind == Verdict::kDifferent && Has(t, "the game's own"), t);
        TestOptions realFlip = real;
        realFlip.heapFlipAt = 8 * 3 + 4;
        v = runReal(realFlip, "heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs));
        Row("game's heap objects: a byte of the object changed while ours runs (a test switch): DIFFERENT",
            v.kind == Verdict::kDifferent, t);
        TestOptions realWrite = real;
        realWrite.heapUses = {{"heap_write", "h_one"}};
        v = Run({{Reg("heap_write", &HWrite, reinterpret_cast<const void *>(&HWriteOurs), Cdecl(1), Kind::kStateful,
                      {}, 0xffffffffu, 1),
                  GenAB}},
                &t, realWrite);
        Row("game's heap objects: both write into the object: INVALID (range)",
            v.kind == Verdict::kInvalid && Has(v.line, "original wrote into the heap objects at 0x24") &&
                Has(v.line, "(range)"),
            t);
        TestOptions realOursWrite = real;
        realOursWrite.heapUses = {{"heap_ours_writes", "h_one"}};
        v = Run({{Reg("heap_ours_writes", &HRead, reinterpret_cast<const void *>(&HWriteOurs), Cdecl(1),
                      Kind::kStateful, {}, 0xffffffffu, 1),
                  GenAB}},
                &t, realOursWrite);
        Row("game's heap objects: ours alone writes into the object: INVALID (range)",
            v.kind == Verdict::kInvalid && Has(v.line, "ours wrote into the heap objects at 0x24"), t);
        TestOptions realPast = real;
        realPast.heapUses = {{"heap_past", "h_one"}};
        v = runReal(realPast, "heap_past", &HReadPast, reinterpret_cast<const void *>(&HReadPastOurs));
        Row("game's heap objects: a read past the object's last page faults in both, counted apart: SAME",
            v.kind == Verdict::kSame && Column(t, "heap_past", 7) > 0 &&
                Has(t, "calls on which both sides faulted in that memory: ") &&
                !Has(t, "calls on which both sides faulted in that memory: 0\n"),
            t);
        TestOptions realOther = real;
        realOther.imageDwords = {{kHeapCell, kRealAt + 8}, {kHeapCount, 16}};
        v = runReal(realOther, "heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs));
        Row("game's heap objects: the snapshot's pointer is not the .heap's address (another snapshot's): INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "is not the one in the snapshot's .heap"), t);
        TestOptions realCount = real;
        realCount.imageDwords = {{kHeapCell, kRealAt}, {kHeapCount, 15}};
        v = runReal(realCount, "heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs));
        Row("game's heap objects: the snapshot's count is not the .heap object's length: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "not the snapshot's count 15"), t);
        TestOptions realShape = real;
        HeapFileRow otherRow = realRow;
        otherRow.each = 4;
        realShape.realHeap = MakeHeapFileForTest({otherRow}, {{0, 0, kRealAt, 128, 0, 0}}, realBytes,
                                                 std::string(64, 'a'), 1);
        v = runReal(realShape, "heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs));
        Row("game's heap objects: the .heap's row is not of the declared shape: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "has no row h_one"), t);
        TestOptions realUnreserved = real;
        realUnreserved.imageDwords = {{kHeapCell, 0x28000f80u}, {kHeapCount, 16}};
        realUnreserved.realHeap = heapFile(realRow, 0x28000f80u, 128, 0);
        v = runReal(realUnreserved, "heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs));
        Row("game's heap objects: an object where nothing was reserved for them: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "are not reserved for them"), t);
        TestOptions realOverlap = real;
        const DWORD overArena = ArenaBase(kBase, kSize) + 0x10000;
        realOverlap.imageDwords = {{kHeapCell, overArena}, {kHeapCount, 16}};
        realOverlap.realHeap = heapFile(realRow, overArena, 128, 0);
        v = runReal(realOverlap, "heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs));
        Row("game's heap objects: an object over the arena: INVALID (refused)",
            v.kind == Verdict::kInvalid && Has(v.line, "overlap the image"), t);
        TestOptions realUnkept = real;
        realUnkept.realHeap = heapFile(realRow, kRealAt, 0, 1);
        v = runReal(realUnkept, "heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs));
        Row("game's heap objects: an object the trace could not read: nothing there, both fault (compared 0 times)",
            v.kind == Verdict::kInvalid && Has(v.line, "compared 0 times") && Column(t, "heap_read", 7) > 0, t);
        TestOptions realLose = real;
        realLose.heapLoseCell = true;
        v = runReal(realLose, "heap_read", &HRead, reinterpret_cast<const void *>(&HReadOurs));
        Row("game's heap objects: the pointer not leading to its object (a test switch): INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "does not lead to its heap object"), t);
        // The file itself.
        const std::string snapSha(64, 'a');
        const std::vector<std::uint8_t> good = heapFile(realRow, kRealAt, 128, 0);
        HeapFile hf;
        std::string why;
        const bool goodOk = ParseHeapFile(good, snapSha, &hf, &why) && hf.rows.size() == 1 &&
                            hf.blocks.size() == 1 && hf.blocks[0].address == kRealAt && hf.blocks[0].length == 128 &&
                            hf.tick == 1 && std::memcmp(hf.bytes.data() + hf.blocks[0].at, realBytes.data(), 128) == 0;
        std::vector<std::uint8_t> changed = good;
        changed[kRealAt % 7 + 120] ^= 1;
        const bool changedRefused = !ParseHeapFile(changed, snapSha, &hf, &why) && Has(why, "SHA-256 is not the one");
        const bool otherSnapRefused =
            !ParseHeapFile(good, std::string(64, 'b'), &hf, &why) && Has(why, "written with another snapshot");
        std::vector<std::uint8_t> cut(good.begin(), good.end() - 40);
        const bool cutRefused = !ParseHeapFile(cut, snapSha, &hf, &why);
        Row("a .heap is read with its own SHA-256 and its snapshot's; changed, another snapshot's or cut short: refused",
            goodOk && changedRefused && otherSnapRefused && cutRefused, why);
        HeapFile a, b;
        ParseHeapFile(heapFile(realRow, 0x30001000u, 0x10, 0), "", &a, &why);
        ParseHeapFile(heapFile(realRow, 0x3000fff8u, 0x10, 0), "", &b, &why);
        const auto ranges = HeapFileRanges({&a, &b});
        Row("a .heap's ranges: 64 KB aligned, two objects across a boundary merged into one range",
            ranges.size() == 1 && ranges[0].first == 0x30000000u && ranges[0].second == 0x30020000u, "");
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
    // ---- the calls a function makes
    const auto inner = [&] { return Twice(SiteAt("inner", A(&Inner))); };
    const auto text = [&](const char *a) { return Has(t, a); };
    {
        TestOptions o;
        o.calleeArgs = {{"inner", 2}};
        v = Run({{RegCalls("calls_same", &OuterOrig, V(&OuterOurs), Kind::kPure, 1, {inner()}), GenAB}}, &t, o);
        Row("the two sides enter the same callee with the same arguments in the same order: SAME, the entries counted",
            v.kind == Verdict::kSame &&
                text("calls_same: callees entered in compared calls: inner 400 (with 2 arguments)") &&
                text("calls_same: every registration ours: 200 compared calls, 0 differences"),
            t);
        v = Run({{RegCalls("calls_more", &OuterOrig, V(&OuterOursExtraCall), Kind::kPure, 1, {inner()}), GenAB}}, &t,
                o);
        Row("ours enters a callee once more, the result the same: DIFFERENT, by the record of the calls alone",
            v.kind == Verdict::kDifferent &&
                text("the calls made differ, the result is the same (the original made 2 call(s), ours 3; the first "
                     "one only ours made: inner(7, 9))") &&
                text("THE CALLS MADE DIFFER WHILE THE RESULT IS THE SAME in 8 call(s)") && !text("eax differs") &&
                !text("the memory written differs"),
            t);
        v = Run({{RegCalls("calls_order", &OuterOrig, V(&OuterOursSwapped), Kind::kPure, 1, {inner()}), GenAB}}, &t,
                o);
        Row("ours enters the callees in another order, the result the same: DIFFERENT, by the record alone",
            v.kind == Verdict::kDifferent && text("(call 1: the original inner(0, 1), ours inner(0, 2))") &&
                !text("eax differs") && !text("the memory written differs"),
            t);
        v = Run({{RegCalls("calls_args", &OuterOrig, V(&OuterOursOtherArgs), Kind::kPure, 1, {inner()}), GenAB}}, &t,
                o);
        Row("ours gives a callee other arguments, the result the same: DIFFERENT, by the record alone",
            v.kind == Verdict::kDifferent && text("(call 1: the original inner(0, 1), ours inner(0, 0))") &&
                !text("eax differs") && !text("the memory written differs"),
            t);
        v = Run({{RegCalls("calls_args_unknown", &OuterOrig, V(&OuterOursOtherArgs), Kind::kPure, 1, {inner()}),
                  GenAB}},
                &t);
        Row("the same without the callee's argument count: not seen (SAME), the line says only order and number",
            v.kind == Verdict::kSame && text("inner 400 (order and number only)"), t);
        v = Run({{RegCalls("calls_never", &OuterNoCall, V(&OuterNoCallOurs), Kind::kPure, 1, {inner()}), GenAB}}, &t,
                o);
        Row("a callee of the registration that no compared call entered: INCOMPLETE",
            v.kind == Verdict::kIncomplete && Has(v.line, "calls_never callees"), t);
        TestOptions drop = o;
        drop.calleeArgs = {{"image_add", 2}};
        v = Run({{RegCalls("patch_kept", &OuterImage, V(&OuterImageOurs), Kind::kPure, 1,
                           {Twice(SiteAt("image_add", kCode))}),
                  GenAB}},
                &t, drop);
        Row("a callee in the image: its entry patch outlives the image being put back (SAME, the entries counted)",
            v.kind == Verdict::kSame && text("image_add 200 (with 2 arguments)"), t);
        drop.dropPatches = true;
        v = Run({{RegCalls("patch_lost", &OuterImage, V(&OuterImageOurs), Kind::kPure, 1,
                           {Twice(SiteAt("image_add", kCode))}),
                  GenAB}},
                &t, drop);
        Row("the entry patch lost when the image is put back (a test switch): INVALID, not two empty records",
            v.kind == Verdict::kInvalid && Has(v.line, "the entry patch of image_add is not in place"), t);
        TestOptions lose = o;
        lose.calleeArgs = {{"image_add", 2}};
        lose.losePatchAt = 100;
        g_count = 6000;
        v = Run({{RegCalls("patch_lost_midway", &OuterImage, V(&OuterImageOurs), Kind::kPure, 1,
                           {Twice(SiteAt("image_add", kCode))}),
                  GenAB}},
                &t, lose);
        g_count = 200;
        const long calls = Column(t, "patch_lost_midway", 2);
        Row("the entry patch lost in the middle of a function's inputs, from the image and the committed state alike "
            "(a test switch): INVALID at the next whole-image check, not two empty records",
            v.kind == Verdict::kInvalid && Has(v.line, "the entry patch of image_add is not in place") && calls > 100 &&
                calls < 6000,
            t);
    }
    // ---- a callee given the addresses of its caller's own locals (BufferArg)
    {
        const auto callee = [&](const char *name, auto *original, auto *ours) {
            return Reg(name, original, reinterpret_cast<const void *>(ours), Cdecl(3), Kind::kStateful, {}, 0xffffffffu,
                       1);
        };
        const Replaced *writes = callee("frame_writes", &FrameCalleeOrig<kFrameWrites>, &FrameCalleeOurs<kFrameWrites>);
        const Replaced *reads = callee("frame_reads", &FrameCalleeOrig<kFrameReads>, &FrameCalleeOurs<kFrameReads>);
        const Replaced *looks = callee("frame_looks", &FrameCalleeOrig<kFrameLooks>, &FrameCalleeOurs<kFrameLooks>);
        TestOptions o;
        const Replaced *byThis = Reg("frame_this", &FrameThisOrig, reinterpret_cast<const void *>(&FrameThisOurs),
                                     Thiscall(3), Kind::kStateful, {}, 0xffffffffu, 1);
        g_frameLooksEntry = reinterpret_cast<void *>(&FrameCalleeOrig<kFrameLooks>);
        o.alsoRegistered = {writes, reads, looks, byThis};
        const std::vector<BufferArg> all = {{"frame_writes", 1, 4, nullptr, true}, {"frame_writes", 2, 4, nullptr, true},
                                            {"frame_reads", 1, 4, nullptr},        {"frame_reads", 2, 4, nullptr, true},
                                            {"frame_looks", 1, 4, nullptr, true},  {"frame_looks", 2, 4, nullptr, true},
                                            {"frame_this", 1, 4, nullptr, true},   {"frame_this", 2, 4, nullptr, true}};
        o.bufferArgs = all;
        const auto run = [&](const char *name, int(__cdecl *original)(int), int(__cdecl *ours)(int), const Replaced *to) {
            v = Run({{RegCalls(name, original, V(ours), Kind::kPure, 1, {Ours(*to)}), GenAB}}, &t, o);
        };
        const auto byCalls = [&] {
            return v.kind == Verdict::kDifferent && Has(t, "the calls made differ, the result is the same") &&
                   !Has(t, "eax differs") && !Has(t, "CALLER BUFFER of");
        };
        run("frame_same", &FrameCallerOrig<kFrameWrites, kFrameTwo>, &FrameCallerOurs<kFrameWrites, kFrameTwo>, writes);
        Row("a callee given two locals of its caller's, elsewhere in ours, written before they are read: SAME, counted",
            v.kind == Verdict::kSame &&
                Has(t, "frame_same: CALLER BUFFER of frame_writes: at another place of the frame and counts as the same "
                       "(written before it is read) in 200 entry(ies), with every registration ours 200"),
            t);
        const auto counted = [&](const char *name, const char *to) {
            return Has(t, (std::string(name) + ": CALLER BUFFER of " + to).c_str()) &&
                   Has(t, " in 200 entry(ies), with every registration ours 200");
        };
        run("frame_slot", &FrameCallerOrig<kFrameLooks, kFrameSlot>, &FrameCallerOurs<kFrameLooks, kFrameTwo>, looks);
        Row("  ... the original's in its own argument slot: SAME, counted",
            v.kind == Verdict::kSame && counted("frame_slot", "frame_looks"), t);
        run("frame_nested", &FrameNestOrig, &FrameNestOurs, writes);
        Row("  ... they are the locals of a function between the two: SAME, counted",
            v.kind == Verdict::kSame && counted("frame_nested", "frame_writes"), t);
        run("frame_this_same", &FrameCallerOrig<kFrameByThis, kFrameTwo>, &FrameCallerOurs<kFrameByThis, kFrameTwo>,
            byThis);
        Row("  ... the callee __thiscall: SAME, counted",
            v.kind == Verdict::kSame && counted("frame_this_same", "frame_this"), t);
        run("frame_this_other", &FrameCallerOrig<kFrameByThis, kFrameTwo>, &FrameCallerOurs<kFrameByThis, kFrameThis>,
            byThis);
        Row("  ... ours gives another this: DIFFERENT", byCalls(), t);
        const auto edge = [&](const char *name, int(__cdecl *ours)(int)) {
            v = Run({{RegCalls(name, &FrameEdgeOrig, V(ours), Kind::kPure, 0, {Ours(*looks)}), GenAB}}, &t, o);
        };
        edge("frame_edge", &FrameEdgeOurs);
        Row("  ... the lowest dword above the entry's arguments: SAME, counted",
            v.kind == Verdict::kSame && counted("frame_edge", "frame_looks"), t);
        edge("frame_edge_below", &FrameEdgeOursBelow);
        Row("  ... ours gives the place of one of the entry's own arguments: DIFFERENT", byCalls(), t);
        o.skewAllocation = true;
        run("frame_then_alloc", &FrameCallerOrig<kFrameWrites, kFrameAlloc>, &FrameCallerOurs<kFrameWrites, kFrameAlloc>,
            writes);
        o.skewAllocation = false;
        Row("such an entry, then an allocation at another address (a test switch): INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "gave the two sides different values"), t);
        run("frame_partial", &FrameCallerOrig<kFrameLooks, kFrameTwo>, &FrameCallerOurs<kFrameLooks, kFramePartial>, looks);
        Row("  ... ours gives two that share bytes: DIFFERENT", byCalls(), t);
        run("frame_reversed", &FrameCallerOrig<kFrameWrites, kFrameOne>, &FrameCallerOurs<kFrameWrites, kFrameTwo>, writes);
        Row("  ... the original gives one local for both, ours two: DIFFERENT", byCalls(), t);
        run("frame_one", &FrameCallerOrig<kFrameWrites, kFrameTwo>, &FrameCallerOurs<kFrameWrites, kFrameOne>, writes);
        Row("  ... ours gives one local for both: DIFFERENT, by the record alone", byCalls(), t);
        run("frame_one_same", &FrameCallerOrig<kFrameWrites, kFrameOne>, &FrameCallerOurs<kFrameWrites, kFrameOne>,
            writes);
        Row("  ... (one for both in both sides: SAME, counted)",
            v.kind == Verdict::kSame && counted("frame_one_same", "frame_writes"), t);
        run("frame_swapped", &FrameCallerOrig<kFrameWrites, kFrameUsed>, &FrameCallerOurs<kFrameWrites, kFrameSwapped>,
            writes);
        Row("  ... ours gives the two the other way round: DIFFERENT, by the result",
            v.kind == Verdict::kDifferent && Has(t, "eax differs") && !Has(t, "CALLER BUFFER of"), t);
        run("frame_kind", &FrameCallerOrig<kFrameWrites, kFrameTwo>, &FrameCallerOurs<kFrameWrites, kFrameKind>, writes);
        Row("  ... and another plain argument: DIFFERENT, by the record alone", byCalls(), t);
        run("frame_return", &FrameCallerOrig<kFrameLooks, kFrameTwo>, &FrameCallerOurs<kFrameLooks, kFrameReturn>, looks);
        Row("  ... ours gives the place of its return address: DIFFERENT", byCalls(), t);
        run("frame_above", &FrameCallerOrig<kFrameLooks, kFrameTwo>, &FrameCallerOurs<kFrameLooks, kFrameAbove>, looks);
        Row("  ... ours gives an address of its caller's frame: DIFFERENT", byCalls(), t);
        run("frame_above_orig", &FrameCallerOrig<kFrameLooks, kFrameAbove>, &FrameCallerOurs<kFrameLooks, kFrameTwo>,
            looks);
        Row("  ... the original gives an address of its caller's frame: DIFFERENT", byCalls(), t);
        run("frame_straddle", &FrameCallerOrig<kFrameLooks, kFrameTwo>, &FrameCallerOurs<kFrameLooks, kFrameStraddle>,
            looks);
        Row("  ... ours gives a buffer that ends past its argument slots: DIFFERENT", byCalls(), t);
        run("frame_below", &FrameCallerOrig<kFrameLooks, kFrameTwo>, &FrameCallerOurs<kFrameLooks, kFrameBelow>, looks);
        Row("  ... ours gives an address below the stack pointer: DIFFERENT", byCalls(), t);
        run("frame_static", &FrameCallerOrig<kFrameLooks, kFrameTwo>, &FrameCallerOurs<kFrameLooks, kFrameStatic>, looks);
        Row("  ... ours gives an address that is not on the stack: DIFFERENT", byCalls(), t);
        run("frame_reads_other", &FrameCallerOrig<kFrameReads, kFrameTwo>, &FrameCallerOurs<kFrameReads, kFrameOther>,
            reads);
        Row("a callee that reads the local before it writes it, something else in it in ours: DIFFERENT, by the record "
            "alone",
            byCalls(), t);
        run("frame_reads_same", &FrameCallerOrig<kFrameReads, kFrameTwo>, &FrameCallerOurs<kFrameReads, kFrameTwo>, reads);
        Row("  ... the same in it in both: SAME, counted",
            v.kind == Verdict::kSame &&
                Has(t, "CALLER BUFFER of frame_reads: at another place of the frame and counts as the same (what was in "
                       "those it may read first was compared) in 200 entry(ies)"),
            t);
        o.bufferArgs = {all[0]};
        run("frame_undeclared", &FrameCallerOrig<kFrameWrites, kFrameTwo>, &FrameCallerOurs<kFrameWrites, kFrameTwo>,
            writes);
        Row("a local's address in an argument not declared a caller buffer: DIFFERENT", byCalls(), t);

        // A list whose number of entries is another argument; the size declared is more than the caller's frame.
        const Replaced *list = Reg("frame_list", &FrameListOrig, reinterpret_cast<const void *>(&FrameListOurs),
                                   Cdecl(2), Kind::kStateful, {}, 0xffffffffu, 1);
        o.alsoRegistered = {list};
        o.bufferArgs = {{"frame_list", 0, 16000, nullptr, false, 1, 4}};
        run("list_same", &FrameListCallerOrig<kListSame>, &FrameListCallerOurs<kListSame>, list);
        Row("a list of the caller's locals, its length another argument: SAME, counted",
            v.kind == Verdict::kSame && counted("list_same", "frame_list"), t);
        run("list_last", &FrameListCallerOrig<kListSame>, &FrameListCallerOurs<kListLast>, list);
        Row("  ... something else in its last entry: DIFFERENT, by the record alone", byCalls(), t);
        run("list_past", &FrameListCallerOrig<kListSame>, &FrameListCallerOurs<kListPast>, list);
        Row("  ... something else right after its last entry: SAME, counted",
            v.kind == Verdict::kSame && counted("list_past", "frame_list"), t);
        run("list_more", &FrameListCallerOrig<kListSame>, &FrameListCallerOurs<kListMore>, list);
        Row("  ... another number of entries: DIFFERENT, by the record alone", byCalls(), t);
        run("list_none", &FrameListCallerOrig<kListNone>, &FrameListCallerOurs<kListNone>, list);
        Row("  ... no entries: the whole size counts, DIFFERENT", byCalls(), t);
        o.bufferArgs = {{"frame_list", 0, 16000, nullptr}};
        run("list_whole", &FrameListCallerOrig<kListSame>, &FrameListCallerOurs<kListSame>, list);
        Row("  ... its length not declared: DIFFERENT", byCalls(), t);
        o.bufferArgs = {{"frame_list", 0, 16000, nullptr, false, 2, 4}};
        run("list_bad", &FrameListCallerOrig<kListSame>, &FrameListCallerOurs<kListSame>, list);
        Row("  ... its length an argument it does not have: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "number of entries is no other argument"), t);

        // this a copy on the caller's stack.
        const Replaced *object = Reg("frame_object", &ObjectCalleeOrig, reinterpret_cast<const void *>(&ObjectCalleeOurs),
                                     Thiscall(2), Kind::kStateful, {}, 0xffffffffu, 1);
        o.alsoRegistered = {object};
        const BufferArg copy = {"frame_object", -1, 12, nullptr}, cell = {"frame_object", 1, 4, nullptr, true};
        o.bufferArgs = {copy, cell};
        run("object_same", &ObjectCallerOrig<kObjectCopy>, &ObjectCallerOurs<kObjectCopy>, object);
        Row("this a copy of an object among the caller's locals, elsewhere in ours: SAME, counted",
            v.kind == Verdict::kSame && counted("object_same", "frame_object") &&
                Has(t, "(what was in those it may read first was compared)"),
            t);
        run("object_past", &ObjectCallerOrig<kObjectCopy>, &ObjectCallerOurs<kObjectPast>, object);
        Row("  ... something else right after the copy in ours: SAME, counted",
            v.kind == Verdict::kSame && counted("object_past", "frame_object"), t);
        run("object_start", &ObjectCallerOrig<kObjectCopy>, &ObjectCallerOurs<kObjectStart>, object);
        Row("  ... something else in the copy's first byte: DIFFERENT, by the record alone", byCalls(), t);
        run("object_middle", &ObjectCallerOrig<kObjectCopy>, &ObjectCallerOurs<kObjectMiddle>, object);
        Row("  ... something else in the copy's second dword: DIFFERENT, by the record alone", byCalls(), t);
        run("object_place", &ObjectCallerDeep<kObjectPlace>, &ObjectCallerOurs<kObjectPlace>, object);
        Row("  ... the copy at the same place in both: SAME, nothing to count",
            v.kind == Verdict::kSame && !Has(t, "CALLER BUFFER of"), t);
        run("object_place_end", &ObjectCallerDeep<kObjectPlace>, &ObjectCallerOurs<kObjectPlaceEnd>, object);
        Row("  ... at the same place, something else in its last byte: DIFFERENT, by the record alone",
            byCalls() && Has(t, "something else in the object this points to"), t);
        run("object_nested", &ObjectNestOrig, &ObjectNestOurs, object);
        Row("  ... the copy among the locals of a function between the two: SAME, counted",
            v.kind == Verdict::kSame && counted("object_nested", "frame_object"), t);
        run("object_return", &ObjectCallerOrig<kObjectCopy>, &ObjectCallerOurs<kObjectReturn>, object);
        Row("  ... ours gives an object that ends past its frame: DIFFERENT", byCalls(), t);
        run("object_end", &ObjectCallerOrig<kObjectCopy>, &ObjectCallerOurs<kObjectEnd>, object);
        Row("  ... something else in the copy's last byte: DIFFERENT, by the record alone", byCalls(), t);
        run("object_static", &ObjectCallerOrig<kObjectCopy>, &ObjectCallerOurs<kObjectStatic>, object);
        Row("  ... ours gives an object that is not on the stack: DIFFERENT", byCalls(), t);
        run("object_static_orig", &ObjectCallerOrig<kObjectStatic>, &ObjectCallerOurs<kObjectCopy>, object);
        Row("  ... the original gives an object that is not on the stack: DIFFERENT", byCalls(), t);
        run("object_above", &ObjectCallerOrig<kObjectCopy>, &ObjectCallerOurs<kObjectAbove>, object);
        Row("  ... ours gives an object of its caller's frame: DIFFERENT", byCalls(), t);
        run("object_below", &ObjectCallerOrig<kObjectCopy>, &ObjectCallerOurs<kObjectBelow>, object);
        Row("  ... ours gives an object below the stack pointer: DIFFERENT", byCalls(), t);
        run("object_shared", &ObjectCallerOrig<kObjectCopy>, &ObjectCallerOurs<kObjectShared>, object);
        Row("  ... ours gives a second local inside the copy: DIFFERENT, by the record alone", byCalls(), t);
        run("object_kind", &ObjectCallerOrig<kObjectCopy>, &ObjectCallerOurs<kObjectKind>, object);
        Row("  ... and another plain argument: DIFFERENT, by the record alone", byCalls(), t);
        run("object_number", &ObjectCallerOrig<kObjectNumber>, &ObjectCallerOurs<kObjectNumber>, object);
        Row("  ... a declared this that is another number in ours: DIFFERENT", byCalls(), t);
        o.bufferArgs = {copy, {"frame_object", 1, 4, nullptr}};
        run("object_cell", &ObjectCallerOrig<kObjectCopy>, &ObjectCallerOurs<kObjectCell>, object);
        Row("  ... something else in the second local, which the callee may read first: DIFFERENT, by the record alone",
            byCalls(), t);
        o.bufferArgs = {cell};
        run("object_undeclared", &ObjectCallerOrig<kObjectCopy>, &ObjectCallerOurs<kObjectCopy>, object);
        Row("  ... this not declared a caller buffer: DIFFERENT", byCalls(), t);
        o.bufferArgs = {{"frame_object", -1, 12, nullptr, true}, cell};
        run("object_write_only", &ObjectCallerOrig<kObjectCopy>, &ObjectCallerOurs<kObjectCopy>, object);
        Row("  ... this declared written before it is read: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "is always compared by what is in it"), t);
    }
    // ---- every registration ours
    {
        const Replaced *innerWrong = Reg("inner_r", &InnerR, reinterpret_cast<const void *>(&InnerROursWrong),
                                         Cdecl(2), Kind::kPure, {}, 0xffffffffu, 0);
        TestOptions o;
        o.alsoRegistered = {innerWrong};
        o.noAllOurs = true;
        v = Run({{RegCalls("outer_alone", &OuterR, V(&OuterROurs), Kind::kPure, 1, {Ours(*innerWrong)}), GenAB}}, &t,
                o);
        const bool aloneSame = v.kind == Verdict::kIncomplete && Has(v.line, "every registration ours not run") &&
                               Column(t, "outer_alone", 6) == 0;
        o.noAllOurs = false;
        v = Run({{RegCalls("outer_all", &OuterR, V(&OuterROurs), Kind::kPure, 1, {Ours(*innerWrong)}), GenAB}}, &t, o);
        Row("the inner one's ours is wrong, the outer one's right: no difference with only the outer ours (INCOMPLETE: "
            "the second pass not run), DIFFERENT with every registration ours",
            aloneSame && v.kind == Verdict::kDifferent && Has(v.line, "outer_all with every registration ours 4") &&
                text("every registration ours, seed") && Column(t, "outer_all", 6) == 0,
            t);
        const Replaced *innerMarks = Reg("inner_marks", &InnerR, reinterpret_cast<const void *>(&InnerROursMarks),
                                         Cdecl(2), Kind::kPure, {}, 0xffffffffu, 3);
        TestOptions m;
        m.alsoRegistered = {innerMarks};
        v = Run({{RegCalls("outer_marks", &OuterR, V(&OuterROurs), Kind::kPure, 3, {Ours(*innerMarks)}), GenAB}}, &t,
                m);
        Row("the inner one's marks are not counted as the outer one's when every registration is ours: INCOMPLETE",
            v.kind == Verdict::kIncomplete && text("outer_marks: marks not reached in a compared call: 1 2\n"), t);
        // The game layer's list of marks approved as not reachable: exactly the two unreached ones, SAME with them
        // counted; one of them only, INCOMPLETE for the other; a listed mark that is reached, INCOMPLETE (the list is
        // out of date); one the registration does not have, the same.
        m.unreachedMarks = {{"outer_marks", 1}, {"outer_marks", 2}};
        v = Run({{RegCalls("outer_marks", &OuterR, V(&OuterROurs), Kind::kPure, 3, {Ours(*innerMarks)}), GenAB}}, &t,
                m);
        Row("both unreached marks listed as approved: SAME, the line counts them, a line names them",
            v.kind == Verdict::kSame && Has(v.line, "every mark reached but 2 approved as not reachable") &&
                text("outer_marks: marks approved as not reachable, not reached: 1 2\n"),
            t);
        m.unreachedMarks = {{"outer_marks", 2}};
        v = Run({{RegCalls("outer_marks", &OuterR, V(&OuterROurs), Kind::kPure, 3, {Ours(*innerMarks)}), GenAB}}, &t,
                m);
        Row("one of the two listed: INCOMPLETE for the other",
            v.kind == Verdict::kIncomplete && text("outer_marks: marks not reached in a compared call: 1\n") &&
                text("outer_marks: marks approved as not reachable, not reached: 2\n"),
            t);
        m.unreachedMarks = {{"outer_marks", 0}, {"outer_marks", 1}, {"outer_marks", 2}};
        v = Run({{RegCalls("outer_marks", &OuterR, V(&OuterROurs), Kind::kPure, 3, {Ours(*innerMarks)}), GenAB}}, &t,
                m);
        Row("a listed mark that is reached: INCOMPLETE (the list out of date)",
            v.kind == Verdict::kIncomplete && Has(v.line, "outer_marks approved marks") &&
                text("outer_marks: marks listed as not reachable that were reached or do not exist: 0\n"),
            t);
        m.unreachedMarks = {{"outer_marks", 1}, {"outer_marks", 2}, {"outer_marks", 3}};
        v = Run({{RegCalls("outer_marks", &OuterR, V(&OuterROurs), Kind::kPure, 3, {Ours(*innerMarks)}), GenAB}}, &t,
                m);
        Row("a listed mark the registration does not have: INCOMPLETE",
            v.kind == Verdict::kIncomplete && Has(v.line, "outer_marks approved marks") &&
                text("outer_marks: marks listed as not reachable that were reached or do not exist: 3\n"),
            t);
        m.unreachedMarks.clear();
        TestOptions notLed;
        notLed.alsoRegistered = {innerWrong};
        notLed.noLeadToOurs = true;
        v = Run({{RegCalls("outer_not_led", &OuterR, V(&OuterROurs), Kind::kPure, 1, {Ours(*innerWrong)}), GenAB}},
                &t, notLed);
        Row("the pass with every registration ours that leads no entry to ours (a test switch; the inner one's ours "
            "is wrong): INVALID, not SAME",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "with every registration ours, no entry led to our implementation of a callee") &&
                text("outer_not_led: every registration ours: 200 compared calls, 0 differences; entries of "
                     "registrations that led to our implementations: 0"),
            t);
    }
    {
        // The callee is a registration the build does not have: the second pass could not make it ours.
        const Replaced *stray = Reg("inner_stray", &InnerR, reinterpret_cast<const void *>(&InnerROurs), Cdecl(2),
                                    Kind::kPure, {}, 0xffffffffu, 0);
        v = Run({{RegCalls("outer_stray", &OuterR, V(&OuterROurs), Kind::kPure, 1, {Ours(*stray)}), GenAB}}, &t);
        Row("a callee named as a registration that the build does not have: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "is not one of the build's registrations"), t);
        TestOptions typo;
        typo.calleeArgs = {{"iner", 2}};
        v = Run({{RegCalls("args_typo", &OuterOrig, V(&OuterOurs), Kind::kPure, 1, {inner()}), GenAB}}, &t, typo);
        Row("an argument count for a callee nobody calls (a mistyped name): INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "an argument count is given for iner"), t);
        g_innerCalls = 5000;
        TestOptions many;
        many.calleeArgs = {{"inner", 2}};
        many.maxEvents = 4096;
        v = Run({{RegCalls("calls_many", &OuterMany, V(&OuterManyOurs), Kind::kPure, 1, {inner()}), GenFew}}, &t,
                many);
        Row("a call that enters its callee more often than the record holds: INVALID, not compared by the count",
            v.kind == Verdict::kInvalid && Has(v.line, "more calls than the record holds (4096)"), t);
        // The record's size: the same 5,000 entries fit the default, and an entry past the 4,096th is compared.
        TestOptions fits;
        fits.calleeArgs = {{"inner", 2}};
        v = Run({{RegCalls("calls_many_fit", &OuterMany, V(&OuterManyOurs), Kind::kPure, 1, {inner()}), GenFew}}, &t,
                fits);
        Row("the same 5,000 entries with the default record: compared (SAME), every entry counted",
            v.kind == Verdict::kSame && Has(t, "inner 20000 (with 2 arguments)"), t);
        v = Run({{RegCalls("calls_many_late", &OuterMany, V(&OuterManyOursLate), Kind::kPure, 1, {inner()}), GenFew}},
                &t, fits);
        Row("ours gives a callee another argument only at entry 4,501, the result the same: DIFFERENT, by the record "
            "alone",
            v.kind == Verdict::kDifferent && Has(t, "call 4501: the original"), t);
        many.maxEvents = 5000;
        v = Run({{RegCalls("calls_many_edge", &OuterMany, V(&OuterManyOursLate), Kind::kPure, 1, {inner()}), GenFew}},
                &t, many);
        Row("a record of exactly as many entries as the call makes: compared, the late argument caught (DIFFERENT)",
            v.kind == Verdict::kDifferent && Has(t, "call 4501: the original"), t);
        many.maxEvents = 4999;
        v = Run({{RegCalls("calls_many_short", &OuterMany, V(&OuterManyOurs), Kind::kPure, 1, {inner()}), GenFew}},
                &t, many);
        Row("a record one entry short of the call: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "more calls than the record holds (4999)"), t);
        g_innerCalls = 2;
    }
    // ---- a try-out: the inputs of a named function end once it is caught, and only then
    {
        const Replaced *innerRight = Reg("try_inner", &InnerR, reinterpret_cast<const void *>(&InnerROurs), Cdecl(2),
                                         Kind::kPure, {}, 0xffffffffu, 0);
        TestOptions o;
        o.alsoRegistered = {innerRight};
        const auto outer = [&](const char *name, int(__cdecl *ours)(int), int marks) {
            return TestFunction{RegCalls(name, &OuterR, V(ours), Kind::kPure, marks, {Ours(*innerRight)}), GenTo200};
        };
        const auto leaf = [](const char *name, auto *original, auto *ours) {
            return TestFunction{Reg(name, original, reinterpret_cast<const void *>(ours), Cdecl(1), Kind::kPure, {},
                                    0xffffffffu, 0),
                                GenTo200};
        };
        const auto apart = [&] { return Has(v.line, "TRY-OUT: ") && !Has(t, "OFFLINE:") && Has(t, v.line.c_str()); };
        o.tryOut = {"try_leaf"};
        v = Run({leaf("try_leaf", &NoFault, &TryWrongAt4)}, &t, o);
        Row("try-out: a function that calls no other ends at its first difference, the line is TRY-OUT's own",
            v.kind == Verdict::kDifferent && apart() && Column(t, "try_leaf", 2) == 4 && Column(t, "try_leaf", 6) == 1,
            t);
        o.tryOut = {"try_same"};
        v = Run({leaf("try_same", &NoFault, &NoFault)}, &t, o);
        Row("try-out: without a difference every input is compared, and SAME is TRY-OUT's own line too",
            v.kind == Verdict::kSame && apart() && Column(t, "try_same", 2) == 200, t);
        o.tryOut = {"try_calls"};
        v = Run({outer("try_calls", &TryWrong, 0)}, &t, o);
        Row("try-out: a function that calls others ends once a callee of ours was entered: DIFFERENT",
            v.kind == Verdict::kDifferent && apart() && Column(t, "try_calls", 2) == 1 &&
                Has(t, "try_calls: every registration ours: 1 compared calls, 1 differences; entries of registrations "
                       "that led to our implementations: 1\n"),
            t);
        o.tryOut = {"try_no_call"};
        v = Run({outer("try_no_call", &TryWrongNoCall, 0)}, &t, o);
        Row("try-out: ours never enters a callee of ours: the second pass goes on to the last input, INVALID",
            v.kind == Verdict::kInvalid && apart() && Column(t, "try_no_call", 2) == 1 &&
                Has(v.line, "no entry led to our implementation of a callee") &&
                Has(t, "try_no_call: every registration ours: 200 compared calls, 200 differences"),
            t);
        o.tryOut = {"try_late_call"};
        v = Run({outer("try_late_call", &TryWrongLateCall, 0)}, &t, o);
        Row("try-out: ours enters the callee at the 40th input only: the second pass goes on until then, DIFFERENT",
            v.kind == Verdict::kDifferent && apart() &&
                Has(t, "try_late_call: every registration ours: 40 compared calls, 40 differences"),
            t);
        o.tryOut = {"try_stuck"};
        v = Run({leaf("try_stuck", &ForeverOn3, &TryWrongAt4)}, &t, o);
        Row("try-out: the original stuck once before the difference: goes on until that is under 1%, DIFFERENT",
            v.kind == Verdict::kDifferent && apart() && Column(t, "try_stuck", 2) == 100 &&
                Column(t, "try_stuck", 9) == 1,
            t);
        v = Run({TestFunction{RegCalls("try_stuck", &TryStuckOnFirst, V(&TryWrong), Kind::kPure, 0,
                                       {Ours(*innerRight)}),
                              GenTo200}},
                &t, o);
        Row("try-out: the original stuck on the first input: the second pass too goes on until that is under 1%",
            v.kind == Verdict::kDifferent && apart() && Column(t, "try_stuck", 2) == 100 &&
                Has(t, "try_stuck: every registration ours: 99 compared calls, 99 differences"),
            t);
        o.tryOut = {"try_faults"};
        v = Run({leaf("try_faults", &NoFault, &TryFaults)}, &t, o);
        Row("try-out: ours faults on every input (nothing compared): to the last input, INVALID",
            v.kind == Verdict::kInvalid && apart() && Column(t, "try_faults", 2) == 200 &&
                Has(v.line, "try_faults was compared 0 times"),
            t);
        o.tryOut = {"try_named"};
        v = Run({leaf("try_named", &NoFault, &TryWrongAt4), leaf("try_other", &NoFault, &TryWrongAt4)}, &t, o);
        Row("try-out: another function of the run, not named, is compared to its end (also with a difference)",
            v.kind == Verdict::kDifferent && Column(t, "try_named", 2) == 4 && Column(t, "try_other", 2) == 200, t);
        o.tryOut = {"try_typo"};
        v = Run({leaf("try_leaf", &NoFault, &TryWrongAt4)}, &t, o);
        Row("try-out: a name no registration has: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "a try-out of try_typo, which is no registration of the build"), t);
        o.tryOut.clear();
        v = Run({outer("try_not", &TryWrongNoCall, 0)}, &t, o);
        Row("  ... and without a try-out the same run goes to its end: 200 differences, INVALID, the ordinary line",
            v.kind == Verdict::kInvalid && Has(v.line, "OFFLINE: INVALID") && Column(t, "try_not", 6) == 200, t);
        // Each entry patch is looked at after all of them were written.
        TestOptions skew;
        skew.calleeArgs = {{"image_add", 2}};
        skew.skewPatch = true;
        v = Run({{RegCalls("patch_skewed", &OuterImage, V(&OuterImageOurs), Kind::kPure, 1,
                           {Twice(SiteAt("image_add", kCode))}),
                  GenAB}},
                &t, skew);
        Row("an entry patch that does not lead to its stub (a test switch): INVALID, nothing compared",
            v.kind == Verdict::kInvalid && Has(v.line, "the entry of image_add does not start with the patch's jump") &&
                Column(t, "patch_skewed", 2) == 0,
            t);
        // The check for enough address space, before the first comparison.
        o.roomExtra = 0x70000000;
        v = Run({leaf("room", &NoFault, &NoFault)}, &t, o);
        Row("not enough address space left once everything is read: INVALID, nothing compared",
            v.kind == Verdict::kInvalid && Has(v.line, "not enough address space") && Column(t, "room", 2) == 0, t);
    }
    // ---- imports a call goes on from, the allocation model, memory handed in
    {
        TestOptions o;
        o.models = {{ImportModel::kValue, "fake!_gamma@8", 0x1234}};
        v = Run({{Reg("import_goes_on", &UsesGamma, reinterpret_cast<const void *>(&UsesGammaOurs), Cdecl(1),
                      Kind::kPure, {}, 0xffffffffu, 1),
                  GenAB}},
                &t, o);
        Row("an import with a model: the call goes on with its value, its arguments off the stack (SAME, counted)",
            v.kind == Verdict::kSame && text("import_goes_on: imports the calls went on from: 200") &&
                Column(t, "import_goes_on", 8) == 0,
            t);
        v = Run({{Reg("import_args", &UsesGamma, reinterpret_cast<const void *>(&UsesGammaOtherArg), Cdecl(1),
                      Kind::kPure, {}, 0xffffffffu, 1),
                  GenAB}},
                &t, o);
        Row("ours gives an import another argument, the result the same: DIFFERENT, by the record alone",
            v.kind == Verdict::kDifferent &&
                text("(call 1: the original fake.dll!_gamma@8(6, 5), ours fake.dll!_gamma@8(6, 4))") &&
                !text("eax differs"),
            t);
        v = Run({{Reg("import_no_model", &UsesGamma, reinterpret_cast<const void *>(&UsesGammaOurs), Cdecl(1),
                      Kind::kPure, {}, 0xffffffffu, 1),
                  GenAB}},
                &t);
        Row("the same import without a model ends the call: nothing compared, INVALID",
            v.kind == Verdict::kInvalid && Column(t, "import_no_model", 8) == 200, t);
        v = Run({{Reg("allocates", &Allocates, reinterpret_cast<const void *>(&AllocatesOurs), Cdecl(1),
                      Kind::kStateful, Declared(), 0xffffffffu, 1),
                  GenAB}},
                &t);
        Row("both allocate and write the block: the same address in both sides, the block is the call's own (SAME)",
            v.kind == Verdict::kSame && text("allocates: imports the calls went on from: 200"), t);
        v = Run({{Reg("allocates_wrong", &Allocates, reinterpret_cast<const void *>(&AllocatesWrong), Cdecl(1),
                      Kind::kStateful, Declared(), 0xffffffffu, 1),
                  GenAB}},
                &t);
        Row("ours writes another value into the block it allocated: DIFFERENT at the block",
            v.kind == Verdict::kDifferent && text("the memory written differs") && text("byte 0x00530000"), t);
        TestOptions skew;
        skew.skewAllocation = true;
        v = Run({{Reg("allocation_skew", &Allocates, reinterpret_cast<const void *>(&AllocatesOurs), Cdecl(1),
                      Kind::kStateful, Declared(), 0xffffffffu, 1),
                  GenAB}},
                &t, skew);
        Row("the allocation model gives the two sides different addresses (a test switch): INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "gave the two sides different values"), t);
        {
            const Verdict zero = Run({{Reg("alloc_zero", &AllocZeroRead, reinterpret_cast<const void *>(&AllocZeroReadOurs),
                                           Cdecl(1), Kind::kStateful, Declared(), 0xffffffffu, 1),
                                       GenAB}},
                                     &t);
            const std::string zeroText = t;
            v = Run({{Reg("alloc_plain", &AllocPlainRead, reinterpret_cast<const void *>(&AllocPlainReadOurs), Cdecl(1),
                          Kind::kStateful, Declared(), 0xffffffffu, 1),
                      GenAB}},
                    &t);
            Row("a block allocated with HEAP_ZERO_MEMORY reads 0, without it the model's fill (ours gives back 0 and "
                "0xcdcdcdcd): SAME both",
                zero.kind == Verdict::kSame && v.kind == Verdict::kSame && Has(zeroText, "alloc_zero: imports the calls went on from: 200") &&
                    text("alloc_plain: imports the calls went on from: 200"),
                zeroText + t);
        }
        {
            // Memory committed in the gap between the image and the memory after it: a write just past the image's
            // end would no longer fault, so that memory is not used and nothing is compared.
            const DWORD gap = ArenaBase(kBase, kSize) - kArenaGap;
            void *p = VirtualAlloc(reinterpret_cast<void *>(static_cast<std::uintptr_t>(gap)), 0x1000, MEM_COMMIT,
                                   PAGE_READWRITE);
            const bool committed = p == reinterpret_cast<void *>(static_cast<std::uintptr_t>(gap));
            v = Run({{Reg("gap_committed", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, {},
                          0xffffffffu, 2),
                      GenAB}},
                    &t);
            const Verdict withGap = v;
            if (committed) {
                VirtualFree(p, 0x1000, MEM_DECOMMIT);
            }
            v = Run({{Reg("gap_closed", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, {},
                          0xffffffffu, 2),
                      GenAB}},
                    &t);
            Row("a page committed in the gap before the memory after the image: INVALID (that memory is not used); "
                "the gap no memory again: SAME",
                committed && withGap.kind == Verdict::kInvalid &&
                    Has(withGap.line, "the range after the image is not reserved") && v.kind == Verdict::kSame,
                withGap.line + "\n" + t);
        }
        v = Run({{Reg("arena_unowned", &WArena, reinterpret_cast<const void *>(&WArenaOurs), Cdecl(1),
                      Kind::kStateful, Declared(), 0u, 1),
                  GenAB}},
                &t);
        Row("both write memory after the image that nobody was handed: INVALID (range)",
            v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range:"), t);
        v = Run({{Reg("fills_buffer", &Fills, reinterpret_cast<const void *>(&FillsOurs), Cdecl(2), Kind::kStateful,
                      Declared(), 0u, 1),
                  GenBuffer}},
                &t);
        Row("a pointer argument: both fill the memory handed in (SAME, the memory as it was afterwards)",
            v.kind == Verdict::kSame && Column(t, "fills_buffer", 3) == 200, t);
        v = Run({{Reg("fills_wrong", &Fills, reinterpret_cast<const void *>(&FillsWrong), Cdecl(2), Kind::kStateful,
                      Declared(), 0u, 1),
                  GenBuffer}},
                &t);
        Row("ours fills it with one wrong value: DIFFERENT at that byte",
            v.kind == Verdict::kDifferent && text("byte 0x00430004"), t);
        g_declareBuffer = false;
        v = Run({{Reg("fills_undeclared", &Fills, reinterpret_cast<const void *>(&FillsOurs), Cdecl(2),
                      Kind::kStateful, Declared(), 0u, 1),
                  GenBuffer}},
                &t);
        g_declareBuffer = true;
        Row("the same memory not handed in as the call's own: INVALID (range)",
            v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range:"), t);
        for (const DWORD bytes : {0x2000u, 0x1fffu}) {
            g_pageBuffer = bytes;
            v = Run({{Reg("fills_pages", &FillsPages, reinterpret_cast<const void *>(&FillsPagesOurs), Cdecl(2),
                          Kind::kStateful, Declared(), 0u, 1),
                      GenPageBuffer}},
                    &t);
            if (bytes == 0x2000) {
                Row("two whole pages of memory handed in, both fill them: SAME", v.kind == Verdict::kSame, t);
            }
            else {
                Row("  ... handed in without their last byte: INVALID (range)",
                    v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range:"), t);
            }
        }
        for (const u32 bytes : {0x2000u, 0x1ff0u}) {
            g_blockBytes = bytes;
            v = Run({{Reg("allocates_pages", &AllocatesPages, reinterpret_cast<const void *>(&AllocatesPagesOurs),
                          Cdecl(1), Kind::kStateful, Declared(), 0xffffffffu, 1),
                      GenAB}},
                    &t);
            if (bytes == 0x2000) {
                Row("two whole pages of a block allocated in the call, both fill them: SAME", v.kind == Verdict::kSame,
                    t);
            }
            else {
                Row("  ... the block 16 bytes shorter: INVALID (range)",
                    v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range:"), t);
            }
        }
        g_bufferInImage = true;
        v = Run({{Reg("buffer_in_image", &Fills, reinterpret_cast<const void *>(&FillsOurs), Cdecl(2),
                      Kind::kStateful, Declared(), 0u, 1),
                  GenBuffer}},
                &t);
        g_bufferInImage = false;
        Row("an input that hands in memory of the image as the call's own: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "not scratch memory"), t);
    }
    // ---- the edges
    v = Run({{Reg("past_the_end", &WPastEnd, reinterpret_cast<const void *>(&WPastEndOurs), Cdecl(1),
                  Kind::kStateful, Declared(), 0u, 1),
              GenAB}},
            &t);
    Row("a write just past the image's end faults in both sides (it does not reach the memory after it)",
        v.kind == Verdict::kSame && Column(t, "past_the_end", 7) == 4, t);
    v = Run({{Reg("tool_state", &WToolState, reinterpret_cast<const void *>(&WToolStateOurs), Cdecl(1),
                  Kind::kStateful, Declared(), 0u, 1),
              GenAB}},
            &t);
    Row("both sides write into the tool's own memory: INVALID, the run ends",
        v.kind == Verdict::kInvalid && Has(v.line, "sentinel"), t);
    v = Run({{Reg("slow_both", &Slow, reinterpret_cast<const void *>(&SlowerOurs), Cdecl(1), Kind::kPure, {},
                  0xffffffffu, 1),
              GenFew}},
            &t);
    Row("the original needs most of the time limit and ours a little more than the limit: not \"ours is stuck\" (SAME)",
        v.kind == Verdict::kSame && Column(t, "slow_both", 3) == 4, t);
    {
        g_count = 2000;
        const DWORD t0 = GetTickCount();
        v = Run({{Reg("mostly_stuck", &Forever, reinterpret_cast<const void *>(&Forever), Cdecl(1), Kind::kPure, {},
                      0xffffffffu, 0),
                  GenAB}},
                &t);
        const DWORD took = GetTickCount() - t0;
        g_count = 200;
        Row("2000 inputs on which the original never returns: INVALID after a few time limits, not after 2000",
            v.kind == Verdict::kInvalid && Has(v.line, "stuck in more than 1%") && took < 20000 &&
                Column(t, "mostly_stuck", 9) == 8,
            t);
    }
    {
        TestOptions o;
        o.generic = true;
        v = Run({{Reg("generic_pure", &FarProbe, reinterpret_cast<const void *>(&FarProbeOurs), Cdecl(1), Kind::kPure,
                      {}, 0xffffffffu, 1),
                  GenAB},
                 {Reg("generic_writes", &FarProbe, reinterpret_cast<const void *>(&FarProbeOurs), Cdecl(1),
                      Kind::kStateful, Declared(), 0xffffffffu, 1),
                  GenAB}},
                &t, o);
        Row("the generic inputs: far arguments for a function that writes nothing, none for one that writes memory",
            Column(t, "generic_pure", 7) > 1000 && Column(t, "generic_writes", 7) == 0 &&
                Column(t, "generic_writes", 3) == 20000,
            t);
    }
    // ---- a trial: the image's function against itself, and against itself with one jump turned
    {
        TestOptions o;
        o.trial = true;
        v = Run({{RegAt("trial_self", kImageBranch, reinterpret_cast<const void *>(kImageBranch), Cdecl(1),
                        Kind::kStateful, 0),
                  GenTo200}},
                &t, o);
        const bool self = v.kind != Verdict::kInvalid && v.kind != Verdict::kDifferent &&
                          Column(t, "trial_self", 3) == 200 && Column(t, "trial_self", 6) == 0;
        const std::string selfText = t;
        o.trialPatchAt = kImageBranch + 7; // jl +6 (7c 06) into jge (7d 06)
        o.trialOld = {0x7c, 0x06};
        o.trialNew = {0x7d, 0x06};
        v = Run({{RegAt("trial_turned", kImageBranch, reinterpret_cast<const void *>(kImageBranch), Cdecl(1),
                        Kind::kStateful, 0),
                  GenTo200}},
                &t, o);
        Row("a trial of the image's function: against itself no difference; with one jump turned while the second "
            "side runs DIFFERENT, the image as it was afterwards",
            self && v.kind == Verdict::kDifferent && Has(t, "eax differs: args 1 ") &&
                Column(t, "trial_turned", 6) == 200,
            selfText + t);
    }
    // ---- the original's code measured
    {
        TestOptions o;
        o.coverage = true;
        v = Run({{RegAt("cover", kImageBranch, reinterpret_cast<const void *>(&NoFaultOurs), Cdecl(1), Kind::kPure, 1),
                  GenFrom1}},
                &t, o);
        Row("coverage, arguments 1 .. 50: three of the five straight runs reached, the two others named",
            v.kind == Verdict::kSame && Has(v.line, "COVERAGE: MEASURED (3 of 5 ") &&
                text("cover: never reached: 0x401039+6 0x401043+3"),
            t);
        v = Run({{RegAt("cover", kImageBranch, reinterpret_cast<const void *>(&NoFaultOurs), Cdecl(1), Kind::kPure, 1),
                  GenAB}},
                &t, o);
        Row("coverage, arguments 0 .. 49: the run that faults is reached only in calls that did not return",
            v.kind == Verdict::kSame && Has(v.line, "COVERAGE: MEASURED (3 of 5 ") &&
                text("cover: never reached: 0x401039+6\n") &&
                text("cover: reached only in calls that did not return: 0x401043+3"),
            t);
        v = Run({{RegAt("cover", kImageBranch, reinterpret_cast<const void *>(&NoFaultOurs), Cdecl(1), Kind::kPure, 1),
                  GenTo200}},
                &t, o);
        Row("coverage, arguments 1 .. 200: four of five, the image as it was afterwards",
            v.kind == Verdict::kSame && Has(v.line, "COVERAGE: MEASURED (4 of 5 ") &&
                text("cover: never reached: 0x401043+3\n"),
            t);
        v = Run({{Reg("cover_elsewhere", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, {},
                      0xffffffffu, 2),
                  GenAB}},
                &t, o);
        Row("coverage of code that is not in the image: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "COVERAGE: INVALID"), t);
    }
    // ---- once-only registrations: an Effect callee
    {
        const core::site::Site &show = SiteAt("show", static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(&Show)));
        const auto once = [&](const char *name, int(__cdecl *orig)(int), int(__cdecl *ours)(int), Kind kind,
                              std::vector<Callee> callees) {
            return TestFunction{RegWritesCalls(name, orig, V(ours), kind, Declared(), std::move(callees)), GenAB};
        };
        TestOptions o;
        o.kindRules = true;
        v = Run({once("effect_same", &EOrig, &EOurs, Kind::kOnce, {Effect(show, Cdecl(2), Value, Bytes(8))})}, &t, o);
        Row("an Effect callee that writes outside the declared memory: counted, not judged (SAME); its arguments "
            "compared from the registration, a pointer by the bytes it points to",
            v.kind == Verdict::kSame && Has(t, "effect_same: Effect callees: the original entered 200; they changed ") &&
                !Has(t, "they changed 0 byte(s)") && Has(t, "show 200 (with 2 arguments)") &&
                Has(t, " once "),
            t);
        TestOptions plain;
        plain.calleeArgs = {{"show", 2}};
        v = Run({once("effect_as_twice", &EOrig, &EOurs, Kind::kStateful, {Twice(show)})}, &t, plain);
        Row("the same callee as Twice of a stateful registration: its write is judged, INVALID (range), as before",
            v.kind == Verdict::kInvalid && Has(v.line, "range: effect_as_twice wrote outside its declared memory"), t);
        v = Run({once("own_before", &EOrigOwnBefore, &EOursOwnBefore, Kind::kOnce,
                      {Effect(show, Cdecl(2), Value, Bytes(8))})},
                &t, o);
        Row("the once-only function itself writes outside its declared memory before the Effect callee: INVALID "
            "(range)",
            v.kind == Verdict::kInvalid && Has(v.line, "range: own_before wrote outside its declared memory"), t);
        v = Run({once("own_after", &EOrigOwnAfter, &EOursOwnAfter, Kind::kOnce,
                      {Effect(show, Cdecl(2), Value, Bytes(8))})},
                &t, o);
        Row("  ... after it returned: INVALID (range) too",
            v.kind == Verdict::kInvalid && Has(v.line, "range: own_after wrote outside its declared memory"), t);
        v = Run({once("own_over", &EOrigOwnOver, &EOursOwnOver, Kind::kOnce,
                      {Effect(show, Cdecl(2), Value, Bytes(8))})},
                &t, o);
        Row("  ... the very bytes the Effect callee wrote, changed again by the function afterwards: INVALID (range)",
            v.kind == Verdict::kInvalid && Has(v.line, "range: own_over wrote outside its declared memory"), t);
        v = Run({once("effect_ours_own", &EOrig, &EOursOwnBefore, Kind::kOnce,
                      {Effect(show, Cdecl(2), Value, Bytes(8))})},
                &t, o);
        Row("only ours writes outside the declared memory around the Effect callee: DIFFERENT",
            v.kind == Verdict::kDifferent, t);
        v = Run({once("effect_value", &EOrig, &EOurs, Kind::kOnce, {Effect(show, Cdecl(2), Value, Value)})}, &t, o);
        Row("the pointer argument compared by value (ours hands the same bytes in from another place): DIFFERENT, "
            "by the record of the calls alone",
            v.kind == Verdict::kDifferent && Has(t, "the calls made differ, the result is the same") &&
                !Has(t, "the memory written differs"),
            t);
        v = Run({once("effect_bytes", &EOrig, &EOursOtherBytes, Kind::kOnce,
                      {Effect(show, Cdecl(2), Value, Bytes(8))})},
                &t, o);
        Row("the bytes the pointer points to differ (the callee does not read that one): DIFFERENT, by the record "
            "alone",
            v.kind == Verdict::kDifferent && Has(t, "the calls made differ, the result is the same") &&
                !Has(t, "the memory written differs"),
            t);
        v = Run({once("effect_ignore", &EOrig, &EOursOtherBytes, Kind::kOnce,
                      {Effect(show, Cdecl(2), Value, Ignore)})},
                &t, o);
        Row("  ... with that argument not compared at all: not seen (SAME)", v.kind == Verdict::kSame, t);
        v = Run({once("effect_id", &EOrig, &EOursOtherId, Kind::kOnce, {Effect(show, Cdecl(2), Value, Bytes(8))})},
                &t, o);
        Row("ours gives the Effect callee another value: DIFFERENT", v.kind == Verdict::kDifferent, t);
        v = Run({once("effect_twice", &EOrig, &EOursTwice, Kind::kOnce, {Effect(show, Cdecl(2), Value, Bytes(8))})},
                &t, o);
        Row("ours enters the Effect callee twice: DIFFERENT", v.kind == Verdict::kDifferent, t);
        v = Run({once("effect_in_stateful", &EOrig, &EOurs, Kind::kStateful,
                      {Effect(show, Cdecl(2), Value, Bytes(8))})},
                &t, o);
        Row("an Effect callee in a stateful registration: INVALID (the registrations' kinds, as the game's install)",
            v.kind == Verdict::kInvalid && Has(v.line, "the registrations:") && Has(v.line, "only a once-only"), t);
        const Replaced *innerOnce = RegWritesCalls("inner_once", &EOrig, V(&EOurs), Kind::kOnce, Declared(),
                                                   {Effect(show, Cdecl(2), Value, Bytes(8))});
        TestOptions both = o;
        both.alsoRegistered = {innerOnce};
        v = Run({once("outer_of_once", &EOuter, &EOuterOurs, Kind::kStateful, {Ours(*innerOnce)})}, &t, both);
        Row("a stateful registration that calls a once-only one: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "must be once-only itself"), t);
        TestOptions pureRule;
        pureRule.kindRules = true;
        pureRule.calleeArgs = {{"inner", 2}};
        v = Run({{RegCalls("pure_twice", &OuterOrig, V(&OuterOurs), Kind::kPure, 1, {inner()}), GenAB}}, &t,
                pureRule);
        Row("a pure registration with a callee that runs twice, in a run that judges the kinds: INVALID (the game's "
            "install would refuse it)",
            v.kind == Verdict::kInvalid && Has(v.line, "is pure but calls"), t);
    }
    // ---- the address of a local an Effect callee leaves in a global (StackAddress)
    {
        const auto at = [](int(__cdecl *f)(int)) { return static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(f)); };
        const core::site::Site &show = SiteAt("leave_show", at(&LeaveShow));
        const core::site::Site &show2 = SiteAt("leave_show2", at(&LeaveShow2));
        // (Each registration lists only the Effect callee it enters: one never entered would be INCOMPLETE.)
        const core::site::Site &outer = SiteAt("leave_outer", at(&LeaveOuter));
        const core::site::Site &between = SiteAt("leave_between", at(&LeaveBetween));
        const core::site::Site &escape = SiteAt("leave_escape", at(&LeaveEscape));
        const auto many = [&](const char *name, int(__cdecl *orig)(int), int(__cdecl *ours)(int), Kind kind,
                              std::vector<Callee> callees) {
            return TestFunction{RegWritesCalls(name, orig, V(ours), kind, Declared(), std::move(callees)), GenAB};
        };
        const auto one = [&](const char *name, int(__cdecl *orig)(int), int(__cdecl *ours)(int), bool second) {
            return TestFunction{RegWritesCalls(name, orig, V(ours), Kind::kOnce, Declared(),
                                               {second ? Effect(show2, Cdecl(1), Value) : Effect(show, Cdecl(1), Value)}),
                                GenAB};
        };
        const DWORD dword = kData + 410 * 4, declared = kData + 15 * 4;
        TestOptions none, listed, other, inDeclared, byOther;
        none.kindRules = listed.kindRules = other.kindRules = inDeclared.kindRules = byOther.kindRules = true;
        listed.stackAddresses = {{dword, "leave_show"}};
        other.stackAddresses = {{dword + 8, "leave_show"}};
        inDeclared.stackAddresses = {{declared, "leave_show"}};
        const TestFunction same =
            one("leave_same", &LeaveOrig<kLeaveLocal, 0, 410, 0>, &LeaveOurs<kLeaveLocal, 0, 410, 0>, false);
        v = Run({same}, &t, listed);
        Row("an Effect callee leaves its local's address in a listed dword: the number differs, the same local: SAME, "
            "counted and printed with the address",
            v.kind == Verdict::kSame &&
                Has(t, "leave_same: STACK ADDRESS LEFT at 0x00403668 by leave_show: ") &&
                Has(t, "in 200 call(s), with every registration ours 200"),
            t);
        v = Run({same}, &t, none);
        Row("  ... with nothing listed: DIFFERENT, and the difference says what it looks like",
            v.kind == Verdict::kDifferent && Has(t, "a stack address an Effect callee left at 0x00403668?") &&
                !Has(t, "STACK ADDRESS LEFT"),
            t);
        v = Run({same}, &t, other);
        Row("  ... the same distance from the entry, another dword listed: DIFFERENT",
            v.kind == Verdict::kDifferent && Has(t, "a stack address an Effect callee left at 0x00403668?"), t);
        v = Run({one("leave_next", &LeaveOrig<kLeaveLocal, 0, 410, 0>, &LeaveOurs<kLeaveNext, 0, 410, 0>, false)}, &t,
                listed);
        Row("  ... the distance from the entry one more in ours: DIFFERENT",
            v.kind == Verdict::kDifferent && !Has(t, "STACK ADDRESS LEFT"), t);
        v = Run({one("leave_constant", &LeaveOrig<kLeaveLocal, 0, 410, 0>, &LeaveOurs<kLeaveConstant, 0, 410, 0>,
                     false)},
                &t, listed);
        Row("  ... a stack address in the original's side, another number in ours: DIFFERENT",
            v.kind == Verdict::kDifferent && !Has(t, "STACK ADDRESS LEFT"), t);
        v = Run({one("leave_argument", &LeaveOrig<kLeaveArgument, 0, 410, 0>, &LeaveOurs<kLeaveArgument, 0, 410, 0>,
                     false)},
                &t, listed);
        Row("  ... listed, the same distance, but above the entry (the callee's argument, its caller's side): "
            "DIFFERENT",
            v.kind == Verdict::kDifferent && !Has(t, "STACK ADDRESS LEFT"), t);
        v = Run({one("leave_far", &LeaveOrig<kLeaveFar, 0, 410, 0>, &LeaveOurs<kLeaveFar, 0, 410, 0>, false)}, &t,
                listed);
        Row("  ... listed, the same distance, below the thread's stack: DIFFERENT",
            v.kind == Verdict::kDifferent && !Has(t, "STACK ADDRESS LEFT"), t);
        v = Run({one("leave_neighbours", &LeaveOrig<kLeaveLocal, 0, 410, 0>, &LeaveOurs<kLeaveLocal, 7, 410, 0>,
                     false)},
                &t, listed);
        Row("  ... the words on either side of the listed dword differ too: DIFFERENT (at the first of them)",
            v.kind == Verdict::kDifferent && Has(t, "first different byte 0x00403664"), t);
        v = Run({one("leave_after", &LeaveOrig<kLeaveLocal, 0, 410, 0>, &LeaveOurs<kLeaveLocal, 8, 410, 0>, false)}, &t,
                listed);
        Row("  ... the word after the listed dword differs too: DIFFERENT (there)",
            v.kind == Verdict::kDifferent && Has(t, "first different byte 0x0040366c"), t);
        v = Run({one("leave_own_after", &LeaveOrig<kLeaveLocal, 0, 15, 2>, &LeaveOurs<kLeaveLocal, 0, 15, 2>, false)},
                &t, inDeclared);
        Row("  ... the function itself changes the listed dword after the callee left it (a declared one, the same "
            "change in both sides): DIFFERENT",
            v.kind == Verdict::kDifferent && !Has(t, "STACK ADDRESS LEFT"), t);
        v = Run({one("leave_own_before", &LeaveOrig<kLeaveNothing, 0, 15, 1>, &LeaveOurs<kLeaveNothing, 0, 15, 1>,
                     false)},
                &t, inDeclared);
        Row("  ... left by something that is not an Effect callee, before one ran and wrote on the same page: "
            "DIFFERENT",
            v.kind == Verdict::kDifferent && !Has(t, "STACK ADDRESS LEFT"), t);
        v = Run({one("leave_declared", &LeaveOrig<kLeaveLocal, 0, 15, 0>, &LeaveOurs<kLeaveLocal, 0, 15, 0>, false)},
                &t, inDeclared);
        Row("  ... (for the two above: left in that dword by the callee alone: SAME)",
            v.kind == Verdict::kSame && Has(t, "STACK ADDRESS LEFT at 0x0040303c"), t);
        const TestFunction second =
            one("leave_by_other", &LeaveOrig<kLeaveLocal, 0, 410, 3>, &LeaveOurs<kLeaveLocal, 0, 410, 3>, true);
        TestOptions wrongCallee = listed;
        wrongCallee.alsoRegistered = {same.reg}; // (leave_show is an Effect callee of the build)
        v = Run({second}, &t, wrongCallee);
        Row("  ... in the listed dword, but by another Effect callee than the listed one: DIFFERENT",
            v.kind == Verdict::kDifferent && Has(t, "a stack address an Effect callee left at 0x00403668?"), t);
        byOther.stackAddresses = {{dword, "leave_show2"}};
        v = Run({second}, &t, byOther);
        Row("  ... (with that one listed: SAME)",
            v.kind == Verdict::kSame && Has(t, "STACK ADDRESS LEFT at 0x00403668 by leave_show2"), t);
        v = Run({one("leave_two", &LeaveOrig<kLeaveTwo, 0, 410, 0>, &LeaveOurs<kLeaveTwo, 0, 410, 0>, false)}, &t,
                listed);
        Row("  ... the same local's address left in the listed dword and in another one: DIFFERENT, at the other",
            v.kind == Verdict::kDifferent && Has(t, "first different byte 0x00403670"), t);
        v = Run({one("leave_page", &LeaveOrig<kLeaveLocal, 0, 410, 0>, &LeaveOurs<kLeaveLocal, 9, 410, 0>, false)}, &t,
                listed);
        Row("  ... a word of another page differs too: DIFFERENT (there)",
            v.kind == Verdict::kDifferent && Has(t, "first different byte 0x00407000"), t);
        TestOptions across = listed;
        across.stackAddresses = {{kLeaveAcross, "leave_show"}};
        v = Run({one("leave_across", &LeaveOrig<kLeaveUnaligned, 0, 410, 0>, &LeaveOurs<kLeaveUnaligned, 0, 410, 0>,
                     false)},
                &t, across);
        Row("  ... in a listed dword that is not aligned and lies over two pages: SAME",
            v.kind == Verdict::kSame && Has(t, "STACK ADDRESS LEFT at 0x00403ffe by leave_show: ") &&
                Has(t, "in 200 call(s)"),
            t);
        v = Run({one("leave_later", &LeaveOrig<kLeaveLocal, 0, 410, 4>, &LeaveOurs<kLeaveLocal, 0, 410, 5>, false)}, &t,
                listed);
        Row("  ... the callee entered again afterwards, in ours deeper, and leaving it alone: judged by the entry "
            "during which it was left: SAME",
            v.kind == Verdict::kSame && Has(t, "STACK ADDRESS LEFT"), t);
        g_leaveShift = 0u - LeaveDepth();
        v = Run({one("leave_shifted", &LeaveOrig<kLeaveLocal, 0, 410, 4>, &LeaveOurs<kLeaveShifted, 0, 410, 5>, false)},
                &t, listed);
        Row("  ... another local in ours, at the same distance from the later entry only: DIFFERENT",
            v.kind == Verdict::kDifferent && !Has(t, "STACK ADDRESS LEFT"), t);
        const TestFunction nested =
            many("leave_nested", &LeaveOrig<kLeaveLocal, 0, 410, 6>, &LeaveOurs<kLeaveLocal, 0, 410, 6>, Kind::kOnce,
                 {Effect(outer, Cdecl(1), Value), Effect(show, Cdecl(1), Value)});
        TestOptions byOuter = listed;
        byOuter.stackAddresses = {{dword, "leave_outer"}};
        v = Run({nested}, &t, byOuter);
        Row("  ... left by an Effect callee inside another one, the outer one listed: SAME",
            v.kind == Verdict::kSame && Has(t, "STACK ADDRESS LEFT at 0x00403668 by leave_outer"), t);
        v = Run({nested}, &t, listed);
        Row("  ... the inner one listed: DIFFERENT, and the difference says it is listed",
            v.kind == Verdict::kDifferent && !Has(t, "STACK ADDRESS LEFT") && Has(t, "listed, but not every condition"),
            t);
        v = Run({one("leave_fault", &LeaveOrig<kLeaveLocal, 0, 410, 7>, &LeaveOurs<kLeaveLocal, 0, 410, 7>, false)}, &t,
                listed);
        Row("  ... both sides fault afterwards in half of the calls, at the same place: DIFFERENT, those (only a call "
            "that returned may count as the same)",
            v.kind == Verdict::kDifferent && Has(t, "ours fault (read 00000020"), t);
        v = Run({one("leave_stale", &LeaveOrig<kLeaveLocal, 0, 15, 8>, &LeaveOurs<kLeaveLocal, 0, 15, 8>, false)}, &t,
                inDeclared);
        Row("  ... left by the callee in one call, by something else in a call without it: DIFFERENT",
            v.kind == Verdict::kDifferent, t);
        v = Run({one("leave_ours_back", &LeaveOrig<kLeaveLocal, 0, 15, 0>, &LeaveOurs<kLeaveNext, 0, 15, 10>, false)}, &t,
                inDeclared);
        Row("  ... only ours changes it afterwards, to the very local: DIFFERENT",
            v.kind == Verdict::kDifferent && !Has(t, "STACK ADDRESS LEFT"), t);
        const TestFunction swapped =
            many("leave_swapped", &LeaveOrig<kLeaveBelow, 0, 410, 0>, &LeaveOurs<kLeaveBelow, 0, 410, 3>, Kind::kOnce,
                 {Effect(show, Cdecl(1), Value), Effect(show2, Cdecl(1), Value)});
        v = Run({swapped}, &t, listed);
        Row("  ... left by the listed callee in the original's side, by another at the same distance in ours: not "
            "counted as the same",
            v.kind == Verdict::kDifferent && !Has(t, "STACK ADDRESS LEFT"), t);
        TestOptions bothCallees = listed;
        bothCallees.stackAddresses = {{dword, "leave_show2"}, {dword, "leave_show"}};
        bothCallees.alsoRegistered = {second.reg};
        v = Run({same}, &t, bothCallees);
        Row("  ... the dword listed for two callees, left by the second one listed: SAME",
            v.kind == Verdict::kSame && Has(t, "STACK ADDRESS LEFT at 0x00403668 by leave_show: "), t);
        // A function that is not once-only and reaches the Effect callee through another function of the exe, in a run
        // that compares a once-only one too.
        TestOptions notOnce = inDeclared;
        notOnce.calleeArgs = {{"leave_between", 1}};
        v = Run({many("leave_once_one", &LeaveOrig<kLeaveLocal, 0, 15, 0>, &LeaveOurs<kLeaveLocal, 0, 15, 0>, Kind::kOnce,
                      {Effect(show, Cdecl(1), Value)}),
                 many("leave_stateful", &LeaveOrig<kLeaveLocal, 0, 15, 9>, &LeaveOurs<kLeaveLocal, 0, 15, 9>,
                      Kind::kStateful, {Twice(between)})},
                &t, notOnce);
        Row("  ... in a function that is not once-only: DIFFERENT",
            v.kind == Verdict::kDifferent && !Has(t, "leave_stateful: STACK ADDRESS LEFT"), t);
        TestOptions escaped;
        escaped.kindRules = true;
        v = Run({many("leave_escape", &LeaveEscapeOrig, &LeaveEscapeOurs, Kind::kOnce, {Effect(escape, Cdecl(1), Value)})},
                &t, escaped);
        Row("an Effect callee left without its return: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "left without its return"), t);
        TestOptions registered = listed;
        registered.kindRules = false;
        registered.alsoRegistered = {
            RegWritesCalls("leave_registered", &LeaveShow, V(&LeaveShow), Kind::kStateful, Declared(), {})};
        v = Run({same}, &t, registered);
        Row("an Effect callee that is a registration of the build too: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "is a registration of the build"), t);
        TestOptions overlap = listed;
        overlap.stackAddresses = {{dword, "leave_show"}, {dword - 3, "leave_show"}};
        v = Run({same}, &t, overlap);
        Row("two listed dwords that share a byte: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "shares bytes"), t);
        TestOptions tooMany = listed;
        tooMany.stackAddresses.clear();
        for (int i = 0; i < 17; ++i) {
            tooMany.stackAddresses.push_back({kData + 0x800 + 4 * static_cast<DWORD>(i), "leave_show"});
        }
        v = Run({same}, &t, tooMany);
        Row("more listed dwords than the tool follows: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "more stack addresses are allowed"), t);
        TestOptions arena = listed;
        arena.stackAddresses = {{dword, "leave_show"}, {ArenaBase(kBase, kSize), "leave_show"}};
        v = Run({same}, &t, arena);
        Row("a stack address listed in the memory after the image: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "which is not in the image"), t);
        TestOptions nobody = listed;
        nobody.stackAddresses = {{dword, "no_such_callee"}};
        v = Run({same}, &t, nobody);
        Row("a stack address listed for a callee no registration has as an Effect: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "no registration's Effect callee"), t);
        TestOptions outOfImage = listed;
        outOfImage.stackAddresses = {{kBase + kSize - 3, "leave_show"}};
        v = Run({same}, &t, outOfImage);
        Row("a stack address listed outside the image (three of its bytes inside): INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "which is not in the image"), t);
    }
    // ---- __thiscall: this on declared objects, a this that faults when there are none, caller buffers, a callee's
    // this
    {
        const auto dec = [](DWORD a) { return std::to_string(static_cast<unsigned long>(a)); };
        // A report as the game writes it ("calls": outside and inside the tick): the argument -5 .. 5; this from object lo to
        // object hi (addresses), or none, or between objects.
        const auto report = [&](const char *name, const std::string &thisRange) {
            return std::string("{\"format\":1,\"final\":true}\n{\"functions\":[{\"switch\":\"") + name +
                   "\",\"calls\":[10,0],\"arg_min\":[-5],\"arg_max\":[5]" +
                   (thisRange.empty() ? "" : ",\"this_range\":[" + thisRange + "]") + "}]}\n";
        };
        const auto range = [&](int lo, int hi) { return dec(kObjects + 16 * lo) + "," + dec(kObjects + 16 * hi); };
        const auto obj = [&](const char *name, const void *ours) {
            return Reg(name, &TObjOrig, ours, Thiscall(1), Kind::kPure, {}, 0xffffffffu, 0);
        };
        TestOptions o;
        g_count = 2000;
        o.objects = {{"this_objects", kObjects, 16, 8}};
        o.gameRanges = report("this_objects", range(1, 5));
        v = Run({{obj("this_objects", reinterpret_cast<const void *>(&TObjOurs)), GenObjects}}, &t, o);
        Row("this on declared objects, the game's range of this given: SAME, this checked by object number (its "
            "buckets and end values)",
            v.kind == Verdict::kSame &&
                Has(t, "this_objects: this (object number) by bucket: 3 bucket(s) in the game's 1 .. 5") &&
                Has(t, "this_objects: the game's end values: 36 combination(s) from 1 report(s), 36 compared, 0 "
                       "differences") &&
                Has(t, " this [1 .. 5 in 0 .. 7]"),
            t);
        o.objects = {{"this_wrong_field", kObjects, 16, 8}};
        o.gameRanges = report("this_wrong_field", range(1, 5));
        v = Run({{obj("this_wrong_field", reinterpret_cast<const void *>(&TObjWrong)), GenObjects}}, &t, o);
        Row("ours reads another field of this (it differs in one object): DIFFERENT, with this",
            v.kind == Verdict::kDifferent && Has(t, "eax differs: args ") &&
                Has(t, (" this " + std::string("0x00403240")).c_str()),
            t);
        o.objects = {{"this_off", kObjects, 16, 8}};
        o.gameRanges = report("this_off", std::to_string(kObjects + 16) + "," + std::to_string(kObjects + 16 * 5 + 4));
        v = Run({{obj("this_off", reinterpret_cast<const void *>(&TObjOurs)), GenObjects}}, &t, o);
        Row("the game's report has a this that is on none of the declared objects: INCOMPLETE, the address named",
            v.kind == Verdict::kIncomplete && Has(v.line, "this_off this") &&
                Has(t, "this_off: THIS IS NOT ON A DECLARED OBJECT: 0x403254 (test report)"),
            t);
        o.objects = {{"this_missing", kObjects, 16, 8}};
        o.gameRanges = report("this_missing", "");
        v = Run({{obj("this_missing", reinterpret_cast<const void *>(&TObjOurs)), GenObjects}}, &t, o);
        Row("objects declared and the game's report has no range of this: INCOMPLETE",
            v.kind == Verdict::kIncomplete && Has(v.line, "this_missing this") &&
                Has(t, "this_missing: THE REPORT HAS NO RANGE OF THIS (test report)"),
            t);
        // The same for a function without arguments (no argument range either): only the calls tell that the game
        // called it; a report with 0 calls in both counts is passed over.
        const auto report0 = [&](const char *name, const char *calls) {
            return std::string("{\"format\":1,\"final\":true}\n{\"functions\":[{\"switch\":\"") + name +
                   "\",\"calls\":" + calls + ",\"arg_min\":null,\"arg_max\":null}]}\n";
        };
        const auto obj0 = [&](const char *name) {
            return Reg(name, &TObj0Orig, reinterpret_cast<const void *>(&TObj0Ours), Thiscall(0), Kind::kPure, {},
                       0xffffffffu, 0);
        };
        o.objects = {{"this_missing_0", kObjects, 16, 8}};
        o.gameRanges = report0("this_missing_0", "[7,0]");
        v = Run({{obj0("this_missing_0"), GenObjects0}}, &t, o);
        Row("... a function without arguments, called in the game, no range of this: INCOMPLETE",
            v.kind == Verdict::kIncomplete && Has(t, "this_missing_0: THE REPORT HAS NO RANGE OF THIS (test report)"), t);
        o.gameRanges = report0("this_missing_0", "7");
        v = Run({{obj0("this_missing_0"), GenObjects0}}, &t, o);
        Row("... a report whose calls are not as the game writes them: INCOMPLETE (not taken as never called)",
            v.kind == Verdict::kIncomplete && Has(t, "this_missing_0: THE REPORT HAS NO RANGE OF THIS (test report)"), t);
        o.gameRanges = report0("this_missing_0", "[0,0]");
        v = Run({{obj0("this_missing_0"), GenObjects0}}, &t, o);
        Row("... a report in which the game never called it: passed over, SAME", v.kind == Verdict::kSame, t);
        // Two rows of objects: numbered across them in order; rows out of order or overlapping refused.
        o.objects = {{"this_two_rows", kObjects, 16, 4}, {"this_two_rows", kObjects + 0x100, 0, 1}};
        o.gameRanges = std::string("{\"format\":1,\"final\":true}\n{\"functions\":[{\"switch\":\"this_two_rows\","
                                   "\"calls\":[10,0],\"this_range\":[") +
                       dec(kObjects + 16) + "," + dec(kObjects + 0x100) + "],\"arg_min\":null,\"arg_max\":null}]}\n";
        v = Run({{obj0("this_two_rows"), GenObjects0}}, &t, o);
        Row("two rows of objects (four of 16 bytes, then one alone): numbered 0 .. 4 across them, SAME",
            v.kind == Verdict::kSame && Has(t, " this [1 .. 4 in 0 .. 4]"), t);
        o.objects = {{"this_rows_overlap", kObjects, 16, 4}, {"this_rows_overlap", kObjects + 0x20, 16, 2}};
        o.gameRanges = "";
        v = Run({{obj0("this_rows_overlap"), GenObjects0}}, &t, o);
        Row("two rows of objects that overlap: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "are not after the ones before them"), t);
        // this on the caller's stack: a buffer for this.
        TestOptions tb;
        tb.bufferArgs = {{"this_buffer", -1, 32, nullptr}};
        v = Run({{obj("this_buffer", reinterpret_cast<const void *>(&TObjOurs)), GenThisBuffer}}, &t, tb);
        Row("this as a caller buffer: scratch memory handed in as this, SAME",
            v.kind == Verdict::kSame && Has(t, "this_buffer: this is a buffer of 32 bytes"), t);
        v = Run({{obj("this_buffer_wrong", reinterpret_cast<const void *>(&TObjWrong)), GenThisBuffer}}, &t,
                [&] {
                    TestOptions w = tb;
                    w.bufferArgs = {{"this_buffer_wrong", -1, 32, nullptr}};
                    return w;
                }());
        Row("... ours reads another field of it: DIFFERENT", v.kind == Verdict::kDifferent, t);
        tb.bufferArgs = {{"this_both", -1, 32, nullptr}};
        tb.objects = {{"this_both", kObjects, 16, 8}};
        v = Run({{obj("this_both", reinterpret_cast<const void *>(&TObjOurs)), GenThisBuffer}}, &t, tb);
        Row("this declared both on objects and as a caller buffer: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "declared both on objects and as a caller buffer"), t);
        g_objectEnds = true;
        o.objects = {{"this_thin", kObjects, 16, 8}};
        o.gameRanges = report("this_thin", range(1, 5));
        v = Run({{obj("this_thin", reinterpret_cast<const void *>(&TObjOurs)), GenObjects}}, &t, o);
        g_objectEnds = false;
        Row("only the first and the last object given: INCOMPLETE, the buckets of this between them named",
            v.kind == Verdict::kIncomplete && Has(v.line, "this_thin this buckets") &&
                Has(t, "TOO FEW COMPARED CALLS IN A BUCKET OF THE GAME'S RANGE: this (object number), 1 .. 1: 0"),
            t);
        g_objectsTo = 5;
        o.objects = {{"this_outside", kObjects, 16, 8}};
        o.gameRanges = report("this_outside", range(1, 7));
        v = Run({{obj("this_outside", reinterpret_cast<const void *>(&TObjOurs)), GenObjects}}, &t, o);
        g_objectsTo = 7;
        Row("the game gave a this beyond the objects generated: INCOMPLETE, OUTSIDE THE GENERATED RANGE for this",
            v.kind == Verdict::kIncomplete &&
                Has(t, "OUTSIDE THE GENERATED RANGE: this (object number) in the game 1 .. 7, generated 0 .. 5"),
            t);
        g_offObject = true;
        o.objects = {{"this_input_off", kObjects, 16, 8}};
        o.gameRanges = "";
        v = Run({{obj("this_input_off", reinterpret_cast<const void *>(&TObjOurs)), GenObjects}}, &t, o);
        g_offObject = false;
        Row("an input's this between two declared objects: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "is on none of its declared objects"), t);
        o.objects = {{"this_in_code", kCode, 16, 4}};
        v = Run({{obj("this_in_code", reinterpret_cast<const void *>(&TObjOurs)), GenObjects}}, &t, o);
        Row("objects declared in the code: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "not inside a section of the image the exe writes"), t);
        o.objects = {{"no_such_function", kObjects, 16, 8}};
        v = Run({{Reg("pure_cdecl", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, {},
                      0xffffffffu, 2),
                  GenAB}},
                &t, o);
        Row("objects declared for a name no registration has: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "which is no registration of the build"), t);
        o.objects = {};
        // Without objects: the generic inputs and the end values give kNoThis; a read at this + 4 MB faults there,
        // where this = 0 would have read the image.
        o.gameRanges = report("this_none", "");
        v = Run({{Reg("this_none", &TFarRead, reinterpret_cast<const void *>(&TFarReadOurs), Thiscall(1), Kind::kPure,
                      {}, 0xffffffffu, 0),
                  nullptr}},
                &t, o);
        Row("no objects: this faults when read 4 MB past it (both sides fault on the even arguments, end values too: "
            "the two outside the game's range counted apart, the two inside it not compared)",
            Column(t, "this_none", 7) > 0 && Column(t, "this_none", 3) > 0 &&
                Has(t, "this_none: the game's end values: 6 combination(s) from 1 report(s), 2 compared") &&
                Has(t, "this_none: the game's end values outside its range on which both sides fault at the same "
                       "place (the original cannot run them; not compared, counted apart): 2, e.g. (-6), (6)") &&
                Has(t, "this_none: END VALUES NOT COMPARED: 2 of 6, e.g. (-4), (4)"),
            t);
        TestOptions mapped;
        mapped.commitInNoThis = kNoThis + 0x01000000;
        v = Run({{Reg("this_none_mapped", &TFarRead, reinterpret_cast<const void *>(&TFarReadOurs), Thiscall(1),
                      Kind::kPure, {}, 0xffffffffu, 0),
                  nullptr}},
                &t, mapped);
        Row("memory in the range a this without objects must fault in: INVALID, its address named",
            v.kind == Verdict::kInvalid && Has(v.line, "in the range a this without objects (0x40000000) must fault in") &&
                Has(v.line, "the memory at 0x41000000 is not reserved no-access"),
            t);
        // Caller buffers: the generic generator and a hand-written one hand in scratch memory for the argument.
        TestOptions b;
        g_count = 200;
        b.bufferArgs = {{"buffer_generic", 0, 64, nullptr}};
        b.gameRanges = "{\"format\":1,\"final\":true}\n{\"functions\":[{\"switch\":\"buffer_generic\",\"calls\":5,"
                       "\"arg_min\":[1638400,0],\"arg_max\":[1638500,3]}]}\n";
        v = Run({{Reg("buffer_generic", &Fills, reinterpret_cast<const void *>(&FillsOurs), Cdecl(2), Kind::kStateful,
                      Declared(), 0u, 1),
                  nullptr}},
                &t, b);
        // (The generic inputs are in no domain: INCOMPLETE for that alone.)
        Row("a caller buffer declared: the generic inputs and the end values hand in scratch memory, its range in the "
            "game not checked",
            v.kind == Verdict::kIncomplete && v.line == "OFFLINE: INCOMPLETE (buffer_generic domain)" &&
                Column(t, "buffer_generic", 3) == 20000 && Column(t, "buffer_generic", 6) == 0 &&
                Has(t, "buffer_generic: argument 1 is a buffer of 64 bytes: its contents are the generator's only") &&
                !Has(t, "OUTSIDE THE GENERATED RANGE: argument 1") &&
                Has(t, "buffer_generic: the game's end values: 6 combination(s) from 1 report(s), 6 compared"),
            t);
        b.bufferArgs = {{"buffer_wrong", 0, 64, nullptr}};
        b.gameRanges = "";
        v = Run({{Reg("buffer_wrong", &Fills, reinterpret_cast<const void *>(&FillsWrong), Cdecl(2), Kind::kStateful,
                      Declared(), 0u, 1),
                  GenHandBuffer}},
                &t, b);
        Row("ours writes one wrong value into the caller buffer: DIFFERENT",
            v.kind == Verdict::kDifferent && Has(t, "the memory written differs"), t);
        g_handBuffer = false;
        b.bufferArgs = {{"buffer_forgotten", 0, 64, nullptr}};
        v = Run({{Reg("buffer_forgotten", &Fills, reinterpret_cast<const void *>(&FillsOurs), Cdecl(2),
                      Kind::kStateful, Declared(), 0u, 1),
                  GenHandBuffer}},
                &t, b);
        g_handBuffer = true;
        Row("a hand-written generator that does not hand in the declared buffer: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "does not hand in its caller buffer argument 1"), t);
        b.bufferArgs = {{"buffer_bad_arg", 2, 64, nullptr}};
        v = Run({{Reg("buffer_bad_arg", &Fills, reinterpret_cast<const void *>(&FillsOurs), Cdecl(2), Kind::kStateful,
                      Declared(), 0u, 1),
                  GenHandBuffer}},
                &t, b);
        Row("a caller buffer for an argument the function does not have: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "which it does not have"), t);
        // A __thiscall callee that is still the original: its this recorded and compared, or declared not read.
        g_count = 200;
        const auto tinner = [&] { return Twice(SiteAt("tinner", static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(&TInnerT)))); };
        const auto outer = [&](const char *name, int (*ours)()) {
            return RegCalls(name, &TOuterOrig, reinterpret_cast<const void *>(ours), Kind::kPure, 0, {tinner()});
        };
        TestOptions c;
        c.calleeArgs = {{"tinner", 1, CalleeThis::kCompared}};
        v = Run({{outer("callee_this_same", &TOuterOurs), GenAB}}, &t, c);
        Row("a __thiscall callee entered with the same this: SAME, its this recorded",
            v.kind == Verdict::kSame && Has(t, "callee_this_same: callees entered in compared calls: tinner 200 (with 1 "
                                                "arguments and this)"),
            t);
        v = Run({{outer("callee_this_other", &TOuterOursOtherThis), GenAB}}, &t, c);
        Row("ours enters a __thiscall callee with another this, the result the same: DIFFERENT, by the record alone",
            v.kind == Verdict::kDifferent && Has(t, "the calls made differ, the result is the same") &&
                !Has(t, "eax differs"),
            t);
        c.calleeArgs = {{"tinner", 1, CalleeThis::kNotRead}};
        v = Run({{outer("callee_this_not_read", &TOuterOursOtherThis), GenAB}}, &t, c);
        Row("the same with the callee declared not to read this: SAME (its this not recorded)",
            v.kind == Verdict::kSame && Has(t, "tinner 200 (with 1 arguments, this not read)"), t);
    }
    // ---- the game's end values on a state the game does not call the function in (a slot held in memory, out of
    // range after the function's own inputs), and the game layer's judgement of the state
    {
        const auto report = [](const char *name) {
            return std::string("{\"format\":1,\"final\":true}\n{\"functions\":[{\"switch\":\"") + name +
                   "\",\"calls\":[9,0],\"arg_min\":[0],\"arg_max\":[5]}]}\n";
        };
        const auto slot = [](const char *name, void(__cdecl *ours)(int)) {
            return Reg(name, &WSlot, reinterpret_cast<const void *>(ours), Cdecl(1), Kind::kStateful, Declared(), 0u, 1);
        };
        g_count = 200;
        TestOptions o;
        o.gameRanges = report("slot_no_judgement");
        v = Run({{slot("slot_no_judgement", &WSlotOurs), GenSlot}}, &t, o);
        Row("end values on a state out of range, no judgement of the state: INVALID (range), as before",
            v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range: slot_no_judgement wrote outside its declared memory"),
            t);
        o.gameRanges = report("slot_judged");
        o.endsDomain = {{"slot_judged", &SlotInRange}};
        v = Run({{slot("slot_judged", &WSlotOurs), GenSlot}}, &t, o);
        Row("... with a judgement that says the state is out: compared out of the domain (0 differences), INCOMPLETE "
            "for never being compared in the domain, the end values taken out counted",
            v.kind == Verdict::kIncomplete && Has(v.line, "slot_judged end values domain") &&
                Has(t, "slot_judged: the game's end values: 6 combination(s) from 1 report(s), 6 compared, 0 differences") &&
                Has(t, "slot_judged: the game's end values with arguments inside its range taken out of the domain by the "
                       "state: synthetic 4") &&
                Has(t, "slot_judged: END VALUES NEVER COMPARED IN THE DOMAIN: 4 of 4 inside the game's range"),
            t);
        o.gameRanges = report("slot_wrong_outside");
        o.endsDomain = {{"slot_wrong_outside", &SlotInRange}};
        v = Run({{slot("slot_wrong_outside", &WSlotWrongOutside), GenSlot}}, &t, o);
        Row("... ours writes another value there, out of the domain: DIFFERENT (out of the domain is compared all the "
            "same)",
            v.kind == Verdict::kDifferent && Has(t, "the memory written differs") && Has(t, "(outside the domain)"), t);
        g_slotLeft = 3;
        o.gameRanges = report("slot_in_range");
        o.endsDomain = {{"slot_in_range", &SlotInRange}};
        v = Run({{slot("slot_in_range", &WSlotOurs), GenSlot}}, &t, o);
        Row("end values on a state in range, the judgement says so: SAME, none taken out",
            v.kind == Verdict::kSame &&
                Has(t, "slot_in_range: the game's end values with arguments inside its range taken out of the domain by "
                       "the state: synthetic 0") &&
                !Has(t, "NEVER COMPARED IN THE DOMAIN"),
            t);
        o.gameRanges = report("slot_args_outside");
        o.endsDomain = {{"slot_args_outside", &AlwaysInDomain}};
        v = Run({{Reg("slot_args_outside", &WArgSlot, reinterpret_cast<const void *>(&WArgSlotOurs), Cdecl(1),
                      Kind::kStateful, Declared(), 0u, 1),
                  GenSlot}},
                &t, o);
        Row("... an end value outside the game's range stays out of the domain whatever the judgement says (-1 writes "
            "outside the declared memory, counted): SAME",
            v.kind == Verdict::kSame && Has(t, "slot_args_outside: the game's end values: 6 combination(s)"), t);
        o.gameRanges = report("slot_never");
        o.endsDomain = {{"slot_never", &NeverInDomain}};
        v = Run({{slot("slot_never", &WSlotOurs), GenSlot}}, &t, o);
        Row("... a judgement that is never true: INCOMPLETE (never compared in the domain)",
            v.kind == Verdict::kIncomplete && Has(t, "slot_never: END VALUES NEVER COMPARED IN THE DOMAIN: 4 of 4"), t);
        o.gameRanges = report("slot_writes");
        o.endsDomain = {{"slot_writes", &WritesMemory}};
        v = Run({{slot("slot_writes", &WSlotOurs), GenSlot}}, &t, o);
        Row("... a judgement that changes the memory: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "changed the image without committing it"), t);
        o.gameRanges = report("slot_typo");
        o.endsDomain = {{"slot_typ0", &SlotInRange}};
        v = Run({{slot("slot_typo", &WSlotOurs), GenSlot}}, &t, o);
        Row("a judgement of the state for a name no registration has: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "which is no registration of the build"), t);
        g_slotLeft = 100;
    }
    // ---- arguments the callers only give together (a table and its count): the game's end values combined each on
    // its own pair a table with another's count, and the original writes outside its declared memory on them
    {
        const auto report = [](const char *name) {
            return std::string("{\"format\":1,\"final\":true}\n{\"functions\":[{\"switch\":\"") + name +
                   "\",\"calls\":[9,0],\"arg_min\":[2,4],\"arg_max\":[12,8]}]}\n";
        };
        const auto table = [](const char *name, void(__cdecl *ours)(int, int)) {
            return TestFunction{Reg(name, &WTable, reinterpret_cast<const void *>(ours), Cdecl(2), Kind::kStateful,
                                    Declared(), 0u, 1),
                                GenTable};
        };
        // (Cells of one value each: lo = hi.)
        static const PairedValue kRows[] = {{2, 2}, {8, 8}, {12, 12}, {4, 4}};
        static const PairedValue kRowsShort[] = {{2, 2}, {8, 8}};
        static const PairedValue kRowsWrong[] = {{2, 2}, {8, 8}, {12, 12}, {4, 4}, {12, 12}, {8, 8}};
        static const PairedValue kRowsOutside[] = {{2, 2}, {9, 9}, {12, 12}, {3, 3}, {13, 13}, {4, 4}, {1, 1}, {8, 8}};
        g_count = 600; // (every bucket of the game's range with enough compared calls: table 2 is one in ten)
        TestOptions o;
        o.gameRanges = report("paired_none");
        v = Run({table("paired_none", &WTableOurs)}, &t, o);
        Row("a table and its count, no paired arguments declared: INVALID (range), a table with another's count",
            v.kind == Verdict::kInvalid && Has(v.line, "INVALID (range: paired_none wrote outside its declared memory"),
            t);
        o.gameRanges = report("paired_rows");
        o.pairedArgs = {{"paired_rows", {0, 1}, 2, kRows, 2}};
        v = Run({table("paired_rows", &WTableOurs)}, &t, o);
        Row("... the call sites' rows declared: SAME, the other pairings compared out of the domain, the ones that "
            "fault in both inside the game's range counted apart",
            v.kind == Verdict::kSame &&
                Has(t, "paired_rows: the game's end values: 36 combination(s) from 1 report(s), 30 compared, 0 "
                       "differences") &&
                Has(t, "paired_rows: the game's end values: arguments 1, 2 paired, 2 row(s) declared; 2 combination(s) "
                       "with a row, the other 34 out of the domain") &&
                Has(t, "paired_rows: the game's end values inside its range whose paired arguments are in no row, on "
                       "which both sides fault at the same place (no call of the game's; not compared, counted apart): "
                       "4, e.g. (3, 4)") &&
                !Has(t, "NEVER COMPARED IN THE DOMAIN") && !Has(t, "PAIRED ARGUMENTS"),
            t);
        o.gameRanges = report("paired_wrong_unpaired");
        o.pairedArgs = {{"paired_wrong_unpaired", {0, 1}, 2, kRows, 2}};
        v = Run({table("paired_wrong_unpaired", &WTableWrongUnpaired)}, &t, o);
        Row("... ours wrong only on a pairing no call gives: DIFFERENT (out of the domain is compared all the same)",
            v.kind == Verdict::kDifferent && Has(t, "the memory written differs") && Has(t, "(outside the domain)"), t);
        static const PairedValue kRowsMid[] = {{2, 2}, {8, 8}, {7, 7}, {5, 5}, {12, 12}, {4, 4}};
        o.gameRanges = report("paired_mid_row");
        o.pairedArgs = {{"paired_mid_row", {0, 1}, 2, kRowsMid, 3}};
        v = Run({table("paired_mid_row", &WTableWrongMidRow)}, &t, o);
        Row("... ours wrong only on a declared row that is none of the game's end values: DIFFERENT (the rows are fed "
            "besides the end values, in the domain)",
            v.kind == Verdict::kDifferent && Has(t, "the memory written differs") &&
                Has(t, "paired_mid_row: the game's end values: arguments 1, 2 paired, 3 row(s) declared; 3 "
                       "combination(s) with a row, the other 34 out of the domain"),
            t);
        o.gameRanges = report("paired_short");
        o.pairedArgs = {{"paired_short", {0, 1}, 2, kRowsShort, 1}};
        v = Run({table("paired_short", &WTableOurs)}, &t, o);
        Row("... a row missing, the game's end values not all in a row: INCOMPLETE, the values named",
            v.kind == Verdict::kIncomplete && v.line == "OFFLINE: INCOMPLETE (paired_short end values paired)" &&
                Has(t, "paired_short: PAIRED ARGUMENTS: 2 end value(s) of the game's in no declared row, e.g. test "
                       "report: argument 1's largest value 12; test report: argument 2's smallest value 4"),
            t);
        o.gameRanges = report("paired_wrong_row");
        o.pairedArgs = {{"paired_wrong_row", {0, 1}, 2, kRowsWrong, 3}};
        v = Run({table("paired_wrong_row", &WTableOurs)}, &t, o);
        Row("... a row too many (a pairing that writes outside the declared memory): INVALID (range)",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "INVALID (range: paired_wrong_row wrote outside its declared memory"),
            t);
        o.gameRanges = report("paired_outside");
        o.pairedArgs = {{"paired_outside", {0, 1}, 2, kRowsOutside, 4}};
        v = Run({table("paired_outside", &WTableOurs)}, &t, o);
        Row("... every row with an argument outside the game's range: INCOMPLETE (no combination in the domain)",
            v.kind == Verdict::kIncomplete && v.line == "OFFLINE: INCOMPLETE (paired_outside end values paired)" &&
                Has(t, "paired_outside: PAIRED ARGUMENTS: no combination with a declared row inside the game's range") &&
                !Has(t, "in no declared row, e.g."),
            t);
        o.gameRanges = report("paired_limit");
        o.pairedArgs = {{"paired_limit", {0, 1}, 2, kRows, 2}};
        o.maxEndCombos = 37;
        v = Run({table("paired_limit", &WTableOurs)}, &t, o);
        o.maxEndCombos = 0;
        Row("... the rows' combinations past what the program feeds: INCOMPLETE, not left out without a word",
            v.kind == Verdict::kIncomplete && Has(v.line, "paired_limit end values paired") &&
                Has(t, "paired_limit: the game's end values with the declared rows: 2 combinations in a report that "
                       "took them past the 37 this program feeds"),
            t);
        // Three arguments paired (the fourth left free); two paired with two free, the rows' combinations pairwise.
        const auto report4 = [](const char *name) {
            return std::string("{\"format\":1,\"final\":true}\n{\"functions\":[{\"switch\":\"") + name +
                   "\",\"calls\":[9,0],\"arg_min\":[2,4,0,0],\"arg_max\":[12,8,5,5]}]}\n";
        };
        const auto table4 = [](const char *name) {
            return TestFunction{Reg(name, &WTable4, reinterpret_cast<const void *>(&WTable4Ours), Cdecl(4),
                                    Kind::kStateful, Declared(), 0u, 1),
                                GenTable4};
        };
        static const PairedValue kRowsThree[] = {{2, 2}, {8, 8}, {0, 0}, {12, 12}, {4, 4}, {5, 5}};
        o.gameRanges = report4("paired_three");
        o.pairedArgs = {{"paired_three", {0, 1, 3}, 3, kRowsThree, 2}};
        v = Run({table4("paired_three")}, &t, o);
        Row("three arguments paired, one free: SAME, each row with the free one's end values",
            v.kind == Verdict::kSame &&
                Has(t, "paired_three: the game's end values: arguments 1, 2, 4 paired, 2 row(s) declared; 12 "
                       "combination(s) with a row, the other 1284 out of the domain") &&
                !Has(t, "NEVER COMPARED IN THE DOMAIN") && !Has(t, "PAIRED ARGUMENTS"),
            t);
        o.gameRanges = report4("paired_pairwise");
        o.pairedArgs = {{"paired_pairwise", {0, 1}, 2, kRows, 2}};
        o.maxEndCombos = 100;
        v = Run({table4("paired_pairwise")}, &t, o);
        o.maxEndCombos = 0;
        Row("two paired, two free, past what the program feeds: the rows' combinations pairwise, each row kept whole: "
            "SAME",
            v.kind == Verdict::kSame && Has(t, "with a row (pairwise)") && !Has(t, "NEVER COMPARED IN THE DOMAIN") &&
                !Has(t, "PAIRED ARGUMENTS") && !Has(t, "END VALUES NOT COMPARED"),
            t);
        // Paired and a judgement of the state: both must hold.
        o.gameRanges = report("paired_judged");
        o.pairedArgs = {{"paired_judged", {0, 1}, 2, kRows, 2}};
        o.endsDomain = {{"paired_judged", &NeverInDomain}};
        v = Run({table("paired_judged", &WTableOurs)}, &t, o);
        o.endsDomain.clear();
        Row("paired and a judgement of the state that is never true: INCOMPLETE (the rows never in the domain)",
            v.kind == Verdict::kIncomplete && v.line == "OFFLINE: INCOMPLETE (paired_judged end values domain)" &&
                Has(t, "paired_judged: END VALUES NEVER COMPARED IN THE DOMAIN: 2 of 2 inside the game's range") &&
                Has(t, "paired_judged: the game's end values with arguments inside its range taken out of the domain by "
                       "the state: synthetic 2"),
            t);
        // Declared, but no report gives the function's arguments (the report is another function's).
        o.gameRanges = report("paired_other_function");
        o.pairedArgs = {{"paired_no_report", {0, 1}, 2, kRows, 2}};
        v = Run({table("paired_no_report", &WTableOurs)}, &t, o);
        Row("paired arguments declared, no report of the game's for the function: INCOMPLETE (no row fed)",
            v.kind == Verdict::kIncomplete && Has(v.line, "paired_no_report end values paired") &&
                Has(t, "paired_no_report: PAIRED ARGUMENTS: no report of the game's gives its arguments"),
            t);
        o.gameRanges = report("paired_buffer");
        o.pairedArgs = {{"paired_buffer", {0, 1}, 2, kRows, 2}};
        o.bufferArgs = {{"paired_buffer", 0, 64, nullptr}};
        v = Run({table("paired_buffer", &WTableOurs)}, &t, o);
        o.bufferArgs.clear();
        Row("a caller buffer paired: INVALID",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "the paired arguments of paired_buffer: argument 1 is a caller buffer"),
            t);
        // A cell that is a range (a call site that passes a value of a kind): its ends and the end values inside it.
        const auto reportX = [](const char *name) {
            return std::string("{\"format\":1,\"final\":true}\n{\"functions\":[{\"switch\":\"") + name +
                   "\",\"calls\":[9,0],\"arg_min\":[2,4,0],\"arg_max\":[12,8,4]}]}\n";
        };
        const auto tableX = [](const char *name) {
            return TestFunction{Reg(name, &WTableX, reinterpret_cast<const void *>(&WTableXOurs), Cdecl(3),
                                    Kind::kStateful, Declared(), 0u, 1),
                                GenTableX};
        };
        static const PairedValue kRowsRange[] = {{2, 2}, {8, 8}, {0, 4}, {12, 12}, {4, 4}, {0, 0}};
        static const PairedValue kRowsRangeWide[] = {{2, 2}, {8, 8}, {0, 4}, {12, 12}, {4, 4}, {0, 2}};
        static const PairedValue kRowsRangeEmpty[] = {{2, 2}, {8, 8}, {4, 0}, {12, 12}, {4, 4}, {0, 0}};
        o.gameRanges = reportX("paired_range");
        o.pairedArgs = {{"paired_range", {0, 1, 2}, 3, kRowsRange, 2}};
        v = Run({tableX("paired_range")}, &t, o);
        Row("a row's cell a range (0 .. 4): SAME, each end value inside it with a row",
            v.kind == Verdict::kSame &&
                Has(t, "paired_range: the game's end values: arguments 1, 2, 3 paired, 2 row(s) declared; 5 "
                       "combination(s) with a row, the other 211 out of the domain") &&
                !Has(t, "NEVER COMPARED IN THE DOMAIN") && !Has(t, "PAIRED ARGUMENTS"),
            t);
        o.gameRanges = reportX("paired_range_wide");
        o.pairedArgs = {{"paired_range_wide", {0, 1, 2}, 3, kRowsRangeWide, 2}};
        v = Run({tableX("paired_range_wide")}, &t, o);
        Row("... a range too wide (one of its values writes outside the declared memory): INVALID (range)",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "INVALID (range: paired_range_wide wrote outside its declared memory"),
            t);
        o.gameRanges = reportX("paired_range_empty");
        o.pairedArgs = {{"paired_range_empty", {0, 1, 2}, 3, kRowsRangeEmpty, 2}};
        v = Run({tableX("paired_range_empty")}, &t, o);
        Row("... a range that holds no value: INVALID",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "the paired arguments of paired_range_empty: row 1, argument 3: 4 .. 0 holds no value"),
            t);
        o.gameRanges = report("paired_no_rows");
        o.pairedArgs = {{"paired_no_rows", {0, 1}, 2, kRows, 0}};
        v = Run({table("paired_no_rows", &WTableOurs)}, &t, o);
        Row("paired arguments declared without rows: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "the paired arguments of paired_no_rows: no rows"), t);
        o.gameRanges = report("paired_bad_args");
        o.pairedArgs = {{"paired_bad_args", {1, 0}, 2, kRows, 2}};
        v = Run({table("paired_bad_args", &WTableOurs)}, &t, o);
        Row("paired arguments not in ascending order: INVALID",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "the paired arguments of paired_bad_args: argument number 0 (from 0, ascending, each once)"),
            t);
        o.gameRanges = report("paired_one");
        o.pairedArgs = {{"paired_one", {0}, 1, kRows, 4}};
        v = Run({table("paired_one", &WTableOurs)}, &t, o);
        Row("one argument paired: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "the paired arguments of paired_one: 1 argument(s) paired, of 2"),
            t);
        o.gameRanges = report("paired_typo");
        o.pairedArgs = {{"paired_typ0", {0, 1}, 2, kRows, 2}};
        v = Run({table("paired_typo", &WTableOurs)}, &t, o);
        Row("paired arguments for a name no registration has: INVALID",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "paired arguments are given for paired_typ0, which is no registration of the build"),
            t);
        o.gameRanges = report("paired_twice");
        o.pairedArgs = {{"paired_twice", {0, 1}, 2, kRows, 2}, {"paired_twice", {0, 1}, 2, kRows, 2}};
        v = Run({table("paired_twice", &WTableOurs)}, &t, o);
        Row("two lists of paired arguments for one function: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "two lists of paired arguments for paired_twice"), t);
    }
    // ---- an argument that is 0 or one entry of a table: by the entry's number, not the plain number
    {
        const auto report = [](const char *name, DWORD largest) {
            return std::string("{\"format\":1,\"final\":true}\n{\"functions\":[{\"switch\":\"") + name +
                   "\",\"calls\":[9,0],\"arg_min\":[0],\"arg_max\":[" + std::to_string(largest) + "]}]}\n";
        };
        const auto entry = [](const char *name) {
            return TestFunction{Reg(name, &WEntry, reinterpret_cast<const void *>(&WEntryOurs), Cdecl(1),
                                    Kind::kStateful, std::vector<Region>{Region{kEntries, 48}}, 0u, 2),
                                GenEntry};
        };
        g_count = 400;
        TestOptions o;
        o.gameRanges = report("entries_none", kEntries + 40);
        v = Run({entry("entries_none")}, &t, o);
        Row("0 or an entry, not declared: INCOMPLETE (the plain number's buckets and end values the game never gives)",
            v.kind == Verdict::kIncomplete && Has(v.line, "entries_none argument buckets") &&
                Has(v.line, "entries_none end values"),
            t);
        o.gameRanges = report("entries_declared", kEntries + 40);
        o.argEntries = {{"entries_declared", 0, kEntries, 8, 6, true}};
        v = Run({entry("entries_declared")}, &t, o);
        Row("... declared (6 entries of 8 bytes, or 0): SAME, by the entry's number (-1 .. 5)",
            v.kind == Verdict::kSame &&
                Has(t, ("entries_declared: argument 1 is 0 (number -1) or one of 6 entries from " + HexOf(kEntries) +
                           " (stride 8 bytes): its ranges, buckets and end values are of the entry's number").c_str()) &&
                Has(t, "entries_declared: the game's arguments (1 report(s)) against the compared ones: [-1 .. 5 in -1 .. "
                       "5]") &&
                Has(t, "entries_declared: the game's end values: 4 combination(s) from 1 report(s), 4 compared"),
            t);
        o.gameRanges = report("entries_off", kEntries + 44);
        o.argEntries = {{"entries_off", 0, kEntries, 8, 6, true}};
        v = Run({entry("entries_off")}, &t, o);
        Row("... a report's end on no entry: INCOMPLETE, the value named",
            v.kind == Verdict::kIncomplete && Has(v.line, "entries_off entries") &&
                Has(t, ("entries_off: ARGUMENT 1 IS NOT ON A DECLARED ENTRY: " + HexOf(kEntries + 44)).c_str()),
            t);
        o.gameRanges = report("entries_short", kEntries + 40);
        o.argEntries = {{"entries_short", 0, kEntries, 8, 5, true}};
        v = Run({entry("entries_short")}, &t, o);
        Row("... a table declared one entry short: INVALID (an input in the domain on no entry)",
            v.kind == Verdict::kInvalid && Has(v.line, "which is neither 0 nor one of its declared entries"), t);
        g_entryOff = true;
        o.gameRanges = report("entries_bad_input", kEntries + 40);
        o.argEntries = {{"entries_bad_input", 0, kEntries, 8, 6, true}};
        v = Run({entry("entries_bad_input")}, &t, o);
        g_entryOff = false;
        Row("... an input in the domain 4 bytes into an entry: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, ("entries_bad_input: an input in the domain gives argument 1 " +
                                                           HexOf(kEntries + 4)).c_str()),
            t);
        o.gameRanges = report("entries_no_zero", kEntries + 40);
        o.argEntries = {{"entries_no_zero", 0, kEntries, 8, 6, false}};
        v = Run({entry("entries_no_zero")}, &t, o);
        Row("... 0 given but not declared allowed: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "gives argument 1 0x00000000, which is neither 0"), t);
        o.gameRanges = report("entries_stride", kEntries + 40);
        o.argEntries = {{"entries_stride", 0, kEntries, 0, 6, true}};
        v = Run({entry("entries_stride")}, &t, o);
        Row("entries with a stride of 0: INVALID", v.kind == Verdict::kInvalid && Has(v.line, "the entries of entries_stride"),
            t);
        // The generic generator's inputs are in no domain: any value of the argument is counted (as number -2), never
        // refused.
        o.gameRanges = "";
        o.generic = true;
        o.argEntries = {{"entries_generic", 0, kEntries, 8, 6, true}};
        v = Run({entry("entries_generic")}, &t, o);
        Row("the generic generator on an argument given as entries (stateful): not INVALID (its inputs are in no "
            "domain)",
            v.kind != Verdict::kInvalid && !Has(v.line, "neither 0 nor"), t);
        o.argEntries = {{"entries_generic_pure", 0, kEntries, 8, 6, true}};
        v = Run({{Reg("entries_generic_pure", &PEntry, reinterpret_cast<const void *>(&PEntryOurs), Cdecl(1), Kind::kPure,
                      {}, 0xffffffffu, 2),
                  nullptr}},
                &t, o);
        Row("... (pure): not INVALID", v.kind != Verdict::kInvalid && !Has(v.line, "neither 0 nor"), t);
        o.generic = false;
        o.gameRanges = report("entries_arg", kEntries + 40);
        o.argEntries = {{"entries_arg", 1, kEntries, 8, 6, true}};
        v = Run({entry("entries_arg")}, &t, o);
        Row("entries for an argument the function does not have: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "the entries of entries_arg: argument number 1 (from 0), of 1"), t);
        o.gameRanges = report("entries_twice", kEntries + 40);
        o.argEntries = {{"entries_twice", 0, kEntries, 8, 6, true}, {"entries_twice", 0, kEntries, 8, 6, true}};
        v = Run({entry("entries_twice")}, &t, o);
        Row("entries declared twice for one argument: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "the entries of entries_twice: argument 1 declared twice"), t);
        o.gameRanges = report("entries_buffer", kEntries + 40);
        o.argEntries = {{"entries_buffer", 0, kEntries, 8, 6, true}};
        o.bufferArgs = {{"entries_buffer", 0, 64, nullptr}};
        v = Run({entry("entries_buffer")}, &t, o);
        o.bufferArgs.clear();
        Row("entries for a caller buffer: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "the entries of entries_buffer: argument 1 is a caller buffer"), t);
        o.gameRanges = "{\"format\":1,\"final\":true}\n{\"functions\":[{\"switch\":\"entries_paired\",\"calls\":[9,0],"
                       "\"arg_min\":[2,4],\"arg_max\":[12,8]}]}\n";
        static const PairedValue kRowsEntry[] = {{2, 2}, {8, 8}};
        o.argEntries = {{"entries_paired", 0, kEntries, 8, 6, true}};
        o.pairedArgs = {{"entries_paired", {0, 1}, 2, kRowsEntry, 1}};
        v = Run({{Reg("entries_paired", &WTable, reinterpret_cast<const void *>(&WTableOurs), Cdecl(2), Kind::kStateful,
                      Declared(), 0u, 1),
                  GenTable}},
                &t, o);
        o.pairedArgs.clear();
        Row("a paired argument also given as entries: INVALID",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "the paired arguments of entries_paired: argument 1 is given as entries"),
            t);
        o.gameRanges = report("entries_typo", kEntries + 40);
        o.argEntries = {{"entries_typ0", 0, kEntries, 8, 6, true}};
        v = Run({entry("entries_typo")}, &t, o);
        Row("entries for a name no registration has: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "entries_typ0, which is no registration of the build"), t);
    }
    // ---- an argument the game only gives as lo .. hi, each call site read (ArgRange): the end values kept inside it
    {
        const auto report = [](const char *name, int lo, int hi) {
            return std::string("{\"format\":1,\"final\":true}\n{\"functions\":[{\"switch\":\"") + name +
                   "\",\"calls\":[9,0],\"arg_min\":[" + std::to_string(lo) + "],\"arg_max\":[" + std::to_string(hi) +
                   "]}]}\n";
        };
        const auto index = [](const char *name, int (*ours)(int) = &IndexOurs) {
            return TestFunction{RegAt(name, kImageIndex, reinterpret_cast<const void *>(ours), Cdecl(1), Kind::kPure, 0),
                                GenIndex};
        };
        const DWORD site1 = kCode + 0x102, site2 = kCode + 0x112;
        static const CallSite kSites[] = {{kCode + 0x102, "pushes 0"}, {kCode + 0x112, "pushes 3"}};
        static const CallSite kOneSite[] = {{kCode + 0x102, "pushes 0"}};
        static const CallSite kNotACall[] = {
            {kCode + 0x102, "pushes 0"}, {kCode + 0x112, "pushes 3"}, {kCode + 0x104, "not a call"}};
        static const CallSite kNoReading[] = {{kCode + 0x102, "pushes 0"}, {kCode + 0x112, ""}};
        static const CallSite kTwice[] = {{kCode + 0x102, "pushes 0"}, {kCode + 0x112, "pushes 3"}, {kCode + 0x102, "again"}};
        static const CallSite kBranchSite[] = {{kCode + 0x120, "a call of image_branch"}};
        g_count = 200;
        TestOptions o;
        o.gameRanges = report("range_declared", 0, 3);
        o.argRanges = {{"range_declared", 0, 0, 3, kSites, 2}};
        v = Run({index("range_declared")}, &t, o);
        Row("an argument range declared 0 .. 3, the game 0 .. 3: SAME, the end values kept inside it",
            v.kind == Verdict::kSame &&
                Has(t, ("range_declared: argument 1 declared 0 .. 3 (2 call site(s): " + HexOf(site1) + ", " +
                        HexOf(site2) + "); the game's 0 .. 3 inside it; end values kept inside it")
                           .c_str()) &&
                Has(t, "range_declared: the game's end values: 4 combination(s) from 1 report(s), 4 compared, 0 "
                       "differences"),
            t);
        o.gameRanges = report("range_none", 0, 3);
        o.argRanges.clear();
        v = Run({index("range_none")}, &t, o);
        Row("... the same function without the declaration: DIFFERENT (the end values -1 and 4, where ours stops)",
            v.kind == Verdict::kDifferent && Has(t, "range_none: the game's end values: 6 combination(s)"), t);
        o.gameRanges = report("range_game_wider", 0, 4);
        o.argRanges = {{"range_game_wider", 0, 0, 3, kSites, 2}};
        v = Run({index("range_game_wider")}, &t, o);
        Row("... the game's report gives 0 .. 4: INVALID (the declaration too narrow)",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "the argument range of range_game_wider: the game gave argument 1 0 .. 4 (test report), "
                            "outside the declared 0 .. 3"),
            t);
        g_indexOut = true;
        o.gameRanges = report("range_gen_out", 0, 3);
        o.argRanges = {{"range_gen_out", 0, 0, 3, kSites, 2}};
        v = Run({index("range_gen_out")}, &t, o);
        g_indexOut = false;
        Row("... a generator gives 4: INVALID",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "range_gen_out: an input gives argument 1 4, outside its declared range 0 .. 3"),
            t);
        o.gameRanges = report("range_wrong_at_2", 0, 3);
        o.argRanges = {{"range_wrong_at_2", 0, 0, 3, kSites, 2}};
        v = Run({index("range_wrong_at_2", &IndexWrongAt2)}, &t, o);
        Row("... ours wrong at 2, inside the declared range: DIFFERENT (the declaration hides nothing inside it)",
            v.kind == Verdict::kDifferent && Has(v.line, "range_wrong_at_2"), t);
        o.gameRanges = report("range_no_sites", 0, 3);
        o.argRanges = {{"range_no_sites", 0, 0, 3, nullptr, 0}};
        v = Run({index("range_no_sites")}, &t, o);
        Row("... no call sites: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "the argument range of range_no_sites: no call sites"), t);
        o.gameRanges = report("range_one_site", 0, 3);
        o.argRanges = {{"range_one_site", 0, 0, 3, kOneSite, 1}};
        v = Run({index("range_one_site")}, &t, o);
        Row("... one of the exe's two call sites left out: INVALID, the site named",
            v.kind == Verdict::kInvalid &&
                Has(v.line, ("the argument range of range_one_site: the exe calls " + HexOf(kImageIndex) + " at " +
                             HexOf(site2) + " too, which the list of call sites leaves out")
                                .c_str()),
            t);
        o.gameRanges = report("range_not_a_call", 0, 3);
        o.argRanges = {{"range_not_a_call", 0, 0, 3, kNotACall, 3}};
        v = Run({index("range_not_a_call")}, &t, o);
        Row("... a listed call site that is no call of the function: INVALID, the site named",
            v.kind == Verdict::kInvalid &&
                Has(v.line, ("the argument range of range_not_a_call: the listed call site " + HexOf(kCode + 0x104) +
                             " is no direct call or jump to " + HexOf(kImageIndex) + " in the exe")
                                .c_str()),
            t);
        o.gameRanges = "";
        o.argRanges = {{"range_pointer", 0, 0, 3, kBranchSite, 1}};
        v = Run({{RegAt("range_pointer", kImageBranch, reinterpret_cast<const void *>(&IndexOurs), Cdecl(1), Kind::kPure,
                        0),
                  GenIndex}},
                &t, o);
        Row("... a function whose address the exe holds as a value: INVALID (a call through a pointer)",
            v.kind == Verdict::kInvalid &&
                Has(v.line, ("the argument range of range_pointer: the exe holds " + HexOf(kImageBranch) +
                             " as a value at " + HexOf(kImports + 0x1f0))
                                .c_str()),
            t);
        o.gameRanges = report("range_no_reading", 0, 3);
        o.argRanges = {{"range_no_reading", 0, 0, 3, kNoReading, 2}};
        v = Run({index("range_no_reading")}, &t, o);
        Row("... a call site listed without how it was read: INVALID",
            v.kind == Verdict::kInvalid &&
                Has(v.line, ("the argument range of range_no_reading: the call site " + HexOf(site2) +
                             " is listed without how it was read")
                                .c_str()),
            t);
        o.gameRanges = report("range_site_twice", 0, 3);
        o.argRanges = {{"range_site_twice", 0, 0, 3, kTwice, 3}};
        v = Run({index("range_site_twice")}, &t, o);
        Row("... a call site listed twice: INVALID",
            v.kind == Verdict::kInvalid &&
                Has(v.line, ("the argument range of range_site_twice: the call site " + HexOf(site1) +
                             " is listed twice")
                                .c_str()),
            t);
        o.gameRanges = report("range_empty", 0, 3);
        o.argRanges = {{"range_empty", 0, 3, 0, kSites, 2}};
        v = Run({index("range_empty")}, &t, o);
        Row("... a range that holds no value (3 .. 0): INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "the argument range of range_empty: 3 .. 0 holds no value"), t);
        o.gameRanges = report("range_arg", 0, 3);
        o.argRanges = {{"range_arg", 1, 0, 3, kSites, 2}};
        v = Run({index("range_arg")}, &t, o);
        Row("... a range for an argument the function does not have: INVALID",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "the argument range of range_arg: argument number 1 (from 0), of 1"),
            t);
        o.gameRanges = report("range_twice", 0, 3);
        o.argRanges = {{"range_twice", 0, 0, 3, kSites, 2}, {"range_twice", 0, 0, 3, kSites, 2}};
        v = Run({index("range_twice")}, &t, o);
        Row("... two ranges for one argument: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "the argument range of range_twice: argument 1 declared twice"),
            t);
        o.gameRanges = report("range_entries", 0, 3);
        o.argRanges = {{"range_entries", 0, 0, 3, kSites, 2}};
        o.argEntries = {{"range_entries", 0, kEntries, 8, 6, true}};
        v = Run({index("range_entries")}, &t, o);
        o.argEntries.clear();
        Row("... a range for an argument also given as entries: INVALID",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "the argument range of range_entries: argument 1 is also declared another way"),
            t);
        o.gameRanges = report("range_buffer", 0, 3);
        o.argRanges = {{"range_buffer", 0, 0, 3, kSites, 2}};
        o.bufferArgs = {{"range_buffer", 0, 64, nullptr}};
        v = Run({index("range_buffer")}, &t, o);
        o.bufferArgs.clear();
        Row("... a range for an argument that is a caller buffer: INVALID",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "the argument range of range_buffer: argument 1 is also declared another way"),
            t);
        o.gameRanges = report("range_larger", 0, 3);
        o.argRanges = {{"range_larger", 0, 0, 3, kSites, 2}};
        o.largerArgs = {{"range_larger", 0, 4, 8}};
        v = Run({index("range_larger")}, &t, o);
        o.largerArgs.clear();
        Row("... a range for an argument that is a record number of the larger layout: INVALID",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "the argument range of range_larger: argument 1 is also declared another way"),
            t);
        static const PairedValue kRangePairedRows[] = {{0, 3}, {0, 9}};
        o.gameRanges = "";
        o.argRanges = {{"range_paired", 0, 0, 3, kSites, 2}};
        o.pairedArgs = {{"range_paired", {0, 1}, 2, kRangePairedRows, 1}};
        v = Run({{RegAt("range_paired", kCode, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2), Kind::kPure, 2),
                  GenAB}},
                &t, o);
        o.pairedArgs.clear();
        Row("... a range for an argument also paired: INVALID",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "the argument range of range_paired: argument 1 is also declared another way"),
            t);
        o.gameRanges = report("range_typo", 0, 3);
        o.argRanges = {{"range_typ0", 0, 0, 3, kSites, 2}};
        v = Run({index("range_typo")}, &t, o);
        Row("... a range for a name no registration has: INVALID",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "an argument range is declared for range_typ0, which is no registration of the build"),
            t);
        // The generic generator knows nothing of the function: it keeps a declared argument inside the range.
        o.gameRanges = "";
        o.generic = true;
        o.argRanges = {{"range_generic", 0, 0, 3, kSites, 2}};
        v = Run({index("range_generic")}, &t, o);
        o.generic = false;
        Row("... the generic generator on a declared argument: kept inside it (not INVALID)",
            v.kind != Verdict::kInvalid && !Has(v.line, "outside its declared range"), t);
        // A range for the end values only: these are kept inside it, the function's own inputs are not.
        o.gameRanges = report("range_ends_only", 0, 3);
        o.argRanges = {{"range_ends_only", 0, 0, 3, kSites, 2, true}};
        v = Run({index("range_ends_only")}, &t, o);
        Row("a range for the end values only, the game 0 .. 3: SAME, the end values kept inside it",
            v.kind == Verdict::kSame && Has(t, "inside it; end values kept inside it (the function's own inputs are not: 0 .. 3)") &&
                Has(t, "range_ends_only: END VALUES LEFT OUT: 2 of the reports' 6 combination(s)") &&
                Has(t, "range_ends_only: the game's end values: 4 combination(s) from 1 report(s), 4 compared, 0 "
                       "differences"),
            t);
        g_indexOut = true;
        o.gameRanges = report("range_ends_own", 0, 3);
        o.argRanges = {{"range_ends_own", 0, 0, 3, kSites, 2, true}};
        v = Run({index("range_ends_own")}, &t, o);
        g_indexOut = false;
        Row("... a generator gives 4, where ours stops: compared, DIFFERENT (its own inputs are not held to the range)",
            v.kind == Verdict::kDifferent && Has(t, "range_ends_own: eax differs: args 4 "), t);
        o.gameRanges = report("range_ends_wider", 0, 4);
        o.argRanges = {{"range_ends_wider", 0, 0, 3, kSites, 2, true}};
        v = Run({index("range_ends_wider")}, &t, o);
        Row("... the game's report gives 0 .. 4 for such a range: INVALID (the declaration too narrow)",
            v.kind == Verdict::kInvalid &&
                Has(v.line, "the argument range of range_ends_wider: the game gave argument 1 0 .. 4 (test report), "
                            "outside the declared 0 .. 3"),
            t);
        o.gameRanges = report("range_ends_site", 0, 3);
        o.argRanges = {{"range_ends_site", 0, 0, 3, kOneSite, 1, true}};
        v = Run({index("range_ends_site")}, &t, o);
        Row("... a call the list leaves out: INVALID",
            v.kind == Verdict::kInvalid && Has(v.line, "which the list of call sites leaves out"), t);
        o.gameRanges = "";
        o.generic = true;
        o.argRanges = {{"range_ends_generic", 0, 0, 3, kSites, 2, true}};
        v = Run({index("range_ends_generic")}, &t, o);
        o.generic = false;
        Row("... the generic generator: not kept inside it, DIFFERENT outside",
            v.kind == Verdict::kDifferent && Has(t, "range_ends_generic: eax differs: args "), t);
        // Two arguments: one or both with such a range; the other's end values, those beside its ends too, are fed.
        static const CallSite kSumSite[] = {{kCode + 0x134, "pushes 7, then 0"}};
        const auto sum = [](const char *name, int (*ours)(int, int)) {
            return TestFunction{RegAt(name, kCode, reinterpret_cast<const void *>(ours), Cdecl(2), Kind::kPure, 1), GenSum};
        };
        const auto sumReport = [](const char *name) {
            return std::string("{\"format\":1,\"final\":true}\n{\"functions\":[{\"switch\":\"") + name +
                   "\",\"calls\":[9,0],\"arg_min\":[0,5],\"arg_max\":[0,10]}]}\n";
        };
        o.gameRanges = sumReport("range_ends_first");
        o.argRanges = {{"range_ends_first", 0, 0, 0, kSumSite, 1, true}};
        v = Run({sum("range_ends_first", &SumRight)}, &t, o);
        Row("a range for the first argument's end values only: the second's six fed (6 of 18), the 12 left out said",
            v.kind == Verdict::kSame &&
                Has(t, "range_ends_first: the game's end values: 6 combination(s) from 1 report(s), 6 compared, 0 "
                       "differences") &&
                Has(t, "range_ends_first: END VALUES LEFT OUT: 12 of the reports' 18 combination(s)"),
            t);
        o.gameRanges = sumReport("range_ends_beside");
        o.argRanges = {{"range_ends_beside", 0, 0, 0, kSumSite, 1, true}};
        v = Run({sum("range_ends_beside", &SumWrongAt11)}, &t, o);
        Row("... ours wrong only one above the second argument's end: DIFFERENT",
            v.kind == Verdict::kDifferent && Has(t, "range_ends_beside: eax differs: args 0 11 "), t);
        o.gameRanges = sumReport("range_ends_both");
        o.argRanges = {{"range_ends_both", 0, 0, 0, kSumSite, 1, true}, {"range_ends_both", 1, 5, 10, kSumSite, 1, true}};
        v = Run({sum("range_ends_both", &SumRight)}, &t, o);
        Row("... for both arguments: 4 of 18 fed, the 14 left out said",
            v.kind == Verdict::kSame &&
                Has(t, "range_ends_both: the game's end values: 4 combination(s) from 1 report(s), 4 compared, 0 "
                       "differences") &&
                Has(t, "range_ends_both: END VALUES LEFT OUT: 14 of the reports' 18 combination(s)"),
            t);
        // A function without a declaration: its lines the same whether another function of the run has one or not.
        const auto ownLines = [](const std::string &text, const char *name) {
            std::string out, line;
            for (char c : text) {
                if (c != '\n') {
                    line += c;
                    continue;
                }
                if (line.find(name) != std::string::npos && line.find("second") == std::string::npos) {
                    out += line + "\n";
                }
                line.clear();
            }
            return out;
        };
        o.gameRanges = report("range_other", 0, 3);
        o.argRanges = {{"range_other", 0, 0, 3, kSites, 2}};
        std::string with, without;
        const TestFunction plain{Reg("range_plain", &PAdd, reinterpret_cast<const void *>(&PAddOurs), Cdecl(2),
                                     Kind::kPure, {}, 0xffffffffu, 2),
                                 GenAB};
        const Verdict v1 = Run({plain, index("range_other")}, &with, o);
        o.argRanges.clear();
        const Verdict v2 = Run({plain, index("range_other")}, &without, o);
        Row("a function without a declaration: its lines the same with and without another function's declaration",
            v1.kind == Verdict::kSame && v2.kind == Verdict::kDifferent && !ownLines(with, "range_plain").empty() &&
                ownLines(with, "range_plain") == ownLines(without, "range_plain"),
            with + without);
    }
    std::printf("SELF-TEST: %s (%d of %d rows gave their result)\n", g_failed ? "FAILED" : "PASSED", g_rows - g_failed,
                g_rows);
    std::printf("RESULT: %s (%d failure(s))\n", g_failed ? "FAIL" : "PASS", g_failed);
    return g_failed ? 1 : 0;
}

} // namespace core::reimpl::offline
