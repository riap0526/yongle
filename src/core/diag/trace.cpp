// Tick trace (trace.h).
#include "core/diag/trace.h"

#include "core/diag/background.h"
#include "core/diag/guard.h"
#include "core/log.h"
#include "core/hook/limit_table.h"
#include "core/hook/site.h"
#include "core/platform/exe_identity.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <cwchar>

namespace core::diag::trace {
namespace {

// The file's records (little-endian, as this process writes them).
constexpr std::uint32_t kRecordMagic = 0x43455254; // "TREC"
constexpr std::uint32_t kEndMagic = 0x444e4554;    // "TEND"
constexpr std::uint32_t kSnapMagic = 0x504e5354;   // "TSNP"
constexpr std::uint32_t kEventMagic = 0x54564554;  // "TEVT"
// Just before the end: how the run's window was (core/diag/background.h), a JSON object (its length, then the text).
constexpr std::uint32_t kTailMagic = 0x4c494154;   // "TAIL"
// 2: the records with page hashes are followed by the pages kept (their count, then each page's number and its bytes;
// the last page of .data as long as it is).
constexpr int kFormat = 2;
constexpr long kLogEvery = 1000;
constexpr std::size_t kFlushAt = 1 << 20;
constexpr unsigned long kMaxBlockBytes = 0x2000000; // a descriptor larger than this is not hashed (not a real block)

Feature g_feature{"tick trace (core/diag/trace)"};
Config g_config;
const char *g_state = "off";
bool g_active = false; // trace mode (the game layer's rules)
bool g_recording = false;
bool g_inTick = false; // Entry ran, Exit not yet
bool g_headerWritten = false;
std::string g_reimpl, g_reimplCountSha; // core/reimpl: the switches on, the count-only list
long g_reimplAudit = 0;
void (*g_doneHook)() = nullptr;
long g_tick = 0;
HANDLE g_file = INVALID_HANDLE_VALUE;
std::wstring g_path;
std::vector<unsigned char> g_buf;

// The run, for the header (Attach).
const Game *g_game = nullptr;
std::string g_exeSha, g_dllSha, g_savePath, g_saveSha, g_scriptSha, g_infList, g_commandLine, g_settingsSha;

// The block table as the header has it; dup[i] = an earlier block with the same memory (-1: none).
Block g_blocks[kMaxBlocks];
int g_dup[kMaxBlocks];
int g_blockCount = 0;
unsigned long g_pageCount = 0;
std::vector<std::uint64_t> g_hashes; // one record's block hashes
std::vector<std::uint64_t> g_pageHashes;
std::vector<unsigned char> g_masked; // a block with fields not hashed, copied with those fields zeroed

// The pages' contents (trace.h).
unsigned char *g_copy = nullptr;        // .data as it was at this tick's start (allocated when the trace starts)
unsigned long g_copySize = 0;
std::vector<unsigned char> g_keep;      // per page: 1 when its contents are kept
std::vector<std::uint64_t> g_keptHash;  // per page: its hash when it was last kept
std::vector<unsigned long> g_keepNow;   // the pages kept at this tick
bool g_keptAny = false;                 // a tick's pages were kept already (the first keeps every one)
unsigned long long g_keptBytes = 0;
unsigned long long g_keptLimit = kPageDataLimit;
bool g_overLimit = false;

std::uint32_t Rotl(std::uint32_t v, int r)
{
    return (v << r) | (v >> (32 - r));
}

std::uint32_t Read32(const unsigned char *p)
{
    std::uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

constexpr std::uint32_t kPrime1 = 2654435761u, kPrime2 = 2246822519u, kPrime3 = 3266489917u, kPrime4 = 668265263u, kPrime5 = 374761393u;

std::uint32_t Round(std::uint32_t acc, std::uint32_t in)
{
    return Rotl(acc + in * kPrime2, 13) * kPrime1;
}

std::uint32_t Avalanche(std::uint32_t h)
{
    h ^= h >> 15;
    h *= kPrime2;
    h ^= h >> 13;
    h *= kPrime3;
    h ^= h >> 16;
    return h;
}

// The tail (fewer than 16 bytes) into h: words, then bytes; each step is one-to-one in its input.
std::uint32_t Tail(std::uint32_t h, const unsigned char *p, std::size_t n, std::uint32_t k1, std::uint32_t k2)
{
    std::size_t i = 0;
    for (; i + 4 <= n; i += 4) {
        h = Rotl(h + Read32(p + i) * k1, 17) * kPrime4;
    }
    for (; i < n; ++i) {
        h = Rotl(h + p[i] * k2, 11) * kPrime1;
    }
    return h;
}

void Flush()
{
    if (g_buf.empty() || g_file == INVALID_HANDLE_VALUE) {
        g_buf.clear();
        return;
    }
    DWORD wrote = 0;
    if (!WriteFile(g_file, g_buf.data(), static_cast<DWORD>(g_buf.size()), &wrote, nullptr) || wrote != g_buf.size()) {
        core_log("trace: the file cannot be written (error %lu)", GetLastError());
        *static_cast<volatile int *>(nullptr) = 0; // inside the guard: the trace is switched off
    }
    g_buf.clear();
}

void Put(const void *p, std::size_t n)
{
    const unsigned char *b = static_cast<const unsigned char *>(p);
    g_buf.insert(g_buf.end(), b, b + n);
    if (g_buf.size() >= kFlushAt) {
        Flush();
    }
}

void Put32(std::uint32_t v)
{
    Put(&v, 4);
}

void Put64(std::uint64_t v)
{
    Put(&v, 8);
}

void CloseFile()
{
    if (g_file != INVALID_HANDLE_VALUE) {
        CloseHandle(g_file);
        g_file = INVALID_HANDLE_VALUE;
    }
    g_buf.clear();
}

std::string Utf8(const wchar_t *w)
{
    if (!w || !*w) {
        return std::string();
    }
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) {
        WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    }
    return s;
}

std::string Json(const std::string &s)
{
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
            o += static_cast<char>(c);
        }
        else if (c < 0x20) {
            char b[8];
            std::snprintf(b, sizeof(b), "\\u%04x", c);
            o += b;
        }
        else {
            o += static_cast<char>(c);
        }
    }
    return o + "\"";
}

