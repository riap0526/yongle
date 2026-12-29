// Offline test of games/emperor/save_preview (no DLL, no game): a save made here (the game's container around a stream
// with the words and grids where the game's items put them, in stored zlib blocks) read back; the container cut
// short, wrong headers, versions and sizes refused; and the walk over a head with every class the game can write.
//
//   test_save_preview                                   the checks above
//   test_save_preview --counts <file...>              the lengths of each save's building and figure list
//   test_save_preview --dump <dir> [--plain] <file...>  each file's preview as text into <dir>\<name>.tiles.txt
//                                                       (--plain: without the walk); compared with the reference
//                                                       reader's by hand, not part of the checks
//   test_save_preview --minimap <dir> <game dir> <exe> <file...>  each file's minimap drawn with the game's pictures
//                                                       (core/options/save_preview_dump.h MinimapFiles)
#include "games/emperor/save_preview.h"

#include "core/options/save_preview_dump.h"
#include "core/save/svx.h"
#include "games/emperor/save_walk.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace sp = core::options::save_preview;
namespace es = emperor::save_preview;
using Bytes = std::vector<unsigned char>;

int g_failed = 0;

void Check(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) {
        ++g_failed;
    }
}

void Put16(Bytes &b, size_t at, uint16_t v)
{
    std::memcpy(&b[at], &v, 2);
}

void Put32(Bytes &b, size_t at, uint32_t v)
{
    std::memcpy(&b[at], &v, 4);
}

void Add32(Bytes &b, uint32_t v)
{
    b.resize(b.size() + 4);
    Put32(b, b.size() - 4, v);
}

// One zlib stream of stored (not compressed) deflate blocks.
Bytes Zlib(const unsigned char *p, size_t n)
{
    Bytes z = {0x78, 0x01};
    size_t at = 0;
    do {
        const size_t len = n - at < 65535 ? n - at : 65535;
        z.push_back(at + len == n ? 1 : 0);
        z.push_back(static_cast<unsigned char>(len));
        z.push_back(static_cast<unsigned char>(len >> 8));
        z.push_back(static_cast<unsigned char>(~len));
        z.push_back(static_cast<unsigned char>(~len >> 8));
        z.insert(z.end(), p + at, p + at + len);
        at += len;
    } while (at < n);
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < n; ++i) {
        a = (a + p[i]) % 65521;
        b = (b + a) % 65521;
    }
    const uint32_t adler = b << 16 | a;
    for (int s = 24; s >= 0; s -= 8) {
        z.push_back(static_cast<unsigned char>(adler >> s));
    }
    return z;
}

// The game's container around a stream: blocks of 32 KB.
Bytes Container(const Bytes &stream)
{
    Bytes f;
    Add32(f, 0xfedcbaaa);
    for (size_t at = 0; at < stream.size(); at += 32768) {
        const size_t len = stream.size() - at < 32768 ? stream.size() - at : 32768;
        const Bytes z = Zlib(stream.data() + at, len);
        Add32(f, 0xabcdefff);
        Add32(f, static_cast<uint32_t>(z.size()));
        Add32(f, static_cast<uint32_t>(len));
        f.insert(f.end(), z.begin(), z.end());
    }
    return f;
}

constexpr size_t kTail = 2383192, kQ17 = 40942, kQ13 = 152 + 12107, kCity = 15366;

struct Made {
    Bytes stream;
    size_t i21, q17, q13, cities;
};

