#include "core/options/save_preview_loader.h"

#include "core/log.h"
#include "core/options/save_minimap.h"
#include "core/platform/affinity.h"
#include "core/save/file_names.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>

namespace core::options::save_preview_loader {
namespace {

namespace sm = core::options::save_minimap;

constexpr uint64_t kLargest = 64u << 20; // a save is far smaller; anything larger is not one

struct Job {
    std::wstring path;
    uint64_t written = 0, size = 0;
};

core::diag::Feature g_feature{"save preview (core/options/save_preview_loader)"};
std::unique_ptr<Game> g_game;
bool g_sync = false;

// Between the threads (g_lock): the next file to read, and the last one read.
SRWLOCK g_lock = SRWLOCK_INIT;
HANDLE g_wake = nullptr;
bool g_thread = false;
std::unique_ptr<Job> g_job;
std::shared_ptr<Done> g_done;

// The game thread's.
std::vector<std::shared_ptr<Done>> g_kept; // the least recently shown first
Job g_want;
unsigned g_wantSince = 0;
bool g_posted = false;

// The reading thread's.
std::unique_ptr<sm::Sg3Art> g_art;

bool Same(const Done &d, const Job &j)
{
    return d.path == j.path && d.written == j.written && d.size == j.size;
}

bool ReadShared(const std::wstring &path, const Job &job, std::vector<unsigned char> *out, std::string *why)
{
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        *why = "cannot open (error " + std::to_string(GetLastError()) + ")";
        return false;
    }
    BY_HANDLE_FILE_INFORMATION info{};
    bool ok = GetFileInformationByHandle(f, &info) != 0;
    const uint64_t size = (static_cast<uint64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    const uint64_t written =
        (static_cast<uint64_t>(info.ftLastWriteTime.dwHighDateTime) << 32) | info.ftLastWriteTime.dwLowDateTime;
    if (!ok) {
        *why = "no file information";
    }
    else if (size != job.size || written != job.written) {
        ok = false;
        *why = "changed since the list was made";
    }
    else if (size > kLargest) {
        ok = false;
        *why = "too large for a save";
    }
    if (ok) {
        out->resize(static_cast<size_t>(size));
        size_t at = 0;
        while (ok && at < out->size()) {
            DWORD got = 0;
            const DWORD part = static_cast<DWORD>(std::min<size_t>(out->size() - at, 1u << 20));
            ok = ReadFile(f, out->data() + at, part, &got, nullptr) && got == part;
            at += got;
        }
        if (!ok) {
            *why = "cannot read (error " + std::to_string(GetLastError()) + ")";
        }
    }
    CloseHandle(f);
    return ok;
}

// The part the window shows, with a line around it.
void Framed(const std::vector<uint16_t> &canvas, const sm::Rect &r, Done *d)
{
    std::vector<uint16_t> part;
    sm::Crop(canvas, r, &part);
    d->mapW = r.w + 2;
    d->mapH = r.h + 2;
    d->map.assign(static_cast<size_t>(d->mapW) * d->mapH, kFrameColour);
    for (int y = 0; y < r.h; ++y) {
        std::copy_n(&part[static_cast<size_t>(y) * r.w], r.w, &d->map[static_cast<size_t>(y + 1) * d->mapW + 1]);
    }
}

struct Work {
    const Job *job;
    Done *done;
};

// Under the guard: nothing locked, the result only in *done.
void ReadAndDraw(void *p)
{
    const Work &w = *static_cast<const Work *>(p);
    Done &d = *w.done;
    const DWORD start = GetTickCount();
    std::vector<unsigned char> data;
    if (!ReadShared(w.job->path, *w.job, &data, &d.why)) {
        return;
    }
    d.ok = g_game->read(data.data(), data.size(), &d.preview, &d.why);
    if (d.ok) {
        if (!g_art) {
            g_art = std::make_unique<sm::Sg3Art>(g_game->art);
        }
        std::vector<uint16_t> canvas;
        sm::Render(d.preview, *g_art, &canvas);
        const sm::Rect r = sm::Inside(d.preview);
        if (r.w > 0 && r.h > 0) {
            Framed(canvas, r, &d);
        }
    }
    d.ms = GetTickCount() - start;
}

std::shared_ptr<Done> Process(const Job &job)
{
    auto d = std::make_shared<Done>();
    d->path = job.path;
    d->written = job.written;
    d->size = job.size;
    const std::string shown = core::save::file_names::Utf8(job.path);
    Work w{&job, d.get()};
    if (!core::diag::Enabled(g_feature) || !core::diag::Guarded(g_feature, &ReadAndDraw, &w)) {
        core_log("save preview: switched off after an error reading %s; the window goes on without previews",
                 shown.c_str());
        return nullptr;
    }
    if (d->ok) {
        core_log("save preview: %s: %dx%d map, %s%s%u ms", shown.c_str(), d->preview.mapWidth, d->preview.mapHeight,
                 d->why.empty() ? "" : d->why.c_str(), d->why.empty() ? "" : ", ", d->ms);
    }
    else {
        core_log("save preview: %s: no preview (%s)", shown.c_str(), d->why.c_str());
    }
    return d;
}

DWORD WINAPI Thread(void *)
{
    core::platform::affinity::OurThread("save preview");
    for (;;) {
        WaitForSingleObject(g_wake, INFINITE);
        AcquireSRWLockExclusive(&g_lock);
        std::unique_ptr<Job> job = std::move(g_job);
        ReleaseSRWLockExclusive(&g_lock);
        if (!job) {
            continue;
        }
        std::shared_ptr<Done> d = Process(*job);
        if (d) {
            AcquireSRWLockExclusive(&g_lock);
            g_done = std::move(d);
            ReleaseSRWLockExclusive(&g_lock);
        }
    }
}

void Keep(std::shared_ptr<Done> d)
{
    g_kept.erase(std::remove_if(g_kept.begin(), g_kept.end(),
                                [&](const std::shared_ptr<Done> &k) {
                                    return k->path == d->path && k->written == d->written && k->size == d->size;
                                }),
                 g_kept.end());
    g_kept.push_back(std::move(d));
    if (g_kept.size() > kKept) {
        g_kept.erase(g_kept.begin());
    }
}

void Post(const Job &job)
{
    if (g_sync) {
        if (std::shared_ptr<Done> d = Process(job)) {
            Keep(std::move(d));
        }
        return;
    }
    if (!g_thread) {
        g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        HANDLE t = g_wake ? CreateThread(nullptr, 0, &Thread, nullptr, 0, nullptr) : nullptr;
        if (!t) {
            core::diag::Disable(g_feature, "the reading thread could not be started");
            return;
        }
        CloseHandle(t);
        g_thread = true;
    }
    AcquireSRWLockExclusive(&g_lock);
    g_job = std::make_unique<Job>(job);
    ReleaseSRWLockExclusive(&g_lock);
    SetEvent(g_wake);
}

} // namespace

void Attach(Game game)
{
    g_game = std::make_unique<Game>(std::move(game));
}

bool Available()
{
    return g_game && core::diag::Enabled(g_feature);
}

void Want(const std::wstring &path, uint64_t written, uint64_t size, unsigned nowMs)
{
    if (path == g_want.path && written == g_want.written && size == g_want.size) {
        return;
    }
    g_want = Job{path, written, size};
    g_wantSince = nowMs;
    g_posted = false;
}

State Get(unsigned nowMs, std::shared_ptr<Done> *done)
{
    if (!Available() || g_want.path.empty()) {
        return State::Nothing;
    }
    if (!g_sync) {
        AcquireSRWLockExclusive(&g_lock);
        std::shared_ptr<Done> d = std::move(g_done);
        ReleaseSRWLockExclusive(&g_lock);
        if (d) {
            Keep(std::move(d));
        }
    }
    for (size_t i = 0; i < g_kept.size(); ++i) {
        if (Same(*g_kept[i], g_want)) {
            std::shared_ptr<Done> d = g_kept[i];
            g_kept.erase(g_kept.begin() + static_cast<long>(i));
            g_kept.push_back(d); // the most recently shown last
            *done = std::move(d);
            return State::Ready;
        }
    }
    if (!g_posted && nowMs - g_wantSince >= kSettleMs) {
        g_posted = true;
        Post(g_want);
        if (g_sync) {
            return Get(nowMs, done);
        }
    }
    return nowMs - g_wantSince >= kSlowMs ? State::Reading : State::Waiting;
}

core::diag::Feature &Feature()
{
    return g_feature;
}

void SetSynchronousForTest(bool on)
{
    g_sync = on;
}

} // namespace core::options::save_preview_loader