std::string FileSha(const wchar_t *path)
{
    char hex[65];
    if (!path || !*path || !core::exe::Sha256File(path, hex, nullptr)) {
        return std::string();
    }
    return hex;
}

std::string ModuleSha(HMODULE m)
{
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(m, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        return std::string();
    }
    return FileSha(path);
}

// The saved game the game was started with: the command line's /sg=<path> (relative to the game's folder).
void SaveFromCommandLine()
{
    const wchar_t *cl = GetCommandLineW();
    g_commandLine = Utf8(cl);
    const wchar_t *p = cl;
    for (; *p; ++p) {
        if (_wcsnicmp(p, L"/sg=", 4) == 0) {
            break;
        }
    }
    if (!*p) {
        return;
    }
    p += 4;
    std::wstring rel;
    const bool quoted = *p == L'"';
    if (quoted) {
        ++p;
    }
    for (; *p && (quoted ? *p != L'"' : *p != L' '); ++p) {
        rel += *p;
    }
    wchar_t full[MAX_PATH];
    const DWORD n = GetFullPathNameW(rel.c_str(), MAX_PATH, full, nullptr);
    if (n == 0 || n >= MAX_PATH) {
        return;
    }
    g_savePath = Utf8(full);
    g_saveSha = FileSha(full);
}