// A stream with everything the preview checks and reads: a 2 x 2 map, the player's city 3 named by text 38.
Made MakeStream()
{
    Made m;
    const size_t head = 400000; // items 0..12 (only the version words, the city records and item 0 +0x24 set)
    const size_t n = head + kQ13 + kQ17 + kTail;
    m.stream.assign(n, 0);
    Bytes &d = m.stream;
    m.i21 = n - kTail;
    m.q17 = m.i21 - kQ17;
    m.q13 = m.q17 - kQ13;
    Put16(d, 0, 0x13);
    Put16(d, 2, 6);
    Put32(d, 37, 3); // item 0 +0x24: the player's city
    Put16(d, n - 570, 1);
    Put16(d, n - 480, 6);
    Put16(d, m.q17, 6);
    Put16(d, m.q17 + 1461, 1);
    Put16(d, m.q17 + 1461 + 23, 3);
    Put16(d, m.q17 - 152, static_cast<uint16_t>(-200)); // 200 BCE
    Put32(d, m.q17 - 148, 4);
    Put32(d, m.q17 + 28, 2);
    Put32(d, m.q17 + 32, 2);
    std::memcpy(&d[m.q17 + 1112], "Steel Age", 9);
    Put32(d, m.q13 + 14, 321376);
    Put32(d, m.q13 + 38, 8940);
    Put32(d, m.q13 + 11065, 3);
    m.cities = m.q13 - 1000 - 22 * kCity;
    for (int i = 0; i < 22; ++i) {
        Put16(d, m.cities + i * kCity, 15);
        d[m.cities + i * kCity + 5] = static_cast<unsigned char>(30 + i);
    }
    // The map's tiles: x, y 113..114 in the 228 grid.
    auto g = [](int x, int y) { return static_cast<size_t>((113 + y) * 228 + 113 + x); };
    const size_t terrain = m.i21 + 155952, bgrid = m.i21 + 51984;
    Put32(d, terrain + 4 * g(0, 0), 0x80000);         // outside the edge
    Put32(d, terrain + 4 * g(1, 0), 8 | 0x10000000);  // a building's tile
    Put16(d, bgrid + 2 * g(1, 0), 7);
    Put32(d, terrain + 4 * g(0, 1), 0x20000);         // rule 12
    d[m.i21 + 1666937 + g(0, 1)] = 0xff;
    d[m.i21 + 571824 + g(0, 1)] = 1;
    return m;
}

bool Read(const Bytes &f, sp::Preview *p, std::string *why)
{
    return es::Read(f.data(), f.size(), p, why, nullptr);
}

// A file of ours around the game's save, as games/emperor/save_svx writes one for a city past the game's counts.
Bytes Ours(const Bytes &game, int saves = 1)
{
    namespace svx = core::save::svx;
    svx::Header h;
    h.flags = svx::kStaysLarge;
    h.highest[0] = 4100;
    std::vector<svx::Section> sections;
    for (int i = 0; i < saves; ++i) {
        sections.push_back(svx::Pack(svx::Kind::Blocks, 0, 0, 0, game.data(), game.size(), nullptr));
    }
    const Bytes routes(500 * 3, 7);
    sections.push_back(svx::Pack(svx::Kind::Records, 0x10345c0, 500, 1000, routes.data(), routes.size(), nullptr));
    return svx::Build(es::kSvxMark, h, sections);
}

bool SamePreview(const sp::Preview &a, const sp::Preview &b)
{
    bool same = a.funds == b.funds && a.population == b.population && a.year == b.year && a.month == b.month &&
                a.city == b.city && a.cityText == b.cityText && a.campaign == b.campaign && a.mapWidth == b.mapWidth &&
                a.mapHeight == b.mapHeight && a.rotation == b.rotation && a.tiles.size() == b.tiles.size();
    for (size_t i = 0; same && i < a.tiles.size(); ++i) {
        same = a.tiles[i].kind == b.tiles[i].kind && a.tiles[i].value == b.tiles[i].value &&
               a.tiles[i].add == b.tiles[i].add && a.tiles[i].rule == b.tiles[i].rule;
    }
    return same;
}

// A walk that found a list of 4,101 buildings, the last one in use.
bool LongWalk(const Bytes &, es::Walked *out, std::string *)
{
    out->slots.assign(4101, es::Walked::Slot{});
    out->slots[4100].used = true;
    out->slots[4100].type = 0x21;
    out->buildingCount = 4101;
    out->slotsRead = true;
    return false;
}

