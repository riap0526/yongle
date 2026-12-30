// See player_file.h. Evidence: Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e.
#include "games/emperor/player_file.h"

#include "core/diag/guard.h"
#include "core/log.h"
#include "core/save/file_names.h"
#include "core/save/replace.h"
#include "games/emperor/site.h"

#include <cstring>
#include <string>
#include <vector>

namespace emperor::player_file {
namespace {

namespace rp = core::save::replace;
namespace names = core::save::file_names;

// Both __thiscall(path), the record in ecx, ret 4; the callers do not look at what they return. The file has all of the
// record's bytes, part by part (kParts), so it is plain data. The reader has one caller (0x5a6849), the writer five.
const Site kRead{"player_file_read", 0x430930, {0x64, 0xa1, 0x00, 0x00, 0x00, 0x00, 0x6a, 0xff}};
const Site kWrite{"player_file_write", 0x430c30, {0x6a, 0xff, 0x68, 0x70, 0x31, 0x78, 0x00, 0x64}};
// The reader's open of the file: push 0 (exception), push 0 (mode: for itself alone), push the path. With shareDenyWrite
// in the mode, others may read it, we among them: it is held here until the game has read it.
const Site kOpenToRead{"player_file_read: the open of its file", 0x430a1d, {0x6a, 0x00, 0x6a, 0x00, 0x56, 0x8d, 0x4c, 0x24}};
constexpr DWORD kOpenMode = 0x430a20;
constexpr BYTE kOthersMayRead = 0x20;
constexpr DWORD kSignNow = 0x10de2d8; // the sign: the writer puts it into the record first

constexpr size_t kMostFile = 1 << 20; // the file has 48,470 bytes: these two, then the record
constexpr size_t kHead = 2;
constexpr unsigned char kVersion = 2;

File_fn o_Read, o_Write;
core::diag::Feature g_feature{"the player's record in use (games/emperor/player_file)"};
unsigned char g_empty[kRecordSize]; // the record before any player was read
bool g_haveEmpty = false;
std::string g_unread; // the file that could not be read: the record in memory is not its player's

// Whether it is the player whose file could not be read (the name may have been typed in other letters).
bool Unread(const std::string &file)
{
    return !g_unread.empty() && names::SameName(names::Real(file), names::Real(g_unread));
}

size_t InFile(size_t at) // where a part of the record is in the file
{
    size_t i = kHead;
    for (const Part &part : kParts) {
        if (part.at == at) {
            break;
        }
        i += part.size;
    }
    return i;
}

// The bytes over what the file has, in place: a file that anybody has open cannot be replaced by another one, even
// when they share everything. False: it is as it was, unless the writing itself fails.
bool PutInto(const std::string &path, const std::vector<unsigned char> &bytes, rp::Patience *patience, std::string *why)
{
    const std::wstring file = names::Real(path);
    const DWORD a = GetFileAttributesW(file.c_str());
    HANDLE h = INVALID_HANDLE_VALUE;
    const auto open = [&] {
        h = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        return h != INVALID_HANDLE_VALUE;
    };
    const bool there = a != INVALID_FILE_ATTRIBUTES;
    // (A read-only file gives the same error as one in use, and stays so.)
    bool ok = there && (a & FILE_ATTRIBUTE_READONLY) ? open() : patience->Try(open);
    DWORD done = 0;
    const DWORD size = static_cast<DWORD>(bytes.size());
    ok = ok && WriteFile(h, bytes.data(), size, &done, nullptr) && done == size && SetEndOfFile(h);
    if (!ok) {
        *why = "Windows error " + std::to_string(GetLastError());
    }
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
        if (!ok && !there) {
            DeleteFileW(file.c_str()); // a part of a new one: the game could not read it
        }
    }
    return ok;
}

struct Writing {
    unsigned char *record;
    int sign;
    std::string file;
    rp::Patience patience;
};

void LogWritten(const Writing &w, bool ok, const std::string &why)
{
    if (!ok) {
        core_log("player: \"%s\" not written this time (%s; waited %.0f ms): the next save writes it",
                 names::Shown(w.file).c_str(), why.c_str(), w.patience.Waited());
    }
    else if (w.patience.Waited() > 0) {
        core_log("player: \"%s\" was in use by another program: waited %.0f ms, then written",
                 names::Shown(w.file).c_str(), w.patience.Waited());
    }
}

// The file could not be read when its player was chosen: only the last save is new in the record, the rest is the file's.
void KeepLastSave(void *p)
{
    Writing &w = *static_cast<Writing *>(p);
    std::vector<unsigned char> bytes;
    std::string why;
    if (!w.record[kLastSave.at]) {
        return;
    }
    bool ok = rp::ReadAll(w.file, kMostFile, &bytes, &why, &w.patience);
    if (ok && (bytes.size() != kHead + kRecordSize || bytes[0] != kVersion || bytes[1] != 0)) {
        ok = false;
        why = "not the format the game writes";
    }
    if (ok) {
        std::memcpy(bytes.data() + InFile(kLastSave.at), w.record + kLastSave.at, kLastSave.size);
        ok = PutInto(w.file, bytes, &w.patience, &why);
    }
    if (ok) {
        core_log("player: \"%s\": the last save put in; it could not be read before, and the rest of it stays",
                 names::Shown(w.file).c_str());
    }
    LogWritten(w, ok, why);
}

// What the game's writer does, but for its open of the file. A file of the same length is written over where it is: that
// needs no room on the disk, which may be full when the city could not be saved.
void WriteAll(void *p)
{
    Writing &w = *static_cast<Writing *>(p);
    std::memcpy(w.record + kSign.at, &w.sign, kSign.size);
    std::vector<unsigned char> bytes{kVersion, 0};
    for (const Part &part : kParts) {
        bytes.insert(bytes.end(), w.record + part.at, w.record + part.at + part.size);
    }
    std::string why;
    // A new player without a save, and the file is there: it was in use when the game looked for one of that name, and is
    // another player's.
    if (!w.record[kLastSave.at] && rp::Exists(w.file)) {
        std::vector<unsigned char> there;
        const bool read = rp::ReadAll(w.file, kMostFile, &there, &why, &w.patience);
        if (!read || (there.size() == bytes.size() && there[InFile(kLastSave.at)])) {
            LogWritten(w, false, read ? "it has a last save, and there is none now" : why);
            return;
        }
    }
    const bool ok = PutInto(w.file, bytes, &w.patience, &why);
    LogWritten(w, ok, why);
}

int Write(void *record, const char *path, int sign, File_fn game)
{
    Writing w{static_cast<unsigned char *>(record), sign, path, {}};
    if (Unread(w.file)) {
        if (rp::Exists(w.file)) { // never the game's own writing, even when our part is off after a fault
            core::diag::Guarded(g_feature, &KeepLastSave, &w);
            return 1;
        }
        g_unread.clear(); // deleted since: a new player of that name
    }
    return core::diag::Guarded(g_feature, &WriteAll, &w) ? 1 : game(record, nullptr, path);
}

struct Reading {
    void *record;
    std::string file;
    bool leave = false; // it cannot be read
    rp::Patience patience;
    rp::Held held;
};

void BeforeRead(void *p)
{
    Reading &a = *static_cast<Reading *>(p);
    if (!g_haveEmpty) {
        std::memcpy(g_empty, a.record, kRecordSize);
        g_haveEmpty = true;
    }
    if (!rp::Exists(a.file) ||
        a.patience.Try([&] { return a.held.Open(a.file, false, nullptr) == rp::Held::State::Open; })) {
        if (a.patience.Waited() > 0) {
            core_log("player: \"%s\" was in use by another program: waited %.0f ms, then read",
                     names::Shown(a.file).c_str(), a.patience.Waited());
        }
        return;
    }
    const DWORD error = GetLastError();
    core_log("player: \"%s\" cannot be read (Windows error %lu; waited %.0f ms): an empty record, not written over it",
             names::Shown(a.file).c_str(), error, a.patience.Waited());
    a.leave = true;
    std::memcpy(a.record, g_empty, kRecordSize);
    g_unread = a.file;
}

int Read(void *record, const char *path, File_fn game)
{
    Reading a;
    a.record = record;
    a.file = path;
    if (core::diag::Guarded(g_feature, &BeforeRead, &a) && a.leave) {
        return 0;
    }
    const int r = game(record, nullptr, path);
    g_unread.clear(); // the record is this player's, also when our part is off after a fault
    return r;
}

int __fastcall Read_detour(void *record, void *, const char *path)
{
    return Read(record, path, Original(o_Read, kRead));
}

int __fastcall Write_detour(void *record, void *, const char *path)
{
    return Write(record, path, *reinterpret_cast<const int *>(kSignNow + g_imageShift), Original(o_Write, kWrite));
}

bool Share()
{
    auto open = kOpenToRead;
    open.address += g_imageShift;
    return Matches(open) && PatchCode(kOpenMode + g_imageShift, &kOthersMayRead, 1);
}

} // namespace

void Attach()
{
    // The reader is ours only when the writer is, which keeps an empty record out of the file, and when the reader's open
    // lets us hold the file.
    const bool writes = Matches(kWrite) && Install(kWrite, &Write_detour, o_Write);
    if (!writes || !Matches(kRead) || !Share() || !Install(kRead, &Read_detour, o_Read)) {
        core_log("player: %s is not hooked: the game ends with an error when another program has the file",
                 writes ? kRead.name : "player_file_write (nor player_file_read)");
    }
}

int ReadForTest(void *record, const char *path, File_fn game)
{
    return Read(record, path, game);
}

int WriteForTest(void *record, const char *path, int sign, File_fn game)
{
    return Write(record, path, sign, game);
}

void ResetForTest()
{
    g_haveEmpty = false;
    g_unread.clear();
}

bool ShareForTest()
{
    return Share();
}

} // namespace emperor::player_file