// The .inf files of the game's folder (the game writes its own settings there): only recorded, never compared.
void InfFiles()
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(L"*.inf", &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if (!g_infList.empty()) {
            g_infList += ",";
        }
        g_infList += "[" + Json(Utf8(fd.cFileName)) + "," + Json(FileSha(fd.cFileName)) + "]";
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

void ReadBlocks()
{
    g_blockCount = g_game->blocks(g_blocks, kMaxBlocks);
    if (g_blockCount < 0) {
        g_blockCount = 0;
    }
    for (int i = 0; i < g_blockCount; ++i) {
        g_dup[i] = -1;
        for (int j = 0; j < i; ++j) {
            if (g_blocks[j].address == g_blocks[i].address && g_blocks[j].size == g_blocks[i].size &&
                g_blocks[j].count == g_blocks[i].count) {
                g_dup[i] = j;
                break;
            }
        }
    }
    g_hashes.assign(static_cast<std::size_t>(g_blockCount), 0);
}

unsigned long PageBytes(unsigned long p)
{
    const unsigned long at = p * kPage;
    return g_game->dataSize - at < kPage ? g_game->dataSize - at : kPage;
}

// Which pages' contents are kept (trace.h): a page with a byte in no block of the save, or one that shares bytes with
// a block whose fields are not hashed. From the block table of the header.
void ChooseKeptPages()
{
    g_keep.assign(g_pageCount, 1);
    const unsigned long long low = g_game->dataLow, end = low + g_game->dataSize;
    // The blocks as byte ranges sorted by their start (a page is wholly in the save when they cover it end to end).
    std::vector<std::pair<unsigned long long, unsigned long long>> r;
    for (int i = 0; i < g_blockCount; ++i) {
        const unsigned long long bytes = static_cast<unsigned long long>(g_blocks[i].size) * g_blocks[i].count;
        if (bytes > 0) {
            const unsigned long a = core::site::UnmapPointer(g_blocks[i].address); // a moved block: where it was
            r.emplace_back(a, a + bytes);
        }
    }
    for (std::size_t i = 1; i < r.size(); ++i) {
        for (std::size_t j = i; j > 0 && r[j].first < r[j - 1].first; --j) {
            std::swap(r[j], r[j - 1]);
        }
    }
    for (unsigned long p = 0; p < g_pageCount; ++p) {
        unsigned long long pos = low + p * kPage;
        const unsigned long long stop = pos + PageBytes(p);
        for (const auto &b : r) {
            if (b.second <= pos || b.first >= stop) {
                continue;
            }
            if (b.first > pos) {
                break; // a byte before this block is in none
            }
            pos = b.second;
            if (pos >= stop) {
                break;
            }
        }
        g_keep[p] = pos < stop ? 1 : 0;
    }
    for (const Mask &m : g_game->masks) {
        if (m.block < 0 || m.block >= g_blockCount) {
            continue; // refused with the header
        }
        const Block &b = g_blocks[m.block];
        const unsigned long long bytes = static_cast<unsigned long long>(b.size) * b.count;
        const unsigned long long at = core::site::UnmapPointer(b.address); // a moved block: where it was
        if (bytes == 0 || at < low || at + bytes > end) {
            continue;
        }
        for (unsigned long p = (at - low) / kPage; p <= (at + bytes - 1 - low) / kPage; ++p) {
            g_keep[p] = 1;
        }
    }
    g_keptHash.assign(g_pageCount, 0);
    g_keptAny = false;
    g_keptBytes = 0;
}

// The kept pages for the header: [[first,last],...] (inclusive runs of page numbers).
std::string KeptPagesJson()
{
    std::string s = "[";
    bool first = true;
    for (unsigned long p = 0; p < g_pageCount; ++p) {
        if (!g_keep[p] || (p > 0 && g_keep[p - 1])) {
            continue;
        }
        unsigned long q = p;
        while (q + 1 < g_pageCount && g_keep[q + 1]) {
            ++q;
        }
        s += (first ? "[" : ",[") + std::to_string(p) + "," + std::to_string(q) + "]";
        first = false;
    }
    return s + "]";
}

void WriteHeader()
{
    g_headerWritten = true;
    ReadBlocks();
    ChooseKeptPages();
    // Nothing is left out: an empty block is logged (its hash is that of no bytes), one too large to be a block stops
    // the trace.
    for (int i = 0; i < g_blockCount; ++i) {
        const unsigned long long bytes = static_cast<unsigned long long>(g_blocks[i].size) * g_blocks[i].count;
        if (bytes == 0) {
            core_log("trace: save block %d (0x%lx, %lu x %lu) is empty", i, g_blocks[i].address, g_blocks[i].size,
                     g_blocks[i].count);
        }
        else if (bytes > kMaxBlockBytes) {
            core_log("trace: save block %d (0x%lx, %lu x %lu) is larger than any block can be", i, g_blocks[i].address,
                     g_blocks[i].size, g_blocks[i].count);
            *static_cast<volatile int *>(nullptr) = 0;
        }
    }
    std::string h = "{\"format\":" + std::to_string(kFormat) + ",\"game\":" + Json(g_game->name);
    h += ",\"exe_sha256\":" + Json(g_exeSha) + ",\"dll_sha256\":" + Json(g_dllSha);
    h += ",\"command_line\":" + Json(g_commandLine);
    h += ",\"save\":" + Json(g_savePath) + ",\"save_sha256\":" + Json(g_saveSha);
    h += ",\"script_sha256\":" + Json(g_scriptSha) + ",\"inf\":[" + g_infList + "]";
    h += ",\"settings_sha256\":" + Json(g_settingsSha);
    h += ",\"reimpl\":" + Json(g_reimpl) + ",\"reimpl_count\":" + Json(g_reimplCountSha);
    h += ",\"reimpl_audit\":" + std::to_string(g_reimplAudit);
    h += ",\"ticks\":" + std::to_string(g_config.ticks) + ",\"k\":" + std::to_string(g_config.perFrame);
    h += ",\"seed\":" + std::to_string(g_config.seed) + ",\"pages_every\":" + std::to_string(g_config.pagesEvery);
    h += ",\"delay_ms\":" + std::to_string(g_config.delayMs);
    h += std::string(",\"window\":") + (core::diag::background::On() ? "\"background\"" : "\"foreground\"");
    h += ",\"snapshots\":[";
    for (std::size_t i = 0; i < g_config.snapshots.size(); ++i) {
        h += (i ? "," : "") + std::to_string(g_config.snapshots[i]);
    }
    h += std::string("],\"snapshot_end\":") + (g_config.snapshotEnd ? "true" : "false") + ",\"pokes\":[";
    for (std::size_t i = 0; i < g_config.pokes.size(); ++i) {
        const Poke &p = g_config.pokes[i];
        h += (i ? ",[" : "[") + std::to_string(p.tick) + "," + std::to_string(p.address) + "," +
             std::to_string(p.value) + "]";
    }
    h += "],\"options\":" + Json(g_game->options) + ",\"speed\":" + std::to_string(g_game->speed());
    h += ",\"data_low\":" + std::to_string(g_game->dataLow) + ",\"data_size\":" + std::to_string(g_game->dataSize);
    h += ",\"page\":" + std::to_string(kPage) + ",\"page_count\":" + std::to_string(g_pageCount);
    h += ",\"page_data\":{\"pages\":" + KeptPagesJson() + ",\"limit\":" + std::to_string(g_keptLimit) + "}";
    if (core::site::g_movedCount > 0) { // only when tables were moved: other runs' headers are as before
        h += ",\"moved\":[";
        for (int i = 0; i < core::site::g_movedCount; ++i) {
            const core::site::MovedRange &r = core::site::g_moved[i];
            h += (i ? ",[" : "[") + std::to_string(r.from) + "," + std::to_string(r.to) + "," +
                 std::to_string(r.shift) + "]";
        }
        h += "]";
    }
    if (core::site::g_enlargedCount > 0) { // only when tables hold more records: [the table's old address, records]
        h += ",\"enlarged\":[";
        for (int i = 0; i < core::site::g_enlargedCount; ++i) {
            h += (i ? ",[" : "[") + std::to_string(core::site::g_enlarged[i].start) + "," +
                 std::to_string(core::site::g_enlarged[i].count) + "]";
        }
        h += "]";
    }
    if (g_game->view) { // only with a copy hashed in place of the memory: other runs' headers are as before
        h += ",\"view\":" + Json(g_game->view->name);
    }
    h += ",\"blocks\":[";
    for (int i = 0; i < g_blockCount; ++i) {
        h += (i ? ",[" : "[") + std::to_string(core::site::UnmapPointer(g_blocks[i].address)) + "," +
             std::to_string(g_blocks[i].size) + "," +
             std::to_string(g_blocks[i].count) + "]";
    }
    h += "],\"masks\":[";
    for (std::size_t i = 0; i < g_game->masks.size(); ++i) {
        const Mask &m = g_game->masks[i];
        h += (i ? ",[" : "[") + std::to_string(m.block) + "," + std::to_string(m.offset) + "," + std::to_string(m.size) +
             "," + Json(m.kind) + "," + std::to_string(m.clock) + "," + Json(m.why) + "]";
    }
    h += "]}\n";
    Put(h.data(), h.size());
    for (const Mask &m : g_game->masks) {
        const bool known = std::strcmp(m.kind, "time") == 0 || std::strcmp(m.kind, "pointer") == 0 ||
                           std::strcmp(m.kind, "padding") == 0;
        if (!known || m.block < 0 || m.block >= g_blockCount || m.size == 0 ||
            m.offset + m.size > g_blocks[m.block].size) {
            core_log("trace: a field not hashed (block %d +0x%lx, %lu bytes, %s) is not within the block's record",
                     m.block, m.offset, m.size, m.kind);
            *static_cast<volatile int *>(nullptr) = 0;
        }
        core_log("trace: block %d +0x%lx (%lu bytes) of each record is not hashed: %s (%s)", m.block, m.offset, m.size,
                 m.kind, m.why);
    }
    unsigned long kept = 0;
    for (unsigned char k : g_keep) {
        kept += k;
    }
    core_log("trace: the contents of %lu of the %lu pages are kept when they change (at most %llu bytes)", kept,
             g_pageCount, g_keptLimit);
    core_log("trace: header written: %d save blocks, .data 0x%lx + %lu (%lu pages), %ld ticks, %ld a frame, seed %lu, "
             "pages every %ld ticks, delay %ld ms, %u snapshot(s)%s, %u poke(s)", g_blockCount, g_game->dataLow,
             g_game->dataSize, g_pageCount, g_config.ticks, g_config.perFrame, g_config.seed, g_config.pagesEvery,
             g_config.delayMs, static_cast<unsigned>(g_config.snapshots.size()), g_config.snapshotEnd ? " + end" : "",
             static_cast<unsigned>(g_config.pokes.size()));
}

bool SameTable()
{
    Block now[kMaxBlocks];
    const int n = g_game->blocks(now, kMaxBlocks);
    if (n != g_blockCount) {
        return false;
    }
    for (int i = 0; i < n; ++i) {
        if (now[i].address != g_blocks[i].address || now[i].size != g_blocks[i].size ||
            now[i].count != g_blocks[i].count) {
            return false;
        }
    }
    return true;
}

std::uint64_t BlockHash(int i)
{
    const Block &b = g_blocks[i];
    const unsigned long long bytes = static_cast<unsigned long long>(b.size) * b.count;
    if (bytes == 0) {
        return Hash(nullptr, 0); // logged with the header
    }
    bool masked = false;
    for (const Mask &m : g_game->masks) {
        masked = masked || m.block == i;
    }
    const void *from = reinterpret_cast<const void *>(b.address);
    if (g_game->view) {
        const void *copy = g_game->view->locate(b.address, static_cast<unsigned long>(bytes));
        from = copy ? copy : from;
    }
    if (!masked) {
        return Hash(from, static_cast<std::size_t>(bytes));
    }
    g_masked.resize(static_cast<std::size_t>(bytes));
    std::memcpy(g_masked.data(), from, g_masked.size());
    for (const Mask &m : g_game->masks) {
        if (m.block == i) {
            for (unsigned long r = 0; r < b.count; ++r) {
                std::memset(g_masked.data() + r * b.size + m.offset, 0, m.size);
            }
        }
    }
    return Hash(g_masked.data(), g_masked.size());
}

// The page hashes of this tick from the copy, and which pages are kept now. False when keeping them would pass the
// limit (nothing of this tick is written then).
bool ChoosePagesNow()
{
    const unsigned char *d = g_copy;
    g_keepNow.clear();
    unsigned long long bytes = 0;
    for (unsigned long p = 0; p < g_pageCount; ++p) {
        g_pageHashes[p] = Hash(d + p * kPage, PageBytes(p));
        if (g_keep[p] && (!g_keptAny || g_pageHashes[p] != g_keptHash[p])) {
            g_keepNow.push_back(p);
            bytes += PageBytes(p);
        }
    }
    if (g_keptBytes + bytes > g_keptLimit) {
        core_log("trace: the pages' contents would pass %llu bytes at tick %ld (%llu kept, %llu more): the trace stops "
                 "without an end record", g_keptLimit, g_tick, g_keptBytes, bytes);
        return false;
    }
    g_keptBytes += bytes;
    g_keptAny = true;
    for (unsigned long p : g_keepNow) {
        g_keptHash[p] = g_pageHashes[p];
    }
    return true;
}

void Record(int kind, std::uint32_t random, bool pages)
{
    for (int i = 0; i < g_blockCount; ++i) {
        g_hashes[i] = g_dup[i] >= 0 ? g_hashes[g_dup[i]] : BlockHash(i);
    }
    if (pages && !ChoosePagesNow()) {
        g_overLimit = true;
        return;
    }
    Put32(kRecordMagic);
    Put32(static_cast<std::uint32_t>(g_tick));
    Put32(static_cast<std::uint32_t>(g_game->gameTicks()));
    Put32(g_game->frame());
    const unsigned char flags[4] = {static_cast<unsigned char>(g_game->screen()), static_cast<unsigned char>(kind),
                                    static_cast<unsigned char>(pages ? 1 : 0), 0};
    Put(flags, 4);
    Put32(static_cast<std::uint32_t>(g_blockCount));
    Put64(random);
    Put(g_hashes.data(), g_hashes.size() * 8);
    if (pages) {
        Put(g_pageHashes.data(), g_pageHashes.size() * 8);
        Put32(static_cast<std::uint32_t>(g_keepNow.size()));
        for (unsigned long p : g_keepNow) {
            Put32(static_cast<std::uint32_t>(p));
            Put(g_copy + p * kPage, PageBytes(p));
        }
    }
}

std::wstring SnapPath(long tick, const wchar_t *ext = L"snap")
{
    std::wstring base = g_path;
    const std::size_t dot = base.rfind(L'.');
    const std::size_t slash = base.find_last_of(L"\\/");
    if (dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash)) {
        base.resize(dot);
    }
    wchar_t num[24];
    std::swprintf(num, 24, L".%ld.%ls", tick, ext);
    return base + num;
}

