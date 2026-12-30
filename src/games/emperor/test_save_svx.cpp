// Offline test of games/emperor/save_svx: see test_save_svx.h.
#include "games/emperor/test_save_svx.h"

#include "core/diag/autorun.h"
#include "core/options/save_window.h"
#include "core/save/file_names.h"
#include "core/save/replace.h"
#include "core/save/svx.h"
#include "core/save/svx_files.h"
#include "core/ui/notice.h"
#include "games/emperor/deterministic.h"
#include "games/emperor/game_load.h"
#include "games/emperor/larger_tables.h"
#include "games/emperor/player_city.h"
#include "games/emperor/save_preview.h"
#include "games/emperor/save_svx.h"
#include "games/emperor/zoom.h"

#include <windows.h>
#include <sddl.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
int g_toldBefore = 0, g_toldAfter = 0;
const char *g_posted = nullptr;
} // namespace

namespace core::diag::autorun { // no automatic run here (stub)
bool Requested()
{
    return false;
}
} // namespace core::diag::autorun

// The modules game_load tells about a load (stubs: counted).
namespace emperor::player_city {
void BeforeLoad(DWORD)
{
    ++g_toldBefore;
}
void AfterLoad()
{
    ++g_toldAfter;
}
} // namespace emperor::player_city
namespace emperor::zoom {
void OnGameLoaded()
{
}
} // namespace emperor::zoom
namespace emperor::deterministic {
void AfterLoad()
{
}
} // namespace emperor::deterministic

// What test_relocation's notice stub calls.
void SaveSvxNotice(const char *text)
{
    g_posted = text;
}

namespace {

using namespace emperor;
namespace lt = emperor::larger_tables;
namespace svx = core::save::svx;
namespace rp = core::save::replace;
namespace files = core::save::svx_files;
namespace notice = core::ui::notice;
using core::site::At;

using Bytes = std::vector<unsigned char>;

void (*g_check)(bool, const char *);

const char kMark[] = "YONGLE  ";
const char kDir[] = "test_save_svx_tmp\\";
constexpr DWORD kPlayer = 0x401b79, kAuto = 0x5358a4, kLinked = 0x55e95e;
constexpr DWORD kBuildingList = 0x8c7630, kFigureList = 0x10315d8;
const Var<char> kWarnings{0x10de131}, kAnySaves{0x10bfecd};
constexpr DWORD kMulti = 0x10bc348 + 0x10; // the multiplayer state's word

struct Object {
    DWORD vtable;
    BYTE b[0x1c];
};
std::vector<Object> g_things;
std::vector<DWORD> g_buildingSlots, g_figureSlots;

DWORD PlainBuilding()
{
    return 0x7ab59c + g_imageShift;
}

DWORD PlainFigure()
{
    return 0x7afe60 + g_imageShift;
}

Object &Building(int i)
{
    return *reinterpret_cast<Object *>(g_buildingSlots[static_cast<size_t>(i)]);
}

Object &Figure(int i)
{
    return *reinterpret_cast<Object *>(g_figureSlots[static_cast<size_t>(i)]);
}

BYTE &BuildingUse(int i)
{
    return reinterpret_cast<BYTE *>(&Building(i))[4];
}

BYTE &FigureUse(int i)
{
    return reinterpret_cast<BYTE *>(&Figure(i))[0x16];
}

BYTE *Path(int i)
{
    return At<BYTE>(lt::kRoutePaths) + static_cast<size_t>(i) * 500;
}

short &Owner(int i)
{
    return At<short>(lt::kRouteFigures)[i];
}

template <typename T> void Set(DWORD address, T v)
{
    *At<volatile T>(address) = v;
}

void SetLists(int buildings, int figures)
{
    g_things.assign(24000, Object{});
    g_buildingSlots.assign(16000, 0);
    g_figureSlots.assign(8000, 0);
    for (int i = 0; i < 16000; ++i) {
        g_things[static_cast<size_t>(i)].vtable = PlainBuilding();
        g_buildingSlots[static_cast<size_t>(i)] = reinterpret_cast<DWORD>(&g_things[static_cast<size_t>(i)]);
    }
    for (int i = 0; i < 8000; ++i) {
        g_things[static_cast<size_t>(16000 + i)].vtable = PlainFigure();
        g_figureSlots[static_cast<size_t>(i)] = reinterpret_cast<DWORD>(&g_things[static_cast<size_t>(16000 + i)]);
    }
    Set<DWORD>(kBuildingList + 8, reinterpret_cast<DWORD>(g_buildingSlots.data()));
    Set<DWORD>(kBuildingList + 0xc, reinterpret_cast<DWORD>(g_buildingSlots.data() + buildings));
    Set<DWORD>(kFigureList + 8, reinterpret_cast<DWORD>(g_figureSlots.data()));
    Set<DWORD>(kFigureList + 0xc, reinterpret_cast<DWORD>(g_figureSlots.data() + figures));
}

// A city with nothing in it.
void Fresh()
{
    SetLists(16000, 8000);
    std::memset(Path(0), 0, 4000u * 500);
    std::memset(&Owner(0), 0, 4000u * 2);
    lt::ForgetForTest(false);
}

// Past the game's counts of each kind, with a wild animal left in a slot not in use past the last one in use.
void MakeLarger()
{
    Fresh();
    BuildingUse(3999) = 1;
    BuildingUse(4100) = 7;
    FigureUse(2000) = 5;
    Figure(2500).vtable = PlainFigure() + 0x40;
    Path(999)[0] = 9;
    Path(1200)[499] = 0x31;
    Owner(1200) = 2000;
}

bool IsLarger()
{
    return BuildingUse(3999) == 1 && BuildingUse(4100) == 7 && FigureUse(2000) == 5 &&
           Figure(2500).vtable == PlainFigure() + 0x40 && Path(999)[0] == 9 && Path(1200)[499] == 0x31 &&
           Owner(1200) == 2000;
}

// ---- Files ----

Bytes Get(const std::string &path)
{
    Bytes v;
    std::string why;
    rp::Patience patience; // a virus scanner may look at a file just written
    rp::ReadAll(path, 1u << 28, &v, &why, &patience);
    return v;
}

void Put(const std::string &path, const Bytes &bytes)
{
    std::string why;
    rp::Write(path, bytes, false, &why);
}

void Add32(Bytes &b, uint32_t v)
{
    const size_t n = b.size();
    b.resize(n + 4);
    std::memcpy(&b[n], &v, 4);
}

// One zlib stream with one stored block.
Bytes Zlib(const unsigned char *p, size_t n)
{
    Bytes z = {0x78, 0x01, 1, static_cast<unsigned char>(n), static_cast<unsigned char>(n >> 8),
               static_cast<unsigned char>(~n), static_cast<unsigned char>(~n >> 8)};
    z.insert(z.end(), p, p + n);
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < n; ++i) {
        a = (a + p[i]) % 65521;
        b = (b + a) % 65521;
    }
    for (uint32_t v : {b >> 8, b, a >> 8, a}) {
        z.push_back(static_cast<unsigned char>(v));
    }
    return z;
}

Bytes Container(const Bytes &stream)
{
    Bytes f;
    Add32(f, 0xfedcbaaa);
    for (size_t at = 0; at < stream.size(); at += 0x8000) {
        const size_t n = stream.size() - at < 0x8000 ? stream.size() - at : 0x8000;
        const Bytes z = Zlib(&stream[at], n);
        Add32(f, 0xabcdefff);
        Add32(f, static_cast<uint32_t>(z.size()));
        Add32(f, static_cast<uint32_t>(n));
        f.insert(f.end(), z.begin(), z.end());
    }
    return f;
}

// ---- The game, a model: game_serialize writes or reads each list (its length, then two bytes a slot) and the two
// route items, whose sizes are the ones in the game's code (the shift test changes them there).

Bytes g_stream;
size_t g_at = 0;
DWORD g_archive[8];

bool Storing()
{
    return (g_archive[5] & 1) == 0;
}

void __fastcall ListSerialize(void *list, void *, void *)
{
    const DWORD *l = static_cast<const DWORD *>(list);
    DWORD *const slots = reinterpret_cast<DWORD *>(l[2]);
    // The list's own objects by where they are (a copy of the list object has the same slots).
    const bool buildings = slots == g_buildingSlots.data();
    const size_t use = buildings ? 4 : 0x16;
    const DWORD plain = buildings ? PlainBuilding() : PlainFigure();
    if (Storing()) {
        const DWORD n = (l[3] - l[2]) / 4;
        Add32(g_stream, n);
        for (DWORD i = 0; i < n; ++i) {
            const BYTE *o = reinterpret_cast<const BYTE *>(slots[i]);
            g_stream.push_back(o[use]);
            g_stream.push_back(static_cast<BYTE>(*reinterpret_cast<const DWORD *>(o) - plain));
        }
        return;
    }
    uint32_t n = 0;
    std::memcpy(&n, &g_stream[g_at], 4);
    g_at += 4;
    for (DWORD i = 0; i < (buildings ? 16000u : 8000u); ++i) {
        BYTE *o = reinterpret_cast<BYTE *>(slots[i]);
        o[use] = i < n ? g_stream[g_at + 2 * i] : 0;
        *reinterpret_cast<DWORD *>(o) = plain + (i < n ? g_stream[g_at + 2 * i + 1] : 0);
    }
    g_at += 2u * n;
}

uint32_t Size(DWORD address) // push <size>: the 4 bytes after the opcode
{
    uint32_t v;
    std::memcpy(&v, At<const BYTE>(address + 1), 4);
    return v;
}

bool g_firstSaveChanges = false; // storing clears owner 5 after writing it, as the game does a hero whose figure is gone
bool g_routeTaken = false; // something takes route 1,500 while the file is read
int __cdecl GameSerialize(void *archive, int headOnly)
{
    if (!Storing() && headOnly) {
        return 1;
    }
    lt::BuildingSerializeForTest(At<void>(kBuildingList), nullptr, archive);
    lt::FigureSerializeForTest(At<void>(kFigureList), nullptr, archive);
    const uint32_t owners = Size(Storing() ? 0x52ffd0 : 0x5307d0), paths = Size(Storing() ? 0x52ffe1 : 0x5307e1);
    BYTE *o = reinterpret_cast<BYTE *>(&Owner(0));
    if (Storing()) {
        g_stream.insert(g_stream.end(), o, o + owners);
        g_stream.insert(g_stream.end(), Path(0), Path(0) + paths);
        if (g_firstSaveChanges) {
            Owner(5) = 0;
        }
        return 1;
    }
    std::memcpy(o, &g_stream[g_at], owners);
    std::memcpy(Path(0), &g_stream[g_at + owners], paths);
    if (g_routeTaken) {
        Owner(1500) = 7;
    }
    return 1;
}

int(__cdecl *g_serialize)(void *, int);              // the detour, on the model
void(__stdcall *g_throw)(int, long, const char *);   // AfxThrowFileException's detour
int g_thrown = 0;
void __stdcall GameThrow(int, long, const char *)
{
    ++g_thrown;
}

enum class Fail { None, Open, WriteFile, Short, Flush, Close, OtherThread, FaultInside, BadBlock };
Fail g_failAt = Fail::None;
std::string g_saved, g_loaded;
int g_saves = 0, g_loads = 0, g_warningsWhile = -1, g_shown = 0;

DWORD WINAPI ThrowElsewhere(void *)
{
    g_throw(13, 112, "x");
    return 0;
}

bool g_faultAfter = false; // a fault once the file is in place
void __cdecl WarningShow(int id, int, int)
{
    if (g_faultAfter && *kWarnings != 0) { // not the game's own, held back
        *static_cast<volatile int *>(nullptr) = 1;
    }
    if (*kWarnings != 0 && id == 7) {
        ++g_shown;
    }
}

int __cdecl GameSave(const char *path)
{
    ++g_saves;
    g_saved = path;
    g_warningsWhile = *kWarnings;
    if (g_failAt == Fail::Open) {
        return 1;
    }
    g_archive[5] = 0;
    g_stream.clear();
    // The records the game frees around writing them: two of them are being written when it faults.
    if (g_failAt == Fail::FaultInside) {
        Set<DWORD>(0xc5db78 + 5 * 0x144 + 4, 0);
        Set<DWORD>(0xc5db78 + 231 * 0x144 + 4, 0);
        *static_cast<volatile int *>(nullptr) = 1;
    }
    g_serialize(g_archive, 0);
    Bytes f = Container(g_stream);
    if (g_failAt == Fail::WriteFile || g_failAt == Fail::Short) { // every write after the first fails too
        for (int i = 0; i < 3; ++i) {
            g_throw(13, g_failAt == Fail::Short ? -1 : 112, path);
        }
        f.resize(f.size() / 2);
    }
    if (g_failAt == Fail::Flush || g_failAt == Fail::Close) { // the bytes look whole
        g_throw(13, g_failAt == Fail::Flush ? 1117 : 6, path);
    }
    if (g_failAt == Fail::OtherThread) {
        HANDLE t = CreateThread(nullptr, 0, &ThrowElsewhere, nullptr, 0, nullptr);
        WaitForSingleObject(t, INFINITE);
        CloseHandle(t);
    }
    if (g_failAt == Fail::BadBlock) { // the game's compressor failed: the length stays the buffer's
        Bytes bad;
        Add32(bad, 0xfedcbaaa);
        Add32(bad, 0xabcdefff);
        Add32(bad, 0x8d30);
        Add32(bad, 0x8000);
        const Bytes z = Zlib(&g_stream[0], 0x7000);
        bad.insert(bad.end(), z.begin(), z.end());
        bad.resize(16 + 0x8d30, 0);
        f = bad;
    }
    Put(path, f);
    WarningShow(7, 0, 0);
    return 0;
}

// save_game_load: the city is cleared before the file is opened.
int __cdecl GameLoad(const char *path, int)
{
    ++g_loads;
    g_loaded = path ? path : "";
    const Bytes f = path ? Get(path) : Bytes();
    if (f.empty()) {
        return 1;
    }
    std::string why;
    if (!save_preview::Unpack(f.data(), f.size(), &g_stream, &why)) {
        return 0; // as far as it goes: here nothing
    }
    g_at = 0;
    g_archive[5] = 1;
    g_serialize(g_archive, 0);
    return 0;
}

int Load(const std::string &path)
{
    g_loads = g_toldBefore = g_toldAfter = 0;
    g_posted = nullptr;
    return game_load::LoadForTest(path.c_str(), 1, &GameLoad, true);
}

int Save(const std::string &path, DWORD caller)
{
    g_saves = g_shown = g_thrown = 0;
    g_warningsWhile = -1;
    g_posted = nullptr;
    return save_svx::Save(path.c_str(), caller, &GameSave);
}

void *CodeAt(DWORD address)
{
    return reinterpret_cast<void *>(address + g_imageShift);
}

void Code(DWORD address, const void *bytes, size_t n)
{
    DWORD old = 0;
    VirtualProtect(CodeAt(address), n, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(CodeAt(address), bytes, n);
    VirtualProtect(CodeAt(address), n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), CodeAt(address), n);
}

void Place(DWORD address, const void *fn)
{
    BYTE jump[5] = {0xe9};
    const DWORD rel = reinterpret_cast<DWORD>(fn) - (address + g_imageShift + 5);
    std::memcpy(jump + 1, &rel, 4);
    Code(address, jump, sizeof(jump));
}

