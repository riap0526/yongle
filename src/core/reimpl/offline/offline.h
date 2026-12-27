// The offline comparison: our implementations of a game's functions against the exe's own machine code, call by call,
// in a test program (no game, no DLL). Nothing here knows a game: the exe's place, size and import table come from
// its PE headers, the functions from the game layer's registrations (core/reimpl/reimpl.h), their inputs from the
// game layer's generators.
//
// The exe has no relocations, so its image is put at its own base. A running process already has that range in use,
// so the program starts itself again, suspended, and reserves the range in the new process first (with write
// watching: the pages each side wrote are known exactly, without page protection or exception handling). It also
// reserves every free range below its own image as no-access, so a pointer of the game's into memory that is not in
// the image faults instead of reaching this program's memory.
//
// One comparison (Feed::Compare): the entry registers, flags and the stack below fixed (eax and edx taken from the
// input, the same in both sides, so that a function leaving one as it came is compared; ours reads them through
// EntryRegisters), eax and the edx bits a ReturnEdx registration names compared after; the original runs; the pages it
// wrote are kept and put back; ours runs (its branch marks counted); the union of the pages the two wrote is compared
// byte for byte (but for a listed StackAddress, below); every byte either side changed must be in the registration's declared memory (a pure one writes
// nothing) when the input is in the domain the registration's memory was worked out for; the pages are put back. A
// fault, a stuck call (a time limit) and an import reached are outcomes, compared like the rest. Every import slot leads
// to its own stub that ends the call ("truncated"): nothing outside the image ever runs.
//
// The verdict is one of four lines, and only SAME passes:
//   OFFLINE: INVALID (why)      the tool could not compare (wrong exe, the range not reserved, a registration whose first
//                               bytes are not the exe's, a function compared 0 times, the image not put back, a broken
//                               sentinel, too many stuck originals, a write outside the declared memory in the domain)
//   OFFLINE: DIFFERENT (...)    any difference
//   OFFLINE: INCOMPLETE (...)   no difference, but a mark never reached in a compared call, a function with 0 calls in
//                               its domain, an argument the game gave outside what was generated, a bucket of the
//                               game's argument range with too few compared calls, or a combination of the game's
//                               end values not compared
//
// The game's argument ranges (its reports' smallest and largest value of each argument) are checked two ways besides
// their two ends. By bucket: the values are cut into buckets that double in size (0; 1; 2 .. 3; 4 .. 7; ... and the
// same below 0), and every bucket from the game's smallest to its largest value must have had at least
// kBucketCalls x the scale compared calls from the function's own inputs. By end values: each report's smallest and
// largest value of each argument, and each of them plus and minus one, every combination over the arguments, are fed
// as inputs after the function's own (in every phase), and each combination must have been compared at least once.
// The one exception: a combination with an argument outside the game's range (one of the values plus or minus one) on
// which both sides fault at the same place, the memory the same, and which is never compared: the original itself
// cannot run that value, so it cannot be compared. It is counted apart and named, not taken as not compared. A
// combination inside the game's range must be compared, however it faults. They are counted apart from the function's own inputs: they cannot stand in for a mark, a call in the domain or a
// bucket. An end value inside the game's range is in the domain; one outside it is not. They run on the memory the
// function's own inputs left (or a snapshot), which need not be a state the game calls the function in: a function
// whose writes go where numbers held in memory say may then write outside its declared memory on arguments the game
// gave. The game layer may judge the state for such a function (EndsDomain): an end value is then in the domain only
// when its arguments are inside the game's range and the judgement says the state is one too. Out of the domain it is
// compared all the same (any difference is DIFFERENT); only a write outside the declared memory is counted instead of
// invalid. So that the declared memory is still checked against every value the game gave, each combination inside the
// game's range must have been compared in the domain at least once (in the first pass, in any phase), else INCOMPLETE;
// the end values a judgement took out of the domain are counted and printed, by phase.
//
// Arguments the game only ever gives together (a pointer to one of several tables and that table's count, say) have
// end values that, combined each on its own, pair one with another's: values no call gives, on which the original
// itself may write outside the declared memory. The game layer may list the rows of values such arguments come in
// (PairedArgs), from the call sites; a row's cell may be a range of values (a call site that passes a value of a kind). The combinations above are then fed all the same, and besides them every row
// with the other arguments' end values (each report's, as above). An end value is in the domain only when its paired
// arguments are one of the rows (and the rest as above); the others are compared out of the domain (any difference is
// DIFFERENT; a write outside the declared memory is counted). Each combination with a row inside the game's range must
// be compared in the domain at least once, as with a judgement of the state; none at all is INCOMPLETE, and so is a
// report whose smallest or largest value of a paired argument is in no row (the list then misses what the game gave).
//
// An argument the game only ever gives as 0 or a pointer to one entry of a table (ArgEntries) is checked by the
// entry's number instead of the plain number, as this is with ThisObjects: its range, its buckets and its end values.
//
// __thiscall: a registration whose this points to objects of the game's data names them (ThisObjects); this is then
// one more argument for every check above, by the object's number, and the game's reports must give its range
// ("this_range": the smallest and largest this seen), on the objects. A registration without objects is given a this
// that faults when read (kNoThis). An argument (or this) that points to a caller's buffer is handed scratch memory
// (BufferArg), and its range in the game is not checked.
//   OFFLINE: SAME (...)
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "core/reimpl/reimpl.h"