// A dword of .data as this tick's copy has it (address as the exe has it; the caller checked the range).
std::uint32_t CopyDword(unsigned long address)
{
    std::uint32_t v = 0;
    std::memcpy(&v, g_copy + (address - (g_game->dataLow - core::site::g_imageShift)), 4);
    return v;
}

// Whether n bytes from address are committed memory this process can read (the game's heap: an object a stale pointer
// leads to may be gone).
bool Readable(unsigned long address, unsigned long n)
{
    const unsigned long long end = static_cast<unsigned long long>(address) + n;
    unsigned long long at = address;
    while (at < end) {
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(reinterpret_cast<const void *>(static_cast<std::uintptr_t>(at)), &m, sizeof(m)) ||
            m.State != MEM_COMMIT || (m.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
            !(m.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                           PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) {
            return false;
        }
        at = reinterpret_cast<std::uintptr_t>(m.BaseAddress) + m.RegionSize;
    }
    return true;
}

bool HexToBytes(const std::string &hex, unsigned char out[32])
{
    if (hex.size() != 64) {
        return false;
    }
    for (int i = 0; i < 32; ++i) {
        unsigned v = 0;
        if (std::sscanf(hex.c_str() + 2 * i, "%2x", &v) != 1) {
            return false;
        }
        out[i] = static_cast<unsigned char>(v);
    }
    return true;
}

// The game's memory outside .data that the snapshot of tick goes with (trace.h HeapRow): each row's cells and counts
// from this tick's copy of .data (the snapshot's own values), each object's bytes from the memory itself. Written in
// pieces (no buffer of its size), then hashed from the file and the hash appended.
void WriteHeap(long tick, const std::wstring &snapPath)
{
    const std::vector<HeapRow> &rows = g_game->heap;
    struct Piece {
        std::uint32_t row, cell, address, length, flags;
    };
    std::vector<Piece> pieces;
    unsigned long long bytes = 0;
    long unreadable = 0;
    for (std::size_t r = 0; r < rows.size(); ++r) {
        const HeapRow &h = rows[r];
        for (long k = 0; k < h.cells; ++k) {
            const std::uint32_t p = CopyDword(h.cell + h.cellStride * static_cast<unsigned long>(k));
            if (!p) {
                continue;
            }
            const std::uint32_t n = h.countAt ? CopyDword(h.countAt + h.countStride * static_cast<unsigned long>(k)) : 1;
            const unsigned long long len = static_cast<unsigned long long>(n) * h.each;
            Piece c{static_cast<std::uint32_t>(r), static_cast<std::uint32_t>(k), p, 0, 0};
            if (n > h.maxCount || len > 0xffffffffull - p || !Readable(p, static_cast<unsigned long>(len))) {
                c.flags = kHeapUnreadable;
                ++unreadable;
            }
            else {
                c.length = static_cast<std::uint32_t>(len);
                bytes += len;
            }
            pieces.push_back(c);
        }
    }
    const std::wstring path = SnapPath(tick, L"heap");
    unsigned char snapSha[32];
    if (!HexToBytes(FileSha(snapPath.c_str()), snapSha)) {
        core_log("trace: the snapshot of tick %ld cannot be read back for its .heap", tick);
        *static_cast<volatile int *>(nullptr) = 0;
    }
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        core_log("trace: the .heap of tick %ld cannot be created (error %lu)", tick, GetLastError());
        *static_cast<volatile int *>(nullptr) = 0;
    }
    bool ok = true;
    const auto put = [&](const void *d, std::size_t n) {
        DWORD w = 0;
        ok = ok && (n == 0 || (WriteFile(f, d, static_cast<DWORD>(n), &w, nullptr) && w == n));
    };
    const std::uint32_t head[5] = {kHeapMagic, 1, static_cast<std::uint32_t>(tick),
                                   static_cast<std::uint32_t>(rows.size()), static_cast<std::uint32_t>(pieces.size())};
    put(head, sizeof(head));
    put(snapSha, 32);
    for (const HeapRow &h : rows) {
        char kind[24] = {};
        std::strncpy(kind, h.kind ? h.kind : "", 23);
        put(kind, 24);
        const std::uint32_t v[7] = {static_cast<std::uint32_t>(h.cell), static_cast<std::uint32_t>(h.cellStride),
                                    static_cast<std::uint32_t>(h.cells), static_cast<std::uint32_t>(h.countAt),
                                    static_cast<std::uint32_t>(h.countStride), static_cast<std::uint32_t>(h.each),
                                    static_cast<std::uint32_t>(h.maxCount)};
        put(v, sizeof(v));
    }
    for (const Piece &c : pieces) {
        put(&c, sizeof(c));
        put(reinterpret_cast<const void *>(static_cast<std::uintptr_t>(c.address)), c.length);
    }
    CloseHandle(f);
    unsigned char own[32];
    ok = ok && HexToBytes(FileSha(path.c_str()), own);
    if (ok) {
        f = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        ok = f != INVALID_HANDLE_VALUE;
        if (ok) {
            put(own, 32);
            CloseHandle(f);
        }
    }
    if (!ok) {
        core_log("trace: the .heap of tick %ld cannot be written (error %lu)", tick, GetLastError());
        *static_cast<volatile int *>(nullptr) = 0;
    }
    core_log("trace: .heap of tick %ld written: %zu objects, %llu bytes, %ld not kept (not readable or too many "
             "elements)", tick, pieces.size(), bytes, unreadable);
}

