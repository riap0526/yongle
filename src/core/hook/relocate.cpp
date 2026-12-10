// Moving the game's tables to memory of our own (relocate.h).
#include "core/hook/relocate.h"

#include "core/log.h"

#include <cstring>
#include <string>
#include <vector>

namespace core::relocate {
namespace {

constexpr DWORD kPage = 0x1000;
constexpr DWORD kHighest = 0x80000000; // the game compares loop pointers signed: the new place stays below 2 GB

BYTE *g_base = nullptr;                  // the reserved span (one page of nothing before and after the tables)
std::vector<core::site::MovedRange> g_ranges;

BYTE *Ptr(DWORD gameAddress)
{
    return reinterpret_cast<BYTE *>(gameAddress + core::site::g_imageShift);
}

DWORD Read32(DWORD gameAddress)
{
    DWORD v;
    std::memcpy(&v, Ptr(gameAddress), 4);
    return v;
}

void Write32(DWORD gameAddress, DWORD v)
{
    std::memcpy(Ptr(gameAddress), &v, 4);
}

// Every byte of [address, address + size) is committed and readable.
bool Readable(DWORD gameAddress, DWORD size)
{
    const BYTE *b = Ptr(gameAddress);
    while (size > 0) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(b, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || (mbi.Protect & PAGE_GUARD) ||
            (mbi.Protect & PAGE_NOACCESS)) {
            return false;
        }
        const DWORD left = static_cast<DWORD>(static_cast<const BYTE *>(mbi.BaseAddress) + mbi.RegionSize - b);
        const DWORD step = left < size ? left : size;
        b += step;
        size -= step;
    }
    return true;
}

const char *ModeName(Mode m)
{
    switch (m) {
    case Mode::kReserved: return "reserved";
    case Mode::kMoved: return "moved";
    case Mode::kMovedGuarded: return "moved_guarded";
    default: return "off";
    }
}

std::string Hex(DWORD v)
{
    char b[16];
    std::snprintf(b, sizeof(b), "0x%lx", static_cast<unsigned long>(v));
    return b;
}

// Step 1: every check before anything is written. Returns "" or the first thing that is not as the list says.
std::string Check(const Plan &p)
{
    if (p.tableCount <= 0 || p.fieldCount <= 0 || p.codeLow >= p.codeHigh) {
        return "the list is empty";
    }
    for (int i = 0; i < p.tableCount; ++i) {
        if (p.tables[i].from >= p.tables[i].to || (i > 0 && p.tables[i].from < p.tables[i - 1].to)) {
            return std::string("table ") + p.tables[i].name + " is empty or overlaps the one before";
        }
    }
    if (!Readable(p.codeLow, p.codeHigh - p.codeLow)) {
        return "the code section is not readable";
    }
    std::uint64_t h = 14695981039346656037ULL;
    for (int i = 0; i < p.fieldCount; ++i) {
        const core::site::MovedField &f = p.fields[i];
        if (f.range < 0 || f.range >= p.tableCount) {
            return "field " + Hex(f.address) + " names no table";
        }
        if (f.address < p.codeLow || f.address > p.codeHigh - 4 || (i > 0 && f.address < p.fields[i - 1].address + 4)) {
            return "field " + Hex(f.address) + " is outside the code or not after the one before";
        }
        const DWORD v = Read32(f.address);
        const Table &t = p.tables[f.range];
        if (v < t.from - p.slack || v >= t.to + p.slack) {
            return "field " + Hex(f.address) + " holds " + Hex(v) + ", not near table " + t.name;
        }
        for (int k = 0; k < 4; ++k) {
            h ^= (v >> (8 * k)) & 0xffu;
            h *= 1099511628211ULL;
        }
    }
    if (h != p.valuesHash) {
        return "the fields' values are not the list's (hash)";
    }
    for (int i = 0; i < p.keptCount; ++i) {
        const Kept &k = p.kept[i];
        if (k.address < p.codeLow || k.address > p.codeHigh - 4) {
            return "kept field " + Hex(k.address) + " is outside the code";
        }
        const DWORD v = Read32(k.address);
        if (v < k.low || v > k.high) {
            return "kept field " + Hex(k.address) + " holds " + Hex(v);
        }
    }
    for (int i = 0; i < p.dataCount; ++i) {
        const DataWord &d = p.data[i];
        if (!Readable(d.address, 4) || Read32(d.address) != d.value) {
            return "data word " + Hex(d.address) + " is not " + Hex(d.value);
        }
    }
    return "";
}

void Free()
{
    if (g_base) {
        VirtualFree(g_base, 0, MEM_RELEASE);
        g_base = nullptr;
    }
}

// Step 2: reserve the span and commit the tables' pages. Returns the distance (game addresses) or 0.
DWORD Reserve(const Plan &p, std::string *why)
{
    const DWORD low = p.tables[0].from & ~(kPage - 1);
    const DWORD high = (p.tables[p.tableCount - 1].to + kPage - 1) & ~(kPage - 1);
    // Wherever the system puts it: a run that only reserves (Mode::kReserved) makes the same call at the same point,
    // so both start from the same allocations.
    g_base = static_cast<BYTE *>(VirtualAlloc(nullptr, high - low + 2 * kPage, MEM_RESERVE, PAGE_NOACCESS));
    if (!g_base) {
        *why = "no address space for " + Hex(high - low) + " bytes";
        return 0;
    }
    const DWORD newLow = reinterpret_cast<DWORD>(g_base) + kPage - core::site::g_imageShift;
    const DWORD shift = newLow - low;
    if (reinterpret_cast<DWORD>(g_base) + (high - low) + 2 * kPage > kHighest || shift == 0) {
        *why = "the new place " + Hex(newLow) + " is not below 2 GB";
        Free();
        return 0;
    }
    for (int i = 0; i < p.tableCount; ++i) {
        const DWORD a = (p.tables[i].from & ~(kPage - 1)) + shift;
        const DWORD b = ((p.tables[i].to + kPage - 1) & ~(kPage - 1)) + shift;
        if (!VirtualAlloc(Ptr(a), b - a, MEM_COMMIT, PAGE_READWRITE)) {
            *why = std::string("cannot commit the pages of table ") + p.tables[i].name;
            Free();
            return 0;
        }
    }
    return shift;
}

// Makes [address, address + size) writable; the old protection of each region goes to undo.
struct Unprotect {
    BYTE *p;
    DWORD size, old;
};

bool Writable(DWORD gameAddress, DWORD size, DWORD protect, std::vector<Unprotect> &undo)
{
    DWORD old = 0;
    if (!VirtualProtect(Ptr(gameAddress), size, protect, &old)) {
        return false;
    }
    undo.push_back({Ptr(gameAddress), size, old});
    return true;
}

void Restore(std::vector<Unprotect> &undo)
{
    for (auto it = undo.rbegin(); it != undo.rend(); ++it) {
        DWORD x = 0;
        VirtualProtect(it->p, it->size, it->old, &x);
    }
    undo.clear();
}

} // namespace