#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace core::reimpl::offline {

// Memory an input hands to the function to write into (a caller's local the function fills through a pointer
// argument): for that call it counts as declared memory.
struct Buffer {
    DWORD address = 0, size = 0;
};
constexpr int kMaxBuffers = 8;

// One input of a function: its stack arguments, this (__thiscall), and whether it lies in the domain its declared
// memory was worked out for (outside it the two sides are still compared; only the declared-memory check is not made).
struct Input {
    std::int32_t args[kMaxArgs] = {};
    std::uint32_t self = 0;
    bool inDomain = true;
    Buffer buffers[kMaxBuffers] = {};
    int bufferCount = 0;
    // A larger run: the state and the arguments are what the game has with the larger tables (its own records at their
    // own numbers, records past them where the state has some), so nothing is renumbered for this input.
    bool asItIs = false;
};

class Session;

// What a generator works with: the image (the game's memory as the exe's code sees it), its random numbers and the
// comparisons. A generator that changes the image calls Commit for what it changed (the image is otherwise put back
// to the committed state after every call, and checked against it).
class Feed {
public:
    // How many inputs: 1 for the quick run, more for the full one.
    int Scale() const;
    // True on a snapshot of a running game: the state is the game's, a generator gives arguments only.
    bool Snapshot() const;
    std::mt19937 &Rng();
    int Rnd(int lo, int hi);       // lo .. hi, both included
    std::uint32_t Bits();          // 32 random bits
    // A game address as the generators name it: a moved table's (the larger layout, --larger) is its new place; any
    // other address is itself.
    template <typename T> T *At(DWORD address) const
    {
        return reinterpret_cast<T *>(static_cast<std::uintptr_t>(Place(address)));
    }
    static DWORD Place(DWORD address);
    // The bytes at address .. address + size are the state from now on (a moved table's at its new place).
    void Commit(DWORD address, DWORD size);
    // One comparison; false once the run can no longer give a valid result (the generator should return).
    bool Compare(const Input &in);
    // The image as it was loaded (the exe's own initial data), for a generator that starts again from it.
    void Reset();
    // size bytes at a fixed address outside the image, watched and compared as the image is, for what a pointer
    // argument points to (the same address in every run; given back when the function's inputs are done). 0 when
    // there is no room left. The generator fills it and calls Commit for it, as for the image.
    DWORD Scratch(DWORD size);
    // The image's range (a generator that takes addresses from the code rather than from a list of its own).
    DWORD ImageBase() const;
    DWORD ImageSize() const;
    // True for an address in a section of the image the exe itself may write (its data, not its code or imports).
    bool Writable(DWORD address) const;
    // The image's bytes as they were loaded, from its base (the image itself may have entry patches in it).
    const unsigned char *LoadedImage() const;
    // The function the inputs are for.
    const Replaced *Registration() const;
    // How many of the function's marks the last comparison reached for the first time (a generator that keeps the
    // inputs that led somewhere new).
    int NewMarks() const;
    // True in a run that may give inputs reaching outside the image (its result need not repeat to the letter).
    bool Far() const;
    // True when the generic generator gives far arguments also to a function that writes memory (a diagnosis run).
    bool WideArguments() const;
    // A line for the run's output ("note: ...").
    void Note(const std::string &text);
    // The objects the registration's this may point to (Game::objects), by number: how many, and the k-th's address.
    int Objects() const;
    DWORD Object(int k) const;
    // Each argument with a declared range (ArgRange) brought into it: for the generators that make up arguments of
    // their own (the generic ones), which know nothing of the function.
    void KeepDeclaredRanges(Input &in) const;
    // The registration's caller buffers (Game::bufferArgs) into an input: each filled and handed in as its argument (or
    // as this), the function's own for the call. A generator of a registration with buffers calls it for every input.
    void Buffers(Input &in);

    explicit Feed(Session *s) : s_(s) {}

private:
    Session *s_;
};

using Generate = void (*)(Feed &);

// The inputs of one registration, by its switch name. synthetic runs on the exe's initial data, which it may change;
// real runs on each snapshot and must not change the state. Either may be null (the generic generator is used:
// arguments from fixed classes on the state as it is).
struct Inputs {
    const char *name;
    Generate synthetic;
    Generate real;
};