void Snapshot(long tick)
{
    const std::wstring path = SnapPath(tick);
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        core_log("trace: the snapshot of tick %ld cannot be created (error %lu)", tick, GetLastError());
        *static_cast<volatile int *>(nullptr) = 0;
    }
    const std::uint32_t head[4] = {kSnapMagic, static_cast<std::uint32_t>(tick),
                                   static_cast<std::uint32_t>(g_game->dataLow),
                                   static_cast<std::uint32_t>(g_game->dataSize)};
    DWORD w1 = 0, w2 = 0;
    const bool ok = WriteFile(f, head, sizeof(head), &w1, nullptr) &&
                    WriteFile(f, g_copy, g_game->dataSize, &w2, nullptr) &&
                    w2 == g_game->dataSize;
    CloseHandle(f);
    if (!ok) {
        core_log("trace: the snapshot of tick %ld cannot be written (error %lu)", tick, GetLastError());
        *static_cast<volatile int *>(nullptr) = 0;
    }
    core_log("trace: snapshot of tick %ld written (%lu bytes)", tick, g_game->dataSize);
    if (!g_game->heap.empty()) {
        WriteHeap(tick, path);
    }
}

bool SnapshotWanted(long tick)
{
    if (g_config.snapshotEnd && tick == g_config.ticks - 1) {
        return true;
    }
    for (long t : g_config.snapshots) {
        if (t == tick) {
            return true;
        }
    }
    return false;
}

