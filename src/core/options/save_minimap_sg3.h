// The minimap's pictures (core/options/save_minimap) read from the game's own picture packs on the player's computer,
// as the game loads them: a minimap group's first picture by the pack's group table, a building type's picture by the
// game's table (copied from the game by the game layer). Nothing here knows a game.
//
// Threads: one at a time (the save window's reading thread); the pictures read are kept.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/assets/sg3.h"
#include "core/options/save_minimap.h"

namespace core::options::save_minimap {

struct Sg3Setup {
    // A pack besides the interface pack, by the number the game's values give it (pack << 9 | group).
    struct Pack {
        int number;
        std::wstring path;
    };
    // While a preview's gameFlags has `flag`, a type whose table value is `from` has `to` instead (a game that changes
    // two buildings' pictures on some maps).
    struct Swap {
        unsigned flag;
        uint32_t from, to;
    };

    Sg3Setup(std::wstring pack, int groupShift, int noPictureGroup, int typePack, std::vector<uint32_t> types,
             std::vector<Pack> others, std::vector<Swap> swaps)
        : pack(std::move(pack)), groupShift(groupShift), noPictureGroup(noPictureGroup), typePack(typePack),
          types(std::move(types)), others(std::move(others)), swaps(std::move(swaps))
    {
    }
    std::wstring pack;  // the full path of the interface pack's .sg3 (the .555 beside it)
    int groupShift;     // the game's minimap group n is a pack's header group n + groupShift
    int noPictureGroup; // Art::NoPictureGroup
    int typePack;       // the interface pack's number in the game's values
    std::vector<uint32_t> types; // by building type: pack << 9 | header group; 0 or from 0x80000000: no picture
    std::vector<Pack> others;
    std::vector<Swap> swaps;
};

// A header group's first picture of a pack (the .sg3's full path), in RGB565 with kTransparent where it is clear and
// the game's green (see Sg3Art): for the preview's icons. false (logged) when it cannot be read.
bool ReadGroupPicture(const std::wstring &pack, int headerGroup, std::vector<uint16_t> *px, int *w, int *h);

class Sg3Art : public Art {
public:
    explicit Sg3Art(Sg3Setup setup) : setup_(std::move(setup)) {}
    // Reads the interface pack's index once (false, logged, when it cannot be read; then every picture is missing).
    bool Open();

    bool Group(int group, int add, Picture *out) override;
    Found Building(int type, int add, unsigned gameFlags, Picture *out) override;
    int NoPictureGroup() const override { return setup_.noPictureGroup; }

private:
    struct Image {
        std::vector<uint16_t> px;
        int w = 0, h = 0;
    };
    struct Opened {
        core::assets::Sg3Pack pack;
        bool ok = false;
    };
    Opened *Pack(int number); // nullptr: a pack not given
    bool At(int number, Opened &pack, int index, Picture *out);

    Sg3Setup setup_;
    std::map<int, std::unique_ptr<Opened>> packs_;      // opened so far, by number
    std::map<std::pair<int, int>, Image> images_;       // read so far (an empty one: not readable)
};

} // namespace core::options::save_minimap
