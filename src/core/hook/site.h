// A hooked or called function of the game's exe (image base 0x400000, no relocations): its address and the first bytes
// it has in the known build. Every hook is installed only after Matches() confirmed those bytes. Only the mechanism:
// every address is in the game layer (games/<game>/), which takes these names into its own namespace
// (games/<game>/site.h).
//
// Game variables are reached through Var<T> or At(), game functions through Function(site) or Original(...), all
// relative to the image: in the game the shift is 0; the offline tests of the failure fallbacks (each game's
// test_restore.cpp) put a copy of the game's address range in memory of their own and set the shift, so the detours
// run on that copy. One DLL serves one game, so there is one shift.
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <cstring>

#include "core/hook/hook.h"

namespace core::site {

// 0 in the game. Offline tests only: where their copy of the game's address range starts, minus 0x400000.
inline DWORD g_imageShift = 0;

// Tables of the game moved to memory of our own (core/hook/relocate.h): each game address range [from, to) now lives
// at [from + shift, to + shift) (still a game address: g_imageShift is added on top, as for any other). Set once by
// core/hook/relocate before any hook is installed, never changed after; none when nothing was moved.
struct MovedRange {
    DWORD from, to, shift;
};
inline const MovedRange *g_moved = nullptr;
inline int g_movedCount = 0;
inline DWORD g_movedLow = 0, g_movedHigh = 0;   // the old addresses' span (from of the first .. to of the last)
inline DWORD g_movedNewLow = 0, g_movedNewHigh = 0; // the new addresses' span

// Where a game address is now: an address in a moved table goes to the table's new place; every other address
// (code, other variables, an address already moved) stays. Without moved tables: the address itself.
inline DWORD Map(DWORD address)
{
    if (address - g_movedLow >= g_movedHigh - g_movedLow) {
        return address;
    }
    for (int i = 0; i < g_movedCount; ++i) {
        if (address >= g_moved[i].from && address < g_moved[i].to) {
            return address + g_moved[i].shift;
        }
    }
    return address;
}

// The inverse of Map: a moved table's new address back to the game's own (for reports and for comparing with runs
// where nothing was moved); every other address stays.
inline DWORD Unmap(DWORD address)
{
    if (address - g_movedNewLow >= g_movedNewHigh - g_movedNewLow) {
        return address;
    }
    for (int i = 0; i < g_movedCount; ++i) {
        const DWORD a = address - g_moved[i].shift;
        if (a >= g_moved[i].from && a < g_moved[i].to) {
            return a;
        }
    }
    return address;
}

// The 4-byte fields of the game's code that were rewritten when the tables moved (sorted by address), for the byte
// checks of hooks: the code there no longer holds the known bytes. Each names what was added to it, an index into
// g_fieldAdds (how far its table moved; with larger tables also a loop's end or a number that is a limit).
struct MovedField {
    DWORD address;
    int add;
};
inline const MovedField *g_movedFields = nullptr;
inline int g_movedFieldCount = 0;
inline const DWORD *g_fieldAdds = nullptr;

// The bytes the game's code has at address now: expect (the known build's n bytes) with every rewritten field that
// overlaps them shifted as it was in the code. Without moved tables: expect itself.
inline void Expected(DWORD address, const BYTE *expect, BYTE *out, std::size_t n)
{
    std::memcpy(out, expect, n);
    if (g_movedFieldCount == 0) {
        return;
    }
    int lo = 0, hi = g_movedFieldCount; // the first field ending after address - 1
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (g_movedFields[mid].address + 4 <= address) {
            lo = mid + 1;
        }
        else {
            hi = mid;
        }
    }
    for (int i = lo; i < g_movedFieldCount && g_movedFields[i].address < address + n; ++i) {
        const MovedField &f = g_movedFields[i];
        BYTE value[4];
        if (f.address >= address && f.address + 4 <= address + n) {
            DWORD v = 0;
            std::memcpy(&v, out + (f.address - address), 4);
            v += g_fieldAdds[f.add];
            std::memcpy(value, &v, 4);
        }
        else {
            // Only part of the field is in the window: the carry from the bytes outside is not known here. The
            // code holds the shifted field itself (every field's old value was checked before it was rewritten).
            std::memcpy(value, reinterpret_cast<const void *>(f.address + g_imageShift), 4);
        }
        for (int k = 0; k < 4; ++k) {
            const DWORD at = f.address + k;
            if (at >= address && at < address + n) {
                out[at - address] = value[k];
            }
        }
    }
}