void WriteEnd(const char *why)
{
    if (!g_headerWritten) {
        WriteHeader();
    }
    const std::string tail = core::diag::background::TailJson();
    Put32(kTailMagic);
    Put32(static_cast<std::uint32_t>(tail.size()));
    Put(tail.data(), tail.size());
    const std::uint32_t len = static_cast<std::uint32_t>(std::strlen(why));
    Put32(kEndMagic);
    Put32(static_cast<std::uint32_t>(g_tick));
    Put32(len);
    Put(why, len);
    Flush();
    CloseFile();
}

struct Sample {
    std::uint32_t random, other;
};

// The game layer's copy (View) for this record; one that cannot be made is a fault like any other.
void PrepareView()
{
    if (g_game->view && !g_game->view->prepare()) {
        core_log("trace: the copy (%s) could not be made at tick %ld", g_game->view->name, g_tick);
        *static_cast<volatile int *>(nullptr) = 0;
    }
}

void EntryBody(void *p)
{
    const Sample &s = *static_cast<Sample *>(p);
    if (!g_headerWritten) {
        WriteHeader();
        core::diag::background::NoteFirstTick(); // whether the window is in front when the recording starts
    }
    else if (!SameTable()) {
        core_log("trace: the save's block table changed at tick %ld (another game loaded?)", g_tick);
        *static_cast<volatile int *>(nullptr) = 0;
    }
    for (const Poke &k : g_config.pokes) {
        if (k.tick == g_tick) {
            volatile unsigned char *b = reinterpret_cast<volatile unsigned char *>(
                core::site::Map(k.address - core::site::g_imageShift) + core::site::g_imageShift); // moved: new place
            *b = static_cast<unsigned char>(*b ^ k.value);
            core_log("trace: poke at tick %ld: 0x%lx ^= 0x%x", g_tick, k.address, k.value);
        }
    }
    PrepareView();
    const bool pages = g_tick % g_config.pagesEvery == 0 || g_tick == g_config.ticks - 1;
    const bool snapshot = SnapshotWanted(g_tick);
    if (pages || snapshot) {
        // One copy for the page hashes, the pages kept and the snapshot (trace.h). With tables moved to memory of
        // our own (core/hook/relocate.h): their part as the game names it, read from the new place. The game's own
        // pointers into them stay as they are (the new addresses): the header gives each table's shift, and the
        // comparison accepts a dword that differs by exactly that (a value equal in both runs is never touched).
        if (g_game->view) {
            g_game->view->copyData(g_copy);
        }
        else {
            core::site::CopyFromGame(g_copy, g_game->dataLow - core::site::g_imageShift, g_game->dataSize);
        }
    }
    if (snapshot) {
        Snapshot(g_tick);
    }
    Record(0, s.random, pages);
}

void ExitBody(void *p)
{
    const Sample &s = *static_cast<Sample *>(p);
    PrepareView();
    Record(1, s.random, false);
    if (g_tick % kLogEvery == 0) {
        core_log("trace: tick %ld (game tick %ld, frame %u, screen %d): blocks %016llx, random 0x%08lx, other random "
                 "0x%08lx", g_tick, g_game->gameTicks(), g_game->frame(), g_game->screen(),
                 static_cast<unsigned long long>(Hash(g_hashes.data(), g_hashes.size() * 8)),
                 static_cast<unsigned long>(s.random), static_cast<unsigned long>(s.other));
    }
    ++g_tick;
    if (g_tick >= g_config.ticks) {
        g_recording = false;
        WriteEnd("done");
        g_state = "done";
        core_log("trace: done: %ld ticks recorded, %llu bytes of page contents kept", g_tick, g_keptBytes);
        if (g_doneHook) {
            g_doneHook();
        }
    }
}

void Failed(const char *why)
{
    g_state = "failed";
    g_active = false;
    g_recording = false;
    CloseFile(); // no end record: the comparison refuses a file cut short
    core_log("trace: off (%s); the game goes on as without it", why);
}