void OursChecks(const Made &m, const Bytes &file)
{
    sp::Preview game, ours;
    std::string why;
    const Bytes mine = Ours(file);
    bool ok = Read(file, &game, &why) && Read(mine, &ours, &why);
    Check(ok && SamePreview(game, ours), "a .svx: the preview of the same city's .sav");
    int accepted = 0;
    for (size_t n = 0; n < mine.size(); n += 4099) {
        accepted += Read(Bytes(mine.begin(), mine.begin() + static_cast<long>(n)), &ours, &why);
    }
    Check(accepted == 0, "a .svx cut short at any place is refused");
    Bytes bad = mine;
    bad[bad.size() - 3] ^= 1; // in the extra routes, which the preview does not need
    Check(!Read(bad, &ours, &why), "a .svx with one byte changed is refused, wherever it is");
    Check(!Read(Ours(file, 2), &ours, &why) && !Read(Ours(file, 0), &ours, &why),
          "a .svx with two saves of the game, or none, is refused");
    // A building past the game's own 3,999.
    Made past = m;
    Put16(past.stream, past.i21 + 51984 + 2 * (113 * 228 + 114), 4100);
    past.stream[past.i21 + 113 * 228 + 114] = 0x40; // its drawn tile
    const Bytes larger = Ours(Container(past.stream));
    ok = es::Read(larger.data(), larger.size(), &ours, &why, &LongWalk);
    Check(ok && ours.tiles.size() == 4 && ours.tiles[1].kind == sp::Tile::Building && ours.tiles[1].value == 0x21,
          "a .svx of a larger city: building 4,100 has its picture");
}

void Checks()
{
    const Made m = MakeStream();
    const Bytes file = Container(m.stream);
    OursChecks(m, file);
    sp::Preview p;
    std::string why;
    const bool ok = Read(file, &p, &why);
    Check(ok, ("the made save is read (" + why + ")").c_str());
    if (!ok) {
        return;
    }
    Check(p.funds == 321376 && p.population == 8940, "funds and population from item 13");
    Check(p.year == -200 && p.month == 4, "year and month from items 14 and 15");
    Check(p.campaign == "Steel Age", "the campaign from item 17");
    Check(p.cityText == 33 && p.cityBySearch && p.plainBuildings, "the city's record found by its shape: text 33");
    Check(p.mapWidth == 2 && p.mapHeight == 2 && p.tiles.size() == 4, "the map's size and one tile each");
    if (p.tiles.size() == 4) {
        Check(p.tiles[0].kind == sp::Tile::Group && p.tiles[0].value == 0x47, "outside the edge: group 0x47");
        Check(p.tiles[1].rule == 33 && p.tiles[1].value == 0x3a && p.tiles[1].add == 0x37,
              "a building's tile without the walk: the game's picture for one without its own");
        Check(p.tiles[2].rule == 12 && p.tiles[2].value == 0x37 && p.tiles[2].add == 1, "rule 12 (grid 104 at 0xff)");
        Check(p.tiles[3].rule == 3 && p.tiles[3].value == 0x46, "plain ground: rule 3");
    }

    int accepted = 0;
    for (size_t n = 0; n < file.size(); n += 4099) {
        if (Read(Bytes(file.begin(), file.begin() + n), &p, &why)) {
            ++accepted;
        }
    }
    Check(accepted == 0, "a file cut short at any place is refused");
    Bytes bad = file;
    Put32(bad, 0, 0x12345678);
    Check(!Read(bad, &p, &why), "another container is refused");
    bad = file;
    Put32(bad, 4, 0);
    Check(!Read(bad, &p, &why), "a block's wrong mark is refused");
    bad = file;
    Put32(bad, 8, 0x7fffffff);
    Check(!Read(bad, &p, &why), "a packed size past the end is refused");
    bad = file;
    Put32(bad, 12, 40000);
    Check(!Read(bad, &p, &why), "a block that does not unpack to its size is refused");
    bad = file;
    Put32(bad, 12, 100);
    Check(!Read(bad, &p, &why), "a block that unpacks to more than it says is refused (nothing grows)");
    bad = file;
    bad[20] ^= 0xff; // inside the first block's stored data length
    Check(!Read(bad, &p, &why), "a block whose data is broken is refused");

    struct Wrong {
        size_t at;
        uint32_t value;
        int bytes;
        const char *what;
    };
    const size_t n = m.stream.size();
    const Wrong wrong[] = {
        {0, 0x12, 2, "another main version is refused"},
        {n - 570, 2, 2, "item 134's version"},
        {m.q17, 5, 2, "item 17's version"},
        {m.q17 - 148, 12, 4, "a month past 11"},
        {m.q17 + 28, 229, 4, "a map wider than 228"},
        {m.q13 + 11065, 4, 4, "item 13's city not item 0's"},
    };
    for (const Wrong &w : wrong) {
        Made bent = m;
        if (w.bytes == 2) {
            Put16(bent.stream, w.at, static_cast<uint16_t>(w.value));
        }
        else {
            Put32(bent.stream, w.at, w.value);
        }
        Check(!Read(Container(bent.stream), &p, &why), w.what);
    }
    Made shorter = m;
    shorter.stream.resize(kTail + kQ17 + kQ13 + 40);
    Check(!Read(Container(shorter.stream), &p, &why), "a stream too short for the tail is refused");

    // The walk from the start: the made stream's head is not a real one, so the walk fails and the preview is read
    // the fallback way; a walk over any bytes ends without reading past them.
    const bool walked = es::Read(file.data(), file.size(), &p, &why, &emperor::save_walk::Walk);
    Check(walked && p.plainBuildings && p.cityBySearch && !why.empty(),
          ("a walk that fails: read the fallback way (" + why + ")").c_str());
    int walks = 0;
    uint32_t seed = 12345;
    for (int k = 0; k < 2000; ++k) {
        Bytes junk(2 + (k * 37) % 4000);
        for (unsigned char &c : junk) {
            seed = seed * 1103515245 + 12345;
            c = static_cast<unsigned char>(seed >> 16);
        }
        // Mostly valid tags at the start: the main version, item 0's and item 1's version words.
        if (junk.size() > 60) {
            Put16(junk, 0, 0x13);
            Put16(junk, 2, 6);
            Put16(junk, 45, 2);
        }
        es::Walked out;
        if (emperor::save_walk::Walk(junk, &out, &why)) {
            ++walks;
        }
    }
    Check(walks == 0, "a walk over random bytes fails (and reads nothing past them)");
}

