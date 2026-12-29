// Offline test of games/emperor/replay, open_play and campaign_file (not the game): real saves in both formats and real
// campaign files below the test's own folder, and the real detours on a copy of the game's address range. The game's
// functions are fakes with the original's calling conventions that read and write as it does.
//   test_replay [<the game's folder>]   with it, the player's own campaigns and city maps are looked at too (read only)
#include "games/emperor/autosave.h"
#include "games/emperor/options_text.h"
#include "games/emperor/campaign_file.h"
#include "games/emperor/deterministic.h"
#include "games/emperor/game_load.h"
#include "games/emperor/game_menu.h"
#include "games/emperor/larger_tables.h"
#include "games/emperor/open_play.h"
#include "games/emperor/player_city.h"
#include "games/emperor/replay.h"
#include "games/emperor/save_at.h"
#include "games/emperor/save_preview.h"
#include "games/emperor/save_svx.h"
#include "games/emperor/save_walk.h"
#include "games/emperor/zoom.h"

#include "core/diag/autorun.h"
#include "core/diag/guard.h"
#include "core/log.h"
#include "core/options/menu_text.h"
#include "core/options/replay.h"
#include "core/save/mission_start.h"
#include "core/save/replace.h"
#include "core/save/svx.h"
#include "core/ui/notice.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace cf = emperor::campaign_file;
namespace op = emperor::open_play;
namespace ms = core::save::mission_start;
namespace mt = core::options::menu_text;
namespace nt = core::ui::notice;
namespace rp = core::save::replace;
namespace svx = core::save::svx;
using core::site::At;
using emperor::g_imageShift;
using Bytes = std::vector<unsigned char>;

// What the modules call elsewhere in the DLL.
namespace {
std::vector<std::string> g_messages;
bool g_menuAvailable = true, g_automatic = false, g_messageFaults = false;
core::options::replay::ReplayGame::Check_fn g_check = nullptr;
bool g_ourLoads = false, g_loadAsPlayers = false;
} // namespace

namespace emperor::game_menu {
bool Available()
{
    return g_menuAvailable;
}
bool ShowMessage(const char *title, const core::options::NamedText &text)
{
    if (g_messageFaults) {
        *static_cast<volatile int *>(nullptr) = 1;
    }
    g_messages.push_back(std::string(title) + "|" + text.Whole());
    return true;
}
void SetReplayCheck(core::options::replay::ReplayGame::Check_fn check)
{
    g_check = check;
}
} // namespace emperor::game_menu

namespace emperor::player_city {
void OurLoad(bool on)
{
    g_ourLoads = on;
}
void BeforeLoad(DWORD)
{
    g_loadAsPlayers = g_ourLoads;
}
void AfterLoad() {}
} // namespace emperor::player_city

namespace emperor::zoom {
void OnGameLoaded() {}
} // namespace emperor::zoom

namespace emperor::deterministic {
void AfterLoad() {}
void TickLeave() {}
} // namespace emperor::deterministic

namespace emperor::save_at {
void Attach() {}
void BeforeTick() {}
void AfterTick() {}
const char *Text(int, int, const char *text)
{
    return text;
}
} // namespace emperor::save_at

namespace emperor::save_walk {
bool Walk(const std::vector<unsigned char> &, save_preview::Walked *, std::string *)
{
    return false;
}
} // namespace emperor::save_walk

namespace emperor::larger_tables {
Lengths Most(bool larger)
{
    return larger ? Lengths{16000, 8000} : Lengths{4000, 2000};
}
bool PastTheGame()
{
    return false;
}
void MarkPastTheGame() {}
Lengths LengthsToWrite(bool)
{
    return Lengths{4000, 2000};
}
void BeginOurWriting(Lengths) {}
void EndOurWriting() {}
void RouteItemsAsTheGame(bool) {}
int SaveAsTheGame(int(__cdecl *)(const char *), const char *, const core::lang::Str *)
{
    return 1;
}
void NeverSave(const char *) {}
bool SavesNothing()
{
    return false;
}
void TickCheck() {}
} // namespace emperor::larger_tables

namespace core::diag::autorun {
bool Requested()
{
    return g_automatic;
}
} // namespace core::diag::autorun

namespace core::ui::notice {
void Post(const char *, bool) {}
void Post(const core::lang::Str &, bool) {}
} // namespace core::ui::notice

