// Offline test of core/save/svx and core/save/replace (no DLL, no game): the larger cities' save file built and read
// back; every kind of damage refused; packing; writing through a temporary file with each step made to fail (the old
// file stays as it was, no temporary file is left); the .bak copy; removing the other file for good. Makes and removes
// test_svx_tmp\. The Recycle Bin is not used.
#include "core/save/replace.h"
#include "core/save/svx.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace svx = core::save::svx;
namespace rp = core::save::replace;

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
    rp::ReadAll(path, 1 << 26, &v, &why);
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
    Environment();
    std::printf("\n%s (%d failure(s))\n", g_failures ? "FAILED" : "all passed", g_failures);
    return g_failures ? 1 : 0;
}