Mode Requested()
{
    // The test runner pads every variable of a traced run with spaces to one length (the environment's layout moves
    // the game's own allocations), so the value may be several hundred characters long.
    constexpr DWORD kChars = 1024;
    wchar_t v[kChars];
    DWORD n = GetEnvironmentVariableW(L"IMPRESSIONS_LIMIT_TABLES", v, kChars);
    if (n == 0) {
        return Mode::kOff;
    }
    if (n >= kChars) {
        core_log("limit tables: IMPRESSIONS_LIMIT_TABLES is longer than %lu characters: not a mode, nothing moved",
                 static_cast<unsigned long>(kChars));
        return Mode::kOff;
    }
    while (n > 0 && v[n - 1] == L' ') {
        --n;
    }
    v[n] = 0;
    if (std::wcscmp(v, L"moved") == 0) {
        return Mode::kMoved;
    }
    if (std::wcscmp(v, L"moved_guarded") == 0) {
        return Mode::kMovedGuarded;
    }
    if (std::wcscmp(v, L"off") == 0) { // the baseline of the moved runs, asked for by name
        return Mode::kOff;
    }
    if (std::wcscmp(v, L"reserved") == 0) {
        return Mode::kReserved;
    }
    if (n > 0) {
        char shown[40];
        WideCharToMultiByte(CP_UTF8, 0, v, -1, shown, sizeof(shown), nullptr, nullptr);
        shown[sizeof(shown) - 1] = 0;
        core_log("limit tables: IMPRESSIONS_LIMIT_TABLES is \"%s\": not a mode (moved, moved_guarded, reserved), "
                 "nothing moved",
                 shown);
    }
    return Mode::kOff;
}

std::uint64_t ValuesHash(const Plan &p)
{
    std::uint64_t h = 14695981039346656037ULL;
    for (int i = 0; i < p.fieldCount; ++i) {
        const DWORD v = Read32(p.fields[i].address);
        for (int k = 0; k < 4; ++k) {
            h ^= (v >> (8 * k)) & 0xffu;
            h *= 1099511628211ULL;
        }
    }
    return h;
}

