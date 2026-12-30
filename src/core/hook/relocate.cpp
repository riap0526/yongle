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
std::vector<DWORD> g_room; // per range of g_ranges: the bytes it has room for now (core::site::g_rangeRoom)
std::vector<Field> g_fields;       // the rewritten fields and what was added to them (site.h)
std::vector<DWORD> g_adds;

// What a mode does.
struct ModeInfo {
    Mode mode;
    const char *name;
    bool moves, larger, counts, guarded;
};
constexpr ModeInfo kModes[] = {
    {Mode::kReserved, "reserved", false, false, false, false},
    {Mode::kMoved, "moved", true, false, false, false},
    {Mode::kMovedGuarded, "moved_guarded", true, false, false, true},
    {Mode::kEnlargedReserved, "enlarged_reserved", false, true, false, false},
    {Mode::kEnlargedLayout, "enlarged_layout", true, true, false, false},
    {Mode::kEnlargedLayoutGuarded, "enlarged_layout_guarded", true, true, false, true},
    {Mode::kEnlarged, "enlarged", true, true, true, false},
    {Mode::kEnlargedGuarded, "enlarged_guarded", true, true, true, true},
};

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
        if (f.add < 0 || f.add >= p.tableCount) {
            return "field " + Hex(f.address) + " names no table";
        }
        if (f.address < p.codeLow || f.address > p.codeHigh - 4 || (i > 0 && f.address < p.fields[i - 1].address + 4)) {
            return "field " + Hex(f.address) + " is outside the code or not after the one before";
        }
        const DWORD v = Read32(f.address);
        const Table &t = p.tables[f.add];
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

// The numbers and the lists of the larger layout, with the plan they go with. Returns "" or the first thing wrong.
std::string CheckLarger(const Plan &p)
{
    if (!p.enlarge) {
        return "this build has no larger tables";
    }
    const Enlarge &e = *p.enlarge;
    for (int i = 0; i < p.tableCount; ++i) {
        if (e.newSizes[i] < p.tables[i].to - p.tables[i].from) {
            return std::string("the new size of table ") + p.tables[i].name + " is below the old one";
        }
    }
    for (int i = 0; i < e.growthCount; ++i) {
        if (e.growths[i].table < 0 || e.growths[i].table >= p.tableCount) {
            return "a growth names no table";
        }
    }
    int k = 0;
    for (int i = 0; i < e.fieldCount; ++i) { // both sorted: every grown field is one of the plan's
        while (k < p.fieldCount && p.fields[k].address < e.fields[i].address) {
            ++k;
        }
        if (k == p.fieldCount || p.fields[k].address != e.fields[i].address || e.fields[i].growth < 0 ||
            e.fields[i].growth >= e.growthCount) {
            return "grown field " + Hex(e.fields[i].address) + " is not in the list, or has no growth";
        }
    }
    for (int i = 0; i < e.rowsCount; ++i) {
        const Rows &r = e.rows[i];
        if (r.table < 0 || r.table >= p.tableCount || r.newBytes < r.oldBytes || r.rows == 0 ||
            r.rows * r.oldBytes != p.tables[r.table].to - p.tables[r.table].from ||
            r.rows * r.newBytes != e.newSizes[r.table]) {
            return "the rows of a matrix do not add up to its table";
        }
    }
    k = 0;
    for (int i = 0; i < e.numberCount; ++i) {
        const Number &n = e.numbers[i];
        if ((n.width != 4 && n.width != 1) || n.address < p.codeLow || n.address > p.codeHigh - 4 ||
            (i > 0 && n.address < e.numbers[i - 1].address + 4) || (n.width == 1 && (n.from > 0xff || n.to > 0xff))) {
            return "number " + Hex(n.address) + " is not a place in the code after the one before";
        }
        while (k < p.fieldCount && p.fields[k].address + 4 <= n.address) {
            ++k;
        }
        if (k < p.fieldCount && p.fields[k].address < n.address + 4) {
            return "number " + Hex(n.address) + " overlaps a field";
        }
        const DWORD v = n.width == 4 ? Read32(n.address) : *Ptr(n.address);
        if (v != n.from) {
            return "number " + Hex(n.address) + " is " + std::to_string(v) + ", not " + std::to_string(n.from);
        }
    }
    return "";
}