// How many 4-byte stack arguments a callee that is still the original takes (a Twice(site) of a registration's
// Calls: its Site has no convention). With it the callee's arguments are recorded and compared; without it only
// that it was called, and in which order. An Effect(site, convention, ...) callee needs none: its arguments, and how
// each is compared (its value, the bytes it points to, or not at all), are in the registration. While an Effect
// callee runs, what it writes outside the caller's declared memory is counted, not judged (the two sides' bytes are
// still compared, but for a listed StackAddress); what the function itself writes around it is judged as always.
// A __thiscall callee's this (ecx): recorded after its arguments and compared (kCompared), or not recorded at all
// because the callee does not read ecx (kNotRead: then the two sides' ecx at the call is whatever each left there,
// and comparing it would show a difference that is none). Not __thiscall: kNone.
enum class CalleeThis { kNone, kCompared, kNotRead };
struct CalleeArgs {
    const char *name; // the Site's name
    int args;
    CalleeThis self = CalleeThis::kNone;
};

// Where a __thiscall registration's this may point: count objects of stride bytes from base (stride 0: one object,
// count 1). Rows of one registration in ascending order, apart from each other, each inside a section of the image the
// exe itself writes. With rows, this is treated as an argument of its own, by the object's number (its place in the
// rows, from 0): every input's this must be on one of the objects; the game's range of this, in its reports, is checked
// as an argument's is (its two ends, by bucket, its end values: one object below and above each end). Without rows,
// the generic generator and the game's end values give this = kNoThis.
struct ThisObjects {
    const char *name; // the registration's switch name
    DWORD base;
    DWORD stride;
    int count;
};

// This for a __thiscall registration without objects: in the middle of a range that is checked to hold no memory at
// every run, so that a read through it, at an offset of up to kNoThisReach either way, faults in both sides (an input
// on which both fault is not a compared one). 0 is not used: memory the system set up before the tool's ranges were
// reserved can lie a little above it.
constexpr DWORD kNoThis = 0x40000000, kNoThisReach = 0x10000000;

// What fills a caller's buffer (below) before each input: size bytes at address, then committed by the tool.
using Fill = void (*)(Feed &, DWORD address, DWORD size);

// An argument that points to a buffer of the caller's (a local variable it hands in to be read or written; arg from
// 0), or a this that points to an object on the caller's stack (arg = -1). In the game the value is a stack address,
// meaningless here: the generic generator and the game's end values hand in size bytes of scratch memory instead, the
// same address in both sides, filled by fill (null: small values) before each input, and the function's own for the
// call. Its range in the game's reports is not checked (the contents of the buffer are the generator's only; the run
// prints that once).
//
// The same rows say how such an argument is compared when a function being compared enters this one: it hands in the
// address of a local of its own, and its two sides keep that local at different places. A stack argument, or this (a
// copy of an object made on the stack), not of an Effect callee, whose value differs between the sides counts as the
// same only when everything below holds; anything else is compared by value as all arguments are:
//   - it has a row here;
//   - in each side the whole buffer lies in the frame of the function being compared, or of a function it called (which
//     of the two is not told apart): above the arguments of the entry and below the compared function's return address,
//     or in its own argument slots;
//   - every two buffers of that entry lie the same way to each other in both sides: apart in both, or at the same
//     distance (two outputs in one place are seen);
//   - unless writeOnly, the bytes in the buffer as the callee is entered are the same in the two sides (by a 32-bit
//     hash over every such buffer of the entry). For this they always are, also where its value is the same in both
//     sides; a writeOnly row of it makes the run invalid.
// Every use in a call that counts as the same is counted and printed with the callee's name. What the callee leaves in the buffer is seen only through
// what the function does with it.
struct BufferArg {
    const char *name; // the registration's switch name
    int arg;
    DWORD size;
    Fill fill;
    // On every path the callee writes each byte of the buffer it reads before it reads it (from its disassembly; the
    // game layer says where at the row). Then what was there before cannot matter.
    bool writeOnly = false;
    // A list whose number of entries is another of the callee's arguments (from 0; -1: none): where the callee is
    // entered, the buffer is that many entries of each bytes, not the whole size (which its longest caller has; a
    // shorter one's frame ends before it). Only for a callee that touches no entry past them. A number of 0, or one
    // that would make it longer than size, leaves it at size.
    int countArg = -1;
    DWORD each = 0;
};

// A dword in which an Effect callee leaves the address of a local variable of its own (it stores a pointer to a buffer
// on its stack in a global). The two sides enter the callee with the stack at different depths, so the number it
// leaves differs although both ran the same code of the exe. Such a dword counts as the same only when everything
// below holds; anything else is compared byte for byte as all memory is:
//   - the address and the callee are in the game layer's list (an empty list: nothing is ever allowed), and the
//     function being compared is once-only itself;
//   - in each side the dword was last changed while that callee ran as the outermost Effect callee, and is as it left
//     it when the call ended (a change by the function itself, before or after, does not count as the callee's).
//     Whether it changed is seen from its value as a whole at every entry and return of an outermost Effect callee: a
//     store of the value already there, or of some of its bytes back and forth in between, is not seen (what is there
//     at the end is the same then);
//   - in each side the value lies in the callee's own frame or below it: under the stack pointer it was entered with
//     and inside the thread's stack (a pointer to its arguments, or to a local of its caller, is refused);
//   - the value minus that stack pointer (the one of the entry during which the dword was changed, not of a later
//     one) is the same in the two sides: the same local of the same code;
//   - both sides returned normally (a call that ended in a fault or at an import in both is compared as all are).
// Every time it is used is counted and printed with the address. What the address points to is dead stack after the
// return and is not compared (it is not in the image).
struct StackAddress {
    DWORD address;      // the dword
    const char *effect; // the Effect callee's Site name
};