namespace core::options::pause_menu {
bool Reopen()
{
    return true;
}
void AfterConfirm(bool, bool, void (*)(), const char *, const char *) {}
} // namespace core::options::pause_menu

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("  %-100s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

// ---------------------------------------------------------------------------------------------------------------
// The game's memory

constexpr DWORD kImageBase = 0x400000, kImageSize = 0x1b00000;
constexpr DWORD aMission = 0xc5cee4, aCampaignName = 0x10de2ea, aMapName = 0x10ddbc0, aFromMap = 0x10de12c;
constexpr DWORD aKind = 0x8d379c, aCampaign = 0x9d09c0, aRecords = 0x9d0c30, aMaps = 0xa4db84, aOwnMaps = 0xa4e5ac;
constexpr DWORD aFrom = 0xa4e5c0, aInFolder = 0xa3806c, aScreen = 0x10de045, aSidebar = 0x115f5a0, aRedraw = 0x10de036;
constexpr DWORD aEditor = 0x88ec38, aBuildTool = 0x88ebdc, aRequest = 0x13125ec, aMulti = 0x10bc348 + 0x10;
constexpr DWORD aOpen = 0x12a7c18, aTutorialNumber = 0x875aa4, aTutorialGroup = 0x1e52218;
const char kFolder[] = "Save\\Someone\\";
const char kReplay[] = "Save\\Someone\\autosave_replay";
const char kXia[] = "1 Xia";

void Put32(Bytes &v, std::size_t at, unsigned x)
{
    std::memcpy(v.data() + at, &x, 4);
}

void Add32(Bytes &v, unsigned x)
{
    v.resize(v.size() + 4);
    Put32(v, v.size() - 4, x);
}

Bytes Get(const std::string &path)
{
    Bytes v;
    std::string why;
    rp::ReadAll(path, 1 << 28, &v, &why);
    return v;
}

void Put(const std::string &path, const Bytes &bytes)
{
    std::string why;
    if (!rp::Write(path, bytes, false, &why)) {
        std::printf("cannot write %s: %s\n", path.c_str(), why.c_str());
        std::exit(3);
    }
}

bool Exists(const std::string &path)
{
    return rp::Exists(path);
}

// The files of a folder of the test's go before the next case.
void Empty(const std::string &folder)
{
    WIN32_FIND_DATAA d;
    const HANDLE h = FindFirstFileA((folder + "*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            DeleteFileA((folder + d.cFileName).c_str());
        }
    } while (FindNextFileA(h, &d));
    FindClose(h);
}

int Files(const std::string &pattern)
{
    WIN32_FIND_DATAA d;
    const HANDLE h = FindFirstFileA(pattern.c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    int n = 1;
    while (FindNextFileA(h, &d)) {
        ++n;
    }
    FindClose(h);
    return n;
}

// The file's time, seconds from now.
void SetTime(const std::string &path, int seconds)
{
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER t{};
    t.LowPart = now.dwLowDateTime;
    t.HighPart = now.dwHighDateTime;
    t.QuadPart += static_cast<LONGLONG>(seconds) * 10000000;
    const FILETIME ft{t.LowPart, t.HighPart};
    const HANDLE h = CreateFileA(path.c_str(), FILE_WRITE_ATTRIBUTES, 7, nullptr, OPEN_EXISTING, 0, nullptr);
    SetFileTime(h, nullptr, nullptr, &ft);
    CloseHandle(h);
}

// One zlib stream with one stored block, and the game's container around a stream.
Bytes Zlib(const unsigned char *p, std::size_t n)
{
    Bytes z = {0x78, 0x01, 1, static_cast<unsigned char>(n), static_cast<unsigned char>(n >> 8),
               static_cast<unsigned char>(~n), static_cast<unsigned char>(~n >> 8)};
    z.insert(z.end(), p, p + n);
    std::uint32_t a = 1, b = 0;
    for (std::size_t i = 0; i < n; ++i) {
        a = (a + p[i]) % 65521;
        b = (b + a) % 65521;
    }
    for (const std::uint32_t v : {b >> 8, b, a >> 8, a}) {
        z.push_back(static_cast<unsigned char>(v));
    }
    return z;
}

void AddBlocks(Bytes *f, const Bytes &stream)
{
    for (std::size_t at = 0; at < stream.size(); at += 0x8000) {
        const std::size_t n = stream.size() - at < 0x8000 ? stream.size() - at : 0x8000;
        const Bytes z = Zlib(&stream[at], n);
        Add32(*f, 0xabcdefff);
        Add32(*f, static_cast<unsigned>(z.size()));
        Add32(*f, static_cast<unsigned>(n));
        f->insert(f->end(), z.begin(), z.end());
    }
}

Bytes Container(const Bytes &stream)
{
    Bytes f;
    Add32(f, 0xfedcbaaa);
    AddBlocks(&f, stream);
    return f;
}

// ---------------------------------------------------------------------------------------------------------------
// Campaigns: ten missions, the first with a map of its own, the 2nd and the 3rd going on with its city, the 4th with a
// map, the 5th and the last (the 6th) going on with the 4th's.

struct One {
    int next = 0, opening = 0;
    std::string title;
};

struct Campaign {
    One missions[10];
    int last = 5;
    bool saysInFolder = false;
    std::size_t recordsAt = 0x468;
    bool mapMissing = false; // the 4th's

    explicit Campaign(const std::string &titles = "Mission ")
    {
        for (int k = 0; k < 10; ++k) {
            missions[k].next = k == 5 ? 3 : 1;
            missions[k].opening = k == 0 || k == 3 ? 0 : 2;
            missions[k].title = titles + std::to_string(k + 1);
        }
    }
};

Bytes Record(int number, const One &m, const std::string &title)
{
    Bytes r(cf::kMissionSize, 0);
    Put32(r, 0xc, static_cast<unsigned>(number));
    Put32(r, 0x54, static_cast<unsigned>(m.next));
    Put32(r, 0x58, static_cast<unsigned>(m.opening));
    std::memcpy(&r[0x5d], title.c_str(), title.size() + 1);
    return r;
}

Bytes Pak(const Campaign &c)
{
    Bytes s(0x2000, 0);
    s[0] = 0x10;
    s[0x12] = c.saysInFolder ? 1 : 0;
    Put32(s, 0x13, 1);
    for (int k = 0; k < 10; ++k) {
        const Bytes r = Record(k + 1, c.missions[k], c.missions[k].title);
        std::memcpy(&s[c.recordsAt + static_cast<std::size_t>(k) * cf::kMissionSize], r.data(), r.size());
    }
    Bytes f = Container(s);
    const std::size_t one = f.size();
    AddBlocks(&f, Bytes(100, 2));
    std::size_t begins[10];
    for (int k = 0; k < 10; ++k) {
        begins[k] = f.size();
        if (c.missions[k].opening == 0 && k <= c.last && !(c.mapMissing && k == 3)) {
            AddBlocks(&f, Bytes(500, static_cast<unsigned char>(k + 3)));
        }
    }
    Add32(f, 0xaaabcdef);
    Add32(f, 0x3c);
    Add32(f, static_cast<unsigned>(one));
    for (int k = 0; k < 10; ++k) {
        // What stands past the last mission's is left over from another file.
        Add32(f, k <= c.last ? static_cast<unsigned>(begins[k]) : 0x7fffff00u);
    }
    Add32(f, static_cast<unsigned>(c.last + 1));
    Add32(f, 0xaaabcdef);
    Add32(f, 4);
    Add32(f, 0xaaaabbcc);
    return f;
}

void PutPak(const std::string &name, const Campaign &c)
{
    Put("Campaigns\\" + name + ".pak", Pak(c));
}

void PutPakInFolder(const std::string &name, const Campaign &c)
{
    CreateDirectoryA(("Campaigns\\" + name).c_str(), nullptr);
    Put("Campaigns\\" + name + "\\" + name + ".pak", Pak(c));
}

// The campaign's record in memory, as the game has it after it read the file.
void RecordInMemory(const Campaign &c)
{
    for (int k = 0; k < 10; ++k) {
        const Bytes r = Record(k + 1, c.missions[k], c.missions[k].title);
        std::memcpy(At<unsigned char>(aRecords) + static_cast<std::size_t>(k) * cf::kMissionSize, r.data(), r.size());
        At<unsigned char>(aOwnMaps)[k] = c.missions[k].opening == 0;
        At<unsigned char>(aFrom)[k] = static_cast<unsigned char>(k == 0 ? 0 : k == 2 ? 0 : k - 1); // the 3rd: the 1st's
        std::strcpy(At<char>(aMaps + static_cast<DWORD>(k) * 260),
                    c.missions[k].opening == 0 ? ("City" + std::to_string(k + 1)).c_str() : "");
    }
    *At<unsigned char>(aInFolder) = c.saysInFolder ? 1 : 0;
}

// ---------------------------------------------------------------------------------------------------------------
// Saves

struct City {
    std::string campaign = kXia;
    int number = 1, opening = 0;
    unsigned char mark = 0; // tells two saves of the same mission apart
};

City Mission(int number, unsigned char mark = 0)
{
    City c;
    c.number = number;
    c.opening = number == 1 || number == 4 ? 0 : 2;
    c.mark = mark;
    return c;
}

Bytes RecordOf(const City &c)
{
    One m;
    m.next = 1;
    m.opening = c.opening;
    return Record(c.number, m, c.campaign);
}

void InMemory(const City &c)
{
    const Bytes r = RecordOf(c);
    std::memcpy(At<unsigned char>(aMission), r.data(), r.size());
    std::strcpy(At<char>(aCampaignName), c.campaign.c_str());
    *At<unsigned char>(aMission + 0x160) = c.mark;
}

// The stream's end as in a save: the mission's record stands at a fixed distance from it.
constexpr std::size_t kEnd = 40942 + 2383192, kRecordAt = 0x3fb;

Bytes Stream(const City &c)
{
    Bytes s(5000 + kEnd, 0);
    s[0] = 0x13; // the version
    const Bytes r = RecordOf(c);
    std::memcpy(&s[5000 + kRecordAt], r.data(), r.size());
    s[5000 + kRecordAt + 0x160] = c.mark;
    return s;
}

Bytes GameSave(const City &c)
{
    return Container(Stream(c));
}

Bytes Ours(const City &c, unsigned flags = 0, unsigned highest = 0)
{
    const Bytes save = GameSave(c);
    svx::Header h;
    h.flags = flags;
    h.highest[0] = highest;
    std::vector<svx::Section> s;
    s.push_back(svx::Pack(svx::Kind::Blocks, 0, 0, 0, save.data(), save.size(), nullptr));
    return svx::Build("YONGLE  ", h, s);
}

// ---------------------------------------------------------------------------------------------------------------
// The game's functions

void Thunk(DWORD address, const void *target, BYTE op = 0xe9)
{
    BYTE *p = At<BYTE>(address);
    p[0] = op;
    const DWORD rel = reinterpret_cast<DWORD>(target) - reinterpret_cast<DWORD>(p + 5);
    std::memcpy(p + 1, &rel, 4);
}

template <typename F> F DetourIn(const emperor::Detour *(*list)(int *), DWORD address)
{
    int n = 0;
    const emperor::Detour *d = list(&n);
    for (int i = 0; i < n; ++i) {
        if (d[i].site->address == address) {
            return reinterpret_cast<F>(d[i].detour);
        }
    }
    std::printf("no detour at 0x%lx\n", static_cast<unsigned long>(address));
    std::exit(3);
}

using Void_fn = void(__cdecl *)();
using Bool_fn = bool(__cdecl *)();

std::string g_order; // what was called, a letter each
int g_loads = 0, g_replays = 0, g_availables = 0, g_reloads = 0, g_reloadWith = -1, g_saves = 0, g_ticks = 0;
bool g_mapThere = true, g_folderFaults = false, g_reloadFaults = false, g_loadPartFails = false, g_cityFileNone = false;
bool g_saveOnTick = true, g_loadOpenFails = false;
std::string g_loaded;
const Campaign *g_onDisk = nullptr; // what the reload reads
City g_savedCity;                   // the city as the last autosave had it
int g_savedPlace = 0;

using Serialize_fn = int(__cdecl *)(void *, int);
int __cdecl FakeSerialize(void *, int)
{
    return 1;
}

// save_game_load, past our hook.
int __cdecl FakeLoad(const char *path, int flag)
{
    ++g_loads;
    g_order += 'L';
    g_loaded = path;
    std::memset(At<unsigned char>(aMission), 0, cf::kMissionSize); // the city is cleared first
    if (g_loadOpenFails) {
        return 1;
    }
    const Bytes f = Get(path);
    Bytes s;
    std::string why;
    if (flag != 1 || !emperor::save_preview::Unpack(f.data(), f.size(), &s, &why)) {
        return 1;
    }
    static DWORD archive[8];
    archive[5] = 1; // reading
    DetourIn<Serialize_fn>(&emperor::save_svx::Detours, 0x52fda0)(archive, 0);
    const unsigned char *r = s.data() + s.size() - kEnd + kRecordAt;
    std::memcpy(At<unsigned char>(aMission), r, cf::kMissionSize);
    std::strcpy(At<char>(aCampaignName), cf::ReadMission(r).title.c_str());
    *At<int>(aRequest) = 1; // in every save
    return 0;
}

int __cdecl HookedLoad(const char *path, int flag)
{
    if (g_loadPartFails) {
        rp::SetFailForTest(rp::Step::Create);
    }
    const int r = emperor::game_load::LoadForTest(path, flag, &FakeLoad, true);
    rp::SetFailForTest(rp::Step::None);
    return r;
}

const char *__cdecl FakeSaveDir()
{
    if (g_folderFaults) {
        *static_cast<volatile int *>(nullptr) = 1;
    }
    return "Save\\Someone";
}

// The game's own replay, by the kind of game.
void __cdecl FakeReplay()
{
    ++g_replays;
    g_order += 'R';
    *At<unsigned char>(aScreen) = *At<unsigned char>(aKind) == 1 ? 0x35 : 0x30;
}

bool __cdecl FakeAvailable()
{
    ++g_availables;
    return *At<int>(aFromMap) != 0 && g_mapThere;
}

void __cdecl FakeLostButton()
{
    g_order += 'F'; // the music fades
    DetourIn<Void_fn>(&emperor::replay::Detours, 0x42f500)();
}

void __cdecl FakeReload(int goals)
{
    ++g_reloads;
    g_reloadWith = goals;
    g_order += 'D';
    if (g_reloadFaults) {
        *static_cast<volatile int *>(nullptr) = 1;
    }
    const unsigned char inFolder = *At<unsigned char>(aInFolder);
    const std::string name = At<char>(aCampaignName);
    if (g_onDisk && Exists("Campaigns\\" + (inFolder ? name + "\\" : std::string()) + name + ".pak")) {
        RecordInMemory(*g_onDisk);
    }
}

char g_cityFile[300];
const char *__thiscall FakeCityFile(void *self, int k)
{
    if (self != At<void>(aCampaign) || g_cityFileNone) {
        return nullptr;
    }
    const unsigned char *own = At<unsigned char>(aOwnMaps), *from = At<unsigned char>(aFrom);
    if (k < 0) {
        return nullptr;
    }
    for (int i = 0; i < 2 && !(own[k] && At<char>(aMaps + static_cast<DWORD>(k) * 260)[0]); ++i) {
        k = from[k];
    }
    for (int i = 0; i < 20 && !own[k]; ++i) { // here the name is not looked at any more
        k = from[k];
    }
    if (!own[k]) {
        return nullptr;
    }
    std::snprintf(g_cityFile, sizeof(g_cityFile), "Save\\Someone\\%sc01.dat", At<char>(aMaps + static_cast<DWORD>(k) * 260));
    return g_cityFile;
}

const char *__cdecl FakeMapFolder()
{
    return "maps\\";
}

void *__cdecl FakeMultiState()
{
    return At<void>(0x10bc348);
}

int __thiscall FakeIsMulti(void *state)
{
    return static_cast<int *>(state)[4] != 0;
}

void __thiscall FakeStopSound(void *self, int channel)
{
    g_order += self == At<void>(0x1156bc8) && channel == 0 && *At<int>(aBuildTool) == 0 ? 'Q' : '?';
}

void __thiscall FakeTutorialClear(void *self)
{
    g_order += self == At<void>(0x1e511b8) ? 'T' : '?';
    *At<int>(aTutorialNumber) = -1;
    *At<int>(aTutorialGroup) = -1;
}

// Open Play: a start draws the monuments, the city's place follows from the seed and how many numbers that took.
constexpr int kTable[9] = {76, 77, 78, 79, 80, 81, 82, 93, 92};

struct Started {
    int args[6];
    std::string map;
    int monuments[3];
};
std::vector<Started> g_starts;
int g_menus = 0, g_optionScreens = 0, g_stores = 0;
int g_unreadableFrom = 1000; // the starts from this one on read no map
bool g_oneMapOnly = false;   // ... they read the first of the two
bool g_givesUp = false;      // the start ends with 0
bool g_givesUpLate = false;  // ... after it read both maps
bool g_startFaults = false;
int g_moved = 0; // the maps on disk changed since: every place is another
int g_oldNameSeen = 0;

int Place(int seed, int draws)
{
    return seed % 1000 + 100 * draws + g_moved;
}

void __fastcall FakeStore(void *self, void *)
{
    g_stores += self == At<void>(aOpen);
}

// `call 0x587b10; ret` at one of the game's two calls of it, so that the return address is the game's.
void CallStore(DWORD at)
{
    using Fast_fn = void(__fastcall *)(void *, void *);
    reinterpret_cast<Fast_fn>(at + g_imageShift)(At<void>(aOpen), nullptr);
}

void __thiscall FakeBegin(void *self, int era, int difficulty, int density, int relations, int disasters, int seed,
                          const char *map, int m1, int m2, int m3)
{
    g_order += 'B';
    if (self != At<void>(aOpen)) {
        g_order += '?';
    }
    *At<char>(aOpen + 0xd4) = 0; // before the argument is copied
    std::strcpy(At<char>(aOpen + 0xd4), std::string(map).c_str());
    g_starts.push_back(Started{{era, difficulty, density, relations, disasters, seed}, map, {m1, m2, m3}});
    int *o = At<int>(aOpen);
    o[7] = seed;
    o[9] = era;
    o[10] = difficulty;
    o[11] = density;
    o[12] = relations;
    o[13] = disasters;
    o[8] = 1;
    int slots[3] = {m1, m2, m3}, draws = 0;
    std::uint32_t state = static_cast<std::uint32_t>(seed);
    for (int i = 0; i < 3; ++i) {
        if (slots[i] != -1) {
            continue;
        }
        do {
            state = state * 0x19660d + 0x3c6ef35f;
            slots[i] = kTable[(state >> 4) % (era == 2 ? 9u : 8u)];
            ++draws;
        } while (slots[(i + 1) % 3] == slots[i] || slots[(i + 2) % 3] == slots[i]);
    }
    std::memcpy(At<int>(aOpen + 0x1d8), slots, sizeof(slots));
    *At<int>(aRequest) = 0;
    if (g_givesUp) {
        *At<int>(aOpen + 0x20) = 0;
        return;
    }
    CallStore(0x43ab97); // the other caller: not a map read
    const bool readable = static_cast<int>(g_starts.size()) < g_unreadableFrom;
    if (readable || g_oneMapOnly) {
        CallStore(0x5876f3);
    }
    o[8] = 2;
    if (readable) {
        CallStore(0x5876f3);
        o[14] = 5;
        o[15] = Place(seed, draws);
        for (int i = 0; i < 36; ++i) {
            o[16 + i] = i * draws + g_moved;
        }
    }
    *At<unsigned char>(aKind) = 2;
    *At<unsigned char>(aScreen) = 1;
    if (g_startFaults) {
        *static_cast<volatile int *>(nullptr) = 1;
    }
    *At<int>(aOpen + 0x20) = g_givesUpLate ? 0 : 3; // 3 also when no map was read
    DetourIn<Void_fn>(&emperor::autosave::Detours, 0x535770)();
}

void __cdecl FakeCampaignMenu()
{
    ++g_menus;
    g_order += 'M';
    *At<unsigned char>(aScreen) = 0x30;
    *At<char>(aCampaignName) = 0;
}

void __cdecl FakeOptions()
{
    ++g_optionScreens;
    g_order += 'O';
    *At<unsigned char>(aScreen) = 0x31;
}

const char *__cdecl FakeLang(int group, int index)
{
    static const char *const kNames[] = {"autosave_replay.sav", "autosave_history_1.sav", "autosave_history_2.sav",
                                         "autosave_1.sav", "autosave_2.sav"};
    return group == 53 && index >= 0 && index < 5 ? kNames[index] : "";
}

// sim_after_tick: the start of a mission saved, as our writer would (a campaign's as autosave_replay).
void __cdecl FakeAfterTick()
{
    ++g_ticks;
    if (*At<int>(aEditor) == 1 || *At<int>(aRequest) == 1) {
        return;
    }
    ++g_saves;
    g_order += 'S';
    const bool campaign = *At<unsigned char>(aKind) == 1;
    if (campaign && g_saveOnTick) {
        const cf::Mission m = cf::ReadMission(At<unsigned char>(aMission));
        City c;
        c.campaign = m.title;
        c.number = m.number;
        c.opening = m.opening;
        c.mark = *At<unsigned char>(aMission + 0x160);
        Put(std::string(kFolder) + (*At<int>(aRequest) == 0 ? "autosave_replay.svx" : "autosave_history_1.svx"), Ours(c));
    }
    g_savedPlace = At<int>(aOpen)[15];
    *At<int>(aRequest) = 1;
}

void Setup()
{
    BYTE *block =
        static_cast<BYTE *>(VirtualAlloc(nullptr, kImageSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!block) {
        std::exit(3);
    }
    g_imageShift = reinterpret_cast<DWORD>(block) - kImageBase;
    Thunk(0x534a30, reinterpret_cast<void *>(&HookedLoad));
    Thunk(0x52fda0, reinterpret_cast<void *>(&FakeSerialize));
    Thunk(0x5a66e0, reinterpret_cast<void *>(&FakeSaveDir));
    Thunk(0x42f500, reinterpret_cast<void *>(&FakeReplay));
    Thunk(0x42f3a0, reinterpret_cast<void *>(&FakeAvailable));
    Thunk(0x591e70, reinterpret_cast<void *>(&FakeLostButton));
    Thunk(0x43aeb0, reinterpret_cast<void *>(&FakeReload));
    Thunk(0x43b500, reinterpret_cast<void *>(&FakeCityFile));
    Thunk(0x431550, reinterpret_cast<void *>(&FakeMapFolder));
    Thunk(0x408ac0, reinterpret_cast<void *>(&FakeMultiState));
    Thunk(0x4fae50, reinterpret_cast<void *>(&FakeIsMulti));
    Thunk(0x762de6, reinterpret_cast<void *>(&FakeStopSound));
    Thunk(0x408de0, reinterpret_cast<void *>(&FakeTutorialClear));
    Thunk(0x5869e0, reinterpret_cast<void *>(&FakeBegin));
    Thunk(0x587b10, reinterpret_cast<void *>(&FakeStore));
    Thunk(0x516660, reinterpret_cast<void *>(&FakeCampaignMenu));
    Thunk(0x516a10, reinterpret_cast<void *>(&FakeOptions));
    Thunk(0x535770, reinterpret_cast<void *>(&FakeAfterTick));
    Thunk(0x5278b0, reinterpret_cast<void *>(&FakeLang));
    const void *store = DetourIn<void *>(&emperor::open_play::Detours, 0x587b10);
    for (const DWORD call : {0x43ab97u, 0x5876f3u}) {
        Thunk(call, store, 0xe8);
        *At<BYTE>(call + 5) = 0xc3;
    }
    std::memcpy(At<int>(0x85bfec), kTable, sizeof(kTable));
    static const char *const kEras[] = {"Stone Age", "Bronze Age", "Iron Age", "What stands after them"};
    std::memcpy(At<const char *>(0x85c080), kEras, sizeof(kEras));
}

const Campaign kXiaFile;

// Everything as at the start of a case: the city c on the screen, no saves, its campaign's file there and in memory.
void Fresh(const City &c)
{
    Empty(kFolder);
    Empty("Campaigns\\");
    Empty("Campaigns\\1 Xia\\");
    Empty("Cities\\");
    Empty(".\\");
    PutPak(kXia, kXiaFile);
    RecordInMemory(kXiaFile);
    g_onDisk = &kXiaFile;
    InMemory(c);
    *At<int>(aFromMap) = 0;
    *At<unsigned char>(aKind) = 1;
    *At<unsigned char>(aScreen) = 1;
    *At<int>(aEditor) = 0;
    *At<int>(aRequest) = 1;
    *At<int>(aBuildTool) = 7;
    *At<char>(aSidebar) = 3;
    *At<char>(aRedraw) = 0;
    *At<int>(aTutorialNumber) = 11;
    *At<int>(aTutorialGroup) = 12;
    *At<int>(aMulti) = 0;
    g_messages.clear();
    g_loaded.clear();
    g_order.clear();
    g_starts.clear();
    g_loads = g_replays = g_availables = g_reloads = g_saves = g_ticks = g_menus = g_optionScreens = g_stores = 0;
    g_reloadWith = -1;
    g_loadAsPlayers = false;
    emperor::save_svx::SetForTest(true, true, true);
}

void Replay()
{
    DetourIn<Void_fn>(&emperor::replay::Detours, 0x42f500)();
}

std::string English(const core::lang::Str &s)
{
    return s.english;
}

bool Said(const std::string &text)
{
    return g_messages.size() == 1 && g_messages[0] == English(emperor::options_text::kReplayCant) + "|" + text;
}

const std::string &MissingCity()
{
    static const std::string s = English(emperor::options_text::kReplayMissingCity);
    return s;
}

std::string MissingFile(const char *file, const char *folder)
{
    return core::lang::Format(mt::kReplayMissingFile, file, folder);
}

std::string Damaged(const char *name)
{
    return core::lang::Format(mt::kCampaignDamaged, name);
}

// Nothing of the game was called and the city is as it was.
bool Untouched(const City &c)
{
    return g_order.empty() && *At<unsigned char>(aScreen) == 1 && *At<int>(aBuildTool) == 7 &&
           *At<char>(aSidebar) == 3 && *At<int>(aTutorialNumber) == 11 &&
           cf::ReadMission(At<unsigned char>(aMission)).number == c.number;
}

// The check says yes or the text, writes nothing of the game's and makes no file; then the replay itself.
bool Asked(const std::string &text)
{
    static Bytes before(kImageSize);
    std::memcpy(before.data(), At<unsigned char>(kImageBase), kImageSize);
    const int saves = Files("Save\\Someone\\*"), campaigns = Files("Campaigns\\*");
    const core::options::replay::Answer a = g_check();
    const bool same = std::memcmp(before.data(), At<unsigned char>(kImageBase), kImageSize) == 0 &&
                      saves == Files("Save\\Someone\\*") && campaigns == Files("Campaigns\\*") && g_order.empty() &&
                      g_messages.empty();
    if (!same) {
        std::printf("    the check changed something\n");
    }
    const std::string got = a.Can() ? "" : a.Text().Whole();
    if (got != text) {
        std::printf("    the check says \"%s\"\n", got.c_str());
    }
    return same && got == text;
}

// Said with the check and with the replay itself, which leaves the city alone.
void Refused(const City &c, const std::string &text, const char *what)
{
    const bool asked = Asked(text);
    Replay();
    Check(asked && Said(text) && Untouched(c), what);
}

// ---------------------------------------------------------------------------------------------------------------

void CampaignFiles(const std::string &game)
{
    std::printf("the campaign's file\n");
    Fresh(Mission(1));
    cf::Campaign c = cf::Read(cf::kBase, kXia, false);
    Check(c.state == cf::State::Ok && c.last == 5 && !c.inFolder && c.path == "Campaigns\\1 Xia.pak" &&
              c.missions[0].map && !c.missions[1].map && !c.missions[2].map && c.missions[3].map &&
              c.missions[1].opening == 2 && c.missions[4].number == 5 && c.missions[2].title == "Mission 3" &&
              cf::SameMissions(c, At<unsigned char>(aRecords)),
          "read: the missions, how each begins, which has a map");
    Check(cf::Read(cf::kBase, "2 Shang", false).state == cf::State::Missing &&
              cf::Read(cf::kBase, "", false).state == cf::State::Missing && cf::Exists(cf::kBase, kXia) &&
              !cf::Exists(cf::kBase, "2 Shang") && !cf::Exists(cf::kBase, ""),
          "not there");
    for (const std::size_t at : {std::size_t{0x463}, std::size_t{0x464}}) { // the other versions
        Campaign other;
        other.recordsAt = at;
        PutPak(kXia, other);
        c = cf::Read(cf::kBase, kXia, false);
        Check(c.state == cf::State::Ok && c.missions[3].map, "an older version's");
    }
    const Bytes good = Pak(kXiaFile);
    const auto with = [&](const Bytes &b) {
        Put("Campaigns\\1 Xia.pak", b);
        return cf::Read(cf::kBase, kXia, false).state;
    };
    Check(with(Bytes()) == cf::State::Damaged && with(Bytes(200, 7)) == cf::State::Damaged, "empty; not the game's");
    Check(with(Bytes(good.begin(), good.begin() + 600)) == cf::State::Damaged, "cut in a block");
    Bytes b = good;
    b[16] = 0x77; // the first block's zlib header
    b[18] = 0xff;
    Check(with(b) == cf::State::Damaged, "a block that does not unpack");
    b = good;
    b.resize(b.size() - 68);
    Check(with(b) == cf::State::Damaged, "cut after the last block: the game writes numbers there");
    b.resize(good.size() - 64);
    std::copy(good.end() - 68, good.end() - 64, b.end() - 4);
    Check(with(b) == cf::State::Damaged, "cut after the first of the numbers");
    b.resize(b.size() + 4);
    std::copy(good.end() - 64, good.end() - 60, b.end() - 4);
    Check(with(b) == cf::State::Damaged, "cut after their length");
    // In front of the second of its blocks: whatever stands in what is left, it is not another kind of file.
    std::uint32_t packed = 0;
    std::memcpy(&packed, &good[8], 4);
    Check(with(Bytes(good.begin(), good.begin() + 4 + 12 + packed)) == cf::State::Damaged, "cut between two blocks");
    b = good;
    b.resize(b.size() - 12);
    Check(with(b) == cf::State::Damaged, "a number short");
    b[b.size() - 1] ^= 1;
    b.resize(b.size() + 4, 7);
    Check(with(b) == cf::State::Unknown, "the last of the numbers is another");
    Campaign odd;
    odd.recordsAt = 0x700;
    Check(with(Pak(odd)) == cf::State::Unknown, "the missions somewhere else: not laid out as known");
    odd = Campaign();
    odd.missions[5].next = 1;
    Check(with(Pak(odd)) == cf::State::Unknown, "no last mission: not laid out as known");
    odd = Campaign();
    odd.last = 3;
    odd.missions[3].next = 3;
    Check(with(Pak(odd)) == cf::State::Ok && cf::Read(cf::kBase, kXia, false).last == 3 &&
              cf::Read(cf::kBase, kXia, false).missions[3].map,
          "the last mission has a map of its own, up to the end of the blocks");
    odd = Campaign();
    odd.mapMissing = true;
    Check(with(Pak(odd)) == cf::State::Ok && !cf::Read(cf::kBase, kXia, false).missions[3].map &&
              cf::Read(cf::kBase, kXia, false).missions[0].map,
          "a mission's map is not in it: only that one");

    // The two places.
    Campaign own;
    own.saysInFolder = true;
    PutPak(kXia, own);
    Check(cf::Read(cf::kBase, kXia, false).state == cf::State::Damaged, "it says it is in a folder of its own, and is not");
    PutPakInFolder(kXia, own);
    c = cf::Read(cf::kBase, kXia, false);
    Check(c.state == cf::State::Ok && c.inFolder && c.path == "Campaigns\\1 Xia\\1 Xia.pak",
          "both places: the one that is where it says");
    PutPak(kXia, kXiaFile);
    Check(!cf::Read(cf::kBase, kXia, false).inFolder && cf::Read(cf::kBase, kXia, true).inFolder,
          "both are: the one the game would read");
    PutPakInFolder(kXia, kXiaFile);
    Check(cf::Read(cf::kBase, kXia, true).state == cf::State::Ok && !cf::Read(cf::kBase, kXia, true).inFolder,
          "in the folder, but it says it is not");
    DeleteFileA("Campaigns\\1 Xia.pak");
    Check(cf::Read(cf::kBase, kXia, false).state == cf::State::Damaged, "... and no other");

    // Whose map a mission is played on.
    const auto cityOf = [](int k) {
        return cf::CityOf(At<unsigned char>(aOwnMaps), At<const char[260]>(aMaps), At<unsigned char>(aFrom), k);
    };
    Check(cityOf(0) == 0 && cityOf(1) == 0 && cityOf(2) == 0 && cityOf(3) == 3 && cityOf(4) == 3 && cityOf(5) == 3 &&
              cityOf(-1) == -1 && cityOf(10) == -1,
          "whose city a mission goes on with");
    At<unsigned char>(aOwnMaps)[1] = 1;
    Check(cityOf(1) == 0, "... a map without a name is none");
    At<unsigned char>(aOwnMaps)[1] = 0;
    At<unsigned char>(aFrom)[4] = 5;
    At<unsigned char>(aFrom)[5] = 4;
    Check(cityOf(4) == -1, "... two that name each other: none");
    At<unsigned char>(aFrom)[4] = 200;
    Check(cityOf(4) == -1, "... a number that is none: none");
    std::string why;
    Put("Cities\\A.map", Container(Bytes(90000, 1)));
    Put("Cities\\B.map", Bytes(900, 1));
    Check(cf::Unpacks("Cities\\A.map", &why) && !cf::Unpacks("Cities\\B.map", &why) && !cf::Unpacks("Cities\\C.map", &why),
          "a city's map unpacks or not");

    if (game.empty()) {
        std::printf("  (the player's own files: not looked at, no folder given)\n");
        return;
    }
    int campaigns = 0, multiplayer = 0, bad = 0, missions = 0, later = 0, maps = 0;
    WIN32_FIND_DATAA d;
    HANDLE h = FindFirstFileA((game + "\\Campaigns\\*.pak").c_str(), &d);
    for (bool more = h != INVALID_HANDLE_VALUE; more; more = FindNextFileA(h, &d) != 0) {
        std::string name = d.cFileName;
        name.resize(name.size() - 4);
        c = cf::Read(game + "\\Campaigns\\", name, false);
        ++campaigns;
        bool ok = c.state == cf::State::Ok;
        if (ok && c.last == 0 && !c.missions[0].map) { // for several players
            ++multiplayer;
            continue;
        }
        for (int k = 0; ok && k <= c.last; ++k) {
            ++missions;
            later += c.missions[k].opening == cf::kEarlierCity;
            ok = c.missions[k].opening == cf::kEarlierCity || c.missions[k].map;
        }
        if (!ok) {
            ++bad;
            std::printf("    %s: %s\n", name.c_str(), c.why.c_str());
        }
    }
    FindClose(h);
    std::printf("    %d campaigns, %d of them for several players; in the others %d missions, %d on an earlier city\n",
                campaigns, multiplayer, missions, later);
    Check(campaigns > multiplayer && bad == 0 && later > 0, "the player's own campaigns: every one read, every map found");
    h = FindFirstFileA((game + "\\Cities\\*.map").c_str(), &d);
    bad = 0;
    for (bool more = h != INVALID_HANDLE_VALUE; more; more = FindNextFileA(h, &d) != 0) {
        ++maps;
        if (!cf::Unpacks(game + "\\Cities\\" + d.cFileName, &why)) {
            ++bad;
            std::printf("    %s: %s\n", d.cFileName, why.c_str());
        }
    }
    FindClose(h);
    std::printf("    %d city maps\n", maps);
    Check(maps > 0 && bad == 0, "the player's own city maps: every one unpacks");
}

void OwnMaps()
{
    std::printf("a mission with a map of its own\n");
    City one = Mission(1);
    Fresh(one);
    Check(Asked("") && (Replay(), g_order == "R") && g_messages.empty(), "the campaign's file is there: the game's own way");
    Fresh(one);
    DeleteFileA("Campaigns\\1 Xia.pak");
    Refused(one, MissingFile("1 Xia.pak", "Campaigns"), "the campaign's file is missing: said, the city stays");
    Fresh(one);
    Put("Campaigns\\1 Xia.pak", Bytes(200, 7));
    Refused(one, Damaged(kXia), "damaged: said, the city stays");
    const City four = Mission(4);
    Campaign without;
    without.mapMissing = true;
    Fresh(four);
    PutPak(kXia, without);
    RecordInMemory(without);
    Refused(four, Damaged(kXia), "the mission's map is not in it: said");
    Fresh(one);
    PutPak(kXia, without);
    Check(Asked("") && (Replay(), g_order == "R"), "... another mission's: not in the way");
    City eight = Mission(1);
    eight.number = 8;
    Fresh(eight);
    Refused(eight, Damaged(kXia), "a mission past the campaign's last");
    Fresh(one);
    Campaign odd;
    odd.recordsAt = 0x700;
    PutPak(kXia, odd);
    Check(Asked("") && (Replay(), g_order == "R") && g_messages.empty(), "not laid out as known: the game's own way");

    // The name is the file's, not the record's title of the mission.
    Fresh(one);
    std::strcpy(At<char>(aCampaignName), "My Own");
    Refused(one, MissingFile("My Own.pak", "Campaigns"), "the file by the campaign's file name");

    // In the other place than the campaign read last.
    Campaign own;
    own.saysInFolder = true;
    Fresh(one);
    DeleteFileA("Campaigns\\1 Xia.pak");
    PutPakInFolder(kXia, own);
    const bool asked = Asked("");
    Replay();
    Check(asked && g_order == "R" && *At<unsigned char>(aInFolder) == 1, "in a folder of its own: the game is told so");
    Fresh(one);
    *At<unsigned char>(aInFolder) = 1;
    Replay();
    Check(g_order == "R" && *At<unsigned char>(aInFolder) == 0, "... and the other way round");

    // The record in memory is of the campaign read before (the file was not there when the save was read).
    Fresh(one);
    RecordInMemory(Campaign("Other "));
    Check(Asked("") && (Replay(), g_order == "DR") && g_reloadWith == 0, "another campaign's record: read again first");
    Fresh(one);
    At<unsigned char>(aRecords + 2 * cf::kMissionSize)[0x58] = 0;
    Replay();
    Check(g_order == "DR", "... also when only one mission of it differs");
}

void EarlierCities()
{
    std::printf("a mission that goes on with an earlier city\n");
    const City two = Mission(2, 9), three = Mission(3, 9), five = Mission(5, 9);
    const std::string start = std::string(kReplay) + ".svx", kept = std::string(kFolder) + ms::KeptName(kXia, "_2");
    const std::string city1 = std::string(kFolder) + "City1c01.dat", city1Ours = std::string(kFolder) + "City1c01.svc";
    const std::string city4 = std::string(kFolder) + "City4c01.svc";
    const auto mark = [] { return static_cast<int>(*At<unsigned char>(aMission + 0x160)); };

    Fresh(two);
    Put(start, Ours(Mission(2, 1)));
    bool asked = Asked("");
    Replay();
    Check(asked && g_order == "QLT" && mark() == 1 && g_messages.empty() && *At<unsigned char>(aScreen) == 1 &&
              *At<char>(aSidebar) == 0 && *At<char>(aRedraw) == 1 && *At<int>(aBuildTool) == 0 &&
              *At<int>(aTutorialNumber) == -1 && g_replays == 0,
          "the start in autosave_replay: read as Resume reads a save");
    Check(g_loadAsPlayers && !g_ourLoads, "... a player's save, for the city marked as the player's");
    Check(Exists(kept) && Get(kept) == Get(start), "... and kept from now on");
    Fresh(two);
    *At<int>(aEditor) = 1;
    Put(std::string(kReplay) + ".sav", GameSave(Mission(2, 2)));
    Replay();
    Check(g_order == "QLT" && mark() == 2 && *At<int>(aEditor) == 0, "the game's own format");
    Fresh(two);
    Put(start, Ours(Mission(3, 1)));
    Put(kept, Ours(Mission(2, 3)));
    asked = Asked("");
    Replay();
    Check(asked && mark() == 3 && g_loads == 1, "autosave_replay is another mission's: our copy");
    Fresh(two);
    Put(start, Ours(Mission(2, 1)));
    Put(kept, Ours(Mission(2, 3)));
    Replay();
    Check(mark() == 1 && Get(kept) == Ours(Mission(2, 3)), "both: autosave_replay, the copy stays");
    Fresh(two);
    Put(start, Ours(Mission(3, 1)));
    Put(std::string(kReplay) + "-old2.svx", Ours(Mission(2, 4)));
    Put(std::string(kReplay) + "-old3.sav", GameSave(Mission(2, 5)));
    Replay();
    Check(mark() == 4, "an older autosave_replay");
    Fresh(two);
    Put(std::string(kReplay) + ".sav", GameSave(Mission(2, 6)));
    Put(start, Ours(Mission(3, 1)));
    SetTime(std::string(kReplay) + ".sav", -500);
    Replay();
    Check(mark() == 6, "two of the name: the older one is this mission's");
    City other = Mission(2, 1);
    other.campaign = "2 Shang";
    Fresh(two);
    Put(start, Ours(other));
    asked = Asked(MissingCity());
    Check(asked, "another campaign's start is none");
    other = Mission(2, 1);
    other.opening = 0;
    Put(start, Ours(other));
    Check(Asked(MissingCity()), "one that began another way is none");
    other = Mission(2, 7);
    other.campaign = "1 XIA";
    Put(start, Ours(other));
    Check(Asked("") && (Replay(), mark() == 7), "the campaign's name in other letters is the same");

    // Without the campaign's file the start still does.
    Fresh(two);
    DeleteFileA("Campaigns\\1 Xia.pak");
    Put(start, Ours(Mission(2, 1)));
    Check(Asked("") && (Replay(), mark() == 1), "no campaign file: the start does without");
    Fresh(two);
    DeleteFileA("Campaigns\\1 Xia.pak");
    Refused(two, MissingFile("1 Xia.pak", "Campaigns"), "neither: the campaign's file is said first");

    // Starts that cannot be read.
    Fresh(two);
    Put(start, Ours(Mission(2, 1), svx::kStaysLarge));
    emperor::save_svx::SetForTest(true, false, true);
    Refused(two, English(nt::kSaveNeedsLargerLimits), "a start that needs the larger limits: said so");
    Fresh(two);
    Bytes bad = Ours(Mission(2, 1));
    bad[bad.size() / 2] ^= 1;
    Put(start, bad);
    Refused(two, English(nt::kSaveDamaged), "a damaged start: said so");
    Put(kept, Ours(Mission(2, 3)));
    g_messages.clear();
    Check(Asked("") && (Replay(), mark() == 3), "... unless there is another one");
    Fresh(two);
    Put(kept, GameSave(Mission(2, 4)));
    Check(Asked("") && (Replay(), mark() == 4), "the start kept in the game's own format is read");
    Fresh(two);
    Put(start, Bytes(Ours(Mission(2, 1)).size(), 0));
    Refused(two, English(nt::kSaveDamaged), "a start that holds nothing but 0: damaged");
    Fresh(two);
    bad = GameSave(Mission(2, 1));
    bad[bad.size() - (5000 + kEnd) % 0x8000 - 9] = 7; // its last block does not unpack: no such kind of one
    Put(std::string(kReplay) + ".sav", bad);
    Refused(two, English(nt::kSaveDamaged), "... in the game's own format");
    Fresh(two);
    Put(start, Ours(Mission(2, 1), 0, 9000000));
    Refused(two, English(nt::kSaveFromNewerVersion), "a start of a newer version: said so");
    Fresh(two);
    Put(start, Ours(Mission(2, 1)));
    emperor::save_svx::SetForTest(false, true, true);
    Refused(two, English(nt::kSaveRestart), "a start in our format while that is off: said so");
    Fresh(two);
    Put(start, Ours(Mission(2, 1)));
    {
        const HANDLE h = CreateFileA(start.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        Refused(two, English(nt::kSaveInUse), "another program has the start open: said so");
        CloseHandle(h);
    }
    Fresh(two);
    Put(start, Container(Bytes(3000, 0x13)));
    Put(std::string(kReplay) + ".sav", Container([] {
        Bytes s(3000, 0);
        s[0] = 0x13;
        return s;
    }()));
    DeleteFileA(start.c_str());
    Refused(two, English(nt::kSaveDamaged), "one too short for a city: damaged");
    Fresh(two);
    Put(start, Ours(Mission(2, 1)));
    g_loadPartFails = true;
    Replay();
    g_loadPartFails = false;
    Check(Said(English(nt::kSaveDiskFull)) && g_order == "Q" && *At<unsigned char>(aScreen) == 1 &&
              *At<char>(aSidebar) == 3 && *At<int>(aTutorialNumber) == 11 && *At<int>(aEditor) == 0 &&
              cf::ReadMission(At<unsigned char>(aMission)).number == 2 && *At<char>(aRedraw) == 1,
          "no room for the load: said, the city stays");
    Check(!g_ourLoads, "... and the loads are the game's again");
    for (const bool ours : {true, false}) {
        Fresh(two);
        Put(ours ? start : std::string(kReplay) + ".sav", ours ? Ours(Mission(2, 1)) : GameSave(Mission(2, 1)));
        g_loadOpenFails = true;
        Replay();
        g_loadOpenFails = false;
        Check(Said(English(nt::kSaveInUse)) && g_order == "QL" && *At<unsigned char>(aScreen) == 0x30 && *At<char>(aRedraw) == 1,
              ours ? "the game cannot open it after all: the campaign menu, not the emptied city" : "... in the game's own format");
    }
    // A start that cannot be read is not in the way of the city.
    Fresh(two);
    bad = Ours(Mission(2, 1));
    bad[bad.size() / 2] ^= 1;
    Put(start, bad);
    Put(city1Ours, Ours(Mission(1)));
    Check(Asked("") && (Replay(), g_order == "R") && g_messages.empty(), "a damaged start, and the city of the mission before: the city");
    Fresh(two);
    RecordInMemory(Campaign("Other "));
    Put(start, bad);
    Replay();
    Check(g_order == "D" && Said(English(nt::kSaveDamaged)), "... no city, seen once the record was read again: the start is damaged");
    City otherWay = Mission(2);
    otherWay.opening = 1;
    Fresh(otherWay);
    City begun = Mission(2, 1);
    begun.opening = 1;
    Put(start, Ours(begun));
    Check(Asked("") && (Replay(), g_order == "QLT"), "a mission that goes on in another way the game knows of: its start");

    Fresh(two);
    Bytes older = Stream(Mission(2, 1));
    older[0] = 0xf;
    Put(std::string(kReplay) + ".sav", Container(older));
    Refused(two, MissingCity(), "a start of an older version of the game: not known whose it is, and not damaged");

    // No start: the city kept for it, when it is the mission before's.
    Fresh(two);
    Refused(two, MissingCity(), "no start and no kept city: said");
    for (const bool ours : {false, true}) {
        Fresh(two);
        Put(ours ? city1Ours : city1, ours ? Ours(Mission(1)) : GameSave(Mission(1)));
        asked = Asked("");
        Replay();
        Check(asked && g_order == "R" && g_messages.empty(), ours ? "the first mission's city, our format: the game's own way"
                                                                  : "the first mission's city: the game's own way");
    }
    Fresh(two);
    Put(city1Ours, Ours(Mission(2)));
    Refused(two, MissingCity(), "the finished city of this very mission: said, not brought back");
    Fresh(two);
    Put(city1Ours, Ours(Mission(3)));
    Refused(two, MissingCity(), "a later mission's");
    Fresh(three);
    Put(city1Ours, Ours(Mission(1)));
    Refused(three, MissingCity(), "an earlier one's, but not the one before");
    Put(city1Ours, Ours(Mission(2)));
    g_messages.clear();
    Check(Asked("") && (Replay(), g_order == "R"), "... the one before");
    Fresh(five);
    Put(city1Ours, Ours(Mission(4)));
    Refused(five, MissingCity(), "another city's file is not looked at");
    Put(city4, Ours(Mission(4)));
    g_messages.clear();
    Check(Asked("") && (Replay(), g_order == "R"), "the city of the 4th mission, for the 5th");
    other = Mission(1);
    other.campaign = "2 Shang";
    Fresh(two);
    Put(city1Ours, Ours(other));
    Refused(two, MissingCity(), "another campaign's city under the same name");
    Fresh(two);
    bad = Ours(Mission(1));
    bad[bad.size() / 2] ^= 1;
    Put(city1Ours, bad);
    Refused(two, English(nt::kSaveDamaged), "a damaged city: said so");
    Fresh(two);
    Put(city1Ours, Ours(Mission(1), svx::kStaysLarge));
    emperor::save_svx::SetForTest(true, false, true);
    Refused(two, English(nt::kSaveNeedsLargerLimits), "a city that needs the larger limits: said so");
    Fresh(two);
    Put(city1Ours, Ours(Mission(2), svx::kStaysLarge));
    emperor::save_svx::SetForTest(true, false, true);
    Refused(two, MissingCity(), "... but not when it is the wrong one anyway");
    Fresh(two);
    Put(city1Ours, Ours(Mission(1)));
    Put(city1Ours + ".old", Bytes());
    SetTime(city1Ours, -500);
    Refused(two, MissingCity(), "one of an earlier time, whose newer could not be kept");
    Put(city1, GameSave(Mission(1)));
    SetTime(city1, 500);
    g_messages.clear();
    Check(Asked("") && (Replay(), g_order == "R") && Exists(city1Ours + ".old"), "... one written after it counts");
    Fresh(two);
    g_cityFileNone = true;
    Refused(two, MissingCity(), "the game has no name for it");
    g_cityFileNone = false;

    Fresh(two);
    Put(city1, GameSave(Mission(1)));
    Put(city1Ours, Ours(Mission(1)));
    Put(city1 + ".old", Bytes());
    DeleteFileA((city1 + ".old").c_str());
    Put(city1Ours + ".old", Bytes());
    SetTime(city1, -500);
    SetTime(city1Ours, 500);
    Check(Asked(""), "... ours was written after it, the game's was not");
    Put(city1, GameSave(Mission(2)));
    SetTime(city1, 900);
    Check(Asked(MissingCity()), "... both were: the newer one counts");
    {
        Fresh(two);
        Bytes old = Stream(Mission(1));
        old[0] = 0xf;
        Put(city1, Container(old));
        Check(Asked("") && (Replay(), g_order == "R") && g_messages.empty(),
              "a city of an older version of the game: left to the game");
    }
    Fresh(five); // goes on with the first city again, whose last mission was the 3rd
    At<unsigned char>(aFrom)[4] = 0;
    Put(city1Ours, Ours(Mission(3)));
    Check(Asked("") && (Replay(), g_order == "R"), "back to a city after a mission in another one");
    Fresh(five);
    At<unsigned char>(aFrom)[4] = 0;
    Put(city1Ours, Ours(Mission(4)));
    Refused(five, MissingCity(), "... of which only its own missions count");

    // How the mission begins goes by the campaign's file.
    Campaign changed;
    changed.missions[1].opening = 0;
    Fresh(two);
    PutPak(kXia, changed);
    RecordInMemory(changed);
    Check(Asked("") && (Replay(), g_order == "R"), "the file says it has a map of its own now: no city needed");

    // The record in memory is another campaign's: the kept city is looked for once it is read again.
    Fresh(two);
    RecordInMemory(Campaign("Other "));
    asked = Asked("");
    Replay();
    Check(asked && g_order == "D" && Said(MissingCity()) && *At<unsigned char>(aScreen) == 1,
          "another campaign's record: read again, then the city looked for");
    Fresh(two);
    RecordInMemory(Campaign("Other "));
    Put(city1Ours, Ours(Mission(1)));
    Replay();
    Check(g_order == "DR" && g_messages.empty(), "... and there");
}

// ---------------------------------------------------------------------------------------------------------------

op::Settings Game(int era, int seed, int a, int b, int c, const char *map = "")
{
    op::Settings s;
    s.era = era;
    s.difficulty = 1;
    s.density = 2;
    s.relations = 3;
    s.disasters = 4;
    s.seed = seed;
    s.map = map;
    s.monuments[0] = a;
    s.monuments[1] = b;
    s.monuments[2] = c;
    return s;
}

// An Open Play in memory, begun with draws numbers taken for its monuments.
void FreshOpenPlay(const op::Settings &s, int draws)
{
    Fresh(Mission(1));
    g_moved = 0;
    g_unreadableFrom = 1000;
    g_oneMapOnly = g_givesUp = false;
    *At<unsigned char>(aKind) = 2;
    int *o = At<int>(aOpen);
    o[7] = s.seed;
    o[8] = 3;
    const int five[5] = {s.era, s.difficulty, s.density, s.relations, s.disasters};
    std::memcpy(o + 9, five, sizeof(five));
    o[14] = 5;
    o[15] = Place(s.seed, draws);
    for (int i = 0; i < 36; ++i) {
        o[16 + i] = i * draws;
    }
    std::memset(At<char>(aOpen + 0xd4), 0, 0x104);
    std::strcpy(At<char>(aOpen + 0xd4), s.map.c_str());
    std::memcpy(At<int>(aOpen + 0x1d8), s.monuments, sizeof(s.monuments));
    for (const char *era : {"Stone Age", "Bronze Age", "Iron Age"}) {
        PutPak(era, kXiaFile);
    }
    Put("Cities\\Xiang.map", Container(Bytes(40000, 1)));
}

std::string Draws(const std::vector<op::Guess> &g)
{
    std::string s;
    for (const op::Guess &x : g) {
        s += std::to_string(x.draws) + " ";
    }
    return s;
}

void OpenPlay()
{
    std::printf("open play\n");
    const op::Settings jinyang = Game(2, 28674578, 80, 76, 78), chizhou = Game(2, 13923718, 78, 82, 93),
                       jiangling = Game(2, 69098078, 82, 80, 92), none = Game(1, 77, -2, -2, -2, "Xiang");
    const std::vector<op::Guess> four = op::Guesses(jinyang, kTable);
    Check(Draws(four) == "5 2 1 0 " && four[0].monuments[0] == -1 && four[0].monuments[1] == -1 &&
              four[0].monuments[2] == -1 && four[2].monuments[0] == -1 && four[2].monuments[1] == 76 &&
              four[3].monuments[0] == 80 && four[3].monuments[2] == 78,
          "the ways the monuments can have come out: the most drawn first, one of each count");
    Check(Draws(op::Guesses(chizhou, kTable)) == "1 0 " && Draws(op::Guesses(jiangling, kTable)) == "0 " &&
              Draws(op::Guesses(none, kTable)) == "0 ",
          "two ways; one way; no monuments");
    Check(Draws(op::Guesses(Game(1, 28674578, 80, 76, 78), kTable)) != "5 2 1 0 ", "eight to choose from in the other eras");

    FreshOpenPlay(jinyang, 5);
    bool asked = Asked("");
    Replay();
    Check(asked && g_order == "MBS" && g_starts.size() == 1 && g_messages.empty() && g_replays == 0,
          "started again: one start, one save");
    const Started &s = g_starts[0];
    Check(s.args[0] == 2 && s.args[1] == 1 && s.args[2] == 2 && s.args[3] == 3 && s.args[4] == 4 && s.args[5] == 28674578 &&
              s.map.empty() && s.monuments[0] == -1 && s.monuments[1] == -1 && s.monuments[2] == -1,
          "... with the city's settings");
    Check(*At<int>(aRequest) == 1 && *At<unsigned char>(aScreen) == 1 && g_ticks == 1, "... the autosave done, in the city");
    FreshOpenPlay(jinyang, 1);
    Replay();
    Check(g_order == "MBMBMBS" && g_starts[2].monuments[0] == -1 && g_starts[2].monuments[1] == 76 &&
              g_savedPlace == Place(28674578, 1) && g_stores == 9,
          "the third way gives the city: only that one saved");
    FreshOpenPlay(jinyang, 0);
    Replay();
    Check(g_order == "MBMBMBMBS" && g_starts[3].monuments[0] == 80, "the last way");
    FreshOpenPlay(jinyang, 5);
    At<int>(aOpen)[16 + 35] += 1;
    Replay();
    Check(g_starts.size() == 5, "the goods are compared too");
    FreshOpenPlay(jinyang, 5);
    At<int>(aOpen)[14] += 1;
    Replay();
    Check(g_starts.size() == 5, "... and the city's place in the list");
    FreshOpenPlay(jinyang, 5);
    At<int>(aOpen)[15] += 1;
    Replay();
    Check(g_starts.size() == 5, "... and the place on the map of China");
    FreshOpenPlay(jinyang, 5);
    g_moved = 7;
    Replay();
    Check(g_order == "MBMBMBMBMBS" && g_starts[4].monuments[0] == -1 && g_starts[4].monuments[2] == -1 &&
              g_savedPlace == Place(28674578, 5) && g_messages.empty(),
          "no way gives the city: the first one, saved once");
    FreshOpenPlay(jiangling, 0);
    g_moved = 7;
    Replay();
    Check(g_order == "MBS", "... only one way: not started twice");
    FreshOpenPlay(none, 0);
    asked = Asked("");
    Replay();
    Check(asked && g_order == "MBS" && g_starts[0].map == "Xiang" && g_starts[0].args[0] == 1 &&
              g_starts[0].monuments[0] == -2 && std::strcmp(At<char>(aOpen + 0xd4), "Xiang") == 0,
          "a map of the player's choice, its name kept");

    // Without the hook of the autosave every city tried would be saved.
    FreshOpenPlay(jinyang, 1);
    emperor::autosave::SetAttachedForTest(false);
    Replay();
    emperor::autosave::SetAttachedForTest(true);
    Check(g_starts.size() == 1 && g_saves == 1, "the autosaves cannot wait: one start, the game's own save");

    // No city: the options window, as the game's own replay.
    for (const bool half : {false, true}) {
        FreshOpenPlay(jinyang, 1);
        g_unreadableFrom = 1;
        g_oneMapOnly = half;
        Replay();
        Check(g_order == "MBMO" && g_saves == 0 && *At<int>(aRequest) == 1 && *At<unsigned char>(aScreen) == 0x31,
              half ? "the second map cannot be read: the options window" : "no map can be read: the options window, nothing saved");
    }
    FreshOpenPlay(jinyang, 1);
    g_givesUp = true;
    Replay();
    Check(g_order == "MBMO" && *At<int>(aRequest) == 1, "the start gives up: the options window");
    g_givesUp = false;
    const Void_fn tick = DetourIn<Void_fn>(&emperor::autosave::Detours, 0x535770);
    *At<int>(aRequest) = 2;
    g_saves = 0;
    tick();
    Check(g_saves == 1, "... and the autosaves go on");
    emperor::autosave::Hold(true);
    *At<int>(aRequest) = 2;
    tick();
    tick();
    Check(g_saves == 2, "they wait for one start, not longer");
    FreshOpenPlay(jinyang, 1);
    g_givesUpLate = true;
    Replay();
    Check(g_order == "MBMO" && *At<int>(aRequest) == 1 && g_saves == 0, "... after both maps were read");
    g_givesUpLate = false;
    *At<int>(aRequest) = 2;
    g_saves = 0;
    DetourIn<Void_fn>(&emperor::autosave::Detours, 0x535770)();
    Check(g_saves == 1, "... the autosaves go on after it too");
    FreshOpenPlay(jinyang, 5);
    g_moved = 7;
    g_unreadableFrom = 5;
    Replay();
    Check(g_order == "MBMBMBMBMBMO" && g_saves == 0, "the first way again, and no map: the options window");

    // What is missing.
    City one = Mission(1);
    FreshOpenPlay(jinyang, 5);
    DeleteFileA("Campaigns\\Iron Age.pak");
    Refused(one, MissingFile("Iron Age.pak", "Campaigns"), "the era's file is missing: said");
    FreshOpenPlay(jinyang, 5);
    Put("Campaigns\\Iron Age.pak", Bytes(100, 1));
    Refused(one, Damaged("Iron Age"), "... damaged: said");
    FreshOpenPlay(none, 0);
    DeleteFileA("Cities\\Xiang.map");
    Refused(one, MissingFile("Xiang.map", "Cities"), "the chosen map is missing: said");
    FreshOpenPlay(none, 0);
    Put("Cities\\Xiang.map", Bytes(100, 1));
    Check(Asked("") && (Replay(), g_order == "R"), "... damaged: the game's own way (its options window)");

    // Settings no options window gives.
    const auto odd = [&](const op::Settings &x, const char *what) {
        FreshOpenPlay(jinyang, 5);
        int *o = At<int>(aOpen);
        const int five[5] = {x.era, x.difficulty, x.density, x.relations, x.disasters};
        std::memcpy(o + 9, five, sizeof(five));
        std::memcpy(At<int>(aOpen + 0x1d8), x.monuments, sizeof(x.monuments));
        const bool yes = Asked("");
        Replay();
        Check(yes && g_order == "R" && g_messages.empty(), what);
    };
    op::Settings x = jinyang;
    x.era = 3;
    odd(x, "an era there is no name for: the game's own way");
    x.era = -1;
    odd(x, "... below the first");
    x = jinyang;
    x.monuments[1] = 75;
    odd(x, "a monument that is none");
    x.monuments[1] = -1;
    odd(x, "a monument still to be drawn");
    for (int i = 0; i < 4; ++i) {
        x = jinyang;
        (i == 0 ? x.difficulty : i == 1 ? x.density : i == 2 ? x.relations : x.disasters) = i % 2 ? 10 : -1;
        odd(x, "a choice that is none");
    }
}

// ---------------------------------------------------------------------------------------------------------------

void OtherGames()
{
    std::printf("other games\n");
    const City one = Mission(1), two = Mission(2);
    Fresh(two);
    *At<int>(aMulti) = 1;
    Check(Asked("") && (Replay(), g_order == "R") && g_messages.empty(), "a multiplayer game: as the game does it");
    Fresh(two);
    *At<unsigned char>(aKind) = 0;
    Check(Asked("") && (Replay(), g_order == "R"), "another kind: as the game does it");
    Fresh(one);
    *At<int>(aFromMap) = 1;
    std::strcpy(At<char>(aMapName), "My map");
    DeleteFileA("Campaigns\\1 Xia.pak");
    Check(Asked("") && (Replay(), g_order == "R"), "a city from a map file: as the game does it");
    Fresh(one);
    *At<int>(aFromMap) = 1;
    g_mapThere = false;
    Refused(one, MissingFile("My map.map", "Maps"), "... its file is gone: said");
    *At<unsigned char>(aKind) = 2;
    g_messages.clear();
    Check(Asked(MissingFile("My map.map", "Maps")), "... whatever the kind says");
    g_mapThere = true;
    City odd = Mission(2);
    odd.number = 11;
    Fresh(odd);
    Check(Asked("") && (Replay(), g_order == "R"), "a record that is not as known: as the game does it");
    odd = Mission(2);
    odd.campaign = "";
    Fresh(odd);
    std::strcpy(At<char>(aCampaignName), kXia);
    Check(Asked("") && (Replay(), g_order == "R"), "... without a name");
    Fresh(two);
    g_menuAvailable = false;
    Replay();
    Check(g_order == "R" && g_messages.empty() && g_check().Can(), "without the game's box: as the game does it");
    g_menuAvailable = true;

    // The lost mission's button.
    const Bool_fn available = DetourIn<Bool_fn>(&emperor::replay::Detours, 0x42f3a0);
    const Void_fn button = DetourIn<Void_fn>(&emperor::replay::Detours, 0x591e70);
    Fresh(two);
    Check(available() && g_availables == 0, "a lost mission: the button is always there");
    g_menuAvailable = false;
    Check(!available() && g_availables == 1, "... or as the game says");
    g_menuAvailable = true;
    button();
    Check(g_order.empty() && Said(MissingCity()), "... not possible: said, the music goes on");
    Fresh(two);
    RecordInMemory(Campaign("Other "));
    button();
    Check(g_order == "D" && Said(MissingCity()), "... seen only when the record was read again: the same");
    Fresh(one);
    RecordInMemory(Campaign("Other "));
    button();
    Check(g_order == "DFR", "... and possible: read again once, then the replay");
    Fresh(one);
    button();
    Check(g_order == "FR" && g_messages.empty(), "... possible: the music fades, then the replay");
    Fresh(two);
    Put(std::string(kReplay) + ".svx", Ours(Mission(2, 1)));
    *At<unsigned char>(aScreen) = 0x33;
    button();
    Check(g_order == "FQLT" && *At<unsigned char>(aScreen) == 1, "... from the start's save, to the city");

    // An automatic run: nobody closes a box.
    Fresh(two);
    g_automatic = true;
    Replay();
    Check(g_messages.empty() && g_order.empty(), "an automatic run: only the log");
    SetEnvironmentVariableA("IMPRESSIONS_REPLAY_BOX", "show");
    Replay();
    SetEnvironmentVariableA("IMPRESSIONS_REPLAY_BOX", nullptr);
    g_automatic = false;
    Check(Said(MissingCity()), "... unless it asks for the box");
}

void Kept()
{
    std::printf("the start kept\n");
    const Void_fn tick = DetourIn<Void_fn>(&emperor::autosave::Detours, 0x535770);
    const std::string kept2 = std::string(kFolder) + ms::KeptName(kXia, "_2");
    const auto begin = [&](const City &c) {
        InMemory(c);
        *At<int>(aRequest) = 0;
        tick();
    };
    Fresh(Mission(2, 1));
    begin(Mission(2, 1));
    Check(g_saves == 1 && Exists(kept2) && Get(kept2) == Get(std::string(kReplay) + ".svx") &&
              Files("Save\\Someone\\start_*") == 1,
          "a mission that goes on from a city begins: its start is kept");
    Check(kept2.find("start_1Xia_2_") != std::string::npos && kept2.substr(kept2.size() - 4) == ".svc",
          "... under the campaign's name and the mission's number");
    begin(Mission(2, 2));
    Check(Get(kept2) == Ours(Mission(2, 2)) && Files("Save\\Someone\\start_*") == 1, "begun again: the newer one");
    begin(Mission(3, 3));
    Check(Files("Save\\Someone\\start_*") == 2 && Get(kept2) == Ours(Mission(2, 2)), "the next mission: a file of its own");
    City other = Mission(2);
    other.campaign = "1 xia!";
    begin(other);
    Check(Files("Save\\Someone\\start_*") == 3, "a campaign of a like name: a file of its own");
    City otherWay = Mission(2);
    otherWay.opening = 1;
    Fresh(otherWay);
    begin(otherWay);
    Check(Files("Save\\Someone\\start_*") == 1, "one that goes on in another way the game knows of: kept too");
    Fresh(Mission(1));
    begin(Mission(1));
    begin(Mission(4));
    Check(g_saves == 2 && Files("Save\\Someone\\start_*") == 0, "a map of its own: not kept");
    Fresh(Mission(2));
    *At<int>(aRequest) = 2;
    tick();
    tick();
    Check(g_saves == 1 && Files("Save\\Someone\\start_*") == 0, "a later autosave: not a start");
    Put(std::string(kReplay) + ".svx", Ours(Mission(2)));
    *At<int>(aRequest) = 2;
    tick();
    Check(Files("Save\\Someone\\start_*") == 0, "... also with this mission's start there");
    Fresh(Mission(2));
    Put(std::string(kReplay) + ".svx", Ours(Mission(2)));
    *At<unsigned char>(aKind) = 2;
    begin(Mission(2));
    Check(Files("Save\\Someone\\start_*") == 0, "Open Play: not a mission");
    Fresh(Mission(2));
    *At<int>(aFromMap) = 1;
    begin(Mission(2));
    Check(Files("Save\\Someone\\start_*") == 0, "a map file's city: not a mission");
    Fresh(Mission(2));
    Put(std::string(kReplay) + ".svx", Ours(Mission(3)));
    g_saveOnTick = false;
    begin(Mission(2));
    Check(Files("Save\\Someone\\start_*") == 0, "the save could not be written, an earlier one is there: not kept");
    Empty(kFolder);
    begin(Mission(2));
    g_saveOnTick = true;
    Check(Files("Save\\Someone\\start_*") == 0, "... or none at all");
    Fresh(Mission(2));
    Put(std::string(kReplay) + ".svx", Ours(Mission(2), svx::kStaysLarge));
    emperor::save_svx::SetForTest(true, false, true);
    emperor::replay::MissionSavedForTest();
    Check(Files("Save\\Someone\\start_*") == 0, "one that could not be read again: not kept");
    Fresh(Mission(2, 1));
    Put(kept2, Ours(Mission(2, 5)));
    Put(std::string(kReplay) + ".svx", Ours(Mission(2, 1)));
    rp::SetFailForTest(rp::Step::Write);
    emperor::replay::MissionSavedForTest();
    rp::SetFailForTest(rp::Step::None);
    Check(Get(kept2) == Ours(Mission(2, 5)), "no room for the copy: the older one stays");

    // Kept, then replayed after another mission took autosave_replay.
    Fresh(Mission(2, 1));
    begin(Mission(2, 1));
    begin(Mission(3, 2));
    InMemory(Mission(2, 9));
    g_order.clear();
    Check(Asked("") && (Replay(), g_order == "QLT") && *At<unsigned char>(aMission + 0x160) == 1,
          "an earlier mission is replayed from its own start");
}

// An error in the middle: the feature goes off for the rest of the run, so each is a process of its own.
int Fault(const std::string &what)
{
    const City two = Mission(2);
    bool ok = false;
    if (what == "look") {
        Fresh(two);
        g_folderFaults = true;
        Replay();
        ok = g_order == "R" && g_messages.empty();
        g_folderFaults = false;
        Replay();
        ok = ok && g_order == "RR" && g_check().Can();
    }
    else if (what == "record") {
        Fresh(Mission(1));
        RecordInMemory(Campaign("Other "));
        *At<unsigned char>(aInFolder) = 1;
        g_reloadFaults = true;
        Replay();
        ok = g_order == "D" && *At<unsigned char>(aInFolder) == 1 && *At<unsigned char>(aScreen) == 1;
        Replay();
        ok = ok && g_order == "DR";
    }
    else if (what == "openplay") {
        FreshOpenPlay(Game(2, 28674578, 80, 76, 78), 1);
        g_startFaults = true;
        Replay();
        ok = g_order == "MB" && *At<unsigned char>(aScreen) == 0x30 && *At<int>(aRequest) == 1 && g_saves == 0 &&
             *At<int>(aOpen + 0x20) == 0;
        *At<int>(aRequest) = 2;
        DetourIn<Void_fn>(&emperor::autosave::Detours, 0x535770)();
        ok = ok && g_saves == 1; // they do not wait any longer
        Replay();
        ok = ok && g_order == "MBSR";
    }
    else if (what == "keep") {
        Fresh(two);
        g_folderFaults = true;
        emperor::replay::MissionSavedForTest();
        g_folderFaults = false;
        Replay();
        ok = g_order == "R";
    }
    else if (what == "box") {
        Fresh(two);
        g_messageFaults = true;
        Replay();
        ok = g_order.empty() && *At<unsigned char>(aScreen) == 1 && *At<char>(aRedraw) == 1;
        g_messageFaults = false;
        Replay();
        ok = ok && g_order == "R";
    }
    return ok ? 0 : 1;
}

void Remove(const std::string &root)
{
    Empty(kFolder);
    Empty("Campaigns\\1 Xia\\");
    Empty("Campaigns\\");
    Empty("Cities\\");
    Empty(".\\");
    RemoveDirectoryA("Save\\Someone");
    RemoveDirectoryA("Save");
    RemoveDirectoryA("Campaigns\\1 Xia");
    RemoveDirectoryA("Campaigns");
    RemoveDirectoryA("Cities");
    SetCurrentDirectoryA("..");
    if (!RemoveDirectoryA(root.c_str())) {
        std::printf("note: %s not removed (error %lu)\n", root.c_str(), GetLastError());
    }
}

} // namespace

int main(int argc, char **argv)
{
    const std::string fault = argc > 2 && std::strcmp(argv[1], "--fault") == 0 ? argv[2] : "";
    const std::string game = fault.empty() && argc > 1 ? argv[1] : "";
    char self[MAX_PATH];
    GetModuleFileNameA(nullptr, self, MAX_PATH);
    std::string here = self;
    here.resize(here.find_last_of('\\'));
    const std::string root = here + "\\test_replay_files" + fault;
    if (!CreateDirectoryA(root.c_str(), nullptr) || !SetCurrentDirectoryA(root.c_str()) ||
        !CreateDirectoryA("Save", nullptr) || !CreateDirectoryA("Save\\Someone", nullptr) ||
        !CreateDirectoryA("Campaigns", nullptr) || !CreateDirectoryA("Cities", nullptr)) {
        std::printf("cannot make %s (left from a run that was stopped?)\n", root.c_str());
        return 3;
    }
    core_log_open(GetModuleHandleW(nullptr), ("test_replay" + fault + ".log").c_str());
    core::diag::InstallExceptionLog();
    Setup();
    emperor::autosave::SetAttachedForTest(true);
    emperor::replay::AttachForTest();
    int result = 0;
    if (!fault.empty()) {
        result = Fault(fault);
    }
    else {
        CampaignFiles(game);
        OwnMaps();
        EarlierCities();
        OpenPlay();
        OtherGames();
        Kept();
        std::printf("faults\n");
        std::fflush(stdout);
        for (const char *f : {"look", "record", "openplay", "keep", "box"}) {
            std::string line = "\"" + std::string(self) + "\" --fault " + f;
            STARTUPINFOA si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            DWORD code = 99;
            if (CreateProcessA(self, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
                WaitForSingleObject(pi.hProcess, 60000);
                GetExitCodeProcess(pi.hProcess, &code);
                CloseHandle(pi.hProcess);
                CloseHandle(pi.hThread);
            }
            Check(code == 0, f);
        }
        result = g_failures ? 1 : 0;
    }
    Remove(root);
    if (fault.empty()) {
        std::printf("RESULT: %s (%d failed)\n", g_failures ? "FAIL" : "PASS", g_failures);
    }
    return result;
}
