// The places of a fixed size into which Emperor.exe (SHA-256 6373328b...3c0e) copies its texts without a look at their lengths, and
// which texts go into each together (core/lang/text_room.h). Found by following every use of a text to where it is copied
// (strcpy, strcat, sprintf, written out by the compiler); the sizes are to the function's return address, or to the next address the
// code uses. Copies that are given a size are not here.
//
// A tag in a text ("[amount]") is counted as it is written.
#pragma once

#include "core/lang/text_room.h"

#include <iterator>

namespace emperor::language {

inline constexpr short kToEnd = core::lang::text_room::kAll;

inline constexpr core::lang::text_room::Row kTextRoomRows[] = {
    // On the stack: past the end is the return address, or other values of the function.
    // The festivals (0x410710): "%s %d %s %s", "%s %s", and those with the year and its animal
    {260, 15, false, {{58, 55, 56}, {58, 0, kToEnd}, {58, 57, 57}}},
    {260, 3, false, {{58, 37, 37}, {58, 60, 61}, {58, 44, 44}}},
    {260, 15, false, {{58, 37, 37}, {58, 38, 38}, {58, 44, 44}}},
    {260, 45, false, {{58, 37, 37}, {58, 38, 38}, {58, 61, 61}, {58, 39, 39}, {58, 42, 42}, {58, 43, 43}}},
    {260, 45, false, {{58, 45, 45}, {58, 46, 46}, {25, 0, kToEnd, 2}}},
    {260,
     36,
     false,
     {{58, 0, kToEnd}, {25, 0, kToEnd, 2}, {58, 63, 63}}},
    // The state of the city (0x412f80): "%d %s %d %s", "%s %d %s", "%s %s", "%d %s"
    {260, 27, false, {{56, 35, 36}, {56, 37, 38}}},
    {260, 14, false, {{56, 58, 58}, {56, 59, 60}}},
    {260, 13, false, {{56, 39, 42}, {56, 62, 63, 1, true}, {56, 68, 69, 1, true}}},
    {260, 2, false, {{56, 53, 57}, {56, 80, 84, 1, true}, {56, 52, 52}, {56, 65, 66, 1, true}, {56, 77, 79, 1, true}}},
    {260, 2, false, {{56, 70, 70}, {56, 71, 75}}},
    // A tomb or a hero's place (0x5aa0d0), a building's lines (0x5a8f30, 0x4090f0, 0x53c020, 0x5547c0)
    {260, 3, false, {{59, 36, 37}, {185, 0, 11}}},
    // A palace (0x509994), "%s %d %s"
    {260, 14, false, {{103, 14, 14}, {103, 15, 15}}},
    {260, 13, false, {{98, 0, kToEnd}}},
    {260, 13, false, {{59, 0, kToEnd}}},
    {260, 5, false, {{54, 26, 27}, {23, 0, kToEnd}, {54, 28, 29}}},
    {260, 15, false, {{133, 10, 12}}},
    {260, 30, false, {{51, 84, 85}, {8, 0, kToEnd, 2}}},
    // The cities (0x47ac00, 0x47e060, 0x5834f0), "%s (%s)"; a walker (0x5a3430); a battle's message with the city's name (0x4fe840)
    {260, 10, false, {{174, 0, kToEnd}, {21, 0, kToEnd}}},
    {260, 36, false, {{174, 0, kToEnd}}}, // a name a player gives
    {260,
     5,
     false,
     {{129, 0, kToEnd},
      {21, 0, kToEnd},
      {331, 0, kToEnd, 1, true},
      {64, 0, kToEnd}}},
    {260, 40, false, {{177, 0, kToEnd}}},
    // A crop's months (0x4c09a5, 0x4c0a28), "%s %s.": the crop's group comes from the caller (0x4c0ab1 ..)
    {260,
     3,
     false,
     {{160, 0, kToEnd},
      {109, 8, 9},
      {110, 8, 9, 1, true},
      {111, 8, 9, 1, true},
      {112, 8, 9, 1, true},
      {113, 8, 9, 1, true},
      {114, 8, 9, 1, true},
      {115, 8, 9, 1, true},
      {116, 8, 9, 1, true},
      {117, 8, 9, 1, true}}},
    // The list of events (0x498e94): the kind, and the names of the next row cut to 40 bytes; those (0x499300)
    {100, 47, false, {{156, 0, kToEnd}}},
    {200, 30, false, {{23, 0, 32, 3}, {34, 0, 2, 1, true}, {185, 0, 11, 1, true}, {84, 0, 8, 1, true}, {64, 69, 78, 1, true}}},
    // The missions (0x50aebf, 0x55e31f, 0x5616bf, 0x5616e4)
    {128, 40, false, {{148, 38, 38}}},
    {256, 13, false, {{148, 21, 21}, {148, 40, 40, 1, true}}},
    // The side panel and others with more room (0x411230, 0x411890, 0x449091, 0x49bf2a, 0x5084b9, 0x5abd13)
    {384, 14, false, {{199, 59, 71}, {28, 0, kToEnd, 1, true}}},
    {500, 10, false, {{199, 75, 77, 2}, {199, 0, kToEnd}, {23, 0, kToEnd, 2}}},
    {500, 20, false, {{25, 0, kToEnd, 2}, {20, 0, 1}}},
    {200, 13, false, {{44, 139, 139}}},
    {500, 15, false, {{105, 0, kToEnd}, {8, 0, kToEnd}}},
    {1000, 28, false, {{60, 0, kToEnd}, {8, 0, kToEnd}}},
    {1000, 28, false, {{50, 0, kToEnd}, {8, 0, kToEnd}}},
    {1000, 13, false, {{61, 12, 12}}},
    // A theater (0x48c4c0), "%s %s%s %i %s.", a walker (0x5a4286), the end of the game's help (0x52a6d3)
    {1000, 20, false, {{82, 8, 16, 3}, {8, 21, 21}}},
    {1000, 5, false, {{129, 0, kToEnd, 3}, {28, 0, kToEnd, 2}}},
    {1000, 13, false, {{28, 0, kToEnd}, {64, 19, 19}, {23, 0, kToEnd}}},
    {1000, 300, false, {{5, 112, 112}}},

    // In the game's data: past the end are its variables.
    // A name offered to a new player (0x407991, 0x10de0e4)
    {32, 1, false, {{197, 0, kToEnd}}},
    // The name of the player's city in the record of a mission (0x5b481f): the player's name comes after it. Not the names of peoples
    // and empires (115 .. 118, 122, 125), which no player has.
    {32, 1, false, {{21, 0, 114}, {21, 119, 121, 1, true}, {21, 123, 124, 1, true}, {21, 126, kToEnd, 1, true}}},
    // What an editor's new mission starts with (0x53cf4c, 0xc5cb0c; 0x53cf7e, 0xc5cb4c)
    {64, 1, false, {{44, 37, 37}}},
    {520, 1, false, {{44, 38, 38}}},
    // A year (0x55be04, 0x12a3de8), "%d %s"
    {52, 13, false, {{8, 38, 39}}},
    // "<a building>: <city>" (0x5e07a5, 0x5e0811, 0x1e50968; 0x5dbab8, 0x5dbaf0, 0x13f8b1c)
    {200, 34, false, {{28, 0, kToEnd}}},
    {200,
     3,
     false,
     {{28, 0, kToEnd},
      {21, 0, kToEnd},
      {331, 0, kToEnd, 1, true}}},
    // A meal (0x546131, 0x11924b0), a banner (0x551a97, 0x11a26d0), a city's object (0x490a97), the main menu's boxes (0x5ed916,
    // 0x5ed9e9)
    {260, 60, false, {{188, 0, kToEnd, 2}, {97, 27, 27}}},
    {260, 2, false, {{138, 0, kToEnd, 2}}},
    {260, 1, false, {{174, 0, 0}}},
    {260, 1, false, {{333, 0, kToEnd}}},
    // The hints of an overlay (0x50f675, 0x10be7d8), its lines divided by "@L": what a house needs (0x588fb0), a building's problems
    // (0x58ccd0) and the others
    {500, 20, false, {{66, 1, 1}, {23, 0, kToEnd, 6}}},
    {500, 15, false, {{66, 4, 4}, {66, 5, 5}, {66, 6, 6}, {66, 7, 7}, {66, 8, 8}, {66, 9, 9}, {66, 10, 10}}},
    {500,
     17,
     false,
     {{66, 4, 4}, {66, 9, 9}, {66, 10, 10}, {66, 11, 11}, {66, 12, 12}, {66, 13, 13}, {66, 14, 15}}},
    {500, 40, false, {{66, 0, kToEnd, 2}}},
};

// The titles of a campaign and its mission, copied into a record of the best scores: the mission's to +0x40 (0x5b47a4), then the
// campaign's to +0x60 (0x5b47d0), and at +0x80 the record's numbers start. A mission's title of over 31 bytes only loses its end to the
// campaign's title; up to 63 it reaches nothing else. The messages are those the game's campaign files name; the ones between them are
// shown after a victory, and their titles are not copied. A campaign or mission without a message has a name its author typed.
inline constexpr core::lang::text_room::Titles kTitleRooms[] = {
    {350, 650, 50, 32}, {350, 650, 2, 64}, {651, 663, 2, 64}, {700, 714, 2, 64}};
inline constexpr core::lang::text_room::Rooms kTextRooms{kTextRoomRows, static_cast<int>(std::size(kTextRoomRows)), nullptr, kTitleRooms,
                                                         static_cast<int>(std::size(kTitleRooms))};

} // namespace emperor::language