// Whether the state as it is (read through the Feed, right before the call) is one the function is called in, given
// the input's arguments: for the game's end values (offline.h, at the top). It only reads: it changes no memory (a
// change is refused as the generators' are) and takes no random numbers.
using StateInDomain = bool (*)(Feed &, const Input &);
struct EndsDomain {
    const char *name; // the registration's switch name
    StateInDomain inDomain;
};

// A stack argument the game only ever gives as a pointer to one entry of a table of its data (count entries of stride
// bytes from base), or as 0 too when zero is set. Counted by the entry's number, as this is with ThisObjects (0 is
// number -1): the game's range of it in the reports, its buckets and its end values (one entry below and above each
// end, on the entries, fed as the entries' addresses) are all of numbers; a report's end that is no entry is a problem
// of that report, as a this on no object is. An input in the domain must give 0 (when allowed) or an entry; one out of
// the domain may give anything (counted as number -2). Only for a function whose every call site has been read and
// shown to pass nothing else: the buckets and end values of the plain number are then not asked for.
struct ArgEntries {
    const char *name; // the registration's switch name
    int arg;          // from 0
    DWORD base;
    DWORD stride;
    int count;
    bool zero;
};

// A stack argument the game only ever gives as a value from lo to hi (both included), with what each call site was read
// to pass (a direct call of the function at address, and how the value comes to be in range there). The end values of
// the game's range are then kept inside lo .. hi: one below lo and one above hi are not fed (the original may read
// past its own data on them, where ours cannot read the same thing); every value inside is fed as before. Checked
// before anything runs, and refused when it does not hold: no call sites, a site without its reading, a site twice, a
// listed site that is no direct call or jump (E8 or E9) to the function in the exe, a direct call or jump in the exe
// the list leaves out, or the function's address held as a 32-bit value anywhere in the exe (a call through a pointer
// the list cannot show). A report of the game's with the argument outside lo .. hi is INVALID (the declaration is
// too narrow), as is any input a generator gives outside it. Only for a function whose every call site has been read.
// endsOnly: only the end values are kept inside; the function's own inputs may give the argument outside lo .. hi and are
// compared as ever (for an argument that is always the same in the game, whose values beside it would multiply the
// combinations, of a function that can be compared on others all the same). The output says how many of the reports'
// combinations were left out, and what the function's own inputs gave the argument.
struct CallSite {
    DWORD address;       // the call (or jump) instruction's address
    const char *reading; // why the value passed there is inside the range (the instructions that make it)
};
struct ArgRange {
    const char *name; // the registration's switch name
    int arg;          // from 0
    std::int32_t lo, hi;
    const CallSite *sites;
    int siteCount;
    bool endsOnly = false;
};

// One cell of a row of paired arguments: the values lo .. hi (both included; one value: lo = hi), for a call site that
// passes a value of a kind rather than one value (a byte read from the map, say).
struct PairedValue {
    std::int32_t lo, hi;
};
// Arguments of a registration that the game only ever gives together, and the rows of values they come in (offline.h,
// at the top): args holds argCount stack arguments (from 0, ascending, at least two, none a caller buffer and none
// declared with ArgEntries), rows holds rowCount rows of argCount cells each, in the order of args. A row's cell that
// is a range is fed its two ends and each report's end values of that argument inside it. Only for a function whose
// every call site has been read and shown to give no other rows: a row too many, or a range too wide, widens the
// domain its declared memory is checked on.
struct PairedArgs {
    const char *name; // the registration's switch name
    int args[kMaxArgs];
    int argCount;
    const PairedValue *rows;
    int rowCount;
};

// A branch mark the comparison does not require: one that neither the game nor any input a generator can build
// reaches, each approved on its own and listed by the game layer with the reason. Such a mark not reached does not
// make the run INCOMPLETE: it is printed on a line of its own, and the SAME line counts the approved ones instead of
// saying that every mark was reached. A listed mark that is reached, or one the registration does not have, makes the
// run INCOMPLETE (the list must be kept exact). An empty list: every mark is required.
struct UnreachedMark {
    const char *function; // the registration's name
    int mark;
};

