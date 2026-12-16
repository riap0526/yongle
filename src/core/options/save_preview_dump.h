// A Preview as text, for the offline tests: the words, the map's size and one line per tile in drawing order (the same
// lines a reference reader can write, so the two can be compared line by line). Also the offline tests' minimap
// drawing: the game's exe read as it is loaded (the building types' table) and the drawn pixels written out.
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/options/save_minimap.h"
#include "core/options/save_minimap_sg3.h"
#include "core/options/save_preview.h"

namespace core::options::save_preview {

inline void Dump(const Preview &p, FILE *f)
{
    std::fprintf(f, "map %d %d\n", p.mapWidth, p.mapHeight);
    if (p.cityText >= 0) {
        std::fprintf(f, "city text %d\n", p.cityText);
    }
    else {
        std::fprintf(f, "city str %s\n", p.city.c_str());
    }
    std::fprintf(f, "campaign %s\n", p.campaign.c_str());
    std::fprintf(f, "mission %d\nyear %d\nmonth %d\npopulation %d\nfunds %d\nflags %u\n", p.mission, p.year, p.month,
                 p.population, p.funds, p.gameFlags);
    std::fprintf(f, "rotation %d\n", p.rotation);
    for (const Tile &t : p.tiles) {
        std::fprintf(f, "tile %u %u %u %u %u %u\n", t.rule, t.kind, t.value, t.add, t.size, t.flags);
    }
}

inline bool ReadWhole(const char *path, std::vector<unsigned char> *out)
{
    FILE *in = std::fopen(path, "rb");
    if (!in) {
        return false;
    }
    out->clear();
    unsigned char buf[65536];
    size_t got;
    while ((got = std::fread(buf, 1, sizeof buf, in)) > 0) {
        out->insert(out->end(), buf, buf + got);
    }
    std::fclose(in);
    return true;
}

// An exe's sections placed at their addresses, for reading the game's static tables without the game.
class ExeImage {
public:
    bool Load(const char *path)
    {
        std::vector<unsigned char> f;
        if (!ReadWhole(path, &f) || f.size() < sizeof(IMAGE_DOS_HEADER)) {
            return false;
        }
        const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(f.data());
        if (dos->e_lfanew <= 0 || static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS32) > f.size()) {
            return false;
        }
        const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS32 *>(f.data() + dos->e_lfanew);
        base_ = nt->OptionalHeader.ImageBase;
        image_.assign(nt->OptionalHeader.SizeOfImage, 0);
        const auto *s = IMAGE_FIRST_SECTION(nt);
        for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
            const DWORD n = s[i].SizeOfRawData < s[i].Misc.VirtualSize ? s[i].SizeOfRawData : s[i].Misc.VirtualSize;
            if (s[i].PointerToRawData + static_cast<size_t>(n) <= f.size() &&
                s[i].VirtualAddress + static_cast<size_t>(n) <= image_.size()) {
                std::memcpy(&image_[s[i].VirtualAddress], f.data() + s[i].PointerToRawData, n);
            }
        }
        return true;
    }
    uint32_t Read32(uint32_t address) const
    {
        uint32_t v = 0;
        const size_t at = address - base_;
        if (address >= base_ && at + 4 <= image_.size()) {
            std::memcpy(&v, &image_[at], 4);
        }
        return v;
    }

private:
    uint32_t base_ = 0;
    std::vector<unsigned char> image_;
};

// The canvas's part r as "<w> <h>\n" and then the RGB565 pixels (little-endian), for the reference's comparison.
inline bool WritePixels(const std::string &path, const std::vector<uint16_t> &canvas, const save_minimap::Rect &r)
{
    std::vector<uint16_t> part;
    save_minimap::Crop(canvas, r, &part);
    FILE *f = std::fopen(path.c_str(), "wb");
    if (!f) {
        return false;
    }
    std::fprintf(f, "%d %d\n", r.w, r.h);
    const bool ok = std::fwrite(part.data(), 2, part.size(), f) == part.size();
    std::fclose(f);
    return ok;
}

// The box the reference minimap tools crop their picture to: the map's tiles and the edge's pictures around them.
// extraRow: one row more at the bottom (the Pericles tool's).
inline save_minimap::Rect ReferenceBox(const Preview &p, int extraRow)
{
    const int n = save_minimap::kGrid, ox = (n - p.mapWidth) / 2, oy = (n - p.mapHeight) / 2;
    const int l = ox - oy + n - 1 - p.mapHeight, t = ox + oy - 6;
    const int r = ox - oy + n + 1 + p.mapWidth, b = ox + oy + p.mapWidth + p.mapHeight + extraRow;
    return save_minimap::Rect{l, t, r - l, b - t};
}

using ReadForTest_fn = bool (*)(const unsigned char *data, size_t size, Preview *out, std::string *why);
using SetupForTest_fn = save_minimap::Sg3Setup (*)(const std::wstring &gameDir, uint32_t (*read32)(uint32_t));

inline ExeImage g_testExe;

// test_save_preview --minimap <dir> <game dir> <exe> <file...>: each file's minimap drawn with the game's own pictures
// into <dir>\<name>.minimap (the reference tool's box) and <dir>\<name>.inside (what the save window shows), for a
// pixel by pixel comparison with the reference drawing. Returns the number of files not drawn.
inline int MinimapFiles(int argc, char **argv, ReadForTest_fn read, SetupForTest_fn setup, int extraRow)
{
    if (argc < 6 || !g_testExe.Load(argv[4])) {
        std::printf("--minimap <dir> <game dir> <exe> <file...>: the exe cannot be read\n");
        return 1;
    }
    const std::string dir = argv[2];
    std::string game = argv[3];
    if (!game.empty() && game.back() != '\\' && game.back() != '/') {
        game += '\\';
    }
    const std::wstring gameW(game.begin(), game.end());
    save_minimap::Sg3Art art(setup(gameW, [](uint32_t a) { return g_testExe.Read32(a); }));
    if (!art.Open()) {
        std::printf("the game's picture pack cannot be read\n");
        return 1;
    }
    int bad = 0;
    for (int i = 5; i < argc; ++i) {
        std::vector<unsigned char> data;
        std::string name = argv[i];
        const size_t slash = name.find_last_of("/\\");
        name = name.substr(slash == std::string::npos ? 0 : slash + 1);
        name = name.substr(0, name.rfind('.'));
        Preview p;
        std::string why;
        if (!ReadWhole(argv[i], &data) || !read(data.data(), data.size(), &p, &why)) {
            std::printf("%s: no preview (%s)\n", name.c_str(), why.c_str());
            ++bad;
            continue;
        }
        const DWORD t0 = GetTickCount();
        std::vector<uint16_t> canvas;
        save_minimap::Render(p, art, &canvas);
        const DWORD t1 = GetTickCount();
        const save_minimap::Rect in = save_minimap::Inside(p), box = ReferenceBox(p, extraRow);
        if (!WritePixels(dir + "\\" + name + ".minimap", canvas, box) ||
            !WritePixels(dir + "\\" + name + ".inside", canvas, in)) {
            ++bad;
            continue;
        }
        std::printf("%s: map %dx%d, drawn in %lu ms; inside %d,%d %dx%d (in the reference box: %d,%d)\n", name.c_str(),
                    p.mapWidth, p.mapHeight, t1 - t0, in.x, in.y, in.w, in.h, in.x - box.x, in.y - box.y);
    }
    return bad;
}

} // namespace core::options::save_preview