bool Open(const wchar_t *path)
{
    g_path = path;
    g_file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (g_file == INVALID_HANDLE_VALUE) {
        core_log("trace: %ls cannot be created (error %lu)", path, GetLastError());
        return false;
    }
    return true;
}

bool Start(const Game &g, const wchar_t *path)
{
    static Game game = g;
    game = g;
    g_game = &game;
    // Every pointer and count of the heap rows in .data (as the exe has it: the copy of .data starts there).
    const unsigned long exeLow = g.dataLow - core::site::g_imageShift;
    const auto inData = [&](unsigned long a, unsigned long stride, long n) {
        const unsigned long long last = static_cast<unsigned long long>(a) +
                                        static_cast<unsigned long long>(stride) * static_cast<unsigned long long>(n - 1);
        return n >= 1 && a >= exeLow && last + 4 <= static_cast<unsigned long long>(exeLow) + g.dataSize;
    };
    for (const HeapRow &h : g.heap) {
        if (!h.kind || std::strlen(h.kind) > 23 || h.each == 0 || !inData(h.cell, h.cellStride, h.cells) ||
            (h.countAt && !inData(h.countAt, h.countStride, h.cells))) {
            core_log("trace: the heap row %s at 0x%lx is not in .data or not a row", h.kind ? h.kind : "(none)",
                     h.cell);
            Failed("a heap row is not in .data");
            return false;
        }
    }
    for (const Poke &p : g_config.pokes) {
        if (p.address < g.dataLow || p.address - g.dataLow >= g.dataSize || p.tick >= g_config.ticks) {
            core_log("trace: poke at tick %ld, 0x%lx is not in .data (0x%lx + %lu) or not within the ticks", p.tick,
                     p.address, g.dataLow, g.dataSize);
            Failed("a poke is not in .data");
            return false;
        }
    }
    if (!Open(path)) {
        Failed("no file");
        return false;
    }
    g_pageCount = (g.dataSize + kPage - 1) / kPage;
    g_pageHashes.assign(g_pageCount, 0);
    // The copy now, not at the first tick: without the memory the trace never starts.
    if (g_copySize != g.dataSize) {
        if (g_copy) {
            VirtualFree(g_copy, 0, MEM_RELEASE);
        }
        g_copySize = 0;
        g_copy = static_cast<unsigned char *>(VirtualAlloc(nullptr, g.dataSize, MEM_COMMIT | MEM_RESERVE,
                                                           PAGE_READWRITE));
        if (!g_copy) {
            core_log("trace: no memory for the copy of .data (%lu bytes, error %lu)", g.dataSize, GetLastError());
            CloseFile();
            Failed("no memory for the copy of .data");
            return false;
        }
        g_copySize = g.dataSize;
    }
    g_overLimit = false;
    g_buf.reserve(kFlushAt + 65536);
    g_active = true;
    g_recording = true;
    g_state = "waiting";
    core_log("trace: on: %ls; %ld ticks, %ld a frame, seed %lu, delay %ld ms (game %s: %s)", path, g_config.ticks,
             g_config.perFrame, g_config.seed, g_config.delayMs, g.name, g.options);
    return true;
}

} // namespace

std::uint64_t Hash(const void *data, std::size_t size)
{
    const unsigned char *p = static_cast<const unsigned char *>(data);
    std::uint32_t v1 = kPrime1 + kPrime2, v2 = kPrime2, v3 = 0, v4 = 0u - kPrime1;
    std::size_t i = 0;
    for (; i + 16 <= size; i += 16) {
        v1 = Round(v1, Read32(p + i));
        v2 = Round(v2, Read32(p + i + 4));
        v3 = Round(v3, Read32(p + i + 8));
        v4 = Round(v4, Read32(p + i + 12));
    }
    const std::uint32_t n = static_cast<std::uint32_t>(size);
    // Two merges of the four lanes, each one-to-one in every lane (sum and xor of rotations).
    std::uint32_t a = Rotl(v1, 1) + Rotl(v2, 7) + Rotl(v3, 12) + Rotl(v4, 18) + n;
    std::uint32_t b = (Rotl(v1, 5) ^ Rotl(v2, 11) ^ Rotl(v3, 23) ^ Rotl(v4, 29)) + n * kPrime5;
    a = Avalanche(Tail(a, p + i, size - i, kPrime3, kPrime5));
    b = Avalanche(Tail(b ^ kPrime4, p + i, size - i, kPrime5 | 1u, kPrime3));
    return (static_cast<std::uint64_t>(a) << 32) | b;
}

bool ExeDataSection(unsigned long *low, unsigned long *size)
{
    const BYTE *base = reinterpret_cast<const BYTE *>(GetModuleHandleW(nullptr));
    const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    if (!base || dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return false;
    }
    const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
    const IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (std::memcmp(s[i].Name, ".data", 6) == 0) {
            *low = reinterpret_cast<unsigned long>(base) + s[i].VirtualAddress;
            *size = s[i].Misc.VirtualSize;
            return true;
        }
    }
    return false;
}

void Configure(const Config &c)
{
    CloseFile();
    g_config = c;
    g_state = c.on ? "waiting" : "off";
    g_active = g_recording = g_inTick = g_headerWritten = false;
    g_tick = 0;
}

bool Requested()
{
    return g_config.on;
}

const Config &Settings()
{
    return g_config;
}