// size bytes of the game's memory from the game address low, as the game names them: the parts in a moved table are
// read from its new place (the old one is unused, or not readable at all). For the tools that copy a whole section.
inline void CopyFromGame(void *dst, DWORD low, std::size_t size)
{
    BYTE *out = static_cast<BYTE *>(dst);
    DWORD at = low;
    const DWORD end = low + static_cast<DWORD>(size);
    while (at < end) {
        DWORD next = end; // the next boundary of a moved range after at
        for (int i = 0; i < g_movedCount; ++i) {
            if (g_moved[i].from > at && g_moved[i].from < next) {
                next = g_moved[i].from;
            }
            if (g_moved[i].to > at && g_moved[i].to < next) {
                next = g_moved[i].to;
            }
        }
        std::memcpy(out + (at - low), reinterpret_cast<const void *>(Map(at) + g_imageShift), next - at);
        at = next;
    }
}

// A pointer of this process as the game would hold it without moved tables (a moved table's new place back to its
// old address); any other pointer stays.
inline DWORD UnmapPointer(DWORD p)
{
    return Unmap(p - g_imageShift) + g_imageShift;
}

// A variable of the game (e.g. const Var<int> kGameSpeed{0x...}; int s = *kGameSpeed;).
template <typename T> struct Var {
    DWORD address;
    volatile T *ptr() const
    {
        return reinterpret_cast<volatile T *>(Map(address) + g_imageShift);
    }
    volatile T &operator*() const
    {
        return *ptr();
    }
};

// The game's memory at one of its addresses (arrays and tables: e.g. At<unsigned char>(kTable)).
template <typename T> T *At(DWORD address)
{
    return reinterpret_cast<T *>(Map(address) + g_imageShift);
}

// The game's memory at the address itself, never moved: for a table that stays where it is, indexed by a value from
// the game's state. The game's instruction for it names a table that was not moved, so its code was left alone and
// reads that address even when the index takes it into the old place of a moved table; At() would follow the value
// to the new place and read something else.
template <typename T> T *AtFixed(DWORD address)
{
    return reinterpret_cast<T *>(address + g_imageShift);
}

struct Site {
    const char *name;
    DWORD address;
    BYTE expect[8];
};

inline bool Matches(const Site &s)
{
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(reinterpret_cast<void *>(s.address), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) {
        return false;
    }
    BYTE expect[sizeof(s.expect)];
    Expected(s.address, s.expect, expect, sizeof(expect));
    return std::memcmp(reinterpret_cast<const void *>(s.address), expect, sizeof(expect)) == 0;
}

template <typename F> bool Install(const Site &s, F detour, F &original)
{
    return core_hook_install(s.name, reinterpret_cast<void *>(s.address), reinterpret_cast<void *>(detour),
                             reinterpret_cast<void **>(&original)) != 0;
}

template <typename F> F Function(const Site &s)
{
    return reinterpret_cast<F>(s.address + g_imageShift);
}

// The unhooked function: the trampoline once the hook is installed; before that (offline tests) the game's
// function itself.
template <typename F> F Original(F trampoline, const Site &s)
{
    return trampoline ? trampoline : Function<F>(s);
}

// A return address in the game's code, as the game's own address (for comparing with known call sites).
inline DWORD GameAddress(const void *p)
{
    return reinterpret_cast<DWORD>(p) - g_imageShift;
}

// Replaces size bytes of the game's code at address (the caller has checked what is there).
inline bool PatchCode(DWORD address, const BYTE *bytes, size_t size)
{
    void *p = reinterpret_cast<void *>(address);
    DWORD old = 0;
    if (!VirtualProtect(p, size, PAGE_EXECUTE_READWRITE, &old)) {
        return false;
    }
    std::memcpy(p, bytes, size);
    VirtualProtect(p, size, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, size);
    return true;
}

// Makes the game's `call` (e8, rel32) at `at` call ours instead; theirs: what it called. The caller has checked what is there.
template <typename F> bool TakeCall(BYTE *at, F ours, F &theirs)
{
    int32_t to = 0;
    std::memcpy(&to, at + 1, sizeof(to));
    theirs = reinterpret_cast<F>(at + 5 + to);
    BYTE code[5] = {0xe8};
    const DWORD away = reinterpret_cast<DWORD>(ours) - reinterpret_cast<DWORD>(at + 5);
    std::memcpy(code + 1, &away, sizeof(away));
    return PatchCode(reinterpret_cast<DWORD>(at), code, sizeof(code));
}

// A call of ours in place of the game's `call dword ptr [import]` at site (6 bytes: call rel32; nop; the caller has
// checked what is there).
inline bool CallTo(DWORD site, const void *target)
{
    BYTE code[6] = {0xe8, 0, 0, 0, 0, 0x90};
    const DWORD rel = reinterpret_cast<DWORD>(target) - (site + 5);
    std::memcpy(code + 1, &rel, 4);
    return PatchCode(site, code, sizeof(code));
}

// A detour by the name of its site, for the offline tests (each module lists its detours).
struct Detour {
    const Site *site;
    void *detour;
};

} // namespace core::site
