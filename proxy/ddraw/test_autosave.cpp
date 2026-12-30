// Offline test of core/save/autosave (not the game): autosaves the player can shape, on both games' rules with a fake
// game (its memory, texts, folder and sim_after_tick written from the games' code: Zeus.exe 2.1.4.0 0x5123d0,
// Emperor.exe 0x535770; the fakes use their own constants, not the Layout the rules are given):
//   - which file the game writes: every request, kind of game, month, editor, Autosave option and (Emperor)
//     multiplayer, against the games' own rule;
//   - how often: 3 years of month ends for every interval, the year turning (Zeus at month 0, Emperor at month 1), a
//     load or a jump of several months (nothing saved), the start of a mission (never touched);
//   - older copies: 0, 1, 2, 3 and 10 kept, .sav and .svx mixed, a smaller number than before (the extra ones go), a
//     file that cannot be deleted (the rest left as it is, the game's file untouched), nothing to keep yet;
//   - the faster compression: every copy it writes uses only codes the games' compressor writes (lengths 2..516,
//     distances up to 4,095, length 2 only up to 256), the data comes back, an output with no room fails;
//   - the block writer: the game's own outside an autosave, too large, or empty; compressed during an autosave (read
//     back as the game reads it); stored when it does not help;
//   - sim_after_tick end to end on both games: the files, their copies, the log;
//   - an automatic run: the original game unless its environment asks (padded, invalid);
//   - a fault (the folder's text unreadable): the feature off, the game's own autosave still written.
// With arguments: each is a bundle of a save's blocks (the bench tool's extract script writes them); every block is
// compressed as an autosave writes it and read back, and the sizes and times are printed.
// Writes test_autosave.log and the folder test_autosave_files.
#include "core/diag/guard.h"
#include "core/hook/site.h"
#include "core/log.h"
#include "core/save/autosave.h"
#include "core/settings/settings.h"

extern "C" {
#include "core/zip.h" // Julius's PKWARE DCL (third_party/julius)
}
#include "core/zip_fast.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

// The settings registry and the smoke test's state: only what autosave uses.
namespace core::settings {
Apply g_apply[2] = {};
bool g_unread = false;
bool Unread()
{
    return g_unread;
}
int Register(const Item &item)
{
    if (std::strcmp(item.key, "autosave_interval") == 0 && std::strcmp(item.defaultValue, "6") == 0 &&
        item.type == Type::Choice && item.choiceCount == 5) {
        return 0;
    }
    if (std::strcmp(item.key, "autosave_count") == 0 && std::strcmp(item.defaultValue, "5") == 0 &&
        item.type == Type::Int && item.min == 2 && item.max == 10) {
        return 1;
    }
    return -1;
}
void OnChange(int index, Apply apply)
{
    if (index == 0 || index == 1) {
        g_apply[index] = apply;
    }
}
} // namespace core::settings

namespace core::diag::autorun {
bool g_automatic = false;
bool Requested()
{
    return g_automatic;
}
} // namespace core::diag::autorun

// Every copy the faster compressor writes (test_autosave_zip.c).
extern "C" {
int g_copies = 0, g_badCopies = 0, g_maxLength = 0, g_maxOffset = 0;
void test_autosave_copy(int length, int offset)
{
    ++g_copies;
    if (length < 2 || length > 516 || offset < 0 || offset > 4094 || (length == 2 && offset > 255)) {
        ++g_badCopies;
    }
    if (length > g_maxLength) {
        g_maxLength = length;
    }
    if (offset > g_maxOffset) {
        g_maxOffset = offset;
    }
}
}

namespace {

namespace as = core::save::autosave;

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-86s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

bool LogContains(const char *text)
{
    FILE *f = std::fopen("test_autosave.log", "rb");
    if (!f) {
        return false;
    }
    static char buf[1 << 20];
    size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
    std::fclose(f);
    buf[n] = 0;
    return std::strstr(buf, text) != nullptr;
}

void Set(int index, const char *value)
{
    core::settings::g_apply[index](index, value, false);
}

// ---- The fake game ----

struct Memory {
    int editor = 0;
    int request = 1;
    int autosaveOff = 0;
    unsigned char kind = 1;
    int month = 0;
    int year = 0;
    int multiplayer = 0;
};
Memory g_mem;

const char *const kFolder = "test_autosave_files";
bool g_emperor = false; // which game the fakes are

const char *ZeusText(int group, int index)
{
    static const char *const t[] = {"autosave_replay.sav", "autosave_history.sav", "autosave.sav"};
    return group == 53 && index >= 0 && index < 3 ? t[index] : "?";
}
const char *EmperorText(int group, int index)
{
    static const char *const t[] = {"autosave_replay.sav", "autosave_history_1.sav", "autosave_history_2.sav",
                                    "autosave_1.sav", "autosave_2.sav"};
    return group == 53 && index >= 0 && index < 5 ? t[index] : "?";
}
// The game's text select: the text, also kept where the game's sim_after_tick reads its file name.
const char *g_selected = nullptr;
const char *__cdecl FakeSelect(int group, int index)
{
    g_selected = g_emperor ? EmperorText(group, index) : ZeusText(group, index);
    return g_selected;
}
const char *ZeusFolder()
{
    return kFolder; // "save\<player>": no ending '\'
}
const char *EmperorFolder()
{
    return "test_autosave_files\\"; // "save\<player>\"
}
const char *BadFolder()
{
    return reinterpret_cast<const char *>(16); // a fault inside the guarded part
}

core::diag::Feature g_zeusFeature{"autosave (test zeus)"};
core::diag::Feature g_emperorFeature{"autosave (test emperor)"};
core::diag::Feature g_faultFeature{"autosave (fault test)"};

DWORD A(const void *p)
{
    return reinterpret_cast<DWORD>(p);
}

as::Layout ZeusLayout(core::diag::Feature *f, const char *(*folder)())
{
    return as::Layout("zeus", f, A(&g_mem.editor), A(&g_mem.request), A(&g_mem.autosaveOff), A(&g_mem.kind), 1,
                      A(&g_mem.month), A(&g_mem.year), 0, 0, 53, as::Names{0, {1, 1}, {2, 2}}, &ZeusText, folder,
                      true, A(&g_selected));
}
as::Layout EmperorLayout()
{
    return as::Layout("emperor", &g_emperorFeature, A(&g_mem.editor), A(&g_mem.request), A(&g_mem.autosaveOff),
                      A(&g_mem.kind), 1, A(&g_mem.month), A(&g_mem.year), A(&g_mem.multiplayer), 1, 53,
                      as::Names{0, {1, 2}, {3, 4}}, &EmperorText, &EmperorFolder, false, A(&g_selected));
}

// The games' own rule, written from their code (independent of as::Predict): the name, or nullptr.
const char *GameName(bool emperor, const Memory &m)
{
    if (m.editor == 1) {
        return nullptr;
    }
    if (m.request == 2 ? m.autosaveOff != 0 : m.request == 1) {
        return nullptr;
    }
    if (emperor) {
        if (m.multiplayer != 0) {
            return nullptr;
        }
        if (m.kind == 1) {
            return m.request == 0 ? "autosave_replay.sav" : m.month > 5 ? "autosave_history_2.sav"
                                                                        : "autosave_history_1.sav";
        }
        return m.month > 5 ? "autosave_2.sav" : "autosave_1.sav";
    }
    if (m.kind == 1) {
        return m.request == 0 ? "autosave_replay.sav" : "autosave_history.sav";
    }
    return "autosave.sav";
}

// The game's block writer (the stored form only: the fake game never compresses) and _write, into one buffer per
// file number.
std::vector<unsigned char> g_files[4];
int g_originalBlocks = 0;
int __cdecl FakeWrite(int file, const void *data, unsigned size)
{
    const unsigned char *p = static_cast<const unsigned char *>(data);
    g_files[file].insert(g_files[file].end(), p, p + size);
    return static_cast<int>(size);
}
int __cdecl FakeBlockOriginal(int file, const void *data, int size)
{
    ++g_originalBlocks;
    if (size > 0x124f80) {
        return 0;
    }
    const uint32_t stored = 0x80000000u;
    FakeWrite(file, &stored, 4);
    FakeWrite(file, data, static_cast<unsigned>(size));
    return 1;
}

// A block of a city's save: some structure, some repetition, a little noise.
std::vector<unsigned char> CityBlock(int size, unsigned seed)
{
    std::vector<unsigned char> v(static_cast<size_t>(size));
    unsigned x = seed;
    for (int i = 0; i < size; ++i) {
        x = x * 1103515245u + 12345u;
        const int record = i % 64;
        v[static_cast<size_t>(i)] = record < 8 ? static_cast<unsigned char>(i / 640)
                                    : record < 40 ? 0
                                                  : static_cast<unsigned char>((x >> 16) % 7 == 0 ? x >> 24 : record);
    }
    return v;
}
std::vector<unsigned char> Noise(int size, unsigned seed)
{
    std::vector<unsigned char> v(static_cast<size_t>(size));
    unsigned x = seed;
    for (auto &b : v) {
        x = x * 1664525u + 1013904223u;
        b = static_cast<unsigned char>(x >> 24);
    }
    return v;
}

// Reads a file written by Block as the game's reader (0x5c6020 in Zeus) would: the u32, then 0x80000000 and the
// data, or that many bytes unpacked. False when it cannot.
bool ReadBlock(const std::vector<unsigned char> &file, size_t *at, int size, std::vector<unsigned char> *out)
{
    if (*at + 4 > file.size()) {
        return false;
    }
    uint32_t n;
    std::memcpy(&n, file.data() + *at, 4);
    *at += 4;
    out->assign(static_cast<size_t>(size), 0);
    if (n == 0x80000000u) {
        if (*at + static_cast<size_t>(size) > file.size()) {
            return false;
        }
        std::memcpy(out->data(), file.data() + *at, static_cast<size_t>(size));
        *at += static_cast<size_t>(size);
        return true;
    }
    if (n == 0 || n > 0x124f80 || *at + n > file.size()) {
        return false;
    }
    int got = size;
    const bool ok = zip_decompress(file.data() + *at, static_cast<int>(n), out->data(), &got) && got == size;
    *at += n;
    return ok;
}

// The fake sim_after_tick: the game's rule, then a "save" (a file with a counter; for Zeus also three blocks through
// the block writer's detour into g_files[1]).
const as::Layout *g_layout = nullptr;
int g_saved = 0;
std::string g_lastSaved;
std::vector<unsigned char> g_blockData[3];

void WriteFile(const std::string &path, const std::string &text)
{
    FILE *f = std::fopen(path.c_str(), "wb");
    if (f) {
        std::fwrite(text.data(), 1, text.size(), f);
        std::fclose(f);
    }
}
std::string ReadFile(const std::string &path)
{
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) {
        return "<none>";
    }
    char buf[1 << 18]; // the largest file of these tests
    const size_t n = std::fread(buf, 1, sizeof(buf), f);
    std::fclose(f);
    return std::string(buf, n);
}
bool There(const std::string &path)
{
    return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}
