// The player's record, save\<name>.dat: the last save, which Resume Campaign in the campaign menu opens, and the emperor's
// sign (the rest of it is the same for everybody: nothing in the game changes it). The game opens it for itself alone, only
// once, and ends with an error when that fails. It is read when a player is chosen, which the start does too, and written
// after every save of a city: just when a virus scanner or a backup looks at the files of the save.
//
// Here others may read it meanwhile, and one in use is waited for, about a second. When that is not enough:
// - to write: the record is left out this time. The city is saved already, the file stays as it was, and the next save
//   writes the record again.
// - to read: the record is an empty one, as before any player was read. That one is never written over what the file has:
//   until the file is read after all (the player chosen again, the game started again), a save only puts its own name in.
#pragma once

#include <cstddef>

namespace emperor::player_file {

// Start-up. A function that is not the known one stays the game's own (logged).
void Attach();

// ---- The offline test ----
using File_fn = int(__fastcall *)(void *record, void *, const char *path); // __thiscall(path), ret 4
constexpr size_t kRecordSize = 0x9fa4 + 0x1db0;
// The record's parts in the order of the file, after its two bytes for the version. The path of the last save comes before
// the sign there, and after it in the record.
struct Part {
    size_t at, size; // in the record
};
constexpr Part kLastSave{0x9ea4, 0x100}, kSign{0x9ea0, 4};
constexpr Part kParts[] = {{0, 0x8b10}, {0x8b10, 4}, {0x8b14, 0x1388}, {0x9e9c, 4}, kLastSave, kSign, {0x9fa4, 0x1db0}};
int ReadForTest(void *record, const char *path, File_fn game);
int WriteForTest(void *record, const char *path, int sign, File_fn game);
void ResetForTest(); // as in another run
bool ShareForTest(); // only the patch of the game's open

} // namespace emperor::player_file
