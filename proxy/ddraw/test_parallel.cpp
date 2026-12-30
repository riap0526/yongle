// Offline test of core/platform/parallel (not the game): ForRows never returns, nor lets an exception of the caller's own
// piece out, while a worker still has a piece. A worker that is late is waited for and the workers are off afterwards;
// one that never finishes is held after a while, and writes nothing any more, nor keeps the heap's lock; time that the
// caller did not run either is not waited time; a piece that fails on the caller fails again when nobody else is at
// work. Whatever happens, the picture is whole when ForRows returns.
//
// parallel.cpp is included, so that each case can start with the workers on.
#ifndef PARALLEL_CPP
#define PARALLEL_CPP "core/platform/parallel.cpp"
#endif
#include PARALLEL_CPP

#include <cstdio>
#include <vector>

namespace cp = core::platform::parallel;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-100s %s\n", what, ok ? "ok" : "FAILED");
    g_failures += !ok;
}

constexpr int kRows = 40 * cp::kRowsPerPiece;
DWORD g_caller = 0;

// A picture of one number a row, and what goes wrong while it is made.
int g_pictures = 0;

struct Picture {
    const int number = ++g_pictures;
    std::vector<int> rows = std::vector<int>(kRows, 0);
    DWORD late = 0;                 // each worker's first piece takes so long
    bool never = false;             // each worker's first piece waits for go
    bool memory = false;            // ... and asks for memory all the time
    std::atomic<bool> go{false};
    bool failing = false;           // a piece of the caller's fails while a worker is late
    std::atomic<int> inside{0};     // workers in a piece now
    std::atomic<int> slow{0};       // workers that were late, or waited
    std::atomic<int> wrote{0};      // pieces the workers wrote after that
    std::atomic<int> insideAtFail{-1};
    std::atomic<int> fails{0};
};

// As malloc, from the same heap (a compiler may leave out a malloc that is freed at once). So large that the heap takes
// its lock for it.
void AskOnce()
{
    HeapFree(GetProcessHeap(), 0, HeapAlloc(GetProcessHeap(), 0, 24 << 10));
}

thread_local int t_was = 0; // the picture this worker was late for already

void Rows(void *ctx, int begin, int end)
{
    Picture &p = *static_cast<Picture *>(ctx);
    const bool worker = GetCurrentThreadId() != g_caller;
    if (worker) {
        p.inside.fetch_add(1);
        if ((p.late || p.never) && t_was != p.number) {
            t_was = p.number;
            p.slow.fetch_add(1);
            if (p.never) {
                while (!p.go.load()) {
                    if (p.memory) { // about half of the time (a real piece: once)
                        AskOnce();
                        for (volatile int i = 0; i < 3000; i = i + 1) {
                        }
                    }
                }
            }
            else {
                Sleep(p.late);
            }
        }
        p.wrote.fetch_add(1);
    }
    else if (p.late || p.never) {
        const int first = p.never ? cp::g_started : 1; // so many workers take a piece first
        for (int i = 0; i < 5000 && p.slow.load() < first; ++i) {
            Sleep(1);
        }
    }
    if (!worker && p.failing) {
        p.fails.fetch_add(1);
        p.insideAtFail.store(p.inside.load());
        *static_cast<volatile int *>(nullptr) = 1;
    }
    for (int i = begin; i < end; ++i) {
        p.rows[i] = i + 1;
    }
    if (worker) {
        p.inside.fetch_sub(1);
    }
}

bool Whole(const Picture &p)
{
    for (int i = 0; i < kRows; ++i) {
        if (p.rows[i] != i + 1) {
            return false;
        }
    }
    return true;
}

// The workers on again, as at the start of a run. fresh: other ones (only when every one before is held, since one that
// is not would take pieces too).
void Again(bool fresh = false)
{
    cp::g_feature.off.store(false);
    if (fresh) {
        cp::g_started = 0;
        for (std::atomic<bool> &b : cp::g_busy) {
            b.store(false);
        }
    }
}

bool AllHeld()
{
    for (int i = 0; i < cp::g_started; ++i) {
        const DWORD count = SuspendThread(cp::g_workers[i]);
        ResumeThread(cp::g_workers[i]);
        if (count == 0) {
            return false;
        }
    }
    return true;
}

DWORD WINAPI AskForMemory(void *)
{
    for (int i = 0; i < 2000; ++i) {
        AskOnce();
    }
    return 0;
}

DWORD WINAPI StopTheCaller(void *caller)
{
    Sleep(200);
    SuspendThread(caller);
    Sleep(2500);
    ResumeThread(caller);
    return 0;
}

} // namespace

DWORD WINAPI Watch(void *)
{
    Sleep(90000);
    std::printf("ForRows returns at all FAILED\nRESULT: FAIL\n");
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 1);
    return 0;
}