// The table's own copy for the writer below (save_walk.cpp's structs).
namespace table {
enum class Op : uint8_t { Ver, Skip, Call, Obj, FlagObj, LenBytes, CountObjs, Repeat, CountCall, FlagCall, Str, FlagStr, CountStr };
struct WalkOp {
    Op op;
    uint32_t a, b;
};
struct WalkProc {
    uint32_t fn;
    uint16_t first, count;
};
struct WalkClass {
    const char *name;
    uint16_t proc;
};
struct WalkItem {
    int item;
    uint32_t proc, size;
};
#include "games/emperor/save_walk_table.inc"
} // namespace table

// Every class the game can write by name in the walk's part of a save: the classes of the exe derived from the base of
// each list that have a CreateObject. A save with one that the table lacks has all its buildings drawn alike.
const char *const kGoals[] = {
    "cAlliedCitiesGoal", "cConquerGoal", "cEntertainmentGoal", "cGoalBase", "cHomageGoal", "cHousingGoal",
    "cMenagerieGoal", "cMonumentGoal", "cPopulationGoal", "cSurvivalTimeGoal", "cTimeLimitGoal",
    "cTradingPartnersGoal", "cTreasuryGoal", "cYearlyProductionGoal", "cYearlyProfitGoal",
};
const char *const kBuildings[] = {
    "Building", "HouseBldg", "cAcrobatSchool", "cAcupuncturistBldg", "cAdminCity", "cBronzewareMaker",
    "cCarpentersGuild", "cCavalryFort", "cCeramistsGuild", "cChariotFort", "cClayPit", "cConfucianAcademy", "cCrop",
    "cCrossbowFort", "cDramaSchool", "cEntertainmentBldg", "cEntertainmentSquare", "cEntertainmentVenue", "cFarm",
    "cFarmHold", "cFarmInfo", "cFerryBldg", "cFieldCrop", "cFillBldg", "cFishingQuay", "cFloweringTrees", "cGateHouse",
    "cGoodReligiousBldg", "cGuildShop", "cHerbalistBldg", "cHuntersTent", "cIndustrialBldg", "cInfantryFort",
    "cInspectorBldg", "cIrrigationPump", "cJadeCarver", "cKiln", "cLaborersGuild", "cLacquerwareMaker", "cLoggingShed",
    "cMarket", "cMasonsGuild", "cMillBldg", "cMoneyPrinter", "cMonumentBldg", "cMultipleCropHold", "cMusicSchool",
    "cOrchard", "cOrchardHold", "cPalace", "cPaperMaker", "cPond", "cPrivateGarden", "cReligiousBldg", "cResGate",
    "cResWall", "cResourceBldg", "cSaltMine", "cSculptureBldg", "cShuMint", "cSiegeFort", "cSingleCropHold",
    "cSmelter", "cSoloField", "cStall", "cStoneQuarry", "cTaiChiPark", "cTaxOffice", "cTheatre", "cTower",
    "cTradingQuay", "cTradingStation", "cWarehouse", "cWatchtower", "cWaysidePavilion", "cWeaponsmith", "cWeaver",
    "cWellBldg",
};
const char *const kFigures[] = {
    "Figure", "cAlligatorFig", "cAnimalFig", "cAntelopeFig", "cArcherTroop", "cCatapultTroop", "cCavalryTroop",
    "cChariotTroop", "cEmissaryDude", "cEnemyArcher", "cEnemyCatapult", "cEnemyCavalry", "cEnemyChariot", "cEnemyHero",
    "cEnemyTroop", "cFriendlyHero", "cGobiBearFig", "cPandaBearFig", "cPheasantFig", "cSalamanderFig", "cTigerFig",
    "cTowerSentry", "cTroop", "cVultureFig", "cWallGuy", "cWildPigFig",
};

