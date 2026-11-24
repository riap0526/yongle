// Tick trace: the same saved game run twice must give the same simulation, tick for tick. In trace mode the game
// layer runs a fixed number of ticks per frame (no real time), keeps every drawing from changing the game, and gives
// the simulation a random sequence of its own; this module then writes, for every tick, a hash of each block of the
// game's save and of the simulation's own random state, once when the tick starts and once when it ends, and every
// few ticks one hash per 4 KB page of the exe's whole .data section. Two such files are compared by a tool outside the
// DLL: the first tick that differs, in which block, and whether inside the tick or between two ticks.
//
// Only when the unattended smoke test's script asks for it (core/diag/autorun: the "trace" line) and the test runner
// gave the file to write (the environment variable IMPRESSIONS_TRACE, a full path). A player's start never has either:
// nothing here runs then. No setting, no panel item.
//
// Script (core/diag/autorun.h):
//   trace <ticks> [k <n>] [seed <n>] [pages <n>] [delay <ms>] [snapshot <tick>... | end]
//         <ticks> ticks are recorded from the first tick on; k ticks a frame (default 1); the simulation's random
//         sequence starts from seed (default 1); the pages every n ticks (default 100, and always at the last tick);
//         delay: this many ms more in every frame (changes only the real time, to show that it does not matter);
//         snapshot: the whole .data written at the start of those ticks ("end": the last tick).
//   trace poke <tick> <address> <xor>
//         at the start of that tick, before anything is recorded, one byte of .data is XORed with xor (1..255): a
//         planted difference the comparison must find (the counter-examples).
//   wait trace   until the last tick is recorded and the file is closed
//
// File: one line of JSON (what was run: exe, DLL, save, script, the settings above, the game's options, the save's
// block table and the fields of it not hashed, the .data range), then fixed-size binary records (the ticks, and the
// events outside them), then an end record. A file without the end record was cut short. Snapshots are written next to
// it, <file without .trace>.<tick>.snap.
//
// A fault in any of it switches the trace off (logged; the file is left without an end record, so the comparison
// refuses it) and the game goes on as without it. Game thread only. Nothing here knows a game: the game layer gives
// the block table and the rest through Game.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace core::diag::trace {

struct Poke {
    long tick;
    unsigned long address;
    unsigned value; // 1..255
};

// What the script asks for (autorun parses it).
struct Config {
    bool on = false;
    long ticks = 0;
    long perFrame = 1;
    unsigned long seed = 1;
    long pagesEvery = 100;
    long delayMs = 0;
    std::vector<long> snapshots;
    bool snapshotEnd = false;
    std::vector<Poke> pokes;
};

// One block of the game's save, as its descriptor table has it at run time: count records of size bytes at address
// (a pointer in this process).
struct Block {
    unsigned long address, size, count;
};

// A field of every record of one save block that is not hashed, because its value differs from run to run for a
// reason outside the game: "time" (a real-time clock reading; clock: where the game keeps the time of the current
// frame, so that the comparison can check the field against it in the snapshots) or "pointer" (an address of memory
// allocated at run time). Written into the header; the comparison prints them every time and checks them.
struct Mask {
    int block;
    unsigned long offset, size;
    const char *kind; // "time" or "pointer"
    unsigned long clock; // time: the game's address of its frame time (0 for a pointer)
    const char *why;
};

// What happens outside the ticks that the comparison must also find the same: the screen left the city (a message
// stops the ticks), the autorun's right click on it, the city screen again.
enum class Event { LeftCity = 1, RightClick = 2, BackInCity = 3, LeftClick = 4 };