template <typename F> F DetourOf(DWORD address)
{
    int n = 0;
    const Detour *d = save_svx::Detours(&n);
    for (int i = 0; i < n; ++i) {
        if (d[i].site->address == address) {
            return reinterpret_cast<F>(d[i].detour);
        }
    }
    return nullptr;
}

bool Parsed(const std::string &path, Bytes *file, svx::File *f)
{
    *file = Get(path);
    std::string why;
    return svx::Parse(file->data(), file->size(), kMark, f, &why) == svx::Check::Ok;
}

Bytes GameSaveIn(const svx::File &f)
{
    for (const svx::SectionView &s : f.sections) {
        if (s.kind == svx::Kind::Blocks) {
            return Bytes(s.data, s.data + s.size);
        }
    }
    return {};
}

bool NoLeftovers(const std::string &stem)
{
    for (const char *tail : {".part", ".tmp", ".svx.part", ".svx.tmp", ".svc.part", ".svc.tmp"}) {
        if (rp::Exists(stem + tail)) {
            return false;
        }
    }
    return true;
}

// ---- The tests ----

std::string g_recycled; // the last file the Recycle Bin was to take

void Recycle(const std::string &path)
{
    g_recycled = path;
}

const std::string kSav = std::string(kDir) + "c.sav", kSvx = std::string(kDir) + "c.svx", kStem = std::string(kDir) + "c";