bool Attach(const Game &g)
{
    if (!g_config.on) {
        return false;
    }
    // The test runner pads both paths with trailing spaces to one fixed length (PaddedEnvPath).
    std::wstring path;
    if (!PaddedEnvPath(L"IMPRESSIONS_TRACE", &path)) {
        Failed("the script asks for a trace but IMPRESSIONS_TRACE names no file");
        return false;
    }
    // What was run, while nothing has changed yet (the game reads its save on its first frame).
    g_exeSha = ModuleSha(nullptr);
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&Attach), &self);
    g_dllSha = ModuleSha(self);
    std::wstring script;
    g_scriptSha = PaddedEnvPath(L"IMPRESSIONS_AUTORUN", &script) ? FileSha(script.c_str()) : std::string();
    SaveFromCommandLine();
    InfFiles();
    g_settingsSha = FileSha(g.settings.c_str());
    core_log("trace: exe %s, DLL %s, save %s (%s), script %s", g_exeSha.c_str(), g_dllSha.c_str(), g_savePath.c_str(),
             g_saveSha.c_str(), g_scriptSha.c_str());
    return Start(g, path.c_str());
}

bool AttachForTest(const Config &c, const Game &g, const wchar_t *path)
{
    Configure(c);
    return Start(g, path);
}

void ResetForTest()
{
    Configure(Config{});
    g_feature.off = false;
    g_reimpl.clear();
    g_reimplCountSha.clear();
    g_reimplAudit = 0;
    g_doneHook = nullptr;
    g_keptLimit = kPageDataLimit;
}

void SetPageDataLimitForTest(unsigned long long bytes)
{
    g_keptLimit = bytes;
}

void Refuse(const char *why)
{
    if (g_config.on) {
        Failed(why);
    }
}

bool Active()
{
    return g_active && Enabled(g_feature);
}

bool Recording()
{
    return g_recording && Enabled(g_feature);
}

long PerFrame()
{
    return g_config.perFrame;
}

long DelayMs()
{
    return g_config.delayMs;
}

unsigned long Seed()
{
    return g_config.seed;
}

void Entry(std::uint32_t random, std::uint32_t other)
{
    if (!Recording()) {
        return;
    }
    if (g_inTick) {
        Failed("a tick started inside a tick");
        return;
    }
    g_inTick = true;
    g_state = "recording";
    Sample s{random, other};
    if (!Guarded(g_feature, &EntryBody, &s)) {
        Failed("a fault at the start of a tick");
    }
    else if (g_overLimit) {
        Failed("the pages' contents passed their limit");
    }
}

void Exit(std::uint32_t random, std::uint32_t other)
{
    if (!Recording()) {
        return;
    }
    if (!g_inTick) {
        Failed("a tick ended that had not started");
        return;
    }
    g_inTick = false;
    Sample s{random, other};
    if (!Guarded(g_feature, &ExitBody, &s)) {
        Failed("a fault at the end of a tick");
    }
}

void Note(Event e)
{
    if (!Recording() || !g_headerWritten) {
        return;
    }
    struct Ctx {
        Event e;
    } c{e};
    auto body = [](void *p) {
        const Event ev = static_cast<Ctx *>(p)->e;
        Put32(kEventMagic);
        Put32(static_cast<std::uint32_t>(g_tick));
        Put32(static_cast<std::uint32_t>(g_game->gameTicks()));
        Put32(g_game->frame());
        const unsigned char f[4] = {static_cast<unsigned char>(g_game->screen()), static_cast<unsigned char>(ev), 0, 0};
        Put(f, 4);
        core_log("trace: event %d at tick %ld (frame %u, screen 0x%02x)", static_cast<int>(ev), g_tick,
                 g_game->frame(), g_game->screen());
    };
    if (!Guarded(g_feature, body, &c)) {
        Failed("a fault writing an event");
    }
}

void Stop(const char *why)
{
    if (!Recording()) {
        if (g_config.on && g_active && std::strcmp(g_state, "done") != 0) {
            Failed(why);
        }
        return;
    }
    if (!g_headerWritten) {
        // Nothing recorded yet (e.g. refused at start-up, before the game has read its save): the header is not
        // written now, when the game's tables may not be ready; the file has no end record, so it is refused.
        core_log("trace: stopped before the first tick: %s", why);
        Failed(why);
        return;
    }
    g_recording = false;
    struct Ctx {
        const char *why;
    } c{why};
    if (Guarded(g_feature, [](void *p) { WriteEnd(static_cast<Ctx *>(p)->why); }, &c)) {
        core_log("trace: stopped at tick %ld: %s", g_tick, why);
    }
    Failed(why);
}

const char *State()
{
    return g_state;
}

void SetReimplFields(const std::string &reimpl, const std::string &countSha, long audit)
{
    g_reimpl = reimpl;
    g_reimplCountSha = countSha;
    g_reimplAudit = audit;
}

void SetDoneHook(void (*fn)())
{
    g_doneHook = fn;
}

std::string FileSha256(const wchar_t *path)
{
    return FileSha(path);
}

bool PaddedEnvPath(const wchar_t *name, std::wstring *out)
{
    wchar_t buf[kPaddedEnvChars];
    DWORD n = GetEnvironmentVariableW(name, buf, kPaddedEnvChars);
    if (n == 0 || n >= kPaddedEnvChars) {
        return false; // not set, or too long for the buffer (n is then the size it would need)
    }
    while (n > 0 && buf[n - 1] == L' ') {
        --n;
    }
    if (n == 0 || n >= MAX_PATH) {
        return false;
    }
    out->assign(buf, n);
    return true;
}

std::string ModuleSha256(void *module)
{
    return ModuleSha(static_cast<HMODULE>(module));
}

void SaveOnCommandLine(std::string *path, std::string *sha)
{
    SaveFromCommandLine();
    *path = g_savePath;
    *sha = g_saveSha;
}

} // namespace core::diag::trace
