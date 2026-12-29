// Offline test of core/save/svx, core/save/svx_files and core/save/replace (no DLL, no game): the larger cities' save file built and read
// back; every kind of damage refused; packing; writing through a temporary file with each step made to fail (the old
// file stays as it was, no temporary file is left); the .bak copy; removing the other file for good. Makes and removes
// test_svx_tmp\. The Recycle Bin is not used. Also which of two files of a name is read, our files in a folder,
// and the game's own save found inside a file of ours, with what must be refused.
#include "core/log.h"
#include "core/save/replace.h"
#include "core/save/svx.h"
#include "core/save/svx_files.h"
#include "core/save/file_names.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace svx = core::save::svx;
namespace rp = core::save::replace;
namespace files = core::save::svx_files;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-76s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) ++g_failures;
}

const char kMark[] = "PERICLES";

std::vector<unsigned char> Bytes(size_t n, unsigned seed)
{
    std::vector<unsigned char> v(n);
    unsigned x = seed;
    for (size_t i = 0; i < n; ++i) {
        x = x * 1103515245u + 12345u;
        v[i] = static_cast<unsigned char>(x >> 16);
    }
    return v;
}

std::vector<unsigned char> Sample(std::vector<svx::Section> *keep = nullptr)
{
    svx::Header h;
    h.flags = svx::kStaysLarge;
    h.limits[0] = 8000;
    h.limits[1] = 6000;
    h.limits[2] = 3000;
    h.highest[0] = 4100;
    std::vector<unsigned char> records(280 * 101, 0);
    records[5] = 7;
    records[280 * 100 + 3] = 9;
    const std::vector<unsigned char> blocks = Bytes(5000, 1);
    std::vector<svx::Section> s;
    s.push_back(svx::Pack(svx::Kind::Blocks, 0, 0, 0, blocks.data(), blocks.size(), nullptr));
    s.push_back(svx::Pack(svx::Kind::Records, 35, 280, 4000, records.data(), records.size(), &svx::Implode));
    s.push_back(svx::Pack(svx::Kind::Records, 28, 388, 2000, nullptr, 0, &svx::Implode));
    if (keep) {
        *keep = s;
    }
    return svx::Build(kMark, h, s);
}

void Format()
{
    std::vector<svx::Section> sections;
    const std::vector<unsigned char> f = Sample(&sections);
    Check(svx::IsOurs(f.data(), f.size(), kMark), "a built file is ours");
    unsigned char sav[16] = {0x41, 1, 0, 0};
    Check(!svx::IsOurs(sav, sizeof sav, kMark), "a save of version 321 is not");
    Check(f[0] == 0 && f[1] == 0 && f[2] == 0 && f[3] == 0, "the first DWORD is 0 (the game reads it as the version)");
    Check(sections[1].packing == svx::Packing::Implode, "mostly zero records are packed");
    Check(sections[0].packing == svx::Packing::Raw, "with no compressor: stored as they are");
    Check(sections[2].stored.empty() && sections[2].unpacked == 0, "an empty section stays empty");

    svx::File r;
    std::string why;
    Check(svx::Parse(f.data(), f.size(), kMark, &r, &why) == svx::Check::Ok, "the file reads back");
    Check(r.format == svx::kFormat && r.oldestReader == svx::kFormat, "... its format versions");
    Check(r.header.flags == svx::kStaysLarge && r.header.limits[1] == 6000 && r.header.highest[0] == 4100,
          "... its header");
    Check(r.sections.size() == 3 && r.sections[1].table == 35 && r.sections[1].first == 4000 &&
              r.sections[1].recordSize == 280,
          "... its sections' table");
    std::vector<unsigned char> u;
    Check(svx::Unpack(r.sections[1], &u, &why) && u.size() == 280 * 101 && u[5] == 7 && u[280 * 100 + 3] == 9,
          "... the packed records unpack as they were");
    Check(svx::Unpack(r.sections[0], &u, &why) && u == Bytes(5000, 1), "... the stored ones too");
    Check(svx::Unpack(r.sections[2], &u, &why) && u.empty(), "... and the empty one");

    // The header alone (a list of files): the start of the file and its size.
    svx::File hr;
    const size_t head = svx::kFixedHeader + svx::kSectionEntry * 3 + 4;
    Check(svx::ParseHeader(f.data(), head, f.size(), kMark, &hr, &why) == svx::Check::Ok && hr.sections.size() == 3 &&
              hr.sections[1].data == nullptr && hr.header.highest[0] == 4100,
          "the header alone reads with the file's size");
    Check(svx::ParseHeader(f.data(), head, f.size() - 1, kMark, &hr, &why) == svx::Check::Damaged,
          "... a file shorter than its sections: damaged");
    Check(svx::ParseHeader(f.data(), head - 1, f.size(), kMark, &hr, &why) == svx::Check::Damaged,
          "... not all of the header at hand: damaged");

    const std::vector<unsigned char> random = Bytes(3000, 7);
    const svx::Section p = svx::Pack(svx::Kind::Parent, 0, 0, 0, random.data(), random.size(), &svx::Implode);
    Check(p.packing == svx::Packing::Raw && p.stored == random, "data that does not get smaller is stored as it is");
}