// Writes items 0..10 as the game does, each list with the objects asked for: two of every class, the first with the
// class's name and the second with its number. Everything else is 0 or empty.
struct Writer {
    Bytes d = {0x13, 0};
    std::vector<std::string> numbered = {""}; // the archive's numbers, from 1: a class's name, or "" for an object
    std::vector<const char *> list;           // what the next list holds
    bool known = true;                        // every class asked for is in the table
    int slots = -1;                           // in the list of buildings: the next slot
    bool fresh = false;                       // the version words as before the game has read a save
    std::vector<int> types;                   // the type written into each slot (-1: a plain Building)

    void Zeros(size_t n) { d.resize(d.size() + n); }
    void Word(uint32_t v)
    {
        d.push_back(static_cast<unsigned char>(v));
        d.push_back(static_cast<unsigned char>(v >> 8));
    }
    void Proc(uint32_t p)
    {
        const table::WalkProc &pr = table::kProcs[p];
        for (int i = 0; i < pr.count; ++i) {
            const table::WalkOp &op = table::kOps[pr.first + i];
            switch (op.op) {
            case table::Op::Ver: Word(op.a == 0xffffffff ? 0 : fresh && op.b ? op.b : op.a); break;
            case table::Op::Skip: Zeros(op.a); break;
            case table::Op::Call: Proc(op.a); break;
            case table::Op::Obj: Zeros(2); break;
            case table::Op::FlagObj:
            case table::Op::FlagCall:
            case table::Op::FlagStr: Zeros(1); break;
            case table::Op::LenBytes:
            case table::Op::CountCall:
            case table::Op::Str:
            case table::Op::CountStr: Zeros(4); break;
            case table::Op::Repeat:
                for (uint32_t k = 0; k < op.a; ++k) {
                    Proc(op.b);
                }
                break;
            case table::Op::CountObjs: {
                const std::vector<const char *> now = std::move(list);
                list.clear();
                Add32(d, static_cast<uint32_t>(2 * now.size()));
                for (int round = 0; round < 2; ++round) {
                    for (const char *name : now) {
                        Object(name);
                    }
                }
                break;
            }
            }
        }
    }
    void Object(const char *name)
    {
        size_t number = 1;
        while (number < numbered.size() && numbered[number] != name) {
            ++number;
        }
        if (number < numbered.size()) {
            Word(0x8000 | static_cast<uint32_t>(number));
        }
        else {
            Word(0xffff);
            Word(0);
            Word(static_cast<uint32_t>(std::strlen(name)));
            d.insert(d.end(), name, name + std::strlen(name));
            numbered.push_back(name);
        }
        numbered.push_back("");
        const size_t at = d.size();
        bool found = false;
        for (const table::WalkClass &c : table::kClasses) {
            if (std::strcmp(c.name, name) == 0) {
                Proc(c.proc);
                found = true;
            }
        }
        if (!found) {
            Zeros(200);
            std::printf("not in the table: %s\n", name);
        }
        known = known && found;
        if (slots >= 0 && found) {
            const bool used = std::strcmp(name, "Building") != 0;
            types.push_back(used ? 100 + slots : -1);
            Put16(d, at + table::kBuildingTypeAt, static_cast<uint16_t>(100 + slots));
            Put32(d, at + table::kBuildingSlotAt, static_cast<uint32_t>(slots));
            ++slots;
        }
    }
};

