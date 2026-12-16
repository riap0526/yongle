// What the save window shows of a selected save (Yongle and Pericles): the city, the date, the population and funds,
// the campaign or adventure and the city's minimap, read from the file without the game.
//
// The game layer reads its own format into a Preview (games/<game>/save_preview); nothing here knows a game. A Preview
// holds no game address and no picture: each minimap tile is what the game's own minimap would choose for it (a
// picture group and the picture after its first one, or a building type), so a file can be read on a thread of ours
// that never touches the game, and the pictures are looked up later on the game thread.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace core::options::save_preview {

// One tile of the minimap, before any picture is looked up.
struct Tile {
    enum Kind : uint8_t {
        None = 0,     // nothing drawn (a building's other tiles, a tile the game leaves as it is)
        Group = 1,    // the picture `add` after the first of the game's minimap picture group `value`
        Building = 2, // the main tile of a building of type `value`: its minimap picture by the game's table
    };
    enum Flags : uint8_t {
        Tint = 1,     // Building: drawn in the warning color (the game's tint flag on the building is set)
        NoPicture = 2, // Building: the alternative picture when the type has none (the tile's terrain flag)
    };
    uint8_t kind = None;
    uint8_t add = 0;   // Group: the picture after the group's first
    uint8_t size = 0;  // Building: 0 one tile, 1..4 the picture n further drawn n higher, 5 four pictures
    uint8_t flags = 0;
    uint16_t value = 0; // Group: the group; Building: the type
    uint8_t rule = 0;  // which of the game's rules chose it (logs and tests)
};

// Tile::rule of a tile outside the map's edge (both games number their minimap's rules from it).
constexpr uint8_t kRuleEdge = 1;

struct Preview {
    // The city's name: a text of the game's group 21 (cityText >= 0), or the string stored in the save.
    int cityText = -1;
    std::string city;
    std::string campaign; // the campaign (Yongle) or adventure (Pericles), as stored
    int mission = 0;      // the mission's number (Pericles), 0 when there is none
    int year = 0;         // as stored: negative before the common era
    int month = 0;        // 0..11
    int population = 0;
    int funds = 0;
    // The map: width x height tiles, centred in the game's 228 x 228 grid. tiles holds them row by row (y, then x)
    // in the order the game's minimap draws them (a building's picture covers the tiles drawn before it).
    int mapWidth = 0, mapHeight = 0;
    int rotation = 0; // the view's direction when saved: 0 (north), 2, 4, 6 (the games' own numbers)
    std::vector<Tile> tiles;
    unsigned gameFlags = 0; // what else the game layer needs to look the pictures up (its own bits)
    // What could not be read the usual way (logged; the preview is still shown).
    bool plainBuildings = false; // every building tile drawn with the same picture (its type was not read)
    bool cityBySearch = false;   // the city's record found by its shape, not by reading up to it
};

} // namespace core::options::save_preview