void Damage()
{
    const std::vector<unsigned char> good = Sample();
    auto parse = [](const std::vector<unsigned char> &v) {
        std::string why;
        return svx::Parse(v.data(), v.size(), kMark, nullptr, &why);
    };
    std::vector<unsigned char> v = good;
    v.resize(v.size() - 1);
    Check(parse(v) == svx::Check::Damaged, "cut short by one byte: damaged");
    v = good;
    v.push_back(0);
    Check(parse(v) == svx::Check::Damaged, "one byte longer: damaged");
    v = good;
    v[v.size() - 10] ^= 1;
    Check(parse(v) == svx::Check::Damaged, "a byte of the last section changed: damaged");
    v = good;
    v[30] ^= 1;
    Check(parse(v) == svx::Check::Damaged, "a byte of the header changed: damaged");
    v = good;
    v.resize(40);
    Check(parse(v) == svx::Check::Damaged, "shorter than the header: damaged");
    v = good;
    v[4] = 'X';
    Check(parse(v) == svx::Check::NotOurs, "another mark: not ours");

    // A newer writer that an older reader may not read (its header CRC made right again).
    v = good;
    v[14] = static_cast<unsigned char>(svx::kFormat + 1);
    const uint32_t length = v[16] | v[17] << 8 | v[18] << 16 | static_cast<uint32_t>(v[19]) << 24;
    const uint32_t crc = svx::Crc32(v.data(), length - 4);
    for (int i = 0; i < 4; ++i) {
        v[length - 4 + i] = static_cast<unsigned char>(crc >> (8 * i));
    }
    Check(parse(v) == svx::Check::Newer, "needs a newer reader: refused as newer");
    v[14] = static_cast<unsigned char>(svx::kFormat);
    v[12] = static_cast<unsigned char>(svx::kFormat + 1);
    const uint32_t crc2 = svx::Crc32(v.data(), length - 4);
    for (int i = 0; i < 4; ++i) {
        v[length - 4 + i] = static_cast<unsigned char>(crc2 >> (8 * i));
    }
    Check(parse(v) == svx::Check::Ok, "written by a newer version that this one may read: read");

    // A packed section whose bytes are right by their CRC32 but do not unpack to its length.
    std::vector<svx::Section> s(1);
    s[0].kind = svx::Kind::Records;
    s[0].packing = svx::Packing::Implode;
    s[0].recordSize = 4;
    s[0].unpacked = 400;
    s[0].stored = Bytes(20, 3);
    const std::vector<unsigned char> bad = svx::Build(kMark, svx::Header{}, s);
    svx::File f;
    std::string why;
    std::vector<unsigned char> u;
    Check(svx::Parse(bad.data(), bad.size(), kMark, &f, &why) == svx::Check::Ok && !svx::Unpack(f.sections[0], &u, &why),
          "a packed section that does not unpack: refused when unpacked");
}

std::string g_dir;

void Put(const std::string &path, const std::vector<unsigned char> &bytes)
{
    HANDLE h = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD done = 0;
    WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &done, nullptr);
    CloseHandle(h);
}

std::vector<unsigned char> Get(const std::string &path)
{
    std::vector<unsigned char> v;
    std::string why;
    rp::Patience patience; // a virus scanner may look at a file just written
    rp::ReadAll(path, 1 << 26, &v, &why, &patience);
    return v;
}

