#include "core/platform/parallel.h"

#include "core/diag/environment.h"
#include "core/diag/guard.h"
#include "core/log.h"
#include "core/platform/affinity.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>

namespace core::platform::parallel {
namespace {

core::diag::Feature g_feature{"parallel workers (core/platform/parallel)"};

struct Job {
    core::display::RowsFn fn = nullptr;
    void *ctx = nullptr;
    int count = 0, pieces = 0;
};

// The job being worked: published under g_lock with a new generation, then the pieces are taken from g_next (the
// generation in the high half, so a worker still holding the previous job cannot take a piece of the next one).
std::mutex g_lock;
std::condition_variable g_wake;
Job g_job;          // under g_lock
unsigned g_gen = 0; // under g_lock
std::atomic<std::uint64_t> g_next{0};
std::atomic<int> g_done{0};
std::atomic<bool> g_failed{false};

HANDLE g_workers[kMaxWorkers]; // caller only
std::atomic<bool> g_busy[kMaxWorkers]; // that worker has a piece, or is about to take one
int g_started = 0;           // workers running (caller only)
int g_limit = kMaxWorkers;   // LimitWorkers
bool g_triedStart = false;   // the first start was logged
DWORD g_patience = 2000, g_longest = 10000; // LimitWaits

void RunPiece(const Job &j, int piece)
{
    const int begin = piece * kRowsPerPiece;
    const int end = begin + kRowsPerPiece < j.count ? begin + kRowsPerPiece : j.count;
    j.fn(j.ctx, begin, end);
}

bool Claim(unsigned gen, int pieces, int *piece)
{
    std::uint64_t v = g_next.load();
    for (;;) {
        if (static_cast<unsigned>(v >> 32) != gen || static_cast<int>(v & 0xffffffffu) >= pieces) {
            return false;
        }
        if (g_next.compare_exchange_weak(v, v + 1)) {
            *piece = static_cast<int>(v & 0xffffffffu);
            return true;
        }
    }
}

struct Piece {
    const Job *job;
    int piece;
};

// Takes pieces until none is left, on a worker or on the caller. Every piece taken is counted, also one that failed: the
// caller must not leave (nor be thrown out of) ForRows while another thread still has a piece, since the pieces use the
// caller's memory. A piece that fails on the caller fails once more when it does the whole job again, with nobody else
// at work.
void TakePieces(const Job &j, unsigned gen)
{
    Piece p{&j, 0};
    while (Claim(gen, j.pieces, &p.piece)) {
        if (!core::diag::Enabled(g_feature) ||
            !core::diag::Guarded(
                g_feature,
                [](void *a) {
                    const Piece &q = *static_cast<const Piece *>(a);
                    RunPiece(*q.job, q.piece);
                },
                &p)) {
            g_failed.store(true); // the caller does the whole job again
        }
        g_done.fetch_add(1, std::memory_order_release);
    }
}

DWORD WINAPI Worker(LPVOID number)
{
    std::atomic<bool> &busy = g_busy[reinterpret_cast<std::uintptr_t>(number)];
    core::platform::affinity::OurThread("parallel worker");
    core::diag::env::RegisterThread(core::diag::env::Thread::Workers); // processor time and core kind in the log
    unsigned seen = 0;
    for (;;) {
        Job j;
        unsigned gen;
        {
            std::unique_lock<std::mutex> l(g_lock);
            g_wake.wait(l, [&] { return g_gen != seen; });
            gen = seen = g_gen;
            j = g_job;
        }
        core::diag::env::NoteCore(core::diag::env::Thread::Workers); // once per job: which kind of core
        busy.store(true); // (before a piece is taken: the caller finds none left before it looks at this)
        TakePieces(j, gen);
        busy.store(false);
    }
}

// Whether the stopped thread is in this module's own code. (VirtualQuery, since it needs no lock of the system's.)
bool InOurCode(HANDLE thread)
{
    CONTEXT c;
    c.ContextFlags = CONTEXT_CONTROL;
    MEMORY_BASIC_INFORMATION there, here;
    return GetThreadContext(thread, &c) && // (returns once the thread has really stopped)
           VirtualQuery(reinterpret_cast<const void *>(c.Eip), &there, sizeof(there)) &&
           VirtualQuery(reinterpret_cast<const void *>(&InOurCode), &here, sizeof(here)) &&
           there.AllocationBase == here.AllocationBase;
}

// Holds the workers that still have a piece, for the rest of the run: they must not go on writing into the caller's
// memory later. Not inside the system's functions, as far as that can be had: a piece asks for memory for its scratch
// rows, and one held in there would keep the heap's lock, for which the game then waits for ever. One that is in there
// each of several times, over a second, is held all the same: the caller's memory is about to go. (Several: a thread that
// gets no processor time can take more than the second to be stopped once.)
void HoldWorkers()
{
    for (int i = 0; i < g_started; ++i) {
        const DWORD start = GetTickCount();
        for (int tries = 1; g_busy[i].load(); ++tries) {
            SuspendThread(g_workers[i]);
            if (InOurCode(g_workers[i]) || (tries >= 3 && GetTickCount() - start > 1000)) {
                break;
            }
            ResumeThread(g_workers[i]);
            Sleep(1);
        }
    }
}

// Waits for the pieces the workers took: usually a few microseconds behind. One that takes longer than g_patience (other
// programs have the processors) switches the workers off, but is still waited for. After g_longest those with a piece are
// held, so this always returns, and nobody else touches the caller's memory after it. A long step of the clock is not a
// wait (the computer slept, or this thread did not run either), so it can take longer than that by the clock.
void WaitForPieces(int pieces)
{
    DWORD last = GetTickCount(), waited = 0;
    for (int spins = 0; g_done.load(std::memory_order_acquire) < pieces; ++spins) {
        if (spins < 4000) {
            YieldProcessor();
            continue;
        }
        const DWORD now = GetTickCount();
        waited += now - last < 100 ? now - last : 100;
        last = now;
        if (waited <= g_patience) {
            SwitchToThread();
            continue;
        }
        g_failed.store(true);
        core::diag::Disable(g_feature, "a worker did not finish its piece in time; it is waited for");
        if (waited > g_longest) {
            // (Said first: a held one could be writing to the log.)
            core_log("parallel: a worker still has a piece after %lu ms: it is held from now on", waited);
            HoldWorkers();
            return;
        }
        Sleep(1);
    }
}

// Workers wanted now: none without a processor apart from the game's.
int Wanted()
{
    const int apart = core::platform::affinity::ProcessorsApart();
    int n = g_limit < kMaxWorkers ? g_limit : kMaxWorkers;
    return apart < n ? apart : n;
}

// Starts the workers still missing; the number usable now (0: run on the caller).
int Ensure()
{
    const int want = Wanted();
    if (want <= 0) {
        if (!g_triedStart) {
            g_triedStart = true;
            core_log("parallel: no processor apart from the game's: our scaling runs on the game thread");
        }
        return 0;
    }
    const int before = g_started;
    while (g_started < want) {
        HANDLE h = CreateThread(nullptr, 0, &Worker, reinterpret_cast<LPVOID>(static_cast<std::uintptr_t>(g_started)), 0, nullptr);
        if (!h) {
            core_log("parallel: a worker thread could not be started (error %lu)", GetLastError());
            break;
        }
        g_workers[g_started++] = h;
    }
    if (g_started != before || !g_triedStart) {
        g_triedStart = true;
        core_log("parallel: %d worker thread(s) for our scaling, %d processor(s) apart from the game's", g_started,
                 core::platform::affinity::ProcessorsApart());
    }
    return g_started < want ? g_started : want;
}

} // namespace

void ForRows(int count, core::display::RowsFn fn, void *ctx)
{
    if (count <= 0) {
        return;
    }
    const int pieces = (count + kRowsPerPiece - 1) / kRowsPerPiece;
    if (pieces < 2 || !core::diag::Enabled(g_feature) || Ensure() <= 0) {
        fn(ctx, 0, count);
        return;
    }
    const Job j{fn, ctx, count, pieces};
    unsigned gen;
    {
        std::lock_guard<std::mutex> l(g_lock);
        g_job = j;
        gen = ++g_gen;
        g_done.store(0);
        g_failed.store(false);
        g_next.store(static_cast<std::uint64_t>(gen) << 32);
    }
    g_wake.notify_all();
    TakePieces(j, gen);
    WaitForPieces(pieces);
    if (g_failed.load()) {
        fn(ctx, 0, count); // the same result (every row depends on the source only), on this thread
    }
}

int Workers()
{
    return core::diag::Enabled(g_feature) && Wanted() > 0 ? (g_started < Wanted() ? g_started : Wanted()) : 0;
}

void LimitWorkers(int n)
{
    g_limit = n < 0 ? 0 : n;
}

void LimitWaits(unsigned patienceMs, unsigned longestMs)
{
    g_patience = patienceMs;
    g_longest = longestMs;
}

} // namespace core::platform::parallel
