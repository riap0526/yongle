// Writing a save file so that a player never loses the one that was there: the new bytes go to "<file>.tmp" in the
// same folder, are flushed, read back and compared byte by byte, and only then take the file's place in one step
// (MoveFileEx with REPLACE_EXISTING and WRITE_THROUGH: on the same volume the file is either the old one or the new one,
// never a part of either). Any step that fails removes the temporary file and leaves the old file as it was.
//
// The game's own file functions take ANSI paths; so do these (the paths come from the game).
//
// Threads: the game thread (the failure set for a test is a global).
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace core::save::replace {

// The steps, for the log and for the tests that make one of them fail.
enum class Step { None, Part, Create, Write, Flush, ReadBack, Backup, Replace };
const char *StepName(Step s);

// A test makes this step fail once it is reached (Step::None: none). Step::Part is the game layer's own step (the
// file the game writes for us), asked with Failing.
void SetFailForTest(Step s);
// The step named by the environment variable IMPRESSIONS_SAVE_FAIL ("part", "create", "write", "flush", "readback",
// "backup", "replace"; anything else or none: Step::None). For the automatic runs that check what a player sees.
Step FailFromEnvironment();
bool Failing(Step s);

// The whole file, at most most bytes. False: it cannot be opened or read, or is longer (why says which).
bool ReadAll(const std::string &path, size_t most, std::vector<unsigned char> *out, std::string *why);
// Its first bytes (fewer when the file is shorter). False: it cannot be opened.
bool ReadStart(const std::string &path, size_t count, std::vector<unsigned char> *out);
bool Exists(const std::string &path);

// Writes bytes as path, as described above. backup: when path is there, it is copied to "<path>.bak" first (the copy
// replaces an older one; failing to make it fails the whole write). False: why says which step and why, the old file
// is as it was.
bool Write(const std::string &path, const std::vector<unsigned char> &bytes, bool backup, std::string *why);

// The other file of the same name (the save in the other format), after a save: removed for good (a name the game
// writes by itself, so that it never reads an older one), or into the Recycle Bin (a name the player gave). Returns
// what happened, for the log; a drive without a Recycle Bin keeps the file.
std::string RemoveOther(const std::string &path, bool recycle);

} // namespace core::save::replace