// Where the tables go: each one's new start and size, the first at newLow, in the old order and with the old gaps.
struct Placed {
    DWORD from, size;
};
std::vector<Placed> Place(const Plan &p, bool larger, DWORD newLow)
{
    std::vector<Placed> out;
    DWORD at = newLow;
    for (int i = 0; i < p.tableCount; ++i) {
        if (i > 0) {
            at += p.tables[i].from - p.tables[i - 1].to;
        }
        out.push_back({at, larger ? p.enlarge->newSizes[i] : p.tables[i].to - p.tables[i].from});
        at += out.back().size;
    }
    return out;
}

// What every rewritten place gets: g_fields (sorted) and g_adds. With the old layout the plan's own fields and each
// table's distance; with the larger one the grown fields' own additions and the numbers as well.
void BuildFields(const Plan &p, const ModeInfo &m, const std::vector<Placed> &placed)
{
    g_fields.assign(p.fields, p.fields + p.fieldCount);
    g_adds.clear();
    for (int i = 0; i < p.tableCount; ++i) {
        g_adds.push_back(placed[i].from - p.tables[i].from);
    }
    if (!m.larger) {
        return;
    }
    const Enlarge &e = *p.enlarge;
    const int firstGrowth = static_cast<int>(g_adds.size());
    for (int i = 0; i < e.growthCount; ++i) {
        const Growth &g = e.growths[i];
        g_adds.push_back(g_adds[g.table] + (g.limit && !m.counts ? 0 : g.add));
    }
    int k = 0;
    for (int i = 0; i < e.fieldCount; ++i) {
        while (g_fields[k].address != e.fields[i].address) { // CheckLarger: it is there
            ++k;
        }
        g_fields[k].add = firstGrowth + e.fields[i].growth;
    }
    std::vector<Field> all;
    k = 0;
    for (const Field &f : g_fields) {
        for (; k < e.numberCount && e.numbers[k].address < f.address; ++k) {
            if (!e.numbers[k].limit || m.counts) {
                all.push_back({e.numbers[k].address, static_cast<int>(g_adds.size())});
                // Of a 1-byte number the addition stays in its byte (from and to are below 0x100): the three bytes
                // after it keep their value.
                g_adds.push_back(e.numbers[k].to - e.numbers[k].from);
            }
        }
        all.push_back(f);
    }
    for (; k < e.numberCount; ++k) {
        if (!e.numbers[k].limit || m.counts) {
            all.push_back({e.numbers[k].address, static_cast<int>(g_adds.size())});
            g_adds.push_back(e.numbers[k].to - e.numbers[k].from);
        }
    }
    g_fields = std::move(all);
}

// One range per table, or per row of a matrix whose rows grow.
void BuildRanges(const Plan &p, const ModeInfo &m, const std::vector<Placed> &placed)
{
    g_ranges.clear();
    g_room.clear();
    for (int i = 0; i < p.tableCount; ++i) {
        const DWORD from = p.tables[i].from, size = p.tables[i].to - from;
        DWORD rows = 1, oldBytes = size, newBytes = size;
        for (int k = 0; m.larger && k < p.enlarge->rowsCount; ++k) {
            if (p.enlarge->rows[k].table == i) {
                rows = p.enlarge->rows[k].rows;
                oldBytes = p.enlarge->rows[k].oldBytes;
                newBytes = p.enlarge->rows[k].newBytes;
            }
        }
        if (m.larger && rows == 1) {
            newBytes = p.enlarge->newSizes[i];
        }
        for (DWORD r = 0; r < rows; ++r) {
            g_ranges.push_back({from + r * oldBytes, from + (r + 1) * oldBytes,
                                placed[i].from + r * newBytes - (from + r * oldBytes)});
            g_room.push_back(m.counts ? newBytes : oldBytes);
        }
    }
}