void Files()
{
    g_dir = "test_svx_tmp\\";
    CreateDirectoryA(g_dir.c_str(), nullptr);
    const std::string path = g_dir + "city.svx";
    const std::vector<unsigned char> old = Bytes(1000, 11), now = Sample();
    std::string why;

    Check(rp::Write(path, now, false, &why) && Get(path) == now, "a new file is written");
    Check(!rp::Exists(path + ".tmp"), "... no temporary file is left");
    Put(path, old);
    for (rp::Step s : {rp::Step::Create, rp::Step::Write, rp::Step::Flush, rp::Step::ReadBack, rp::Step::Backup,
                       rp::Step::Replace}) {
        rp::SetFailForTest(s);
        why.clear();
        const bool ok = rp::Write(path, now, true, &why);
        const std::string what = std::string("step ") + rp::StepName(s) + " fails: the old file stays, no .tmp left";
        Check(!ok && Get(path) == old && !rp::Exists(path + ".tmp") && why.find(rp::StepName(s)) == 0, what.c_str());
        DeleteFileA((path + ".bak").c_str());
    }
    rp::SetFailForTest(rp::Step::None);
    Check(rp::Write(path, now, true, &why) && Get(path) == now && Get(path + ".bak") == old,
          "with a backup: the old file is kept as .bak, the new one in its place");
    const std::vector<unsigned char> third = Bytes(77, 5);
    Check(rp::Write(path, third, true, &why) && Get(path + ".bak") == now, "... the next backup replaces the older one");

    const std::string other = g_dir + "city.sav";
    Put(other, old);
    Check(rp::RemoveOther(other, false) == "deleted" && !rp::Exists(other), "the other file of a fixed name: deleted");
    Check(rp::RemoveOther(other, false) == "none", "... none there: nothing to do");

    std::vector<unsigned char> start;
    Check(rp::ReadStart(path, 12, &start) && start.size() == 12, "the start of a file");
    Check(!rp::ReadStart(g_dir + "missing.svx", 12, &start), "... of a missing one: false");

    for (const char *name : {"city.svx", "city.svx.bak"}) {
        DeleteFileA((g_dir + name).c_str());
    }
    RemoveDirectoryA(g_dir.c_str());
}

// Another program that has a file open for so long (share: what it lets others do with it).
class Other {
public:
    Other(const std::string &path, DWORD share, int ms)
        : h_(CreateFileA(path.c_str(), GENERIC_READ, share, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr)),
          t_([this, ms] {
              for (const ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end && !done_;) {
                  Sleep(10);
              }
              CloseHandle(h_);
          })
    {
    }
    ~Other()
    {
        done_ = true;
        t_.join();
    }
    HANDLE File() const { return h_; }

private:
    volatile bool done_ = false;
    HANDLE h_;
    std::thread t_;
};

