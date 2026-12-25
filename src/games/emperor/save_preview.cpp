// The preview of an Emperor save: see save_preview.h.
//
// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328bfc5c4886d9abc9544eb706e89e7d465b18176ea8205fe27aaee53c0e): the items'
// order and lengths from game_serialize 0x52fda0 and the serializers it calls; the places checked on every save at
// hand. The minimap's rules from minimap_draw 0x46e730, the branch outside the editor (0x46e9c0 onwards).
#include "games/emperor/save_preview.h"

#include <cstdint>
#include <cstring>

#include "core/options/zlib_inflate.h"
#include "core/save/svx.h"

namespace emperor::save_preview {
namespace {

namespace sp = core::options::save_preview;
using sp::Tile;

constexpr uint32_t kContainer = 0xfedcbaaa, kBlock = 0xabcdefff;
constexpr size_t kMaxBlock = 1u << 20, kMaxStream = 64u << 20;

// From the end of the stream (n its length): item 21 starts at n - kTail; items 17..20 are kItems17To20 long,
// items 14..16 152 bytes (year, month, 144), item 13 12,107 (player_city_serialize 0x593140: fixed writes).
constexpr size_t kTail = 2383192, kItems17To20 = 40942, kItems14To16 = 152, kItem13 = 12107;
constexpr size_t kItem37FromEnd = 927916; // item 37: 1,455,276 after item 21
constexpr size_t kItem17Fixed = 1461; // item 17's version word and fixed writes before its member at +0x5c4
constexpr size_t kCityIndexIn13 = 11065; // player_city_index (0x130f960 + 0x2b38) in item 13
constexpr size_t kCity = 15366;          // empire_city_serialize 0x43e370: fixed when saving
constexpr int kCities = 22;
constexpr int kGrid = 228;
// The grids after item 21's start (the save's items 21..133, written in this order; each 228 x 228 tiles).
constexpr size_t kEdge = 0;              // item 21 (0xfdcd70): & 0x40 a building's drawn tile
constexpr size_t kBuildingGrid = 51984;  // item 22 (0xfc3750): 2 bytes, the building's slot
constexpr size_t kTerrain = 155952;      // item 23 (0xf6a9e0): 4 bytes, the terrain flags
constexpr size_t kSize = 467856;         // item 25 (0xf9d620): & 0xf a building's drawn size
constexpr size_t kRandom = 571824;       // item 27 (0xf1e780)
constexpr size_t kGrid104 = 1666937;     // item 104 (0xe92dd0)
constexpr size_t kGrid112 = 1978948;     // item 112 (0xe9f8e0)
constexpr size_t kGrid133 = 2174686;     // item 133 (0xf37da0): 4 bytes, the low byte & 2

uint32_t U32(const unsigned char *p)
{
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

int32_t I32(const unsigned char *p)
{
    return static_cast<int32_t>(U32(p));
}

uint16_t U16(const unsigned char *p)
{
    uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}

int16_t I16(const unsigned char *p)
{
    return static_cast<int16_t>(U16(p));
}

bool Fail(std::string *why, const std::string &text)
{
    if (why) {
        *why = text;
    }
    return false;
}

Tile Group(int rule, int group, int add)
{
    Tile t;
    t.kind = Tile::Group;
    t.rule = static_cast<uint8_t>(rule);
    t.value = static_cast<uint16_t>(group);
    t.add = static_cast<uint8_t>(add);
    return t;
}

Tile Nothing(int rule)
{
    Tile t;
    t.rule = static_cast<uint8_t>(rule);
    return t;
}

// The terrain's picture for a tile without a building (T its terrain flags, r its random byte, and three more grids).
Tile Terrain(uint32_t T, unsigned r, unsigned g104, unsigned g112, unsigned g133)
{
    const uint32_t m = T & 0x97374be7;
    if (m == 0) {
        return Group(3, 0x46, r & 7);
    }
    if (m == 0x80) {
        return g112 < 100 ? Group(4, 0x30, g112 / 10 < 9 ? g112 / 10 : 9) : Group(4, 0x29, r & 7);
    }
    if (T & 0x104) {
        if (!(T & 0x100)) {
            if ((T & 4) && (T & 0x40)) {
                return Group(5, 0x2d, r & 3);
            }
            if (T & 0x4000000) {
                return Group(6, 0x33, r & 3);
            }
        }
        return Group(7, 0x2a, r & 3);
    }
    if (T & 1) {
        return Group(8, (g133 & 2) ? 0x2e : 0x2b, r & 3);
    }
    const uint32_t u = T & 0x300002;
    if (u == 0x100002) {
        return Group(9, 0x34, r & 3);
    }
    if (u == 0x200002) {
        return Group(10, 0x35, r & 3);
    }
    if (u != 0) {
        return Group(11, 0x2c, r & 3);
    }
    if (T & 0x20000) {
        return Group(12, 0x37, static_cast<int>(r & 1) + (g104 == 0xff ? 0 : g104 < 100 ? 4 : 3));
    }
    const struct {
        uint32_t bit;
        int rule, group;
    } kChain[] = {{0x10000, 13, 0x39}, {0x2000000, 14, 0x48}, {0x40000, 15, 0x38}, {0x4000, 16, 0x2f},
                  {0x200, 17, 0x36}, {0x40, 18, 0x2d}};
    for (const auto &c : kChain) {
        if (T & c.bit) {
            return Group(c.rule, c.group, r & 3);
        }
    }
    if (T & 0x20) {
        return Group(19, 0x3a, 0x32);
    }
    if (T & 0x10000000) {
        return Group(20, 0x3a, 0x37);
    }
    if (T & 0x800) {
        return Group(21, 0x31, r % 3);
    }
    if (T & 0x80000000) {
        return Group(22, 0x32, r & 3);
    }
    return Nothing(23);
}

// The 22 city records found by their shape before item 13: 22 records 15,366 bytes apart, each starting with the
// version word 15; the last such run. 0 when there is none.
size_t SearchCities(const std::vector<unsigned char> &d, size_t q13)
{
    const size_t span = kCity * kCities + 20000;
    const size_t lo = q13 > span ? q13 - span : 0;
    for (size_t q = q13; q-- > lo;) {
        int k = 0;
        while (k < kCities && q + k * kCity + 2 <= q13 && U16(&d[q + k * kCity]) == 15) {
            ++k;
        }
        if (k == kCities) {
            return q;
        }
    }
    return 0;
}

// The game's save inside a file of ours: the whole file checked, the pointers moved to it. A file of the game's own:
// left as it is. The extra routes of a larger city are not in the picture.
bool GameSaveIn(const unsigned char **data, size_t *size, std::string *why)
{
    namespace svx = core::save::svx;
    if (!*data || !svx::IsOurs(*data, *size, kSvxMark)) {
        return true;
    }
    svx::File f;
    std::string w;
    if (svx::Parse(*data, *size, kSvxMark, &f, &w) != svx::Check::Ok) {
        return Fail(why, "a file of ours that does not check out: " + w);
    }
    const svx::SectionView *game = nullptr;
    for (const svx::SectionView &s : f.sections) {
        if (s.kind == svx::Kind::Blocks) {
            if (game) {
                return Fail(why, "more than one save of the game in it");
            }
            game = &s;
        }
    }
    if (!game || game->packing != svx::Packing::Raw) {
        return Fail(why, "no save of the game in it");
    }
    *data = game->data;
    *size = game->size;
    return true;
}

} // namespace

bool Unpack(const unsigned char *data, size_t size, std::vector<unsigned char> *stream, std::string *why)
{
    if (!data || size < 4 || U32(data) != kContainer) {
        return Fail(why, "not the game's container");
    }
    // The blocks' headers first: the stream's length, every block inside the file.
    size_t total = 0;
    for (size_t pos = 4; pos < size;) {
        if (size - pos < 12 || U32(data + pos) != kBlock) {
            return Fail(why, "a block's header is wrong at " + std::to_string(pos));
        }
        const size_t packed = U32(data + pos + 4), unpacked = U32(data + pos + 8);
        if (packed > size - pos - 12 || unpacked > kMaxBlock || packed == 0) {
            return Fail(why, "a block's sizes are wrong at " + std::to_string(pos));
        }
        total += unpacked;
        if (total > kMaxStream) {
            return Fail(why, "too large");
        }
        pos += 12 + packed;
    }
    stream->assign(total, 0);
    size_t at = 0;
    for (size_t pos = 4; pos < size;) {
        const size_t packed = U32(data + pos + 4), unpacked = U32(data + pos + 8);
        const int got = core_zlib_inflate(data + pos + 12, static_cast<int>(packed), stream->data() + at,
                                          static_cast<int>(unpacked));
        if (got != static_cast<int>(unpacked)) {
            return Fail(why, "a block does not unpack at " + std::to_string(pos));
        }
        at += unpacked;
        pos += 12 + packed;
    }
    return true;
}

bool Read(const unsigned char *data, size_t size, sp::Preview *out, std::string *why, Walk_fn walk)
{
    std::vector<unsigned char> d;
    if (!GameSaveIn(&data, &size, why) || !Unpack(data, size, &d, why)) {
        return false;
    }
    const size_t n = d.size();
    if (n < kTail + kItems17To20 + kItems14To16 + kItem13 + 45) {
        return Fail(why, "stream too short (" + std::to_string(n) + ")");
    }
    const size_t i21 = n - kTail, q17 = i21 - kItems17To20, q13 = q17 - kItems14To16 - kItem13;
    const size_t member = q17 + kItem17Fixed, q20 = member + 18 + 1 + 4;
    // The version words met on the way, the month and the map's size: a save of another version, or not a save of
    // this game, fails one of them.
    const struct {
        bool ok;
        const char *what;
    } checks[] = {
        {U16(&d[0]) == 0x13, "the main version is not 0x13"},
        {U16(&d[2]) == 6, "item 0's version is not 6"},
        {U16(&d[n - 570]) == 1, "item 134's version is not 1"},
        {U16(&d[n - 480]) == 6, "item 135's version is not 6"},
        {U16(&d[q17]) == 6, "item 17's version is not 6"},
        {U16(&d[member]) == 1, "item 17's member's version is not 1"},
        {U16(&d[q20]) == 3, "item 20's version is not 3"},
        {I32(&d[q17 - 148]) >= 0 && I32(&d[q17 - 148]) <= 11, "the month is not 0..11"},
        {I32(&d[q17 + 28]) >= 1 && I32(&d[q17 + 28]) <= kGrid && I32(&d[q17 + 32]) >= 1 &&
             I32(&d[q17 + 32]) <= kGrid,
         "the map's size is not 1..228"},
        {I32(&d[q13 + kCityIndexIn13]) == I32(&d[37]), "the player's city differs between item 13 and item 0"},
    };
    for (const auto &c : checks) {
        if (!c.ok) {
            return Fail(why, c.what);
        }
    }

    sp::Preview p;
    p.year = I16(&d[q17 - 152]); // game_year: a word, stored in 4 bytes
    p.month = I32(&d[q17 - 148]);
    p.funds = I32(&d[q13 + 14]);      // player_cash (0x130f960 + 0x10)
    p.population = I32(&d[q13 + 38]); // player_population (+0x28)
    p.mapWidth = I32(&d[q17 + 28]);
    p.mapHeight = I32(&d[q17 + 32]);
    // Item 37 (0x115f720, the view's direction: 0, 2, 4, 6) is fixed too: n - 927,916.
    const int32_t rotation = I32(&d[i21 + kTail - kItem37FromEnd]);
    p.rotation = (rotation == 2 || rotation == 4 || rotation == 6) ? rotation : 0;
    const char *campaign = reinterpret_cast<const char *>(&d[q17 + 1112]); // the scenario's +0x461
    p.campaign.assign(campaign, strnlen(campaign, 64));

    Walked walked;
    std::string walkWhy;
    if (walk) {
        walk(d, &walked, &walkWhy);
    }
    const bool byFormat = walked.slotsRead;
    p.plainBuildings = !byFormat;
    size_t cities = 0;
    if (walked.citiesRead && walked.cities + kCity * kCities <= q13) {
        cities = walked.cities;
    }
    else {
        cities = SearchCities(d, q13);
        p.cityBySearch = true;
    }
    const int index = I32(&d[q13 + kCityIndexIn13]);
    if (cities != 0 && index >= 0 && index < kCities) {
        // A city: version word, +4, +5, +6, +7 (its name: a text of group 21, or 0xfe and the 32-byte string after).
        const unsigned char *r = &d[cities + index * kCity];
        if (r[5] == 0xfe) {
            p.city.assign(reinterpret_cast<const char *>(r + 6), strnlen(reinterpret_cast<const char *>(r + 6), 32));
        }
        else {
            p.cityText = r[5];
        }
    }

    // The minimap: the map centred in the 228 x 228 grid, row by row as the game draws it.
    const unsigned char *grid = &d[i21];
    const int ox = (kGrid - p.mapWidth) / 2, oy = (kGrid - p.mapHeight) / 2;
    p.tiles.reserve(static_cast<size_t>(p.mapWidth) * p.mapHeight);
    for (int y = oy; y < oy + p.mapHeight; ++y) {
        for (int x = ox; x < ox + p.mapWidth; ++x) {
            const int g = y * kGrid + x;
            const uint32_t T = U32(grid + kTerrain + 4 * g);
            if (T & 0x80000) { // outside the map's edge
                p.tiles.push_back(Group(1, 0x47, 0));
                continue;
            }
            const int b = I16(grid + kBuildingGrid + 2 * g);
            if (b != 0 && (T & 8)) {
                if (!byFormat) { // every tile of a building: the game's own picture for a building without one
                    p.tiles.push_back(Group(33, 0x3a, (T & 0x10000000) ? 0x37 : 0x3c));
                }
                else if (!(grid[kEdge + g] & 0x40)) {
                    p.tiles.push_back(Nothing(32)); // a building's other tile: its main tile's picture covers it
                }
                else if (b < 0 || static_cast<size_t>(b) >= walked.slots.size() || !walked.slots[b].used) {
                    p.tiles.push_back(Nothing(35)); // no building in that slot
                }
                else {
                    Tile t;
                    t.kind = Tile::Building;
                    t.rule = 30;
                    t.value = static_cast<uint16_t>(walked.slots[b].type);
                    t.size = grid[kSize + g] & 0xf;
                    t.flags = static_cast<uint8_t>((walked.slots[b].tint != 0 ? Tile::Tint : 0) |
                                                   ((T & 0x10000000) ? Tile::NoPicture : 0));
                    p.tiles.push_back(t);
                }
                continue;
            }
            p.tiles.push_back(Terrain(T, grid[kRandom + g], grid[kGrid104 + g], grid[kGrid112 + g],
                                      grid[kGrid133 + 4 * g]));
        }
    }
    if (why) {
        *why = !walk                                   ? "read without the walk"
               : byFormat && !p.cityBySearch          ? std::string()
               : byFormat                             ? "the city's record found by its shape (" + walkWhy + ")"
                                                      : "read without the walk (" + walkWhy + ")";
    }
    *out = std::move(p);
    return true;
}

// The minimap's pictures (minimap_draw 0x46e730): a group n is pak 1's group n, China_Interface.sg3's header group n
// (0x471b20); a building type's picture is the table at 0x820d30 (a DWORD per type, 0..0x10c: pak << 9 | group, < 1
// none; 0x46f4f0), whose values all name pak 1; a type without one draws group 0x3a + 0x37 or + 0x3c.
core::options::save_minimap::Sg3Setup MinimapSetup(const std::wstring &gameDir, uint32_t (*read32)(uint32_t address))
{
    constexpr uint32_t kTypes = 0x820d30;
    constexpr int kTypeCount = 0x10d;
    std::vector<uint32_t> types(kTypeCount);
    for (int t = 0; t < kTypeCount; ++t) {
        types[t] = read32(kTypes + 4u * t);
    }
    return core::options::save_minimap::Sg3Setup(gameDir + L"DATA\\China_Interface.sg3", 0, 0x3a, 1, std::move(types), {}, {});
}

} // namespace emperor::save_preview