void *(*g_reserveForTest)(DWORD) = nullptr;
bool g_reservedForTest = false; // g_base came from g_reserveForTest: not this file's to release

void Free()
{
    if (g_base) {
        if (!g_reservedForTest) {
            VirtualFree(g_base, 0, MEM_RELEASE);
        }
        g_base = nullptr;
        g_reservedForTest = false;
    }
}

// The span's old addresses: from the first table's page to the end of the last one's page, as if the first stayed.
void Span(const Plan &p, bool larger, DWORD *low, DWORD *high)
{
    *low = p.tables[0].from & ~(kPage - 1);
    const std::vector<Placed> old = Place(p, larger, p.tables[0].from);
    *high = (old.back().from + old.back().size + kPage - 1) & ~(kPage - 1);
}

// What a second unchecked 16-bit number inside a record can add, one that counts bytes or words (relocate.h Table).
constexpr long long kSecondNumber = 0x10000;

// Whether a number of 16 bits, counted from a table's new start (of a matrix whose rows grow: from any row's), and a
// second one inside the record, can name an address in the old place of the tables: Map() would then move that
// address again (relocate.h Table). The name of the first such table, or nullptr. In this process's addresses, which
// do not wrap where a game address of the offline tests' copies can.
const char *ReachesOldPlace(const Plan &p, bool larger, const std::vector<Placed> &placed)
{
    using Wide = long long;
    const Wide oldLow = reinterpret_cast<DWORD>(Ptr(p.tables[0].from));
    const Wide oldHigh = oldLow + (p.tables[p.tableCount - 1].to - p.tables[0].from);
    for (int i = 0; i < p.tableCount; ++i) {
        const Wide start = reinterpret_cast<DWORD>(Ptr(placed[i].from));
        Wide lastRow = start;
        for (int k = 0; larger && k < p.enlarge->rowsCount; ++k) {
            const Rows &r = p.enlarge->rows[k];
            if (r.table == i) {
                lastRow = start + static_cast<Wide>(r.rows - 1) * r.newBytes;
            }
        }
        const Wide reach = 32768 * static_cast<Wide>(p.tables[i].entry) + kSecondNumber;
        if (start - reach < oldHigh && lastRow + reach > oldLow) {
            return p.tables[i].name;
        }
    }
    return nullptr;
}

// How many places are tried, and how many of them, the first ones, are the system's own choice.
constexpr int kPlaces = 8, kSystemPlaces = 6;

// A test only: how many of the first places are to be refused as if they were too near the old one
// (IMPRESSIONS_LIMIT_TABLES_NEAR).
int PretendedNear()
{
    wchar_t v[1024]; // (the test runner may pad it with spaces)
    const DWORD n = GetEnvironmentVariableW(L"IMPRESSIONS_LIMIT_TABLES_NEAR", v, 1024);
    return n > 0 && n < 1024 && v[0] >= L'0' && v[0] <= L'9' ? v[0] - L'0' : 0;
}

// Where the tables go in the span reserved at base; empty, with the reason, when the span may not be used. low and high:
// Span's, worked out once.
std::vector<Placed> PlaceIn(const Plan &p, bool larger, DWORD low, DWORD high, const BYTE *base, std::string *why)
{
    const DWORD newLow = reinterpret_cast<DWORD>(base) + kPage - core::site::g_imageShift;
    const DWORD shift = newLow - low;
    if (reinterpret_cast<DWORD>(base) > kHighest - (high - low) - 2 * kPage || shift == 0) {
        *why = "the new place " + Hex(newLow) + " is not below 2 GB";
        return {};
    }
    std::vector<Placed> placed = Place(p, larger, p.tables[0].from + shift);
    if (const char *table = ReachesOldPlace(p, larger, placed)) {
        *why = "the new place " + Hex(newLow) + " is too near the old one: a 16-bit number of table " + table +
               " could reach it";
        return {};
    }
    return placed;
}