// The comparison with the game's tables in the larger layout (--larger; core/hook/relocate.h), for replaced functions
// that compute a record's address from its number. The tables are moved, with their larger counts, into memory after
// the image that is watched, compared and put back as the image is; the old places and the room nobody uses are
// filled with a pattern (0xcd), and a write into an old place is the original's (the tool cannot compare: INVALID) or
// ours' (a difference). Before each compared call the state is renumbered so that the records the game had now lie
// past its own counts, and every listed argument is moved with it (1 .. count-1 and shift+1 .. shift+count-1 change
// places, anything else stays); after the call it is renumbered back. A function compared so must have had compared
// calls that went past the game's counts, else the run is INCOMPLETE: a call counts when a listed argument is a record
// number past its table's count, or when the original, while it ran, read or wrote a page that lies wholly past the
// records the game has room for in a grown table (those pages are guarded while the original runs: the first access is
// noted). Only the registrations listed are compared in this run (it takes no snapshots and no game reports: both name
// the records by the game's own numbers and addresses).
struct LargerArg {
    const char *name; // the registration's switch name
    int arg; // the stack argument (from 0) that is a record number; -1: none (the records reached through the state)
    std::int32_t count, shift; // (with arg -1: not read)
};
// A hook of the game layer's that the larger layout installs in front of one of the game's functions. In a larger run
// the function's entry leads through it, for both sides and for whatever calls the function: what runs is what the
// game runs. The hook is the game layer's own; its pointer to the function behind it (original) is set while the run's
// entries are patched, null before and after.
struct LargerHook {
    const char *name;
    DWORD address;
    const BYTE *expect; // the function's first 8 bytes
    const void *detour;
    void **original;
    // How many times so far it did something else than hand the call on (a number past the game's count handed out).
    long (*otherWay)();
    // A function whose calls go through the hook must have had a compared call in which it went its other way, else the
    // run is INCOMPLETE. False: only told.
    bool needed;
    // Memory of the game's that a call through the hook may write and that few other functions do. A function that
    // declares all of it and never went through a hook that names it is INCOMPLETE: its inputs did not get there.
    const Region *marks = nullptr;
    int markCount = 0;
};
// A hooked function compared with itself (--larger-hooks): the hook and the function behind it run twice from the same
// state, and all of the game's memory and what they return must be the same. writes: what the function writes, with
// what the hook writes besides.
struct HookProbe {
    const char *name; // the hook's
    Convention convention;
    const Region *writes;
    int writeCount;
    Generate synthetic;
    LargerArg arg; // as a row of the list below (name: the hook's)
};
struct Larger {
    DWORD (*bytes)(); // the memory the moved tables take, all of it
    // Moves the tables (into the memory core::relocate is given) and checks the counts. gameCounts: a test of that
    // check, the tables moved into the larger layout with the game's own counts (which must be refused).
    bool (*prepare)(bool gameCounts, std::string *why);
    // Renumbers the state in place (done twice: what was there), the game's memory reached through at (a game address
    // as the code uses it, the moved tables' new places included).
    void (*renumber)(unsigned char *(*at)(DWORD gameAddress));
    const LargerArg *args;
    int argCount;
    const LargerHook *hooks = nullptr;
    int hookCount = 0;
    // After the run: false when a hook was switched off while it was on (what ran then was not the game's).
    bool (*hooksHold)(std::string *why) = nullptr;
    const HookProbe *probes = nullptr;
    int probeCount = 0;
};

// Objects of the game's outside the image: memory the game allocates while it runs (a table a loader filled, a small
// object per map tile) that a function reaches through a pointer kept in the image. Neither the exe's own data nor a
// snapshot holds them, so without them such a function only faults. A kind of them is declared by rows: each row a
// list of pointers in the image (cells), and for each cell how many elements its object has and of how many bytes.
// The tool makes the objects for the one function being compared, in its phase only (every other function sees the
// image as before), in the memory at HeapBase: each object (or each row's objects, when packed) on pages of their own
// that end where the object ends, with a page nobody may read after them, so that a read past an object faults in
// both sides (counted apart). The memory is watched as the image is and the objects are read-only: a write into them
// by either side makes the run invalid. On the exe's own data the row's layout says which cells have an object and
// how many elements (and the counts are written into the image); on a snapshot a cell that holds a pointer gets an
// object with the count the snapshot holds (more than maxCount: invalid), and one that holds 0 keeps it. The contents
// are the row's fill, from random numbers seeded by the run's seed, the kind, the row and the cell: the same objects
// in every phase and run with that seed. They are made up: the comparison on a snapshot with them is not one on the
// game's own state.
// The elements of the cell's object on the exe's own data (0: no object, the pointer stays 0).
using HeapLayout = DWORD (*)(std::mt19937 &rng, int cell);
// Fills the cell's object: count elements of each bytes at at (zero before). The image is in place (every row's
// counts and pointers of the kind written), so a fill may read it.
using HeapFill = void (*)(std::mt19937 &rng, int cell, unsigned char *at, DWORD count, DWORD each);
struct HeapObjects {
    const char *kind;  // rows with the same kind are put in place together, in the order given
    DWORD cell;        // the first pointer, in a section of the image the exe writes
    DWORD cellStride;  // from one pointer to the next (0: one pointer, cells 1)
    int cells;
    DWORD countAt;     // the first cell's element count, a dword in the image (0: none, every object one element)
    DWORD countStride; // from one count to the next (0 with countAt: one count for every cell)
    DWORD each;        // bytes of an element (a multiple of 4)
    DWORD maxCount;    // the most elements an object may have
    bool packed;       // the row's objects one after the other (small ones of one element): not on pages of their own
    HeapLayout layout;
    HeapFill fill;
};
// A registration given a kind of heap objects (each registration that reads them names its kinds; one not named sees
// the memory at HeapBase as it is otherwise: nothing there, a read faults).
struct HeapUse {
    const char *name; // the registration's switch name
    const char *kind;
};
// The memory for the heap objects: reserved by the parent only for a run that has some (nothing else is ever there),
// above the image, the arena and the larger tables' room, below the range around kNoThis, and apart from where the
// game's own allocations lay in its snapshots (0x4000000 .. 0x16000000). 8 MB, not more: a run that has heap objects
// keeps two copies of all of it (the committed and the loaded state) in the child's own memory, which is only what
// lies above this program's image and holds every snapshot too; with 32 MB the full run ended in bad_alloc at its
// start. Objects that do not fit make the run invalid, so a function that needs more is told, not compared on less.
constexpr DWORD kHeapBase = 0x20000000, kHeapSize = 0x800000;

