// Yongle with larger tables (larger_tables.h).
//
// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...3c0e):
// - The two lists: the object holds its vector at +4 (vtable, begin, end, capacity end: begin at +8, end at +0xc of
//   the list); 0x554c00 is the length ((end - begin) / 4), 0x4f8210 begin, 0x4f8200 end, all __thiscall on the vector.
// - Their Serialize (building 0x42d790, figure 0x4e1e40; __thiscall(archive), ret 4) ask the archive whether it
//   stores (0x40cf90: [archive + 0x14] bit 0 clear); storing writes the length (0x42dbf0) and every slot from begin to
//   end, reading the list object only through its vector (0x42d7e0..0x42d825, 0x4e1e72..0x4e1eb5). Loading
//   (version 1 only) clears the list and reads that many objects; the building list then fills up to 4,000 slots
//   (0x42d91f..0x42d96c), the figure list does not; 0x4e1f61 is the instruction after the figure loop (also where an
//   older version jumps to), before calls that may walk the figures.
// - An empty figure as the list's reset makes them (0x4e12c0): 0x19c bytes from 0x40ae80 (ret 4), the constructor
//   0x4c71d0 (__thiscall, returns this), then push_back 0x4e2430 (__thiscall on the vector, the figure's address, ret 4).
//   A figure is in use when its byte +0x16 is not 0 (figure_create 0x4e1464); a building when its byte +4 is not 0
//   (building_create 0x42d608).
// - figure_free_pop 0x4e23a0 (__thiscall on the ring 0x1032678, ret): -1 when the ring is empty (0x4e23c5);
//   figure_free_push 0x4e23d0 (__thiscall(number), ret 4).
// - route_find_free 0x4e25a0 (__cdecl(figure, int *out)): the result in AL, *out the route (0 when none).
// - building_create 0x42d540 (__thiscall(kind, x, y, how many in a row, a number or 0), ret 0x14): the number, or 0
//   after the city warning 6 (0x42d768); with a number asked for, the same exit when that slot is taken (0x42d59e,
//   0x42d5b3): that is not "full".
// - save_game_save 0x534880 (__cdecl(path), ret): 0 when written; 1 when the file cannot be opened, after the game's
//   own message (0x53497d).
#include "games/emperor/larger_tables.h"

#include "core/diag/guard.h"
#include "core/hook/hook.h"
#include "core/hook/limit_table.h"
#include "core/log.h"
#include "core/ui/notice.h"
#include "games/emperor/site.h"

#include <cstdio>
#include <cstring>
#include <cwchar>
#include <initializer_list>

