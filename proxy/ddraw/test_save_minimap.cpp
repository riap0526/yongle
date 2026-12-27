// Offline test of core/options/save_minimap and core/options/save_preview_loader (no DLL, no game): the minimap's
// drawing with a fake Art (a building of each size, the warning colour, a type without a picture, one in a pack not
// read, pictures past the canvas's edge), the painters' Blit and Fill (clipped, 555), and the reading of previews:
// the wait before a file is read, the cache, a file changed since it was listed, a file another program holds open,
// "Reading..." on a slow file read on the reading thread, the eight kept, and a fault on the reading thread switching
// the preview off with the process going on.
#include "core/diag/guard.h"
#include "core/options/save_minimap.h"
#include "core/options/save_preview_loader.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace sm = core::options::save_minimap;
namespace sp = core::options::save_preview;
namespace pl = core::options::save_preview_loader;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-76s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) ++g_failures;
}

// Pictures: group g's picture n is 2 x 1 of colour (g << 4 | n); a building type t's picture n is (n + 1) x (n + 1)
// of colour 0x1000 + t * 16 + n. Type 7 has none; type 8 is in another pack.
class FakeArt : public sm::Art {
public:
    std::vector<std::vector<uint16_t>> kept;
    bool Group(int group, int add, sm::Picture *out) override
    {
        kept.emplace_back(2, static_cast<uint16_t>(group << 4 | add));
        *out = sm::Picture{kept.back().data(), 2, 1};
        return true;
    }
    Found Building(int type, int add, unsigned, sm::Picture *out) override
    {
        if (type == 7) return Found::None;
        if (type == 8) return Found::Elsewhere;
        const int w = add + 2, h = add + 1;
        kept.emplace_back(static_cast<size_t>(w) * h, static_cast<uint16_t>(0x1000 + type * 16 + add));
        kept.back()[0] = sm::kTransparent; // a transparent corner
        *out = sm::Picture{kept.back().data(), w, h};
        return Found::Picture;
    }
    int NoPictureGroup() const override { return 0x3a; }
};

uint16_t At(const std::vector<uint16_t> &c, int x, int y)
{
    return c[static_cast<size_t>(y) * sm::kCanvas + x];
}

sp::Tile GroupTile(int group, int add)
{
    sp::Tile t;
    t.kind = sp::Tile::Group;
    t.value = static_cast<uint16_t>(group);
    t.add = static_cast<uint8_t>(add);
    t.rule = 3;
    return t;
}

sp::Tile BuildingTile(int type, int size, int flags = 0)
{
    sp::Tile t;
    t.kind = sp::Tile::Building;
    t.value = static_cast<uint16_t>(type);
    t.size = static_cast<uint8_t>(size);
    t.flags = static_cast<uint8_t>(flags);
    t.rule = 30;
    return t;
}

