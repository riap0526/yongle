// The save window's preview of an Emperor save (core/options/save_preview), read from the file alone: no game address
// is read and no game function called, so it runs on any thread (the save window reads on a thread of its own).
//
// A save (Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e) is the game's zlib container: a DWORD 0xFEDCBAAA, then blocks
// (DWORD 0xABCDEFFF, packed size, unpacked size, one zlib stream each) around one MFC archive stream written by
// game_serialize 0x52fda0, item after item. The items from 21 to the end have lengths fixed by the code, so the
// preview's words and the minimap's grids are found from the end of the stream; the city's record and each
// building's type lie in items whose length changes, and are found by reading the items before them.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "core/options/save_minimap_sg3.h"
#include "core/options/save_preview.h"

namespace emperor::save_preview {

// What marks a file of our own format (core/save/svx, written by games/emperor/save_svx) as this game's.
constexpr char kSvxMark[] = "YONGLE  ";

// The buildings of item 7 as the minimap needs them, and where the 22 cities of item 10 start (by reading up to them).
struct Walked {
    struct Slot {
        bool used = false; // a building (not the plain Building class of an empty slot)
        short type = 0;    // +0x14
        short tint = 0;    // +0x4e
    };
    std::vector<Slot> slots; // item 7's objects, slot by slot
    size_t cities = 0;       // the stream offset of the first of the 22 city records
    // The lengths written before the lists of items 7 and 8 (0: the walk did not get past the list).
    size_t buildingCount = 0, figureCount = 0;
    // How far the walk got: the buildings once item 7 was read whole (each building's own slot number checked), the
    // cities once item 11 was reached. A walk that stops in item 8 still gives the buildings.
    bool slotsRead = false, citiesRead = false;
};

// A walk of the stream from its start (save_walk.cpp); false (why) when it did not reach item 11 (out tells what it
// read before it stopped).
using Walk_fn = bool (*)(const std::vector<unsigned char> &stream, Walked *out, std::string *why);

// False when the file is not a save this version reads (why: the reason, for the log). A file of our own format: the
// game's save inside it is read, also a city's past the game's counts (the walk follows its longer lists). walk: nullptr reads without it
// (every building tile drawn with the same picture, the city's record found by its shape), as when the walk fails.
bool Read(const unsigned char *data, size_t size, core::options::save_preview::Preview *out, std::string *why,
          Walk_fn walk);

// The minimap's pictures (core/options/save_minimap_sg3): the interface pack in the game's folder gameDir (ending in
// '\'), the building types' table read with read32 (a DWORD of the game at an address: the game's own memory, or the
// exe's file in the offline test).
core::options::save_minimap::Sg3Setup MinimapSetup(const std::wstring &gameDir, uint32_t (*read32)(uint32_t address));

// The whole stream unpacked (for the walk's tests).
bool Unpack(const unsigned char *data, size_t size, std::vector<unsigned char> *stream, std::string *why);

} // namespace emperor::save_preview