int main()
{
    CloseHandle(CreateThread(nullptr, 0, &Watch, nullptr, 0, nullptr));
    g_caller = GetCurrentThreadId();
    core_log_begin_buffer();
    core::diag::InstallExceptionLog();
    {
        Picture p;
        cp::ForRows(kRows, &Rows, &p);
        if (cp::Workers() == 0) {
            std::printf("NOT TESTED: this computer has no processor for a worker\nRESULT: PASS\n");
            return 0;
        }
        Check(Whole(p) && core::diag::Enabled(cp::g_feature), "nothing wrong: the picture is whole, the workers stay on");
    }
    {
        Picture p;
        p.late = 120;
        cp::ForRows(kRows, &Rows, &p);
        Check(p.slow.load() > 0 && p.inside.load() == 0 && Whole(p) && core::diag::Enabled(cp::g_feature),
              "a worker a little late: waited for, the workers stay on");
    }
    {
        // A worker of an earlier job cannot take a piece of this one.
        cp::g_next.store(std::uint64_t{7} << 32);
        int piece = -1;
        Check(!cp::Claim(6, 10, &piece) && cp::Claim(7, 10, &piece) && piece == 0, "a piece is only for its own job's workers");
        cp::g_next.store(0);
    }
    {
        Picture p;
        p.late = 3000;
        cp::LimitWaits(1500, 5000);
        HANDLE me = nullptr;
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &me, THREAD_SUSPEND_RESUME, FALSE, 0);
        HANDLE t = CreateThread(nullptr, 0, &StopTheCaller, me, 0, nullptr);
        cp::ForRows(kRows, &Rows, &p);
        Check(p.slow.load() > 0 && Whole(p) && core::diag::Enabled(cp::g_feature),
              "seconds that the caller did not run either: not waited time, the workers stay on");
        WaitForSingleObject(t, 10000);
        CloseHandle(t);
        CloseHandle(me);
        Again();
    }
    {
        Picture p;
        p.late = 700;
        cp::LimitWaits(150, 5000);
        const DWORD start = GetTickCount();
        cp::ForRows(kRows, &Rows, &p);
        const DWORD took = GetTickCount() - start;
        Check(p.slow.load() > 0 && p.inside.load() == 0, "a worker too late: ForRows returns after its piece, not before");
        Check(took >= 600 && took < 4000, "  after that time, not after the longest one");
        Check(Whole(p), "  the picture is whole");
        Check(!core::diag::Enabled(cp::g_feature) && cp::Workers() == 0, "  the workers are off from then on");
        Picture q;
        cp::ForRows(kRows, &Rows, &q);
        Check(Whole(q) && q.wrote.load() == 0, "  the next picture is made by the caller alone");
    }
    {
        Again();
        Picture p;
        p.late = 1000;
        p.failing = true;
        cp::LimitWaits(2000, 5000);
        core::diag::Feature outer{"the caller's feature (test)"};
        const DWORD start = GetTickCount();
        const bool done = core::diag::Guarded(
            outer, [](void *a) { cp::ForRows(kRows, &Rows, a); }, &p);
        Check(!done && p.slow.load() > 0, "a piece of the caller's fails while a worker is late: the caller's guard gets it");
        Check(GetTickCount() - start < 4500, "  as soon as the worker is ready, not after the longest wait");
        Check(p.fails.load() == 2 && p.insideAtFail.load() == 0 && p.inside.load() == 0,
              "  after the workers' pieces, when it is made again");
        Check(!core::diag::Enabled(outer) && !core::diag::Enabled(cp::g_feature), "  both are off from then on");
    }
    {
        Again();
        auto *p = new Picture; // (a held worker keeps its place in it)
        p->never = true;
        cp::LimitWaits(100, 600);
        const DWORD start = GetTickCount();
        cp::ForRows(kRows, &Rows, p);
        const DWORD took = GetTickCount() - start;
        Check(p->slow.load() > 0 && took >= 500 && took < 4000, "a worker that never finishes: ForRows returns all the same");
        Check(Whole(*p), "  the picture is whole");
        const int wrote = p->wrote.load();
        p->go.store(true);
        Sleep(300);
        Check(p->wrote.load() == wrote && p->inside.load() > 0, "  that worker writes nothing any more, also when it could");
        Check(cp::Workers() == 0, "  the workers are off from then on");
    }
    // Held while it asks for memory: not with the heap's lock (which a thread has about half of the time here).
    for (int round = 0; round < 14; ++round) {
        Check(AllHeld(), "every worker is held (for the next case)");
        Again(true);
        auto *p = new Picture;
        p->never = p->memory = true;
        cp::LimitWaits(100, 300);
        cp::ForRows(kRows, &Rows, p);
        HANDLE t = CreateThread(nullptr, 0, &AskForMemory, nullptr, 0, nullptr);
        const bool free = WaitForSingleObject(t, 20000) == WAIT_OBJECT_0;
        Check(free && p->slow.load() > 0, "workers held while they ask for memory: others can still have some");
        if (!free) {
            std::printf("RESULT: FAIL\n");
            std::fflush(stdout);
            TerminateProcess(GetCurrentProcess(), 1); // (leaving needs the heap too)
        }
    }
    std::printf("RESULT: %s\n", g_failures ? "FAIL" : "PASS");
    std::fflush(stdout);
    return g_failures ? 1 : 0;
}