namespace emperor::larger_tables {
namespace {

using core::site::At;
using core::site::LimitTable;

constexpr DWORD kBuildingList = 0x8c7630, kFigureList = 0x10315d8;
// The second building list of the same class (constructor 0x42d140) that 0x52e7c0 reads a map's buildings into after
// emptying 0x8c7630 (0x52eb04, 0x52eb12); 0x52f030 then makes each of them in 0x8c7630 with building_create.
constexpr DWORD kMapBuildingList = 0x115d4f0;
constexpr DWORD kBegin = 8, kEnd = 0xc, kListBytes = 0x14; // in the list object
constexpr DWORD kBuildingInUse = 4, kFigureInUse = 0x16;   // a byte of the object
constexpr int kBuildings = 4000, kFigures = 2000, kRoutes = 1000;
constexpr int kMoreFigures = 8000;
constexpr DWORD kFigureBytes = 0x19c;
constexpr DWORD kFreeRing = 0x1032678;
constexpr int kMoreBuildings = 16000;
// The vtables of the plain classes an empty slot holds: Building and Figure (0x4c71fa, the figure's constructor).
constexpr DWORD kPlainBuilding = 0x7ab59c, kPlainFigure = 0x7afe60;
const Var<int> kDaysTotal{0xc82ef4};

const Site kBuildingCreate{"building_create", 0x42d540, {0x83, 0xec, 0x14, 0x53, 0x55, 0x56, 0x8b, 0x74}};
const Site kBuildingSerialize{"building_list_serialize", 0x42d790, {0x6a, 0xff, 0x68, 0xfa, 0x30, 0x78, 0x00, 0x64}};
const Site kFigureSerialize{"figure_list_serialize", 0x4e1e40, {0x51, 0x53, 0x56, 0x57, 0x8b, 0x7c, 0x24, 0x14}};
const Site kFiguresRead{"figure_list_serialize after its figures", 0x4e1f61,
                        {0xe8, 0x9a, 0x83, 0x0b, 0x00, 0x8b, 0xc8, 0xe8}};
const Site kFreePop{"figure_free_pop", 0x4e23a0, {0x56, 0x8b, 0x71, 0x08, 0x85, 0xf6, 0x74, 0x1d}};
const Site kFreePush{"figure_free_push", 0x4e23d0, {0x8b, 0x41, 0x04, 0x8b, 0x54, 0x24, 0x04, 0x89}};
const Site kRouteFindFree{"route_find_free", 0x4e25a0, {0x55, 0x56, 0x8b, 0x74, 0x24, 0x0c, 0x57, 0x56}};
const Site kSaveGame{"save_game_save", 0x534880, {0x64, 0xa1, 0x00, 0x00, 0x00, 0x00, 0x6a, 0xff}};
// The two loops over every figure on figure_tick_index (0x10aeee4); each returns right after its loop, where the index
// is the list's length (figure_tick_all, 0x4e2941..0x4e295c) or the loop's bound (0x4d6cdd..0x4d6cee): 2,000 in the
// game. Many places read the index outside the loops (0x4175b2, 0x4cba72, ...), so it is put back to 2,000 when the
// function returns. figure_tick_all: __cdecl, no arguments, ret; 0x4d6c40: __cdecl(a byte), ret.
const Site kFigureTickAll{"figure_tick_all", 0x4e27e0, {0x53, 0x33, 0xdb, 0x89, 0x1d, 0xe0, 0xee, 0x0a}};
const Site kFigureStates{"figure_state_handlers_run", 0x4d6c40, {0xb8, 0x01, 0x00, 0x00, 0x00, 0x53, 0x8a, 0x5c}};
const Var<int> kTickIndex{0x10aeee4};
// The building list's length as the size of a buffer of 4,000 map tiles (0xd5a6fc, 4,000 dwords; another array of
// 4,000 follows at 0xd5e57c): `mov ecx, 0x8c7634; call 0x554c00; dec eax` as the buffer's last index in 0x4bc440
// (0x4bc47a, 0x4bc642, 0x4bc67c) and as "full" in 0x4bc9b0 (0x4bcc26). The list is always 4,000 long in the game, so
// each call becomes mov eax, 4000: the same number, whatever the list's length.
constexpr DWORD kBufferLengthCalls[] = {0x4bc47a, 0x4bc642, 0x4bc67c, 0x4bcc26};
constexpr DWORD kListLength = 0x554c00;

// The number the capped variant puts back (relocation_list.inc rewrites it with the larger counts): the route search's
// bound (cmp eax, 1000).
constexpr DWORD kRouteBound = 0x4e267d;
constexpr DWORD kRouteBoundGame = 1000;
// building_create's search for several numbers in a row, at a free first one: cmp dword ptr [esp + 0x34], 1 (5 bytes,
// how many; no jump goes into it), jle to the single one. The game then walks the others up to the list's end, and when
// the end comes first it takes the start anyway (0x42d672: jl 0x42d6ce): the parts past the end are made through
// vector::at (0x413b40), which throws. Here a start whose row does not fit in the list ([esp + 0x38] + how many > the
// list's length; the list is [esp + 0x10]) goes to the game's "full" (0x42d768: warning 6, 0): no later start fits
// either. A row that fits is the game's search.
const Site kRowOfNumbers{"building_create: several in a row", 0x42d628, {0x83, 0x7c, 0x24, 0x34, 0x01, 0x0f, 0x8e, 0x91}};
constexpr DWORD kCreateFull = 0x42d768;

// After a load (save_load_rebuild 0x534bf0 calls it at 0x534d08; no pointer to it in .data or .rdata), the game
// empties the ring of free figure numbers (0x4ebbf0, __thiscall on the ring), resets two counts by figure kind
// (0x4ebbd0) and the count of effects (0x417340), then walks the figures from 1,999 down to 1 (0x4e9ff5 mov esi, 0x7cf;
// 0x4ea049 test esi, esi; jg): state +0x16 0 goes back into the ring (figure_free_push), state 2 is left as it is,
// any other is counted (0x4ebb40, __cdecl(number, 1), the caller pops 8: 0x4ea020) and, when its kind +0x12 is 1 (an
// effect), 0x417350 (no arguments) adds one to the effects. __cdecl, no arguments, ret. The hook on it belongs to
// games/emperor/people_room (a site can be hooked once; the held figures are freed there in every game), which calls
// AfterRebuild after the game's function; the site is checked here with the others the larger tables need.
const Site kRebuild{"figure_free_queue_rebuild", 0x4e9fe0, {0x56, 0xb9, 0x78, 0x26, 0x03, 0x01, 0xe8, 0x05}};
constexpr DWORD kCountKind = 0x4ebb40, kEffectAdd = 0x417350, kRingClear = 0x4ebbf0;
constexpr DWORD kFigureKind = 0x12;

// The shift test's places, each checked before any is written (the instruction's bytes up to its 32-bit value, then
// the value the code has now):
// - building_create's search starts at 1 (0x42d5d2 mov ebx, 1);
// - route_find_free's search starts at 1 (0x4e262f mov dword ptr [edi], 1) and ends at the bound kRouteBound;
// - the route save items: the bytes CArchive::Write (store, 0x52ffd0 / 0x52ffe1) and CArchive::Read (0x5307d0 /
//   0x5307e1: the read branch of the save version 0x13, the one game_serialize 0x52fda0 takes through its table at
//   0x533eb0 for the saves of this game) are given for route_figures (2,000) and route_paths (500,000).
struct Immediate {
    const char *name;
    DWORD address;
    BYTE code[2];
    int codeBytes;
    DWORD game;
};
const Immediate kBuildingStart{"building_create: first number", 0x42d5d2, {0xbb}, 1, 1};
const Immediate kRouteStart{"route_find_free: first number", 0x4e262f, {0xc7, 0x07}, 2, 1};
const Immediate kRouteFiguresStored{"game_serialize: route_figures stored", 0x52ffd0, {0x68}, 1, 2000};
const Immediate kRoutePathsStored{"game_serialize: route_paths stored", 0x52ffe1, {0x68}, 1, 500000};
const Immediate kRouteFiguresRead{"game_serialize: route_figures read", 0x5307d0, {0x68}, 1, 2000};
const Immediate kRoutePathsRead{"game_serialize: route_paths read", 0x5307e1, {0x68}, 1, 500000};
constexpr int kLargerRoutes = 4000;
// The test that a walk over every figure left at the game's end is seen: 0x54cc60 recounts the soldiers of each
// formation (it clears the formations' counts at 0x11a2b08, then walks figures 1 .. the end and adds each soldier to
// the formation at its +0x6a, writing the soldier's place at +0x6c) and runs twice in the game's 51-step cycle
// (0x4f1583, 0x54c6fe), so with the figures moved up its end at 2,000 leaves every soldier out. A city with soldiers.
const Immediate kSoldierWalkEnd{"0x54cc60: the figure walk's end", 0x54ce9f, {0x81, 0xfd}, 2, 8000};

// The getter of a list's slot (__thiscall: this the vector, the number on the stack, ret 4; the building list's
// vector at 0x8c7634, the figure list's at 0x10315dc): in the shift test, a number 1..K given to it is one the save
// tool did not move (no slot of the city is below K + 1), so where it was called from is logged.
const Site kListGet{"building_get", 0x47f1b0, {0xe8, 0x5b, 0x90, 0x07, 0x00, 0x8b, 0x4c, 0x24}};

// The animals' search for a figure near them (vtable +0x168 of the nine animal classes; __thiscall, five arguments,
// ret 0x14, the last one where the result goes): it walks the game's list of animals (0x13129a0, the animal figures
// in number order) and writes the place in that list, from 0, where the figure number belongs; its two callers
// (0x59e75d, 0x59e896) keep that place at the animal's +0xbc and give it to the figure getter as a figure number. A
// city whose numbers are not moved reads the same figures the game reads; in the shift test figures 1..K are empty,
// so there the place is moved up by K like every other figure number, and the animal reads what the game reads.
const Site kAnimalNear{"animal_figure_near", 0x59dbd0, {0x83, 0xec, 0x08, 0x8b, 0x44, 0x24, 0x1c, 0x53}};

using Create_fn = int(__fastcall *)(void *, void *, int, int, int, int, int);
using Serialize_fn2 = void(__fastcall *)(void *, void *, void *);
using Pop_fn = int(__fastcall *)(void *, void *);
using Push_fn = void(__fastcall *)(void *, void *, int);
using RouteFind_fn = int(__cdecl *)(int, int *);
using SaveGame_fn2 = int(__cdecl *)(const char *);
using ListGet_fn = void *(__fastcall *)(void *, void *, int);
ListGet_fn o_ListGet;
using AnimalNear_fn = char(__fastcall *)(void *, void *, int, int, int, int, int *);
AnimalNear_fn o_AnimalNear;
using TickAll_fn = void(__cdecl *)();
using States_fn = void(__cdecl *)(int);
TickAll_fn o_TickAll;
States_fn o_States;
Create_fn o_Create;
Serialize_fn2 o_BuildingSerialize, o_FigureSerialize;
Pop_fn o_Pop;
Push_fn o_Push;
RouteFind_fn o_RouteFind;
SaveGame_fn2 o_SaveGame;

constexpr DWORD kNew = 0x40ae80, kFigureMake = 0x4c71d0, kPushBack = 0x4e2430;
New_fn g_new = nullptr;
FigureMake_fn g_construct = nullptr;
PushBack_fn g_pushBack = nullptr;

core::diag::Feature g_listsFeature{"larger tables: the lists cut back on saving, filled up on loading "
                                   "(games/emperor/larger_tables)"};
core::diag::Feature g_saveFeature{"larger tables: no save of a larger city (games/emperor/larger_tables)"};
core::diag::Feature g_checkFeature{"larger tables: the check every 2,500 ticks (games/emperor/larger_tables)"};

bool g_attached = false;  // the larger counts (Attach)
bool g_capped = false;
bool g_recording = false; // the hooks are in, for the larger counts or only for the "full" record
bool g_uncut = false, g_refused = false;
bool g_everBuilding = false, g_everFigure = false, g_everRoute = false; // since the city was loaded
DWORD g_loadingFigures = 0; // the figure list being read (its Serialize's this)
long g_ticks = 0;
bool g_inUseLogged = false;
int g_fullLines[3] = {};
bool g_cutLogged = false;
bool g_fillShort = false; // a figure list could not be filled to the larger count
Shift g_shift;            // the shift test (ShiftNow)
bool g_marked = false;    // MarkPastTheGame
bool g_ownSave = true;    // Attach's
bool g_noSave = false;    // this run must not save (Attach's result, when the save hook is not ours)
bool g_ours = false;      // the game writes a file for games/emperor/save_svx: the lists end as asked
Lengths g_oursLists;
bool g_shiftSaveLogged = false;
bool g_breakCounts = false; // a test that the comparison sees the figures past 2,000 left uncounted after a load

Count_fn g_count = nullptr;
EffectAdd_fn g_effectAdd = nullptr;
RingClear_fn g_ringClear = nullptr;
core::diag::Feature g_rebuildFeature{"larger tables: the figures past the game's count counted after a load "
                                     "(games/emperor/larger_tables)"};

DWORD Read(DWORD gameAddress)
{
    return *At<volatile DWORD>(gameAddress);
}

// The list object's slots (the game's addresses of its objects), begin and end.
struct Slots {
    DWORD *begin, *end;
    int Length() const
    {
        return begin ? static_cast<int>(end - begin) : 0;
    }
};
Slots SlotsOf(DWORD list)
{
    return {reinterpret_cast<DWORD *>(Read(list + kBegin)), reinterpret_cast<DWORD *>(Read(list + kEnd))};
}

int InUseFrom(DWORD list, int first, DWORD inUse)
{
    const Slots s = SlotsOf(list);
    int n = 0;
    for (int i = first; i < s.Length(); ++i) {
        const BYTE *object = reinterpret_cast<const BYTE *>(s.begin[i]);
        n += object && object[inUse] != 0;
    }
    return n;
}

int RoutesInUseFrom(int first)
{
    int n = 0;
    const DWORD count = kRouteFigures.Count();
    for (DWORD i = static_cast<DWORD>(first); i < count; ++i) {
        n += *At<volatile short>(kRouteFigures + i * 2) != 0;
    }
    return n;
}

// In use outside the game's numbers: with the shift test, below K + 1 as well as from K + the game's count on.
int InUseOutside(DWORD list, int k, int count, DWORD inUse)
{
    const int below = InUseFrom(list, 1, inUse) - InUseFrom(list, k + 1, inUse);
    return below + InUseFrom(list, k + count, inUse);
}

int RoutesInUseOutside(int k)
{
    return RoutesInUseFrom(1) - RoutesInUseFrom(k + 1) + RoutesInUseFrom(k + kRoutes);
}

const char *const kKinds[3] = {"buildings", "figures", "routes"};

// The "full" record: the game's own search found no free number.
void Full(int kind)
{
    if (++g_fullLines[kind] <= 20) {
        core_log("larger tables: full: no free number for %s (day %d)%s", kKinds[kind], *kDaysTotal,
                 g_fullLines[kind] == 20 ? "; the next ones are only counted" : "");
    }
}

void TooLargeBody(void *p)
{
    *static_cast<bool *>(p) = g_marked || g_everBuilding || g_everFigure || g_everRoute || Count().Any();
}

void CheckBody(void *why)
{
    const Extra e = Count();
    const char *shifted = g_shift.Any() ? " (shift test: outside K + 1 .. K + the game's count)" : "";
    if (e.Any() && !g_inUseLogged) {
        g_inUseLogged = true;
        core_log("larger tables: extra records in use %s: buildings %d, figures %d, routes %d%s",
                 static_cast<const char *>(why), e.buildings, e.figures, e.routes, shifted);
    }
    else if (!e.Any()) {
        core_log("larger tables: checked %s: no slot past the game's counts in use%s", static_cast<const char *>(why),
                 shifted);
    }
}

// The list as Serialize gets it: the real one when loading or when it must not be cut, else a copy ending at count.
void *ForSaving(DWORD list, int count, DWORD inUse, DWORD *copy)
{
    const Slots s = SlotsOf(list);
    if (g_uncut || s.Length() <= count) {
        return At<void>(list);
    }
    if (InUseFrom(list, count, inUse) != 0) {
        if (!g_cutLogged) {
            g_cutLogged = true;
            core_log("larger tables: the list at 0x%lx is written whole (%d slots): slots past %d are in use",
                     static_cast<unsigned long>(list), s.Length(), count);
            core::ui::notice::Post(core::ui::notice::kCityTooLargeToSave, true);
        }
        return At<void>(list);
    }
    return copy; // made and cut by Serialize
}

bool Storing(const void *archive)
{
    return (static_cast<const DWORD *>(archive)[0x14 / 4] & 1) == 0; // 0x40cf90
}

void Serialize(Serialize_fn2 game, DWORD list, int count, DWORD inUse, void *self, void *archive)
{
    void *as = self;
    DWORD copy[kListBytes / 4];
    if (g_ours && self == At<void>(list) && Storing(archive)) {
        const Slots s = SlotsOf(list);
        const int n = list == kBuildingList ? g_oursLists.buildings : g_oursLists.figures;
        if (s.Length() > n) {
            std::memcpy(copy, At<const void>(list), kListBytes);
            copy[kEnd / 4] = reinterpret_cast<DWORD>(s.begin + n);
            as = copy;
        }
    }
    else if (g_attached && self == At<void>(list) && Storing(archive)) {
        // The copy cut to the game's count first, outside the guarded part: when the feature is off or its check
        // faults, the file still has the game's count, never the whole larger list.
        const Slots s = SlotsOf(list);
        if (s.Length() > count) {
            std::memcpy(copy, At<const void>(list), kListBytes);
            copy[kEnd / 4] = reinterpret_cast<DWORD>(s.begin + count);
            as = copy;
        }
        if (core::diag::Enabled(g_listsFeature)) {
            struct Ctx {
                DWORD list;
                int count;
                DWORD inUse;
                DWORD *copy;
                void *as;
            } ctx{list, count, inUse, copy, as};
            core::diag::Guarded(
                g_listsFeature,
                [](void *p) {
                    Ctx &c = *static_cast<Ctx *>(p);
                    c.as = ForSaving(c.list, c.count, c.inUse, c.copy);
                },
                &ctx);
            as = ctx.as;
        }
    }
    game(as, nullptr, archive);
}

void ClearBody(void *)
{
    std::memset(At<BYTE>(kRoutePaths) + kRoutes * kRoutePaths.size, 0, (kRoutePaths.Count() - kRoutes) * kRoutePaths.size);
    std::memset(At<BYTE>(kRouteFigures) + kRoutes * kRouteFigures.size, 0,
                (kRouteFigures.Count() - kRoutes) * kRouteFigures.size);
    g_everBuilding = g_everFigure = g_everRoute = g_marked = false;
}

// The length of a list up to its last slot that is in use or holds an object of a class of its own; at least count.
int KeptLength(DWORD list, int count, DWORD inUse, DWORD plain)
{
    const Slots s = SlotsOf(list);
    int n = s.Length();
    for (; n > count; --n) {
        const BYTE *object = reinterpret_cast<const BYTE *>(s.begin[n - 1]);
        if (object && (object[inUse] != 0 || *reinterpret_cast<const DWORD *>(object) != plain + g_imageShift)) {
            break;
        }
    }
    return n;
}

void FillBody(void *p)
{
    const DWORD list = *static_cast<DWORD *>(p);
    const auto make = g_new ? g_new : reinterpret_cast<New_fn>(kNew + g_imageShift);
    const auto construct = g_construct ? g_construct : reinterpret_cast<FigureMake_fn>(kFigureMake + g_imageShift);
    const auto pushBack = g_pushBack ? g_pushBack : reinterpret_cast<PushBack_fn>(kPushBack + g_imageShift);
    for (int n = SlotsOf(list).Length(); n < kMoreFigures; ++n) {
        void *figure = make(kFigureBytes);
        if (!figure) {
            g_fillShort = true;
            core_log("larger tables: no memory for an empty figure: the figure list has %d slots; the city is not "
                     "saved from now on",
                     n);
            return;
        }
        figure = construct(figure, nullptr);
        pushBack(At<void>(list + 4), nullptr, &figure);
    }
}

// ---- The detours ----

int __fastcall Create_detour(void *self, void *, int kind, int x, int y, int inARow, int number)
{
    const bool capped = g_capped && self == At<void>(kBuildingList);
    DWORD end = 0;
    if (capped) { // the list's end at the game's last slot (shifted: K + 4,000) while the game searches
        const Slots s = SlotsOf(kBuildingList);
        const int last = kBuildings + g_shift.building;
        end = Read(kBuildingList + kEnd);
        if (s.Length() > last) {
            *At<volatile DWORD>(kBuildingList + kEnd) = reinterpret_cast<DWORD>(s.begin + last);
        }
    }
    const int made = Original(o_Create, kBuildingCreate)(self, nullptr, kind, x, y, inARow, number);
    if (capped) {
        *At<volatile DWORD>(kBuildingList + kEnd) = end;
    }
    if (self == At<void>(kBuildingList)) {
        NoteBuilding(made);
        if (made == 0 && number == 0) {
            Full(0);
        }
    }
    return made;
}

void __fastcall BuildingSerialize_detour(void *self, void *, void *archive)
{
    // A city's buildings read (game_serialize) or a map's (0x52e7c0, which emptied the city's list first): another
    // city from here on.
    if (g_attached && (self == At<void>(kBuildingList) || self == At<void>(kMapBuildingList)) && !Storing(archive)) {
        ClearOnLoading();
    }
    Serialize(Original(o_BuildingSerialize, kBuildingSerialize), kBuildingList, kBuildings, kBuildingInUse, self,
              archive);
}

void __fastcall FigureSerialize_detour(void *self, void *, void *archive)
{
    const DWORD before = g_loadingFigures;
    if (g_attached && !Storing(archive)) {
        g_loadingFigures = GameAddress(self);
    }
    Serialize(Original(o_FigureSerialize, kFigureSerialize), kFigureList, kFigures, kFigureInUse, self, archive);
    g_loadingFigures = before;
}

int __fastcall Pop_detour(void *self, void *)
{
    const int n = Original(o_Pop, kFreePop)(self, nullptr);
    if (n != -1 || self != At<void>(kFreeRing)) {
        return n;
    }
    const int got = g_attached && !g_capped ? FreeFigureNumber(n) : n;
    if (got == -1) { // the game's ring empty and, with the larger counts, no free figure past it either
        Full(1);
    }
    return got;
}

void __fastcall Push_detour(void *self, void *, int number)
{
    if (self != At<void>(kFreeRing) || !g_attached || KeepsFigureNumber(number)) {
        Original(o_Push, kFreePush)(self, nullptr, number);
    }
}

int __cdecl RouteFind_detour(int figure, int *out)
{
    const int r = Original(o_RouteFind, kRouteFindFree)(figure, out);
    if ((r & 0xff) == 0) {
        Full(2);
    }
    else if (out) {
        NoteRoute(*out);
    }
    return r;
}

int __cdecl SaveGame_detour(const char *path)
{
    return SaveGameForTest(Original(o_SaveGame, kSaveGame), path);
}

char __fastcall AnimalNear_detour(void *self, void *, int a, int b, int c, int d, int *out)
{
    const char r = Original(o_AnimalNear, kAnimalNear)(self, nullptr, a, b, c, d, out);
    ShiftAnimalPlace(out);
    return r;
}

void *__fastcall ListGet_detour(void *self, void *, int number)
{
    void *const r = Original(o_ListGet, kListGet)(self, nullptr, number);
    NoteStaleGet(self, number, __builtin_return_address(0));
    return r;
}

// After the game's figure_free_queue_rebuild: what it does for 1..1,999, for the figures it does not walk.
void CountFigure(int number, const BYTE *figure, Count_fn count, EffectAdd_fn effectAdd)
{
    count(number, 1);
    if (figure[kFigureKind] == 1) {
        effectAdd();
    }
}

void RebuildBody(void *)
{
    const auto count = g_count ? g_count : reinterpret_cast<Count_fn>(kCountKind + g_imageShift);
    const auto effectAdd = g_effectAdd ? g_effectAdd : reinterpret_cast<EffectAdd_fn>(kEffectAdd + g_imageShift);
    const auto clear = g_ringClear ? g_ringClear : reinterpret_cast<RingClear_fn>(kRingClear + g_imageShift);
    const Slots s = SlotsOf(kFigureList);
    const int k = g_shift.figure;
    const int first = k + 1, last = k + kFigures - 1; // the game's walk, shifted
    if (k && s.Length() > last) {
        // The game walked 1,999..1: all empty here, so its ring holds those numbers and nothing was counted. The same
        // walk again on K + 1,999 .. K + 1, in the same order, after emptying the ring.
        clear(At<void>(kFreeRing), nullptr);
        for (int n = last; n >= first; --n) {
            const BYTE *figure = reinterpret_cast<const BYTE *>(s.begin[n]);
            if (!figure) {
                continue;
            }
            if (figure[kFigureInUse] == 0) {
                Original(o_Push, kFreePush)(At<void>(kFreeRing), nullptr, n);
            }
            else if (figure[kFigureInUse] != 2 && !g_breakCounts) {
                CountFigure(n, figure, count, effectAdd);
            }
        }
    }
    else if (k) { // the list not filled past K + 1,999: the ring keeps the game's 1 .. 1,999, the run will differ
        core_log("limit shift: after a load the figure list has %d slots, not past %d: the ring not rebuilt",
                 s.Length(), last);
    }
    if (g_breakCounts) { // the test that the comparison sees uncounted figures: only the game's own walk counts
        return;
    }
    // The figures the game's walk never reaches (from 2,000 on; shifted: below K + 1 and from K + 2,000 on): in use
    // ones counted as the game counts its own. None in a city within the game's counts.
    for (int n = s.Length() - 1; n >= 1; --n) {
        if (k ? n >= first && n <= last : n < kFigures) {
            continue;
        }
        const BYTE *figure = reinterpret_cast<const BYTE *>(s.begin[n]);
        if (figure && figure[kFigureInUse] != 0 && figure[kFigureInUse] != 2) {
            CountFigure(n, figure, count, effectAdd);
        }
    }
}

bool ImmediateMatches(const Immediate &i, DWORD now)
{
    const BYTE *p = At<const BYTE>(i.address);
    DWORD value;
    std::memcpy(&value, p + i.codeBytes, 4);
    return std::memcmp(p, i.code, i.codeBytes) == 0 && value == now;
}

bool SetImmediate(const Immediate &i, DWORD value)
{
    return PatchCode(i.address + i.codeBytes + g_imageShift, reinterpret_cast<const BYTE *>(&value), 4);
}

// A test variable's value without the trailing spaces the test runner pads it with (every run gets the same
// environment, set or not, so that the game's memory is laid out alike); 0 when missing, -1 when too long.
constexpr DWORD kShiftVarChars = 1024;
int ShiftVar(const wchar_t *name, wchar_t (&v)[kShiftVarChars])
{
    DWORD n = GetEnvironmentVariableW(name, v, kShiftVarChars);
    if (n >= kShiftVarChars) {
        return -1;
    }
    while (n > 0 && v[n - 1] == L' ') {
        --n;
    }
    v[n] = 0;
    return static_cast<int>(n);
}

// The environment's "<buildings K>,<figures K>,<routes K>"; false when not asked for (missing or only spaces).
bool ShiftAsked(Shift *k, bool *valid)
{
    *valid = false;
    static wchar_t v[kShiftVarChars];
    const int n = ShiftVar(L"IMPRESSIONS_LIMIT_SHIFT", v);
    if (n <= 0) {
        return n != 0;
    }
    int b = 0, f = 0, r = 0;
    wchar_t tail[2];
    if (std::swscanf(v, L"%d,%d,%d%1ls", &b, &f, &r, tail) != 3) {
        return true;
    }
    k->building = b, k->figure = f, k->route = r;
    // Each K 0 (that kind not moved) or at least the game's count, so that the moved numbers never meet the game's own
    // (the walk after a load counts 1 .. 1,999 itself); K + the game's count - 1 within the larger counts (16,000,
    // 8,000, 4,000).
    const auto apart = [](int kk, int count) { return kk == 0 || kk >= count; };
    *valid = apart(b, kBuildings) && apart(f, kFigures) && apart(r, kRoutes) && b + kBuildings <= 16000 &&
             f + kFigures <= kMoreFigures && r + kRoutes <= kLargerRoutes && k->Any();
    return true;
}

bool BreakAsked(const wchar_t *what)
{
    static wchar_t v[kShiftVarChars];
    return ShiftVar(L"IMPRESSIONS_LIMIT_SHIFT_BREAK", v) > 0 && std::wcscmp(v, what) == 0;
}

// This run never saves: here, or by the save hook of games/emperor/save_svx.
void NoSave(const char *why)
{
    g_noSave = true;
    if (g_ownSave) {
        NeverSave(why);
    }
    else {
        core_log("larger tables: %s: this run never saves a game", why);
    }
}

// The shift test on, after the hooks (capped only). Every place checked first; nothing written when one differs.
void StartShift()
{
    Shift k;
    bool valid = false;
    if (!ShiftAsked(&k, &valid)) {
        return;
    }
    if (!g_capped || !valid) {
        core_log("limit shift: off: IMPRESSIONS_LIMIT_SHIFT needs IMPRESSIONS_LIMIT_TABLES=enlarged_capped and "
                 "\"<buildings K>,<figures K>,<routes K>\" within the larger counts");
        return;
    }
    const DWORD routeBoundNow = kRouteBoundGame; // the capped variant put it back
    const Immediate *places[] = {&kBuildingStart,      &kRouteStart,        &kRouteFiguresStored,
                                 &kRoutePathsStored,    &kRouteFiguresRead,  &kRoutePathsRead};
    for (const Immediate *i : places) {
        if (!ImmediateMatches(*i, i->game)) {
            core_log("limit shift: off: %s at 0x%lx is not the known code", i->name,
                     static_cast<unsigned long>(i->address));
            return;
        }
    }
    DWORD bound;
    std::memcpy(&bound, At<const BYTE>(kRouteBound), 4);
    if (bound != routeBoundNow) {
        core_log("limit shift: off: the route search's bound is not the game's");
        return;
    }
    const bool breakWalk = BreakAsked(L"walk");
    if (breakWalk && !ImmediateMatches(kSoldierWalkEnd, kSoldierWalkEnd.game)) {
        core_log("limit shift: off: %s at 0x%lx is not the known code", kSoldierWalkEnd.name,
                 static_cast<unsigned long>(kSoldierWalkEnd.address));
        return;
    }
    bool ok = SetImmediate(kBuildingStart, k.building + 1);
    ok = SetImmediate(kRouteStart, k.route + 1) && ok;
    const DWORD shiftedBound = k.route + kRouteBoundGame;
    ok = PatchCode(kRouteBound + g_imageShift, reinterpret_cast<const BYTE *>(&shiftedBound), 4) && ok;
    ok = SetImmediate(kRouteFiguresStored, kLargerRoutes * 2) && ok;
    ok = SetImmediate(kRoutePathsStored, kLargerRoutes * 500) && ok;
    ok = SetImmediate(kRouteFiguresRead, kLargerRoutes * 2) && ok;
    ok = SetImmediate(kRoutePathsRead, kLargerRoutes * 500) && ok;
    if (breakWalk) {
        ok = SetImmediate(kSoldierWalkEnd, kFigures) && ok;
    }
    if (!ok) {
        NoSave("limit shift: a place could not be written");
        return;
    }
    g_shift = k;
    g_breakCounts = BreakAsked(L"counts");
    core_log("limit shift: on (buildings %d, figures %d, routes %d): numbers from K + 1, the route save items %d "
             "records%s",
             k.building, k.figure, k.route, kLargerRoutes,
             g_breakCounts ? "; broken on purpose: after a load only the game's own walk (1..1,999) counts figures"
             : breakWalk   ? "; broken on purpose: the walk of 0x54cc60 ends at the game's 2,000"
                           : "");
}

void SetRouteItems(DWORD records)
{
    bool ok = SetImmediate(kRouteFiguresStored, records * kRouteFigures.size);
    ok = SetImmediate(kRoutePathsStored, records * kRoutePaths.size) && ok;
    ok = SetImmediate(kRouteFiguresRead, records * kRouteFigures.size) && ok;
    ok = SetImmediate(kRoutePathsRead, records * kRoutePaths.size) && ok;
    if (!ok) {
        core_log("limit shift: the route items' sizes could not be set to %lu records",
                 static_cast<unsigned long>(records));
    }
}

void TickIndexBack()
{
    if (*kTickIndex > kFigures) {
        *kTickIndex = kFigures;
    }
}

void __cdecl TickAll_detour()
{
    Original(o_TickAll, kFigureTickAll)();
    TickIndexBack();
}

void __cdecl States_detour(int which)
{
    Original(o_States, kFigureStates)(which);
    TickIndexBack();
}

bool BufferCallsMatch()
{
    for (DWORD a : kBufferLengthCalls) {
        const BYTE *p = At<const BYTE>(a);
        DWORD rel;
        std::memcpy(&rel, p + 1, 4);
        if (p[0] != 0xe8 || a + 5 + rel != kListLength) {
            core_log("larger tables: 0x%lx is not the known call of the building list's length",
                     static_cast<unsigned long>(a));
            return false;
        }
    }
    return true;
}

} // namespace
} // namespace emperor::larger_tables