// The game's own heap objects (core/diag/trace.h HeapRow): with a snapshot the trace writes a .heap (<name>.<tick>.heap
// next to <name>.<tick>.snap) holding each object's bytes at the address it had in the game. A function given a kind
// has, on a snapshot with a .heap, the game's objects of that kind put back at those addresses (the snapshot's own
// pointers then lead to them; nothing made up), in place of the made-up ones; on the exe's own data and on a snapshot
// without a .heap it gets the made-up ones as before. The parent reserves the pages of every snapshot's objects (64 KB
// ranges, the reservation's granularity) before the child starts; one that cannot be reserved, or that overlaps the
// tool's own memory, makes the run invalid (never moved: the pointers would then have to change). The objects are
// read-only as the made-up ones. A page holds only what was kept: the rest of a page an object shares is 0, so a read
// past such an object reads 0 rather than faulting (the report says how many pages are not wholly kept).
struct HeapFileRow {
    std::string kind;
    DWORD cell, cellStride, cells, countAt, countStride, each, maxCount;
};
struct HeapFileBlock {
    DWORD row, cell, address, length, flags; // flags 1: the memory was not readable (nothing kept)
    std::size_t at;                          // where its bytes are in HeapFile::bytes
};
struct HeapFile {
    DWORD tick = 0;
    std::string sha; // the file's own SHA-256 (the one at its end)
    std::vector<HeapFileRow> rows;
    std::vector<HeapFileBlock> blocks;
    std::vector<std::uint8_t> bytes; // the whole file (empty once read: path then has it)
    std::wstring path;               // where it is read again from (each phase that needs its bytes)
};
// Reads a .heap: its own SHA-256 must be the one at its end and the snapshot's (snapshotSha, 64 hex digits; "": not
// checked) the one in its head; every block inside the file and inside the 32-bit address space. The file is moved
// into out (no second copy: the child's memory is mostly reserved). False with why.
bool ParseHeapFile(std::vector<std::uint8_t> file, const std::string &snapshotSha, HeapFile *out,
                   std::string *why);
// The ranges a parent reserves for these files: the pages of every block kept, merged into 64 KB aligned ranges.
std::vector<std::pair<DWORD, DWORD>> HeapFileRanges(const std::vector<const HeapFile *> &files);
// A .heap as the trace writes it (for the self-test): rows, blocks (their bytes from contents, each block's length of
// them in order; a block with flags 1 takes none), the snapshot's SHA-256 (64 hex digits) and the tick.
std::vector<std::uint8_t> MakeHeapFileForTest(const std::vector<HeapFileRow> &rows,
                                              const std::vector<HeapFileBlock> &blocks,
                                              const std::vector<std::uint8_t> &contents,
                                              const std::string &snapshotSha, DWORD tick);
// The self-test's memory for the game's heap objects: reserved by its parent as a real run's parent reserves a .heap's
// ranges.
constexpr DWORD kSelfTestRealHeap = 0x24000000, kSelfTestRealHeapSize = 0x40000;

