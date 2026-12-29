// Reads an Emperor save's stream from its start up to item 11 (games/emperor/save_preview's Walk_fn): each building's
// type in item 7 and where the 22 cities of item 10 start. The stream is one MFC archive (game_serialize 0x52fda0):
// objects are written with CArchive::WriteObject (a null, a new class with its name, a class or an object written
// before, by one number counted from the start of the archive), each followed by its class's Serialize. Every
// class the game can write there is in save_walk_table.inc, read from the exe; a class or a version word it does not
// know ends the walk (the preview then reads without it). Any thread.
#pragma once

#include <string>
#include <vector>

#include "games/emperor/save_preview.h"

namespace emperor::save_walk {

bool Walk(const std::vector<unsigned char> &stream, save_preview::Walked *out, std::string *why);

// For the tests: the walk made to stop when it reaches item stopAt, as a class it does not know there would.
bool WalkStoppingAt(const std::vector<unsigned char> &stream, save_preview::Walked *out, std::string *why, int stopAt);

} // namespace emperor::save_walk