template <size_t N> std::vector<const char *> All(const char *const (&names)[N]) { return {names, names + N}; }

Writer WriteHead(const std::vector<const char *> &goals, const std::vector<const char *> &buildings,
                 const std::vector<const char *> &figures, bool fresh = false)
{
    Writer w;
    w.fresh = fresh;
    for (const table::WalkItem &item : table::kItems) {
        w.list = item.item == 2 ? goals : item.item == 7 ? buildings : item.item == 8 ? figures : std::vector<const char *>();
        w.slots = item.item == 7 ? 0 : -1;
        if (item.proc == 0xffffffff) {
            w.Zeros(item.size);
        }
        else {
            w.Proc(item.proc);
        }
    }
    return w;
}

void EveryClass()
{
    const Writer w = WriteHead(All(kGoals), All(kBuildings), All(kFigures));
    Check(w.known && std::size(table::kClasses) == std::size(kGoals) + std::size(kBuildings) + std::size(kFigures),
          "the table has every class the game can write there, and no other");
    es::Walked walked;
    std::string why;
    const bool ok = emperor::save_walk::Walk(w.d, &walked, &why);
    Check(ok && walked.slotsRead && walked.citiesRead, ("a save with two objects of every class is walked whole (" + why + ")").c_str());
    Check(walked.buildingCount == 2 * std::size(kBuildings) && walked.figureCount == 2 * std::size(kFigures),
          "the lengths of its two lists");
    bool same = walked.slots.size() == w.types.size();
    for (size_t i = 0; same && i < w.types.size(); ++i) {
        same = walked.slots[i].used == (w.types[i] >= 0) && (w.types[i] < 0 || walked.slots[i].type == w.types[i]);
    }
    Check(same, "each building's type, whatever its class");

    // The same before the game has read a save: four version objects still hold their first value then (0x41fbc0's
    // argument at 0x4bf250, 0x4bf170, 0x507380 and 0x507330), not the one a load sets (0x41fc00's).
    const struct {
        uint32_t fn, set, first;
    } kTwo[] = {{0x4c05c0, 2, 1}, {0x4c21e0, 1, 2}, {0x5095c0, 1, 2}, {0x507a10, 1, 2}};
    size_t two = 0, right = 0;
    for (const table::WalkProc &pr : table::kProcs) {
        for (int i = 0; i < pr.count; ++i) {
            const table::WalkOp &op = table::kOps[pr.first + i];
            two += op.op == table::Op::Ver && op.b != 0;
            for (const auto &t : kTwo) {
                right += op.op == table::Op::Ver && pr.fn == t.fn && op.a == t.set && op.b == t.first;
            }
        }
    }
    Check(two == std::size(kTwo) && right == std::size(kTwo), "the version words with two values, and no other");
    const Writer f = WriteHead(All(kGoals), All(kBuildings), All(kFigures), true);
    const bool freshOk = f.d != w.d && emperor::save_walk::Walk(f.d, &walked, &why);
    Check(freshOk && walked.buildingCount == 2 * std::size(kBuildings) && walked.figureCount == 2 * std::size(kFigures),
          ("a save made before the game has read one is walked whole (" + why + ")").c_str());

    // A class the game does not have: in each of the three lists the walk stops there, and says which.
    const std::vector<const char *> other = {"cNoSuchClass"};
    const Bytes goal = WriteHead(other, All(kBuildings), All(kFigures)).d;
    const Bytes building = WriteHead(All(kGoals), other, All(kFigures)).d;
    const Bytes figure = WriteHead(All(kGoals), All(kBuildings), other).d;
    auto stops = [&](const Bytes &d) {
        return !emperor::save_walk::Walk(d, &walked, &why) && why.find("cNoSuchClass") != std::string::npos && !walked.citiesRead;
    };
    Check(stops(goal) && !walked.slotsRead && walked.buildingCount == 0 && stops(building) && !walked.slotsRead &&
              walked.buildingCount == 0,
          "an unknown goal or building: no buildings, and no length");
    Check(stops(figure) && walked.slotsRead && walked.buildingCount == 2 * std::size(kBuildings) && walked.figureCount == 0,
          "an unknown figure: the buildings are read all the same");
}