// What the game layer gives.
struct Game {
    const char *name;            // e.g. "zeus"
    const char *exeSha256;       // the exe the registrations are for (64 lowercase digits)
    const Replaced *const *list; // the registrations of this build
    int count;
    const Inputs *inputs;
    int inputCount;
    const CalleeArgs *calleeArgs;
    int calleeArgCount;
    const StackAddress *stackAddresses;
    int stackAddressCount;
    const ThisObjects *objects = nullptr;
    int objectCount = 0;
    const BufferArg *bufferArgs = nullptr;
    int bufferArgCount = 0;
    const EndsDomain *endsDomain = nullptr;
    int endsDomainCount = 0;
    const UnreachedMark *unreachedMarks = nullptr;
    int unreachedMarkCount = 0;
    const PairedArgs *pairedArgs = nullptr;
    int pairedArgCount = 0;
    const ArgEntries *argEntries = nullptr;
    int argEntryCount = 0;
    const Larger *larger = nullptr; // none: --larger is refused
    const HeapObjects *heapObjects = nullptr;
    int heapObjectCount = 0;
    const HeapUse *heapUses = nullptr;
    int heapUseCount = 0;
    const ArgRange *argRanges = nullptr;
    int argRangeCount = 0;
};

// The program's main: parses the command line (see the usage it prints), starts itself again with the image's range
// reserved, runs, prints the table and the verdict, writes the report. The exit code: 0 SAME, 1 DIFFERENT,
// 2 INCOMPLETE, 3 INVALID, 4 usage; with --self-test 0 when every row gave its result.
int Main(const Game &game);

// --- for the self-test (self_test.cpp)

struct Verdict {
    enum Kind { kSame, kDifferent, kIncomplete, kInvalid } kind = kInvalid;
    std::string line;
};

// One function in a self-test run (the registration is built at run time: the fake functions are this program's).
struct TestFunction {
    const Replaced *reg;
    Generate synthetic;
};

// What an import does when the code reaches it. Only an import with a model goes on (its arguments taken off the
// stack as its convention says); every other one ends the call there.
struct ImportModel {
    enum Kind { kValue, kAllocate, kFree } kind;
    const char *name;    // "dll!function", the dll in lower case without ".dll"
    std::uint32_t value; // kValue: what eax is; kAllocate: which stack argument (from 0) is the size
};

struct TestOptions {
    std::vector<TestFunction> functions;
    std::string gameRanges;       // report-file text as the game writes it (two JSON lines), or ""
    bool skipRestoreOnce = false; // put back one page less after one call (the periodic check must see it)
    bool breakSentinel = false;   // overwrite a sentinel of the tool's own state
    DWORD timeoutMs = 300;
    std::vector<CalleeArgs> calleeArgs;
    std::vector<StackAddress> stackAddresses;
    std::vector<UnreachedMark> unreachedMarks;
    std::vector<const Replaced *> alsoRegistered; // registrations of the build that are not compared in this run
    std::vector<ImportModel> models; // besides the program's own
    bool dropPatches = false;     // lose the callees' entry patches when the image is put back (must be seen)
    bool skewAllocation = false;  // ours' allocations start elsewhere (must be seen)
    bool coverage = false;        // measure the original's code instead of comparing
    bool generic = false;         // the generic generator's inputs whatever the row gives
    bool noAllOurs = false;       // leave out the second pass (a row that shows what the first alone sees)
    bool noLeadToOurs = false;    // the second pass leaves every entry leading to the original (must be seen)
    long losePatchAt = 0;         // the entry patches in the image taken out at this call of a function (must be seen)
    std::vector<std::string> tryOut; // a try-out: the inputs of these functions end once each is caught
    unsigned long long roomExtra = 0; // the check for enough address space asks for this much more (must be seen)
    bool skewPatch = false;       // the first entry patch leads one byte past its stub (must be seen)
    bool endUnlisted = false;     // the table of end values is not given the first argument's values (must be seen)
    bool trial = false;           // the first function is a trial (its "ours" is its own address)
    DWORD trialPatchAt = 0;       // with these bytes changed while ours' side runs (0: none)
    std::vector<std::uint8_t> trialOld, trialNew;
    std::vector<ThisObjects> objects;
    std::vector<BufferArg> bufferArgs;
    DWORD commitInNoThis = 0;     // a page committed there while the run is on (0: none; must be seen)
    std::vector<EndsDomain> endsDomain;
    std::vector<PairedArgs> pairedArgs;
    std::vector<ArgEntries> argEntries;
    std::vector<ArgRange> argRanges;
    std::size_t maxEvents = 0;   // entries one call's record holds (0: the program's default)
    unsigned long long maxEndCombos = 0; // combinations of the game's end values fed at most (0: the program's own)
    // Judge the registrations' kinds as a real run does (core/reimpl's RegistrationRules). Off for the rows whose
    // fake functions are registered as pure with a callee that is still the original (their subject is the record
    // of the calls, not the kind).
    bool kindRules = false;
    // The memory for the larger tables (LargerBase) watched, compared and put back as the image is; with largerArgs,
    // the rows of a larger run without a game (no tables moved: the renumbering is none, the arguments are moved).
    bool larger = false;
    std::vector<LargerArg> largerArgs;
    // With largerArgs: what a run with a game takes from the moved tables. largerOld: old places of moved tables
    // (nobody may write them); largerPast: memory past the records the game has (its whole pages guarded while the
    // original runs).
    std::vector<std::pair<DWORD, DWORD>> largerOld, largerPast;
    // With largerArgs: the hooks in front of functions (LargerHook), and the question whether they held.
    std::vector<LargerHook> hooks;
    bool (*hooksHold)(std::string *why) = nullptr;
    // Heap objects (HeapObjects): the kinds, and which functions are given which.
    std::vector<HeapObjects> heapObjects;
    std::vector<HeapUse> heapUses;
    DWORD heapBase = 0;      // the heap objects' memory elsewhere (0: kHeapBase; must be refused when it overlaps)
    long heapFlipAt = -1;    // this byte of the first object changed while ours' side runs (-1: none; must be seen)
    bool heapLoseCell = false; // the first cell's pointer taken back after the objects are put in place (must be seen)
    // The heap objects put in place as on a snapshot (a cell's pointer and count as the image holds them), with these
    // dwords of the image set first (and put back after the run).
    bool heapAsSnapshot = false;
    std::vector<std::pair<DWORD, DWORD>> imageDwords;
    // With heapAsSnapshot: a .heap (MakeHeapFileForTest) whose objects are put in place as on a snapshot with one
    // (its snapshot's SHA-256 is not checked here); empty: the made-up objects.
    std::vector<std::uint8_t> realHeap;
};