extern "C" {
void *g_emperorFiguresRead = nullptr;
void *g_emperorRowOfNumbers = nullptr, *g_emperorRowFull = nullptr;

// eax, ecx and edx kept (pushed: [esp + 0x34] is then at 0x40); the flags are set again by the game's cmp on one way
// and not used on the other (0x42d768 pushes and calls).
__attribute__((naked)) void emperor_row_of_numbers_detour(void)
{
    __asm__ volatile("pushl %eax\n\t"
                     "pushl %ecx\n\t"
                     "pushl %edx\n\t"
                     "movl 0x40(%esp), %eax\n\t" // how many
                     "cmpl $1, %eax\n\t"
                     "jle 1f\n\t"
                     "addl 0x44(%esp), %eax\n\t" // + the first number
                     "movl 0x1c(%esp), %ecx\n\t" // the list
                     "movl 0xc(%ecx), %edx\n\t"
                     "subl 0x8(%ecx), %edx\n\t"
                     "sarl $2, %edx\n\t" // its length
                     "cmpl %edx, %eax\n\t"
                     "jg 2f\n\t"
                     "1:\n\t"
                     "popl %edx\n\t"
                     "popl %ecx\n\t"
                     "popl %eax\n\t"
                     "jmp *_g_emperorRowOfNumbers\n\t"
                     "2:\n\t"
                     "popl %edx\n\t"
                     "popl %ecx\n\t"
                     "popl %eax\n\t"
                     "jmp *_g_emperorRowFull\n\t");
}

__attribute__((used)) void emperor_figures_read(void)
{
    if (emperor::larger_tables::g_loadingFigures) {
        emperor::larger_tables::FillFigureList(emperor::larger_tables::g_loadingFigures);
    }
}

// Every register and the flags kept: the game goes on with its own instruction (the trampoline).
__attribute__((naked)) void emperor_figures_read_detour(void)
{
    __asm__ volatile("pushal\n\t"
                     "pushfl\n\t"
                     "call _emperor_figures_read\n\t"
                     "popfl\n\t"
                     "popal\n\t"
                     "jmp *_g_emperorFiguresRead\n\t");
}
}