void Minimap()
{
    // An 8 x 8 map in the middle of the grid: offset 110. Tile (i, j) of the map is grid (110 + i, 110 + j), drawn at
    // (i - j + 227, 220 + i + j). A building's picture n is n + 2 x n + 1 with a transparent top left pixel.
    sp::Preview p;
    p.mapWidth = p.mapHeight = 8;
    p.tiles.assign(64, GroupTile(0x46, 1));
    auto tile = [&](int i, int j) -> sp::Tile & { return p.tiles[static_cast<size_t>(j) * 8 + i]; };
    tile(0, 0).kind = sp::Tile::None;                      // (227, 220): not drawn
    tile(2, 2) = BuildingTile(3, 0);                       // (227, 224): one tile
    tile(6, 1) = BuildingTile(3, 2, sp::Tile::Tint);       // (232, 227): picture 2 (4 x 3) two higher, tinted
    tile(1, 6) = BuildingTile(7, 0, sp::Tile::NoPicture);  // (222, 227): a type without a picture
    tile(5, 5) = BuildingTile(8, 0);                       // (227, 230): a type in another pack
    tile(7, 7) = BuildingTile(4, 5);                       // (227, 234): picture 2 four times around
    FakeArt art;
    std::vector<uint16_t> c;
    sm::Render(p, art, &c);
    Check(c.size() == static_cast<size_t>(sm::kCanvas) * sm::kCanvas, "minimap: the canvas");
    Check(At(c, 227, 220) == sm::kTransparent && At(c, 228, 220) == sm::kTransparent &&
              At(c, 228, 221) == (0x46 << 4 | 1) && At(c, 229, 221) == (0x46 << 4 | 1),
          "minimap: a tile not drawn; the next tile's two pixels a row lower and a pixel right");
    Check(At(c, 227, 224) == sm::kTransparent && At(c, 228, 224) == 0x1000 + 3 * 16,
          "minimap: a building of one tile: its picture's first two pixels, transparent left out");
    Check(At(c, 233, 225) == ((0x1000 + 3 * 16 + 2) & sm::kTint) && At(c, 234, 226) == ((0x1000 + 3 * 16 + 2) & sm::kTint) &&
              At(c, 235, 227) == (0x46 << 4 | 1) &&
              At(c, 232, 225) == (0x46 << 4 | 1),
          "minimap: a building of size 2: picture 2 two higher, tinted, under the tiles after it in its row");
    Check(At(c, 222, 227) == (0x3a << 4 | 0x37) && At(c, 223, 227) == (0x3a << 4 | 0x37),
          "minimap: a type without a picture: the game's no-picture tile (+ 0x37 with the tile's flag)");
    Check(At(c, 227, 230) == sm::kTransparent && At(c, 228, 230) == sm::kTransparent,
          "minimap: a type in a pack not read: nothing drawn");
    const uint16_t four = 0x1000 + 4 * 16 + 2;
    Check(At(c, 231, 229) == four && At(c, 231, 235) == four && At(c, 228, 232) == four && At(c, 234, 232) == four &&
              At(c, 230, 229) != four,
          "minimap: a building of size 5: picture 2 at (+3, -5), (+3, +1), (0, -2), (+6, -2)");

    // Pictures past the canvas: a map in the grid's corner.
    sp::Preview edge;
    edge.mapWidth = edge.mapHeight = 228;
    edge.tiles.assign(228 * 228, BuildingTile(5, 4));
    std::vector<uint16_t> e;
    sm::Render(edge, art, &e);
    Check(e.size() == static_cast<size_t>(sm::kCanvas) * sm::kCanvas, "minimap: pictures past the edge are clipped");
    sp::Preview bad;
    bad.mapWidth = 3;
    bad.mapHeight = 3;
    bad.tiles.resize(5);
    sm::Render(bad, art, &e);
    Check(At(e, 227, 3) == sm::kTransparent, "minimap: a preview whose tiles do not fit its size draws nothing");

    const sm::Rect r = sm::Inside(edge);
    sp::Preview big;
    big.mapWidth = big.mapHeight = 226;
    big.tiles.resize(226 * 226);
    const sm::Rect b = sm::Inside(big);
    Check(b.x == 114 && b.y == 114 && b.w == 228 && b.h == 227 && r.w == 230,
          "minimap: the part shown of the largest map: 228 x 227 from (114, 114)");

    // Blit and Fill: clipped, 555 when the screen is not 565.
    std::vector<uint16_t> screen(8 * 4, 0);
    auto *dest = reinterpret_cast<unsigned char *>(screen.data());
    const uint16_t px[4] = {0xffff, sm::kTransparent, 0x07e0, 0xf800};
    sm::Blit(dest, 16, 8, 4, true, 7, 3, px, 2, 2, 2);
    Check(screen[3 * 8 + 7] == 0xffff && screen[2 * 8 + 7] == 0, "blit: clipped at the right and the bottom");
    sm::Blit(dest, 16, 8, 4, false, -1, 0, px, 2, 2, 2);
    Check(screen[0] == 0 && screen[8] == 0x7c00, "blit: clipped at the left; 555 (red 0xf800 -> 0x7c00)");
    sm::Blit(dest, 16, 8, 4, false, 2, 0, px, 2, 2, 2);
    Check(screen[2] == 0x7fff && screen[3] == 0 && screen[10] == 0x03e0, "blit: transparent left out; green in 555");
    sm::Fill(dest, 16, 8, 4, true, 6, -1, 5, 2, 0x1234);
    Check(screen[6] == 0x1234 && screen[7] == 0x1234 && screen[8 + 6] == 0, "fill: clipped");
}