std::string P(const char *name)
{
    return std::string(kFolder) + "\\" + name;
}

bool g_selectSkipped = false; // the fake game does not ask for the name through the text select

void __cdecl FakeAfterTick()
{
    const char *name = GameName(g_emperor, g_mem);
    if (!name) {
        if (g_emperor && g_mem.editor != 1 && g_mem.multiplayer != 0 &&
            !(g_mem.request == 2 ? g_mem.autosaveOff != 0 : g_mem.request == 1)) {
            g_mem.request = 1;
        }
        return;
    }
    // As the games do: the text by its index, through the text select, and the file named by what it kept.
    int index = 0;
    while (std::strcmp(g_emperor ? EmperorText(53, index) : ZeusText(53, index), name) != 0) {
        ++index;
    }
    if (g_selectSkipped || !g_layout) {
        FakeSelect(53, index);
    }
    else {
        as::TextSelect(*g_layout, 53, index, &FakeSelect);
    }
    name = g_selected;
    g_mem.request = 1;
    ++g_saved;
    g_lastSaved = name;
    WriteFile(P(name), "save " + std::to_string(g_saved));
    if (!g_emperor && g_layout) {
        g_files[1].clear();
        for (int k = 0; k < 3; ++k) {
            as::Block(*g_layout, 1, g_blockData[k].data(), static_cast<int>(g_blockData[k].size()), 0x124f80,
                      &FakeBlockOriginal, &FakeWrite);
        }
    }
}

void ClearFolder()
{
    WIN32_FIND_DATAA d;
    HANDLE h = FindFirstFileA((std::string(kFolder) + "\\*").c_str(), &d);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                DeleteFileA(P(d.cFileName).c_str());
            }
        } while (FindNextFileA(h, &d));
        FindClose(h);
    }
    CreateDirectoryA(kFolder, nullptr);
}

int CountFiles()
{
    int n = 0;
    WIN32_FIND_DATAA d;
    HANDLE h = FindFirstFileA((std::string(kFolder) + "\\*").c_str(), &d);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            n += (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
        } while (FindNextFileA(h, &d));
        FindClose(h);
    }
    return n;
}

// ---- Scenarios ----

void TestPredict()
{
    for (int game = 0; game < 2; ++game) {
        const bool emperor = game == 1;
        const as::Layout l = emperor ? EmperorLayout() : ZeusLayout(&g_zeusFeature, &ZeusFolder);
        int cases = 0, wrong = 0;
        for (int editor = 0; editor < 3; ++editor) {
            for (int request = 0; request < 4; ++request) {
                for (int off = 0; off < 2; ++off) {
                    for (int kind = 0; kind < 4; ++kind) {
                        for (int month = 0; month < 12; ++month) {
                            for (int multi = 0; multi < (emperor ? 2 : 1); ++multi) {
                                Memory m;
                                m.editor = editor;
                                m.request = request;
                                m.autosaveOff = off;
                                m.kind = static_cast<unsigned char>(kind);
                                m.month = month;
                                m.multiplayer = multi;
                                as::Seen s;
                                s.editor = editor;
                                s.request = request;
                                s.autosaveOff = off;
                                s.kind = kind;
                                s.month = month;
                                s.multiplayer = multi;
                                const int t = as::Predict(l, s);
                                const char *want = GameName(emperor, m);
                                const char *got = t < 0 ? nullptr : l.text(53, t);
                                ++cases;
                                if ((want == nullptr) != (got == nullptr) ||
                                    (want && std::strcmp(want, got) != 0)) {
                                    ++wrong;
                                }
                            }
                        }
                    }
                }
            }
        }
        char what[120];
        std::snprintf(what, sizeof(what), "%s: the predicted file is the game's own in all %d cases (%d wrong)",
                      emperor ? "emperor" : "zeus", cases, wrong);
        Check(wrong == 0 && cases > 500, what);
    }
}

// 3 years of month ends as the game runs them; returns the months (0..35) in which the game saved.
std::vector<int> RunMonths(bool emperor, int interval, int startMonth)
{
    const int first = emperor ? 1 : 0;
    std::vector<int> saved;
    int month = startMonth, year = 100;
    bool seen = false;
    int lastMonth = 0, lastYear = 0;
    int request = 1;
    for (int i = 0; i < 36; ++i) {
        // the month end: the month moves; the year with it (Zeus: past 11; Emperor: on reaching 1)
        month = (month + 1) % 12;
        if (emperor ? month == 1 : month == 0) {
            ++year;
        }
        if (month == first || month == first + 6) {
            request = 2;
        }
        // sim_after_tick, a few times in the month
        for (int tick = 0; tick < 3; ++tick) {
            const bool newMonth = seen && as::NewMonth(lastMonth, lastYear, month, year);
            seen = true;
            lastMonth = month;
            lastYear = year;
            request = as::Steer(request, newMonth, month, first, interval);
            if (request != 1) {
                saved.push_back(i);
                request = 1;
            }
        }
    }
    return saved;
}

