// Offline checks of where core/hook/relocate.h puts the moved tables when the first places may not be used: with the
// system's own reservations, on a game layer's plan and an image that the test made. Included by the games' tests.
//
// The first places are refused on purpose (IMPRESSIONS_LIMIT_TABLES_NEAR) or because they really are too near: behind a
// copy of an exe's image the first free memory is in reach of the longest records. Which places were refused is read
// from the log, as a bug report would show it.
#pragma once

#include "core/hook/relocate.h"
#include "core/hook/site.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace test_places {

namespace rl = core::relocate;
namespace cs = core::site;

// This program's log from byte `from` on, and how long it is now.
inline std::string Log(DWORD from, DWORD *size)
{
    char path[MAX_PATH];
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    std::string name = path;
    name = name.substr(0, name.find_last_of("\\/") + 1) + "test_relocation.log";
    HANDLE f = CreateFileA(name.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    std::string text;
    if (f != INVALID_HANDLE_VALUE) {
        text.resize(GetFileSize(f, nullptr));
        DWORD got = 0;
        ReadFile(f, text.data(), static_cast<DWORD>(text.size()), &got, nullptr);
        text.resize(got);
        CloseHandle(f);
    }
    *size = static_cast<DWORD>(text.size());
    return from < text.size() ? text.substr(from) : "";
}

// Every "limit tables: place N of 8: the new place 0x..." of a piece of the log, as addresses of this program: where
// the first table would start (offset: in the page the log names).
inline std::vector<DWORD> Refused(const std::string &log, DWORD offset)
{
    std::vector<DWORD> out;
    const std::string mark = " of 8: the new place 0x";
    for (std::size_t at = log.find(mark); at != std::string::npos; at = log.find(mark, at + 1)) {
        out.push_back(std::strtoul(log.c_str() + at + mark.size() - 2, nullptr, 16) + offset + cs::g_imageShift);
    }
    return out;
}

// Whether a span whose first table starts at `first` (an address of this program) is too near the old tables, or not
// below 2 GB: worked out here once more, for tables without rows of their own (a grown matrix's entries are short).
inline bool Bad(const rl::Plan &p, DWORD first)
{
    using Wide = long long;
    const auto here = [](DWORD game) { return static_cast<Wide>(static_cast<DWORD>(game + cs::g_imageShift)); };
    const Wide oldLow = here(p.tables[0].from);
    const Wide oldHigh = oldLow + (p.tables[p.tableCount - 1].to - p.tables[0].from);
    Wide at = first;
    for (int i = 0; i < p.tableCount; ++i) {
        at += i ? p.tables[i].from - p.tables[i - 1].to : 0;
        const Wide reach = 32768ll * p.tables[i].entry + 0x10000;
        if (at + reach > oldLow && at - reach < oldHigh) {
            return true;
        }
        at += p.enlarge->newSizes[i];
    }
    return at > 0x80000000ll;
}

inline bool IsFree(DWORD address)
{
    MEMORY_BASIC_INFORMATION mbi{};
    return VirtualQuery(reinterpret_cast<void *>(address), &mbi, sizeof(mbi)) && mbi.State == MEM_FREE;
}

// All free memory of this program below 2 GB, as one number: from the same free memory every search ends the same.
inline unsigned long long FreeMemory()
{
    unsigned long long h = 14695981039346656037ull;
    MEMORY_BASIC_INFORMATION mbi{};
    for (DWORD at = 0x10000; at < 0x7fff0000 && VirtualQuery(reinterpret_cast<void *>(at), &mbi, sizeof(mbi));
         at = reinterpret_cast<DWORD>(mbi.BaseAddress) + mbi.RegionSize) {
        if (mbi.State == MEM_FREE) {
            h = (h ^ at) * 1099511628211ull;
            h = (h ^ mbi.RegionSize) * 1099511628211ull;
        }
    }
    return h;
}

// Where the system would put a reservation of that many bytes now (nothing may be allocated before it is asked again).
inline DWORD FirstChoice(DWORD bytes)
{
    void *probe = VirtualAlloc(nullptr, bytes, MEM_RESERVE, PAGE_NOACCESS);
    VirtualFree(probe, 0, MEM_RELEASE);
    return reinterpret_cast<DWORD>(probe);
}

inline void Near(int places)
{
    const wchar_t v[2] = {static_cast<wchar_t>(L'0' + places), 0};
    SetEnvironmentVariableW(L"IMPRESSIONS_LIMIT_TABLES_NEAR", places ? v : nullptr);
}

// fresh: a new image to move the plan's tables of (false: it could not be made), with nothing moved; always: at the
// same place every time, so that baselines can be compared.
inline void Check(const char *label, const rl::Plan &p, bool always, bool (*fresh)(), void (*check)(bool, const char *))
{
    char what[160];
    const DWORD bytes = rl::SpanBytes(p, true), page = p.tables[0].from & 0xfff;
    int same = 0;
    for (const int refuse : {0, 1, 5, 6, 7, 8, 9}) {
        const auto say = [&](bool ok, const char *text) {
            std::snprintf(what, sizeof(what), "%s, the first %d places refused: %s", label, refuse, text);
            check(ok, what);
        };
        if (!fresh()) {
            say(false, "the image");
            return;
        }
        Near(refuse);
        DWORD before = 0, after = 0;
        Log(0, &before);
        const unsigned long long memory = FreeMemory();
        const DWORD first = FirstChoice(bytes) + 0x1000 + page;
        const bool moved = rl::Run(p, rl::Mode::kEnlarged, true, true);
        const std::string log = Log(before, &after);
        const std::vector<DWORD> refused = Refused(log, page);
        const DWORD taken = cs::g_movedNewLow + cs::g_imageShift, shift = cs::g_imageShift;
        int real = 0;
        bool freed = true;
        for (std::size_t i = 0; i < refused.size(); ++i) {
            real += static_cast<int>(i) >= refuse && Bad(p, refused[i]);
            freed = freed && IsFree(refused[i] & ~0xfffu);
        }
        const int asked = refuse < 8 ? refuse : 8;
        std::printf("  %s, %d asked: %d refused (%d really too near), the first at 0x%lx, taken 0x%lx\n", label, refuse,
                    static_cast<int>(refused.size()), real, first, moved ? taken : 0);
        say(static_cast<int>(refused.size()) == asked + real, "the log names each refused place, and no other");
        say(std::set<DWORD>(refused.begin(), refused.end()).size() == refused.size(),
            "each is another one (the refused are kept until the end)");
        say(freed, "the refused places are free again");
        if (refuse < 8) {
            say(moved && !Bad(p, taken), "moved, to a place that may be used");
            say((refused.empty() ? taken : refused[0]) == first, "the system's first choice came first");
        }
        else {
            say(!moved && cs::g_movedCount == 0 && !cs::g_largerLayout && !cs::g_largerMemory && refused.size() == 8 &&
                    log.find("limit tables: nothing moved: the new place 0x") != std::string::npos,
                "nothing moved");
        }
        void *const mine = moved || refused.empty() ? nullptr
                                                    : VirtualAlloc(reinterpret_cast<void *>(refused.back() & ~0xffffu),
                                                                   0x10000, MEM_RESERVE, PAGE_NOACCESS);
        rl::ResetForTest();
        say(!moved || IsFree(taken & ~0xfffu), "forgotten: the taken place is free too");
        if (!moved) {
            say(mine && !IsFree(reinterpret_cast<DWORD>(mine)), "nothing of a refused place is released again later");
            VirtualFree(mine, 0, MEM_RELEASE);
        }

        // The baseline that only reserves: the same places, the same answer (where it starts from the same free
        // memory: the copy of a whole exe does not always come back to where it was).
        if (!fresh()) {
            say(false, "the image again");
            Near(0);
            return;
        }
        Log(0, &before);
        const bool alike = FreeMemory() == memory && cs::g_imageShift == shift;
        const bool reserved = rl::Run(p, rl::Mode::kEnlargedReserved, true, true);
        const std::string base = Log(before, &after);
        const std::size_t at = base.find(" bytes at 0x");
        const DWORD there =
            at == std::string::npos ? 0 : std::strtoul(base.c_str() + at + 10, nullptr, 16) + cs::g_imageShift;
        say(!reserved && cs::g_movedCount == 0 && cs::g_largerMemory == moved && (there != 0) == moved &&
                (!alike || (Refused(base, page) == refused && there == (moved ? taken : 0))),
            alike ? "the baseline that only reserves takes the same place"
                  : "the baseline that only reserves finds a place as well (from other free memory)");
        same += alike;
        rl::ResetForTest();
    }
    Near(0);
    std::printf("  %s: %d of 7 baselines started from the same free memory\n", label, same);
    if (always) {
        std::snprintf(what, sizeof(what), "%s: baselines compared place by place", label);
        check(same >= 3, what);
    }
}

// Records so long that whatever the system gives is really too near (small spans, side by side): the place is found
// further up, the nearest one that may be used.
inline void AllTooNear(const rl::Plan &plan, bool (*fresh)(), void (*check)(bool, const char *))
{
    std::vector<rl::Table> tables(plan.tables, plan.tables + plan.tableCount);
    for (rl::Table &t : tables) {
        t.entry = 2000; // about 62 MB, with free memory for many such spans
    }
    rl::Plan p = plan;
    p.tables = tables.data();
    if (!fresh()) {
        check(false, "all too near: the image");
        return;
    }
    DWORD before = 0, after = 0;
    Log(0, &before);
    const DWORD bytes = rl::SpanBytes(p, true), page = p.tables[0].from & 0xfff;
    const bool moved = rl::Run(p, rl::Mode::kEnlarged, true, true);
    const std::vector<DWORD> refused = Refused(Log(before, &after), page);
    const DWORD taken = cs::g_movedNewLow + cs::g_imageShift;
    int real = 0;
    for (const DWORD at : refused) {
        real += Bad(p, at);
    }
    std::printf("  all too near: %d refused (%d really), taken 0x%lx\n", static_cast<int>(refused.size()), real,
                moved ? taken : 0);
    check(refused.size() == 6 && real == 6, "all too near: the system's six places are refused");
    check(moved && !Bad(p, taken), "all too near: moved to a place further up that may be used");
    bool nearer = false; // a place below the taken one that would have done
    const DWORD high = p.tables[p.tableCount - 1].to + cs::g_imageShift;
    MEMORY_BASIC_INFORMATION mbi{};
    for (DWORD at = (high + 0xffff) & ~0xffffu; moved && at + 0x1000 + page < taken; at += 0x10000) {
        nearer = nearer || (!Bad(p, at + 0x1000 + page) &&
                            VirtualQuery(reinterpret_cast<void *>(at), &mbi, sizeof(mbi)) && mbi.State == MEM_FREE &&
                            reinterpret_cast<DWORD>(mbi.BaseAddress) + mbi.RegionSize - at >= bytes);
    }
    check(!nearer, "all too near: the nearest of them");
    rl::ResetForTest();
}

// Memory that a test gave stays the test's, refused or taken.
inline std::vector<void *> g_given;

inline void *Give(DWORD bytes)
{
    g_given.push_back(VirtualAlloc(nullptr, bytes, MEM_RESERVE, PAGE_NOACCESS));
    return g_given.back();
}

inline void Given(const rl::Plan &p, bool (*fresh)(), void (*check)(bool, const char *))
{
    for (const int refuse : {3, 8}) {
        g_given.clear();
        if (!fresh()) {
            check(false, "given by a test: the image");
            return;
        }
        rl::SetReserveForTest(&Give);
        Near(refuse);
        DWORD before = 0, after = 0;
        Log(0, &before);
        const bool moved = rl::Run(p, rl::Mode::kEnlarged, true, true);
        const std::vector<DWORD> refused = Refused(Log(before, &after), p.tables[0].from & 0xfff);
        Near(0);
        // The next place that the system gives may really be too near: refused as well, and only then.
        bool real = static_cast<int>(refused.size()) >= refuse;
        for (std::size_t i = refuse; i < refused.size(); ++i) {
            real = real && Bad(p, refused[i]);
        }
        check(moved == (refuse < 8) && real && g_given.size() == refused.size() + (moved ? 1 : 0),
              "given by a test: as many places asked for as were refused, and one");
        rl::ResetForTest();
        rl::SetReserveForTest(nullptr);
        bool kept = true;
        for (void *g : g_given) {
            kept = kept && !IsFree(reinterpret_cast<DWORD>(g));
            VirtualFree(g, 0, MEM_RELEASE);
        }
        check(kept, "given by a test: none of them released");
    }
}

// The log's line that says which limits a run has.
inline void Limits(void (*check)(bool, const char *))
{
    DWORD before = 0, after = 0;
    Log(0, &before);
    rl::LogLimits({16000, 8000, 4000}, {4000, 2000, 1000}, true, "; a note");
    check(Log(before, &after).find("limits: LARGER: 16000 buildings, 8000 figures, 4000 routes (the game's own: 4000, 2000, "
                                    "1000); a note") != std::string::npos,
          "the log's line about the limits: larger");
    rl::LogLimits({4000, 2000, 1000}, {4000, 2000, 1000}, true);
    check(Log(after, &before).find("limits: THE GAME'S OWN: 4000 buildings, 2000 figures, 1000 routes") != std::string::npos,
          "the log's line about the limits: the game's own");
    rl::LogLimits({4000, 2000, 1000}, {4000, 2000, 1000}, false);
    const std::string other = Log(before, &after);
    check(other.find("limits: THE EXE'S OWN") != std::string::npos && other.find("4000") == std::string::npos,
          "the log's line about the limits: of an exe that is not the tested one, no numbers");
}

} // namespace test_places
