// Offline test of Yongle's larger tables (games/emperor/relocation.cpp, larger_tables.cpp; core/hook/relocate.h). No
// game, no DLL.
//
//   test_relocation.exe                    the switch (the modes Yongle offers); nothing else without the exe
//   test_relocation.exe --saves <list>     the saves named in this file (UTF-8, one path a line): which of them the check
//                                          before the game reads one would refuse, and how long it takes
//   test_relocation.exe --exe <Emperor.exe> on your own Emperor.exe 1.0.1.0 (read only; its image is copied into
//                                          memory of this program):
//     - the list: every field, kept field and number holds what the list says; the larger layout with the game's
//       counts and with the larger ones (every field's new value, every number, no other byte of the code changed;
//       the old place unreadable in the guarded mode);
//     - the hooks on the copy, running the game's own code where it matters: figure_free_pop and figure_free_push
//       (the ring's code as the exe has it) with the second layer, building_create's search for several numbers in a
//       row (the search as the exe has it, its two exits sent back to the caller) with the game's byte and with the
//       larger one, the capped search, the lists cut on saving, the figure list filled on loading, the extra routes
//       cleared, and the save check (each condition, and a fault).
#include "core/diag/guard.h"
#include "core/hook/limit_table.h"
#include "core/hook/relocate.h"
#include "core/hook/site.h"
#include "core/hook/test_places.h"
#include "core/log.h"
#include "core/platform/exe_identity.h"
#include "core/ui/notice.h"
#include "games/emperor/game_load.h"
#include "games/emperor/larger_tables.h"
#include "games/emperor/player_file.h"
#include "games/emperor/relocation.h"
#include "games/emperor/save_svx.h"
#include "games/emperor/test_player_file.h"
#include "games/emperor/test_save_svx.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <iterator>
#include <cwchar>
#include <string>
#include <vector>

namespace core::output { // the exe check's notice is not shown here (stub)
void SetNoticeFromFirstFrame(const char *, unsigned)
{
}
} // namespace core::output

namespace {
const char *g_notice = nullptr;
}

namespace core::ui::notice { // what the save check shows (stub: remembered)
void Post(const char *text, bool)
{
    g_notice = text;
    SaveSvxNotice(text);
}
void Post(const core::lang::Str &text, bool red)
{
    Post(core::lang::Tr(text), red);
}
} // namespace core::ui::notice

extern "C" { // games/emperor/larger_tables: the detour at 0x4e1f61 and where it goes on
extern void *g_emperorFiguresRead;
void emperor_figures_read_detour(void);
}

namespace {

namespace rl = core::relocate;
namespace cs = core::site;
namespace lt = emperor::larger_tables;

int g_fails = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-90s %s\n", what, ok ? "ok" : "FAILED");
    g_fails += ok ? 0 : 1;
}

DWORD Get(DWORD gameAddress)
{
    DWORD v;
    std::memcpy(&v, reinterpret_cast<const void *>(gameAddress + cs::g_imageShift), 4);
    return v;
}

void Put(DWORD gameAddress, DWORD v)
{
    std::memcpy(reinterpret_cast<void *>(gameAddress + cs::g_imageShift), &v, 4);
}

