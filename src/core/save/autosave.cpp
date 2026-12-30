// Autosaves the player can shape (autosave.h). Each rule is explained where it is applied below.
#include "core/save/autosave.h"

#include "core/diag/autorun.h"
#include "core/hook/site.h"
#include "core/log.h"
#include "core/save/file_names.h"
#include "core/save/patience.h"
#include "core/settings/settings.h"

extern "C" {
#include "core/zip.h" // Julius's PKWARE DCL (third_party/julius)
}
#include "core/zip_fast.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <vector>

namespace {

namespace as = core::save::autosave;

constexpr int kMaxKeep = 10;  // older copies an automatic run may ask for, and the most ever cleaned up
constexpr int kMinCount = 2;  // gameplay.autosave_count: the newest and the older ones
constexpr int kMaxCount = 10;
// Earlier places tried for each position by the faster compression: about 20 ms for the largest cities measured,
// within a few percent of the size the game's own search gives.
constexpr int kCandidates = 16;

int g_interval = 6; // gameplay.autosave_interval
int g_keep = 4;     // older copies: gameplay.autosave_count less one
bool g_attached = false;
bool g_automatic = false; // an automatic run (core/diag/autorun Requested())
bool g_asked = false;     // ... whose environment asks for the feature
as::Effective g_run;      // ... and what it asks for
const as::Layout *g_layout = nullptr;

bool g_seen = false; // a month was recorded
int g_lastMonth = 0, g_lastYear = 0;

// While the game's sim_after_tick runs from our detour.
bool g_autosaving = false;

// The numbered name given to the game for the file it writes now. The game keeps the pointer (its selected text)
// after sim_after_tick returns, so the buffer is static.
char g_rename[96] = {};
bool g_renameArmed = false; // TextSelect gives g_rename for (textGroup, g_renameIndex), once
int g_renameIndex = -1;
bool g_renameUsed = false;
struct Stats {
    int packed = 0, stored = 0;
    LONGLONG packTicks = 0;
};
Stats g_stats;

LONGLONG Ticks()
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

double Ms(LONGLONG ticks)
{
    static LONGLONG f = 0;
    if (!f) {
        LARGE_INTEGER q;
        QueryPerformanceFrequency(&q);
        f = q.QuadPart;
    }
    return static_cast<double>(ticks) * 1000.0 / static_cast<double>(f);
}

int ReadInt(DWORD address)
{
    return *core::site::At<volatile int>(address);
}

const char *Why()
{
    if (!g_automatic) {
        return "the settings";
    }
    return g_asked ? "an automatic run that asks for it" : "an automatic run: always original unless the run asks";
}

void LogStateLine(const as::Layout &l)
{
    const as::Effective e = as::Now();
    core_log("%s: autosave: interval %d, keep %d, compression %s (%s)", l.log, e.interval, e.keep,
             e.fast && l.fastBlocks ? "fast" : "original", Why());
}

bool ValidInterval(int v)
{
    return v == 1 || v == 2 || v == 3 || v == 6 || v == 12;
}

// "<interval>,<keep>,<fast|original>" (trailing spaces dropped: a test runner pads its variables).
bool ParseRun(const wchar_t *v, as::Effective *out)
{
    wchar_t mode[16] = {};
    int interval = 0, keep = -1;
    if (std::swscanf(v, L"%d,%d,%15ls", &interval, &keep, mode) != 3) {
        return false;
    }
    if (!ValidInterval(interval) || keep < 0 || keep > kMaxKeep) {
        return false;
    }
    if (std::wcscmp(mode, L"fast") == 0) {
        out->fast = true;
    }
    else if (std::wcscmp(mode, L"original") == 0) {
        out->fast = false;
    }
    else {
        return false;
    }
    out->interval = interval;
    out->keep = keep;
    return true;
}

bool Exists(const std::string &path)
{
    const DWORD a = GetFileAttributesA(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::string Error(const char *what, const std::string &path)
{
    return std::string(what) + " " + path + " (error " + std::to_string(GetLastError()) + ")";
}

bool Remove(const std::string &path, std::string *why)
{
    if (!Exists(path)) {
        return true;
    }
    if (DeleteFileA(path.c_str())) {
        return true;
    }
    if (why) {
        *why = Error("could not delete", path);
    }
    return false;
}

const char *const kExt[2] = {".sav", ".svx"};

const char *RotatedName(as::Rotated r)
{
    switch (r) {
    case as::Rotated::Kept: return "kept";
    case as::Rotated::Unwritten: return "as they were, the newest is the same file";
    case as::Rotated::Failed: return "failed";
    default: return "none";
    }
}

// ---- sim_after_tick ----

struct Prepare {
    const as::Layout *l;
    int request;      // as the game left it
    int steered;      // after the interval's rule
    int text;         // the file the game will write (-1: none)
    std::string path; // ... its path
    as::Rotated rotated;
    std::string why;
    double rotateMs;
    core::diag::Restore r;
};

void PrepareBody(void *p)
{
    Prepare &c = *static_cast<Prepare *>(p);
    const as::Layout &l = *c.l;
    const as::Effective e = as::Now();
    const int month = ReadInt(l.month);
    const int year = ReadInt(l.year);
    const bool newMonth = g_seen && as::NewMonth(g_lastMonth, g_lastYear, month, year);
    g_seen = true;
    g_lastMonth = month;
    g_lastYear = year;

    c.request = ReadInt(l.request);
    c.steered = as::Steer(c.request, newMonth, month, l.firstMonth, e.interval);
    if (c.steered != c.request) {
        if (!c.r.Set(core::site::At<volatile int>(l.request), c.steered)) {
            c.steered = c.request;
        }
        else if (c.steered == 1) {
            core_log("%s: autosave: month %d is not due (every %d months): the game's half-yearly autosave skipped",
                     l.log, month + 1, e.interval);
        }
    }
    c.r.Forget(); // the new request is the result

    as::Seen s;
    s.editor = ReadInt(l.editor);
    s.request = c.steered;
    s.autosaveOff = ReadInt(l.autosaveOff);
    s.kind = *core::site::At<volatile unsigned char>(l.kind);
    s.month = month;
    s.multiplayer = l.multiplayer ? ReadInt(l.multiplayer) : 0;
    c.text = as::Predict(l, s);
    if (c.text < 0) {
        return;
    }
    const char *name = l.text(l.textGroup, c.text);
    const char *folder = l.folder();
    if (!name || !*name || !folder) {
        c.text = -1;
        return;
    }
    // The replay file (the start of a mission in the main kind) keeps the game's name: the game opens it by name.
    const bool replay = s.kind == l.mainKind && c.steered == 0;
    const LONGLONG t0 = Ticks();
    if (e.keep > 0 && !replay && l.selectedText && as::NumberedName(name, g_rename, sizeof(g_rename))) {
        c.path = as::Join(folder, g_rename);
        c.rotated = as::RotateNumbered(c.path, e.keep, &c.why);
        g_renameIndex = c.text;
        g_renameArmed = true;
    }
    else {
        c.path = as::Join(folder, name);
        c.rotated = as::Rotate(c.path, e.keep, &c.why);
    }
    c.rotateMs = Ms(Ticks() - t0);
}

// ---- the block writer ----

std::vector<unsigned char> g_out, g_back;

struct Pack {
    const unsigned char *data;
    int size;
    int room; // the output may take this much
    int length;
    bool ok;
};

void PackBody(void *p)
{
    Pack &c = *static_cast<Pack *>(p);
    c.ok = false;
    if (g_out.size() < static_cast<size_t>(c.room)) {
        g_out.resize(static_cast<size_t>(c.room));
    }
    int length = c.room;
    if (!zip_compress_fast(c.data, c.size, g_out.data(), &length, kCandidates) || length <= 0 || length > c.room) {
        return;
    }
    // The game reads what we write; a fault of ours here must not cost the player the save, so the result is
    // unpacked again and compared before it is used.
    if (g_back.size() < static_cast<size_t>(c.size)) {
        g_back.resize(static_cast<size_t>(c.size));
    }
    int back = c.size;
    if (!zip_decompress(g_out.data(), length, g_back.data(), &back) || back != c.size ||
        std::memcmp(g_back.data(), c.data, static_cast<size_t>(c.size)) != 0) {
        return;
    }
    c.length = length;
    c.ok = true;
}

// Shortest to longest, so the list reads in order; the default stays 6.
const char *const kIntervals[] = {"1", "2", "3", "6", "12"};
const char *const kIntervalLabels[] = {"1 (every month)", "2 (every 2 months)", "3 (every 3 months)",
                                       "6 (twice a year, as in the original)", "12 (once a year)"};

} // namespace

namespace core::save::autosave {

void RegisterSettings()
{
    using core::settings::Effect;
    using core::settings::Item;
    using core::settings::Type;
    const int interval = core::settings::Register(Item{
        "gameplay", "autosave_interval", "Autosave: how often",
        "How often the game saves your city by itself, while the game's own Autosave option is on. The save at the "
        "start of {a_mission} is not changed.",
        Type::Choice, "6", Effect::Live, true, true, 0, 0, 0, nullptr, kIntervals, kIntervalLabels, 5});
    core::settings::OnChange(interval, [](int, const char *v, bool initial) {
        const int n = std::atoi(v);
        g_interval = ValidInterval(n) ? n : 6;
        if (!initial && g_attached && g_layout) {
            LogStateLine(*g_layout);
        }
        return true;
    });
    // The number of files a player sees (the newest and the older ones), so at least 2, as many as the original game
    // keeps; inside, the older copies are this number less one.
    const int count = core::settings::Register(Item{
        "gameplay", "autosave_count", "Autosave: how many",
        "How many autosaves are kept, numbered: _1 is always the newest, _2 the one before it, and so on; the oldest "
        "one past this number is deleted. The save at the start of {a_mission} keeps its own name, with -old1, -old2 "
        "and so on.",
        Type::Int, "5", Effect::Live, true, true, kMinCount, kMaxCount, 1, nullptr, nullptr, nullptr, 0});
    core::settings::OnChange(count, [](int, const char *v, bool initial) {
        const int n = std::atoi(v);
        g_keep = (n < kMinCount ? kMinCount : n > kMaxCount ? kMaxCount : n) - 1;
        if (initial && core::settings::Unread()) { // the default is not the player's choice: no autosave is deleted for it
            g_keep = kMaxCount - 1;
        }
        if (!initial && g_attached && g_layout) {
            LogStateLine(*g_layout);
        }
        return true;
    });
}

void Attach(const Layout &l, bool installed, const char *why)
{
    g_automatic = core::diag::autorun::Requested();
    g_asked = false;
    g_run = Effective{};
    if (g_automatic) {
        // A test runner pads its variables with spaces to one length for every run (several hundred characters).
        constexpr DWORD kChars = 1024;
        static wchar_t v[kChars];
        const DWORD n = GetEnvironmentVariableW(kRunVariable, v, kChars);
        if (n >= kChars) {
            core_log("%s: autosave: %ls is longer than %lu characters: ignored", l.log, kRunVariable,
                     static_cast<unsigned long>(kChars - 1));
        }
        else if (n > 0) {
            std::size_t len = std::wcslen(v);
            while (len > 0 && v[len - 1] == L' ') {
                v[--len] = 0;
            }
            Effective asked;
            if (ParseRun(v, &asked)) {
                g_asked = true;
                g_run = asked;
            }
            else {
                core_log("%s: autosave: %ls = \"%ls\" is not <interval>,<keep>,<fast|original>: ignored", l.log,
                         kRunVariable, v);
            }
        }
    }
    g_layout = &l;
    g_attached = installed;
    if (!installed) {
        core_log("%s: autosave: original (not installed: %s)", l.log, why ? why : "unknown");
        return;
    }
    LogStateLine(l);
}

Effective Now()
{
    if (g_automatic) {
        return g_asked ? g_run : Effective{};
    }
    Effective e;
    e.interval = g_interval;
    e.keep = g_keep;
    e.fast = true;
    return e;
}

bool Autosaving()
{
    return g_autosaving;
}

void AfterTick(const Layout &l, void(__cdecl *original)())
{
    if (!core::diag::Enabled(*l.feature)) {
        original(); // switched off after an error, or a site did not match
        return;
    }
    Prepare c{&l, 0, 0, -1, {}, Rotated::Nothing, {}, 0.0, {}};
    g_renameArmed = false;
    g_renameUsed = false;
    if (!core::diag::Guarded(*l.feature, &PrepareBody, &c, &c.r)) {
        g_renameArmed = false;
        core_log("%s: autosave: back to the game's own autosave after an error", l.log);
        original();
        return;
    }
    if (c.rotated == Rotated::Failed) {
        core_log("%s: autosave: older copies of %s not kept this time: %s", l.log, c.path.c_str(), c.why.c_str());
    }
    g_stats = Stats{};
    g_autosaving = l.fastBlocks && Now().fast;
    const LONGLONG t0 = Ticks();
    original();
    const double ms = Ms(Ticks() - t0);
    g_autosaving = false;
    const bool armedLeft = g_renameArmed;
    g_renameArmed = false;
    if (c.text < 0) {
        return;
    }
    if (armedLeft && !g_renameUsed) {
        // Not expected: the game did not ask for the file's text, so it wrote by its own name.
        core_log("%s: autosave: the game did not take the numbered name %s; it wrote by its own name", l.log,
                 g_rename);
    }
    const int after = ReadInt(l.request);
    if (l.fastBlocks && Now().fast) {
        core_log("%s: autosave: %s written in %.1f ms (%d blocks compressed fast in %.1f ms, %d stored; older copies: "
                 "%s in %.1f ms; request %d -> %d)",
                 l.log, c.path.c_str(), ms, g_stats.packed, Ms(g_stats.packTicks), g_stats.stored,
                 RotatedName(c.rotated), c.rotateMs,
                 c.steered, after);
    }
    else {
        core_log("%s: autosave: %s written in %.1f ms (older copies: %s in %.1f ms; request %d -> %d)", l.log,
                 c.path.c_str(), ms,
                 RotatedName(c.rotated), c.rotateMs,
                 c.steered, after);
    }
}

const char *TextSelect(const Layout &l, int group, int index, TextSelectOriginal original)
{
    const char *text = original(group, index);
    if (!g_renameArmed || group != l.textGroup || index != g_renameIndex || !core::diag::Enabled(*l.feature)) {
        return text;
    }
    g_renameArmed = false;
    g_renameUsed = true;
    *core::site::At<const char *volatile>(l.selectedText) = g_rename;
    return g_rename;
}

int Block(const Layout &l, int file, const void *data, int size, int limit, BlockOriginal original, GameWrite write)
{
    if (!g_autosaving || !core::diag::Enabled(*l.feature) || size <= 0 || size > limit) {
        return original(file, data, size);
    }
    const LONGLONG t0 = Ticks();
    // The room is one byte less than the data: a result that is not smaller is stored, as the game does.
    Pack c{static_cast<const unsigned char *>(data), size, size - 1, 0, false};
    const bool ran = core::diag::Guarded(*l.feature, &PackBody, &c);
    g_stats.packTicks += Ticks() - t0;
    if (ran && c.ok) {
        const uint32_t length = static_cast<uint32_t>(c.length);
        write(file, &length, 4);
        write(file, g_out.data(), length);
        ++g_stats.packed;
    }
    else {
        const uint32_t stored = 0x80000000u;
        write(file, &stored, 4);
        write(file, data, static_cast<unsigned>(size));
        ++g_stats.stored;
        if (!ran) {
            core_log("%s: autosave: a block of %d bytes stored after an error; the game's own compression from now on",
                     l.log, size);
        }
    }
    return 1;
}

bool FastImplode(const unsigned char *in, int inLength, unsigned char *out, int *outLength)
{
    if (!in || !out || !outLength || inLength <= 0 || *outLength <= 0) {
        return false;
    }
    int length = *outLength;
    if (!zip_compress_fast(in, inLength, out, &length, kCandidates) || length <= 0) {
        return false;
    }
    std::vector<unsigned char> back(static_cast<size_t>(inLength));
    int n = inLength;
    if (!zip_decompress(out, length, back.data(), &n) || n != inLength ||
        std::memcmp(back.data(), in, static_cast<size_t>(inLength)) != 0) {
        return false;
    }
    *outLength = length;
    return true;
}

int Predict(const Layout &l, const Seen &s)
{
    if (s.editor == 1) {
        return -1;
    }
    if (s.request == 1 || (s.request == 2 && s.autosaveOff != 0)) {
        return -1;
    }
    if (s.multiplayer != 0) {
        return -1; // the game sets the request to 1 and saves nothing
    }
    const int half = s.month <= 5 ? 0 : 1;
    if (s.kind != l.mainKind) {
        return l.names.other[half];
    }
    return s.request == 0 ? l.names.replay : l.names.history[half];
}

bool NewMonth(int lastMonth, int lastYear, int month, int year)
{
    return month == (lastMonth + 1) % 12 && (year == lastYear || year == lastYear + 1);
}

int Steer(int request, bool newMonth, int month, int firstMonth, int interval)
{
    if (interval == 6 || !ValidInterval(interval) || !newMonth || request == 0) {
        return request; // the game's own; or the start of a mission
    }
    const int k = ((month - firstMonth) % interval + interval) % interval;
    if (k == 0) {
        return 2;
    }
    return request == 2 ? 1 : request;
}

std::string Join(const char *folder, const char *name)
{
    return file_names::WithSeparator(folder ? folder : "") + (name ? name : "");
}

namespace {

// path without its extension, when that is .sav or .svx.
std::string WithoutExtension(const std::string &path)
{
    const size_t dot = path.find_last_of('.');
    const size_t slash = path.find_last_of("\\/");
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) {
        const std::string ext = path.substr(dot);
        if (_stricmp(ext.c_str(), ".sav") == 0 || _stricmp(ext.c_str(), ".svx") == 0) {
            return path.substr(0, dot);
        }
    }
    return path;
}

enum class Alike { Yes, No, Unread, CopyUnread };

// Whether two files that are there hold the same bytes. Unread: the first cannot be read now (*which); CopyUnread: the
// second.
Alike SameBytes(const std::string &a, const std::string &b, std::string *which)
{
    const std::string *const paths[2] = {&a, &b};
    HANDLE f[2] = {INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE};
    LARGE_INTEGER size[2]{};
    Alike r = Alike::Yes;
    for (int i = 0; i < 2 && r == Alike::Yes; ++i) {
        f[i] = CreateFileA(paths[i]->c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f[i] == INVALID_HANDLE_VALUE || !GetFileSizeEx(f[i], &size[i])) {
            *which = Error("could not read", *paths[i]);
            r = i ? Alike::CopyUnread : Alike::Unread;
        }
    }
    if (r == Alike::Yes && size[0].QuadPart != size[1].QuadPart) {
        r = Alike::No;
    }
    constexpr DWORD kPart = 1u << 16;
    std::vector<char> part[2] = {std::vector<char>(kPart), std::vector<char>(kPart)};
    for (LONGLONG left = size[0].QuadPart; r == Alike::Yes && left > 0;) {
        const DWORD want = left > kPart ? kPart : static_cast<DWORD>(left);
        for (int i = 0; i < 2 && r == Alike::Yes; ++i) {
            DWORD got = 0;
            if (!::ReadFile(f[i], part[i].data(), want, &got, nullptr) || got != want) {
                *which = Error("could not read", *paths[i]);
                r = i ? Alike::CopyUnread : Alike::Unread;
            }
        }
        if (r == Alike::Yes && std::memcmp(part[0].data(), part[1].data(), want) != 0) {
            r = Alike::No;
        }
        left -= want;
    }
    for (HANDLE h : f) {
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
        }
    }
    return r;
}

// The copies of the file <base><kExt[e]> are old(k, e), k = 1 (the newest) .. keep. The two formats of a name are one
// place: they move up and are deleted together, for either may hold the later city (an exported save, or one the game
// wrote without us). The places move up only for a file that has no copy yet: while saves cannot be written (a full disk)
// the file and its newest copy stay the same, and moving up every time would replace every older city by the same one.
// For the same reason they move no further than the first place that is free: a copy that could not be made leaves one.
template <typename Old> Rotated Copies(const std::string &base, int keep, Old old, std::string *why)
{
    if (keep <= 0) {
        return Rotated::Nothing;
    }
    if (keep > kMaxKeep) {
        keep = kMaxKeep;
    }
    bool wanted[2]; // the files without a copy
    for (int e = 0; e < 2; ++e) {
        wanted[e] = Exists(base + kExt[e]);
    }
    if (!wanted[0] && !wanted[1]) {
        return Rotated::Nothing; // nothing to keep yet
    }
    bool others = false; // the first place holds a copy of something else: it has to move
    bool unread = false; // one of the two cannot be read now, so whether it has its copy is not known
    for (int e = 0; e < 2; ++e) {
        const std::string file = base + kExt[e], copy = old(1, e);
        if (!Exists(copy)) {
            continue;
        }
        if (!wanted[e]) {
            others = true;
            continue;
        }
        std::string which;
        const Alike a = SameBytes(file, copy, &which);
        if (a == Alike::Unread) {
            if (why) {
                *why = which;
            }
            unread = true;
            wanted[e] = false;
            continue;
        }
        // A copy that cannot be read is taken for another city: it can still be moved, and must not stop the rest for good.
        wanted[e] = a != Alike::Yes;
        others = others || a != Alike::Yes;
    }
    const bool copies = wanted[0] || wanted[1];
    if (unread && !copies) {
        return Rotated::Failed;
    }
    const bool move = copies && (others || unread); // else what is missing goes beside its other half, or into the free place
    if (move) { // with a copy of one of the two, which moves up as well: both are copied again, and stay together
        for (int e = 0; e < 2; ++e) {
            wanted[e] = Exists(base + kExt[e]);
        }
    }
    int free = 1; // the first place without a copy; keep: none, or the last, whose copies go
    while (free < keep && (Exists(old(free, 0)) || Exists(old(free, 1)))) {
        ++free;
    }
    // Those past the number (it was larger before) go, and the oldest one kept when its place is needed.
    for (int k = kMaxKeep; k > keep || (k == keep && move && free == keep); --k) {
        for (int e = 0; e < 2; ++e) {
            if (!Remove(old(k, e), why)) {
                return Rotated::Failed;
            }
        }
    }
    if (!copies) {
        return Rotated::Unwritten;
    }
    for (int k = move ? free - 1 : 0; k >= 1; --k) {
        bool moved = false; // the .sav of this place
        for (int e = 0; e < 2; ++e) {
            if (!Exists(old(k, e))) {
                continue;
            }
            if (!MoveFileExA(old(k, e).c_str(), old(k + 1, e).c_str(), 0)) {
                if (why) {
                    *why = Error("could not rename", old(k, e));
                }
                if (moved) { // the two stay together, and the place above free
                    MoveFileExA(old(k + 1, 0).c_str(), old(k, 0).c_str(), 0);
                }
                return Rotated::Failed;
            }
            moved = true;
        }
    }
    Rotated r = Rotated::Kept; // (one that could not be read is copied when it can be by now)
    for (int e = 0; e < 2; ++e) { // both tried, whatever comes of the first
        if (wanted[e] && !CopyFileA((base + kExt[e]).c_str(), old(1, e).c_str(), TRUE)) {
            if (why) {
                *why = Error("could not copy", base + kExt[e]);
            }
            r = Rotated::Failed;
        }
    }
    return r;
}

// Before the copies move up: another program may have the newest file open for a moment. It could not be copied then,
// and the save after it, which waits as well, would replace the only one.
void WaitForNewest(const std::string &base)
{
    Patience patience;
    for (const char *ext : kExt) {
        const std::string file = base + ext;
        if (Exists(file)) {
            patience.Try([&] {
                const HANDLE h = CreateFileA(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (h == INVALID_HANDLE_VALUE) {
                    return false;
                }
                CloseHandle(h);
                return true;
            }, Patience::kMost / 2);
        }
    }
}

} // namespace

Rotated Rotate(const std::string &path, int keep, std::string *why)
{
    const std::string base = WithoutExtension(path);
    WaitForNewest(base);
    return Copies(base, keep, [&](int k, int e) { return base + "-old" + std::to_string(k) + kExt[e]; }, why);
}

Rotated RotateNumbered(const std::string &path, int keep, std::string *why)
{
    const std::string base = WithoutExtension(path);
    if (base.size() < 2 || base.compare(base.size() - 2, 2, "_1") != 0) {
        if (why) {
            *why = "not a numbered name: " + path;
        }
        return Rotated::Failed;
    }
    const std::string stem = base.substr(0, base.size() - 2);
    WaitForNewest(base);
    return Copies(base, keep, [&](int k, int e) { return stem + "_" + std::to_string(k + 1) + kExt[e]; }, why);
}

bool MayGo(const std::string &path)
{
    if (Now().keep <= 0) {
        return true;
    }
    const std::string base = WithoutExtension(path), ext = path.substr(base.size());
    std::string copies[2] = {base + "-old1" + ext};
    if (base.size() >= 2 && base.compare(base.size() - 2, 2, "_1") == 0) {
        copies[1] = base.substr(0, base.size() - 1) + "2" + ext;
    }
    for (const std::string &copy : copies) {
        std::string unread;
        if (!copy.empty() && Exists(copy) && SameBytes(path, copy, &unread) == Alike::Yes) {
            return true;
        }
    }
    return false;
}

bool NumberedName(const char *name, char *out, std::size_t size)
{
    if (!name || !out || size == 0) {
        return false;
    }
    const std::string full = name;
    std::string stem = WithoutExtension(full);
    const std::string ext = full.substr(stem.size());
    size_t end = stem.size();
    while (end > 0 && stem[end - 1] >= '0' && stem[end - 1] <= '9') {
        --end;
    }
    if (end < stem.size() && end > 0 && stem[end - 1] == '_') {
        stem.resize(end - 1);
    }
    if (stem.empty()) {
        return false;
    }
    const std::string numbered = stem + "_1" + ext;
    if (numbered.size() + 1 > size) {
        return false;
    }
    std::memcpy(out, numbered.c_str(), numbered.size() + 1);
    return true;
}

} // namespace core::save::autosave
