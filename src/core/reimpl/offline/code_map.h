// The straight runs of machine code of a function in a loaded image (offline.h), found by following its jumps from
// the entry with a length disassembler, and the absolute addresses its instructions name. Used to measure which of
// the original's code an offline comparison's inputs ran, and to find the memory a function reads without a
// hand-written list. Nothing here knows a game.
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <vector>

namespace core::reimpl::offline {

struct CodeBlock {
    DWORD start, size; // a run entered only at its start: a jump's target, or what follows a conditional jump
};

struct CodeRef {
    DWORD address; // an absolute address in an instruction's memory operand
    bool indexed;  // with a register added (an array's base) rather than alone (one variable)
};

struct CodeMap {
    std::vector<CodeBlock> blocks; // by address
    std::vector<CodeRef> refs;     // by address, each once
    std::vector<DWORD> calls;      // the direct calls' targets, each once
    int indirectJumps = 0;         // jumps through a register or a table: the blocks behind them are not known
    int undecoded = 0;             // paths that ended at bytes the disassembler could not read
    DWORD bytes = 0;               // the bytes of all blocks
};

// The map of the function at entry; only code in [low, high) is followed (a jump out of it ends the path, counted as
// an indirect jump is: not known). The bytes are read from memory itself, or, when copy is given, from a copy of the
// range that starts at low (the image as it was loaded, when the image itself has patches in it).
CodeMap MapFunction(DWORD entry, DWORD low, DWORD high, const unsigned char *copy = nullptr);

} // namespace core::reimpl::offline