// Runs a comparison of the functions on the image at [base, base + size) (already loaded by the caller) and returns
// its verdict; text gets the printed table.
Verdict RunForTest(DWORD base, DWORD size, const TestOptions &options, std::string *text);

// The pairwise combinations of one report's end values, for a function whose every combination would be more than
// the program feeds: values holds each argument's values (sorted, each once), lo and hi the report's smallest and
// largest value of each (among them). The first two rows are every argument at lo and every argument at hi; then,
// while some pairing of two arguments' values is in no row, a row with that pairing whose other arguments each take
// the value that adds the most pairings not yet in a row (a draw of a fixed seed among the ties). So every two
// arguments' values are in a row together in every pairing; three or more together are not all there.
std::vector<std::vector<std::int32_t>> PairwiseEnds(const std::vector<std::vector<std::int32_t>> &values,
                                                    const std::vector<std::int32_t> &lo,
                                                    const std::vector<std::int32_t> &hi);

// The list of --game-reports-from, given as its bytes: its first line says how many lines follow, so that a list cut
// short is not taken for a shorter one. False with why.
bool ParseReportList(const std::vector<std::uint8_t> &bytes, std::vector<std::wstring> *reports, std::string *why);

// Whether a declared region has the byte at a; and whether it has all 4,096 bytes from page on, without asking byte by
// byte: only for a region without gaps (true: RegionHasByte is true for every one of them; false: one is not, or the
// region has gaps and each byte must be asked).
bool RegionHasByte(const Region &r, DWORD a);
bool RegionHasPage(const Region &r, DWORD page);

// The image's range: reserved by the parent with write watching? (false with why)
bool ImageRangeReady(DWORD base, DWORD size, std::string *why);

// Puts a PE image given as bytes at its own base (the range must be ready); checks its SHA-256 against expect first.
// The import slots are pointed at stubs; names receives "DLL!function" per slot. False with why.
bool LoadImage(const std::vector<std::uint8_t> &file, const char *expectSha256, DWORD *base, DWORD *size,
               std::vector<std::string> *names, std::string *why);

// A free range this process reserved as no-access below its image (for the self-test's write into it); 0 when none.
DWORD ReservedNoAccess();

// The memory after the image for what is not the image's (scratch for pointer arguments, then what the allocation
// model hands out): its place for an image at [base, base + size), after a gap that stays no-access so that a write
// just past the image's end still faults.
constexpr DWORD kArenaGap = 0x10000, kArenaSize = 0x400000, kArenaScratch = 0x100000;
constexpr DWORD ArenaBase(DWORD base, DWORD size)
{
    return (base + size + 0xffffu) / 0x10000u * 0x10000u + kArenaGap;
}

// The memory for the larger tables (--larger): after the arena, behind a gap of its own that stays no-access.
constexpr DWORD LargerBase(DWORD base, DWORD size)
{
    return ArenaBase(base, size) + kArenaSize + kArenaGap;
}
constexpr DWORD kSelfTestLargerSize = 0x100000; // the self-test's
// The room kept for the larger tables' memory: what lies after LargerBase up to there is theirs (the heap objects'
// memory must not begin before it).
constexpr DWORD kLargerRoom = 0x4000000;

// The address of a sentinel of the tool's own state while a run is on (0 otherwise): for the self-test's fake
// function that writes into the tool's memory.
DWORD ToolStateForTest();

// Runs the self-test rows (self_test.cpp); 0 when every row gave its result.
int SelfTest();

} // namespace core::reimpl::offline