int DumpFiles(int argc, char **argv)
{
    const std::string dir = argv[2];
    bool plain = false, stop8 = false;
    int bad = 0;
    for (int i = 3; i < argc; ++i) {
        if (std::strcmp(argv[i], "--plain") == 0) {
            plain = true;
            continue;
        }
        if (std::strcmp(argv[i], "--stop8") == 0) { // the walk stops in item 8: buildings read, the city searched
            stop8 = true;
            continue;
        }
        FILE *in = std::fopen(argv[i], "rb");
        if (!in) {
            std::printf("%s: cannot open\n", argv[i]);
            ++bad;
            continue;
        }
        Bytes data;
        unsigned char buf[65536];
        size_t got;
        while ((got = std::fread(buf, 1, sizeof buf, in)) > 0) {
            data.insert(data.end(), buf, buf + got);
        }
        std::fclose(in);
        std::string name = argv[i];
        const size_t slash = name.find_last_of("/\\");
        name = name.substr(slash == std::string::npos ? 0 : slash + 1);
        name = name.substr(0, name.rfind('.')) + (plain ? ".fallback" : "");
        sp::Preview p;
        std::string why;
        es::Walk_fn stopping = [](const std::vector<unsigned char> &s, es::Walked *o, std::string *w) {
            return emperor::save_walk::WalkStoppingAt(s, o, w, 8);
        };
        const es::Walk_fn walk = plain ? nullptr : stop8 ? stopping : &emperor::save_walk::Walk;
        if (!es::Read(data.data(), data.size(), &p, &why, walk)) {
            std::printf("%s: no preview (%s)\n", name.c_str(), why.c_str());
            ++bad;
            continue;
        }
        FILE *out = std::fopen((dir + "\\" + name + ".tiles.txt").c_str(), "wb");
        if (!out) {
            ++bad;
            continue;
        }
        sp::Dump(p, out);
        std::fclose(out);
        std::printf("%s: %d x %d%s%s\n", name.c_str(), p.mapWidth, p.mapHeight, why.empty() ? "" : "; ", why.c_str());
    }
    return bad == 0 ? 0 : 1;
}

// The lists' lengths as the walk reads them (games/emperor/save_svx refuses a file with longer lists than it has room
// for): 0 where the walk did not get past a list.
int CountsOf(int argc, char **argv)
{
    int bad = 0;
    for (int i = 2; i < argc; ++i) {
        Bytes data(1u << 26), stream;
        FILE *in = std::fopen(argv[i], "rb");
        data.resize(in ? std::fread(data.data(), 1, data.size(), in) : 0);
        if (in) {
            std::fclose(in);
        }
        std::string why;
        es::Walked walked;
        const bool ok = es::Unpack(data.data(), data.size(), &stream, &why) &&
                        emperor::save_walk::Walk(stream, &walked, &why);
        std::printf("%s: buildings %u figures %u%s%s\n", argv[i], static_cast<unsigned>(walked.buildingCount),
                    static_cast<unsigned>(walked.figureCount), ok ? "" : "; ", ok ? "" : why.c_str());
        bad += !ok;
    }
    return bad == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc >= 3 && std::strcmp(argv[1], "--dump") == 0) {
        return DumpFiles(argc, argv);
    }
    if (argc >= 3 && std::strcmp(argv[1], "--counts") == 0) {
        return CountsOf(argc, argv);
    }
    if (argc >= 2 && std::strcmp(argv[1], "--minimap") == 0) {
        auto read = [](const unsigned char *d, size_t n, sp::Preview *p, std::string *why) {
            return es::Read(d, n, p, why, &emperor::save_walk::Walk);
        };
        return sp::MinimapFiles(argc, argv, read, &es::MinimapSetup, 0);
    }
    Checks();
    EveryClass();
    std::printf(g_failed ? "%d FAILED\n" : "all passed\n", g_failed);
    return g_failed ? 1 : 0;
}