// What the trace needs from the game. Every field must be given (the constructor takes them all).
struct Game {
    const char *name;      // e.g. "zeus"
    const char *options;   // how the game layer runs trace mode, one line for the file's header
    int (*blocks)(Block *out, int max); // the save's blocks now (run time); how many
    unsigned long dataLow, dataSize;    // the exe's .data (pointers in this process)
    long (*gameTicks)();   // the game's own tick counter
    int (*screen)();       // the game's screen number
    unsigned (*frame)();   // the game layer's frame number
    int (*speed)();        // the game speed, percent
    std::wstring settings; // our settings file (full path): its SHA-256 in the header (the pace's settings matter)
    std::vector<Mask> masks; // fields not hashed (empty: none)
    Game(const char *name_, const char *options_, int (*blocks_)(Block *, int), unsigned long dataLow_,
         unsigned long dataSize_, long (*gameTicks_)(), int (*screen_)(), unsigned (*frame_)(), int (*speed_)(),
         std::wstring settings_, std::vector<Mask> masks_)
        : name(name_), options(options_), blocks(blocks_), dataLow(dataLow_), dataSize(dataSize_),
          gameTicks(gameTicks_), screen(screen_), frame(frame_), speed(speed_), settings(std::move(settings_)),
          masks(std::move(masks_))
    {
    }
};

constexpr int kMaxBlocks = 512;
constexpr unsigned long kPage = 4096;

// From autorun, once its script is read (before the game's first frame).
void Configure(const Config &c);

// Whether the script asked for a trace (Configure with on), whatever happens later.
bool Requested();

// The settings asked for (valid when Requested).
const Config &Settings();

// From the game layer's attach, after autorun started: opens the file named by IMPRESSIONS_TRACE and checks the
// pokes against the .data range. True when trace mode is on from now on. When the script asked for a trace but this
// fails (no file, a poke outside .data), the trace is off (logged) and "wait trace" fails.
bool Attach(const Game &g);

// The game layer cannot run trace mode (why: logged). The trace stays off; "wait trace" fails.
void Refuse(const char *why);

// Trace mode on: the game layer runs its fixed pace and its other rules (also after the last tick is recorded, until
// the game ends: the script quits right after).
bool Active();

// Still recording (before the last tick).
bool Recording();

// Ticks a frame, the delay a frame, the simulation's random seed (from the script).
long PerFrame();
long DelayMs();
unsigned long Seed();

// At the start of a tick (before the game layer swaps anything in) and at its end (after the game's tick, before it
// puts anything back). random: the simulation's own random state (recorded and compared); other: the game's other
// random state (only logged). Each tick must have both, in this order.
void Entry(std::uint32_t random, std::uint32_t other);
void Exit(std::uint32_t random, std::uint32_t other);

// Something outside the ticks (autorun, on the game thread): an event record with the next tick's number, the game's
// tick count, the frame and the screen. Nothing when not recording.
void Note(Event e);

// The trace stops now (a rule of trace mode can no longer be kept, the game is ending): the file gets an end record
// with why unless the last tick was already recorded. Trace mode stays as it is if done, off otherwise.
void Stop(const char *why);

// "off" (not asked for), "waiting" (asked for, no tick yet), "recording", "done" (the end record written), "failed"
// (switched off or refused).
const char *State();

// 64-bit hash of size bytes (four 32-bit lanes; any change within one 4-byte word always changes it).
std::uint64_t Hash(const void *data, std::size_t size);

// The exe's .data section (from the loaded image's section table), for Game.
bool ExeDataSection(unsigned long *low, unsigned long *size);

// The replaced functions switched on in this run (core/reimpl), for the header: each switch name with its mode
// ("name=mode,..." sorted; "" when none), the SHA-256 of the count-only list ("" when none) and the range audit's N (0
// when off). Two runs that differ in these are compared only by the replacement comparison (one of them must have all
// three empty). From core/reimpl's attach, before the first tick (the header is written then).
void SetReimplFields(const std::string &reimpl, const std::string &countSha, long audit);

// Called once on the game thread when the last tick has been recorded (the end record written), before anything
// else runs: core/reimpl keeps its call counts of that moment. nullptr: none.
void SetDoneHook(void (*fn)());

// SHA-256 (64 hex digits) of a file, of a loaded module's file (nullptr: the exe), and the saved game on the command
// line (/sg=<path>: its full path and SHA-256); "" when there is none or it cannot be read. For the reports of other
// modules that must name the same run.
std::string FileSha256(const wchar_t *path);
std::string ModuleSha256(void *module);
void SaveOnCommandLine(std::string *path, std::string *sha);

// Offline tests: Attach with the file given (no environment variable, no file hashing of exe, DLL and save).
bool AttachForTest(const Config &c, const Game &g, const wchar_t *path);
// Offline tests: forget everything (as before Configure).
void ResetForTest();

} // namespace core::diag::trace