// Files another program has open while a save is written.
void Waits()
{
    g_dir = "test_svx_tmp\\";
    CreateDirectoryA(g_dir.c_str(), nullptr);
    const std::string path = g_dir + "w.svc", tmp = path + ".tmp", bak = path + ".bak", bad = path + ".bad";
    const std::vector<unsigned char> old = Bytes(1000, 11), older = Bytes(500, 3), now = Sample();
    constexpr int kMoment = 300, kLong = 4000;
    std::string why;
    double took = 0;
    auto fresh = [&] {
        for (const std::string &p : {path, tmp, bak, bad}) {
            SetFileAttributesA(p.c_str(), FILE_ATTRIBUTE_NORMAL);
            DeleteFileA(p.c_str());
        }
        Put(path, old);
        Put(bak, older);
        why.clear();
    };
    auto write = [&](rp::Patience *patience = nullptr) {
        const double from = rp::Now();
        const bool ok = rp::Write(path, now, true, &why, nullptr, patience);
        took = rp::Now() - from;
        return ok;
    };
    auto waited = [&] { return took >= 900 && took < 2500; }; // about a second, and no more
    auto half = [&] { return took >= 450 && took < 900; };

    fresh();
    Check(write() && took < 200, "in use: nobody has it: not a moment is waited");
    const struct {
        const char *what;
        std::string file;
        DWORD share;
    } kHeld[] = {{"the file itself, only reading it", path, FILE_SHARE_READ | FILE_SHARE_WRITE},
                 {"the temporary file", tmp, 0},
                 {"the file itself, shared for reading", path, FILE_SHARE_READ},
                 {"the file itself, not shared", path, 0},
                 {"the .bak", bak, 0}};
    {
        fresh();
        const Other other(path, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, kMoment);
        Check(write() && Get(path) == now && Get(bak) == old, "in use for a moment: the file itself, shared for all: written");
    }
    for (const auto &held : kHeld) {
        fresh();
        const Other other(held.file, held.share, kMoment);
        const bool ok = write();
        Check(ok && Get(path) == now && Get(bak) == old && !rp::Exists(bad) && !rp::Exists(tmp) && took >= 200,
              (std::string("in use for a moment: ") + held.what + ": written, with its .bak").c_str());
    }
    for (int i = 0; i < 2; ++i) {
        fresh();
        const Other other(kHeld[i].file, kHeld[i].share, kLong);
        const bool ok = write();
        Check(!ok && Get(path) == old && waited(),
              (std::string("in use for long: ") + kHeld[i].what + ": given up after about a second, the old file stays").c_str());
    }
    {
        fresh();
        const Other other(bak, FILE_SHARE_READ, kLong);
        const bool ok = write();
        Check(ok && Get(path) == now && Get(bad) == old && Get(bak) == older && !rp::Exists(tmp) && half(),
              "in use for long: the .bak: the new file is written, the one before it is the .bad");
        fresh();
        const Other file(path, FILE_SHARE_READ | FILE_SHARE_WRITE, 750);
        Check(write() && Get(path) == now && Get(bad) == old,
              "... and the file itself for a moment longer: there is time left to wait for it");
        fresh();
        Put(bad, older);
        const Other second(bak, FILE_SHARE_READ, kLong), third(bad, FILE_SHARE_READ, kLong);
        Check(!write() && Get(path) == old && why.find("backup") == 0 && !rp::Exists(tmp),
              "... the .bad as well: nothing is written over the only copy");
    }
    {
        fresh();
        const Other other(bak, FILE_SHARE_READ | FILE_SHARE_WRITE, kLong);
        const HANDLE m = CreateFileMappingA(other.File(), nullptr, PAGE_READONLY, 0, 0, nullptr);
        const void *view = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
        Check(view && write() && Get(path) == now && Get(bad) == old && half(), "the .bak mapped by another program: as in use");
        UnmapViewOfFile(view);
        CloseHandle(m);
    }
    {
        fresh();
        Put(tmp, old);
        const Other other(tmp, FILE_SHARE_READ, kMoment);
        rp::Patience patience;
        rp::ClearAway(tmp, &patience);
        const bool ok = !rp::Exists(tmp) && patience.Waited() >= 200;
        const double before = patience.Waited();
        rp::ClearAway(tmp, &patience);
        Check(ok && patience.Waited() == before, "what an earlier save left, in use for a moment: deleted; none there: no wait");
    }
    fresh();
    SetFileAttributesA(path.c_str(), FILE_ATTRIBUTE_READONLY);
    Check(!write() && took < 200 && Get(path) == old && !rp::Exists(tmp), "a read-only file: the same error, but not a moment is waited");
    fresh();
    SetFileAttributesA(bak.c_str(), FILE_ATTRIBUTE_READONLY);
    Check(write() && took < 200 && Get(path) == now && Get(bad) == old, "a read-only .bak: the .bad at once");
    fresh();
    CreateDirectoryA(tmp.c_str(), nullptr);
    Check(!write() && took < 200 && Get(path) == old, "a folder in the way: not a moment is waited");
    RemoveDirectoryA(tmp.c_str());
    fresh();
    DeleteFileA(path.c_str());
    {
        const double from = rp::Now();
        Check(!rp::Write(g_dir + "none\\w.svc", now, false, &why) && rp::Now() - from < 200,
              "another error (no such folder): nothing is waited");
    }
    fresh();
    {
        const Other other(path, FILE_SHARE_READ | FILE_SHARE_WRITE, kLong);
        rp::Patience patience;
        const bool first = write(&patience);
        const bool ok = !first && waited();
        Check(ok && !write(&patience) && took < 200 && patience.Waited() >= 900,
              "one save's steps wait about a second together, not each");
    }
    {
        fresh();
        const Other other(path, 0, kMoment);
        std::vector<unsigned char> back;
        rp::Patience patience;
        const bool at_once = rp::ReadAll(path, 1 << 20, &back, &why);
        Check(!at_once && rp::ReadAll(path, 1 << 20, &back, &why, &patience) && back == old,
              "read while in use for a moment: with patience only");
    }
    fresh();
    for (const std::string &p : {path, tmp, bak, bad}) {
        DeleteFileA(p.c_str());
    }
    RemoveDirectoryA(g_dir.c_str());
}