void TestInterval()
{
    const int intervals[] = {1, 2, 3, 6, 12};
    for (int game = 0; game < 2; ++game) {
        const bool emperor = game == 1;
        const int first = emperor ? 1 : 0;
        for (int interval : intervals) {
            for (int start = 0; start < 12; ++start) {
                const std::vector<int> saved = RunMonths(emperor, interval, start);
                std::vector<int> want;
                for (int i = 0; i < 36; ++i) {
                    const int month = (start + 1 + i) % 12;
                    const bool due = interval == 6 ? (month == first || month == first + 6)
                                                   : ((month - first) % interval + interval) % interval == 0;
                    // The first month after the start: nothing seen before it, so only the game's own request counts.
                    const bool firstSeen = i == 0;
                    if (firstSeen ? (month == first || month == first + 6) : due) {
                        want.push_back(i);
                    }
                }
                if (saved != want) {
                    char what[120];
                    std::snprintf(what, sizeof(what), "%s: interval %d from month %d: the months saved",
                                  emperor ? "emperor" : "zeus", interval, start);
                    Check(false, what);
                    return;
                }
            }
        }
    }
    Check(true, "both games, every interval, every starting month: saved in the due months only, 3 years");
    Check(as::Steer(0, true, 3, 0, 1) == 0 && as::Steer(0, true, 5, 0, 12) == 0,
          "the start of a mission (request 0) is never touched");
    Check(!as::NewMonth(3, 100, 9, 100) && !as::NewMonth(3, 100, 4, 102) && !as::NewMonth(3, 100, 3, 100) &&
              as::NewMonth(11, 100, 0, 101) && as::NewMonth(0, 100, 1, 101) && as::NewMonth(4, 100, 5, 100),
          "a new month: the next one, the year the same or one more; a load's jump is not");
    Check(as::Steer(2, false, 6, 0, 1) == 2 && as::Steer(2, true, 6, 0, 6) == 2 && as::Steer(2, true, 6, 0, 12) == 1 &&
              as::Steer(1, true, 7, 1, 3) == 2,
          "not a new month or interval 6: the game's own; 12 skips month 6; 3 asks in Emperor's month 7");
    Check(as::Join("save\\Player", "a.sav") == "save\\Player\\a.sav" && as::Join("save\\Player\\", "a.sav") == "save\\Player\\a.sav",
          "the path: one '\\' between the folder and the name");
}

// The numbered copies as one word: what _1, _2, ... hold ('.' for one that is not there).
std::string Numbered(int count, const char *ext = ".sav")
{
    std::string all;
    for (int k = 1; k <= count; ++k) {
        const std::string path = P(("autosave_" + std::to_string(k) + ext).c_str());
        all += There(path) ? ReadFile(path) : ".";
    }
    return all;
}

void FiveNumbered()
{
    ClearFolder();
    const char *const holds[] = {"E", "D", "C", "B", "A"};
    for (int k = 1; k <= 5; ++k) {
        WriteFile(P(("autosave_" + std::to_string(k) + ".sav").c_str()), holds[k - 1]);
    }
}

// Both formats of a number: "s" and "x" with what each holds, a place without either ".".
std::string Places(int count)
{
    std::string all;
    for (int k = 1; k <= count; ++k) {
        const std::string sav = P(("autosave_" + std::to_string(k) + ".sav").c_str());
        const std::string svx = P(("autosave_" + std::to_string(k) + ".svx").c_str());
        all += (k > 1 ? " " : "") + (There(sav) ? "s" + ReadFile(sav) : "") + (There(svx) ? "x" + ReadFile(svx) : "") +
               (There(sav) || There(svx) ? "" : ".");
    }
    return all;
}

// An autosave of ours: the older ones first, the .svx written, then the .sav of the name goes.
void Autosave(int keep, const char *holds, bool written = true)
{
    std::string why;
    as::RotateNumbered(P("autosave_1.sav"), keep, &why);
    if (written) {
        WriteFile(P("autosave_1.svx"), holds);
        if (as::MayGo(P("autosave_1.sav"))) {
            DeleteFileA(P("autosave_1.sav").c_str());
        }
    }
}