// Writes the copy's code (it is read-only like the exe's).
void Code(DWORD gameAddress, const void *bytes, DWORD size)
{
    BYTE *p = reinterpret_cast<BYTE *>(gameAddress + cs::g_imageShift);
    DWORD old = 0;
    VirtualProtect(p, size, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(p, bytes, size);
    VirtualProtect(p, size, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, size);
}

void Jump(DWORD from, DWORD to)
{
    BYTE j[5] = {0xe9};
    const DWORD rel = to - (from + 5);
    std::memcpy(j + 1, &rel, 4);
    Code(from, j, 5);
}

BYTE *g_image = nullptr;

bool LoadExe(const char *path)
{
    rl::ResetForTest();
    if (g_image) {
        VirtualFree(g_image, 0, MEM_RELEASE);
        g_image = nullptr;
    }
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    std::vector<BYTE> file(GetFileSize(f, nullptr));
    DWORD got = 0;
    const bool ok = ReadFile(f, file.data(), static_cast<DWORD>(file.size()), &got, nullptr) && got == file.size();
    CloseHandle(f);
    if (!ok) {
        return false;
    }
    char sha[65];
    core::exe::Sha256(file.data(), file.size(), sha);
    if (std::strcmp(sha, "6373328bfc5c4886d9abc9544eb706e89e7d465b18176ea8205fe27aaee53c0e") != 0) {
        std::printf("not Emperor.exe 1.0.1.0: %s\n", sha);
        return false;
    }
    const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(file.data());
    const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS32 *>(file.data() + dos->e_lfanew);
    const DWORD size = nt->OptionalHeader.SizeOfImage, base = nt->OptionalHeader.ImageBase;
    g_image = static_cast<BYTE *>(VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!g_image) {
        return false;
    }
    std::memcpy(g_image, file.data(), nt->OptionalHeader.SizeOfHeaders);
    const auto *s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        const DWORD n = s[i].SizeOfRawData < s[i].Misc.VirtualSize ? s[i].SizeOfRawData : s[i].Misc.VirtualSize;
        std::memcpy(g_image + s[i].VirtualAddress, file.data() + s[i].PointerToRawData, n);
        if (s[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) {
            DWORD old = 0;
            VirtualProtect(g_image + s[i].VirtualAddress, s[i].Misc.VirtualSize, PAGE_EXECUTE_READ, &old);
        }
    }
    cs::g_imageShift = reinterpret_cast<DWORD>(g_image) - base;
    return true;
}

// A place far from the copy of the exe's image, as the system gives the game one (there tens of MB lie between them; here
// the first free memory is right behind the copy, in reach of the longest records). Freed by the next call.
void *ReserveFar(DWORD bytes)
{
    static void *last = nullptr;
    if (last) {
        VirtualFree(last, 0, MEM_RELEASE);
        last = nullptr;
    }
    for (DWORD at = reinterpret_cast<DWORD>(g_image) + 0x4000000; !last && at < 0x70000000; at += 0x1000000) {
        last = VirtualAlloc(reinterpret_cast<void *>(at & ~0xffffu), bytes, MEM_RESERVE, PAGE_NOACCESS);
    }
    return last;
}

// The first free place behind the copy of the exe's image: in reach of the longest records. Freed by the next call.
void *ReserveNear(DWORD bytes)
{
    static void *last = nullptr;
    if (last) {
        VirtualFree(last, 0, MEM_RELEASE);
        last = nullptr;
    }
    const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(g_image);
    const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS32 *>(g_image + dos->e_lfanew);
    const DWORD end = (reinterpret_cast<DWORD>(g_image) + nt->OptionalHeader.SizeOfImage + 0xffff) & ~0xffffu;
    for (DWORD at = end; !last && at < end + 0x800000; at += 0x10000) {
        last = VirtualAlloc(reinterpret_cast<void *>(at), bytes, MEM_RESERVE, PAGE_NOACCESS);
    }
    return last;
}

// Too near the old place: nothing moved, not a byte of the code or the data written.
void TooNear(const char *path)
{
    rl::SetReserveForTest(&ReserveNear);
    for (rl::Mode mode : {rl::Mode::kEnlarged, rl::Mode::kEnlargedReserved}) {
        if (!LoadExe(path)) {
            Check(false, "too near: the exe read");
            break;
        }
        const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(g_image);
        const DWORD size = reinterpret_cast<const IMAGE_NT_HEADERS32 *>(g_image + dos->e_lfanew)->OptionalHeader.SizeOfImage;
        const std::vector<BYTE> before(g_image, g_image + size);
        const bool moved = rl::Run(emperor::relocation::Plan(), mode, true, true);
        Check(!moved && cs::g_movedCount == 0 && !cs::g_largerLayout && !cs::g_largerMemory &&
                  std::memcmp(before.data(), g_image, size) == 0,
              "too near the old place: nothing moved");
        rl::ResetForTest();
    }
    rl::SetReserveForTest(&ReserveFar);
}

const char *g_exePath = nullptr;

bool FreshExe()
{
    return LoadExe(g_exePath);
}

// As the system gives the places, on the exe's own list: the first ones behind the copy are too near.
void Places(const char *path)
{
    g_exePath = path;
    rl::SetReserveForTest(nullptr);
    test_places::Check("places, the exe", emperor::relocation::Plan(), false, &FreshExe, &Check);
    test_places::AllTooNear(emperor::relocation::Plan(), &FreshExe, &Check);
    test_places::Given(emperor::relocation::Plan(), &FreshExe, &Check);
}

void SetEnv(const wchar_t *value)
{
    SetEnvironmentVariableW(L"IMPRESSIONS_LIMIT_TABLES", value);
}

void Switch()
{
    bool capped = true;
    SetEnv(nullptr);
    Check(emperor::relocation::Requested(&capped) == rl::Mode::kEnlarged && !capped,
          "switch: not set (as a player starts the game): the larger counts");
    SetEnv(L"    ");
    Check(emperor::relocation::Requested(&capped) == rl::Mode::kEnlarged && !capped, "switch: blank: as not set");
    SetEnv(L"off    ");
    Check(emperor::relocation::Requested(&capped) == rl::Mode::kOff && !capped, "switch: off (padded): the game's own");
    for (const wchar_t *v : {static_cast<const wchar_t *>(nullptr), L"   ", L"on", L"on   "}) {
        SetEnvironmentVariableW(L"IMPRESSIONS_SAVE_SVX", v);
        Check(emperor::save_svx::Wanted(), "switch: our own save format: not set, blank or on: ours");
    }
    for (const wchar_t *v : {L"off", L"off   "}) {
        SetEnvironmentVariableW(L"IMPRESSIONS_SAVE_SVX", v);
        Check(!emperor::save_svx::Wanted(), "switch: our own save format: off: the game's own files");
    }
    SetEnvironmentVariableW(L"IMPRESSIONS_SAVE_SVX", nullptr);
    SetEnv(L"enlarged_capped   ");
    Check(emperor::relocation::Requested(&capped) == rl::Mode::kEnlarged && capped,
          "switch: enlarged_capped (padded): the larger counts, capped");
    SetEnv(L"enlarged");
    Check(emperor::relocation::Requested(&capped) == rl::Mode::kEnlarged && !capped, "switch: enlarged");
    SetEnv(L"enlarged_guarded");
    Check(emperor::relocation::Requested(&capped) == rl::Mode::kEnlargedGuarded, "switch: enlarged_guarded");
    SetEnv(L"enlarged_layout");
    Check(emperor::relocation::Requested(&capped) == rl::Mode::kEnlargedLayout, "switch: enlarged_layout");
    SetEnv(L"enlarged_reserved");
    Check(emperor::relocation::Requested(&capped) == rl::Mode::kEnlargedReserved, "switch: enlarged_reserved");
    SetEnv(L"moved");
    Check(emperor::relocation::Requested(&capped) == rl::Mode::kOff, "switch: moved is not offered: off");
    SetEnv(L"enlarged_layout_guarded");
    Check(emperor::relocation::Requested(&capped) == rl::Mode::kOff, "switch: enlarged_layout_guarded: off");
    SetEnv(nullptr);
}

// ---- The list on the exe ----

constexpr DWORD kPaths = 0x10345c0, kFigures = 0x10ae6e0, kFiguresEnd = 0x10aeeb0;

void RealExe(const char *path, rl::Mode mode)
{
    const bool counts = mode == rl::Mode::kEnlarged || mode == rl::Mode::kEnlargedGuarded;
    const char *name = counts ? (mode == rl::Mode::kEnlargedGuarded ? "guarded" : "larger counts") : "layout only";
    char what[160];
    if (!LoadExe(path)) {
        Check(false, "the exe: Emperor.exe 1.0.1.0 read");
        return;
    }
    const rl::Plan &p = emperor::relocation::Plan();
    Check(rl::ValuesHash(p) == p.valuesHash && p.tableCount == 2 && p.fieldCount == 41 && p.keptCount == 5 &&
              p.enlarge->numberCount == 37,
          "the list: 2 tables, 41 fields, 5 kept, 37 numbers; the fields' values hash to the list's");
    std::vector<DWORD> old(p.fieldCount);
    for (int i = 0; i < p.fieldCount; ++i) {
        old[i] = Get(p.fields[i].address);
    }
    std::vector<BYTE> code(p.codeHigh - p.codeLow);
    std::memcpy(code.data(), reinterpret_cast<const void *>(p.codeLow + cs::g_imageShift), code.size());
    Check(rl::Run(p, mode, true, true) && cs::g_largerLayout, (std::snprintf(what, sizeof(what), "%s: moved", name), what));
    const DWORD paths = cs::Map(kPaths), figures = cs::Map(kFigures);
    Check(paths != kPaths && figures == paths + 4000 * 500, (std::snprintf(what, sizeof(what),
                                                                           "%s: route_figures right after 4,000 routes",
                                                                           name),
                                                             what));
    int wrong = 0, ends = 0;
    for (int i = 0; i < p.fieldCount; ++i) {
        const bool owners = p.fields[i].add == 1;
        DWORD want = (owners ? figures : paths) + (old[i] - (owners ? kFigures : kPaths));
        if (old[i] == kFiguresEnd) {
            ++ends;
            want = figures + (counts ? 8000 : 2000);
        }
        wrong += Get(p.fields[i].address) != want;
    }
    std::snprintf(what, sizeof(what), "%s: every field's new value (the two loop ends: %s)", name,
                  counts ? "4,000 owners" : "1,000 owners");
    Check(wrong == 0 && ends == 2, what);
    bool kept = true;
    for (int i = 0; i < p.keptCount; ++i) {
        kept = kept && Get(p.kept[i].address) == kFiguresEnd;
    }
    Check(kept, (std::snprintf(what, sizeof(what), "%s: the variable 0x10aeeb0 stays (5 instructions)", name), what));
    int limits = 0, layout = 0;
    bool numbers = true;
    for (int i = 0; i < p.enlarge->numberCount; ++i) {
        const rl::Number &n = p.enlarge->numbers[i];
        const DWORD now = n.width == 4 ? Get(n.address) : Get(n.address) & 0xff;
        numbers = numbers && now == (n.limit && !counts ? n.from : n.to);
        (n.limit ? limits : layout)++;
    }
    Check(numbers && limits == 35 && layout == 2,
          (std::snprintf(what, sizeof(what), "%s: the 35 limits %s, the 2 clear lengths larger", name,
                         counts ? "larger" : "the game's"),
           what));
    std::vector<bool> may(code.size());
    for (int i = 0; i < p.fieldCount; ++i) {
        for (int k = 0; k < 4; ++k) {
            may[p.fields[i].address - p.codeLow + k] = true;
        }
    }
    for (int i = 0; i < p.enlarge->numberCount; ++i) {
        for (int k = 0; k < p.enlarge->numbers[i].width; ++k) {
            may[p.enlarge->numbers[i].address - p.codeLow + k] = true;
        }
    }
    int other = 0;
    const BYTE *now = reinterpret_cast<const BYTE *>(p.codeLow + cs::g_imageShift);
    for (std::size_t i = 0; i < code.size(); ++i) {
        other += !may[i] && now[i] != code[i];
    }
    Check(other == 0, (std::snprintf(what, sizeof(what), "%s: no other byte of the code changed (the ring's 1,999, "
                                                         "the new city's 2,000)",
                                     name),
                       what));
    Check(Get(0x4ebc19) == 2000 && Get(0x4e23b1) == 1999 && Get(0x4e9ff6) == 1999,
          (std::snprintf(what, sizeof(what), "%s: the ring keeps its 1,999 numbers", name), what));
    if (mode == rl::Mode::kEnlargedGuarded) {
        MEMORY_BASIC_INFORMATION mbi{};
        VirtualQuery(reinterpret_cast<void *>(0x1040000 + cs::g_imageShift), &mbi, sizeof(mbi));
        Check(mbi.Protect == PAGE_NOACCESS, "guarded: the routes' old place is unreadable");
    }
    Check(core::site::LimitTable{kPaths, 500, 1000}.Count() == (counts ? 4000u : 1000u) &&
              core::site::LimitTable{kFigures, 2, 1000}.Count() == (counts ? 4000u : 1000u),
          (std::snprintf(what, sizeof(what), "%s: the two tables' counts", name), what));
}

// ---- The hooks on the copy ----

constexpr DWORD kBuildingList = 0x8c7630, kFigureList = 0x10315d8, kRing = 0x1032678, kMapBuildingList = 0x115d4f0;

struct Object {
    BYTE b[0x19c];
};
std::vector<Object> g_objects; // buildings and figures (both fit in 0x19c bytes)
std::vector<DWORD> g_buildingSlots, g_figureSlots;

void SetList(DWORD list, std::vector<DWORD> &slots, int length, int first, int inUse)
{
    slots.assign(length + 16, 0); // room for the filling's push_back
    for (int i = 0; i < length; ++i) {
        slots[i] = reinterpret_cast<DWORD>(&g_objects[first + i]);
    }
    Put(list + 8, reinterpret_cast<DWORD>(slots.data()));
    Put(list + 0xc, reinterpret_cast<DWORD>(slots.data() + length));
    for (int i = 0; i < length; ++i) {
        std::memset(&g_objects[first + i], 0, sizeof(Object));
        g_objects[first + i].b[inUse] = 0;
    }
}

BYTE &Building(int i)
{
    return reinterpret_cast<BYTE *>(g_buildingSlots[i])[4];
}

BYTE &Figure(int i)
{
    return reinterpret_cast<BYTE *>(g_figureSlots[i])[0x16];
}

int Length(DWORD list)
{
    return static_cast<int>((Get(list + 0xc) - Get(list + 8)) / 4);
}

void Ring(std::initializer_list<int> numbers)
{
    Put(kRing, 0);
    Put(kRing + 4, static_cast<DWORD>(numbers.size()));
    Put(kRing + 8, static_cast<DWORD>(numbers.size()));
    int k = 0;
    for (int n : numbers) {
        Put(kRing + 0xc + 4 * k++, static_cast<DWORD>(n));
    }
}

void FreeNumbers()
{
    lt::ForgetForTest(false);
    SetList(kFigureList, g_figureSlots, 8000, 0, 0x16);
    Ring({5, 7});
    Check(lt::PopForTest() == 5 && lt::PopForTest() == 7 && !lt::TooLargeToSave(),
          "figure numbers: the ring has numbers: the game's, in its order (the exe's code)");
    Figure(2000) = 1;
    const int second = lt::PopForTest();
    Check(second == 2001 && lt::TooLargeToSave(), "figure numbers: the ring empty: the first free slot from 2,000; "
                                                  "the city may not be saved since");
    for (int i = 2000; i < 8000; ++i) {
        Figure(i) = 1;
    }
    Check(lt::PopForTest() == -1, "figure numbers: the ring empty and every slot from 2,000 in use: -1 (the game's)");
    lt::ForgetForTest(true);
    for (int i = 2000; i < 8000; ++i) {
        Figure(i) = 0;
    }
    Check(lt::PopForTest() == -1 && !lt::TooLargeToSave(), "figure numbers, capped: the ring empty: -1, as the game");
    lt::ForgetForTest(false);
    Ring({});
    lt::PushForTest(2500);
    Check(Get(kRing + 8) == 0 && Get(kRing + 4) == 0, "figure numbers: 2,500 given back does not go into the ring");
    lt::PushForTest(7);
    Check(Get(kRing + 8) == 1 && Get(kRing + 0xc) == 7 && lt::PopForTest() == 7,
          "figure numbers: 7 given back goes into the ring (the exe's code) and comes out again");
    Ring({});
    for (int i = 2000; i < 8000; ++i) {
        Figure(i) = 0;
    }
    Check(lt::PopForTest() == 2000, "figure numbers: a number from 2,000 whose figure is gone is given again");
    lt::ForgetForTest(false);
}

// building_create's search on the copy: the take (0x42d6da) and the "full" exit (0x42d768) go straight to the
// function's own epilogues (the number taken, or 0), so no building is made and no warning shown; the search between
// is the exe's.
void Rows()
{
    Jump(0x42d6da, 0x42d75c); // mov eax, ebx; pops; ret 0x14 (ebx: the first number of the row)
    Jump(0x42d768, 0x42d776); // xor eax, eax; pops; ret 0x14
    // The two absolute addresses on the way, made the copy's: the flag building_create sets first (0x42d55d, mov byte
    // ptr [0x11a27d4], 1) and the list 0x5ef190 returns (mov eax, 0x1e53538) for the check of a taken number.
    const DWORD flag = 0x11a27d4 + cs::g_imageShift, taken = 0x1e53538 + cs::g_imageShift;
    Code(0x42d55f, &flag, 4);
    Code(0x5ef191, &taken, 4);
    lt::ForgetForTest(false);
    // The check of several in a row as the hook puts it in: a jump at 0x42d628 to the detour, which goes on with the
    // game's 5 bytes (copied to a stub, then back to 0x42d62d) or to the "full" exit.
    static BYTE gameBytes[5];
    std::memcpy(gameBytes, reinterpret_cast<const void *>(0x42d628 + cs::g_imageShift), 5);
    BYTE *stub = static_cast<BYTE *>(VirtualAlloc(nullptr, 16, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    std::memcpy(stub, gameBytes, 5);
    stub[5] = 0xe9;
    const DWORD rel = (0x42d62d + cs::g_imageShift) - (reinterpret_cast<DWORD>(stub) + 10);
    std::memcpy(stub + 6, &rel, 4);
    lt::SetRowForTest(stub, reinterpret_cast<void *>(0x42d768 + cs::g_imageShift));
    const auto run = [](int length, std::initializer_list<int> free, int inARow, bool hook) {
        SetList(kBuildingList, g_buildingSlots, length, 8000, 4);
        for (int i = 1; i < length; ++i) {
            Building(i) = 1;
        }
        for (int i : free) {
            Building(i) = 0;
        }
        if (hook) {
            Jump(0x42d628, reinterpret_cast<DWORD>(lt::RowDetourForTest()) - cs::g_imageShift);
        }
        else {
            Code(0x42d628, gameBytes, 5);
        }
        return lt::CreateForTest(1, 10, 10, inARow, 0);
    };
    const bool game = false, larger = true;
    Check(run(12, {10, 11}, 3, game) == 10, "rows, the game's search: two free at the end for three: taken (the "
                                            "game's error)");
    Check(run(12, {10, 11}, 3, larger) == 0, "rows, with the check: two free at the end for three: full (0)");
    Check(run(12, {11}, 2, larger) == 0, "rows, with the check: the last slot free for two: full (the game calls "
                                         "vector::at past the end there)");
    Check(run(12, {9, 10, 11}, 3, game) == 9 && run(12, {9, 10, 11}, 3, larger) == 9,
          "rows: three free at the end for three: taken, with and without the check");
    Check(run(12, {2, 3, 4, 10, 11}, 3, game) == 2 && run(12, {2, 3, 4, 10, 11}, 3, larger) == 2,
          "rows: an earlier row long enough: that one, with and without the check");
    Check(run(12, {2, 3, 10, 11}, 3, larger) == 0 && run(12, {2, 3, 10, 11}, 3, game) == 10,
          "rows: two short rows: full with the check, the end without");
    Check(run(12, {}, 3, larger) == 0 && run(12, {}, 1, larger) == 0, "rows: nothing free: full");
    Check(run(12, {11}, 1, larger) == 11, "rows: one for one at the end: taken");
    Check(!lt::TooLargeToSave(), "rows: numbers below 4,000: the city may be saved");
    Check(run(4010, {4005}, 1, larger) == 4005 && lt::TooLargeToSave(),
          "buildings: number 4,005 given: the city may not be saved since");
    lt::ForgetForTest(true);
    const DWORD end = Get(kBuildingList + 0xc);
    Check(run(4010, {4005}, 1, game) == 0 && Get(kBuildingList + 0xc) == Get(kBuildingList + 8) + 4010 * 4,
          "buildings, capped: only 4,005 free: full, as the game; the list's end put back");
    (void)end;
    Check(run(4010, {3000, 4005}, 1, game) == 3000, "buildings, capped: 3,000 free: 3,000, as the game");
    // The shift test (K = 100): the search starts at K + 1 (the first number written into mov ebx, 1 as the shift
    // test writes it) and the list ends at K + 4,000 while the game searches.
    const DWORD first = 101, one = 1;
    Code(0x42d5d3, &first, 4);
    lt::SetShiftForTest({100, 0, 0});
    Check(run(4110, {50, 105}, 1, game) == 105, "buildings, shift test: 50 and K + 5 free: K + 5 (the search from "
                                                "K + 1)");
    Check(run(4110, {50, 4105}, 1, game) == 0 && Get(kBuildingList + 0xc) == Get(kBuildingList + 8) + 4110 * 4,
          "buildings, shift test: 50 and K + 4,005 free: full, as the game with 5 and 4,005; the list's end put back");
    Check(run(4110, {4099}, 1, game) == 4099, "buildings, shift test: K + 3,999 free: taken");
    Code(0x42d5d3, &one, 4);
    Code(0x42d628, gameBytes, 5);
    lt::ForgetForTest(false);
}

// ---- The shift test and the count after a load ----

std::vector<std::pair<int, int>> g_counted;
int g_effects = 0, g_cleared = 0;
void __cdecl FakeCount(int number, int add)
{
    g_counted.emplace_back(number, add);
}
void __cdecl FakeEffectAdd()
{
    ++g_effects;
}
void __fastcall FakeRingClear(void *ring, void *)
{
    ++g_cleared;
    std::memset(ring, 0, 0xc);
}

BYTE &FigureKind(int i)
{
    return reinterpret_cast<BYTE *>(g_figureSlots[i])[0x12];
}

// The switches as the test runner sets them: every run gets both variables, padded with spaces to 400 characters.
void ShiftVariables()
{
    const auto set = [](const wchar_t *name, const wchar_t *value, bool pad) {
        std::wstring v = value;
        if (pad) {
            v.resize(400 - std::wcslen(name) - 1, L' ');
        }
        SetEnvironmentVariableW(name, v.c_str());
    };
    const wchar_t *const kShift = L"IMPRESSIONS_LIMIT_SHIFT", *const kBreak = L"IMPRESSIONS_LIMIT_SHIFT_BREAK";
    lt::Shift k;
    bool valid = true;
    SetEnvironmentVariableW(kShift, nullptr);
    Check(!lt::ShiftAskedForTest(&k, &valid) && !valid, "shift switch: missing: not asked");
    set(kShift, L"", true);
    Check(!lt::ShiftAskedForTest(&k, &valid) && !valid, "shift switch: only spaces: not asked");
    set(kShift, L"4000,4000,2000", true);
    valid = false;
    Check(lt::ShiftAskedForTest(&k, &valid) && valid && k.building == 4000 && k.figure == 4000 && k.route == 2000,
          "shift switch: 4000,4000,2000 padded to 400 characters: read");
    set(kShift, L"12000,6000,3000", false);
    Check(lt::ShiftAskedForTest(&k, &valid) && valid && k.building == 12000 && k.figure == 6000 && k.route == 3000,
          "shift switch: 12000,6000,3000 (the top of the larger counts): read");
    set(kShift, L"12001,0,0", true);
    Check(lt::ShiftAskedForTest(&k, &valid) && !valid, "shift switch: buildings K + 3,999 past 15,999: not valid");
    set(kShift, L"0,100,0", true);
    Check(lt::ShiftAskedForTest(&k, &valid) && !valid,
          "shift switch: figures K 100 (the moved numbers would meet the game's 1 .. 1,999): not valid");
    set(kShift, L"0,2000,0", true);
    Check(lt::ShiftAskedForTest(&k, &valid) && valid, "shift switch: figures only, K 2,000: read");
    set(kShift, L"0,0,0", true);
    Check(lt::ShiftAskedForTest(&k, &valid) && !valid, "shift switch: all K 0: not valid");
    set(kShift, L"4000,4000,2000x", true);
    Check(lt::ShiftAskedForTest(&k, &valid) && !valid, "shift switch: something after the numbers: not valid");
    std::wstring tooLong(2000, L'1');
    SetEnvironmentVariableW(kShift, tooLong.c_str());
    Check(lt::ShiftAskedForTest(&k, &valid) && !valid, "shift switch: too long to read: asked, not valid");
    SetEnvironmentVariableW(kShift, nullptr);
    set(kBreak, L"walk", true);
    Check(lt::BreakAskedForTest(L"walk") && !lt::BreakAskedForTest(L"counts"),
          "break switch: walk padded: walk, not counts");
    set(kBreak, L"", true);
    Check(!lt::BreakAskedForTest(L"walk") && !lt::BreakAskedForTest(L""), "break switch: only spaces: nothing");
    SetEnvironmentVariableW(kBreak, nullptr);

    // The shift test's start: every place it writes is checked first; then the first building number (building_create,
    // mov ebx, 1), the first route number (route_find_free, mov dword ptr [edi], 1), the route search's bound (1,000
    // past the first) and the four sizes of the route save items (4,000 records) are written. One place not the
    // known code, or the switch missing, or the larger counts not capped: nothing written.
    struct Place {
        DWORD at;
        BYTE code[2];
        int codeBytes;
        DWORD game;
    };
    const Place places[] = {{0x42d5d2, {0xbb}, 1, 1},         {0x4e262f, {0xc7, 0x07}, 2, 1},
                            {0x52ffd0, {0x68}, 1, 2000},      {0x52ffe1, {0x68}, 1, 500000},
                            {0x5307d0, {0x68}, 1, 2000},      {0x5307e1, {0x68}, 1, 500000}};
    constexpr DWORD kBound = 0x4e267d;
    BYTE kept[7][6];
    for (int i = 0; i < 6; ++i) {
        std::memcpy(kept[i], reinterpret_cast<const BYTE *>(places[i].at + cs::g_imageShift), 6);
    }
    std::memcpy(kept[6], reinterpret_cast<const BYTE *>(kBound + cs::g_imageShift), 4);
    const auto value = [](DWORD at) {
        DWORD v;
        std::memcpy(&v, reinterpret_cast<const BYTE *>(at + cs::g_imageShift), 4);
        return v;
    };
    const auto gameCode = [&] {
        for (const Place &p : places) {
            Code(p.at, p.code, p.codeBytes);
            Code(p.at + p.codeBytes, &p.game, 4);
        }
        const DWORD bound = 1000;
        Code(kBound, &bound, 4);
    };
    const auto untouched = [&] {
        bool same = value(kBound) == 1000 && !lt::ShiftNow().Any();
        for (const Place &p : places) {
            same = same && value(p.at + p.codeBytes) == p.game;
        }
        return same;
    };
    gameCode();
    lt::ForgetForTest(true);
    set(kShift, L"4000,4000,2000", true);
    lt::StartShiftForTest();
    const lt::Shift on = lt::ShiftNow();
    Check(on.building == 4000 && on.figure == 4000 && on.route == 2000 && value(0x42d5d3) == 4001 &&
              value(0x4e2631) == 2001 && value(kBound) == 3000 && value(0x52ffd1) == 8000 &&
              value(0x52ffe2) == 2000000 && value(0x5307d1) == 8000 && value(0x5307e2) == 2000000,
          "shift start, 4000,4000,2000: buildings from 4,001, routes from 2,001 to the bound 3,000, the route save "
          "items 4,000 records (8,000 and 2,000,000 bytes)");
    gameCode();
    lt::ForgetForTest(true);
    set(kShift, L"12000,6000,3000", true);
    lt::StartShiftForTest();
    Check(value(0x42d5d3) == 12001 && value(0x4e2631) == 3001 && value(kBound) == 4000,
          "shift start, 12000,6000,3000: buildings from 12,001, routes from 3,001 to the bound 4,000");
    gameCode();
    lt::ForgetForTest(true);
    set(kShift, L"4000,4000,2000", true);
    const BYTE other = 0x6a; // push imm8, not push imm32: not the known code
    Code(0x5307d0, &other, 1);
    lt::StartShiftForTest();
    Code(0x5307d0, places[4].code, 1);
    Check(untouched(), "shift start, one place not the known code: nothing written, the shift off");
    gameCode();
    lt::ForgetForTest(true);
    const DWORD larger = 4000; // the bound still the larger one: the capped variant did not put it back
    Code(kBound, &larger, 4);
    lt::StartShiftForTest();
    const bool boundKept = value(kBound) == 4000 && value(0x4e2631) == 1 && !lt::ShiftNow().Any();
    Check(boundKept, "shift start, the route search's bound not the game's: nothing written, the shift off");
    gameCode();
    lt::ForgetForTest(false);
    lt::StartShiftForTest();
    Check(untouched(), "shift start, the larger counts not capped: nothing written, the shift off");
    gameCode();
    lt::ForgetForTest(true);
    SetEnvironmentVariableW(kShift, nullptr);
    lt::StartShiftForTest();
    Check(untouched(), "shift start, no switch: nothing written, the shift off");
    for (int i = 0; i < 6; ++i) {
        Code(places[i].at, kept[i], 6);
    }
    Code(kBound, kept[6], 4);
    lt::ForgetForTest(false);
}

void Shifted()
{
    ShiftVariables();
    lt::SetRebuildForTest(&FakeCount, &FakeEffectAdd, &FakeRingClear);
    // figure numbers given back: only K + 1 .. K + 1,999 into the ring
    lt::ForgetForTest(true);
    lt::SetShiftForTest({0, 100, 0});
    SetList(kFigureList, g_figureSlots, 8000, 0, 0x16);
    Ring({});
    lt::PushForTest(50);
    lt::PushForTest(2100);
    const bool out = Get(kRing + 8) == 0;
    lt::PushForTest(150);
    lt::PushForTest(2099);
    Check(out && Get(kRing + 8) == 2 && lt::PopForTest() == 150 && lt::PopForTest() == 2099,
          "shift test: numbers given back: 50 and K + 2,000 not into the ring, K + 50 and K + 1,999 are");
    // after a load: the ring and the counts again on K + 1,999 .. K + 1, then the figures outside
    for (int i = 101; i <= 2099; ++i) {
        Figure(i) = 1;
    }
    Figure(150) = 0, Figure(120) = 0, Figure(130) = 2, FigureKind(140) = 1;
    Figure(50) = 1, Figure(2200) = 1, Figure(2300) = 2;
    Ring({});
    g_counted.clear(), g_effects = 0, g_cleared = 0;
    lt::AfterRebuild();
    bool order = true;
    for (std::size_t i = 1; i < g_counted.size(); ++i) {
        order = order && g_counted[i].second == 1;
    }
    const bool rebuilt = g_cleared == 1 && Get(kRing + 8) == 2 && lt::PopForTest() == 150 && lt::PopForTest() == 120;
    Check(rebuilt, "shift test, after a load: the ring emptied, then K + 50 and K + 20 put back, in the game's order");
    Check(g_counted.size() == 1999 - 3 + 2 && g_effects == 1 && order && g_counted.front().first == 2099,
          "shift test, after a load: K + 1,999 down to K + 1 counted (not the free ones nor state 2), from K + 1,999; "
          "the one effect; 50 and 2,200 outside counted too");
    // the game's numbers (no shift): the figures from 2,000 on counted after the game's walk (a figure past the
    // game's 2,000 must not drop out of the counts after a load), the ring left
    lt::ForgetForTest(false);
    SetList(kFigureList, g_figureSlots, 8000, 0, 0x16);
    Figure(10) = 1, Figure(2500) = 1, FigureKind(2500) = 1, Figure(2600) = 2, Figure(3000) = 0;
    Ring({7});
    g_counted.clear(), g_effects = 0, g_cleared = 0;
    lt::AfterRebuild();
    Check(g_cleared == 0 && g_counted.size() == 1 && g_counted[0].first == 2500 && g_effects == 1 &&
              Get(kRing + 8) == 1,
          "after a load, the game's numbers: only 2,500 (in use, past the game's walk) counted, as an effect; 10 left "
          "to the game; the ring as it was");
    SetList(kFigureList, g_figureSlots, 2000, 0, 0x16);
    Figure(10) = 1;
    g_counted.clear(), g_effects = 0;
    lt::AfterRebuild();
    Check(g_counted.empty() && g_effects == 0, "after a load, a list of the game's length: nothing more counted");
    // the check every 2,500 ticks: outside K + 1 .. K + the game's count
    lt::ForgetForTest(true);
    lt::SetShiftForTest({100, 100, 0});
    SetList(kFigureList, g_figureSlots, 8000, 0, 0x16);
    SetList(kBuildingList, g_buildingSlots, 4200, 8000, 4);
    Building(150) = 1, Building(4099) = 1, Figure(2099) = 1, Figure(101) = 1;
    const bool clean = !lt::Count().Any();
    Building(50) = 1, Figure(2100) = 1;
    const lt::Extra e = lt::Count();
    Check(clean && e.buildings == 1 && e.figures == 1 && e.routes == 0,
          "shift test, the check: K + 1 and K + 1,999 not counted; 50 and K + 2,000 counted");
    lt::SetRebuildForTest(nullptr, nullptr, nullptr);
    lt::ForgetForTest(false);
}

// ---- Saving and loading ----

struct Seen {
    DWORD self = 0;
    int length = 0;
    bool real = false;
    BYTE path1000 = 0, owner1000 = 0; // route 1,000 when the game's Serialize is called
} g_seen;

void __fastcall FakeSerialize(void *list, void *, void *)
{
    const DWORD *l = static_cast<const DWORD *>(list);
    g_seen.self = reinterpret_cast<DWORD>(list);
    g_seen.length = static_cast<int>((l[3] - l[2]) / 4);
    g_seen.real = list == cs::At<void>(kBuildingList) || list == cs::At<void>(kFigureList);
    g_seen.path1000 = cs::At<BYTE>(cs::Map(kPaths))[1000 * 500];
    g_seen.owner1000 = cs::At<BYTE>(cs::Map(kFigures))[1000 * 2];
}

void EmptyStub()
{
}

// The figure list's Serialize as the game's: on its way it passes 0x4e1f61, where the hook's naked detour runs (it
// goes on to g_emperorFiguresRead: here an empty function, which returns to this one).
void __fastcall FakeFigureSerialize(void *list, void *, void *archive)
{
    FakeSerialize(list, nullptr, archive);
    g_emperorFiguresRead = reinterpret_cast<void *>(&EmptyStub);
    reinterpret_cast<void (*)()>(&emperor_figures_read_detour)();
}

DWORD g_archive[8];

void *Archive(bool storing)
{
    g_archive[5] = storing ? 0 : 1; // +0x14 bit 0: loading
    return g_archive;
}

void *__stdcall FakeNew(unsigned size)
{
    return std::calloc(1, size);
}

void *__fastcall FakeConstruct(void *figure, void *)
{
    static_cast<BYTE *>(figure)[0x16] = 0;
    return figure;
}

void __fastcall FakePushBack(void *vector, void *, void **figure)
{
    DWORD *v = static_cast<DWORD *>(vector); // vtable, begin, end
    *reinterpret_cast<DWORD *>(v[2]) = reinterpret_cast<DWORD>(*figure);
    v[2] += 4;
}

void SavingAndLoading()
{
    lt::ForgetForTest(false);
    lt::SetSerializeForTest(&FakeSerialize, &FakeSerialize);
    SetList(kBuildingList, g_buildingSlots, 16000, 8000, 4);
    SetList(kFigureList, g_figureSlots, 8000, 0, 0x16);
    void *buildings = cs::At<void>(kBuildingList), *figures = cs::At<void>(kFigureList);
    const DWORD end = Get(kBuildingList + 0xc);
    lt::BuildingSerializeForTest(buildings, nullptr, Archive(true));
    Check(!g_seen.real && g_seen.length == 4000 && Get(kBuildingList + 0xc) == end,
          "saving: the building list written as a copy of 4,000 slots; the list itself as it was");
    lt::FigureSerializeForTest(figures, nullptr, Archive(true));
    Check(!g_seen.real && g_seen.length == 2000, "saving: the figure list written as a copy of 2,000 slots");
    Building(4000) = 1;
    lt::BuildingSerializeForTest(buildings, nullptr, Archive(true));
    Check(g_seen.real && g_seen.length == 16000 && g_notice == core::ui::notice::kCityTooLargeToSave.english,
          "saving: slot 4,000 in use: written whole (not cut), and the player told");
    Building(4000) = 0;
    Building(3999) = 1;
    lt::BuildingSerializeForTest(buildings, nullptr, Archive(true));
    Check(!g_seen.real && g_seen.length == 4000, "saving: slot 3,999 in use, 4,000 free: cut to 4,000");
    lt::SetUncut(true);
    lt::FigureSerializeForTest(figures, nullptr, Archive(true));
    Check(g_seen.real && g_seen.length == 8000, "saving, uncut: the figure list written whole");
    lt::SetUncut(false);
    SetList(kFigureList, g_figureSlots, 1500, 0, 0x16);
    lt::FigureSerializeForTest(figures, nullptr, Archive(true));
    Check(g_seen.real && g_seen.length == 1500, "saving: a list no longer than the game's: itself");

    // Loading: the routes past 1,000 cleared, what was remembered forgotten; the figure list filled to 8,000.
    BYTE *paths = cs::At<BYTE>(cs::Map(kPaths)), *owners = cs::At<BYTE>(cs::Map(kFigures));
    paths[999 * 500] = 3, paths[1000 * 500] = 3, paths[3999 * 500 + 499] = 3;
    owners[999 * 2] = 9, owners[1000 * 2] = 9, owners[3999 * 2 + 1] = 9;
    lt::NoteRoute(1200);
    Check(lt::TooLargeToSave(), "loading: before: a route past 1,000 in use and given");
    lt::BuildingSerializeForTest(buildings, nullptr, Archive(false));
    Check(g_seen.real && paths[999 * 500] == 3 && owners[999 * 2] == 9 && paths[1000 * 500] == 0 &&
              paths[3999 * 500 + 499] == 0 && owners[1000 * 2] == 0 && owners[3999 * 2 + 1] == 0,
          "loading: the routes from 1,000 cleared, the first 1,000 kept");
    Check(g_seen.path1000 == 0 && g_seen.owner1000 == 0,
          "loading: the routes were already cleared when the game's Serialize read the building list");
    Building(3999) = 0;
    Check(!lt::TooLargeToSave(), "loading: what was given before is forgotten");
    // A map's buildings read into the second list (0x52e7c0): another city as well.
    paths[1000 * 500] = 3, owners[1000 * 2] = 9;
    lt::NoteRoute(1200);
    lt::BuildingSerializeForTest(cs::At<void>(kMapBuildingList), nullptr, Archive(false));
    Check(g_seen.self == reinterpret_cast<DWORD>(cs::At<void>(kMapBuildingList)) && paths[1000 * 500] == 0 &&
              owners[1000 * 2] == 0 && g_seen.path1000 == 0 && !lt::TooLargeToSave(),
          "loading a map (the second building list): the routes from 1,000 cleared first, what was given forgotten");
    // Saving through the second list: passed on as it is (it is not the city's list).
    lt::BuildingSerializeForTest(cs::At<void>(kMapBuildingList), nullptr, Archive(true));
    Check(g_seen.self == reinterpret_cast<DWORD>(cs::At<void>(kMapBuildingList)),
          "saving a map: the second building list passed on as it is");
    lt::SetFillForTest(&FakeNew, &FakeConstruct, &FakePushBack);
    SetList(kFigureList, g_figureSlots, 2000, 0, 0x16);
    g_figureSlots.resize(8000 + 16); // the fake vector's room (the game's own grows itself)
    Put(kFigureList + 8, reinterpret_cast<DWORD>(g_figureSlots.data()));
    Put(kFigureList + 0xc, reinterpret_cast<DWORD>(g_figureSlots.data() + 2000));
    lt::FillFigureList(kFigureList);
    Check(Length(kFigureList) == 8000 && reinterpret_cast<BYTE *>(g_figureSlots[7999])[0x16] == 0 &&
              g_figureSlots[2000] != 0,
          "loading: the figure list of 2,000 filled to 8,000 empty figures");
    lt::FillFigureList(kFigureList);
    Check(Length(kFigureList) == 8000, "loading: a list of 8,000 is not filled again");
    // The whole way: the figure list's Serialize (loading) passes 0x4e1f61, the naked detour fills the list it read.
    lt::SetSerializeForTest(&FakeSerialize, &FakeFigureSerialize);
    Put(kFigureList + 0xc, reinterpret_cast<DWORD>(g_figureSlots.data() + 2000));
    lt::FigureSerializeForTest(figures, nullptr, Archive(false));
    Check(Length(kFigureList) == 8000, "loading, the whole way (Serialize, 0x4e1f61's detour): filled to 8,000");
    Put(kFigureList + 0xc, reinterpret_cast<DWORD>(g_figureSlots.data() + 2000));
    lt::FigureSerializeForTest(figures, nullptr, Archive(true));
    Check(Length(kFigureList) == 2000, "saving, the whole way: 0x4e1f61's detour fills nothing (the loading list "
                                       "forgotten after the loading)");
    lt::SetSerializeForTest(&FakeSerialize, &FakeSerialize);
    lt::SetFillForTest(nullptr, nullptr, nullptr);
}

// The cut when the feature cannot do its work: its check faults, then it is off. The file still gets the game's
// count, and the city is not saved any more.
void ListsFault()
{
    lt::ForgetForTest(false);
    lt::SetSerializeForTest(&FakeSerialize, &FakeSerialize);
    SetList(kBuildingList, g_buildingSlots, 16000, 8000, 4);
    SetList(kFigureList, g_figureSlots, 8000, 0, 0x16);
    std::memset(cs::At<BYTE>(cs::Map(kFigures)), 0, 8000);
    Check(!lt::TooLargeToSave(), "lists fault: before: the city may be saved");
    void *buildings = cs::At<void>(kBuildingList);
    const DWORD slot = g_buildingSlots[4005];
    g_buildingSlots[4005] = 0x10; // the check of the slots past 4,000 faults
    lt::BuildingSerializeForTest(buildings, nullptr, Archive(true));
    g_buildingSlots[4005] = slot;
    Check(!g_seen.real && g_seen.length == 4000, "lists fault: the cut's check faults: written cut to 4,000 anyway");
    lt::BuildingSerializeForTest(buildings, nullptr, Archive(true));
    Check(!g_seen.real && g_seen.length == 4000, "lists off: written cut to 4,000");
    Check(lt::TooLargeToSave(), "lists off: the city is not saved any more");
}

int g_saves = 0;
std::string g_savedAs;
bool g_savedUncut = false;
int __cdecl FakeSave(const char *path)
{
    ++g_saves;
    g_savedAs = path ? path : "";
    g_savedUncut = lt::UncutForTest();
    return 0;
}

void SaveCheck()
{
    lt::ForgetForTest(false);
    SetList(kBuildingList, g_buildingSlots, 16000, 8000, 4);
    SetList(kFigureList, g_figureSlots, 8000, 0, 0x16);
    std::memset(cs::At<BYTE>(cs::Map(kFigures)), 0, 8000);
    g_saves = 0;
    g_notice = nullptr;
    Check(lt::SaveGameForTest(&FakeSave, "a.sav") == 0 && g_saves == 1 && !lt::LastSaveRefused(),
          "save check: nothing past the game's counts: the game saves");
    struct Case {
        const char *what;
        void (*make)();
        void (*undo)();
    } cases[] = {
        {"save check: building slot 4,000 in use: not saved", [] { Building(4000) = 1; }, [] { Building(4000) = 0; }},
        {"save check: figure slot 2,000 in use: not saved", [] { Figure(2000) = 1; }, [] { Figure(2000) = 0; }},
        {"save check: route 1,000 has an owner: not saved", [] { cs::At<BYTE>(cs::Map(kFigures))[2000] = 1; },
         [] { cs::At<BYTE>(cs::Map(kFigures))[2000] = 0; }},
        {"save check: building number 4,000 was given: not saved", [] { lt::NoteBuilding(4000); },
         [] { lt::ForgetForTest(false); }},
        {"save check: route number 1,000 was given: not saved", [] { lt::NoteRoute(1000); },
         [] { lt::ForgetForTest(false); }},
    };
    for (const Case &c : cases) {
        c.make();
        g_saves = 0;
        g_notice = nullptr;
        const int r = lt::SaveGameForTest(&FakeSave, "a.sav");
        Check(r == 1 && g_saves == 0 && lt::LastSaveRefused() && g_notice == core::ui::notice::kCityTooLargeToSave.english,
              c.what);
        c.undo();
    }
    Check(lt::SaveGameForTest(&FakeSave, "a.sav") == 0 && !lt::LastSaveRefused(), "save check: each undone: saved");
    lt::NoteBuilding(3999);
    lt::NoteRoute(999);
    Check(!lt::TooLargeToSave(), "save check: numbers 3,999 and 999 given: still saved");
    // The shift test: its own test save (uncut) is written; any other save runs the game's save whole into the
    // scratch file of the same folder (storing changes the city too), never to its own name, without the notice.
    lt::ForgetForTest(true);
    lt::SetShiftForTest({4000, 4000, 2000});
    g_saves = 0;
    g_notice = nullptr;
    Check(lt::SaveGameForTest(&FakeSave, "save\\Player\\autosave_1.sav") == 0 && g_saves == 1 && g_notice == nullptr &&
              g_savedAs == "save\\Player\\limit_shift_scratch.sav" && g_savedUncut && !lt::UncutForTest(),
          "save check, shift test: an autosave: the game's save runs, whole, into the scratch file; no notice");
    g_saves = 0;
    Check(lt::SaveGameForTest(&FakeSave, "a.sav") == 0 && g_saves == 1 && g_savedAs == "limit_shift_scratch.sav",
          "save check, shift test: a name without a folder: the scratch file in the current folder");
    // the watch on the list getter: numbers 1..K on the building or figure list kept by place
    lt::ForgetStaleGetsForTest();
    long calls = 0;
    const void *bl = cs::At<const void>(kBuildingList + 4), *fl = cs::At<const void>(kFigureList + 4);
    const char here[2] = {};
    lt::NoteStaleGet(bl, 50, here);
    lt::NoteStaleGet(bl, 60, here);
    lt::NoteStaleGet(fl, 10, here + 1);
    lt::NoteStaleGet(bl, 4050, here);
    lt::NoteStaleGet(fl, 4000, here);
    lt::NoteStaleGet(fl, 4001, here + 1);
    lt::NoteStaleGet(bl, 0, here);
    lt::NoteStaleGet(here, 50, here);
    Check(lt::StaleGetPlacesForTest(&calls) == 3 && calls == 4,
          "shift test, the getter watch: 50, 60 (one place), figure 10 and figure 4,000 (their places) kept; 4,050, "
          "4,001, 0 and another list's 50 not");
    lt::LogStaleGets();
    lt::ForgetStaleGetsForTest();
    {
        const int k = lt::ShiftNow().figure;
        int place = 8, none = 0;
        lt::ShiftAnimalPlace(&place);
        lt::ShiftAnimalPlace(&none);
        lt::ShiftAnimalPlace(nullptr);
        Check(k > 0 && place == 8 + k && none == 0,
              "shift test, the animals' search: place 8 becomes figure K + 8, place 0 (none) stays 0");
    }
    g_saves = 0;
    const std::string longName(400, 'x');
    Check(lt::SaveGameForTest(&FakeSave, (longName + "\\a.sav").c_str()) == 1 && g_saves == 0,
          "save check, shift test: a folder too long for the scratch name: not saved");
    Building(4100) = 1;
    lt::SetUncut(true);
    Check(lt::SaveGameForTest(&FakeSave, "a.sav") == 0 && g_saves == 1 && g_notice == nullptr,
          "save check, shift test: the test save (uncut) with building K + 100 in use: written");
    lt::SetUncut(false);
    Building(4100) = 0;
    lt::ForgetForTest(false);
}

void SaveCheckFault()
{
    Put(kBuildingList + 8, 0x10); // the check faults
    Put(kBuildingList + 0xc, 0x10 + 5000 * 4);
    g_saves = 0;
    Check(lt::SaveGameForTest(&FakeSave, "a.sav") == 1 && g_saves == 0, "save check: the check faults: not saved");
    Check(lt::TooLargeToSave(), "save check: after a fault: never saved again in this run");
}

void Hooks(const char *path)
{
    if (!LoadExe(path) || !rl::Run(emperor::relocation::Plan(), rl::Mode::kEnlarged, true, true)) {
        Check(false, "hooks: the exe read and the larger tables set");
        return;
    }
    g_objects.assign(8000 + 16000 + 16, Object{});
    FreeNumbers();
    Rows();
    Shifted();
    SavingAndLoading();
    SaveCheck();
    ListsFault(); // the lists feature off from here on
    SaveCheckFault();
    bool fixed = lt::PutBufferLengths();
    for (DWORD a : {0x4bc47au, 0x4bc642u, 0x4bc67cu, 0x4bcc26u}) {
        fixed = fixed && Get(a) % 256 == 0xb8 && Get(a + 1) == 4000;
    }
    Check(fixed, "the tile buffer's four lengths: mov eax, 4000 in place of the list's length");
    Check(!lt::PutBufferLengths(), "the tile buffer's lengths: not the known call any more: refused");
    Put(0x10aeee4, 8000);
    lt::TickIndexBackForTest();
    const bool back = Get(0x10aeee4) == 2000;
    Put(0x10aeee4, 2000);
    lt::TickIndexBackForTest();
    const bool same = Get(0x10aeee4) == 2000;
    Put(0x10aeee4, 1500);
    lt::TickIndexBackForTest();
    Check(back && same && Get(0x10aeee4) == 1500,
          "figure_tick_index: 8,000 after a loop put back to 2,000 (the game's end); 2,000 and 1,500 left alone");
}

// The parts of the player's record in the order that code of the game writes or reads them: push the size, lea or push the
// address (the record in esi or ebp), call. Empty: other code than that.
std::vector<emperor::player_file::Part> PartsIn(DWORD from, DWORD to)
{
    std::vector<emperor::player_file::Part> parts;
    const BYTE *p = reinterpret_cast<const BYTE *>(from + cs::g_imageShift), *const end = p + (to - from);
    size_t size = 0, at = 0, base = 0;
    const auto dword = [](const BYTE *q) { return *reinterpret_cast<const DWORD *>(q); };
    while (p < end) {
        if (*p == 0x68) { // push the size
            size = dword(p + 1);
            p += 5;
        }
        else if (*p == 0x6a) {
            size = p[1];
            p += 2;
        }
        else if (*p >= 0x50 && *p <= 0x57) { // push a register
            p += 1;
        }
        else if (p[0] == 0x8d && p[1] == 0x4c && p[2] == 0x24) { // lea ecx, the archive
            p += 4;
        }
        else if (p[0] == 0x8d && ((p[1] & 0xc7) == 0x86 || (p[1] & 0xc7) == 0x85)) { // lea a register, [esi/ebp + disp32]
            at = dword(p + 2);
            p += 6;
        }
        else if (p[0] == 0x81 && p[1] == 0xc6) { // add esi
            base = dword(p + 2);
            at = 0;
            p += 6;
        }
        else if (p[0] == 0x8b && p[1] == 0x15) { // mov edx, the sign
            p += 6;
        }
        else if (p[0] == 0x89 && p[1] == 0x10) { // mov [eax], edx
            p += 2;
        }
        else if (*p == 0xe8) {
            parts.push_back({base + at, size});
            p += 5;
        }
        else {
            return {};
        }
    }
    return parts;
}

void SaveSvx(const char *path)
{
    if (!LoadExe(path) || !rl::Run(emperor::relocation::Plan(), rl::Mode::kEnlarged, true, true)) {
        Check(false, "svx: the exe read and the larger tables set");
        return;
    }
    // save_game_load's call that opens the file: push 0 (exception), push the mode, push the path.
    constexpr DWORD kLoad = 0x534a30, kMode = 0x534a9e;
    const BYTE *const code = reinterpret_cast<const BYTE *>(kLoad + cs::g_imageShift);
    std::vector<BYTE> want(code, code + 0x1b8);
    const bool alone = want[kMode - kLoad] == 0 && want[kMode - kLoad - 1] == 0x6a;
    want[kMode - kLoad] = 0x20; // CFile::shareDenyWrite
    Check(alone && emperor::game_load::ShareSavesForTest() && std::memcmp(code, want.data(), want.size()) == 0,
          "the game's open of a save: others may read it; nothing else of the function changed");
    Check(!emperor::game_load::ShareSavesForTest() && std::memcmp(code, want.data(), want.size()) == 0,
          "... not the known code any more: refused, nothing changed");
    // The same in the reader of the player's record.
    constexpr DWORD kReader = 0x430930, kReaderMode = 0x430a20;
    const BYTE *const reader = reinterpret_cast<const BYTE *>(kReader + cs::g_imageShift);
    std::vector<BYTE> then(reader, reader + 0x2d2);
    const bool itself = then[kReaderMode - kReader] == 0 && then[kReaderMode - kReader - 1] == 0x6a;
    then[kReaderMode - kReader] = 0x20;
    Check(itself && emperor::player_file::ShareForTest() && std::memcmp(reader, then.data(), then.size()) == 0,
          "the game's open of the player's record: others may read it; nothing else of the function changed");
    Check(!emperor::player_file::ShareForTest() && std::memcmp(reader, then.data(), then.size()) == 0,
          "... not the known code any more: refused, nothing changed");
    const auto same = [](const std::vector<emperor::player_file::Part> &parts) {
        return std::equal(parts.begin(), parts.end(), std::begin(emperor::player_file::kParts), std::end(emperor::player_file::kParts),
                          [](const auto &a, const auto &b) { return a.at == b.at && a.size == b.size; });
    };
    Check(same(PartsIn(0x430ccd, 0x430d59)), "the player's record: its parts in the order of the game's writer");
    Check(same(PartsIn(0x430a9a, 0x430b1e)), "... and of its reader");
    SaveSvxTests(&Check);
}

// The saves named in a file (UTF-8, one path a line) through the check that decides whether the game is given one.
int Saves(const char *list)
{
    std::FILE *f = std::fopen(list, "rb");
    if (!f) {
        return 1;
    }
    char line[2048];
    int whole = 0, bad = 0;
    double most = 0;
    while (std::fgets(line, sizeof line, f)) {
        line[std::strcspn(line, "\r\n")] = 0;
        wchar_t wide[1024];
        MultiByteToWideChar(CP_UTF8, 0, line, -1, wide, 1024);
        std::vector<unsigned char> d;
        const HANDLE h = CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        DWORD got = 0;
        if (h != INVALID_HANDLE_VALUE) {
            d.resize(GetFileSize(h, nullptr));
            ReadFile(h, d.data(), static_cast<DWORD>(d.size()), &got, nullptr);
            CloseHandle(h);
        }
        LARGE_INTEGER from, to, per;
        QueryPerformanceFrequency(&per);
        QueryPerformanceCounter(&from);
        std::string why = "cannot be read";
        const bool ok = !d.empty() && got == d.size() && emperor::save_svx::GameSaveUnpacks(d, &why);
        QueryPerformanceCounter(&to);
        const double ms = static_cast<double>(to.QuadPart - from.QuadPart) * 1000 / static_cast<double>(per.QuadPart);
        most = ms > most ? ms : most;
        ++(ok ? whole : bad);
        if (!ok) {
            std::printf("NOT WHOLE: %s: %s\n", line, why.c_str());
        }
    }
    std::fclose(f);
    std::printf("%d whole, %d not; at most %.1f ms\n", whole, bad, most);
    return bad ? 1 : 0;
}

} // namespace

int main(int argc, char **argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc == 3 && std::strcmp(argv[1], "--saves") == 0) {
        return Saves(argv[2]);
    }
    core_log_open(GetModuleHandleW(nullptr), "test_relocation.log");
    core::diag::InstallExceptionLog(); // Guarded's handler (the save check's fault)
    Switch();
    test_places::Limits(&Check);
    PlayerFileTests(&Check);
    if (argc == 3 && std::strcmp(argv[1], "--exe") == 0) {
        TooNear(argv[2]);
        Places(argv[2]);
        rl::SetReserveForTest(&ReserveFar);
        RealExe(argv[2], rl::Mode::kEnlargedLayout);
        RealExe(argv[2], rl::Mode::kEnlarged);
        RealExe(argv[2], rl::Mode::kEnlargedGuarded);
        SaveSvx(argv[2]);
        Hooks(argv[2]);
    }
    else {
        std::printf("the list and the hooks on Emperor.exe: SKIPPED (no --exe)\n");
    }
    std::printf("RESULT: %s\n", g_fails ? "FAIL" : "PASS");
    return g_fails ? 1 : 0;
}