// Sets the time a file was written: seconds and hundredths after a fixed one.
void SetTime(const std::string &path, int seconds, int hundredths)
{
    const uint64_t t = 133000000000000000ull + seconds * 10000000ull + hundredths * 100000ull;
    FILETIME f{static_cast<DWORD>(t), static_cast<DWORD>(t >> 32)};
    HANDLE h = CreateFileA(path.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    SetFileTime(h, nullptr, nullptr, &f);
    CloseHandle(h);
}

// Stand-ins for the game's own functions.
// The game's own functions: Windows' of the ANSI code page, which know nothing of a name that stands for a file.
int __cdecl GameExists(const char *path)
{
    return path && GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES ? 1 : 0;
}

std::string g_opened;

void *__cdecl GameOpen(const char *path, const char *)
{
    FILE *f = path ? std::fopen(path, "rb") : nullptr;
    if (!f) {
        return nullptr;
    }
    std::fclose(f);
    g_opened = path;
    return &g_opened;
}

void WhichFile()
{
    g_dir = "test_svx_tmp\\";
    CreateDirectoryA(g_dir.c_str(), nullptr);
    const files::Pair save(".sav", files::kSave), city(".dat", files::kLinkedCity);
    const std::string sav = g_dir + "a.sav", ours = g_dir + "a.svx", dat = g_dir + "a.dat", linked = g_dir + "a.svc";

    Check(files::OursName("x\\A.SAV", save) == "x\\A.svx" && files::OursName("x\\a.dat", save) == "x\\a.dat",
          "the name of ours: letter case ignored, another extension left");
    Check(files::Stem("a.sav", save) == "a" && files::Stem("a.SVX", save) == "a" && files::Stem("a.svc", save) == "a.svc",
          "the name without either extension");

    Check(files::Pick(sav, "", save) == sav, "neither is there: the game's name");
    Put(ours, Sample());
    Check(files::Pick(sav, "", save) == ours, "only ours is there: ours");
    Check(files::ExistsEither(sav.c_str(), &GameExists, save) == 1, "... the game's look finds it");
    Check(files::OpenEither(sav.c_str(), "rb", &GameOpen, save) && g_opened == ours, "... and opens it");
    Check(files::ExistsEither(sav.c_str(), &GameExists, city) == 0 &&
              !files::OpenEither(sav.c_str(), "rb", &GameOpen, city),
          "... not for the other kind of file");
    Check(files::ExistsEither(nullptr, &GameExists, save) == 0 && !files::OpenEither(nullptr, "rb", &GameOpen, save),
          "... no path: no file");
    Put(sav, Bytes(100, 3));
    SetTime(sav, 10, 90);
    SetTime(ours, 9, 0);
    Check(files::Pick(sav, "", save) == sav, "both, the game's newer: the game's");
    SetTime(ours, 10, 10);
    Check(files::Pick(sav, "", save) == ours, "both, of the same second (ours earlier within it): ours");
    SetTime(ours, 11, 0);
    Check(files::Pick(sav, "", save) == ours, "both, ours newer: ours");
    Check(files::Pick(sav, sav, save) == sav, "... the player chose the game's: the game's");
    SetTime(ours, 1, 0);
    Check(files::Pick(sav, g_dir + "A.svx", save) == g_dir + "A.svx", "ours older, but the player's choice: ours");
    Check(files::Pick(sav, g_dir + "b.svx", save) == sav, "... a choice of another name does not count");
    Check(files::OpenEither(sav.c_str(), "rb", &GameOpen, save) && g_opened == sav, "the game's own is opened first");
    {
        namespace fn = core::save::file_names;
        const std::wstring own = L"\u0e01\U0001f3db", at = fn::FromAnsi(g_dir) + own;
        const std::string name = g_dir + fn::StandIn(g_dir, own) + ".sav";
        Check(files::ExistsEither(name.c_str(), &GameExists, save) == 0 && !files::OpenEither(name.c_str(), "rb", &GameOpen, save),
              "a name that stands for a file: none there");
        for (const char *ext : {".sav", ".svx"}) {
            const std::string path = g_dir + files::Stem(name.substr(g_dir.size()), save) + ext;
            std::string why;
            rp::Write(path, Sample(), false, &why);
            const std::wstring real = at + fn::FromAnsi(ext);
            Check(GetFileAttributesW(real.c_str()) != INVALID_FILE_ATTRIBUTES && files::Pick(name, "", save) == path,
                  "... written: the file itself, and the one that is read");
            Check(files::ExistsEither(name.c_str(), &GameExists, save) == 1, "... the game's look finds it");
            Check(files::OpenEither(name.c_str(), "rb", &GameOpen, save) && g_opened == "NUL",
                  "... and opens no file, only to know that there is one");
            Check(files::ExistsEither(name.c_str(), &GameExists, city) == 0, "... not for the other kind of file");
            DeleteFileW(real.c_str());
        }
    }
    Check(files::CompareEither(".sav", ".sav", save) == 0 && files::CompareEither(".SAV", ".sav", save) == 0 &&
              files::CompareEither(".svx", ".sav", save) == 0 && files::CompareEither(".SVX", ".sav", save) == 0,
          "the game's look at an extension takes its own and ours, in any case");
    Check(files::CompareEither(".map", ".sav", save) != 0 && files::CompareEither("", ".sav", save) != 0 &&
              files::CompareEither(".svxx", ".sav", save) != 0 && files::CompareEither(".svc", ".sav", save) != 0 &&
              files::CompareEither(".svx", ".map", save) != 0,
          "... and no other, nor ours for another kind of file");
    DeleteFileA(ours.c_str());
    Check(files::Pick(sav, "", save) == sav, "only the game's is there: the game's");
    Check(files::Pick(dat, "", save) == dat, "a name of another kind is left alone");
    Put(linked, Sample());
    Check(files::Pick(dat, "", city) == linked && files::Pick(dat, "", save) == dat, "the linked city's pair of names");

    Check(files::IsOurs(linked, kMark) && !files::IsOurs(linked, "YONGLE  "), "a file of the other game is not ours");
    Check(!files::IsOurs(sav, kMark) && !files::IsOurs(g_dir + "none.svx", kMark), "nor the game's own, nor none");

    Check(!files::AnyWith(g_dir, files::kSave) && files::AnyWith(g_dir, files::kLinkedCity),
          "a folder's files with an extension");
    Put(g_dir + "a.svxx", Bytes(3, 1));
    CreateDirectoryA((g_dir + "folder.svx").c_str(), nullptr);
    Check(!files::AnyWith(g_dir, files::kSave), "... not a longer extension, not a folder");
    Check(!files::AnyWith("test_svx_none\\", files::kSave), "... no folder: none");

    for (const char *name : {"b.svx", "b.svx.tmp", "B.SVX.PART", "b.svx.bak"}) {
        Put(g_dir + name, Bytes(3, 1));
    }
    const files::Removed r = files::RemoveOurs(g_dir.substr(0, g_dir.size() - 1), {".svx", ".svx.tmp", ".svx.part"});
    Check(r.deleted == 3 && r.kept == 0 && !rp::Exists(g_dir + "b.svx") && !rp::Exists(g_dir + "b.svx.part"),
          "deleting a player: ours go");
    Check(rp::Exists(sav) && rp::Exists(linked) && rp::Exists(g_dir + "a.svxx") && rp::Exists(g_dir + "b.svx.bak"),
          "... files with other endings stay");
    HANDLE held = CreateFileA(linked.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    // The game gives the folder of all players when none is chosen in its list.
    const std::string all = g_dir + "all";
    CreateDirectoryA(all.c_str(), nullptr);
    Put(all + "\\City.svx", {1});
    const files::Removed none = files::RemoveOurs(all + "\\", {".svx"}), empty = files::RemoveOurs("", {".svx"});
    Check(none.deleted == 0 && none.kept == 0 && empty.deleted == 0 && rp::Exists(all + "\\City.svx"),
          "no player's folder (it ends in '\\'): nothing is deleted");
    Check(files::RemoveOurs(all, {".svx"}).deleted == 1 && RemoveDirectoryA(all.c_str()), "... a player's: deleted");
    if (GetACP() == 950 || GetACP() == 936) { // where '\\' is also the second byte of a letter
        const std::string player = g_dir + "\xb3\x5c";
        CreateDirectoryA(player.c_str(), nullptr);
        Put(player + "\\City.svx", {1});
        Check(files::RemoveOurs(player, {".svx"}).deleted == 1 && RemoveDirectoryA(player.c_str()),
              "... a player's whose name ends in the byte of '\\'");
    }
    const files::Removed k = files::RemoveOurs(g_dir.substr(0, g_dir.size() - 1), {".svc"});
    CloseHandle(held);
    Check(k.deleted == 0 && k.kept == 1 && rp::Exists(linked), "... one that is open: counted as kept");

    RemoveDirectoryA((g_dir + "folder.svx").c_str());
    for (const char *name : {"a.sav", "a.svc", "a.svxx", "b.svx.bak"}) {
        DeleteFileA((g_dir + name).c_str());
    }
    RemoveDirectoryA(g_dir.c_str());
}

// A stand-in for a game's save format: a length in one byte, then that many bytes.
bool ToyEnd(const unsigned char *data, size_t size, size_t *end, std::string *why)
{
    if (size < 1 || size - 1 < data[0]) {
        *why = "cut short";
        return false;
    }
    *end = 1u + data[0];
    return true;
}

void InsideOurs()
{
    using C = files::Contents;
    const files::GameFormat format(kMark, 100, 50, 10, &ToyEnd);
    const std::vector<unsigned char> toy = {3, 7, 8, 9}, home = Bytes(3000, 4);
    const svx::Section blocks = svx::Pack(svx::Kind::Blocks, 0, 0, 0, toy.data(), toy.size(), nullptr);
    const svx::Section parent = svx::Pack(svx::Kind::Parent, 0, 0, 0, home.data(), home.size(), &svx::Implode);
    const svx::Section records = svx::Pack(svx::Kind::Records, 5, 1, 100, home.data(), 10, nullptr);
    svx::Header fits;
    fits.highest[0] = 99;
    fits.highest[1] = 49;
    fits.highest[2] = 9;
    std::string why;
    files::GameSave g;
    std::vector<unsigned char> parentOut;
    auto look = [&](const std::vector<unsigned char> &file) {
        why.clear();
        g = files::GameSave{};
        parentOut.clear();
        return files::FindGameSave(format, file.data(), file.size(), &g, &parentOut, &why);
    };
    auto is = [&](const std::vector<unsigned char> &want) {
        return g.data && std::vector<unsigned char>(g.data, g.data + g.size) == want;
    };

    Check(look(toy) == C::GameSave && is(toy) && !g.hasParent, "the game's own file: itself");
    Check(look({3, 7, 8}) == C::Damaged && why.find("cut short") != std::string::npos, "... cut short: refused");
    Check(look({3, 7, 8, 9, 1}) == C::Damaged, "... a byte after its end: refused");

    Check(look(svx::Build(kMark, fits, {blocks})) == C::GameSave && is(toy) && !g.hasParent,
          "ours, the highest numbers just within the game's counts: the game's save");
    svx::Header h = fits;
    h.flags = svx::kHasParent;
    std::vector<unsigned char> both = svx::Build(kMark, h, {blocks, parent});
    Check(look(both) == C::GameSave && g.hasParent && parentOut == home, "... with the parent city's file");
    Check(files::FindGameSave(format, both.data(), both.size(), &g, nullptr, &why) == C::GameSave && g.hasParent,
          "... the parent city's not asked for");
    for (int i = 0; i < 3; ++i) {
        h = fits;
        h.highest[i] += 1;
        Check(look(svx::Build(kMark, h, {blocks})) == C::WentPast,
              ("highest number " + std::to_string(i) + " one past the count: went past").c_str());
    }
    h = fits;
    h.flags = svx::kStaysLarge;
    Check(look(svx::Build(kMark, h, {blocks})) == C::WentPast, "marked as larger: went past");
    Check(look(svx::Build(kMark, fits, {blocks, records})) == C::WentPast, "with extra records: went past");
    Check(look(svx::Build(kMark, fits, {})) == C::Damaged, "no blocks: refused");
    Check(look(svx::Build(kMark, fits, {blocks, blocks})) == C::Damaged, "two of them: refused");
    Check(look(svx::Build(kMark, fits, {blocks, parent})) == C::Damaged, "a parent city the header does not say: refused");
    h = fits;
    h.flags = svx::kHasParent;
    Check(look(svx::Build(kMark, h, {blocks})) == C::Damaged, "one the header says but is not there: refused");
    const std::vector<unsigned char> cut = {4, 7, 8, 9};
    Check(look(svx::Build(kMark, fits, {svx::Pack(svx::Kind::Blocks, 0, 0, 0, cut.data(), cut.size(), nullptr)})) ==
              C::Damaged,
          "blocks that do not check out: refused");
    const std::vector<unsigned char> longer = {2, 7, 8, 9};
    Check(look(svx::Build(kMark, fits, {svx::Pack(svx::Kind::Blocks, 0, 0, 0, longer.data(), longer.size(), nullptr)})) ==
              C::Damaged,
          "... a byte after the end of the blocks: refused");
    std::vector<unsigned char> bad = svx::Build(kMark, fits, {blocks});
    bad.back() ^= 1;
    Check(look(bad) == C::Damaged, "a byte changed: refused");
    Check(look(svx::Build("YONGLE  ", fits, {blocks})) == C::Damaged, "a file of the other game: refused");

    // A made file: every sum right, and a section that says it unpacks to nearly 2 GB. The memory for it cannot be had,
    // which would end the game (no C++ exceptions here).
    std::printf("(a section of 2 GB: without the check this program ends here)\n");
    const std::vector<unsigned char> even(3000, 0); // packed: one stored as it is must have two equal lengths
    svx::Section huge = svx::Pack(svx::Kind::Parent, 0, 0, 0, even.data(), even.size(), &svx::Implode);
    Check(huge.packing == svx::Packing::Implode, "(it is packed)");
    huge.unpacked = 2147483520u;
    h = fits;
    h.flags = svx::kHasParent;
    both = svx::Build(kMark, h, {blocks, huge});
    Check(look(both) == C::Damaged && parentOut.empty() && why.find("impossible length") != std::string::npos,
          "a parent city that says it unpacks to 2 GB: refused");
    Check(files::FindGameSave(format, both.data(), both.size(), &g, nullptr, &why) == C::GameSave,
          "... the game's save is still found where the parent city is not asked for");
    svx::SectionView v;
    v.data = home.data();
    v.size = 100;
    std::vector<unsigned char> u;
    for (const uint32_t length : {svx::kMostUnpacked + 1, 0x80000000u, 0xffffffffu}) {
        v.packing = svx::Packing::Implode;
        v.unpacked = length;
        const bool packed = svx::Unpack(v, &u, &why);
        v.packing = svx::Packing::Raw;
        Check(!packed && !svx::Unpack(v, &u, &why) && u.empty(), "Unpack: more than any save of ours has: refused before the memory");
    }
    v.unpacked = 101;
    Check(!svx::Unpack(v, &u, &why), "Unpack: stored as it is, but of another length: refused");
    v.unpacked = v.size = 0;
    Check(svx::Unpack(v, &u, &why) && u.empty(), "Unpack: a stored one of nothing: as before");
}

void Environment()
{
    SetEnvironmentVariableW(L"IMPRESSIONS_SAVE_FAIL", L"readback   ");
    Check(rp::FailFromEnvironment() == rp::Step::ReadBack, "IMPRESSIONS_SAVE_FAIL=readback (padded)");
    SetEnvironmentVariableW(L"IMPRESSIONS_SAVE_FAIL", L"part");
    Check(rp::FailFromEnvironment() == rp::Step::Part, "IMPRESSIONS_SAVE_FAIL=part");
    SetEnvironmentVariableW(L"IMPRESSIONS_SAVE_FAIL", L"nonsense");
    Check(rp::FailFromEnvironment() == rp::Step::None, "... anything else: none");
    SetEnvironmentVariableW(L"IMPRESSIONS_SAVE_FAIL", nullptr);
    Check(rp::FailFromEnvironment() == rp::Step::None, "... unset: none");
}

} // namespace

int main()
{
    Format();
    Damage();
    Files();
    Waits();
    WhichFile();
    InsideOurs();
    Environment();
    std::printf("\n%s (%d failure(s))\n", g_failures ? "FAILED" : "all passed", g_failures);
    return g_failures ? 1 : 0;
}