// A .sav and a .svx of one name: an exported save, or one the game wrote while our DLL was away.
void TestPairs()
{
    std::string why;
    const std::string one = P("autosave_1.sav");
    ClearFolder();
    Autosave(4, "A");
    WriteFile(one, "a"); // exported
    Autosave(4, "B");
    Check(Places(3) == "xB saxA .", "an exported .sav: kept beside its .svx when they move up, not beside the new one");
    for (const char *next : {"C", "D", "E"}) {
        Autosave(4, next);
    }
    Check(Places(6) == "xE xD xC xB saxA .", "... still there while its place is kept");
    Autosave(4, "F");
    Check(Places(6) == "xF xE xD xC xB .", "... and gone with it, both at once");

    // Played without our DLL: the game wrote _1 and _2 (Emperor's two halves of the year), later than ours.
    WriteFile(one, "h");
    WriteFile(P("autosave_2.sav"), "g");
    Autosave(4, "G");
    Check(Places(6) == "xG shxF sgxE xD xC .", "saves the game wrote without us: all kept, each in its place");
    Autosave(4, "H");
    Check(Places(6) == "xH xG shxF sgxE xD .", "... and at the next one");

    // Only one of the two in a place, the other format above and below.
    ClearFolder();
    WriteFile(one, "e");
    WriteFile(P("autosave_2.svx"), "D");
    WriteFile(P("autosave_3.sav"), "c");
    WriteFile(P("autosave_4.svx"), "B");
    Autosave(4, "F");
    Check(Places(6) == "xF se xD sc xB .", "one format in each place: each moves up as it is");

    // Not written (a full disk), with pairs: once, then they stay; an export meanwhile moves nothing.
    ClearFolder();
    for (const char *next : {"A", "B", "C", "D", "E"}) {
        Autosave(4, next);
    }
    WriteFile(one, "e");
    for (int i = 0; i < 4; ++i) {
        Autosave(4, "", false);
    }
    Check(Places(6) == "sexE sexE xD xC xB .", "a pair, four autosaves not written: moved up once");
    WriteFile(P("autosave_2.sav"), "x");
    DeleteFileA(one.c_str());
    Autosave(4, "", false);
    Check(Places(6) == "xE sxxE xD xC xB .", "... a .sav beside the copy of a file that is kept: nothing moves");

    // One of the two cannot be copied (a folder of its name stands in for the full disk): not again and again.
    for (const char *ext : {".sav", ".svx"}) {
        ClearFolder();
        for (const char *next : {"A", "B", "C", "D", "E"}) {
            Autosave(4, next);
        }
        WriteFile(one, "e");
        as::RotateNumbered(one, 4, &why);
        const std::string stuck = P((std::string("autosave_2") + ext).c_str());
        DeleteFileA(stuck.c_str());
        CreateDirectoryA(stuck.c_str(), nullptr);
        bool failed = true;
        for (int i = 0; i < 4; ++i) {
            failed = as::RotateNumbered(one, 4, &why) == as::Rotated::Failed && failed;
        }
        RemoveDirectoryA(stuck.c_str());
        Check(failed && Places(6) == (ext[2] == 'a' ? "sexE xE xD xC xB ." : "sexE se xD xC xB ."),
              "half of a pair not copied four times: no older one lost");
        Check(as::RotateNumbered(one, 4, &why) == as::Rotated::Kept && Places(6) == "sexE sexE xD xC xB .",
              "... then it can: beside its other half, nothing moves");
    }

    // One of the two has its copy, the other is new: the copy moves up, so both are copied again and stay together.
    for (const int keep : {1, 4}) {
        ClearFolder();
        WriteFile(P("autosave_1.svx"), "C");
        WriteFile(P("autosave_2.svx"), "C");
        WriteFile(P("autosave_2.sav"), "g");
        WriteFile(one, "p"); // the game's own, written while ours is off
        Autosave(keep, "D");
        Check(Places(4) == (keep == 1 ? "xD spxC . ." : "xD spxC sgxC ."), "one of a pair new: the copy holds both");
    }
    ClearFolder();
    WriteFile(one, "a");
    WriteFile(P("autosave_1.svx"), "B");
    WriteFile(P("autosave_2.sav"), "a");
    WriteFile(P("autosave_2.svx"), "A");
    Autosave(1, "C");
    Check(Places(3) == "xC saxB .", "... the same the other way round");

    // Its .sav cannot be read by anyone: the .svx has its copy all the same.
    ClearFolder();
    WriteFile(one, "a");
    WriteFile(P("autosave_1.svx"), "A");
    const HANDLE taken = CreateFileA(one.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    const bool half = as::RotateNumbered(one, 4, &why) == as::Rotated::Failed;
    CloseHandle(taken);
    Check(half && Places(3) == "saxA xA .", "the .sav cannot be copied: the .svx is, and it says Failed");
    // The same with an older .sav in the next place, one autosave after another: no new city may go without its copy.
    for (const bool ours : {true, false}) { // which of the two the others go on writing
        ClearFolder();
        const std::string stuck = ours ? one : P("autosave_1.svx"), goes = ours ? P("autosave_1.svx") : one;
        WriteFile(stuck, "a");
        WriteFile(ours ? P("autosave_2.sav") : P("autosave_2.svx"), "g");
        const HANDLE held = CreateFileA(stuck.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        bool failed = true;
        for (const char *next : {"A", "B", "C", "D"}) {
            if (There(goes)) {
                failed = failed && as::RotateNumbered(one, 4, &why) == as::Rotated::Failed;
            }
            WriteFile(goes, next);
        }
        const bool still = as::RotateNumbered(one, 4, &why) == as::Rotated::Failed; // D's copy
        const bool again = as::RotateNumbered(one, 4, &why) == as::Rotated::Failed; // not written: nothing moves
        CloseHandle(held);
        Check(failed && still && again && Places(6) == (ours ? "saxD xD xC xB xA ." : "sDxa sD sC sB sA ."),
              ours ? "a .sav that cannot be read and has an older one after it: every new .svx has its copy"
                   : "... a .svx, with the game writing the .sav: the same");
    }

    // Stopped between the two renames of a pair, and on from there.
    ClearFolder();
    for (const char *next : {"A", "B", "C", "D"}) {
        Autosave(4, next);
    }
    WriteFile(P("autosave_5.sav"), "a"); // number 4's .sav, its .svx (A) still there
    Autosave(4, "E");
    Autosave(4, "F");
    Check(Places(6) == "xF xE xD xC xB .", "stopped between the two of a pair: the numbers go on, no newer one lost");

    // The .svx of a pair cannot be moved: its .sav goes back to it, and the next times delete nothing more.
    ClearFolder();
    for (const char *next : {"A", "B", "C", "D", "E"}) {
        Autosave(4, next);
    }
    WriteFile(P("autosave_3.sav"), "c");
    const HANDLE other = CreateFileA(P("autosave_3.svx").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                     OPEN_EXISTING, 0, nullptr);
    as::Rotated r = as::Rotated::Kept;
    for (int i = 0; i < 3; ++i) {
        r = as::RotateNumbered(one, 4, &why);
    }
    CloseHandle(other);
    Check(r == as::Rotated::Failed && why.find("autosave_3.svx") != std::string::npos &&
              Places(6) == "xE xD scxC . xB .",
          "half of a pair cannot be moved: the two stay together, only the oldest is gone");

    // Fewer to keep: both of a place go.
    ClearFolder();
    for (const char *next : {"A", "B", "C", "D", "E"}) {
        Autosave(4, next);
        WriteFile(one, next);
    }
    Autosave(2, "F");
    Check(Places(6) == "xF sExE sDxD . . .", "keep lowered: both formats past it deleted");

    // What may be deleted for good beside the new save: only what has a copy.
    ClearFolder();
    WriteFile(one, "A");
    Check(!as::MayGo(one), "a .sav without a copy: not to be deleted for good");
    WriteFile(P("autosave_2.svx"), "A");
    Check(!as::MayGo(one), "... nor with one in the other format only");
    WriteFile(P("autosave_2.sav"), "B");
    Check(!as::MayGo(one), "... nor with another city there");
    WriteFile(P("autosave_2.sav"), "A");
    Check(as::MayGo(one), "... with its copy: it may go");
    const HANDLE reader = CreateFileA(P("autosave_2.sav").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    Check(!as::MayGo(one), "... a copy that cannot be read: not");
    CloseHandle(reader);
    WriteFile(P("autosave_1.svx"), "C");
    Check(!as::MayGo(P("autosave_1.svx")), "a .svx (the .sav is the new one): not with another .svx there");
    WriteFile(P("autosave_2.svx"), "C");
    Check(as::MayGo(P("autosave_1.svx")), "... with its copy: it may go");
    const std::string replay = P("autosave_replay.sav");
    WriteFile(replay, "R");
    Check(!as::MayGo(replay), "the start of a mission without a copy: not");
    WriteFile(P("autosave_replay-old1.sav"), "R");
    Check(as::MayGo(replay), "... with one: it may go");
}

// Autosaves that cannot be written (a full disk): the older ones make room once, for the save that is due, and then
// stay until a save has been written.
void TestRotateUnwritten()
{
    std::string why;
    const std::string one = P("autosave_1.sav");
    FiveNumbered();
    for (int i = 0; i < 4; ++i) {
        as::RotateNumbered(one, 4, &why);
    }
    Check(Numbered(6) == "EEDCB.", "four autosaves in a row not written: only the oldest is gone, as after one");
    WriteFile(one, "F");
    Check(Numbered(6) == "FEDCB.", "... the next one written: the newest five, none twice");
    as::RotateNumbered(one, 4, &why);
    WriteFile(one, "G");
    Check(Numbered(6) == "GFEDC.", "... and on as before");

    // The copy of the newest cannot be made either (a folder of its name stands in for the full disk).
    FiveNumbered();
    DeleteFileA(P("autosave_2.sav").c_str());
    CreateDirectoryA(P("autosave_2.sav").c_str(), nullptr);
    bool failed = true;
    for (int i = 0; i < 4; ++i) {
        failed = as::RotateNumbered(one, 4, &why) == as::Rotated::Failed && failed;
    }
    RemoveDirectoryA(P("autosave_2.sav").c_str());
    Check(failed && Numbered(6) == "E.CBA.", "the copy fails four times: said each time, no older one lost");
    as::RotateNumbered(one, 4, &why);
    WriteFile(one, "F");
    Check(Numbered(6) == "FECBA.", "... then it can: into the free place, the others stay where they are");

    // A free place further up (stopped between two renames): only what is before it moves.
    FiveNumbered();
    DeleteFileA(P("autosave_4.sav").c_str());
    as::RotateNumbered(one, 4, &why);
    Check(Numbered(6) == "EEDCA.", "a place free in the middle: those before it move up, the oldest stays");
    FiveNumbered();
    DeleteFileA(P("autosave_3.sav").c_str());
    Check(as::RotateNumbered(one, 4, &why) == as::Rotated::Kept && Numbered(6) == "EEDBA.",
          "... with two above it: both stay");

    // The start of a mission, and our own format.
    ClearFolder();
    const std::string replay = P("autosave_replay.sav");
    WriteFile(P("autosave_replay.svx"), "C");
    WriteFile(P("autosave_replay-old1.svx"), "B");
    WriteFile(P("autosave_replay-old2.sav"), "A");
    for (int i = 0; i < 4; ++i) {
        as::Rotate(replay, 3, &why);
    }
    Check(ReadFile(P("autosave_replay.svx")) == "C" && ReadFile(P("autosave_replay-old1.svx")) == "C" &&
              ReadFile(P("autosave_replay-old2.svx")) == "B" && ReadFile(P("autosave_replay-old3.sav")) == "A" &&
              CountFiles() == 4,
          "the start of a mission, .svx and an older .sav: moved up once in four");

    // Alike in length only, or in one format only: a save was written since.
    ClearFolder();
    WriteFile(one, "AB");
    WriteFile(P("autosave_2.sav"), "AC");
    as::RotateNumbered(one, 4, &why);
    Check(ReadFile(P("autosave_3.sav")) == "AC" && ReadFile(P("autosave_2.sav")) == "AB",
          "the same length, other bytes: a new save, moved up");
    for (const std::string &copy : {std::string("ABC"), std::string("A")}) { // longer, shorter
        ClearFolder();
        WriteFile(one, "AB");
        WriteFile(P("autosave_2.sav"), copy);
        as::RotateNumbered(one, 4, &why);
        Check(ReadFile(P("autosave_3.sav")) == copy && ReadFile(P("autosave_2.sav")) == "AB",
              "another length, the same as far as they go: a new save, moved up");
    }
    ClearFolder();
    const std::string large(200000, 'x');
    WriteFile(one, large + "A");
    WriteFile(P("autosave_2.sav"), large + "B");
    as::RotateNumbered(one, 4, &why);
    Check(ReadFile(P("autosave_3.sav")) == large + "B" && ReadFile(P("autosave_2.sav")) == large + "A",
          "large files, only the last byte differs: a new save, moved up");
    as::RotateNumbered(one, 4, &why);
    Check(!There(P("autosave_4.sav")) && ReadFile(P("autosave_3.sav")) == large + "B", "... large files alike: they stay");

    // Another program has one of the two for itself. The newest: nothing is moved or deleted before it is known whether a
    // save was written. Its copy: it may still be moved; when it cannot be, that costs the oldest once.
    FiveNumbered();
    HANDLE other = CreateFileA(one.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    why.clear();
    as::Rotated r = as::RotateNumbered(one, 4, &why);
    CloseHandle(other);
    Check(r == as::Rotated::Failed && why.find("autosave_1.sav") != std::string::npos && Numbered(6) == "EDCBA.",
          "the newest cannot be read: Failed with its name, nothing changed");
    FiveNumbered();
    other = CreateFileA(P("autosave_2.sav").c_str(), GENERIC_READ, FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    r = as::RotateNumbered(one, 4, &why);
    CloseHandle(other);
    Check(r == as::Rotated::Kept && Numbered(6) == "EEDCB.", "the copy cannot be read but moved: moved up like the others");
    FiveNumbered();
    other = CreateFileA(P("autosave_2.sav").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    why.clear();
    for (int i = 0; i < 3; ++i) {
        r = as::RotateNumbered(one, 4, &why);
    }
    CloseHandle(other);
    Check(r == as::Rotated::Failed && why.find("autosave_2.sav") != std::string::npos && Numbered(6) == "ED.CB.",
          "... nor moved, three times: Failed with its name, only the oldest is gone");
    ClearFolder();
    WriteFile(P("autosave_1.svx"), "A");
    WriteFile(P("autosave_2.sav"), "A");
    as::RotateNumbered(one, 4, &why);
    Check(ReadFile(P("autosave_2.svx")) == "A" && ReadFile(P("autosave_3.sav")) == "A" && !There(P("autosave_2.sav")),
          "the same bytes in the other format: moved up");

    TestPairs();

    // Fewer to keep, while the saves are not written: the ones past the number still go, the kept ones stay.
    FiveNumbered();
    as::RotateNumbered(one, 4, &why);
    as::RotateNumbered(one, 2, &why);
    Check(Numbered(6) == "EED...", "keep lowered while no save is written: only those past it deleted");
}

void TestRotate()
{
    ClearFolder();
    std::string why;
    const std::string path = P("autosave_history.sav");
    Check(as::Rotate(path, 2, &why) == as::Rotated::Nothing && CountFiles() == 0, "nothing to keep yet: nothing done");
    WriteFile(path, "A");
    Check(as::Rotate(path, 0, &why) == as::Rotated::Nothing && CountFiles() == 1, "keep 0: nothing done");
    Check(as::Rotate(path, 2, &why) == as::Rotated::Kept && ReadFile(P("autosave_history-old1.sav")) == "A" &&
              ReadFile(path) == "A",
          "keep 2: the file copied to -old1, the game's file still there");
    WriteFile(path, "B");
    as::Rotate(path, 2, &why);
    WriteFile(path, "C");
    as::Rotate(path, 2, &why);
    WriteFile(path, "D");
    Check(ReadFile(P("autosave_history-old1.sav")) == "C" && ReadFile(P("autosave_history-old2.sav")) == "B" &&
              !There(P("autosave_history-old3.sav")) && CountFiles() == 3,
          "keep 2 after three saves: -old1 the newest, -old2 the one before, the oldest deleted");
    for (int k = 0; k < 12; ++k) {
        as::Rotate(path, 10, &why);
        WriteFile(path, std::string(1, static_cast<char>('E' + k)));
    }
    Check(ReadFile(P("autosave_history-old1.sav")) == "O" && ReadFile(P("autosave_history-old10.sav")) == "F" &&
              !There(P("autosave_history-old11.sav")) && CountFiles() == 11,
          "keep 10: ten copies in order, none past");
    as::Rotate(path, 1, &why);
    Check(ReadFile(P("autosave_history-old1.sav")) == "P" && CountFiles() == 2,
          "keep lowered to 1: the copies past it deleted");
    // The game wrote the larger format this time: the name is kept once.
    DeleteFileA(path.c_str());
    WriteFile(P("autosave_history.svx"), "X");
    as::Rotate(path, 3, &why);
    Check(ReadFile(P("autosave_history-old1.svx")) == "X" && !There(P("autosave_history-old1.sav")) &&
              ReadFile(P("autosave_history-old2.sav")) == "P",
          ".svx: copied as .svx, the .sav copy moved up (one file per name)");
    DeleteFileA(P("autosave_history.svx").c_str());
    WriteFile(path, "Y");
    as::Rotate(path, 3, &why);
    Check(ReadFile(P("autosave_history-old1.sav")) == "Y" && ReadFile(P("autosave_history-old2.svx")) == "X" &&
              ReadFile(P("autosave_history-old3.sav")) == "P" && !There(P("autosave_history-old2.sav")),
          "back to .sav: each copy keeps its own extension as it moves up");
    // A copy that cannot be deleted (open without sharing): the rest is left as it is.
    HANDLE locked = CreateFileA(P("autosave_history-old3.sav").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    WriteFile(path, "Z");
    const as::Rotated r = as::Rotate(path, 3, &why);
    CloseHandle(locked);
    Check(r == as::Rotated::Failed && why.find("autosave_history-old3.sav") != std::string::npos &&
              ReadFile(path) == "Z" && ReadFile(P("autosave_history-old1.sav")) == "Y",
          "a copy that cannot be deleted: Failed with its name, nothing else changed");
    Check(as::Rotate(P("autosave_history"), 1, &why) == as::Rotated::Kept,
          "a name without an extension: both extensions looked at");

    // Another program has the newest file for a moment: it is copied all the same.
    ClearFolder();
    WriteFile(P("autosave_1.sav"), "N");
    for (const int ms : {200, 3000}) {
        const HANDLE h = CreateFileA(P("autosave_1.sav").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        std::atomic<bool> done{false};
        std::thread other([&] {
            for (const ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end && !done;) {
                Sleep(10);
            }
            CloseHandle(h);
        });
        const ULONGLONG from = GetTickCount64();
        const as::Rotated r = as::RotateNumbered(P("autosave_1.sav"), 2, &why);
        const ULONGLONG took = GetTickCount64() - from;
        done = true;
        other.join();
        if (ms == 200) {
            Check(h != INVALID_HANDLE_VALUE && r == as::Rotated::Kept && ReadFile(P("autosave_2.sav")) == "N",
                  "the newest file in use for a moment: waited for, and copied");
            WriteFile(P("autosave_1.sav"), "M");
        }
        else {
            Check(r == as::Rotated::Failed && took >= 400 && took < 1500, "... for long: given up after about half a second");
        }
    }

    // Numbered: _1 the newest, copies _2 .. _<keep + 1>.
    ClearFolder();
    const std::string one = P("autosave_1.sav");
    WriteFile(one, "A");
    for (const char *next : {"B", "C", "D"}) {
        as::RotateNumbered(one, 2, &why);
        WriteFile(one, next);
    }
    Check(ReadFile(one) == "D" && ReadFile(P("autosave_2.sav")) == "C" && ReadFile(P("autosave_3.sav")) == "B" &&
              !There(P("autosave_4.sav")) && CountFiles() == 3,
          "numbered, keep 2 after four saves: _1 the newest, _2, _3, the oldest deleted");
    as::RotateNumbered(one, 1, &why);
    Check(ReadFile(P("autosave_2.sav")) == "D" && !There(P("autosave_3.sav")) && CountFiles() == 2,
          "numbered, keep lowered to 1: the copies past it deleted");
    Check(as::RotateNumbered(P("autosave.sav"), 2, &why) == as::Rotated::Failed,
          "numbered: a name that does not end in _1 is refused");
    char name[32];
    struct {
        const char *in, *out;
    } const names[] = {{"autosave_2.sav", "autosave_1.sav"},
                       {"autosave_1.sav", "autosave_1.sav"},
                       {"autosave_history_2.sav", "autosave_history_1.sav"},
                       {"autosave_history.sav", "autosave_history_1.sav"},
                       {"autosave.sav", "autosave_1.sav"},
                       {"autosave_history.svx", "autosave_history_1.svx"},
                       {"autosave", "autosave_1"},
                       {"save2.sav", "save2_1.sav"}};
    bool all = true;
    for (const auto &n : names) {
        all = all && as::NumberedName(n.in, name, sizeof(name)) && std::strcmp(name, n.out) == 0;
    }
    Check(all, "the numbered name: the game's number dropped, _1 before the extension");
    Check(!as::NumberedName("autosave_history_extra_long_name.sav", name, 20) && !as::NumberedName("_2.sav", name, 32),
          "the numbered name: too long or empty refused");
}

void TestCompressor()
{
    struct Case {
        const char *name;
        std::vector<unsigned char> data;
    };
    std::vector<Case> cases;
    cases.push_back({"a city-like block of 100,000 bytes", CityBlock(100000, 7)});
    cases.push_back({"a city-like block of 600,000 bytes", CityBlock(600000, 8)});
    cases.push_back({"zeros, 1,200,000 bytes", std::vector<unsigned char>(1200000, 0)});
    cases.push_back({"noise, 20,000 bytes", Noise(20000, 3)});
    cases.push_back({"one byte", std::vector<unsigned char>(1, 0x41)});
    std::vector<unsigned char> text;
    for (int i = 0; i < 5000; ++i) {
        const char *w = i % 3 ? "the city of Athens " : "a road to Sparta, ";
        text.insert(text.end(), w, w + std::strlen(w));
    }
    cases.push_back({"repeated words", text});
    // Long runs with a period just under and over 256, and over 4,096: the distance limits are reached.
    std::vector<unsigned char> periods = Noise(250, 11);
    for (int i = 0; i < 400; ++i) {
        const std::vector<unsigned char> n = Noise(i % 2 ? 257 : 4100, 13 + i % 5);
        periods.insert(periods.end(), n.begin(), n.end());
    }
    cases.push_back({"blocks repeating 257 and 4,100 bytes back", periods});
    for (const Case &c : cases) {
        g_copies = g_badCopies = 0;
        const int n = static_cast<int>(c.data.size());
        std::vector<unsigned char> out(static_cast<size_t>(n) / 8 * 9 + 1024), back(static_cast<size_t>(n));
        int length = static_cast<int>(out.size());
        const bool ok = zip_compress_fast(c.data.data(), n, out.data(), &length, 16) != 0;
        int got = n;
        const bool same = ok && zip_decompress(out.data(), length, back.data(), &got) && got == n &&
                          std::memcmp(back.data(), c.data.data(), static_cast<size_t>(n)) == 0;
        // The game's search for comparison, only on the small cases (it takes seconds on long runs of one byte).
        int slow = -1;
        if (n <= 100000) {
            slow = static_cast<int>(out.size());
            std::vector<unsigned char> slowOut(out.size());
            zip_compress(c.data.data(), n, slowOut.data(), &slow);
        }
        char what[160];
        std::snprintf(what, sizeof(what), "%s: %d -> %d bytes (the game's search: %d), read back, %d copies %s", c.name,
                      n, length, slow, g_copies, g_badCopies ? "with codes the game never writes" : "all allowed");
        Check(ok && same && g_badCopies == 0, what);
    }
    Check(g_maxOffset >= 3000 && g_maxLength == 516, "far distances and the longest copy were used");
    std::vector<unsigned char> data = CityBlock(50000, 9), out(100);
    int length = 100;
    Check(!zip_compress_fast(data.data(), 50000, out.data(), &length, 16), "an output with no room: fails");
    unsigned char o[64];
    int ol = 64;
    Check(!as::FastImplode(data.data(), 50000, o, &ol) && ol == 64, "FastImplode with no room: false, length kept");
    std::vector<unsigned char> big(60000);
    int bl = 60000;
    Check(as::FastImplode(data.data(), 50000, big.data(), &bl) && bl > 0 && bl < 50000,
          "FastImplode: smaller, checked by unpacking it again");
}

void TestBlocks()
{
    g_emperor = false;
    const as::Layout l = ZeusLayout(&g_zeusFeature, &ZeusFolder);
    g_layout = &l;
    std::vector<unsigned char> d = CityBlock(100000, 5);
    g_originalBlocks = 0;
    g_files[2].clear();
    as::Block(l, 2, d.data(), 100000, 0x124f80, &FakeBlockOriginal, &FakeWrite);
    Check(g_originalBlocks == 1, "outside an autosave: the game's own block writer");
    g_blockData[0] = CityBlock(400000, 1);
    g_blockData[1] = Noise(30000, 2);
    g_blockData[2] = std::vector<unsigned char>(1, 7);
    ClearFolder();
    Set(0, "6");
    Set(1, "3");
    g_mem = Memory{};
    g_mem.request = 0;
    g_originalBlocks = 0;
    as::AfterTick(l, &FakeAfterTick);
    size_t at = 0;
    std::vector<unsigned char> back;
    bool ok = true;
    for (int k = 0; k < 3; ++k) {
        ok = ok && ReadBlock(g_files[1], &at, static_cast<int>(g_blockData[k].size()), &back) && back == g_blockData[k];
    }
    uint32_t first;
    std::memcpy(&first, g_files[1].data(), 4);
    uint32_t second;
    std::memcpy(&second, g_files[1].data() + 4 + first, 4);
    Check(ok && at == g_files[1].size() && g_originalBlocks == 0 && first < 400000 && second == 0x80000000u,
          "an autosave: compressed blocks read back as the game reads them; noise and 1 byte stored");
    Check(!as::Autosaving(), "after the game's sim_after_tick: not autosaving");
    g_originalBlocks = 0;
    std::vector<unsigned char> huge(0x124f81, 1);
    g_blockData[2] = huge;
    g_mem.request = 0;
    as::AfterTick(l, &FakeAfterTick);
    Check(g_originalBlocks == 1, "a block larger than the game's limit: the game's own (it writes nothing)");
    g_blockData[2] = std::vector<unsigned char>(1, 7);
    Check(LogContains("zeus: autosave: test_autosave_files\\autosave_replay.sav written in") &&
              LogContains("blocks compressed fast in"),
          "log: the autosave's line with the compression");
}

void TestZeusEndToEnd()
{
    g_emperor = false;
    const as::Layout l = ZeusLayout(&g_zeusFeature, &ZeusFolder);
    g_layout = &l;
    ClearFolder();
    Set(0, "1");
    Set(1, "3");
    g_mem = Memory{};
    g_mem.request = 0;
    g_mem.month = 4;
    g_mem.year = 10;
    g_saved = 0;
    as::AfterTick(l, &FakeAfterTick); // the start of a mission
    g_mem.request = 0;
    as::AfterTick(l, &FakeAfterTick); // replay mission: again
    Check(ReadFile(P("autosave_replay.sav")) == "save 2" && ReadFile(P("autosave_replay-old1.sav")) == "save 1",
          "zeus: a new mission keeps the last one's replay as -old1");
    // Months go by at interval 1: one autosave per month.
    int before = g_saved;
    for (int i = 0; i < 4; ++i) {
        g_mem.month = (g_mem.month + 1) % 12;
        for (int t = 0; t < 3; ++t) {
            as::AfterTick(l, &FakeAfterTick);
        }
    }
    Check(g_saved - before == 4 && ReadFile(P("autosave_history_1.sav")) == "save 6" &&
              ReadFile(P("autosave_history_2.sav")) == "save 5" && ReadFile(P("autosave_history_3.sav")) == "save 4" &&
              !There(P("autosave_history_4.sav")) && !There(P("autosave_history.sav")) &&
              !There(P("autosave_history-old1.sav")),
          "zeus: interval 1: each month saved as _1 (the newest), 2 older copies _2 and _3");
    Check(g_selected && std::strcmp(g_selected, "autosave_history_1.sav") == 0,
          "zeus: the game's selected text is the numbered name (the file it records as its last save)");
    Check(LogContains("test_autosave_files\\autosave_history_1.sav written in"), "log: the numbered name");
    // The Autosave option off: the month is due but nothing is written; on again, the next one is.
    g_mem.autosaveOff = 1;
    before = g_saved;
    g_mem.month = (g_mem.month + 1) % 12;
    as::AfterTick(l, &FakeAfterTick);
    Check(g_saved == before && g_mem.request == 2, "zeus: the Autosave option off: nothing saved (request left at 2)");
    g_mem.autosaveOff = 0;
    // A load of a city ten months on: only recorded.
    g_mem.request = 1;
    g_mem.month = (g_mem.month + 10) % 12;
    as::AfterTick(l, &FakeAfterTick);
    Check(g_saved == before, "zeus: a load (the month jumps): nothing saved");
    // The editor.
    g_mem.editor = 1;
    g_mem.month = (g_mem.month + 1) % 12;
    as::AfterTick(l, &FakeAfterTick);
    Check(g_saved == before, "zeus: the map editor: nothing saved");
    g_mem.editor = 0;
    // Another kind of game: autosave.sav.
    g_mem.kind = 2;
    g_mem.month = (g_mem.month + 1) % 12;
    as::AfterTick(l, &FakeAfterTick);
    Check(g_lastSaved == "autosave_1.sav", "zeus: another kind of game: autosave.sav numbered, autosave_1.sav");
    g_mem.request = 0;
    as::AfterTick(l, &FakeAfterTick);
    Check(g_lastSaved == "autosave_1.sav" && ReadFile(P("autosave_2.sav")) == "save 7",
          "zeus: another kind, the start of a mission: numbered too (no replay file there)");
    g_mem.kind = 1;
    // The game does not ask through the text select: it writes by its own name, and the log says so.
    g_selectSkipped = true;
    g_mem.month = (g_mem.month + 1) % 12;
    as::AfterTick(l, &FakeAfterTick);
    g_selectSkipped = false;
    Check(g_lastSaved == "autosave_history.sav" && LogContains("did not take the numbered name"),
          "zeus: the name not taken: the game's own name, logged");
    // A count below 2 or above 10 is read as the nearest one.
    Set(1, "0");
    Check(as::Now().keep == 1, "the count: 0 is read as 2 (one older copy)");
    Set(1, "11");
    Check(as::Now().keep == 9, "the count: 11 is read as 10 (nine older copies)");
    // No older copies (only an automatic run can ask): the game's own names, no copies.
    core::diag::autorun::g_automatic = true;
    SetEnvironmentVariableW(as::kRunVariable, L"1,0,fast");
    as::Attach(l, true, nullptr);
    g_mem.month = (g_mem.month + 1) % 12;
    as::AfterTick(l, &FakeAfterTick);
    Check(g_lastSaved == "autosave_history.sav" && !There(P("autosave_history-old1.sav")),
          "zeus: an automatic run with no older copies: the game's own name");
    SetEnvironmentVariableW(as::kRunVariable, nullptr);
    core::diag::autorun::g_automatic = false;
    as::Attach(l, true, nullptr);
    Set(1, "3");
    Check(LogContains("zeus: autosave: interval 1, keep 2, compression fast (the settings)"),
          "log: the state when a setting changes");
}

void TestEmperorEndToEnd()
{
    g_emperor = true;
    static const as::Layout l = EmperorLayout(); // Attach keeps it
    g_layout = &l;
    as::Attach(l, true, nullptr);
    ClearFolder();
    Set(0, "6");
    Set(1, "2");
    g_mem = Memory{};
    g_mem.month = 11;
    g_mem.year = 5;
    g_saved = 0;
    as::AfterTick(l, &FakeAfterTick);
    // A year at interval 6: the game's own months 1 and 7, named by the half of the year.
    for (int i = 0; i < 12; ++i) {
        g_mem.month = (g_mem.month + 1) % 12;
        if (g_mem.month == 1) {
            ++g_mem.year;
        }
        if (g_mem.month == 1 || g_mem.month == 7) {
            g_mem.request = 2;
        }
        as::AfterTick(l, &FakeAfterTick);
    }
    Check(g_saved == 2 && ReadFile(P("autosave_history_1.sav")) == "save 2" &&
              ReadFile(P("autosave_history_2.sav")) == "save 1" && CountFiles() == 2,
          "emperor: interval 6: months 1 and 7, both as history_1 (the newest), the one before as _2");
    Set(0, "3");
    for (int i = 0; i < 12; ++i) {
        g_mem.month = (g_mem.month + 1) % 12;
        if (g_mem.month == 1) {
            ++g_mem.year;
        }
        if (g_mem.month == 1 || g_mem.month == 7) {
            g_mem.request = 2;
        }
        as::AfterTick(l, &FakeAfterTick);
    }
    Check(g_saved == 6 && ReadFile(P("autosave_history_1.sav")) == "save 6" &&
              ReadFile(P("autosave_history_2.sav")) == "save 5" && !There(P("autosave_history_3.sav")) &&
              CountFiles() == 2,
          "emperor: interval 3: months 1, 4, 7 and 10; keep 1: _1 and _2 only");
    // Another kind of game: autosave_1 / _2 by the half of the year in the game, numbered here.
    Set(0, "1");
    g_mem.kind = 2;
    g_mem.month = 7;
    g_mem.request = 2;
    as::AfterTick(l, &FakeAfterTick);
    g_mem.month = 8;
    g_mem.request = 2;
    as::AfterTick(l, &FakeAfterTick);
    Check(ReadFile(P("autosave_1.sav")) == "save 8" && ReadFile(P("autosave_2.sav")) == "save 7" &&
              g_lastSaved == "autosave_1.sav",
          "emperor: another kind, second half of the year: autosave_1 the newest, _2 the one before");
    // No older copies (an automatic run): the game's own names by the half of the year again.
    core::diag::autorun::g_automatic = true;
    SetEnvironmentVariableW(as::kRunVariable, L"1,0,original");
    as::Attach(l, true, nullptr);
    g_mem.month = 9;
    g_mem.request = 2;
    as::AfterTick(l, &FakeAfterTick);
    Check(g_lastSaved == "autosave_2.sav" && ReadFile(P("autosave_2.sav")) == "save 9",
          "emperor: no older copies: the game's own name (autosave_2 in the second half)");
    SetEnvironmentVariableW(as::kRunVariable, nullptr);
    core::diag::autorun::g_automatic = false;
    as::Attach(l, true, nullptr);
    Set(1, "2");
    g_mem.kind = 1;
    g_mem.request = 0;
    as::AfterTick(l, &FakeAfterTick);
    g_mem.request = 0;
    as::AfterTick(l, &FakeAfterTick);
    Check(ReadFile(P("autosave_replay.sav")) == "save 11" && ReadFile(P("autosave_replay-old1.sav")) == "save 10" &&
              g_lastSaved == "autosave_replay.sav",
          "emperor: the campaign's start of a mission: the replay file keeps its name, -old1");
    g_saved = 6;
    g_mem.multiplayer = 1;
    g_mem.request = 0;
    as::AfterTick(l, &FakeAfterTick);
    Check(g_saved == 6 && g_mem.request == 1, "emperor: multiplayer: nothing saved, the game's request 1");
    g_mem.multiplayer = 0;
    Check(LogContains("emperor: autosave: interval 6, keep 2, compression original (the settings)") ||
              LogContains("emperor: autosave: interval 6, keep 1, compression original (the settings)"),
          "log: Emperor keeps its own compression");
}

void TestAutomatic()
{
    g_emperor = false;
    static const as::Layout l = ZeusLayout(&g_zeusFeature, &ZeusFolder);
    Set(0, "1");
    Set(1, "6");
    core::diag::autorun::g_automatic = true;
    SetEnvironmentVariableW(as::kRunVariable, nullptr);
    as::Attach(l, true, nullptr);
    as::Effective e = as::Now();
    Check(e.interval == 6 && e.keep == 0 && !e.fast, "an automatic run: the original game, whatever the settings say");
    Check(LogContains("zeus: autosave: interval 6, keep 0, compression original (an automatic run: always original "
                      "unless the run asks)"),
          "log: an automatic run's state");
    ClearFolder();
    WriteFile(P("autosave_1.sav"), "A");
    Check(as::MayGo(P("autosave_1.sav")), "... no copies are kept in it: a .sav of the name may go, as in the original");
    // Padded as the test runner pads it: the whole "NAME=value" string 400 characters long.
    std::wstring padded = L"1,2,fast";
    padded.resize(400 - std::wcslen(as::kRunVariable) - 1, L' ');
    SetEnvironmentVariableW(as::kRunVariable, padded.c_str());
    as::Attach(l, true, nullptr);
    e = as::Now();
    Check(e.interval == 1 && e.keep == 2 && e.fast, "an automatic run that asks (padded to 400): what it asks for");
    SetEnvironmentVariableW(as::kRunVariable, L"4,2,fast");
    as::Attach(l, true, nullptr);
    e = as::Now();
    Check(e.interval == 6 && e.keep == 0 && !e.fast && LogContains("is not <interval>,<keep>,<fast|original>: ignored"),
          "an automatic run asking for an interval that does not exist: ignored, logged");
    SetEnvironmentVariableW(as::kRunVariable, nullptr);
    core::diag::autorun::g_automatic = false;
    as::Attach(l, true, nullptr);
    e = as::Now();
    Check(e.interval == 1 && e.keep == 5 && e.fast, "a player's start: the settings");
    core::settings::g_unread = true; // the player's own number is not known: the default must not delete older ones
    core::settings::g_apply[1](1, "5", true);
    Check(as::Now().keep == 9, "the settings file could not be read: as many as can be asked for are kept");
    Set(1, "3");
    Check(as::Now().keep == 2, "... until the player chooses");
    core::settings::g_unread = false;
    core::settings::g_apply[1](1, "5", true);
    Check(as::Now().keep == 4, "the settings file was read: its number");
    Set(1, "6");
}

void TestFault()
{
    g_emperor = false;
    static const as::Layout l = ZeusLayout(&g_faultFeature, &BadFolder);
    g_layout = &l;
    ClearFolder();
    g_mem = Memory{};
    g_mem.request = 0;
    g_saved = 0;
    as::AfterTick(l, &FakeAfterTick);
    Check(!core::diag::Enabled(g_faultFeature) && g_saved == 1 && ReadFile(P("autosave_replay.sav")) == "save 1",
          "a fault: the feature off, the game's own autosave still written");
    Check(LogContains("back to the game's own autosave after an error"), "log: the fallback");
    g_originalBlocks = 0;
    g_mem.request = 0;
    as::AfterTick(l, &FakeAfterTick);
    Check(g_saved == 2 && g_originalBlocks == 3, "after the fault: the game's own (its blocks too)");
}

// The blocks of a save as an autosave would write them (a bundle of the bench tool's extract script).
void TestBundle(const char *path)
{
    FILE *f = std::fopen(path, "rb");
    if (!f) {
        Check(false, path);
        return;
    }
    uint32_t n = 0;
    std::fread(&n, 4, 1, f);
    long raw = 0, packed = 0, stored = 0;
    int blocks = 0, bad = 0;
    double ms = 0;
    LARGE_INTEGER q, t0, t1;
    QueryPerformanceFrequency(&q);
    std::vector<unsigned char> out, back;
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t h[3];
        if (std::fread(h, 4, 3, f) != 3) {
            ++bad;
            break;
        }
        std::vector<unsigned char> data(h[1]), orig(h[2]);
        std::fread(data.data(), 1, h[1], f);
        std::fread(orig.data(), 1, h[2], f);
        if (h[1] == 0) {
            continue;
        }
        out.assign(h[1], 0);
        int length = static_cast<int>(h[1]) - 1;
        QueryPerformanceCounter(&t0);
        g_badCopies = 0;
        const bool ok = as::FastImplode(data.data(), static_cast<int>(h[1]), out.data(), &length);
        QueryPerformanceCounter(&t1);
        ms += static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(q.QuadPart);
        ++blocks;
        raw += h[1];
        if (ok) {
            back.assign(h[1], 0);
            int got = static_cast<int>(h[1]);
            if (!zip_decompress(out.data(), length, back.data(), &got) || got != static_cast<int>(h[1]) ||
                back != data || g_badCopies) {
                ++bad;
            }
            packed += 4 + length;
        }
        else {
            stored += 4 + h[1];
        }
    }
    std::fclose(f);
    char what[260];
    std::snprintf(what, sizeof(what), "%s: %d blocks, %ld bytes: %ld compressed + %ld stored, %.1f ms (with the check)",
                  path, blocks, raw, packed, stored, ms);
    Check(bad == 0 && blocks > 0, what);
}

} // namespace

int main(int argc, char **argv)
{
    DeleteFileA("test_autosave.log");
    core_log_open(GetModuleHandleW(nullptr), "test_autosave.log");
    core::diag::InstallExceptionLog();
    as::RegisterSettings();
    Check(core::settings::g_apply[0] && core::settings::g_apply[1],
          "the two settings registered (gameplay.autosave_interval 6, autosave_count 2..10, 5)");
    core::settings::g_apply[0](0, "6", true);
    core::settings::g_apply[1](1, "3", true);
    {
        static const as::Layout l = ZeusLayout(&g_zeusFeature, &ZeusFolder);
        as::Attach(l, true, nullptr);
    }
    if (argc > 1) {
        for (int i = 1; i < argc; ++i) {
            TestBundle(argv[i]);
        }
    }
    else {
        TestPredict();
        TestInterval();
        TestRotate();
        TestRotateUnwritten();
        TestCompressor();
        TestBlocks();
        TestZeusEndToEnd();
        TestEmperorEndToEnd();
        TestAutomatic();
        TestFault();
        Check(LogContains("zeus: autosave: interval 6, keep 2, compression fast (the settings)"),
              "log: the state and its source");
    }
    std::printf("%s (%d failed)\n", g_failures ? "FAIL" : "PASS", g_failures);
    core_log_close();
    return g_failures ? 1 : 0;
}
