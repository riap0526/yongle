// Writing a save file so that a player never loses the one that was there: the new bytes go to "<file>.tmp" in the
// same folder, are flushed, read back and compared byte by byte, and only then take the file's place in one step
// (MoveFileEx with REPLACE_EXISTING and WRITE_THROUGH: on the same volume the file is either the old one or the new one,
// never a part of either). Any step that fails removes the temporary file and leaves the old file as it was.
//
// Paths are the game's (ANSI, core/save/file_names); the texts in why and for the log have them in UTF-8.
//
// Threads: the game thread (the failure set for a test is a global).
#pragma once

#include "core/save/patience.h"

#include <cstddef>
#include <string>
#include <vector>

namespace core::save::replace {

// The steps, for the log and for the tests that make one of them fail.
// Fault: not a step of the write; the game layer's writer faults on purpose (a hardware exception), to test what
// follows when a feature is switched off after a fault.
enum class Step { None, Part, Create, Write, Flush, ReadBack, Backup, Replace, Fault };
const char *StepName(Step s);

// A test makes this step fail once it is reached (Step::None: none). Step::Part is the game layer's own step (the
// file the game writes for us), asked with Failing.
void SetFailForTest(Step s);
// The step named by the environment variable IMPRESSIONS_SAVE_FAIL ("part", "create", "write", "flush", "readback",
// "backup", "replace", "fault"; anything else or none: Step::None). For the automatic runs that check what a player sees.
Step FailFromEnvironment();
bool Failing(Step s);

using core::save::Patience;

// Whether the file is there and longer than this many bytes.
bool LongerThan(const std::string &path, unsigned long long most);

// The whole file, at most most bytes. False: it cannot be opened or read, or is longer (why says which). patience, when
// given: opening it is tried again while another program has it.
bool ReadAll(const std::string &path, size_t most, std::vector<unsigned char> *out, std::string *why,
             Patience *patience = nullptr);
// Its first bytes (fewer when the file is shorter). False: it cannot be opened.
bool ReadStart(const std::string &path, size_t count, std::vector<unsigned char> *out);
bool Exists(const std::string &path);

// A save kept open while the game reads it. Both games empty the city before they open the file, and go on without one
// when they cannot: so the file is opened here first, as the game opens it (for reading, the others may read too),
// and stays open until the game is done, and no other program can take it for itself in between.
class Held {
public:
    enum class State { Open, NotThere, InUse };
    Held() = default;
    ~Held() { Close(); }
    Held(const Held &) = delete;
    Held &operator=(const Held &) = delete;
    // InUse: it is there and cannot be opened (why). alone: the game opens it for itself alone, which our own handle
    // would stop: only tried that way, and closed again.
    State Open(const std::string &path, bool alone, std::string *why);
    void Close();

private:
    void *handle_ = nullptr;
};

// How long each step of a Write took, in milliseconds (for the log: what a save costs on top of the game's own).
struct Times {
    double write = 0;    // creating the temporary file and writing it
    double flush = 0;    // FlushFileBuffers and closing it
    double readBack = 0; // reading it back and comparing
    double replace = 0;  // the backup copy, when asked, and the move into place
};

// Milliseconds since an earlier Now(): QueryPerformanceCounter.
double Now();

// The file at path copied to "<path>.bak" (the copy replaces an older one), or to "<path>.bad" when another program has
// the .bak for more than a moment: what is to take the file's place is not given up for that. False: neither can be made
// (why).
bool KeepCopy(const std::string &path, Patience *patience, std::string *why);

// Deletes what an earlier write may have left at path; waits when another program has it.
void ClearAway(const std::string &path, Patience *patience);

// Writes bytes as path, as described above. backup: when path is there, KeepCopy first; failing that fails the whole
// write. False: why says which step and why, the old file is as it was. times,
// when given, gets each step's time. patience: the save's, when it has other steps that may wait.
bool Write(const std::string &path, const std::vector<unsigned char> &bytes, bool backup, std::string *why,
           Times *times = nullptr, Patience *patience = nullptr);

// The file at from again as to, for the game to read (through Write). False: why says why, nothing is left of it.
bool Copy(const std::string &from, const std::string &to, size_t most, bool *read, std::string *why);

// The other file of the same name (the save in the other format), after a save: removed for good (a file that
// is among the older copies: core/save/autosave MayGo), or into the Recycle Bin (one the player saved over). Returns
// what happened, for the log; a drive without a Recycle Bin keeps the file.
std::string RemoveOther(const std::string &path, bool recycle);
// A test: told of the path, and the file deleted, instead of the Recycle Bin (nullptr: the real one).
void SetRecycleForTest(void (*recycle)(const std::string &path));

} // namespace core::save::replace
