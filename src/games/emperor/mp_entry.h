// The main menu's Multiplayer Scenarios button: shown in red, and a click only opens the game's own box (one OK
// button) saying that multiplayer is not supported. None of our features are made or tested for multiplayer, and
// some (larger limits, the new save format) would make one player's game differ from the others'. Without our DLL
// the button is the game's own again; nothing is saved.
//
// Two changes, both or neither: the menu's drawing call for the button texts (the red font for this one) and the
// button's left-click handler in the menu's button table. When a byte does not match, or our code fails, the button
// stays (or becomes again) the game's own, and the log says why.
//
// Threads: the game thread (the main menu's drawing and input).
#pragma once

namespace emperor::mp_entry {

// Checks the game's bytes and makes both changes (logged). False: the button stays the game's.
bool Attach();

// Both changes are in place and the feature is on.
bool Active();

} // namespace emperor::mp_entry
