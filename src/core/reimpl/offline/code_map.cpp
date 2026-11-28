// The straight runs of a function's machine code (code_map.h).
#include "core/reimpl/offline/code_map.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>

extern "C" {
#include "hde32.h"
}

namespace core::reimpl::offline {

namespace {

using u8 = std::uint8_t;
using u32 = std::uint32_t;

const u8 *At(DWORD a)
{
    return reinterpret_cast<const u8 *>(static_cast<std::uintptr_t>(a));
}

} // namespace

CodeMap MapFunction(DWORD entry, DWORD low, DWORD high, const unsigned char *copy)
{
    CodeMap map;
    std::map<DWORD, DWORD> instructions; // address -> length
    std::set<DWORD> leaders{entry};
    std::set<DWORD> refs[2], calls;
    std::vector<DWORD> work{entry};
    const auto inside = [&](DWORD a) { return a >= low && a < high && high - a >= 16; };
    while (!work.empty()) {
        DWORD pc = work.back();
        work.pop_back();
        for (;;) {
            if (!inside(pc)) {
                ++map.indirectJumps;
                break;
            }
            if (instructions.count(pc)) {
                break;
            }
            hde32s hs{};
            const unsigned len = hde32_disasm(copy ? copy + (pc - low) : At(pc), &hs);
            if ((hs.flags & F_ERROR) || !len) {
                ++map.undecoded;
                break;
            }
            instructions[pc] = len;
            const DWORD next = pc + len;
            // An absolute address in the memory operand: mod 00 with rm 101, or with a SIB byte whose base is 101
            // (then an index register may be added); mod 10 is a register plus a 32-bit displacement.
            // (A segment override other than the default ones names another address space: left out.)
            const bool otherSegment = hs.p_seg == PREFIX_SEGMENT_FS || hs.p_seg == PREFIX_SEGMENT_GS;
            if (hs.opcode >= 0xa0 && hs.opcode <= 0xa3 && (hs.flags & F_IMM32) && !otherSegment) {
                refs[0].insert(hs.imm.imm32); // mov al/eax, [address] and back
            }
            if ((hs.flags & F_MODRM) && (hs.flags & F_DISP32) && !(hs.flags & F_PREFIX_67) && !otherSegment) {
                const bool alone = hs.modrm_mod == 0 && hs.modrm_rm == 5;
                const bool sibBase = hs.modrm_mod == 0 && hs.modrm_rm == 4 && (hs.sib & 7) == 5;
                const bool indexed = hs.modrm_mod == 2 || (sibBase && ((hs.sib >> 3) & 7) != 4);
                if (alone || sibBase || hs.modrm_mod == 2) {
                    refs[indexed ? 1 : 0].insert(hs.disp.disp32);
                }
            }
            const u8 op = hs.opcode, op2 = hs.opcode2;
            const auto rel = [&]() -> DWORD {
                if (hs.flags & F_IMM8) {
                    return next + static_cast<DWORD>(static_cast<std::int32_t>(static_cast<std::int8_t>(hs.imm.imm8)));
                }
                return next + hs.imm.imm32;
            };
            const bool jcc = (op >= 0x70 && op <= 0x7f) || (op == 0x0f && op2 >= 0x80 && op2 <= 0x8f) ||
                             (op >= 0xe0 && op <= 0xe3);
            if (jcc) {
                const DWORD t = rel();
                leaders.insert(t);
                leaders.insert(next);
                work.push_back(t);
                pc = next;
                continue;
            }
            if (op == 0xeb || op == 0xe9) {
                const DWORD t = rel();
                leaders.insert(t);
                pc = t;
                continue;
            }
            if (op == 0xe8) {
                calls.insert(rel());
                pc = next;
                continue;
            }
            if (op == 0xc3 || op == 0xc2 || op == 0xcb || op == 0xca || op == 0xcf) {
                break;
            }
            if (op == 0xff && (hs.modrm_reg == 4 || hs.modrm_reg == 5)) {
                ++map.indirectJumps;
                break;
            }
            pc = next;
        }
    }
    // The blocks: from each leader to the next leader or to where the decoded run ends.
    for (DWORD l : leaders) {
        if (!instructions.count(l)) {
            continue;
        }
        DWORD pc = l;
        for (;;) {
            const auto it = instructions.find(pc);
            if (it == instructions.end()) {
                break;
            }
            pc += it->second;
            if (leaders.count(pc)) {
                break;
            }
        }
        map.blocks.push_back({l, pc - l});
        map.bytes += pc - l;
    }
    for (int k = 0; k < 2; ++k) {
        for (DWORD a : refs[k]) {
            map.refs.push_back({a, k == 1});
        }
    }
    std::sort(map.refs.begin(), map.refs.end(),
              [](const CodeRef &a, const CodeRef &b) { return a.address < b.address; });
    map.calls.assign(calls.begin(), calls.end());
    return map;
}

} // namespace core::reimpl::offline