void Writing()
{
    // A city of the game's size: the game's own bytes.
    Fresh();
    BuildingUse(10) = 1;
    FigureUse(20) = 1;
    Path(3)[0] = 1;
    *kWarnings = 1;
    g_archive[5] = 0;
    GameSave(kSav.c_str()); // the game's own, through the lists' cut of a run without our format
    const Bytes own = Get(kSav);
    svx::File f;
    Bytes file;
    int r = Save(kSav, kAuto);
    bool ok = r == 0 && g_saves == 1 && g_saved == kSvx + ".part" && Parsed(kSvx, &file, &f) && f.header.flags == 0 &&
              f.sections.size() == 1 && f.header.highest[0] == 0 && f.header.highest[1] == 0 && f.header.highest[2] == 0;
    g_check(ok && GameSaveIn(f) == own, "svx: a city of the game's size: a .svx whose save is the game's own, byte by byte");
    g_check(g_recycled.empty() && Get(kSav) == own, "svx: ... the .sav of a name the game writes itself stays: no copy of it "
                                                    "is anywhere");
    // ... and it is not read in place of the new one, though the clock was put back after it was written.
    {
        HANDLE h = CreateFileA(kSav.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        FILETIME later{};
        later.dwHighDateTime = 0x01f00000; // 2043
        later.dwLowDateTime = 1;
        const bool set = SetFileTime(h, nullptr, nullptr, &later) != 0;
        CloseHandle(h);
        const int saved = Save(kSav, kAuto);
        g_check(set && saved == 0 && rp::Exists(kSav) && files::Pick(kSav, "", files::Pair{".sav", ".svx"}) == kSvx,
                "svx: ... not read in place of the new one, though its time is later");
    }
    GameSave((kStem + "-old1.sav").c_str());
    g_recycled.clear();
    g_check(Save(kSav, kAuto) == 0 && !rp::Exists(kSav) && g_recycled.empty(),
            "svx: ... for good when its newest copy is the same");
    GameSave(kSav.c_str());
    g_check(Save(kSav, kPlayer) == 0 && !rp::Exists(kSav) && g_recycled == kSav,
            "svx: ... the player's own save: into the Recycle Bin all the same");
    // The shell faults over the old .sav (a program that extends it): the save is done, and the next ones are.
    {
        namespace sf = core::options::save_files;
        GameSave(kSav.c_str());
        BuildingUse(10) = 5;
        rp::SetRecycleForTest(nullptr);
        sf::SetShellForTest(+[](const wchar_t *) { *static_cast<volatile int *>(nullptr) = 1; });
        const int first = Save(kSav, kPlayer), shown = g_shown;
        BuildingUse(10) = 0;
        const bool readsNew = Load(kSav) == 0 && g_loaded == kSvx + ".part" && BuildingUse(10) == 5;
        BuildingUse(10) = 1;
        const int second = Save(kSav, kPlayer);
        g_check(first == 0 && shown == 1 && !save_svx::LastSaveFailed() && Get(kSav) == own && readsNew && !g_posted,
                "svx: Windows faults while the old .sav goes to the Recycle Bin: saved and said so; the .sav stays, the new one is read");
        g_check(second == 0 && g_saved == kSvx + ".part" && g_shown == 1, "svx: ... the next save is ours again");
        sf::SetShellForTest(nullptr);
        rp::SetRecycleForTest(&Recycle);
    }
    GameSave(kSav.c_str());
    r = Save(kSav, kAuto);
    DeleteFileA((kStem + "-old1.sav").c_str());
    g_check(ok && !rp::Exists(kSav) && NoLeftovers(kStem) && !save_svx::LastSaveFailed(),
            "svx: the .sav of a name the game writes itself goes; nothing left over");
    g_check(g_warningsWhile == 0 && g_shown == 1 && *kWarnings == 1,
            "svx: \"Game saved\" not while the part is written, once after it; the Warnings switch as it was (1)");
    *kWarnings = 0;
    r = Save(kSav, kAuto);
    g_check(r == 0 && g_shown == 0 && *kWarnings == 0, "svx: the Warnings switch was 0: still 0 after a save");
    *kWarnings = 1;

    // Past the game's counts.
    MakeLarger();
    r = Save(kSav, kAuto);
    ok = r == 0 && Parsed(kSvx, &file, &f) && f.header.flags == svx::kStaysLarge && f.sections.size() == 3 &&
         f.header.limits[0] == 16000 && f.header.limits[1] == 8000 && f.header.limits[2] == 4000;
    g_check(ok && f.header.highest[0] == 4100 && f.header.highest[1] == 2500 && f.header.highest[2] == 1200,
            "svx: past the game's counts: marked; the highest building 4,100, figure 2,500 (an animal's object not in "
            "use), route 1,200");
    Bytes stream;
    std::string why;
    const Bytes inside = GameSaveIn(f);
    save_preview::Unpack(inside.data(), inside.size(), &stream, &why);
    uint32_t buildings = 0, figures = 0;
    std::memcpy(&buildings, &stream[0], 4);
    std::memcpy(&figures, &stream[4 + 2 * 4101], 4);
    g_check(buildings == 4101 && figures == 2501 && stream.size() == 4 + 2 * 4101 + 4 + 2 * 2501 + 2000 + 500000,
            "svx: ... its lists written up to those (4,101 and 2,501), the route items with the game's 1,000");
    Bytes paths;
    ok = false;
    for (const svx::SectionView &s : f.sections) {
        if (s.kind == svx::Kind::Records && s.table == 0x10345c0) {
            ok = s.recordSize == 500 && s.first == 1000 && svx::Unpack(s, &paths, &why) && paths.size() == 201 * 500 &&
                 paths.back() == 0x31;
        }
    }
    g_check(ok, "svx: ... and routes 1,000..1,200 in sections of their own");
    ok = true;
    for (const auto *t : {&lt::kRoutePaths, &lt::kRouteFigures}) {
        ok = ok && static_cast<uint64_t>(t->Count()) * t->size * 4 < svx::kMostUnpacked;
    }
    g_check(ok, "svx: the larger tables are each less than a quarter of the most a section may unpack to");

    // Back into another city.
    Fresh();
    BuildingUse(5000) = 3;
    Path(3000)[0] = 3;
    r = Load(kSav);
    g_check(r == 0 && g_loaded == kSvx + ".part" && IsLarger() && BuildingUse(5000) == 0 && Path(3000)[0] == 0 &&
                NoLeftovers(kStem) && g_toldBefore == 1 && g_toldAfter == 1,
            "svx: c.sav asked, only c.svx there: read; the city is the one saved, the routes past 1,000 too; the other "
            "modules told once");
    Fresh();
    Load(kSav);
    for (int i : {3999, 4100}) {
        BuildingUse(i) = 0;
    }
    FigureUse(2000) = 0;
    std::memset(Path(1000), 0, 3000u * 500);
    std::memset(&Owner(1000), 0, 3000u * 2);
    g_check(!lt::Count().Any() && lt::PastTheGame(),
            "svx: a city read from a marked file stays past the game's counts with every extra record gone");
    const Bytes larger = Get(kSvx);

    // Then a city of the game's size.
    Fresh();
    BuildingUse(10) = 1;
    const std::string small = std::string(kDir) + "s.sav";
    Save(small, kAuto);
    Fresh();
    Load(kSav); // the larger one, marked by its file
    r = Load(small);
    g_check(r == 0 && BuildingUse(10) == 1 && !lt::PastTheGame() && Path(1200)[499] == 0 && Owner(1200) == 0,
            "svx: a larger city, then a file not marked: a city of the game's size, no route past 1,000");
    DeleteFileA((std::string(kDir) + "s.svx").c_str());

    // The head only, and storing: nothing put back.
    Put(kSvx, larger);
    Fresh();
    const char *use = save_svx::BeginLoad(kSav.c_str());
    g_archive[5] = 1;
    g_serialize(g_archive, 1);
    ok = use && Owner(1200) == 0 && !lt::PastTheGame();
    g_archive[5] = 0;
    g_stream.clear();
    g_serialize(g_archive, 0);
    ok = ok && Owner(1200) == 0;
    save_svx::EndLoad(0);
    g_check(ok && NoLeftovers(kStem), "svx: game_serialize reading only the head, or storing: the extra routes not put back");
    Fresh();
    GameSave(small.c_str());
    r = Load(small);
    g_check(r == 0 && g_loaded == small && Owner(1200) == 0, "svx: a .sav of the game's: handed to the game as it is");
    DeleteFileA(small.c_str());
    g_routeTaken = true;
    r = Load(kSav);
    g_routeTaken = false;
    g_check(r == 0 && IsLarger(), "svx: a route past 1,000 taken while reading: logged, the file's still put back");

    // A load that an error in the game ended half way: nothing of it is left for the next file.
    Fresh();
    GameSave(small.c_str());
    const Bytes good = Get(small);
    save_svx::BeginLoad(kSav.c_str());
    Put(small, Bytes(good.begin(), good.end() - 9));
    r = Load(small);
    g_check(r == 1 && g_loads == 0 && g_posted == notice::kSaveDamaged.english && NoLeftovers(kStem),
            "svx: a load that never ended, then a damaged .sav: refused");
    Put(small, good);
    save_svx::BeginLoad(kSav.c_str());
    Fresh();
    r = Load(small);
    g_check(r == 0 && g_loaded == small && Owner(1200) == 0 && !g_posted && NoLeftovers(kStem),
            "svx: ... then a good one: read, without the extra routes of the other");
    const HANDLE h = CreateFileA(small.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    const LONG large = 65 * 1024 * 1024;
    const bool made = SetFilePointer(h, large, nullptr, FILE_BEGIN) == static_cast<DWORD>(large) && SetEndOfFile(h);
    CloseHandle(h);
    r = Load(small);
    g_check(made && r == 1 && g_loads == 0 && g_posted == notice::kSaveDamaged.english,
            "the game's own save, 65 MB long: damaged, not read into memory");
    save_svx::BeginLoad(kSav.c_str()); // not ended, then the start of a mission: its file, nothing of the other
    g_check(rp::Exists(kSvx + ".part"), "(a load that never ended)");
    save_svx::BeginLoad((std::string(kDir) + "none.sav").c_str());
    g_check(NoLeftovers(kStem), "svx: ... one that is not there next: the other's file for the game is gone");
    save_svx::EndLoad(1);
    DeleteFileA(small.c_str());
}

// A file of ours whose first bytes are not ours any more, in the ways a disk or a program that ended leaves one.
std::vector<std::pair<const char *, Bytes>> SpoiltStarts(const Bytes &good)
{
    std::vector<std::pair<const char *, Bytes>> out;
    Bytes b = good;
    std::fill(b.begin(), b.begin() + 12, static_cast<unsigned char>(0));
    out.emplace_back("svx: refused: its first 12 bytes 0", b);
    for (size_t i = 0; i < 12; ++i) {
        b[i] = static_cast<unsigned char>(0xa7 + 31 * i);
    }
    out.emplace_back("svx: refused: its first 12 bytes others", b);
    b = good;
    b[5] ^= 0x20;
    out.emplace_back("svx: refused: a letter of its mark another", b);
    out.emplace_back("svx: refused: nothing but 0", Bytes(good.size(), 0));
    out.emplace_back("svx: refused: 3 bytes long", Bytes(good.begin(), good.begin() + 3));
    out.emplace_back("svx: refused: empty", Bytes());
    return out;
}

void Refusals()
{
    MakeLarger();
    Save(kSav, kAuto);
    const Bytes good = Get(kSvx);
    svx::File f;
    std::string why;
    svx::Parse(good.data(), good.size(), kMark, &f, &why);
    const Bytes inside = GameSaveIn(f);
    auto with = [&](const Bytes &save, svx::Header h) {
        return svx::Build(kMark, h, {svx::Pack(svx::Kind::Blocks, 0, 0, 0, save.data(), save.size(), nullptr)});
    };
    svx::Header h = f.header;
    struct Bad {
        const char *first;
        Bytes second;
        const char *text;
    };
    std::vector<Bad> bad;
    const char *const damaged = notice::kSaveDamaged.english, *const newerOne = notice::kSaveFromNewerVersion.english;
    // Nothing at its start says that it is ours.
    const std::vector<std::pair<const char *, Bytes>> starts = SpoiltStarts(good);
    for (const auto &s : starts) {
        bad.emplace_back(s.first, s.second, damaged);
    }
    bad.emplace_back("svx: refused: the file's end missing", Bytes(good.begin(), good.end() - 7), damaged);
    Bytes b = good;
    b[b.size() / 2] ^= 1;
    bad.emplace_back("svx: refused: one byte changed", b, damaged);
    b = inside;
    b.resize(b.size() - 5);
    bad.emplace_back("svx: refused: the game's save in it cut short", with(b, h), damaged);
    b = inside;
    b[4 + 4] ^= 1; // the first block's packed length
    bad.emplace_back("svx: refused: a block's length changed", with(b, h), damaged);
    b = inside;
    b[4 + 12 + 3] ^= 1; // the stored block's length: does not unpack
    bad.emplace_back("svx: refused: a block that does not unpack", with(b, h), damaged);
    b = inside;
    b[4 + 8] ^= 1; // the first block's unpacked length
    bad.emplace_back("svx: refused: a block's unpacked length not what it unpacks to", with(b, h), damaged);
    svx::Header high = h;
    high.highest[0] = 16000;
    bad.emplace_back("svx: refused: building 16,000 in use: from a newer version", with(inside, high), newerOne);
    high = h;
    high.highest[2] = 4000;
    bad.emplace_back("svx: refused: route 4,000 in use: from a newer version", with(inside, high), newerOne);
    const Bytes rec(500 * 2, 1);
    bad.emplace_back("svx: refused: records past route 3,999",
                     svx::Build(kMark, h, {svx::Pack(svx::Kind::Blocks, 0, 0, 0, inside.data(), inside.size(), nullptr),
                                           svx::Pack(svx::Kind::Records, 0x10345c0, 500, 3999, rec.data(), rec.size(),
                                                     nullptr)}),
                     newerOne);
    bad.emplace_back("svx: refused: records of a table it does not know",
                     svx::Build(kMark, h, {svx::Pack(svx::Kind::Blocks, 0, 0, 0, inside.data(), inside.size(), nullptr),
                                           svx::Pack(svx::Kind::Records, 0x1234, 500, 1000, rec.data(), rec.size(),
                                                     nullptr)}),
                     damaged);
    for (const Bad &c : bad) {
        Put(kSvx, c.second);
        Fresh();
        BuildingUse(77) = 0x5a;
        const int r = Load(kSav);
        g_check(r == 1 && g_loads == 0 && g_toldBefore == 0 && g_toldAfter == 0 && BuildingUse(77) == 0x5a &&
                    g_posted == c.text && NoLeftovers(kStem),
                c.first);
    }
    // The same while our reader is off after a fault: not for the game either. The window lists them as damaged.
    bool kept = true, listed = true;
    for (const auto &s : starts) {
        Put(kSvx, s.second);
        core::options::save_files::Entry e;
        e.size = s.second.size();
        e.openable = true;
        save_svx::Classify(kSvx, &e);
        listed = listed && !e.openable && e.note == damaged;
        save_svx::ReadingOffForTest();
        Fresh();
        BuildingUse(77) = 0x5a;
        const int r = Load(kSav);
        kept = kept && r == 1 && g_loads == 0 && BuildingUse(77) == 0x5a && g_posted == notice::kSaveRestart.english;
        save_svx::SetForTest(true, true, true);
    }
    g_check(kept, "svx: refused: its start spoilt, our reader off: not given to the game, told to restart");
    g_check(listed, "svx: its start spoilt: listed as damaged");
    // The game's own save with our extension is the game's to read.
    Put(kSvx, inside);
    Fresh();
    g_check(Load(kSav) == 0 && g_loads == 1 && g_loaded == kSvx && !g_posted,
            "svx: the game's own save under our extension: the game reads it as it is");
    DeleteFileA(kSvx.c_str());
    Fresh();
    g_check(Load(kSvx) == 1 && g_loads == 1 && g_loaded == kSvx && !g_posted,
            "svx: one that is not there: the game's to say, not damaged");
    Put(kSvx, good);
    // Another program has the file: kept from the game, which would clear the city first. Listed as such.
    for (const std::string &name : {kSav, kSvx}) {
        const HANDLE held = CreateFileA(kSvx.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        Fresh();
        BuildingUse(77) = 0x5a;
        const int r = Load(name);
        core::options::save_files::Entry e;
        e.size = good.size();
        e.openable = true;
        save_svx::Classify(kSvx, &e);
        CloseHandle(held);
        g_check(r == 1 && g_loads == 0 && BuildingUse(77) == 0x5a && g_posted == notice::kSaveInUse.english && !e.openable &&
                    e.note == notice::kSaveInUse.english,
                "svx: refused: another program has the file: not given to the game, the player told so; listed so");
    }
    // The file for the game cannot be written (a folder has its name).
    {
        const std::string part = kSvx + ".part";
        CreateDirectoryA(part.c_str(), nullptr);
        Fresh();
        BuildingUse(77) = 0x5a;
        const int r = Load(kSav);
        RemoveDirectoryA(part.c_str());
        g_check(r == 1 && g_loads == 0 && BuildingUse(77) == 0x5a && g_posted == notice::kSaveDiskFull.english && Get(kSvx) == good,
                "svx: refused: the file for the game cannot be written: the disk may be full, the save as it was");
    }
    // With the game's own counts: a marked file never reaches the game.
    save_svx::SetForTest(true, false, true);
    Fresh();
    int r = Load(kSav);
    g_check(r == 1 && g_loads == 0 && g_posted == notice::kSaveNeedsLargerLimits.english,
            "svx: without the larger tables: a marked file refused, the player told what it needs");
    svx::Header onlyMarked;
    onlyMarked.flags = svx::kStaysLarge;
    Put(kSvx, with(inside, onlyMarked)); // every number within the game's counts now
    r = Load(kSav);
    g_check(r == 1 && g_loads == 0 && g_posted == notice::kSaveNeedsLargerLimits.english,
            "svx: without the larger tables: a file only marked, nothing past the game's counts: refused too");
    Put(kSvx, good);
    save_svx::SetForTest(true, true, true);

    // The game cannot open what it was given, after it cleared the city: told, or kept for who asked.
    for (bool held : {false, true}) {
        g_posted = nullptr;
        if (held) {
            save_svx::HoldRefusal();
        }
        r = game_load::LoadForTest(kSav.c_str(), 1, +[](const char *, int) { return 1; }, true);
        save_svx::RefusedSave refused;
        const bool taken = save_svx::TakeRefusal(&refused);
        g_check(r == 1 && taken == held && (g_posted == nullptr) == held && NoLeftovers(kStem) &&
                    (held ? refused.path == kSvx && refused.why == &notice::kSaveInUse && refused.emptied
                          : g_posted == notice::kSaveInUse.english),
                held ? "svx: the game cannot open its save: ... kept for who asked for the read"
                     : "svx: the game cannot open its save: another program may be using it, not damaged");
    }
    g_posted = nullptr;
    game_load::LoadForTest(kSav.c_str(), 1, +[](const char *, int) { return 0; }, true);
    g_check(g_posted == notice::kSaveDamaged.english, "svx: the game opens its save and does not read the city: damaged");

    // The newer of the two.
    Fresh();
    GameSave(kSav.c_str());
    HANDLE o = CreateFileA(kSvx.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    FILETIME old{};
    old.dwHighDateTime = 0x01d00000;
    SetFileTime(o, nullptr, nullptr, &old);
    CloseHandle(o);
    r = Load(kSav);
    g_check(r == 0 && g_loaded == kSav, "svx: both there, the .sav newer: the .sav is read");
    DeleteFileA(kSav.c_str());
}

// As another program has the file open for reading; share: what it lets the others do.
struct Opened {
    HANDLE h;
    Opened(const std::string &path, DWORD share, DWORD access = GENERIC_READ)
        : h(CreateFileA(path.c_str(), access, share, nullptr, OPEN_EXISTING, 0, nullptr))
    {
    }
    ~Opened()
    {
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
        }
    }
    bool Ok() const { return h != INVALID_HANDLE_VALUE; }
};

// save_game_load, and another program that wants the file for itself just then.
bool g_couldTake = false;
int __cdecl GameLoadAndOther(const char *path, int flag)
{
    g_couldTake = Opened(path, 0).Ok();
    return GameLoad(path, flag);
}

// The game's own saves, which it opens itself after it has emptied the city.
void GameOwnInUse()
{
    constexpr DWORD kAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    Fresh();
    GameSave(kSav.c_str());
    auto refused = [&](DWORD share, DWORD access = GENERIC_READ) {
        const Opened other(kSav, share, access);
        BuildingUse(77) = 0x5a;
        save_svx::HoldRefusal();
        const int r = Load(kSav);
        save_svx::RefusedSave why;
        return other.Ok() && r == 1 && g_loads == 0 && BuildingUse(77) == 0x5a && save_svx::TakeRefusal(&why) &&
               why.path == kSav && why.why == &notice::kSaveInUse && !why.emptied && !g_posted;
    };
    game_load::SetSharesForTest(true);
    {
        const Opened preview(kSav, kAll);
        g_check(preview.Ok() && Load(kSav) == 0 && g_loads == 1 && g_loaded == kSav && !g_posted,
                "the game's own save, read by our preview meanwhile: read");
    }
    g_check(refused(0), "... another program has it for itself: refused before the game empties the city");
    g_check(refused(kAll, GENERIC_READ | GENERIC_WRITE), "... another program is writing it: refused too");
    {
        const Opened other(kSav, kAll); // it may be opened by anyone, and not read
        const bool locked = LockFile(other.h, 0, 0, 100, 0) != 0;
        Fresh();
        g_check(locked && Load(kSav) == 1 && g_loads == 0 && g_posted == notice::kSaveInUse.english,
                "... another program has locked what is in it: in use, not damaged");
        UnlockFile(other.h, 0, 0, 100, 0);
    }
    {
        const Opened other(kSav, 0);
        g_check(other.Ok() && Load(kSav) == 1 && g_loads == 0 && g_posted == notice::kSaveInUse.english,
                "... with nobody to ask why: the player told");
    }
    g_loads = 0;
    const int r = game_load::LoadForTest(kSav.c_str(), 1, &GameLoadAndOther, true);
    g_check(r == 0 && g_loads == 1 && !g_couldTake, "... nobody can take it between our look and the game's open");
    g_check(Opened(kSav, 0).Ok(), "... and it is let go after the load");
    const char *const begun = save_svx::BeginLoad(kSav.c_str()); // and the game faults
    g_check(begun && !Opened(kSav, 0).Ok(), "... a load that never ends: still held");
    g_check(!Opened(kSav, kAll, GENERIC_WRITE).Ok() && Opened(kSav, kAll).Ok(),
            "... and nobody can write it before the game has read it; reading is free");
    save_svx::LetGo();
    g_check(Opened(kSav, 0).Ok(), "... let go in the next pass");

    game_load::SetSharesForTest(false); // the game opens it for itself alone
    g_check(refused(kAll), "the game's open not changed, the file read by anyone: refused before the city is emptied");
    g_check(Load(kSav) == 0 && g_loads == 1 && !g_posted, "... read by nobody: read, our own look not in the way");
    g_check(game_load::LoadForTest(kSav.c_str(), 1, &GameLoadAndOther, true) == 0 && g_couldTake,
            "... our own look is over when the game opens it");

    // The game could not open it all the same: the city is gone.
    for (bool shares : {true, false}) {
        game_load::SetSharesForTest(shares);
        for (bool held : {true, false}) {
            g_posted = nullptr;
            if (held) {
                save_svx::HoldRefusal();
            }
            const int none = game_load::LoadForTest(kSav.c_str(), 1, +[](const char *, int) { return 1; }, true);
            save_svx::RefusedSave why;
            const bool taken = save_svx::TakeRefusal(&why);
            g_check(none == 1 && taken == held &&
                        (held ? !g_posted && why.path == kSav && why.why == &notice::kSaveInUse && why.emptied
                              : g_posted == notice::kSaveInUse.english) &&
                        Opened(kSav, 0).Ok(),
                    held ? "the game could not open its own save: told as a city that is gone"
                         : "... with nobody to ask: the player told");
        }
    }
    game_load::SetSharesForTest(false);
    DeleteFileA(kSav.c_str());
}

// The game's own container, damaged as a copy cut short or a bad disk leaves it: each block's place in it is known.
std::vector<std::pair<const char *, Bytes>> DamagedGameSaves(const Bytes &good)
{
    std::vector<std::pair<const char *, Bytes>> out;
    std::vector<size_t> blocks;
    for (size_t at = 4; at < good.size(); at += 12 + (good[at + 4] | good[at + 5] << 8)) {
        blocks.push_back(at);
    }
    auto cut = [&](size_t n) { return Bytes(good.begin(), good.begin() + static_cast<ptrdiff_t>(n)); };
    out.emplace_back("nothing after its first number", cut(4));
    out.emplace_back("cut in the first block's lengths", cut(9));
    out.emplace_back("cut in the first block", cut(4 + 12 + 100));
    out.emplace_back("cut in a later block's lengths", cut(blocks[1] + 6));
    out.emplace_back("cut in a later block", cut(blocks[1] + 12 + 100));
    out.emplace_back("its last byte missing", cut(good.size() - 1));
    Bytes b = good;
    std::fill_n(b.begin() + static_cast<ptrdiff_t>(blocks[1]) - 2000, 4096, static_cast<unsigned char>(0));
    out.emplace_back("4,096 bytes 0 over the start of a block", b);
    b = good;
    b[blocks[1] + 12 + 500] ^= 0x40; // the stored data: only the block's sum tells
    out.emplace_back("one byte changed inside a block", b);
    out.emplace_back("nothing but 0", Bytes(good.size(), 0));
    out.emplace_back("empty", Bytes());
    out.emplace_back("3 bytes long", cut(3));
    b = good;
    b[0] ^= 1;
    out.emplace_back("its first byte changed", b);
    return out;
}

// The game reads such a save as far as it goes, with the city it had gone by then.
void GameOwnDamaged()
{
    game_load::SetSharesForTest(true);
    Fresh();
    GameSave(kSav.c_str());
    const Bytes good = Get(kSav);
    const auto damaged = DamagedGameSaves(good);
    for (const bool ours : {true, false}) { // false: our reader off after a fault
        if (!ours) {
            save_svx::ReadingOffForTest();
        }
        for (const auto &d : damaged) {
            Put(kSav, d.second);
            Fresh();
            BuildingUse(77) = 0x5a;
            int r = Load(kSav);
            const bool told = r == 1 && g_loads == 0 && BuildingUse(77) == 0x5a && g_posted == notice::kSaveDamaged.english;
            save_svx::HoldRefusal();
            r = Load(kSav);
            save_svx::RefusedSave why;
            const bool taken = save_svx::TakeRefusal(&why);
            const std::string what = std::string("the game's own save, ") + d.first + ": refused as damaged, the city as it was" +
                                     (ours ? "" : ", also with our reader off");
            g_check(told && r == 1 && g_loads == 0 && taken && why.path == kSav && why.why == &notice::kSaveDamaged &&
                        !why.emptied && !g_posted && Get(kSav) == d.second && Opened(kSav, 0).Ok(),
                    what.c_str());
        }
        for (const unsigned char version : {1, 9, 0xc, 0xd, 0x12, 0x13}) { // older ones have no container
            Put(kSav, {version, 0, 1, 2, 3, 4, 5, 6});
            g_check(Load(kSav) == 0 && g_loads == 1 && g_loaded == kSav && !g_posted,
                    "the game's own save without the container, of a version it reads: the game's to read");
        }
        Put(kSav, good);
        Fresh();
        g_check(Load(kSav) == 0 && g_loads == 1 && g_loaded == kSav && !g_posted,
                ours ? "... whole: read" : "... whole, our reader off: read");
    }
    save_svx::SetForTest(true, true, true);
    // A fault in our look: the game reads the file as it did, and ours are still written and read.
    Put(kSav, good);
    save_svx::SetCheckFaultForTest(true);
    g_check(Load(kSav) == 0 && g_loads == 1 && g_loaded == kSav && !g_posted, "... a fault in the check: the game reads it");
    save_svx::SetCheckFaultForTest(false);
    g_check(Load(kSav) == 0 && g_loads == 1 && Save(kSav, kAuto) == 0 && g_saved == kSvx + ".part",
            "... after it: read again, and saves are still ours");
    DeleteFileA(kSvx.c_str());
    save_svx::SetForTest(true, true, true);
    // The game reads a campaign's file with the same function: the same container, with more after it.
    const std::string campaign = std::string(kDir) + "c.pak";
    Bytes more = good;
    more.insert(more.end(), 300, 5);
    Put(campaign, more);
    g_check(Load(campaign) == 0 && (g_loads == 1 && g_loaded == campaign && !g_posted),
            "... a campaign's file, which has more after its container: the game's to read");
    DeleteFileA(campaign.c_str());
    DeleteFileA(kSav.c_str());
    g_check(Load(std::string(kDir) + "none.sav") == 1 && g_loads == 1 && !g_posted, "... one that is not there: the game's to say");
    game_load::SetSharesForTest(false);
}

void Failures()
{
    MakeLarger();
    Save(kSav, kAuto);
    const Bytes good = Get(kSvx);
    struct Case {
        Fail fail;
        const char *what;
        bool told; // the game's own message
    } cases[] = {
        {Fail::WriteFile, "svx fails: WriteFile (disk full), the game still returns 0: not saved, the old file as it was", false},
        {Fail::Short, "svx fails: fewer bytes written than asked: not saved, the old file as it was", false},
        {Fail::Flush, "svx fails: FlushFileBuffers, the bytes whole: not saved, the old file as it was", false},
        {Fail::Close, "svx fails: CloseHandle, the bytes whole: not saved, the old file as it was", false},
        {Fail::BadBlock, "svx fails: a block the game's compressor left at its buffer's length: not saved", false},
        {Fail::Open, "svx fails: the game cannot open its file (its own message): not saved, no second message", true},
    };
    for (const Case &c : cases) {
        MakeLarger();
        g_failAt = c.fail;
        const int r = Save(kSav, kAuto);
        g_failAt = Fail::None;
        g_check(r == 1 && Get(kSvx) == good && NoLeftovers(kStem) && g_shown == 0 && g_thrown == 0 && *kWarnings == 1 &&
                    (g_posted == nullptr) == c.told && save_svx::LastSaveFailed(),
                c.what);
    }
    for (rp::Step step : {rp::Step::Part, rp::Step::Create, rp::Step::Write, rp::Step::Flush, rp::Step::ReadBack,
                          rp::Step::Replace}) {
        MakeLarger();
        rp::SetFailForTest(step);
        const int r = Save(kSav, kAuto);
        rp::SetFailForTest(rp::Step::None);
        const std::string what = std::string("svx fails at ") + rp::StepName(step) +
                                 ": not saved, no \"Game saved\", the old file as it was, nothing left over";
        g_check(r == 1 && Get(kSvx) == good && NoLeftovers(kStem) && g_shown == 0 && g_posted == notice::kGameNotSaved.english,
                what.c_str());
    }
    // When the exception is not ours to stop.
    g_thrown = 0;
    g_throw(13, 112, "x");
    g_check(g_thrown == 1, "svx: a file exception while no save of ours is written: thrown as in the game");
    MakeLarger();
    g_failAt = Fail::OtherThread;
    const int r = Save(kSav, kAuto);
    g_failAt = Fail::None;
    g_check(r == 0 && g_thrown == 1, "svx: ... from another thread while one is written: thrown as in the game");
    save_svx::SetForTest(true, true, true);
    Fresh();
    Set<int>(kMulti, 1);
    g_failAt = Fail::WriteFile;
    Save(kSav, kAuto);
    g_failAt = Fail::None;
    Set<int>(kMulti, 0);
    g_check(g_thrown == 3, "svx: ... while the game writes its own save (multiplayer): thrown as in the game");
    DeleteFileA(kSav.c_str());
}

int g_made[232];
void __fastcall RecordMake(void *record, void *)
{
    const DWORD i = (reinterpret_cast<DWORD>(record) - g_imageShift - 0xc5db78) / 0x144;
    if (i < 232) {
        ++g_made[i];
    }
    static_cast<DWORD *>(record)[1] = 0x1234;
}

// The Save window as the player has it, with this one file listed as the game layer lists it, and Enter pressed under the
// file's name: the name it asks the game to save under ("" when the Save button does nothing).
std::string SaveInWindow(const std::string &path, const std::string &name)
{
    core::options::save_files::Entry e = core::options::save_files::Named(std::wstring(name.begin(), name.end()) + L".svx", 50);
    e.size = Get(path).size();
    save_svx::Classify(path, &e);
    core::options::SaveWindow w;
    w.SetNameRules({}, 1252, 50, 0);
    w.Open(core::options::SaveMode::Save, {e}, core::options::save_files::Order::Newest, name);
    w.Key(VK_RETURN, false);
    const core::options::SaveRequest r = w.Take();
    return r.kind == core::options::SaveRequest::Confirm && r.mode == core::options::SaveMode::Save ? r.name : "";
}

void Fallback()
{
    // A fault inside the game's own writing.
    for (int i = 0; i < 232; ++i) {
        Set<DWORD>(0xc5db78 + static_cast<DWORD>(i) * 0x144 + 4, 0x1000);
    }
    std::memset(g_made, 0, sizeof(g_made));
    MakeLarger();
    Save(kSav, kAuto);
    const Bytes good = Get(kSvx);
    g_failAt = Fail::FaultInside;
    int r = Save(kSav, kAuto);
    g_failAt = Fail::None;
    int made = 0;
    for (int n : g_made) {
        made += n;
    }
    g_check(r == 1 && Get(kSvx) == good && *kWarnings == 1 && g_shown == 0 && g_posted == notice::kGameNotSaved.english,
            "svx: a fault inside the game's writing: not saved, the old file as it was, the Warnings switch put back");
    g_check(made == 2 && g_made[5] == 1 && g_made[231] == 1,
            "svx: ... the two records whose memory was freed are made again, the other 230 left alone");
    g_thrown = 0;
    g_throw(13, 112, "x");
    g_check(g_thrown == 1, "svx: ... a file exception after it is thrown as in the game");
    // Our writer off now.
    r = Save(kSav, kAuto);
    g_check(r == 1 && g_saves == 0 && Get(kSvx) == good && !rp::Exists(kSav) && g_posted == notice::kGameNotSaved.english,
            "svx, off after a fault: a city past the game's counts is not saved; told so, not that the city is too large");
    Fresh();
    BuildingUse(10) = 1;
    const std::string asked = SaveInWindow(kSvx, "c");
    g_check(asked == "c", "svx, off after a fault: the Save window still saves under the name of a .svx");
    r = Save(std::string(kDir) + asked + ".sav", kAuto);
    g_check(r == 0 && g_saves == 1 && g_saved == kSav && rp::Exists(kSav) && Get(kSvx) == good && g_shown == 1,
            "svx, off after a fault: a city of the game's size: the game's own .sav; the .svx of the name stays");
    DeleteFileA(kSav.c_str());
    r = Load(kSvx);
    g_check(r == 1 && g_loads == 0 && g_posted == notice::kSaveRestart.english,
            "svx, off after a fault: a .svx still kept from the game, the player told to start it again");
    g_posted = nullptr;
    BuildingUse(77) = 0x5a;
    r = Load(kSav);
    g_check(r == 1 && g_loads == 0 && BuildingUse(77) == 0x5a && g_posted == notice::kSaveRestart.english,
            "svx, off after a fault: a .sav of which only the .svx is there: refused, the city as it was");
    const std::string own = std::string(kDir) + "own.sav";
    GameSave(own.c_str());
    r = Load(own);
    g_check(r == 0 && g_loads == 1 && g_loaded == own, "svx, off after a fault: the game's .sav is read");
    DeleteFileA(own.c_str());
    save_svx::SetForTest(true, true, true);

    // The test switch's fault, before the game writes: nothing to make again.
    std::memset(g_made, 0, sizeof(g_made));
    Fresh();
    Set<DWORD>(0xc5db78 + 7 * 0x144 + 4, 0); // as the game may leave one by itself: not ours to touch here
    rp::SetFailForTest(rp::Step::Fault);
    r = Save(kSav, kAuto);
    rp::SetFailForTest(rp::Step::None);
    made = 0;
    for (int n : g_made) {
        made += n;
    }
    g_check(r == 1 && g_saves == 0 && made == 0 && Get(kSvx) == good, "svx: a fault before the game writes: not saved, "
                                                                      "no record touched");
    save_svx::SetForTest(true, true, true);

    // Not to be saved at all.
    save_svx::SetForTest(true, true, false);
    Fresh();
    r = Save(kSav, kAuto);
    g_check(r == 1 && g_saves == 0 && g_posted == notice::kGameNotSaved.english,
            "svx: a hook the larger tables need is missing: nothing saved, the game's writer not called");
    save_svx::SetForTest(true, true, true);

    // Multiplayer.
    Set<int>(kMulti, 1);
    Fresh();
    r = Save(kSav, kPlayer);
    g_check(r == 0 && g_saves == 1 && g_saved == kSav && Get(kSvx) == good && g_warningsWhile == 1,
            "svx: a multiplayer game: the game's own save under its own name, ours not written");
    DeleteFileA(kSav.c_str());
    MakeLarger();
    r = Save(kSav, kPlayer);
    g_check(r == 1 && g_saves == 0 && g_posted == notice::kCityTooLargeToSave.english,
            "svx: a multiplayer game past the game's counts: not saved, the player told");
    Set<int>(kMulti, 0);

    // Without the larger tables.
    save_svx::SetForTest(true, false, true);
    Fresh();
    r = Save(kSav, kAuto);
    svx::File f;
    Bytes file;
    g_check(r == 0 && Parsed(kSvx, &file, &f) && f.header.flags == 0 && f.header.limits[0] == 4000 &&
                f.header.limits[1] == 2000,
            "svx: without the larger tables: saved as .svx with the game's own counts");
    save_svx::SetForTest(true, true, true);
}

std::string g_opened;
int g_opens = 0;
DWORD g_openMode = 0;
void (*g_beforeOpen)() = nullptr; // what another program does just before the game opens the file
// As the game's file class: what the others may do meanwhile is in the mode's bits 4 to 6 (0x77c20e), nothing for 0.
int __fastcall FileOpen(void *, void *, const char *path, DWORD mode, void *)
{
    g_opened = path ? path : "(none)";
    ++g_opens;
    g_openMode = mode;
    if (g_beforeOpen) {
        g_beforeOpen();
    }
    const DWORD bits = mode & 0x70;
    const DWORD share = bits == 0x20 ? 1 : bits == 0x30 ? 2 : bits == 0x40 ? 3 : 0;
    const HANDLE h = path ? CreateFileA(path, GENERIC_READ, share, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)
                          : INVALID_HANDLE_VALUE;
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    CloseHandle(h);
    return 1;
}

const char *g_linkedPath = nullptr;
bool g_partThere = false;
int __cdecl MissionBegin()
{
    DWORD file[4] = {};
    if (!save_svx::OpenLinkedForTest(file, nullptr, g_linkedPath, 0, nullptr)) {
        return 0;
    }
    const Bytes f = Get(g_opened);
    std::string why;
    save_preview::Unpack(f.data(), f.size(), &g_stream, &why);
    g_at = 0;
    g_archive[5] = 1;
    g_serialize(g_archive, 0);
    g_partThere = rp::Exists(g_opened); // the game still has the file open here
    return 1;
}

// Another program that has a file open for so long.
class HeldFor {
public:
    HeldFor(const std::string &path, DWORD share, int ms)
        : h_(CreateFileA(path.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr)), t_([this, ms] {
              for (const ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end && !done_;) {
                  Sleep(10);
              }
              CloseHandle(h_);
          })
    {
    }
    ~HeldFor()
    {
        done_ = true;
        t_.join();
    }
    bool Has() const { return h_ != INVALID_HANDLE_VALUE; }

private:
    volatile bool done_ = false;
    HANDLE h_;
    std::thread t_;
};

// A file nobody may read, though it can be renamed and replaced; and the same undone.
bool Deny(const std::string &path, bool deny)
{
    PSECURITY_DESCRIPTOR sd = nullptr;
    const bool ok = ConvertStringSecurityDescriptorToSecurityDescriptorA(
                        deny ? "D:P(D;;0x1;;;WD)(A;;FA;;;WD)" : "D:P(A;;FA;;;WD)", SDDL_REVISION_1, &sd, nullptr) &&
                    SetFileSecurityA(path.c_str(), DACL_SECURITY_INFORMATION, sd);
    LocalFree(sd);
    return ok;
}

void Linked()
{
    const std::string stem = std::string(kDir) + "Bronzec02", dat = stem + ".dat", svc = stem + ".svc";
    const auto begin = DetourOf<int(__cdecl *)()>(0x42e6a0);
    MakeLarger();
    Put(dat, {1, 2, 3});
    int r = Save(dat, kLinked);
    svx::File f;
    Bytes file;
    g_check(r == 0 && g_saved == svc + ".part" && Parsed(svc, &file, &f) && f.header.flags == svx::kStaysLarge &&
                !rp::Exists(dat) && Get(dat + ".bak") == Bytes({1, 2, 3}) && !rp::Exists(svc + ".bak") &&
                !rp::Exists(stem + ".svx") && NoLeftovers(stem),
            "svc: the city kept for the next mission is a .svc; the game's .dat of the name becomes .dat.bak");
    const Bytes first = Get(svc);
    Fresh();
    BuildingUse(12) = 1;
    r = Save(dat, kLinked);
    g_check(r == 0 && Get(svc + ".bak") == first && Get(svc) != first && Get(dat + ".bak") == Bytes({1, 2, 3}),
            "svc: written again: the one replaced is kept as .svc.bak, the .dat.bak as it was");
    const Bytes second = Get(svc);
    for (const DWORD share : {0ul, static_cast<DWORD>(FILE_SHARE_READ)}) {
        Put(svc, first);
        Put(svc + ".bak", second);
        const HeldFor other(svc, share, 300);
        r = Save(dat, kLinked);
        g_check(r == 0 && Get(svc + ".bak") == first && Get(svc) != first,
                share ? "svc: ... also while another program reads it for a moment"
                      : "svc: ... and while another program has it for a moment, for itself alone: the .bak is made, too");
    }
    {
        Put(svc, first);
        Put(svc + ".bak", second);
        const HeldFor other(svc + ".bak", FILE_SHARE_READ, 4000);
        r = Save(dat, kLinked);
        g_check(r == 0 && Get(svc) != first && Get(svc + ".bad") == first && Get(svc + ".bak") == second,
                "svc: another program has the .svc.bak: the new city is kept, the one before it as .svc.bad");
    }
    DeleteFileA((svc + ".bad").c_str());
    {
        Put(svc, first);
        Put(svc + ".bak", second);
        bool ok = Deny(svc, true);
        r = Save(dat, kLinked);
        // A save that failed puts it out of the way of the later missions, under a name of its own.
        ok = Deny(svc + ".bad", false) && ok;
        g_check(ok && r != 0 && Get(svc + ".bad") == first && Get(svc + ".bak") == second && !rp::Exists(svc) &&
                    NoLeftovers(stem),
                "svc: the one there cannot be read, so it may be good: it is not replaced without a copy");
        DeleteFileA((svc + ".bad").c_str());
    }
    Put(svc + ".bak", first);
    Put(svc, first);

    g_linkedPath = dat.c_str();
    Fresh();
    r = begin();
    g_check(r == 1 && g_opened == svc + ".part" && g_partThere && IsLarger() && lt::PastTheGame() && NoLeftovers(stem),
            "svc: the next mission reads it (asked for the .dat): the whole city; the part gone after its start");
    Bytes bad = first;
    bad[bad.size() / 2] ^= 1;
    Put(svc, bad);
    g_opened.clear();
    g_posted = nullptr;
    r = begin();
    g_check(r == 0 && g_opened.empty() && g_posted == notice::kSaveDamaged.english && NoLeftovers(stem),
            "svc: a damaged one: \"not there\" for the game, which does not open it; the player told");
    bool kept = true;
    for (const auto &s : SpoiltStarts(first)) {
        Put(svc, s.second);
        g_opened.clear();
        g_posted = nullptr;
        r = begin();
        kept = kept && r == 0 && g_opened.empty() && g_posted == notice::kSaveDamaged.english && Get(svc) == s.second;
    }
    g_check(kept, "svc: its start spoilt: the same");
    DeleteFileA(svc.c_str());
    g_posted = nullptr;
    r = begin();
    g_check(r == 0 && g_opened == dat && g_posted == nullptr, "svc: neither there: the game's own way");
    g_linkedPath = nullptr;
    r = begin();
    g_check(r == 0 && g_opened == "(none)", "svc: no name for the mission's file: handed on as it is");
    Fresh();
    GameSave(dat.c_str());
    g_linkedPath = dat.c_str();
    r = begin();
    g_check(r == 1 && g_opened == dat, "svc: only the game's .dat there (from before): read as it is");
    for (const char *t : {".dat", ".dat.bak", ".svc", ".svc.bak"}) {
        DeleteFileA((stem + t).c_str());
    }
}

// A mission started from its briefing: whether it did, and what the campaign menu is told.
struct Begun {
    bool started = false, told = false;
    const char *text = nullptr;
};

Begun Begin(const std::string &dat, DWORD caller = 0x42f2fc)
{
    Begun b;
    g_linkedPath = dat.c_str();
    g_opened.clear();
    g_posted = nullptr;
    b.started = (save_svx::MissionBeginForTest(caller) & 0xff) != 0;
    save_svx::RefusedSave r;
    b.told = save_svx::TakeNoCity(&r);
    b.text = r.why ? r.why->english : nullptr;
    save_svx::RefusedSave again;
    g_check(!save_svx::TakeNoCity(&again), "svc:   ... told once at most");
    return b;
}

// The city of a mission just won could not be kept while one of an earlier time is there.
void LinkedNotKept()
{
    const std::string stem = std::string(kDir) + "Bronzec03", dat = stem + ".dat", svc = stem + ".svc";
    auto clear = [&] {
        for (const char *t : {".dat", ".dat.bak", ".dat.part", ".svc", ".svc.bak", ".svc.old"}) {
            DeleteFileA((stem + t).c_str());
        }
        save_svx::SetForTest(true, true, true);
    };
    clear();
    MakeLarger();
    Save(dat, kLinked);
    const Bytes earlier = Get(svc);
    Fresh();
    GameSave(dat.c_str());
    const Bytes earlierGames = Get(dat);
    DeleteFileA(dat.c_str());

    enum class How { Replace, Create, GamesWriting, GamesOpening, NoSaves, Fault };
    struct Case {
        How how;
        const char *what;
    } cases[] = {
        {How::Replace, "svc not kept (it cannot take its place): "},
        {How::Create, "svc not kept (no file can be made): "},
        {How::GamesWriting, "svc not kept (the disk is full while the game writes): "},
        {How::GamesOpening, "svc not kept (the game cannot open its file): "},
        {How::NoSaves, "svc not kept (nothing is saved in this run): "},
        {How::Fault, "svc not kept (a fault): "},
    };
    for (const Case &c : cases) {
        for (const bool games : {false, true}) { // the earlier one: ours, or the game's own from before ours
            clear();
            Put(games ? dat : svc, games ? earlierGames : earlier);
            MakeLarger();
            rp::SetFailForTest(c.how == How::Replace  ? rp::Step::Replace
                               : c.how == How::Create ? rp::Step::Create
                               : c.how == How::Fault  ? rp::Step::Fault
                                                      : rp::Step::None);
            g_failAt = c.how == How::GamesWriting   ? Fail::WriteFile
                       : c.how == How::GamesOpening ? Fail::Open
                                                    : Fail::None;
            if (c.how == How::NoSaves) {
                save_svx::SetForTest(true, true, false);
            }
            const int r = Save(dat, kLinked);
            rp::SetFailForTest(rp::Step::None);
            g_failAt = Fail::None;
            const std::string which = std::string(c.what) + (games ? "the .dat from before ours" : "the earlier .svc");
            g_check(!g_posted && save_svx::TakeCityNotKept() && !save_svx::TakeCityNotKept(),
                    (which + ": the player is told in a box, once, and not by a notice").c_str());
            const Begun b = Begin(dat);
            g_check(r == 1 && !b.started && b.told && !b.text && g_opened == dat && !g_posted, // (not there any more)
                    (which + " is not what the later mission starts with; the player hears why").c_str());
            g_check(Get(games ? dat + ".bak" : svc + ".bak") == (games ? earlierGames : earlier) && !rp::Exists(svc) &&
                        !rp::Exists(dat),
                    (which + " is kept as .bak").c_str());
            save_svx::SetForTest(true, true, true); // the game started again
            const Begun later = Begin(dat);
            g_check(!later.started && later.told && !later.text,
                    (which + ": not after a restart of the game either").c_str());
        }
    }

    // Neither replaced nor renamed: another program holds it.
    clear();
    Put(svc, earlier);
    const std::string mark = svc + ".old";
    HANDLE held = CreateFileA(svc.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    MakeLarger();
    int r = Save(dat, kLinked);
    Begun b = Begin(dat);
    g_check(r == 1 && Get(svc) == earlier && !b.started && b.told && !b.text && g_opened.empty(),
            "svc not kept, and the earlier one cannot be renamed: still there, and not read in this run");
    const std::string other = std::string(kDir) + "Ironc04.dat";
    GameSave(other.c_str());
    b = Begin(other);
    g_check(b.started && !b.told && g_opened == other, "... the city of another mission is read as ever");
    DeleteFileA(other.c_str());
    save_svx::SetForTest(true, true, true); // the game started again, the file still held
    b = Begin(dat);
    g_check(Get(svc) == earlier && rp::Exists(mark) && !b.started && b.told && !b.text && g_opened.empty(),
            "... nor after a restart of the game");
    CloseHandle(held);
    save_svx::SetForTest(true, true, true);
    b = Begin(dat);
    g_check(!b.started && b.told && !b.text && !rp::Exists(svc) && Get(svc + ".bak") == earlier && !rp::Exists(mark),
            "... nor after one once it is free: renamed then");
    Put(svc, earlier); // put back by the player
    b = Begin(dat);
    g_check(b.started && g_opened == svc + ".part", "... and read when the player gives it its name again");
    held = CreateFileA(svc.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    MakeLarger();
    r = Save(dat, kLinked);
    CloseHandle(held);
    save_svx::SetForTest(true, true, true);
    Put(dat, earlierGames);
    held = CreateFileA(dat.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    FILETIME later{};
    GetSystemTimeAsFileTime(&later);
    later.dwHighDateTime += 1;
    SetFileTime(held, nullptr, nullptr, &later);
    CloseHandle(held);
    b = Begin(dat);
    g_check(r == 1 && b.started && g_opened == dat && !rp::Exists(svc) && !rp::Exists(mark),
            "... and a .dat the game wrote after that, without us, is read; ours, the earlier one, is not");
    DeleteFileA(dat.c_str());
    Put(svc, earlier);
    held = CreateFileA(svc.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    MakeLarger();
    Save(dat, kLinked);
    CloseHandle(held);
    Fresh();
    BuildingUse(12) = 1;
    const bool marked = rp::Exists(mark);
    r = Save(dat, kLinked);
    const bool forgotten = marked && !rp::Exists(mark); // at once, not only by the files' times when it is read
    b = Begin(dat);
    g_check(r == 0 && forgotten && b.started && !b.told && g_opened == svc + ".part" && BuildingUse(12) == 1,
            "... and the mission won again, its city kept: that one is read");

    // A fault after the file took its place: it is the city of this mission.
    clear();
    Put(svc, earlier);
    Fresh();
    BuildingUse(13) = 1;
    g_faultAfter = true;
    r = Save(dat, kLinked);
    g_faultAfter = false;
    const bool said = g_posted != nullptr || save_svx::TakeCityNotKept();
    const Bytes kept = Get(svc);
    save_svx::SetForTest(true, true, true);
    b = Begin(dat);
    g_check(r == 0 && !said && !kept.empty() && kept != earlier && b.started && BuildingUse(13) == 1,
            "svc: a fault after the new one took its place: saved; the new one stays and is read");

    // Refused, not there, in use: what the player hears at the campaign menu, and what another caller's start does.
    Bytes bad = earlier;
    bad[bad.size() / 2] ^= 1;
    Put(svc, bad);
    b = Begin(dat);
    g_check(!b.started && b.told && b.text == notice::kSaveDamaged.english && !g_posted && g_opened.empty(),
            "svc: a damaged one: the reason for the campaign menu, no notice");
    b = Begin(dat, 0x586bed);
    g_check(!b.started && !b.told && g_posted == notice::kSaveDamaged.english, "svc: ... in Open Play: a notice, as before");
    clear();
    b = Begin(dat);
    g_check(!b.started && b.told && !b.text && g_opened == dat, "svc: neither there: the campaign menu says so");
    b = Begin(dat, 0x586bed);
    g_check(!b.started && !b.told && !g_posted, "svc: ... in Open Play: nothing, as the game");
    Put(dat, earlierGames);
    held = CreateFileA(dat.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    b = Begin(dat);
    CloseHandle(held);
    g_check(!b.started && b.told && b.text == notice::kSaveInUse.english, "svc: the game's .dat, held by another program: so told");
    b = Begin(dat);
    g_check(b.started && !b.told && g_opened == dat, "svc: ... and read once it is free");
    g_linkedPath = nullptr;
    clear();
}

// Another program has the city of the last mission open just when the next one starts: a virus scanner, a backup.
HeldFor *g_partHeld = nullptr;
void LinkedInUse()
{
    const std::string stem = std::string(kDir) + "Bronzec07", dat = stem + ".dat", svc = stem + ".svc", part = svc + ".part";
    auto clear = [&] {
        for (const char *t : {".dat", ".dat.bak", ".dat.part", ".svc", ".svc.bak", ".svc.part"}) {
            DeleteFileA((stem + t).c_str());
        }
    };
    clear();
    constexpr DWORD kAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    GameSave(dat.c_str());
    {
        const HeldFor reader(dat, kAll, 20000);
        const DWORD start = GetTickCount();
        const Begun b = Begin(dat);
        g_check(reader.Has() && b.started && !b.told && g_opened == dat && g_openMode == 0x20 &&
                    GetTickCount() - start < 900,
                "svc in use: the game's .dat, that another program reads: the mission starts at once");
    }
    {
        const HeldFor alone(dat, 0, 300);
        g_opens = 0;
        const Begun b = Begin(dat);
        g_check(alone.Has() && b.started && !b.told && !g_posted && g_opened == dat && g_opens == 1,
                "svc in use: ... that another program has alone for a moment: waited for, then read");
    }
    {
        const HeldFor alone(dat, 0, 20000);
        const DWORD start = GetTickCount();
        const Begun b = Begin(dat);
        const DWORD took = GetTickCount() - start;
        g_check(!b.started && b.told && b.text == notice::kSaveInUse.english && took >= 900 && took < 5000,
                "svc in use: ... alone for long: about a second, then the campaign menu says so");
    }
    DeleteFileA(dat.c_str());
    const DWORD start = GetTickCount();
    Begun b = Begin(dat);
    g_check(!b.started && b.told && !b.text && GetTickCount() - start < 900, "svc in use: a file that is not there: not waited for");

    MakeLarger();
    BuildingUse(12) = 1;
    Save(dat, kLinked);
    {
        const HeldFor reader(svc, kAll, 20000);
        b = Begin(dat);
        g_check(reader.Has() && b.started && !b.told && g_opened == part,
                "svc in use: ours, that another program reads: the mission starts");
    }
    {
        const HeldFor alone(svc, 0, 300);
        Fresh();
        b = Begin(dat);
        g_check(alone.Has() && b.started && !b.told && !g_posted && g_opened == part && BuildingUse(12) == 1,
                "svc in use: ... that another program has alone for a moment: waited for, then read");
    }
    {
        const HeldFor alone(svc, 0, 20000);
        const DWORD from = GetTickCount();
        b = Begin(dat);
        const DWORD took = GetTickCount() - from;
        g_check(!b.started && b.told && b.text == notice::kSaveInUse.english && took >= 900 && took < 5000,
                "svc in use: ... alone for long: about a second, then the campaign menu says so");
    }
    // The file made for the game to read, which is as new as a file can be.
    static std::string s_part;
    s_part = part;
    for (const bool alone : {false, true}) {
        g_beforeOpen = alone ? +[] {
            g_beforeOpen = nullptr;
            g_partHeld = new HeldFor(s_part, 0, 300);
        } : +[] {
            g_beforeOpen = nullptr;
            g_partHeld = new HeldFor(s_part, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 20000);
        };
        g_opens = 0;
        Fresh();
        b = Begin(dat);
        const bool had = g_partHeld && g_partHeld->Has();
        delete std::exchange(g_partHeld, nullptr);
        g_check(had && b.started && !b.told && !g_posted && BuildingUse(12) == 1 && (alone ? g_opens > 1 : g_opens == 1),
                alone ? "svc in use: the file made for the game, that another program has alone for a moment: waited for"
                      : "svc in use: the file made for the game, that another program reads: the mission starts at once");
    }
    // While the game opens it, nobody can take it for writing.
    static HANDLE s_writer;
    s_writer = INVALID_HANDLE_VALUE;
    static std::string s_dat;
    s_dat = dat;
    DeleteFileA(svc.c_str());
    GameSave(dat.c_str());
    g_beforeOpen = [] {
        g_beforeOpen = nullptr;
        s_writer = CreateFileA(s_dat.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    };
    b = Begin(dat);
    const bool kept = s_writer == INVALID_HANDLE_VALUE;
    if (!kept) {
        CloseHandle(s_writer);
    }
    g_check(b.started && kept, "svc in use: from the check until the game has it open, no other program writes it");
    const HANDLE after = CreateFileA(dat.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    g_check(after != INVALID_HANDLE_VALUE, "svc in use: ... and afterwards it is not held by us");
    CloseHandle(after);
    g_linkedPath = nullptr;
    clear();
}

// The only good backup stays when what is there under the name is damaged.
void GoodBackupStays()
{
    const std::string stem = std::string(kDir) + "Bronzec06", dat = stem + ".dat", svc = stem + ".svc";
    auto clear = [&] {
        for (const char *t : {".dat", ".dat.bak", ".dat.bad", ".svc", ".svc.bak", ".svc.bad"}) {
            DeleteFileA((stem + t).c_str());
        }
    };
    clear();
    MakeLarger();
    Save(dat, kLinked);
    const Bytes good = Get(svc);
    Bytes bad = good;
    bad[bad.size() / 2] ^= 1;
    Put(svc + ".bak", good);
    Put(svc, bad);
    MakeLarger();
    rp::SetFailForTest(rp::Step::Replace);
    Save(dat, kLinked);
    rp::SetFailForTest(rp::Step::None);
    g_check(Get(svc + ".bak") == good && Get(svc + ".bad") == bad && !rp::Exists(svc),
            "svc not kept, the one there damaged: the good .bak stays, the damaged one beside it");
    Put(svc, bad);
    MakeLarger();
    BuildingUse(15) = 1;
    int r = Save(dat, kLinked);
    const Bytes next = Get(svc);
    g_check(r == 0 && Get(svc + ".bak") == good && next != bad && next != good,
            "svc kept over a damaged one: the good .bak stays");
    bool stays = true;
    for (const auto &s : SpoiltStarts(good)) {
        Put(svc, s.second);
        MakeLarger();
        r = Save(dat, kLinked);
        stays = stays && r == 0 && Get(svc + ".bak") == good && Get(svc) != s.second && !Get(svc).empty();
    }
    g_check(stays, "svc kept over one whose start is spoilt: the good .bak stays");
    Put(svc, next);
    MakeLarger();
    r = Save(dat, kLinked);
    g_check(r == 0 && Get(svc + ".bak") == next, "svc kept over a good one: that one is the .bak");
    Fresh();
    GameSave(dat.c_str());
    const Bytes games = Get(dat);
    Bytes cut(games.begin(), games.begin() + static_cast<long>(games.size() / 2));
    Put(dat + ".bak", games);
    Put(dat, cut);
    save_svx::ReadingOffForTest();
    r = Save(dat, kLinked);
    g_check(r == 0 && Get(dat + ".bak") == games && Get(dat + ".bad") == cut,
            "svc, our writer off, a cut .dat there: the good .bak stays");
    Bytes spoilt = games; // in the middle of the first block, its lengths and first bytes right
    uint32_t packed = 0;
    std::memcpy(&packed, games.data() + 8, 4);
    for (size_t i = 0; i < 8 && packed > 32; ++i) {
        spoilt[16 + packed / 2 + i] ^= 0xff;
    }
    Put(dat, spoilt);
    r = Save(dat, kLinked);
    g_check(r == 0 && spoilt != games && Get(dat + ".bak") == games && Get(dat + ".bad") == spoilt,
            "svc, our writer off, a .dat there that does not unpack: the good .bak stays");
    const HANDLE held = CreateFileA((dat + ".bak").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    const Bytes before = Get(dat);
    r = Save(dat, kLinked);
    CloseHandle(held);
    g_check(r == 0 && Get(dat + ".bak") == games && Get(dat + ".bad") == before,
            "svc, our writer off, the .bak open in another program: the city is kept, the one there as .bad");
    save_svx::SetForTest(true, true, true);
    clear();
}

// Whether a city that is not kept is told: only when a later mission of the campaign goes on with it.
void LaterMissions()
{
    struct Campaign {
        const char *what;
        const char *own, *named, *from; // one character a mission
        int last;
        const char *used; // the missions whose city a later one goes on with
    } campaigns[] = {
        {"Xia (the missions after the last left with old bytes)", "1000100000", "1000100000", "0012444000", 5, "111010"},
        {"Shang (a mission with a map's byte but no name)", "1111110000", "1101110000", "0103454477", 6, "1000100"},
        {"Sui and Tang (past other maps)", "1111110100", "1111110100", "0123450777", 7, "10000000"},
        {"Zhou (a map each)", "1111111000", "1111111000", "0123456000", 6, "0000000"},
    };
    constexpr DWORD kRecords = 0x9d0c30, kMaps = 0xa4db84, kOwn = 0xa4e5ac, kFrom = 0xa4e5c0, kIndex = 0x10de118;
    const auto at = [](DWORD a) { return static_cast<BYTE *>(CodeAt(a)); };
    const std::string dat = std::string(kDir) + "Bronzec07.dat", svc = std::string(kDir) + "Bronzec07.svc";
    const Bytes there = {1, 2, 3}, games = {4, 5};
    bool asked = true; // what is there is put aside exactly when the player is told; never a word of starting again
    auto told = [&](int mission) {
        *at(kIndex) = static_cast<BYTE>(mission);
        Put(svc, there);
        Put(dat, games);
        MakeLarger();
        rp::SetFailForTest(rp::Step::Create);
        Save(dat, kLinked);
        rp::SetFailForTest(rp::Step::None);
        bool restart = true;
        const bool t = save_svx::TakeCityNotKept(&restart);
        asked = asked && !restart &&
                (t ? !rp::Exists(svc) && !rp::Exists(dat) && Get(svc + ".bak") == there && Get(dat + ".bak") == games
                   : Get(svc) == there && Get(dat) == games && !rp::Exists(svc + ".bak") && !rp::Exists(dat + ".bak"));
        for (const std::string &f : {svc, dat, svc + ".bak", dat + ".bak"}) {
            DeleteFileA(f.c_str());
        }
        return t;
    };
    for (const Campaign &c : campaigns) {
        for (int k = 0; k < 10; ++k) {
            const int number = k + 1, kind = k == c.last ? 3 : 1;
            std::memcpy(at(kRecords) + 0x164 * k + 0xc, &number, 4);
            std::memcpy(at(kRecords) + 0x164 * k + 0x54, &kind, 4);
            at(kMaps)[260 * k] = c.named[k] == '1' ? 'A' : 0;
            at(kOwn)[k] = c.own[k] - '0';
            at(kFrom)[k] = c.from[k] - '0';
        }
        std::string used;
        for (int k = 0; k <= c.last; ++k) {
            used += told(k) ? '1' : '0';
        }
        g_check(used == c.used, (std::string("svc not kept: told only when a later mission needs it: ") + c.what).c_str());
    }
    at(kRecords)[0x164 * 4 + 0xc] = 9;
    const bool unknown = told(6);
    std::memset(at(kRecords), 0, 0x164 * 10);
    std::memset(at(kMaps), 0, 260 * 10);
    std::memset(at(kOwn), 0, 10);
    std::memset(at(kFrom), 0, 10);
    *at(kIndex) = 0;
    g_check(unknown, "svc not kept: a campaign's record that is not as known: told");
    g_check(asked, "svc not kept: the city that is there stays when only this mission, played again, starts with it");
}

// The same city written by the game itself: our writer is off after a fault.
void LinkedByTheGame()
{
    const std::string stem = std::string(kDir) + "Bronzec05", dat = stem + ".dat", svc = stem + ".svc";
    MakeLarger();
    Save(dat, kLinked);
    const Bytes ours = Get(svc), earlier = {1, 2, 3};
    Put(dat, earlier);
    save_svx::ReadingOffForTest();
    Fresh();
    BuildingUse(14) = 1;
    int r = Save(dat, kLinked);
    std::string why;
    size_t end = 0;
    const Bytes games = Get(dat);
    g_check(r == 0 && g_saved == dat + ".part" && save_svx::ContainerEnd(games.data(), games.size(), &end, &why) &&
                Get(dat + ".bak") == earlier && Get(svc + ".bak") == ours && !rp::Exists(svc) && g_warningsWhile == 0 &&
                g_shown == 1 && *kWarnings == 1 && !g_posted && !rp::Exists(dat + ".part"),
            "svc, our writer off: the game's own .dat, written beside; both earlier ones kept as .bak; \"Game saved\" then");
    BuildingUse(14) = 0;
    Begun b = Begin(dat);
    g_check(b.started && g_opened == dat && BuildingUse(14) == 1, "svc, our writer off: ... which the later mission reads");
    for (const Fail f : {Fail::WriteFile, Fail::Flush, Fail::BadBlock, Fail::Open}) {
        Put(dat, games);
        g_thrown = 0;
        g_failAt = f;
        r = Save(dat, kLinked);
        g_failAt = Fail::None;
        b = Begin(dat);
        g_check(r == 1 && g_thrown == 0 && Get(dat + ".bak") == games && !rp::Exists(dat + ".part") && g_shown == 0 &&
                    *kWarnings == 1 && !b.started && b.told && !b.text,
                "svc, our writer off, the game's writing fails: no half file, the one there as .bak, not read later");
    }
    g_failAt = Fail::WriteFile;
    r = Save(dat, kLinked);
    g_failAt = Fail::None;
    g_check(r == 1 && !g_posted && save_svx::TakeCityNotKept(),
            "svc, our writer off, the game's writing fails: the player told in a box");
    Put(dat, games);
    const HANDLE held = CreateFileA(dat.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    r = Save(dat, kLinked);
    b = Begin(dat);
    CloseHandle(held);
    g_check(r == 1 && g_posted == nullptr && Get(dat) == games && !rp::Exists(dat + ".part") && !b.started && b.told,
            "svc, our writer off, the one there is held by another program: it stays, and is not read later");
    b = Begin(dat);
    g_check(!b.started && !rp::Exists(dat) && Get(dat + ".bak") == games, "svc, our writer off: ... renamed once it is free");
    Put(dat, games);
    Put(svc, ours);
    b = Begin(dat);
    g_check(!b.started && b.told && b.text == notice::kSaveRestart.english && g_opened.empty(),
            "svc, our reader off, ours the newer of the two: refused, not the older one in its place");
    DeleteFileA(svc.c_str());
    MakeLarger();
    r = Save(dat, kLinked);
    bool restart = false;
    g_check(r == 1 && g_saves == 0 && !g_posted && save_svx::TakeCityNotKept(&restart) && restart && !rp::Exists(dat) &&
                !rp::Exists(svc),
            "svc, our writer off: a city past the game's counts: not written, told, and to start the game again");
    g_thrown = 0;
    g_throw(13, 112, "x");
    g_check(g_thrown == 1, "svc, our writer off: a file exception after it is thrown as in the game");
    save_svx::SetForTest(true, true, true);
    for (const char *t : {".dat", ".dat.bak", ".svc", ".svc.bak", ".svc.old"}) {
        DeleteFileA((stem + t).c_str());
    }
    g_linkedPath = nullptr;
}

int __cdecl IsThere(const char *path)
{
    return rp::Exists(path) ? 1 : 0;
}

// A hook that reading ours needs could not be installed (nothing else of this start is run here).
void HookMissing()
{
    constexpr DWORD kExistsCall = 0x401a58, kExists = 0x52a3a0;
    BYTE calls[6][6], exists[8];
    const DWORD at[6] = {0x401a58, 0x401b09, 0x42f456, 0x5166a3, 0x474fbb, 0x474fd8};
    for (int i = 0; i < 6; ++i) {
        std::memcpy(calls[i], CodeAt(at[i]), 6);
    }
    std::memcpy(exists, CodeAt(kExists), sizeof(exists));
    Fresh();
    Save(kSav, kAuto);
    save_svx::SetForTest(false, true, true);
    g_check(!save_svx::Lists(), "svx, not attached: the save window lists none of ours");
    save_svx::SetForTest(true, true, true);
    const bool all = save_svx::PatchLooks(false);
    Place(kExists, reinterpret_cast<const void *>(&IsThere));
    DWORD rel = 0;
    std::memcpy(&rel, static_cast<BYTE *>(CodeAt(kExistsCall)) + 1, 4);
    const auto looks = reinterpret_cast<int(__cdecl *)(const char *)>(reinterpret_cast<DWORD>(CodeAt(kExistsCall)) + 5 +
                                                                     rel);
    g_check(!all && save_svx::Lists() && !save_svx::Reading(), "svx, a hook missing: ours are listed though not read");
    g_check(rp::Exists(kSvx) && !rp::Exists(kSav) && looks(kSav.c_str()) == 1,
            "svx, a hook missing: the game's look for the chosen file finds ours, so that the load is asked for");
    save_svx::ChooseFile(kSvx);
    BuildingUse(77) = 0x5a;
    const int r = Load(kSav);
    g_check(r == 1 && g_loads == 0 && BuildingUse(77) == 0x5a && g_posted == notice::kSaveRestart.english,
            "svx, a hook missing: ... and is refused: start the game again; the city as it was");
    for (int i = 0; i < 6; ++i) {
        Code(at[i], calls[i], 6);
    }
    Code(kExists, exists, sizeof(exists));
    save_svx::SetForTest(true, true, true);
    DeleteFileA(kSvx.c_str());
}

// Files whose own names the game cannot have: it knows each by a name that stands for it. Beside the one that is read and
// written there is another whose name differs in one letter; it keeps its bytes.
void OtherNames()
{
    namespace fn = core::save::file_names;
    const std::string dir = kDir;
    const std::wstring at = fn::FromAnsi(dir), own = L"\u0e01\U0001f3db", second = L"\u0e02\U0001f3db";
    const std::string in = fn::StandIn(dir, own), sav = dir + in + ".sav", larger = dir + in + ".svx",
                      beside = dir + fn::StandIn(dir, second) + ".sav";
    auto there = [&](const std::wstring &name) { return GetFileAttributesW((at + name).c_str()) != INVALID_FILE_ATTRIBUTES; };
    auto copyGone = [&] { return !rp::Exists(sav + ".part") && !rp::Exists(sav + ".part.tmp"); };
    Put(beside, {8, 8, 8});
    g_check(!in.empty() && there(second + L".sav") && save_svx::StandIns(), "names: a file the game cannot name beside another");

    Fresh();
    BuildingUse(10) = 1;
    Put(sav, {1, 2, 3});
    int r = Save(sav, kPlayer);
    g_check(r == 0 && there(own + L".svx") && !there(own + L".sav") && !there(fn::FromAnsi(in) + L".svx") &&
                !there(fn::FromAnsi(in) + L".sav") && NoLeftovers(dir + in) && Get(beside) == Bytes({8, 8, 8}),
            "names: saved: the .svx has the file's own name, its .sav goes, the other file stays");
    BuildingUse(10) = 0;
    r = Load(sav);
    g_check(r == 0 && g_loaded == larger + ".part" && BuildingUse(10) == 1 && NoLeftovers(dir + in), "names: the .svx read back");
    DeleteFileW((at + own + L".svx").c_str());

    // The game's own .sav: a copy for the game.
    GameSave((dir + "own.sav").c_str());
    const Bytes games = Get(dir + "own.sav");
    DeleteFileA((dir + "own.sav").c_str());
    Put(sav, games);
    BuildingUse(10) = 0;
    r = Load(sav);
    g_check(r == 0 && g_loaded == sav + ".part" && BuildingUse(10) == 1 && copyGone() && Get(sav) == games && there(own + L".sav"),
            "names: a .sav read by the game from a copy, which is gone after it; the file as it was");
    Put(sav, Bytes(games.begin(), games.end() - 40));
    BuildingUse(77) = 0x5a;
    r = Load(sav);
    g_check(r == 1 && g_loads == 0 && BuildingUse(77) == 0x5a && copyGone() && g_posted == notice::kSaveDamaged.english,
            "names: ... cut short: refused as damaged, no copy left");
    Put(sav, games);
    // An error in the game ended a load: its copy goes with the next one.
    const char *given = save_svx::BeginLoad(sav.c_str());
    const bool copied = given && given == sav + ".part" && rp::Exists(sav + ".part");
    Put(beside, games);
    r = Load(beside);
    g_check(copied && r == 0 && g_loaded == beside + ".part" && copyGone() && !rp::Exists(beside + ".part") && Get(sav) == games,
            "names: a load that never ended: its copy goes with the next load");
    for (rp::Step step : {rp::Step::Create, rp::Step::ReadBack, rp::Step::Replace}) {
        BuildingUse(77) = 0x5a;
        rp::SetFailForTest(step);
        r = Load(sav);
        rp::SetFailForTest(rp::Step::None);
        const std::string what = std::string("names: the copy fails at ") + rp::StepName(step) + ": not read, the city as it was, told";
        g_check(r == 1 && g_loads == 0 && BuildingUse(77) == 0x5a && copyGone() && g_posted == notice::kSaveDiskFull.english,
                what.c_str());
    }
    {
        const HANDLE held = CreateFileW((at + own + L".sav").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        r = Load(sav);
        CloseHandle(held);
        g_check(r == 1 && g_loads == 0 && g_posted == notice::kSaveInUse.english, "names: ... open in another program: told so");
    }

    // A file that has the name for the game as its own, come since: neither is read, nor given to the game.
    Put(dir + "own.sav", games);
    MoveFileA((dir + "own.sav").c_str(), sav.c_str());
    r = Load(sav);
    g_check(there(fn::FromAnsi(in) + L".sav") && r == 1 && g_loads == 0 && g_posted == notice::kSaveRestart.english,
            "names: a file has it as its own name since: not read, the game is not given it");
    save_svx::ReadingOffForTest();
    r = Load(sav);
    g_check(r == 1 && g_loads == 0 && g_posted == notice::kSaveRestart.english, "names: ... nor with our reader off");
    save_svx::SetForTest(true, true, true);
    DeleteFileA(sav.c_str());

    save_svx::SaveHookMissingForTest();
    g_check(!save_svx::StandIns(), "names: the game's save does not come to us: none are given");
    save_svx::SetForTest(true, true, true);

    // Where the game would write or read the file itself: not under a name of ours.
    Fresh();
    Set<int>(kMulti, 1);
    r = Save(sav, kPlayer);
    g_check(!save_svx::StandIns() && r == 1 && g_saves == 0 && g_posted == notice::kGameNotSaved.english && Get(sav) == games &&
                !there(fn::FromAnsi(in) + L".sav"), "names: a multiplayer game: not saved under a name of ours, told so");
    Set<int>(kMulti, 0);
    save_svx::SetForTest(true, true, false);
    g_check(!save_svx::StandIns(), "names: no game is saved in this run: none are given");
    save_svx::SetForTest(true, true, true);
    save_svx::ReadingOffForTest();
    r = Load(sav);
    g_check(!save_svx::StandIns() && r == 1 && g_loads == 0 && g_posted == notice::kSaveRestart.english,
            "names: our reader off: not read, told to restart");
    save_svx::SetForTest(true, true, true);

    // The player deleted: what the game could not delete goes too.
    const std::string folder = dir + "Someone\\";
    CreateDirectoryA(folder.c_str(), nullptr);
    for (const wchar_t *tail : {L".sav", L".svx"}) {
        CloseHandle(CreateFileW((fn::FromAnsi(folder) + own + tail).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
    }
    Put(folder + in + ".sav.part", {1});
    Put(folder + "b.sav.tmp", {1});
    Put(folder + in + ".sav.part.tmp", {1});
    save_svx::RemoveFolderForTest(folder.c_str()); // no player chosen in the list: the game's folder of all of them
    g_check(rp::Exists(folder + "b.sav.tmp") && rp::Exists(folder + in + ".sav.part"),
            "deleting a player, none chosen: the files in the folder of all players stay");
    g_check(save_svx::RemoveFolderForTest((dir + "Someone").c_str()) != 0, "names: deleting a player deletes these files too");
    DeleteFileW((at + own + L".sav").c_str());
    DeleteFileW((at + second + L".sav").c_str());
}

void __cdecl CampaignMenu()
{
    *kAnySaves = 0;
}

std::string g_player;
const char *__cdecl SaveDir()
{
    return g_player.c_str();
}

void Places()
{
    // The campaign menu, and deleting a player.
    const std::string folder = std::string(kDir) + "p\\";
    CreateDirectoryA(folder.c_str(), nullptr);
    g_player = folder;
    Place(0x5a66e0, reinterpret_cast<const void *>(&SaveDir));
    const auto menu = DetourOf<void(__cdecl *)()>(0x516660);
    menu();
    bool ok = *kAnySaves == 0;
    Put(folder + "x.svx.part", {1});
    Put(folder + "Bronzec01.svc", {1});
    menu();
    ok = ok && *kAnySaves == 0;
    Put(folder + "x.svx", {1});
    menu();
    g_check(ok && *kAnySaves == 1, "svx: the campaign menu counts a player's .svx (not a part, not a .svc) as a save");
    save_svx::ReadingOffForTest();
    menu();
    g_check(*kAnySaves == 1, "svx: ... also while ours are not read: a load says why");
    save_svx::SetForTest(true, true, true);
    for (const char *n : {"a.svc.bad", "a.dat.bad", "y.svx.tmp", "Bronzec01.svc.bak", "Bronzec01.dat.bak", "a.svc.tmp", "a.svc.part",
                          "a.svc.old", "a.dat.part"}) {
        Put(folder + n, {1});
    }
    Put(folder + "Bronzec01.dat", {1});
    Put(folder + "mine.txt", {1});
    const BOOL gone = save_svx::RemoveFolderForTest(folder.substr(0, folder.size() - 1).c_str());
    ok = !gone && rp::Exists(folder + "Bronzec01.dat") && rp::Exists(folder + "mine.txt");
    DeleteFileA((folder + "Bronzec01.dat").c_str());
    DeleteFileA((folder + "mine.txt").c_str());
    g_check(ok && RemoveDirectoryA(folder.c_str()),
            "svx: deleting a player deletes every file of ours in the folder, and nothing else");
}

// ---- The game's own CFile::Write, Flush and Close, with Windows' answers made up ----

struct Windows {
    BOOL ok = TRUE;
    DWORD shorter = 0; // WriteFile: this many bytes fewer
    DWORD error = 0;
    int calls = 0;
} g_windows;
BOOL WINAPI FakeWriteFile(HANDLE, const void *, DWORD n, DWORD *wrote, void *)
{
    ++g_windows.calls;
    *wrote = g_windows.ok ? n - g_windows.shorter : 0;
    return g_windows.ok;
}
BOOL WINAPI FakeHandle(HANDLE)
{
    ++g_windows.calls;
    return g_windows.ok;
}
DWORD WINAPI FakeLastError()
{
    return g_windows.error;
}

int __stdcall OsErrorCause(long) // 0x77cbcf
{
    return 13;
}

using FileWrite_fn = void(__fastcall *)(void *, void *, const void *, DWORD);
using File_fn = void(__fastcall *)(void *, void *);
int g_mode = 0;
int __cdecl CFileSave(const char *path)
{
    // As the game's file object: +4 the handle, +0xc its name.
    DWORD file[4] = {0, 0x44, 0, reinterpret_cast<DWORD>("x")};
    Put(path, Container(Bytes(100, 1)));
    char bytes[16] = {};
    if (g_mode == 0) {
        reinterpret_cast<FileWrite_fn>(CodeAt(0x77c2fb))(file, nullptr, bytes, sizeof(bytes));
        reinterpret_cast<FileWrite_fn>(CodeAt(0x77c2fb))(file, nullptr, bytes, sizeof(bytes));
    }
    else if (g_mode == 1) {
        reinterpret_cast<File_fn>(CodeAt(0x77c39e))(file, nullptr);
    }
    else {
        reinterpret_cast<File_fn>(CodeAt(0x77c3bf))(file, nullptr);
        g_windows.calls += file[1] == 0xffffffff ? 0 : 100; // the handle is given up all the same
    }
    return 0;
}

void GamesFile()
{
    // The game's imports as this program's functions: each call's address operand moved to the copy, the slots filled.
    const std::pair<DWORD, void *> slots[] = {{0x7a92ec, reinterpret_cast<void *>(&FakeWriteFile)},
                                              {0x7a92f4, reinterpret_cast<void *>(&FakeHandle)},
                                              {0x7a9270, reinterpret_cast<void *>(&FakeHandle)},
                                              {0x7a9280, reinterpret_cast<void *>(&FakeLastError)}};
    for (const auto &s : slots) {
        DWORD old = 0;
        VirtualProtect(CodeAt(s.first), 4, PAGE_READWRITE, &old);
        std::memcpy(CodeAt(s.first), &s.second, 4);
    }
    for (DWORD call : {0x77c316u, 0x77c323u, 0x77c3a7u, 0x77c3b2u, 0x77c3ceu, 0x77c3f3u}) {
        DWORD slot = 0;
        std::memcpy(&slot, At<const BYTE>(call + 2), 4);
        slot += g_imageShift;
        Code(call + 2, &slot, 4);
    }
    const BYTE ret = 0xc3;
    Code(0x77bdef, &ret, 1);                                          // the name's destructor
    Place(0x77cbcf, reinterpret_cast<const void *>(static_cast<int(__stdcall *)(long)>(&OsErrorCause))); // the error's cause
    Place(0x77cb64, reinterpret_cast<const void *>(g_throw));
    struct Case {
        int mode;
        Windows w;
        int result, calls;
        const char *what;
    } cases[] = {
        {0, {TRUE, 0, 0, 0}, 0, 2, "the game's CFile::Write, every byte written: saved"},
        {0, {FALSE, 0, 112, 0}, 1, 2, "the game's CFile::Write, WriteFile fails: goes on, the next write too; not saved"},
        {0, {TRUE, 4, 0, 0}, 1, 2, "the game's CFile::Write, 4 bytes fewer: goes on; not saved"},
        {1, {FALSE, 0, 1117, 0}, 1, 1, "the game's CFile::Flush fails: goes on; not saved"},
        {2, {FALSE, 0, 6, 0}, 1, 1, "the game's CFile::Close fails: the handle given up, goes on; not saved"},
    };
    for (const Case &c : cases) {
        Fresh();
        g_mode = c.mode;
        g_windows = c.w;
        g_thrown = 0;
        const int r = save_svx::Save(kSav.c_str(), kAuto, &CFileSave);
        g_check(r == c.result && g_windows.calls == c.calls && g_thrown == 0, c.what);
    }
}

void ContainerChecks()
{
    const Bytes good = Container(Bytes(70000, 5));
    size_t end = 0;
    std::string why;
    bool ok = save_svx::ContainerEnd(good.data(), good.size(), &end, &why) && end == good.size();
    auto refused = [&](Bytes b) { return !save_svx::ContainerEnd(b.data(), b.size(), &end, &why); };
    Bytes b = good;
    b.push_back(0);
    ok = ok && refused(b);
    ok = ok && refused(Bytes(good.begin(), good.end() - 1)) && refused(Bytes(good.begin(), good.begin() + 4));
    b = good;
    b[0] ^= 1;
    ok = ok && refused(b);
    b = good;
    b[16] = 0; // the first block's zlib header
    ok = ok && refused(b);
    b = good;
    b[4 + 8] = 1, b[4 + 9] = 0x80; // unpacked 0x8001
    ok = ok && refused(b);
    g_check(ok, "svx: the game's container: walked to its end; a byte more or fewer, no block, a wrong mark, no zlib "
                "header, a block over 32 KB: refused");
}

// The shift test: its city's route items hold 4,000 records in the game's own save, the game's 1,000 in ours.
void SetTime(const std::string &path, DWORD high)
{
    HANDLE f = CreateFileA(path.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    FILETIME t{};
    t.dwHighDateTime = high;
    SetFileTime(f, nullptr, nullptr, &t);
    CloseHandle(f);
}

// The save window's choice between the two files of a name.
void Chosen()
{
    Fresh();
    BuildingUse(10) = 1;
    Save(kSav, kAuto);
    const Bytes ours = Get(kSvx);
    GameSave(kSav.c_str());
    const std::string other = std::string(kDir) + "o.sav", linked = std::string(kDir) + "l.dat";
    GameSave(other.c_str());
    constexpr DWORD kOld = 0x01d00000, kNew = 0x01d10000;
    SetTime(kSvx, kOld);
    SetTime(kSav, kNew);
    save_svx::ChooseFile(kSvx);
    int r = Load(kSav);
    g_check(r == 0 && g_loaded == kSvx + ".part", "svx: chosen: the .svx, though the .sav is newer");
    r = Load(kSav);
    g_check(r == 0 && g_loaded == kSav, "svx: ... for one load: the next one reads the newer again");
    SetTime(kSvx, kNew);
    SetTime(kSav, kOld);
    save_svx::ChooseFile(kSav);
    r = Load(kSav);
    g_check(r == 0 && g_loaded == kSav, "svx: chosen: the .sav, though the .svx is newer");
    save_svx::ChooseFile(kSav);
    r = Load(other);
    const bool otherRead = r == 0 && g_loaded == other;
    r = Load(kSav);
    g_check(otherRead && r == 0 && g_loaded == kSvx + ".part",
            "svx: a choice nothing came of: another name is read as asked, and the choice is gone after it");
    save_svx::ChooseFile(kSav);
    GameSave(linked.c_str());
    char object[16] = {};
    save_svx::OpenLinkedForTest(object, nullptr, linked.c_str(), 0, nullptr);
    r = Load(kSav);
    g_check(r == 0 && g_loaded == kSav, "svx: the city of the last mission read in between: the choice still there");
    // Off after a fault: the chosen .svx is refused, the .sav of its name not read in its place.
    g_failAt = Fail::FaultInside;
    Save(other, kAuto);
    g_failAt = Fail::None;
    *kWarnings = 1;
    SetTime(kSav, kNew);
    SetTime(kSvx, kOld);
    save_svx::ChooseFile(kSvx);
    r = Load(kSav);
    g_check(!save_svx::Reading() && r == 1 && g_loads == 0 && g_posted != nullptr,
            "svx, off after a fault: the .svx chosen: refused, not the .sav of its name read");
    r = Load(kSav);
    g_check(r == 0 && g_loaded == kSav, "svx, off after a fault: ... and the choice is gone");
    SetTime(kSav, kOld);
    SetTime(kSvx, kNew);
    g_posted = nullptr;
    r = Load(kSav);
    g_check(r == 1 && g_loads == 0 && g_posted == notice::kSaveRestart.english,
            "svx, off after a fault: none chosen, ours the newer: refused, not the older .sav read");
    core::options::save_files::Entry e;
    e.size = ours.size();
    e.openable = true;
    save_svx::Classify(kSvx, &e);
    g_check(e.openable && e.note.empty(),
            "svx, off after a fault: the window lists a .svx as before, so that the city can be saved under its name");
    save_svx::SetForTest(true, true, true);
    for (const std::string &f : {kSav, kSvx, other, linked}) {
        DeleteFileA(f.c_str());
    }
}

// Walks that found lists of these lengths.
template <size_t kBuildings, size_t kFigures> bool WalkOf(const Bytes &, save_preview::Walked *out, std::string *)
{
    out->buildingCount = kBuildings;
    out->figureCount = kFigures;
    return false;
}

// What the window says of a file, and what it exports.
void WindowAndExport()
{
    using X = core::options::save_host::Exportable;
    Fresh();
    BuildingUse(10) = 1;
    *kWarnings = 1;
    Save(kSav, kAuto);
    const Bytes small = Get(kSvx);
    GameSave(kSav.c_str());
    const Bytes own = Get(kSav);
    DeleteFileA(kSav.c_str());
    svx::File f;
    std::string why;
    svx::Parse(small.data(), small.size(), kMark, &f, &why);
    const Bytes inside = GameSaveIn(f);
    const svx::Section blocks = svx::Pack(svx::Kind::Blocks, 0, 0, 0, inside.data(), inside.size(), nullptr);
    const Bytes rec(500, 1);
    const svx::Section records = svx::Pack(svx::Kind::Records, 0x10345c0, 500, 1000, rec.data(), rec.size(), nullptr);
    auto header = [](uint32_t flags, uint32_t b, uint32_t g, uint32_t r) {
        svx::Header h;
        h.flags = flags;
        h.highest[0] = b;
        h.highest[1] = g;
        h.highest[2] = r;
        return h;
    };
    auto classified = [&](const Bytes &file) {
        Put(kSvx, file);
        core::options::save_files::Entry e;
        e.size = file.size();
        e.openable = true;
        save_svx::Classify(kSvx, &e);
        g_check(e.openable == e.note.empty(), "svx: listed: a line exactly for a file that cannot be read");
        return e.note;
    };
    Bytes newer = small;
    newer[12] = newer[14] = 9; // the format's version, and the oldest reader's
    const uint32_t crc = svx::Crc32(newer.data(), 52 + 32);
    std::memcpy(&newer[52 + 32], &crc, 4);
    Bytes headerBad = small;
    headerBad[30] ^= 1;
    const Bytes marked = svx::Build(kMark, header(svx::kStaysLarge, 0, 0, 0), {blocks});
    g_check(classified(small).empty() && classified(marked).empty() &&
                classified(svx::Build(kMark, header(svx::kStaysLarge, 15999, 7999, 3999), {blocks})).empty(),
            "svx: listed: a file of this format, also one of a larger city: can be read");
    g_check(classified(headerBad) == notice::kSaveDamaged.english, "svx: listed: a broken header: damaged");
    g_check(classified(newer) == notice::kSaveFromNewerVersion.english, "svx: listed: written by a newer version");
    g_check(classified(svx::Build(kMark, header(svx::kStaysLarge, 16000, 0, 0), {blocks})) == notice::kSaveFromNewerVersion.english &&
                classified(svx::Build(kMark, header(svx::kStaysLarge, 0, 8000, 0), {blocks})) ==
                    notice::kSaveFromNewerVersion.english &&
                classified(svx::Build(kMark, header(svx::kStaysLarge, 0, 0, 4000), {blocks})) ==
                    notice::kSaveFromNewerVersion.english,
            "svx: listed: building 16,000, figure 8,000 or route 4,000: larger than there is room for");
    save_svx::SetForTest(true, false, true);
    g_check(classified(marked) == notice::kSaveNeedsLargerLimits.english &&
                classified(svx::Build(kMark, header(0, 4000, 0, 0), {blocks})) == notice::kSaveNeedsLargerLimits.english &&
                classified(small).empty(),
            "svx: listed without the larger tables: a marked file needs them, the others do not");
    save_svx::SetForTest(true, true, true);

    // The export, each case.
    save_svx::SetWalkForTest(&WalkOf<4000, 2000>);
    auto can = [&](const Bytes &file) {
        Put(kSvx, file);
        Bytes out = {1, 2, 3};
        const X r = save_svx::ExportCheck(kSvx);
        const bool wrote = save_svx::ExportBytes(kSvx, &out, &why);
        g_check(wrote == (r == X::Yes) && (wrote ? out == own : out == Bytes({1, 2, 3})),
                "svx export: the bytes exactly when it can be exported, and then the game's own");
        return r;
    };
    g_check(can(small) == X::Yes, "svx export: a city of the game's size");
    g_check(can(marked) == X::WentPast, "svx export: marked as past the game's counts, though nothing is now: not");
    g_check(can(svx::Build(kMark, header(0, 0, 0, 0), {blocks, records})) == X::WentPast, "svx export: extra routes: not");
    g_check(can(svx::Build(kMark, header(0, 4000, 0, 0), {blocks})) == X::WentPast &&
                can(svx::Build(kMark, header(0, 0, 2000, 0), {blocks})) == X::WentPast &&
                can(svx::Build(kMark, header(0, 0, 0, 1000), {blocks})) == X::WentPast,
            "svx export: building 4,000, figure 2,000 or route 1,000 in use: not");
    g_check(can(svx::Build(kMark, header(0, 3999, 1999, 999), {blocks})) == X::Yes,
            "svx export: building 3,999, figure 1,999 and route 999: can");
    Bytes bad = small;
    bad[bad.size() - 9] ^= 1;
    g_check(can(bad) == X::Damaged && can(Bytes(small.begin(), small.end() - 7)) == X::Damaged,
            "svx export: one byte changed, or the end missing: damaged");
    Bytes cut(inside.begin(), inside.end() - 5);
    g_check(can(svx::Build(kMark, header(0, 0, 0, 0), {svx::Pack(svx::Kind::Blocks, 0, 0, 0, cut.data(), cut.size(),
                                                                  nullptr)})) == X::Damaged,
            "svx export: the game's save in it cut short: damaged");
    g_check(can(svx::Build(kMark, header(0, 0, 0, 0), {blocks, blocks})) == X::Damaged &&
                can(svx::Build(kMark, header(0, 0, 0, 0), {})) == X::Damaged,
            "svx export: two saves of the game in it, or none: damaged");
    g_check(can(own) == X::Damaged, "svx export: a file of the game's own: not one to export");
    // The second look, at the lists' own lengths.
    Put(kSvx, small);
    Bytes out;
    for (save_preview::Walk_fn walk : {&WalkOf<4001, 2000>, &WalkOf<4000, 2001>}) {
        save_svx::SetWalkForTest(walk);
        out.clear();
        g_check(!save_svx::ExportBytes(kSvx, &out, &why) && out.empty() && save_svx::ExportCheck(kSvx) == X::Yes,
                "svx export: a list longer than the game's in a file not marked: no bytes");
    }
    save_svx::SetWalkForTest(nullptr); // the real one, which cannot follow this test's stream
    g_check(save_svx::ExportBytes(kSvx, &out, &why) && out == own, "svx export: lengths that cannot be followed to: written");
    Bytes unpack = inside;
    unpack[4 + 12 + 3] ^= 1; // a stored block's length
    Put(kSvx, svx::Build(kMark, header(0, 0, 0, 0),
                         {svx::Pack(svx::Kind::Blocks, 0, 0, 0, unpack.data(), unpack.size(), nullptr)}));
    out.clear();
    g_check(!save_svx::ExportBytes(kSvx, &out, &why) && out.empty(), "svx export: a block that does not unpack: no bytes");
    DeleteFileA(kSvx.c_str());
}

// The automatic run's check of the export, on the model of the game's saving.
bool g_flip = false;
bool ExportTo(const std::string &path, const std::string &target, std::string *why)
{
    Bytes bytes;
    if (!save_svx::ExportBytes(path, &bytes, why)) {
        return false;
    }
    if (g_flip) {
        bytes[bytes.size() - 1] ^= 1;
    }
    Put(target, bytes);
    return true;
}

void ExportRunChecks()
{
    BYTE dir[5], save[5];
    g_player = "test_save_svx_tmp"; // no '\\' at the end, as the game gives it
    std::memcpy(dir, CodeAt(0x5a66e0), 5);
    std::memcpy(save, CodeAt(0x534880), 5);
    Place(0x5a66e0, reinterpret_cast<const void *>(&SaveDir));
    Place(0x534880, reinterpret_cast<const void *>(DetourOf<save_svx::SaveGame_fn>(0x534880)));
    const std::string stem = std::string(kDir) + "export_check";
    save_svx::ExportRun r;
    char why[200] = "";
    auto run = [&](bool first) {
        Fresh();
        BuildingUse(10) = 1;
        Owner(5) = 9; // a hero's figure that is gone
        *kWarnings = 1;
        g_shown = 0;
        const bool ran = save_svx::ExportCheckRun(&ExportTo, first, &r, why, sizeof(why));
        bool left = !NoLeftovers(stem);
        for (const char *tail : {".sav", ".svx", "_first.sav", "_game.sav"}) {
            left = left || rp::Exists(stem + tail);
        }
        g_check(ran && r.compared && !left && *kWarnings == 1 && g_shown == 1,
                "svx export check: run, nothing left over, \"Game saved\" for the .svx only");
    };
    g_firstSaveChanges = true;
    run(true);
    g_check(r.same && r.differing == 0 && r.firstDiffering > 0,
            "svx export check: a city its first save changes: the export and the game's save after it are the same");
    run(false);
    g_check(!r.same && r.differing > 0 && rp::Exists(stem + "_game_kept.sav"),
            "svx export check: ... without the save before it: different, and the two kept");
    g_firstSaveChanges = false;
    run(false);
    g_check(r.same, "svx export check: a city its first save does not change: the same without it too");
    g_flip = true;
    run(true);
    g_flip = false;
    g_check(!r.same && r.differing == 1, "svx export check: one byte of the export changed: different");
    MakeLarger();
    g_check(!save_svx::ExportCheckRun(&ExportTo, true, &r, why, sizeof(why)) && !r.compared && NoLeftovers(stem),
            "svx export check: a city past the game's counts: the game's own save is refused, nothing compared");
    Set<int>(kMulti, 1);
    g_check(!save_svx::ExportCheckRun(&ExportTo, true, &r, why, sizeof(why)), "svx export check: not in a multiplayer game");
    Set<int>(kMulti, 0);
    DeleteFileA((stem + "_game_kept.sav").c_str());
    DeleteFileA((stem + "_export_kept.sav").c_str());
    Code(0x5a66e0, dir, 5);
    Code(0x534880, save, 5);
}

// file_exists 0x52a3a0. A path of 4 is not looked at: it is not there.
int __cdecl FileExists(const char *path)
{
    return path != reinterpret_cast<const char *>(4) && rp::Exists(path) ? 1 : 0;
}

// The command line's "/sg=<file>".
void StartFile()
{
    const std::string dir = kDir;
    const auto takes = [&](const char *name) { return save_svx::StartTakesForTest((dir + name).c_str()); };
    Place(0x52a3a0, reinterpret_cast<const void *>(&FileExists));
    const char *const names[] = {"s one.svx", "s two.sav", "s both.svx", "s both.sav", "s map.map", "s other.svc", "s.txt"};
    for (const char *name : names) {
        Put(dir + name, {1});
    }
    g_check(takes("s one.svx") && takes("S ONE.SVX") && takes("s one.sav") && takes("S One.SAV"),
            "svx start: a .svx is taken, and the .sav of which only the .svx is there; any case, spaces in the name");
    g_check(takes("s two.sav") && !takes("s two.svx"), "svx start: only the .sav there: it is taken, its .svx is not");
    g_check(takes("s both.sav") && takes("s both.svx"), "svx start: both there: either is taken");
    g_check(!takes("s none.sav") && !takes("s none.svx") && !takes("s map.map") && !takes("s other.svc") &&
                !takes("s other.sav") && !takes("s.txt") && !takes("s one") && !takes("s one.map"),
            "svx start: none there, another kind of file, a name without its extension: not taken");
    save_svx::SetForTest(true, false, true);
    g_check(takes("s one.svx") && takes("s one.sav"), "svx start: the same with the game's own counts");
    save_svx::SetForTest(false, false, true);
    g_check(takes("s two.sav") && takes("s both.sav") && !takes("s one.sav") && !takes("s one.svx") && !takes("s both.svx"),
            "svx start: without our format: the .sav only, as the game");
    save_svx::SetForTest(true, true, true);
    const bool bad = save_svx::StartTakesForTest(reinterpret_cast<const char *>(4));
    g_check(!bad && takes("s two.sav") && !takes("s one.sav") && !takes("s one.svx") && !takes("s both.svx"),
            "svx start: a fault while looking: not taken, and from then on the .sav only, as the game");
    save_svx::SetForTest(true, true, true);
    g_check(takes("s one.sav"), "svx start: ... until the game is started again");
    // Named by its own extension: that file, also when the .sav is newer.
    Fresh();
    Save(kSav, kAuto);
    GameSave(kSav.c_str());
    SetTime(kSvx, 0x01d00000);
    int r = Load(kSvx);
    g_check(r == 0 && g_loaded == kSvx + ".part", "svx start: a .svx named itself is read, not the newer .sav");
    r = Load(kSav);
    g_check(r == 0 && g_loaded == kSav, "svx start: ... the .sav named: the newer of the two");
    DeleteFileA(kSav.c_str());
    for (const char *name : names) {
        DeleteFileA((dir + name).c_str());
    }
}

void Shifted()
{
    auto sizes = [](uint32_t records) {
        for (const auto &p : {std::pair<DWORD, uint32_t>{0x52ffd0, 2}, {0x52ffe1, 500}, {0x5307d0, 2}, {0x5307e1, 500}}) {
            const uint32_t v = records * p.second;
            Code(p.first + 1, &v, 4);
        }
    };
    Fresh();
    lt::ForgetForTest(true);
    lt::SetShiftForTest({4000, 4000, 2000});
    sizes(4000);
    BuildingUse(4100) = 7;
    FigureUse(4001) = 5;
    Path(2100)[0] = 0x31;
    int r = Save(kSav, kAuto);
    svx::File f;
    Bytes file;
    bool ok = r == 0 && Parsed(kSvx, &file, &f) && f.header.flags == svx::kStaysLarge && f.header.highest[2] == 2100 &&
              Size(0x52ffe1) == 2000000 && Size(0x5307e1) == 2000000;
    const Bytes inside = GameSaveIn(f);
    Bytes stream;
    std::string why;
    save_preview::Unpack(inside.data(), inside.size(), &stream, &why);
    ok = ok && stream.size() == 4 + 2 * 4101 + 4 + 2 * 4002 + 2000 + 500000;
    std::memset(Path(0), 0, 4000u * 500);
    BuildingUse(4100) = 0;
    r = Load(kSav);
    g_check(ok && r == 0 && Path(2100)[0] == 0x31 && BuildingUse(4100) == 7 && Size(0x5307d0) == 8000 &&
                Size(0x52ffd0) == 8000,
            "svx, shift test: written and read with the game's route items; the test's 4,000 back after each");
    sizes(1000);
    Fresh();
}

} // namespace

void SaveSvxTests(void (*check)(bool ok, const char *what))
{
    g_check = check;
    CreateDirectoryA(kDir, nullptr);
    rp::SetRecycleForTest(&Recycle);
    int n = 0;
    const Detour *d = save_svx::Detours(&n);
    bool sites = n > 0;
    for (int i = 0; i < n; ++i) {
        sites = sites && MatchesInCopy(*d[i].site);
    }
    g_check(sites, "svx: the hooked places are the exe's");
    const Site *const *all = save_svx::SitesForTest(&n);
    sites = n > 0;
    for (int i = 0; i < n; ++i) {
        const bool same = MatchesInCopy(*all[i]);
        if (!same) {
            std::printf("  not the exe's: %s\n", all[i]->name);
        }
        sites = sites && same;
    }
    g_check(sites, "svx: every other place that is checked or changed is the exe's too");
    lt::SetSerializeForTest(&ListSerialize, &ListSerialize);
    Place(0x547e60, reinterpret_cast<const void *>(&WarningShow));
    Place(0x482600, reinterpret_cast<const void *>(&RecordMake));
    Place(0x447c90, reinterpret_cast<const void *>(&FileOpen));
    // 0x408ac0 returns the exe's own address of its object: here the copy's.
    Place(0x408ac0, reinterpret_cast<const void *>(+[]() -> void * { return At<void>(0x10bc348); }));
    save_svx::Originals o;
    o.saveGame = &GameSave;
    o.serialize = &GameSerialize;
    o.missionBegin = &MissionBegin;
    o.campaignMenu = &CampaignMenu;
    o.throwFile = &GameThrow;
    save_svx::SetOriginalsForTest(o);
    save_svx::SetForTest(true, true, true);
    g_serialize = DetourOf<int(__cdecl *)(void *, int)>(0x52fda0);
    g_throw = DetourOf<void(__stdcall *)(int, long, const char *)>(0x77cb64);
    for (const char *s : {".sav", ".svx"}) {
        DeleteFileA((kStem + s).c_str());
    }
    ContainerChecks();
    Writing();
    Refusals();
    GameOwnInUse();
    GameOwnDamaged();
    Failures();
    Fallback();
    Linked();
    LinkedNotKept();
    LinkedInUse();
    GoodBackupStays();
    LaterMissions();
    LinkedByTheGame();
    HookMissing();
    OtherNames();
    Places();
    Chosen();
    WindowAndExport();
    ExportRunChecks();
    StartFile();
    Shifted();
    GamesFile();
    save_svx::ForgetForTest();
    save_svx::SetForTest(false, false, true);
    for (const char *s : {".sav", ".svx"}) {
        DeleteFileA((kStem + s).c_str());
    }
    g_check(RemoveDirectoryA(kDir) != 0, "svx: no file left behind by any of these");
}