// The loader. A save here is a text file: "GOOD" (a 2 x 2 map), "BAD" (no preview), "SLOW" (waits for g_release),
// "CRASH" (a fault).
std::atomic<int> g_reads{0};
std::atomic<bool> g_release{false};

bool FakeRead(const unsigned char *data, size_t size, sp::Preview *out, std::string *why)
{
    ++g_reads;
    const std::string s(reinterpret_cast<const char *>(data), size);
    if (s == "SLOW") {
        while (!g_release.load()) {
            Sleep(5);
        }
    }
    if (s == "CRASH") {
        volatile int *nothing = nullptr;
        *nothing = 1;
    }
    if (s == "BAD") {
        *why = "not a save";
        return false;
    }
    out->mapWidth = out->mapHeight = 2;
    out->tiles.assign(4, sp::Tile{});
    out->city = s;
    return true;
}

const char *kDir = "test_save_minimap_tmp\\";

struct File {
    std::string path;
    uint64_t written = 0, size = 0;
};

File Write(const char *name, const char *text)
{
    File f;
    f.path = std::string(kDir) + name;
    HANDLE h = CreateFileA(f.path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD put = 0;
    WriteFile(h, text, static_cast<DWORD>(std::strlen(text)), &put, nullptr);
    CloseHandle(h);
    WIN32_FILE_ATTRIBUTE_DATA a{};
    GetFileAttributesExA(f.path.c_str(), GetFileExInfoStandard, &a);
    f.written = (static_cast<uint64_t>(a.ftLastWriteTime.dwHighDateTime) << 32) | a.ftLastWriteTime.dwLowDateTime;
    f.size = (static_cast<uint64_t>(a.nFileSizeHigh) << 32) | a.nFileSizeLow;
    return f;
}

pl::State Ask(const File &f, unsigned now, std::shared_ptr<pl::Done> *d)
{
    pl::Want(std::wstring(f.path.begin(), f.path.end()), f.written, f.size, now); // ASCII
    return pl::Get(now, d);
}

void Loader()
{
    CreateDirectoryA("test_save_minimap_tmp", nullptr);
    pl::SetSynchronousForTest(true);
    Check(!pl::Available(), "loader: not available before the game layer attaches");
    pl::Attach(pl::Game(&FakeRead, sm::Sg3Setup(L"test_save_minimap_tmp\\none.sg3", 0, 0x3a, 1, {}, {}, {})));
    Check(pl::Available(), "loader: available after it");
    const File good = Write("good.sav", "GOOD"), bad = Write("bad.sav", "BAD");
    std::shared_ptr<pl::Done> d;
    Check(Ask(good, 1000, &d) == pl::State::Waiting && g_reads == 0, "loader: a file just selected is not read yet");
    Check(Ask(good, 1149, &d) == pl::State::Waiting && g_reads == 0, "loader: ... nor before 150 ms");
    Check(Ask(good, 1150, &d) == pl::State::Ready && g_reads == 1 && d && d->ok && d->preview.city == "GOOD",
          "loader: read at 150 ms");
    Check(d->mapW == 2 + 2 + 2 && d->mapH == 3 + 2 && d->map.front() == pl::kFrameColour,
          "loader: the minimap's part with a line around it (no pictures: the pack is missing)");
    Check(Ask(bad, 2000, &d) == pl::State::Waiting, "loader: another file waits again");
    Check(Ask(bad, 2200, &d) == pl::State::Ready && !d->ok && d->why == "not a save", "loader: a file with no preview");
    Check(Ask(good, 3000, &d) == pl::State::Ready && g_reads == 2, "loader: a file read before: ready at once, not read again");
    File changed = good;
    changed.size = 99;
    Check(Ask(changed, 4000, &d) == pl::State::Waiting && Ask(changed, 4200, &d) == pl::State::Ready && !d->ok &&
              d->why == "changed since the list was made",
          "loader: a file changed since it was listed: no preview");
    // Another program holds the file open for writing (sharing reading and deleting): still read.
    const File held = Write("held.sav", "GOOD");
    HANDLE h = CreateFileA(held.path.c_str(), GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(Ask(held, 5000, &d) == pl::State::Waiting && Ask(held, 5200, &d) == pl::State::Ready && d->ok,
          "loader: a file another program has open is read");
    CloseHandle(h);
    Check(DeleteFileA(held.path.c_str()) != 0, "loader: and can be deleted after (not kept open)");
    pl::Want(std::wstring(), 0, 0, 6000);
    Check(pl::Get(6000, &d) == pl::State::Nothing, "loader: no file selected: nothing");

    // Eight kept: nine files read, the first is read again.
    std::vector<File> many;
    unsigned now = 10000;
    for (int i = 0; i < 9; ++i) {
        many.push_back(Write(("many" + std::to_string(i) + ".sav").c_str(), "GOOD"));
        Ask(many.back(), now, &d);
        Ask(many.back(), now + 200, &d);
        now += 1000;
    }
    const int before = g_reads;
    Check(Ask(many[8], now, &d) == pl::State::Ready && g_reads == before, "loader: the last ones kept");
    Check(Ask(many[0], now + 1000, &d) == pl::State::Waiting, "loader: the ninth from last is not kept");

    // On the reading thread: Reading... after 0.5 s, then ready.
    pl::SetSynchronousForTest(false);
    const File slow = Write("slow.sav", "SLOW");
    const unsigned t0 = 20000;
    Check(Ask(slow, t0, &d) == pl::State::Waiting && Ask(slow, t0 + 200, &d) == pl::State::Waiting,
          "loader thread: waiting while the file is read");
    Check(Ask(slow, t0 + 600, &d) == pl::State::Reading, "loader thread: Reading after 0.5 s");
    g_release = true;
    pl::State s = pl::State::Reading;
    for (int i = 0; i < 400 && s != pl::State::Ready; ++i) {
        Sleep(5);
        s = Ask(slow, t0 + 700, &d);
    }
    Check(s == pl::State::Ready && d->ok && d->preview.city == "SLOW", "loader thread: ready when read");

    // A fault on the reading thread: the preview is switched off, the process goes on.
    const File crash = Write("crash.sav", "CRASH");
    Ask(crash, 30000, &d);
    Ask(crash, 30200, &d);
    for (int i = 0; i < 400 && pl::Available(); ++i) {
        Sleep(5);
    }
    Check(!pl::Available() && !core::diag::Enabled(pl::Feature()),
          "loader thread: a fault switches the preview off (the process goes on)");
    Check(Ask(good, 31000, &d) == pl::State::Nothing, "loader thread: nothing from then on");

    WIN32_FIND_DATAA fd;
    HANDLE f = FindFirstFileA("test_save_minimap_tmp\\*.sav", &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            DeleteFileA((std::string(kDir) + fd.cFileName).c_str());
        } while (FindNextFileA(f, &fd));
        FindClose(f);
    }
    RemoveDirectoryA("test_save_minimap_tmp");
}

} // namespace

int main()
{
    core::diag::InstallExceptionLog();
    Minimap();
    Loader();
    std::printf("%s (%d failure(s))\n", g_failures ? "FAILED" : "PASSED", g_failures);
    return g_failures ? 1 : 0;
}