bool Run(const Plan &p, Mode mode, bool atEntry, bool tested)
{
    if (mode == Mode::kOff) {
        return false;
    }
    const char *name = ModeName(mode);
    if (!atEntry) {
        core_log("limit tables: %s asked for, but not at the exe's entry point (the game's code may have run): "
                 "nothing moved",
                 name);
        return false;
    }
    if (!tested) {
        core_log("limit tables: %s asked for, but the exe is not the tested one: nothing moved", name);
        return false;
    }
    LARGE_INTEGER t0, t1, f;
    QueryPerformanceCounter(&t0);
    std::string why = Check(p);
    if (!why.empty()) {
        core_log("limit tables: nothing moved: %s", why.c_str());
        return false;
    }
    const DWORD shift = Reserve(p, &why);
    if (shift == 0) {
        core_log("limit tables: nothing moved: %s", why.c_str());
        return false;
    }
    const DWORD low = p.tables[0].from, high = p.tables[p.tableCount - 1].to;
    if (mode == Mode::kReserved) {
        core_log("limit tables: reserved: 0x%lx bytes at 0x%lx (the tables' %d ranges committed), nothing moved",
                 static_cast<unsigned long>(high - low), static_cast<unsigned long>(low + shift), p.tableCount);
        return false;
    }
    // Step 3. The code first (all of it at once: one call that can fail before anything is written), then the data.
    std::vector<Unprotect> undo;
    bool ok = Writable(p.codeLow, p.codeHigh - p.codeLow, PAGE_EXECUTE_READWRITE, undo);
    for (int i = 0; ok && i < p.dataCount; ++i) {
        MEMORY_BASIC_INFORMATION mbi{};
        VirtualQuery(Ptr(p.data[i].address), &mbi, sizeof(mbi));
        const DWORD rw = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        ok = (mbi.Protect & rw) || Writable(p.data[i].address, 4, PAGE_READWRITE, undo);
    }
    if (!ok) {
        Restore(undo);
        Free();
        core_log("limit tables: nothing moved: the code or the data cannot be made writable");
        return false;
    }
    for (int i = 0; i < p.tableCount; ++i) {
        std::memcpy(Ptr(p.tables[i].from + shift), Ptr(p.tables[i].from), p.tables[i].to - p.tables[i].from);
    }
    for (int i = 0; i < p.fieldCount; ++i) {
        Write32(p.fields[i].address, Read32(p.fields[i].address) + shift);
    }
    for (int i = 0; i < p.dataCount; ++i) {
        Write32(p.data[i].address, Read32(p.data[i].address) + shift);
    }
    Restore(undo);
    FlushInstructionCache(GetCurrentProcess(), Ptr(p.codeLow), p.codeHigh - p.codeLow);

    // Step 4.
    g_ranges.clear();
    for (int i = 0; i < p.tableCount; ++i) {
        g_ranges.push_back({p.tables[i].from, p.tables[i].to, shift});
    }
    core::site::g_moved = g_ranges.data();
    core::site::g_movedCount = static_cast<int>(g_ranges.size());
    core::site::g_movedLow = low;
    core::site::g_movedHigh = high;
    core::site::g_movedNewLow = low + shift;
    core::site::g_movedNewHigh = high + shift;
    core::site::g_movedFields = p.fields;
    core::site::g_movedFieldCount = p.fieldCount;

    int guarded = 0;
    if (mode == Mode::kMovedGuarded) {
        for (int i = 0; i < p.tableCount; ++i) {
            const DWORD a = (p.tables[i].from + kPage - 1) & ~(kPage - 1); // the pages wholly inside the table
            const DWORD b = p.tables[i].to & ~(kPage - 1);
            DWORD old = 0;
            if (b > a && VirtualProtect(Ptr(a), b - a, PAGE_NOACCESS, &old)) {
                guarded += static_cast<int>((b - a) / kPage);
            }
        }
    }
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&f);
    core_log("limit tables: %s: %d tables 0x%lx..0x%lx now at 0x%lx..0x%lx (shift 0x%lx), %d code fields and %d data "
             "words rewritten, %d kept fields checked, %d old pages unreadable, %.1f ms",
             name, p.tableCount, static_cast<unsigned long>(low), static_cast<unsigned long>(high),
             static_cast<unsigned long>(low + shift), static_cast<unsigned long>(high + shift),
             static_cast<unsigned long>(shift), p.fieldCount, p.dataCount, p.keptCount, guarded,
             1000.0 * static_cast<double>(t1.QuadPart - t0.QuadPart) / static_cast<double>(f.QuadPart));
    return true;
}

void ResetForTest()
{
    core::site::g_moved = nullptr;
    core::site::g_movedCount = 0;
    core::site::g_movedLow = core::site::g_movedHigh = 0;
    core::site::g_movedNewLow = core::site::g_movedNewHigh = 0;
    core::site::g_movedFields = nullptr;
    core::site::g_movedFieldCount = 0;
    g_ranges.clear();
    Free();
}

} // namespace core::relocate