// The first free place above the old one that may be used, reserved; nullptr: there is none below 2 GB.
BYTE *ReserveAbove(const Plan &p, bool larger, DWORD low, DWORD high)
{
    const DWORD bytes = high - low + 2 * kPage;
    constexpr DWORD kStep = 0x10000; // reservations start at whole 64 KB
    DWORD at = (reinterpret_cast<DWORD>(Ptr(p.tables[p.tableCount - 1].to)) + kStep - 1) & ~(kStep - 1);
    while (at <= kHighest - bytes) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(reinterpret_cast<void *>(at), &mbi, sizeof(mbi))) {
            return nullptr;
        }
        const DWORD end = reinterpret_cast<DWORD>(mbi.BaseAddress) + mbi.RegionSize;
        if (mbi.State != MEM_FREE || end - at < bytes) {
            if (end <= at || end > kHighest) {
                return nullptr;
            }
            at = (end + kStep - 1) & ~(kStep - 1);
            continue;
        }
        std::string why;
        if (!PlaceIn(p, larger, low, high, reinterpret_cast<BYTE *>(at), &why).empty()) {
            if (void *got = VirtualAlloc(reinterpret_cast<void *>(at), bytes, MEM_RESERVE, PAGE_NOACCESS)) {
                return static_cast<BYTE *>(got);
            }
        }
        at += kStep;
    }
    return nullptr;
}