namespace emperor::larger_tables {

bool SitesMatch()
{
    for (const Site *s : {&kBuildingCreate, &kBuildingSerialize, &kFigureSerialize, &kFiguresRead, &kFreePop,
                          &kFreePush, &kRouteFindFree, &kSaveGame, &kFigureTickAll, &kFigureStates,
                          &kRowOfNumbers, &kRebuild}) {
        if (!Matches(*s)) {
            core_log("larger tables: %s at 0x%lx does not match the known Emperor.exe", s->name,
                     static_cast<unsigned long>(s->address));
            return false;
        }
    }
    return BufferCallsMatch();
}

bool PutBufferLengths()
{
    if (!BufferCallsMatch()) {
        return false;
    }
    const BYTE fixed[5] = {0xb8, 0xa0, 0x0f, 0x00, 0x00}; // mov eax, 4000
    bool ok = true;
    for (DWORD a : kBufferLengthCalls) {
        ok = PatchCode(a + g_imageShift, fixed, sizeof(fixed)) && ok;
    }
    return ok;
}

void TickIndexBackForTest()
{
    TickIndexBack();
}

void SetRowForTest(void *next, void *full)
{
    g_emperorRowOfNumbers = next;
    g_emperorRowFull = full;
}

void *RowDetourForTest()
{
    return reinterpret_cast<void *>(&emperor_row_of_numbers_detour);
}

namespace {

// The hooks both uses share: building_create, figure_free_pop, route_find_free.
bool InstallRecord()
{
    if (g_recording) {
        return true;
    }
    bool ok = Install(kBuildingCreate, &Create_detour, o_Create);
    ok = Install(kFreePop, &Pop_detour, o_Pop) && ok;
    ok = Install(kRouteFindFree, &RouteFind_detour, o_RouteFind) && ok;
    g_recording = true;
    return ok;
}

bool PutBack(DWORD address, const void *game, std::size_t size, const void *now)
{
    if (std::memcmp(At<const void>(address), now, size) != 0) {
        return false;
    }
    return PatchCode(address + g_imageShift, static_cast<const BYTE *>(game), size);
}

} // namespace

void NeverSave(const char *why)
{
    const BYTE never[] = {0xb8, 1, 0, 0, 0, 0xc3}; // mov eax, 1; ret
    const bool patched = PatchCode(kSaveGame.address + g_imageShift, never, sizeof(never));
    core_log("larger tables: %s: this run %s", why,
             patched ? "never saves a game" : "must not be used to save a game");
}

bool Attach(bool capped, bool ownSave)
{
    g_capped = capped;
    g_ownSave = ownSave;
    g_noSave = false;
    bool ok = true;
    if (capped) {
        const DWORD bound = kRouteBoundGame, larger = 4000;
        ok = PutBack(kRouteBound, &bound, 4, &larger);
        if (!ok) {
            core_log("larger tables: capped: the route search's bound is not the larger one");
        }
    }
    else { // not capped: the check of several in a row (capped: the game's own search, the list ending at 4,000)
        g_emperorRowFull = reinterpret_cast<void *>(kCreateFull + g_imageShift);
        ok = core_hook_install(kRowOfNumbers.name, reinterpret_cast<void *>(kRowOfNumbers.address),
                               reinterpret_cast<void *>(&emperor_row_of_numbers_detour), &g_emperorRowOfNumbers) != 0 &&
             ok;
    }
    ok = InstallRecord() && ok;
    ok = Install(kBuildingSerialize, &BuildingSerialize_detour, o_BuildingSerialize) && ok;
    ok = Install(kFigureSerialize, &FigureSerialize_detour, o_FigureSerialize) && ok;
    ok = core_hook_install(kFiguresRead.name, reinterpret_cast<void *>(kFiguresRead.address),
                           reinterpret_cast<void *>(&emperor_figures_read_detour), &g_emperorFiguresRead) != 0 && ok;
    ok = Install(kFreePush, &Push_detour, o_Push) && ok;
    ok = (!ownSave || Install(kSaveGame, &SaveGame_detour, o_SaveGame)) && ok;
    ok = Install(kFigureTickAll, &TickAll_detour, o_TickAll) && ok;
    ok = Install(kFigureStates, &States_detour, o_States) && ok;
    ok = PutBufferLengths() && ok;
    g_attached = true;
    if (!ok) {
        NoSave("a hook could not be installed");
        return false;
    }
    core_log("larger tables: saving cuts the lists back to %d and %d slots, loading clears the extra routes and fills "
             "the figure list to %d, figure numbers from %d only when the game's ring is empty%s, a larger city is "
             "%s",
             kBuildings, kFigures, kMoreFigures, kFigures, capped ? " (capped: never; the game's counts only)" : "",
             ownSave ? "not saved" : "saved in our own format");
    StartShift();
    if (g_shift.Any()) {
        // The getter's calls with an old number, logged before the test save: only when asked, since the hook on so
        // common a function changes how the shifted run goes (the comparison run must differ from the base run in
        // nothing but the numbers).
        static wchar_t watch[kShiftVarChars];
        if (ShiftVar(L"IMPRESSIONS_LIMIT_SHIFT_WATCH", watch) > 0) {
            const bool in = Matches(kListGet) && Install(kListGet, &ListGet_detour, o_ListGet);
            core_log("limit shift: the list getter %s (this run is not one to compare)",
                     in ? "watched for numbers 1..K" : "not watched (no hook)");
        }
        const bool animals = Matches(kAnimalNear) && Install(kAnimalNear, &AnimalNear_detour, o_AnimalNear);
        if (animals) {
            core_log("limit shift: the animals' place in their list moved up by K as a figure number");
        }
        else { // the animals would read empty figures: no test save from this run
            NoSave("limit shift: the animals' search could not be hooked");
        }
    }
    return !g_noSave;
}

Lengths Most(bool larger)
{
    return larger ? Lengths{kMoreBuildings, kMoreFigures} : Lengths{kBuildings, kFigures};
}

bool PastTheGame()
{
    return g_shift.Any() || TooLargeToSave();
}

void MarkPastTheGame()
{
    g_marked = true;
}

Lengths LengthsToWrite(bool past)
{
    if (past) {
        return {KeptLength(kBuildingList, kBuildings, kBuildingInUse, kPlainBuilding),
                KeptLength(kFigureList, kFigures, kFigureInUse, kPlainFigure)};
    }
    return Most(false);
}

void BeginOurWriting(Lengths lists)
{
    g_oursLists = lists;
    g_ours = true;
    RouteItemsAsTheGame(true);
}

void EndOurWriting()
{
    if (g_ours) {
        g_ours = false;
        RouteItemsAsTheGame(false);
    }
}

void RouteItemsAsTheGame(bool on)
{
    if (g_shift.Any()) {
        SetRouteItems(on ? kRoutes : kLargerRoutes);
    }
}

Shift ShiftNow()
{
    return g_shift;
}

void AfterRebuild()
{
    if (g_attached && core::diag::Enabled(g_rebuildFeature)) {
        core::diag::Guarded(g_rebuildFeature, &RebuildBody, nullptr);
    }
}

void RebuildNotHooked()
{
    if (!g_attached) {
        return;
    }
    // The figures past 2,000 would not be counted after a load: as when a hook of Attach could not be installed.
    NoSave("the rebuild after a load is not hooked");
}

bool SavesNothing()
{
    return g_noSave;
}

void AttachedForTest(bool ownSave)
{
    g_attached = true;
    g_ownSave = ownSave;
    g_noSave = false;
}

void SetShiftForTest(Shift k)
{
    g_shift = k;
}

bool UncutForTest()
{
    return g_uncut;
}

bool ShiftAskedForTest(Shift *k, bool *valid)
{
    return ShiftAsked(k, valid);
}

bool BreakAskedForTest(const wchar_t *what)
{
    return BreakAsked(what);
}

#ifdef LARGER_TABLES_TEST_ENTRIES
void StartShiftForTest()
{
    StartShift();
}
#endif

void SetRebuildForTest(Count_fn count, EffectAdd_fn effectAdd, RingClear_fn clear)
{
    g_count = count;
    g_effectAdd = effectAdd;
    g_ringClear = clear;
}

void AttachFullRecord()
{
    if (g_recording) {
        return;
    }
    if (!Matches(kBuildingCreate) || !Matches(kFreePop) || !Matches(kRouteFindFree) || !InstallRecord()) {
        core_log("larger tables: the \"full\" record could not be installed");
        return;
    }
    core_log("larger tables: recording when the game finds no free building, figure or route number");
}

void TickCheck()
{
    if (!g_attached) {
        return;
    }
    if (++g_ticks % 2500 == 0 && core::diag::Enabled(g_checkFeature)) {
        char why[48];
        std::snprintf(why, sizeof(why), "after %ld ticks", g_ticks);
        core::diag::Guarded(g_checkFeature, &CheckBody, why);
    }
}

Extra Count()
{
    const Shift k = g_shift;
    return {InUseOutside(kBuildingList, k.building, kBuildings, kBuildingInUse),
            InUseOutside(kFigureList, k.figure, kFigures, kFigureInUse), RoutesInUseOutside(k.route)};
}

bool TooLargeToSave()
{
    if (g_attached && (!core::diag::Enabled(g_listsFeature) || g_fillShort)) {
        return true; // the lists may not have been cut, cleared or filled as they must
    }
    bool tooLarge = true; // also when the check faults, now or before
    if (core::diag::Enabled(g_saveFeature) && !core::diag::Guarded(g_saveFeature, &TooLargeBody, &tooLarge)) {
        tooLarge = true;
    }
    return tooLarge;
}

void SetUncut(bool on)
{
    g_uncut = on;
}

bool LastSaveRefused()
{
    return g_refused;
}

int FreeFigureNumber(int ringAnswer)
{
    const Slots s = SlotsOf(kFigureList);
    for (int i = kFigures; i < s.Length(); ++i) {
        const BYTE *figure = reinterpret_cast<const BYTE *>(s.begin[i]);
        if (figure && figure[kFigureInUse] == 0) {
            g_everFigure = true;
            return i;
        }
    }
    return ringAnswer;
}

bool KeepsFigureNumber(int number)
{
    const int k = g_shift.figure;
    if (k == 0) {
        return number < kFigures;
    }
    return number > k && number < k + kFigures; // the shift test: the game's 1..1,999 as K + 1 .. K + 1,999
}

void FillFigureList(DWORD listObject)
{
    if (core::diag::Enabled(g_listsFeature)) {
        core::diag::Guarded(g_listsFeature, &FillBody, &listObject);
    }
}

void ClearOnLoading()
{
    if (core::diag::Enabled(g_listsFeature)) {
        core::diag::Guarded(g_listsFeature, &ClearBody, nullptr);
    }
}

void NoteBuilding(int made)
{
    g_everBuilding = g_everBuilding || made >= kBuildings;
}

void NoteRoute(int number)
{
    g_everRoute = g_everRoute || number >= kRoutes;
}

void ForgetForTest(bool capped)
{
    g_everBuilding = g_everFigure = g_everRoute = g_marked = g_ours = g_noSave = false;
    g_ownSave = true;
    g_refused = g_uncut = g_cutLogged = g_inUseLogged = g_fillShort = g_shiftSaveLogged = g_breakCounts = false;
    g_shift = Shift{};
    g_attached = true;
    g_capped = capped;
    g_fullLines[0] = g_fullLines[1] = g_fullLines[2] = 0;
}

int PopForTest()
{
    return Pop_detour(At<void>(kFreeRing), nullptr);
}

void PushForTest(int number)
{
    Push_detour(At<void>(kFreeRing), nullptr, number);
}

int CreateForTest(int kind, int x, int y, int inARow, int number)
{
    return Create_detour(At<void>(kBuildingList), nullptr, kind, x, y, inARow, number);
}

void SetFillForTest(New_fn make, FigureMake_fn construct, PushBack_fn pushBack)
{
    g_new = make;
    g_construct = construct;
    g_pushBack = pushBack;
}

void SetSerializeForTest(Serialize_fn building, Serialize_fn figure)
{
    o_BuildingSerialize = building;
    o_FigureSerialize = figure;
}

void __fastcall BuildingSerializeForTest(void *list, void *, void *archive)
{
    BuildingSerialize_detour(list, nullptr, archive);
}

void __fastcall FigureSerializeForTest(void *list, void *, void *archive)
{
    FigureSerialize_detour(list, nullptr, archive);
}

namespace {
struct StaleGet {
    DWORD at; // the return address, as an Emperor.exe address
    int list; // 0 buildings, 1 figures
    long count;
    int first, last;
};
constexpr int kStaleGets = 128;
StaleGet g_staleGets[kStaleGets];
int g_staleUsed = 0;
long g_staleLost = 0;
} // namespace

void NoteStaleGet(const void *list, int number, const void *at)
{
    if (!g_shift.Any() || number < 1) {
        return;
    }
    int which;
    if (list == At<const void>(kBuildingList + 4) && number <= g_shift.building) {
        which = 0;
    }
    else if (list == At<const void>(kFigureList + 4) && number <= g_shift.figure) {
        which = 1;
    }
    else {
        return;
    }
    const DWORD where = reinterpret_cast<DWORD>(at) - g_imageShift;
    for (int i = 0; i < g_staleUsed; ++i) {
        StaleGet &s = g_staleGets[i];
        if (s.at == where && s.list == which) {
            ++s.count;
            s.last = number;
            return;
        }
    }
    if (g_staleUsed < kStaleGets) {
        g_staleGets[g_staleUsed++] = {where, which, 1, number, number};
    }
    else {
        ++g_staleLost;
    }
}

void LogStaleGets()
{
    if (!g_shift.Any() || (!o_ListGet && !g_staleUsed)) { // not watched
        return;
    }
    if (g_staleUsed == 0) {
        core_log("limit shift: no number 1..K was given to the list getter");
    }
    for (int i = 0; i < g_staleUsed; ++i) {
        const StaleGet &s = g_staleGets[i];
        core_log("limit shift: a number 1..K given to the %s getter from 0x%lx: %ld time(s), first %d, last %d",
                 s.list ? "figure" : "building", static_cast<unsigned long>(s.at), s.count, s.first, s.last);
    }
    if (g_staleLost) {
        core_log("limit shift: %ld more from places past the first %d not kept", g_staleLost, kStaleGets);
    }
}

void ShiftAnimalPlace(int *out)
{
    if (g_shift.Any() && out && *out > 0) {
        *out += g_shift.figure;
    }
}

int StaleGetPlacesForTest(long *calls)
{
    long n = 0;
    for (int i = 0; i < g_staleUsed; ++i) {
        n += g_staleGets[i].count;
    }
    *calls = n;
    return g_staleUsed;
}

void ForgetStaleGetsForTest()
{
    g_staleUsed = 0;
    g_staleLost = 0;
}

int SaveGameForTest(SaveGame_fn game, const char *path)
{
    return SaveAsTheGame(game, path, &core::ui::notice::kCityTooLargeToSave);
}

int SaveAsTheGame(int(__cdecl *game)(const char *), const char *path, const core::lang::Str *refused)
{
    g_refused = false;
    if (g_shift.Any() && g_uncut) { // the shift test's own save: numbers past the game's counts on purpose
        if (!g_shiftSaveLogged) {
            g_shiftSaveLogged = true;
            core_log("limit shift: the test save is written whole, past the game's counts");
        }
        LogStaleGets();
        if (core::diag::Enabled(g_checkFeature)) {
            core::diag::Guarded(g_checkFeature, &CheckBody, const_cast<char *>("before a save"));
        }
        return game(path);
    }
    if (g_shift.Any()) {
        // Any other save of the shift test (an autosave, the player's): its numbers are past the game's counts, so
        // it goes whole to a scratch file in the same folder, never to the name asked for. The game's save still
        // runs, because storing changes the city too (it clears a hero whose figure is gone, for one) and the run
        // it is compared with saves at that point; no notice, which that run does not post either. Logged, to be
        // counted against that run's saves.
        char scratch[MAX_PATH] = {};
        const char *name = path ? path : "";
        size_t dir = 0;
        for (size_t i = 0; name[i]; ++i) {
            if (name[i] == '\\' || name[i] == '/') {
                dir = i + 1;
            }
        }
        static const char kScratch[] = "limit_shift_scratch.sav";
        if (dir + sizeof(kScratch) > sizeof(scratch)) {
            core_log("limit shift: \"%s\" was not saved: the path is too long for the scratch file", name);
            return 1;
        }
        std::memcpy(scratch, name, dir);
        std::memcpy(scratch + dir, kScratch, sizeof(kScratch));
        core_log("limit shift: \"%s\" written to \"%s\" instead: the shift test keeps only its test save", name,
                 scratch);
        const bool uncut = g_uncut;
        g_uncut = true;
        const int r = game(scratch);
        g_uncut = uncut;
        return r;
    }
    if (!TooLargeToSave()) {
        if (core::diag::Enabled(g_checkFeature)) {
            core::diag::Guarded(g_checkFeature, &CheckBody, const_cast<char *>("before a save"));
        }
        if (g_capped && !g_uncut) { // the shift test's baseline: its saves counted against the refusals above
            core_log("larger tables: \"%s\" saved", path ? path : "");
        }
        return game(path);
    }
    g_refused = true;
    Extra e;
    core::diag::Guarded(g_checkFeature, [](void *p) { *static_cast<Extra *>(p) = Count(); }, &e);
    core_log("larger tables: \"%s\" was not saved: the city has more than the save file holds (extra buildings %d, "
             "figures %d, routes %d; numbers past the game's counts given since the city was loaded: buildings %s, "
             "figures %s, routes %s); a file of that name stays as it was",
             path ? path : "", e.buildings, e.figures, e.routes, g_everBuilding ? "yes" : "no",
             g_everFigure ? "yes" : "no", g_everRoute ? "yes" : "no");
    if (refused) {
        core::ui::notice::Post(*refused, true);
    }
    return 1;
}

} // namespace emperor::larger_tables
