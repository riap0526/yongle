// Offline test of core/ddraw/ddraw_log's counters (not the game, no DLL): which calls of a method are logged one by one.
//   first      the first kDetailCalls calls, and no other
//   limit      a counter near its largest value stays there: no call is logged again, and the summary says the largest
//              value. (Counted past it, it would be below 0 and so below kDetailCalls: every call logged, gigabytes.)
//   failures   counted the same way, the last failure kept
// Writes test_ddraw_log.log.
#include "core/ddraw/ddraw_log.h"
#include "core/ddraw/ddraw_wrap.h"
#include "core/log.h"

#include <climits>
#include <cstdio>
#include <string>

extern "C" unsigned core_timer_resolution_us(void) // core/platform/timing; only for NotePresent's line
{
    return 0;
}

namespace {

namespace dl = core::ddlog;

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("  %-90s %s\n", what, ok ? "ok" : "FAILED");
    g_failures += !ok;
}

bool LogHas(const char *text)
{
    FILE *f = std::fopen("test_ddraw_log.log", "rb");
    if (!f) {
        return false;
    }
    std::string all;
    char buf[4096];
    for (size_t n; (n = std::fread(buf, 1, sizeof(buf), f)) > 0;) {
        all.append(buf, n);
    }
    std::fclose(f);
    return all.find(text) != std::string::npos;
}

int Logged(dl::Stat &s, int calls, HRESULT hr)
{
    int n = 0;
    for (int i = 0; i < calls; ++i) {
        n += dl::Hit(s, hr);
    }
    return n;
}

} // namespace

int main()
{
    DeleteFileA("test_ddraw_log.log");
    core_log_open(GetModuleHandleW(nullptr), "test_ddraw_log.log");

    static dl::Stat first("Test", "First");
    Check(Logged(first, 1000, DD_OK) == dl::kDetailCalls && first.calls == 1000, "the first calls are logged, the others only counted");

    static dl::Stat limit("Test", "Limit");
    limit.calls = LONG_MAX - 3;
    Check(Logged(limit, 3, DD_OK) == 0 && limit.calls == LONG_MAX, "up to the largest value: counted, not logged");
    Check(Logged(limit, 100000, DD_OK) == 0 && limit.calls == LONG_MAX, "past it: it stays there, nothing is logged");

    static dl::Stat failures("Test", "Failures");
    failures.calls = LONG_MAX - 1;
    failures.failures = LONG_MAX - 1;
    Check(Logged(failures, 1000, DDERR_SURFACELOST) == 0 && failures.failures == LONG_MAX &&
              failures.lastFailure == DDERR_SURFACELOST && failures.calls == LONG_MAX,
          "the failures: the same, the last one kept");

    core_ddraw_write_summary("test");
    char line[120];
    std::snprintf(line, sizeof(line), "%-10s %-24s %8ld %6ld -", "Test", "First", 1000L, 0L);
    Check(LogHas(line), "the summary: the number of calls");
    std::snprintf(line, sizeof(line), "%-10s %-24s %8ld %6ld -", "Test", "Limit", LONG_MAX, 0L);
    Check(LogHas(line), "the summary: the largest value");
    std::printf("RESULT: %s (%d failure(s))\n", g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
