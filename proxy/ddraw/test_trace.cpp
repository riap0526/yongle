// Offline test of core/diag/trace (not the game): the hash changes for any single-bit flip and for a different
// length; a run on a fake game writes the header, one record at each tick's start and end (the pages where asked),
// the planted byte (poke) before the tick's record, the snapshots, and the end record; a stop before the last tick and
// a fault leave a file the comparison refuses (an early end, no end at all); trace mode is off afterwards.
#include "core/diag/guard.h"
#include "core/diag/trace.h"
#include "core/log.h"
#include "core/platform/exe_identity.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>

namespace core::output { // core/platform/exe_identity's notice (linked for its SHA-256)
void SetNoticeFromFirstFrame(const char *, unsigned) {}
} // namespace core::output

namespace tr = core::diag::trace;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("  %-90s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

std::uint32_t g_lcg = 12345;
std::uint32_t Next()
{
    g_lcg = g_lcg * 1103515245u + 12345u;
    return g_lcg >> 8;
}

// --- the hash

void HashTests()
{
    const std::size_t size = 4252837; // the save's blocks of Zeus together
    std::vector<unsigned char> d(size);
    for (auto &b : d) {
        b = static_cast<unsigned char>(Next());
    }
    const std::uint64_t h0 = tr::Hash(d.data(), size);
    int missed = 0, tried = 0;
    for (int k = 0; k < 4000; ++k) {
        const std::size_t at = Next() % size;
        for (int bit = 0; bit < 8; ++bit) {
            d[at] ^= static_cast<unsigned char>(1u << bit);
            missed += tr::Hash(d.data(), size) == h0 ? 1 : 0;
            ++tried;
            d[at] ^= static_cast<unsigned char>(1u << bit);
        }
    }
    char what[160];
    std::snprintf(what, sizeof(what), "4.25 MB: each of %d single-bit flips at random places changes the hash", tried);
    Check(missed == 0, what);
    Check(tr::Hash(d.data(), size) == h0, "the same data hashes the same again");
    // Every bit of short inputs, every length up to 80 (the tail's words and bytes).
    missed = 0;
    for (std::size_t n = 1; n <= 80; ++n) {
        const std::uint64_t h = tr::Hash(d.data(), n);
        for (std::size_t i = 0; i < n; ++i) {
            for (int bit = 0; bit < 8; ++bit) {
                d[i] ^= static_cast<unsigned char>(1u << bit);
                missed += tr::Hash(d.data(), n) == h ? 1 : 0;
                d[i] ^= static_cast<unsigned char>(1u << bit);
            }
        }
    }
    Check(missed == 0, "lengths 1..80: every single-bit flip changes the hash");
    int same = 0;
    for (std::size_t n = 0; n < 2000; ++n) {
        same += tr::Hash(d.data(), n) == tr::Hash(d.data(), n + 1) ? 1 : 0;
    }
    Check(same == 0, "the same bytes, one byte longer: a different hash (lengths 0..2000)");
    std::vector<unsigned char> z(64, 0);
    same = 0;
    for (std::size_t n = 0; n < 64; ++n) {
        same += tr::Hash(z.data(), n) == tr::Hash(z.data(), n + 1) ? 1 : 0;
    }
    Check(same == 0, "zero bytes of different lengths: different hashes");
    // Fixed values: the comparison outside the DLL recomputes this hash over the pages kept and checks itself against
    // the same table (bytes (i * 7 + 3) & 0xff; lengths with and without a tail, the last page of Zeus's .data).
    static const struct {
        std::size_t n;
        std::uint64_t h;
    } kFixed[] = {{0, 0xc4779047a2849a50ull},    {1, 0x2223fc871ccf4de8ull},    {3, 0x2760f06ca2b39c58ull},
                  {4, 0xe5d109fa4844f7faull},    {5, 0xba191386a62e95e4ull},    {15, 0xdcf83305757da87full},
                  {16, 0x8845547d4ab08a4full},   {17, 0x450e5f84ea5bd344ull},   {31, 0x1f73d3c77b1bbeddull},
                  {33, 0x94f536d5b04437a2ull},   {1544, 0x9d2ccb9944f30817ull}, {4095, 0xe4d0e85980f607c6ull},
                  {4096, 0x4e81883cc725c1a3ull}};
    std::vector<unsigned char> f(4096);
    for (std::size_t i = 0; i < f.size(); ++i) {
        f[i] = static_cast<unsigned char>((i * 7 + 3) & 0xff);
    }
    int wrong = 0;
    for (const auto &k : kFixed) {
        wrong += tr::Hash(f.data(), k.n) == k.h ? 0 : 1;
    }
    Check(wrong == 0, "13 fixed values (the comparison's own copy of this hash checks itself against them)");
}

// --- a fake game: its .data is a buffer of ours with three blocks in it (the third the same as the first)

constexpr unsigned long kDataSize = 3 * 4096 + 100;
unsigned char *g_data = nullptr;
tr::Block g_table[3];
int g_tableCount = 3;
long g_gameTicks = 0;
unsigned g_frame = 0;
std::vector<tr::Mask> g_masks; // the fields not hashed (FakeGame)

int Blocks(tr::Block *out, int max)
{
    const int n = max < g_tableCount ? max : g_tableCount;
    for (int i = 0; i < n; ++i) {
        out[i] = g_table[i];
    }
    return n;
}
long GameTicks()
{
    return g_gameTicks;
}
int Screen()
{
    return 1;
}
unsigned Frame()
{
    return g_frame;
}
int Speed()
{
    return 90;
}

tr::Game FakeGame()
{
    return tr::Game{"test", "test options", &Blocks, reinterpret_cast<unsigned long>(g_data), kDataSize, &GameTicks,
                    &Screen, &Frame, &Speed, L"", g_masks};
}

void SetUpData()
{
    g_data = static_cast<unsigned char *>(VirtualAlloc(nullptr, 4 * 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    for (unsigned long i = 0; i < kDataSize; ++i) {
        g_data[i] = static_cast<unsigned char>(i * 7);
    }
    const unsigned long base = reinterpret_cast<unsigned long>(g_data);
    g_table[0] = tr::Block{base + 16, 4, 10};
    g_table[1] = tr::Block{base + 4096 + 8, 100, 2};
    g_table[2] = g_table[0];
}

// One tick as the game layer runs it: Entry, the simulation (changes block 1), Exit.
void Tick()
{
    tr::Entry(0x1000u + static_cast<std::uint32_t>(g_gameTicks), 0xdead);
    ++g_gameTicks;
    g_data[4096 + 8 + (g_gameTicks % 200)] ^= 0x5a; // block 1 changes every tick
    tr::Exit(0x2000u + static_cast<std::uint32_t>(g_gameTicks), 0xbeef);
    ++g_frame;
}

std::string ReadAll(const wchar_t *path)
{
    std::string s;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        return s;
    }
    char buf[65536];
    DWORD got = 0;
    while (ReadFile(f, buf, sizeof(buf), &got, nullptr) && got > 0) {
        s.append(buf, got);
    }
    CloseHandle(f);
    return s;
}

struct Rec {
    std::uint32_t tick, gameTicks, frame;
    unsigned char screen, kind, pages;
    std::uint32_t blocks;
    std::uint64_t random;
    std::vector<std::uint64_t> hashes, pageHashes;
    std::vector<std::pair<std::uint32_t, std::string>> kept; // the pages kept at this tick: number, bytes
};

struct Parsed {
    std::string header;
    std::vector<Rec> recs;
    bool end = false;
    std::uint32_t endTicks = 0;
    std::string endWhy;
    std::string tail; // the window's record before the end (core/diag/background.h), empty when none
    bool bad = false;
    std::vector<std::string> events; // "tick:kind"
};

template <typename T> bool Take(const std::string &s, std::size_t &at, T *v)
{
    if (at + sizeof(T) > s.size()) {
        return false;
    }
    std::memcpy(v, s.data() + at, sizeof(T));
    at += sizeof(T);
    return true;
}

Parsed Parse(const std::string &s, unsigned long pageCount)
{
    Parsed p;
    const std::size_t nl = s.find('\n');
    if (nl == std::string::npos) {
        p.bad = true;
        return p;
    }
    p.header = s.substr(0, nl);
    std::size_t at = nl + 1;
    while (at < s.size()) {
        std::uint32_t magic = 0;
        if (!Take(s, at, &magic)) {
            p.bad = true;
            break;
        }
        if (magic == 0x54564554) { // an event: tick, game ticks, frame, screen and kind
            std::uint32_t ev[3];
            unsigned char f[4];
            if (!Take(s, at, &ev) || !Take(s, at, &f)) {
                p.bad = true;
                break;
            }
            p.events.push_back(std::to_string(ev[0]) + ":" + std::to_string(f[1]));
            continue;
        }
        if (magic == 0x4c494154) { // the window's record: its length, then JSON
            std::uint32_t len = 0;
            if (!Take(s, at, &len) || at + len > s.size() || !p.tail.empty()) {
                p.bad = true;
                break;
            }
            p.tail = s.substr(at, len);
            at += len;
            continue;
        }
        if (magic == 0x444e4554) {
            std::uint32_t len = 0;
            p.end = Take(s, at, &p.endTicks) && Take(s, at, &len) && at + len <= s.size();
            if (p.end) {
                p.endWhy = s.substr(at, len);
                at += len;
            }
            p.bad = !p.end || at != s.size();
            break;
        }
        Rec r{};
        unsigned char flags[4];
        if (magic != 0x43455254 || !Take(s, at, &r.tick) || !Take(s, at, &r.gameTicks) || !Take(s, at, &r.frame) ||
            !Take(s, at, &flags) || !Take(s, at, &r.blocks) || !Take(s, at, &r.random)) {
            p.bad = true;
            break;
        }
        r.screen = flags[0], r.kind = flags[1], r.pages = flags[2];
        r.hashes.resize(r.blocks);
        for (auto &h : r.hashes) {
            Take(s, at, &h);
        }
        if (r.pages) {
            r.pageHashes.resize(pageCount);
            for (auto &h : r.pageHashes) {
                Take(s, at, &h);
            }
            std::uint32_t n = 0;
            if (!Take(s, at, &n) || n > pageCount) {
                p.bad = true;
                break;
            }
            for (std::uint32_t i = 0; i < n; ++i) {
                std::uint32_t page = 0;
                if (!Take(s, at, &page) || page >= pageCount) {
                    p.bad = true;
                    break;
                }
                const std::size_t len = kDataSize - page * 4096 < 4096 ? kDataSize - page * 4096 : 4096;
                if (at + len > s.size()) {
                    p.bad = true;
                    break;
                }
                r.kept.emplace_back(page, s.substr(at, len));
                at += len;
            }
            if (p.bad) {
                break;
            }
        }
        p.recs.push_back(r);
    }
    return p;
}

const unsigned long kPages = (kDataSize + 4095) / 4096;

void RunTests()
{
    const wchar_t *path = L"test_trace_run.trace";
    tr::Config c;
    c.on = true;
    c.ticks = 5;
    c.pagesEvery = 2;
    c.seed = 9;
    c.snapshots = {1};
    c.snapshotEnd = true;
    const unsigned long base = reinterpret_cast<unsigned long>(g_data);
    c.pokes = {tr::Poke{3, base + 16 + 5, 0x40}}; // block 0, record 1 +1
    Check(tr::AttachForTest(c, FakeGame(), path) && tr::Active() && tr::Recording() &&
              std::string(tr::State()) == "waiting",
          "attach: trace mode on, waiting for the first tick");
    Check(tr::PerFrame() == 1 && tr::Seed() == 9 && tr::DelayMs() == 0, "the settings as asked (k 1, seed 9, delay 0)");
    const unsigned char before = g_data[16 + 5];
    for (int i = 0; i < 5; ++i) {
        Tick();
    }
    Check(std::string(tr::State()) == "done" && !tr::Recording() && tr::Active(),
          "5 ticks: done, no longer recording, trace mode still on (until the game ends)");
    Check(g_data[16 + 5] == (before ^ 0x40), "the poke XORed its byte once");
    Tick(); // after the last tick: nothing more is written
    const Parsed p = Parse(ReadAll(path), kPages);
    Check(!p.bad && p.end && p.endWhy == "done" && p.endTicks == 5, "the file: a header, records and the end (done, 5)");
    Check(p.header.find("\"window\":\"foreground\"") != std::string::npos &&
              p.tail.find("\"window\":\"foreground\"") == 1 &&
              p.tail.find("\"background_problems\":0") != std::string::npos &&
              p.tail.find("\"foreground_verified\":false") != std::string::npos,
          "the header's window, and the window's record before the end (no game window here: not verified)");
    Check(p.header.find("\"ticks\":5") != std::string::npos && p.header.find("\"seed\":9") != std::string::npos &&
              p.header.find("\"game\":\"test\"") != std::string::npos &&
              p.header.find("\"pokes\":[[3,") != std::string::npos && p.header.find("\"blocks\":[[") != std::string::npos,
          "the header: ticks, seed, game, pokes, blocks");
    bool order = p.recs.size() == 10;
    for (std::size_t i = 0; order && i < p.recs.size(); ++i) {
        order = p.recs[i].tick == i / 2 && p.recs[i].kind == i % 2 && p.recs[i].blocks == 3 && p.recs[i].screen == 1;
    }
    Check(order, "10 records: each tick's start and end, in order, 3 blocks each");
    bool pages = order;
    for (std::size_t i = 0; pages && i < p.recs.size(); ++i) {
        const bool want = p.recs[i].kind == 0 && (p.recs[i].tick % 2 == 0 || p.recs[i].tick == 4);
        pages = (p.recs[i].pages != 0) == want && (!want || p.recs[i].pageHashes.size() == kPages);
    }
    Check(pages, "the pages at the start of ticks 0, 2, 4 (every 2 and the last), all 4 of them");
    if (order) {
        Check(p.recs[0].random == 0x1000 && p.recs[1].random == 0x2001, "the random state recorded at start and end");
        Check(p.recs[0].hashes[0] == p.recs[0].hashes[2] && p.recs[0].hashes[0] != p.recs[0].hashes[1],
              "a block listed twice has the same hash; another block another");
        Check(p.recs[0].hashes[1] != p.recs[1].hashes[1] && p.recs[0].hashes[0] == p.recs[1].hashes[0],
              "inside a tick: the changed block's hash changes, the other's does not");
        Check(p.recs[5].hashes[0] == p.recs[4].hashes[0] && p.recs[6].hashes[0] != p.recs[5].hashes[0],
              "the poke: block 0 differs from tick 3's start on, not before (it is in the start's record)");
        Check(p.recs[6].pageHashes.empty() && p.recs[4].pageHashes[0] != p.recs[8].pageHashes[0] &&
                  p.recs[4].pageHashes[2] == p.recs[8].pageHashes[2],
              "the page with block 0 differs after the poke; a page nothing touched does not");
    }
    const std::string snap1 = ReadAll(L"test_trace_run.1.snap"), snap4 = ReadAll(L"test_trace_run.4.snap");
    std::uint32_t head[4] = {};
    if (snap1.size() >= 16) {
        std::memcpy(head, snap1.data(), 16);
    }
    Check(snap1.size() == 16 + kDataSize && snap4.size() == 16 + kDataSize && head[0] == 0x504e5354 && head[1] == 1 &&
              head[2] == base && head[3] == kDataSize,
          "snapshots of ticks 1 and 4 (end): a 16-byte head (tick, .data range), then .data");
    Check(snap4.size() > 16 + 16 + 5 && static_cast<unsigned char>(snap4[16 + 16 + 5]) == g_data[16 + 5],
          "the end's snapshot has the poked byte");
    DeleteFileW(path);
    DeleteFileW(L"test_trace_run.1.snap");
    DeleteFileW(L"test_trace_run.4.snap");

    // A stop before the last tick: the end record says why, the trace is off.
    tr::ResetForTest();
    tr::Config c2;
    c2.on = true;
    c2.ticks = 10;
    Check(tr::AttachForTest(c2, FakeGame(), path), "a second run attached");
    Tick();
    Tick();
    tr::Stop("the game ended");
    const Parsed p2 = Parse(ReadAll(path), kPages);
    Check(!p2.bad && p2.end && p2.endWhy == "the game ended" && p2.endTicks == 2 && p2.recs.size() == 4 &&
              !p2.tail.empty(),
          "stopped after 2 of 10 ticks: the window's record, an end record with why and 2 ticks");
    Check(!tr::Active() && std::string(tr::State()) == "failed", "  trace mode off, the state failed");
    DeleteFileW(path);

    // A stop before the first tick (e.g. the replaced functions refused at start-up): no header is written then,
    // no end record; the replaced functions' fields are in the header of a run that records.
    tr::ResetForTest();
    Check(tr::AttachForTest(c2, FakeGame(), path), "a run stopped before its first tick attached");
    tr::Stop("refused");
    const Parsed p5 = Parse(ReadAll(path), kPages);
    Check(!p5.end && !tr::Active() && std::string(tr::State()) == "failed",
          "stopped before the first tick: no end record, trace mode off, failed");
    DeleteFileW(path);
    tr::ResetForTest();
    tr::SetReimplFields("general_direction=compare", std::string(64, 'f'), 1);
    tr::AttachForTest(c2, FakeGame(), path);
    Tick();
    tr::Stop("test");
    Check(Parse(ReadAll(path), kPages).header.find("\"reimpl\":\"general_direction=compare\",\"reimpl_count\":\"" +
                                                   std::string(64, 'f') + "\",\"reimpl_audit\":1") != std::string::npos,
          "the header has the replaced functions, the count-only list's SHA-256 and the audit");
    tr::ResetForTest();
    tr::AttachForTest(c2, FakeGame(), path);
    Tick();
    tr::Stop("test");
    Check(Parse(ReadAll(path), kPages).header.find("\"reimpl\":\"\",\"reimpl_count\":\"\",\"reimpl_audit\":0") !=
              std::string::npos,
          "  and has them empty when none is on");
    DeleteFileW(path);

    // A fault: a block on a page that cannot be read.
    tr::ResetForTest();
    Check(tr::AttachForTest(c2, FakeGame(), path), "a third run attached");
    Tick();
    DWORD old = 0;
    VirtualProtect(g_data + 4096, 4096, PAGE_NOACCESS, &old);
    tr::Entry(1, 2);
    VirtualProtect(g_data + 4096, 4096, PAGE_READWRITE, &old);
    const Parsed p3 = Parse(ReadAll(path), kPages);
    Check(!tr::Active() && std::string(tr::State()) == "failed", "a fault while hashing: trace mode off, failed");
    Check(!p3.end, "  the file has no end record (the comparison refuses it)");
    Tick();
    Check(!tr::Active(), "  and stays off");
    DeleteFileW(path);

    // A tick started inside a tick; a poke outside .data.
    tr::ResetForTest();
    tr::AttachForTest(c2, FakeGame(), path);
    tr::Entry(1, 2);
    tr::Entry(1, 2);
    Check(!tr::Active() && std::string(tr::State()) == "failed", "a tick started inside a tick: off");
    DeleteFileW(path);
    tr::ResetForTest();
    tr::Config c3 = c2;
    c3.pokes = {tr::Poke{1, base + kDataSize, 1}};
    Check(!tr::AttachForTest(c3, FakeGame(), path) && !tr::Active() && std::string(tr::State()) == "failed",
          "a poke just past .data: refused at attach");
    DeleteFileW(path);
    // Fields not hashed: block 1's +8 (4 bytes) of each record; events between ticks.
    tr::ResetForTest();
    g_masks = {tr::Mask{1, 8, 4, "pointer", 0, "test"}};
    Check(tr::AttachForTest(c2, FakeGame(), path), "a run with a field not hashed attached");
    unsigned char *b1 = reinterpret_cast<unsigned char *>(g_table[1].address);
    tr::Entry(1, 2);
    tr::Exit(1, 2);
    b1[100 + 9] ^= 0x10; // record 1 +9: in the field
    tr::Note(tr::Event::LeftCity);
    tr::Note(tr::Event::RightClick);
    tr::Entry(1, 2);
    tr::Exit(1, 2);
    b1[100 + 12] ^= 0x10; // record 1 +12: just after it
    tr::Entry(1, 2);
    tr::Exit(1, 2);
    tr::Stop("test");
    const Parsed p4 = Parse(ReadAll(path), kPages);
    Check(p4.recs.size() == 6 && p4.recs[1].hashes[1] == p4.recs[2].hashes[1] &&
              p4.recs[3].hashes[1] != p4.recs[4].hashes[1],
          "a byte in the field not hashed leaves the hash; the byte after the field changes it");
    Check(p4.header.find("\"masks\":[[1,8,4,\"pointer\",0,\"test\"]]") != std::string::npos,
          "the header lists the field not hashed");
    Check(p4.events.size() == 2 && p4.events[0] == "1:1" && p4.events[1] == "1:2",
          "two events between ticks 0 and 1, with the next tick's number and their kind");
    DeleteFileW(path);
    tr::ResetForTest();
    g_masks = {tr::Mask{1, 98, 4, "pointer", 0, "test"}}; // past the 100-byte record
    tr::AttachForTest(c2, FakeGame(), path);
    tr::Entry(1, 2);
    Check(!tr::Active() && std::string(tr::State()) == "failed", "a field not hashed past the record: off at the header");
    g_masks.clear();
    DeleteFileW(path);

    // A block too large to be one: not left out quietly, the trace stops at its first tick.
    tr::ResetForTest();
    const tr::Block keep = g_table[1];
    g_table[1] = tr::Block{keep.address, 0x1000, 0x10000};
    tr::AttachForTest(c2, FakeGame(), path);
    tr::Entry(1, 2);
    g_table[1] = keep;
    Check(!tr::Active() && std::string(tr::State()) == "failed", "a block larger than any can be: off at the header");
    DeleteFileW(path);
    tr::ResetForTest();
    Check(std::string(tr::State()) == "off" && !tr::Active() && !tr::Requested(), "reset: off, not asked for");
}

// --- the pages' contents (format 2)

unsigned long PageLen(unsigned long p)
{
    return kDataSize - p * 4096 < 4096 ? kDataSize - p * 4096 : 4096;
}

// The pages kept, rebuilt at each tick whose pages are recorded: {tick: {page: bytes}} (a page not kept at a tick
// keeps the bytes it was last kept with). bad: a page kept twice in one record or its bytes not its hash.
std::vector<std::pair<std::uint32_t, std::vector<std::string>>> Rebuild(const Parsed &p, bool *bad)
{
    std::vector<std::pair<std::uint32_t, std::vector<std::string>>> out;
    std::vector<std::string> now(kPages);
    for (const Rec &r : p.recs) {
        if (!r.pages) {
            continue;
        }
        std::vector<bool> seen(kPages, false);
        for (const auto &k : r.kept) {
            *bad = *bad || seen[k.first] || tr::Hash(k.second.data(), k.second.size()) != r.pageHashes[k.first];
            seen[k.first] = true;
            now[k.first] = k.second;
        }
        out.emplace_back(r.tick, now);
    }
    return out;
}

std::vector<std::uint32_t> KeptAt(const Parsed &p, std::uint32_t tick)
{
    std::vector<std::uint32_t> out;
    for (const Rec &r : p.recs) {
        if (r.pages && r.tick == tick) {
            for (const auto &k : r.kept) {
                out.push_back(k.first);
            }
        }
    }
    return out;
}

volatile LONG g_stirring = 0;
volatile LONG g_stirred[2] = {}; // the writes so far to page 3 and to page 0

// Another thread writing .data all the time (as the sound's does): bytes of pages 0 and 3 outside the blocks.
DWORD WINAPI Stir(void *)
{
    std::uint32_t x = 1;
    while (g_stirring) {
        x = x * 1103515245u + 12345u;
        const int first = (x >> 16) % 2;
        g_data[first ? 2000 + (x >> 8) % 1000 : 3 * 4096 + (x >> 8) % 100] ^= static_cast<unsigned char>(x);
        g_stirred[first] = g_stirred[first] + 1;
    }
    return 0;
}

// Between two ticks: until the other thread has written both pages again, many times, so that both differ from the last
// record. On a busy machine it may get no time at all between two ticks. It is not held during a tick, and it has just
// run when the next one starts. False: no such writes within half a minute.
bool StirredAgain()
{
    const LONG from[2] = {g_stirred[0], g_stirred[1]};
    const DWORD start = GetTickCount();
    while (g_stirred[0] - from[0] < 64 || g_stirred[1] - from[1] < 64) {
        if (GetTickCount() - start > 30000) {
            return false;
        }
        SwitchToThread();
    }
    return true;
}

void PageTests()
{
    const wchar_t *path = L"test_trace_pages.trace";
    const unsigned long base = reinterpret_cast<unsigned long>(g_data);
    const tr::Block keep[3] = {g_table[0], g_table[1], g_table[2]};
    // Block 2 now fills page 2: a page wholly in the save, whose contents are not kept (unless a field of it is not
    // hashed).
    g_table[2] = tr::Block{base + 2 * 4096, 4096, 1};
    for (int masked = 0; masked < 2; ++masked) {
        tr::ResetForTest();
        g_masks.clear();
        if (masked) {
            g_masks = {tr::Mask{2, 0, 4, "pointer", 0, "test"}};
        }
        tr::Config c;
        c.on = true;
        c.ticks = 7;
        c.pagesEvery = 2;
        c.snapshotEnd = true;
        tr::AttachForTest(c, FakeGame(), path);
        std::vector<std::pair<std::uint32_t, std::string>> mem; // .data at each tick whose pages are recorded
        for (int i = 0; i < 7; ++i) {
            tr::Entry(1, 2);
            if (i % 2 == 0 || i == 6) {
                mem.emplace_back(i, std::string(reinterpret_cast<const char *>(g_data), kDataSize));
            }
            g_data[4096 + 8 + i] ^= 0x5a; // block 1 (page 1) every tick
            if (i == 1) {
                g_data[2 * 4096 + 10] ^= 1; // page 2 (block 2) once
            }
            if (i == 3) {
                g_data[3 * 4096 + 50] ^= 1; // page 3 (no block) once
            }
            tr::Exit(1, 2);
        }
        const Parsed p = Parse(ReadAll(path), kPages);
        bool bad = false;
        const auto rebuilt = Rebuild(p, &bad);
        const char *what = masked ? "  with a field of block 2 not hashed" : "format 2, page 2 wholly in the save";
        std::string want = masked ? "\"page_data\":{\"pages\":[[0,3]],\"limit\":" : "\"page_data\":{\"pages\":[[0,1],[3,3]],"
                                                                                   "\"limit\":";
        Check(!p.bad && p.end && p.header.find("\"format\":2") != std::string::npos &&
                  p.header.find(want + std::to_string(tr::kPageDataLimit) + "}") != std::string::npos,
              (std::string(what) + ": the header (format 2, the pages kept, the limit)").c_str());
        const std::vector<std::uint32_t> first = KeptAt(p, 0), t2 = KeptAt(p, 2), t4 = KeptAt(p, 4), t6 = KeptAt(p, 6);
        const std::vector<std::uint32_t> wantFirst = masked ? std::vector<std::uint32_t>{0, 1, 2, 3}
                                                            : std::vector<std::uint32_t>{0, 1, 3};
        const std::vector<std::uint32_t> want2 = masked ? std::vector<std::uint32_t>{1, 2} : std::vector<std::uint32_t>{1};
        Check(first == wantFirst && t2 == want2 && t4 == std::vector<std::uint32_t>{1, 3} &&
                  t6 == std::vector<std::uint32_t>{1},
              "  kept: every page at the first tick, then only those whose hash changed");
        bool same = !bad && rebuilt.size() == mem.size();
        for (std::size_t i = 0; same && i < rebuilt.size(); ++i) {
            same = rebuilt[i].first == mem[i].first;
            for (unsigned long q = 0; same && q < kPages; ++q) {
                const bool kept = q != 2 || masked;
                same = kept ? rebuilt[i].second[q] == mem[i].second.substr(q * 4096, PageLen(q))
                            : rebuilt[i].second[q].empty();
            }
        }
        Check(same, "  rebuilt at ticks 0, 2, 4, 6: each page kept as .data was then; each kept page's bytes its hash");
        const std::string snap = ReadAll(L"test_trace_pages.6.snap");
        Check(snap.size() == 16 + kDataSize && snap.substr(16) == mem.back().second,
              "  the end's snapshot is .data of that tick");
        DeleteFileW(path);
        DeleteFileW(L"test_trace_pages.6.snap");
    }
    g_masks.clear();

    // Another thread writes .data while the pages are recorded at every tick: each page kept agrees with its hash, and
    // the end's snapshot with the hashes and the pages of its tick (one copy for all three).
    tr::ResetForTest();
    tr::Config c;
    c.on = true;
    c.ticks = 40;
    c.pagesEvery = 1;
    c.snapshotEnd = true;
    tr::AttachForTest(c, FakeGame(), path);
    g_stirring = 1;
    HANDLE th = CreateThread(nullptr, 0, &Stir, nullptr, 0, nullptr);
    bool stirred = true;
    for (int i = 0; i < 40 && stirred; ++i) {
        stirred = StirredAgain();
        Tick();
    }
    g_stirring = 0;
    WaitForSingleObject(th, INFINITE);
    CloseHandle(th);
    const Parsed ps = Parse(ReadAll(path), kPages);
    bool bad = false;
    const auto rebuilt = Rebuild(ps, &bad);
    std::size_t ticksWithAll = 0;
    for (const Rec &r : ps.recs) {
        ticksWithAll += r.pages && r.tick > 0 && KeptAt(ps, r.tick) == std::vector<std::uint32_t>{0, 1, 3} ? 1 : 0;
    }
    const std::string snap = ReadAll(L"test_trace_pages.39.snap");
    bool snapOk = !rebuilt.empty() && snap.size() == 16 + kDataSize && !ps.recs.empty();
    const Rec *last = nullptr;
    for (const Rec &r : ps.recs) {
        last = r.pages ? &r : last;
    }
    for (unsigned long q = 0; snapOk && last && q < kPages; ++q) {
        const std::string page = snap.substr(16 + q * 4096, PageLen(q));
        snapOk = tr::Hash(page.data(), page.size()) == last->pageHashes[q] &&
                 (q == 2 || rebuilt.back().second[q] == page);
    }
    if (!stirred || ticksWithAll != 39) {
        std::printf("  the other thread %s; %u of 39 ticks with its two pages kept\n",
                    stirred ? "wrote before every tick" : "got no time for half a minute",
                    static_cast<unsigned>(ticksWithAll));
    }
    Check(stirred && ticksWithAll == 39, "another thread writing .data: the pages it wrote are kept at every tick");
    Check(!ps.bad && ps.end && !bad, "  each page kept agrees with its hash");
    Check(snapOk, "  the end's snapshot: each page's hash that of the record, each kept page the same bytes");
    DeleteFileW(path);
    DeleteFileW(L"test_trace_pages.39.snap");

    // The limit: the first tick's pages fit (8,292 bytes), the second tick's would pass it.
    tr::ResetForTest();
    tr::SetPageDataLimitForTest(10000);
    tr::Config c2;
    c2.on = true;
    c2.ticks = 6;
    c2.pagesEvery = 2;
    Check(tr::AttachForTest(c2, FakeGame(), path), "a run with a limit of 10,000 bytes of page contents attached");
    for (int i = 0; i < 4; ++i) {
        Tick();
    }
    const Parsed pl = Parse(ReadAll(path), kPages);
    Check(!tr::Active() && std::string(tr::State()) == "failed" && !pl.end,
          "  the second tick with pages would pass it: the trace off, failed, no end record");
    DeleteFileW(path);
    tr::ResetForTest();

    // No trace: nothing is done, no file.
    DeleteFileW(path);
    for (int i = 0; i < 3; ++i) {
        Tick();
    }
    Check(std::string(tr::State()) == "off" && !tr::Active() &&
              GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES,
          "without a trace asked for: ticks do nothing, no file");
    g_table[0] = keep[0];
    g_table[1] = keep[1];
    g_table[2] = keep[2];
}

// The paths a trace run's runner pads: "NAME=value" made 400 characters with trailing spaces, so that two runs whose
// paths differ in length have the same environment layout. Read back without the spaces; what is not a path is
// refused.
void PaddedEnvTests()
{
    const wchar_t *names[] = {L"IMPRESSIONS_TRACE", L"IMPRESSIONS_AUTORUN"};
    const std::wstring file = L"C:\\some folder\\zeus_trace.txt";
    for (const wchar_t *name : names) {
        std::wstring padded = file;
        padded.append(400 - std::wcslen(name) - 1 - file.size(), L' ');
        SetEnvironmentVariableW(name, padded.c_str());
        std::wstring got;
        Check(tr::PaddedEnvPath(name, &got) && got == file, "a path padded to 400 characters: read, the spaces dropped");
        SetEnvironmentVariableW(name, file.c_str());
        got.clear();
        Check(tr::PaddedEnvPath(name, &got) && got == file, "  and the same path not padded: read as it is");
        SetEnvironmentVariableW(name, std::wstring(380, L' ').c_str());
        Check(!tr::PaddedEnvPath(name, &got), "  only spaces: no path");
        SetEnvironmentVariableW(name, (std::wstring(MAX_PATH, L'a') + L"  ").c_str());
        Check(!tr::PaddedEnvPath(name, &got), "  a path of MAX_PATH characters: refused");
        SetEnvironmentVariableW(name, (file + std::wstring(tr::kPaddedEnvChars, L' ')).c_str());
        Check(!tr::PaddedEnvPath(name, &got), "  longer than the buffer: refused");
        SetEnvironmentVariableW(name, nullptr);
        Check(!tr::PaddedEnvPath(name, &got), "  not set: no path");
    }
}

// --- a copy hashed in place of the memory (View): a game that runs on changed memory and gives the trace the change
// undone writes the same block and page hashes and pages as the game on the memory unchanged.

std::vector<unsigned char> g_viewCopy;
int g_viewPrepared = 0;
bool g_viewFails = false;

// The change: records 1 and 2 of block 0 swapped, and two bytes of page 3 (in no block) swapped. Doing it twice undoes
// it.
void Swap(unsigned char *d)
{
    for (int i = 0; i < 4; ++i) {
        std::swap(d[16 + 4 + i], d[16 + 8 + i]);
    }
    std::swap(d[3 * 4096 + 50], d[3 * 4096 + 60]);
}

bool ViewPrepare()
{
    ++g_viewPrepared;
    if (g_viewFails) {
        return false;
    }
    g_viewCopy.assign(g_data, g_data + kDataSize);
    Swap(g_viewCopy.data());
    return true;
}

const void *ViewLocate(unsigned long address, unsigned long size)
{
    const unsigned long base = reinterpret_cast<unsigned long>(g_data);
    if (address >= base && address + size <= base + kDataSize) {
        return g_viewCopy.data() + (address - base);
    }
    return nullptr;
}

void ViewCopyData(unsigned char *out)
{
    std::memcpy(out, g_viewCopy.data(), kDataSize);
}

const tr::View kView{"test: two records swapped", &ViewPrepare, &ViewLocate, &ViewCopyData};

// One run of 6 ticks, pages every 2, on the memory as it is now (with the view or without); the file parsed.
Parsed ViewRun(const wchar_t *path, bool view)
{
    tr::ResetForTest();
    g_masks.clear();
    tr::Config c;
    c.on = true;
    c.ticks = 6;
    c.pagesEvery = 2;
    tr::Game g = FakeGame();
    if (view) {
        g.view = &kView;
    }
    tr::AttachForTest(c, g, path);
    g_gameTicks = 0;
    g_frame = 0;
    for (int i = 0; i < 6; ++i) {
        Tick();
    }
    return Parse(ReadAll(path), kPages);
}

void ViewTests()
{
    const wchar_t *path = L"test_trace_view.trace";
    const std::vector<unsigned char> start(g_data, g_data + kDataSize);
    // The two records differ, so a swap that is not undone shows.
    for (int i = 0; i < 4; ++i) {
        g_data[16 + 4 + i] = static_cast<unsigned char>(0x10 + i);
        g_data[16 + 8 + i] = static_cast<unsigned char>(0x80 + i);
    }
    g_data[3 * 4096 + 50] = 1;
    g_data[3 * 4096 + 60] = 2;
    const std::vector<unsigned char> plain(g_data, g_data + kDataSize);

    const Parsed a = ViewRun(path, false);
    std::memcpy(g_data, plain.data(), kDataSize);
    Swap(g_data); // the game runs on the changed memory
    g_viewPrepared = 0;
    const Parsed b = ViewRun(path, true);
    Check(g_viewPrepared == 12, "the copy is made at every tick's start and end (12 for 6 ticks)");
    bool same = a.end && b.end && a.recs.size() == b.recs.size() && !a.recs.empty();
    for (std::size_t i = 0; same && i < a.recs.size(); ++i) {
        same = a.recs[i].hashes == b.recs[i].hashes && a.recs[i].pageHashes == b.recs[i].pageHashes &&
               a.recs[i].kept == b.recs[i].kept;
    }
    Check(same, "changed memory, the change undone in the copy: the same block and page hashes and pages kept");
    Check(b.header.find("\"view\":\"test: two records swapped\"") != std::string::npos &&
              a.header.find("\"view\"") == std::string::npos,
          "  the header names the copy, and a run without one has no such field");

    std::memcpy(g_data, plain.data(), kDataSize);
    Swap(g_data);
    const Parsed c = ViewRun(path, false);
    bool differs = c.end && c.recs.size() == a.recs.size() && c.recs[0].hashes[0] != a.recs[0].hashes[0] &&
                   c.recs[0].pageHashes != a.recs[0].pageHashes;
    Check(differs, "the changed memory hashed itself (no copy): another block hash and other page hashes");

    std::memcpy(g_data, plain.data(), kDataSize);
    g_viewFails = true;
    const Parsed d = ViewRun(path, true);
    g_viewFails = false;
    Check(!d.end && !tr::Active() && std::string(tr::State()) == "failed",
          "a copy that cannot be made: trace mode off, the file without an end record");

    DeleteFileW(path);
    tr::ResetForTest();
    std::memcpy(g_data, start.data(), kDataSize);
}

} // namespace

// The memory outside .data a snapshot also keeps (trace.h HeapRow): pointers and counts in .data, the objects
// elsewhere; the .heap file next to the snapshot.
void HeapTests()
{
    tr::ResetForTest();
    const unsigned long base = reinterpret_cast<unsigned long>(g_data);
    unsigned char *obj = static_cast<unsigned char *>(VirtualAlloc(nullptr, 3 * 4096, MEM_COMMIT | MEM_RESERVE,
                                                                   PAGE_READWRITE));
    for (int i = 0; i < 3 * 4096; ++i) {
        obj[i] = static_cast<unsigned char>(i * 13 + 1);
    }
    VirtualFree(obj + 2 * 4096, 4096, MEM_DECOMMIT); // a stale pointer leads there
    const unsigned long o = reinterpret_cast<unsigned long>(obj);
    // Row 0: 4 cells at .data + 0x2000 (stride 8), counts at .data + 0x2004 (stride 8), 12-byte elements, at most 5.
    // Row 1: one cell at .data + 0x2100, every object one element of 16 bytes.
    const auto put = [&](unsigned long off, std::uint32_t v) { std::memcpy(g_data + off, &v, 4); };
    put(0x2000, o + 0x10), put(0x2004, 3);        // 36 bytes kept
    put(0x2008, 0), put(0x200c, 2);               // no pointer: no block
    put(0x2010, o + 2 * 4096), put(0x2014, 1);    // not readable: a block flagged, nothing kept
    put(0x2018, o + 0x100), put(0x201c, 6);       // more than 5 elements: flagged
    put(0x2100, o + 4096 + 0x20);                 // 16 bytes kept
    tr::Game g = FakeGame();
    g.heap = {{"rows_a", base + 0x2000, 8, 4, base + 0x2004, 8, 12, 5}, {"row_b", base + 0x2100, 0, 1, 0, 0, 16, 1}};
    tr::Config c;
    c.on = true;
    c.ticks = 3;
    c.snapshots = {1};
    const wchar_t *path = L"test_trace_heap.trace";
    Check(tr::AttachForTest(c, g, path), "heap rows: attached");
    for (int i = 0; i < 3; ++i) {
        Tick();
    }
    const std::string h = ReadAll(L"test_trace_heap.1.heap");
    const std::string snapSha = tr::FileSha256(L"test_trace_heap.1.snap");
    const auto u32 = [&](std::size_t at) {
        std::uint32_t v = 0;
        if (at + 4 <= h.size()) {
            std::memcpy(&v, h.data() + at, 4);
        }
        return v;
    };
    const auto hex = [](const std::string &bytes) {
        std::string s;
        char b[3];
        for (unsigned char ch : bytes) {
            std::snprintf(b, sizeof(b), "%02x", ch);
            s += b;
        }
        return s;
    };
    Check(h.size() > 52 && u32(0) == tr::kHeapMagic && u32(4) == 1 && u32(8) == 1 && u32(12) == 2 && u32(16) == 4 &&
              hex(h.substr(20, 32)) == snapSha,
          "heap: magic, version 1, tick 1, 2 rows, 4 blocks, the snapshot's SHA-256");
    std::size_t at = 52;
    const bool rowsOk = h.compare(at, 7, std::string("rows_a\0", 7)) == 0 && u32(at + 24) == base + 0x2000 &&
                        u32(at + 28) == 8 && u32(at + 32) == 4 && u32(at + 36) == base + 0x2004 && u32(at + 40) == 8 &&
                        u32(at + 44) == 12 && u32(at + 48) == 5 && h.compare(at + 52, 6, std::string("row_b\0", 6)) == 0 &&
                        u32(at + 52 + 44) == 16 && u32(at + 52 + 48) == 1;
    Check(rowsOk, "heap: each row's kind and shape as declared");
    at += 2 * 52;
    // Blocks: row 0 cell 0 (36 bytes), row 0 cell 2 (flagged), row 0 cell 3 (flagged), row 1 cell 0 (16 bytes).
    bool blocks = true;
    const std::uint32_t want[4][5] = {{0, 0, o + 0x10, 36, 0}, {0, 2, o + 2 * 4096, 0, tr::kHeapUnreadable},
                                      {0, 3, o + 0x100, 0, tr::kHeapUnreadable}, {1, 0, o + 4096 + 0x20, 16, 0}};
    for (const auto &w : want) {
        for (int k = 0; k < 5; ++k) {
            blocks = blocks && u32(at + 4 * k) == w[k];
        }
        blocks = blocks && h.compare(at + 20, w[3], reinterpret_cast<const char *>(w[2]), w[3]) == 0;
        at += 20 + w[3];
    }
    Check(blocks, "heap: a block per non-zero pointer, the bytes of the readable ones, the rest flagged");
    char own[65] = {};
    if (h.size() == at + 32) {
        core::exe::Sha256(h.data(), at, own);
    }
    Check(h.size() == at + 32 && hex(h.substr(at, 32)) == own, "heap: the file's own SHA-256 at the end");
    DeleteFileW(path);
    DeleteFileW(L"test_trace_heap.1.snap");
    DeleteFileW(L"test_trace_heap.1.heap");

    // A row outside .data: the trace does not start.
    tr::ResetForTest();
    tr::Game bad = FakeGame();
    bad.heap = {{"outside", base + kDataSize, 4, 1, 0, 0, 4, 1}};
    Check(!tr::AttachForTest(c, bad, path) && std::string(tr::State()) == "failed",
          "heap: a row whose pointer is not in .data: refused");
    DeleteFileW(path);
    // Without heap rows no .heap is written (as before).
    tr::ResetForTest();
    Check(tr::AttachForTest(c, FakeGame(), path), "no heap rows: attached");
    for (int i = 0; i < 3; ++i) {
        Tick();
    }
    Check(GetFileAttributesW(L"test_trace_heap.1.snap") != INVALID_FILE_ATTRIBUTES &&
              GetFileAttributesW(L"test_trace_heap.1.heap") == INVALID_FILE_ATTRIBUTES,
          "no heap rows: the snapshot alone");
    DeleteFileW(path);
    DeleteFileW(L"test_trace_heap.1.snap");
    VirtualFree(obj, 0, MEM_RELEASE);
}

int main()
{
    core_log_open(nullptr, "test_trace.log");
    core::diag::InstallExceptionLog(); // the guard's handler (a fault inside the trace switches it off)
    std::printf("test_trace: core/diag/trace\n");
    HashTests();
    PaddedEnvTests();
    SetUpData();
    RunTests();
    PageTests();
    ViewTests();
    HeapTests();
    std::printf("  RESULT: %s (%d failure(s))\n", g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