// Step 2: reserve the span and commit the tables' pages. Returns where each table goes (empty: failed).
//
// Wherever the system puts it: a run that only reserves (Mode::kReserved) makes the same calls at the same point, so
// both start from the same allocations. Which place that is depends on what the process has loaded by then. One that
// may not be used is kept until another is found, or the system would give the same one again. Should all of the
// system's be too near, the last places are looked for further up.
//
// When the first place may be used, the calls and the memory taken from the process' heap are those of a search for one
// place only, in their order: the game's own allocations come after them, and traces compare their addresses.
std::vector<Placed> Reserve(const Plan &p, bool larger, std::string *why)
{
    DWORD low = 0, high = 0;
    Span(p, larger, &low, &high);
    const DWORD bytes = high - low + 2 * kPage;
    const int pretended = PretendedNear();
    g_reservedForTest = g_reserveForTest != nullptr;
    BYTE *refused[kPlaces];
    int refusedCount = 0;
    std::vector<Placed> placed;
    for (int i = 0; i < kPlaces && placed.empty(); ++i) {
        g_base = static_cast<BYTE *>(g_reserveForTest    ? g_reserveForTest(bytes)
                                     : i < kSystemPlaces ? VirtualAlloc(nullptr, bytes, MEM_RESERVE, PAGE_NOACCESS)
                                                         : ReserveAbove(p, larger, low, high));
        if (!g_base) {
            *why = "no address space for " + Hex(high - low) + " bytes";
        }
        else {
            placed = PlaceIn(p, larger, low, high, g_base, why);
            if (!placed.empty() && i < pretended) {
                *why = "the new place " + Hex(placed.front().from & ~(kPage - 1)) + " is taken as too near the old one (a test)";
                placed.clear();
            }
            if (placed.empty()) {
                refused[refusedCount++] = g_base;
                g_base = nullptr;
            }
        }
        if (placed.empty()) {
            core_log("limit tables: place %d of %d: %s", i + 1, kPlaces, why->c_str());
        }
        else if (i > 0) {
            core_log("limit tables: place %d of %d: 0x%lx is taken", i + 1, kPlaces,
                     static_cast<unsigned long>(placed.front().from));
        }
    }
    for (int i = 0; i < refusedCount && !g_reservedForTest; ++i) {
        VirtualFree(refused[i], 0, MEM_RELEASE);
    }
    if (placed.empty()) {
        *why += " (the last of " + std::to_string(kPlaces) + " places)";
        return {};
    }
    for (int i = 0; i < p.tableCount; ++i) {
        const DWORD a = placed[i].from & ~(kPage - 1);
        const DWORD b = (placed[i].from + placed[i].size + kPage - 1) & ~(kPage - 1);
        if (!VirtualAlloc(Ptr(a), b - a, MEM_COMMIT, PAGE_READWRITE)) {
            *why = std::string("cannot commit the pages of table ") + p.tables[i].name;
            Free();
            return {};
        }
    }
    return std::vector<Placed>(placed); // a copy: a block of the size that is kept, as the text above says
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

Mode Requested(Mode unset)
{
    // The test runner pads every variable of a traced run with spaces to one length (the environment's layout moves
    // the game's own allocations), so the value may be several hundred characters long.
    constexpr DWORD kChars = 1024;
    wchar_t v[kChars];
    DWORD n = GetEnvironmentVariableW(L"IMPRESSIONS_LIMIT_TABLES", v, kChars);
    if (n == 0) {
        return unset;
    }
    if (n >= kChars) {
        core_log("limit tables: IMPRESSIONS_LIMIT_TABLES is longer than %lu characters: not a mode, nothing moved",
                 static_cast<unsigned long>(kChars));
        return Mode::kOff;
    }
    while (n > 0 && v[n - 1] == L' ') {
        --n;
    }
    if (n == 0) {
        return unset;
    }
    v[n] = 0;
    char shown[64] = "";
    WideCharToMultiByte(CP_UTF8, 0, v, -1, shown, sizeof(shown), nullptr, nullptr);
    shown[sizeof(shown) - 1] = 0;
    for (const ModeInfo &m : kModes) {
        if (std::strcmp(shown, m.name) == 0) {
            return m.mode;
        }
    }
    if (std::strcmp(shown, "off") != 0) { // off: the game's own tables, asked for by name
        std::string names;
        for (const ModeInfo &m : kModes) {
            names += std::string(names.empty() ? "" : ", ") + m.name;
        }
        core_log("limit tables: IMPRESSIONS_LIMIT_TABLES is \"%s\": not a mode (%s), nothing moved", shown,
                 names.c_str());
    }
    return Mode::kOff;
}

bool Larger(Mode mode)
{
    for (const ModeInfo &m : kModes) {
        if (m.mode == mode) {
            return m.moves && m.larger;
        }
    }
    return false;
}

void LogLimits(const Limits &now, const Limits &game, bool tested, const char *note)
{
    if (!tested) {
        core_log("limits: THE EXE'S OWN: it is not the tested exe, so how many buildings, figures and routes it has is "
                 "not known");
        return;
    }
    if (now.buildings > game.buildings) {
        core_log("limits: LARGER: %d buildings, %d figures, %d routes (the game's own: %d, %d, %d)%s", now.buildings,
                 now.figures, now.routes, game.buildings, game.figures, game.routes, note);
        return;
    }
    core_log("limits: THE GAME'S OWN: %d buildings, %d figures, %d routes; a city that has gone past them cannot be "
             "loaded in this run (why: the \"limit tables:\" lines above; none: a test asked for it)",
             game.buildings, game.figures, game.routes);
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
    const ModeInfo *info = nullptr;
    for (const ModeInfo &m : kModes) {
        info = m.mode == mode ? &m : info;
    }
    if (!info) {
        return false;
    }
    const char *name = info->name;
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
    if (why.empty() && info->larger) {
        why = CheckLarger(p);
    }
    if (!why.empty()) {
        core_log("limit tables: nothing moved: %s", why.c_str());
        return false;
    }
    const std::vector<Placed> placed = Reserve(p, info->larger, &why);
    if (placed.empty()) {
        core_log("limit tables: nothing moved: %s", why.c_str());
        return false;
    }
    const DWORD low = p.tables[0].from, high = p.tables[p.tableCount - 1].to;
    const DWORD newLow = placed.front().from, newHigh = placed.back().from + placed.back().size;
    // Before the baseline returns: both take the same memory of the process' heap, too.
    BuildRanges(p, *info, placed);
    BuildFields(p, *info, placed);
    core::site::g_largerMemory = info->larger;
    core::site::g_largerCounts = info->larger ? p.enlarge->counts : nullptr;
    core::site::g_largerCountsCount = info->larger ? p.enlarge->countCount : 0;
    if (!info->moves) {
        core_log("limit tables: %s: 0x%lx bytes at 0x%lx (the tables' %d ranges committed), nothing moved", name,
                 static_cast<unsigned long>(newHigh - newLow), static_cast<unsigned long>(newLow), p.tableCount);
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
        core::site::g_largerMemory = false;
        core::site::g_largerCounts = nullptr;
        core::site::g_largerCountsCount = 0;
        core_log("limit tables: nothing moved: the code or the data cannot be made writable");
        return false;
    }
    for (const core::site::MovedRange &r : g_ranges) {
        std::memcpy(Ptr(r.from + r.shift), Ptr(r.from), r.to - r.from);
    }
    for (const Field &f : g_fields) {
        Write32(f.address, Read32(f.address) + g_adds[f.add]);
    }
    for (int i = 0; i < p.dataCount; ++i) {
        for (int k = 0; k < p.tableCount; ++k) {
            if (p.data[i].value >= p.tables[k].from && p.data[i].value < p.tables[k].to) {
                Write32(p.data[i].address, p.data[i].value + g_adds[k]);
            }
        }
    }
    Restore(undo);
    FlushInstructionCache(GetCurrentProcess(), Ptr(p.codeLow), p.codeHigh - p.codeLow);

    // Step 4.
    core::site::g_moved = g_ranges.data();
    core::site::g_movedCount = static_cast<int>(g_ranges.size());
    core::site::g_rangeRoom = g_room.data();
    core::site::g_movedLow = low;
    core::site::g_movedHigh = high;
    core::site::g_movedNewLow = newLow;
    core::site::g_movedNewHigh = newHigh;
    core::site::g_fieldAdds = g_adds.data();
    core::site::g_movedFields = g_fields.data();
    core::site::g_movedFieldCount = static_cast<int>(g_fields.size());
    core::site::g_largerLayout = info->larger;
    if (info->counts) {
        core::site::g_enlarged = p.enlarge->counts;
        core::site::g_enlargedCount = p.enlarge->countCount;
    }

    int guarded = 0;
    if (info->guarded) {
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
    core_log("limit tables: %s: %d tables 0x%lx..0x%lx now at 0x%lx..0x%lx (the first moved by 0x%lx), %d code fields "
             "(%d of them numbers) and %d data words rewritten, %d kept fields checked, %d old pages unreadable, %.1f ms",
             name, p.tableCount, static_cast<unsigned long>(low), static_cast<unsigned long>(high),
             static_cast<unsigned long>(newLow), static_cast<unsigned long>(newHigh),
             static_cast<unsigned long>(newLow - low), core::site::g_movedFieldCount,
             core::site::g_movedFieldCount - p.fieldCount, p.dataCount, p.keptCount, guarded,
             1000.0 * static_cast<double>(t1.QuadPart - t0.QuadPart) / static_cast<double>(f.QuadPart));
    for (int i = 0; info->larger && i < p.enlarge->countCount; ++i) {
        const DWORD start = p.enlarge->counts[i].start;
        core_log("limit tables: the table at 0x%lx is at 0x%lx, room for %lu records%s",
                 static_cast<unsigned long>(start), static_cast<unsigned long>(core::site::Map(start)),
                 static_cast<unsigned long>(p.enlarge->counts[i].count), info->counts ? "" : " (the game's count kept)");
    }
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
    core::site::g_fieldAdds = nullptr;
    core::site::g_largerLayout = false;
    core::site::g_largerMemory = false;
    core::site::g_largerCounts = nullptr;
    core::site::g_largerCountsCount = 0;
    core::site::g_enlarged = nullptr;
    core::site::g_enlargedCount = 0;
    core::site::g_rangeRoom = nullptr;
    g_ranges.clear();
    g_room.clear();
    g_fields.clear();
    g_adds.clear();
    Free();
}

DWORD SpanBytes(const Plan &p, bool larger)
{
    if (p.tableCount <= 0 || (larger && !p.enlarge)) {
        return 0;
    }
    DWORD low = 0, high = 0;
    Span(p, larger, &low, &high);
    return high - low + 2 * kPage;
}

void SetReserveForTest(void *(*reserve)(DWORD bytes))
{
    g_reserveForTest = reserve;
}

} // namespace core::relocate
