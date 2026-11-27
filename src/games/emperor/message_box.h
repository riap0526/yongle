// The side panel's message box: as many messages as fit, one under another, each opening its own message when
// clicked (the game shows one at a time and opens that one wherever the box is clicked).
//
// The game's own drawing stays: it picks the messages, writes each one's date and text and puts them one under
// another; it only stops after one. Here it may go on, and each message is first measured: the first one that would
// pass the box's bottom is not drawn, nor any after it. The box's arrows, its scrolling, a new message bringing the
// box to the messages and the minimap are the game's. Nothing is saved; without our DLL the game is as before.
//
// Failure: every site is checked first and nothing is changed unless all are as expected (logged). A fault switches
// the feature off ("message box (games/emperor/message_box)"): the game's call is put back, the count shown at a time
// is the game's again and the game draws and clicks its one message.
#pragma once

#include "games/emperor/site.h"

namespace emperor::message_box {

// Pixels between two messages.
constexpr int kGap = 6;
// The box's rows kept free above its bottom edge (the game writes its message 5 pixels in from the box's top).
constexpr int kBottomMargin = 5;

// Checks the sites, installs the two hooks and redirects the game's call that draws a message. False (logged) when
// anything is not as expected: the game's own box then.
bool Attach();

// Offline tests: the detours by name; Attach without hooks (the sites are checked on the test's copy of the game and
// the call is redirected there); whether the feature is on.
const Detour *Detours(int *count);
bool AttachForTest();
bool ActiveForTest();

} // namespace emperor::message_box
