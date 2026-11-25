// Offline test of core/diag/trace (not the game): the hash changes for any single-bit flip and for a different
// length; a run on a fake game writes the header, one record at each tick's start and end (the pages where asked),
// the planted byte (poke) before the tick's record, the snapshots, and the end record; a stop before the last tick and
// a fault leave a file the comparison refuses (an early end, no end at all); trace mode is off afterwards.
#include "core/diag/guard.h"
#include "core/diag/trace.h"
#include "core/log.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cstring>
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
}

// --- a fake game: its .data is a buffer of ours with three blocks in it (the third the same as the first)

constexpr unsigned long kDataSize = 3 * 4096 + 100;
unsigned char *g_data = nullptr;
tr::Block g_table[3];
long g_gameTicks = 0;
unsigned g_frame = 0;
std::vector<tr::Mask> g_masks; // the fields not hashed (FakeGame)

int Blocks(tr::Block *out, int max)
{
    const int n = max < 3 ? max : 3;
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

} // namespace

int main()
{
    core_log_open(nullptr, "test_trace.log");
    core::diag::InstallExceptionLog(); // the guard's handler (a fault inside the trace switches it off)
    std::printf("test_trace: core/diag/trace\n");
    HashTests();
    SetUpData();
    RunTests();
    std::printf("  RESULT: %s (%d failure(s))\n", g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
