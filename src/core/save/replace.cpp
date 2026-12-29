// Writing a save file without losing the old one: see replace.h.
#include "core/save/replace.h"

#include "core/log.h"
#include "core/options/save_files.h"
#include "core/save/file_names.h"

#include <windows.h>

#include <cstring>
#include <cwchar>

namespace core::save::replace {
namespace {

using file_names::Real;

// For a message: the error of the step it is about must still be the last one after it.
std::string Shown(const std::string &path)
{
    const DWORD error = GetLastError();
    std::string s = file_names::Shown(path);
    SetLastError(error);
    return s;
}

Step g_fail = Step::None;
void (*g_recycleForTest)(const std::string &path) = nullptr;

bool Fail(std::string *why, Step s, const std::string &text)
{
    if (why) {
        *why = std::string(StepName(s)) + ": " + text;
    }
    return false;
}

std::string Error()
{
    return "Windows error " + std::to_string(GetLastError());
}

class Handle {
public:
    explicit Handle(HANDLE h) : h_(h) {}
    ~Handle() { Close(); }
    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;
    bool Ok() const { return h_ != INVALID_HANDLE_VALUE; }
    HANDLE Get() const { return h_; }
    bool Close()
    {
        bool ok = true;
        if (h_ != INVALID_HANDLE_VALUE) {
            ok = CloseHandle(h_) != 0;
            h_ = INVALID_HANDLE_VALUE;
        }
        return ok;
    }

private:
    HANDLE h_;
};

bool WriteBytes(HANDLE h, const unsigned char *p, size_t n)
{
    while (n > 0) {
        const DWORD chunk = n > (1u << 24) ? (1u << 24) : static_cast<DWORD>(n);
        DWORD done = 0;
        if (!WriteFile(h, p, chunk, &done, nullptr) || done != chunk) {
            return false;
        }
        p += chunk;
        n -= chunk;
    }
    return true;
}

// The step, tried again with patience when there is one. file: the one that may be in use. A read-only one, or a folder
// of its name, gives the same error and stays so: once is enough.
template <typename Do> bool Try(Patience *patience, const std::wstring &file, Do step, double most = Patience::kMost)
{
    const DWORD a = GetFileAttributesW(file.c_str());
    const bool stays = a != INVALID_FILE_ATTRIBUTES && (a & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY));
    return patience && !stays ? patience->Try(step, most) : step();
}

} // namespace

const char *StepName(Step s)
{
    switch (s) {
    case Step::None: return "none";
    case Step::Part: return "part";
    case Step::Create: return "create";
    case Step::Write: return "write";
    case Step::Flush: return "flush";
    case Step::ReadBack: return "readback";
    case Step::Backup: return "backup";
    case Step::Replace: return "replace";
    case Step::Fault: return "fault";
    }
    return "?";
}

void SetFailForTest(Step s)
{
    g_fail = s;
}

Step FailFromEnvironment()
{
    wchar_t v[512] = {}; // a test runner pads its variables, up to 400 characters
    const DWORD n = GetEnvironmentVariableW(L"IMPRESSIONS_SAVE_FAIL", v, 512);
    if (n == 0 || n >= 512) {
        return Step::None;
    }
    for (DWORD i = n; i > 0 && v[i - 1] == L' '; --i) {
        v[i - 1] = 0;
    }
    for (Step s : {Step::Part, Step::Create, Step::Write, Step::Flush, Step::ReadBack, Step::Backup, Step::Replace,
                   Step::Fault}) {
        const char *name = StepName(s);
        bool same = std::wcslen(v) == std::strlen(name);
        for (size_t i = 0; same && name[i]; ++i) {
            same = v[i] == static_cast<wchar_t>(name[i]);
        }
        if (same) {
            return s;
        }
    }
    return Step::None;
}

bool Failing(Step s)
{
    return s != Step::None && g_fail == s;
}

bool Exists(const std::string &path)
{
    const DWORD a = GetFileAttributesW(Real(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool LongerThan(const std::string &path, unsigned long long most)
{
    WIN32_FILE_ATTRIBUTE_DATA a{};
    return GetFileAttributesExW(Real(path).c_str(), GetFileExInfoStandard, &a) &&
           (static_cast<unsigned long long>(a.nFileSizeHigh) << 32 | a.nFileSizeLow) > most;
}

bool ReadAll(const std::string &path, size_t most, std::vector<unsigned char> *out, std::string *why, Patience *patience)
{
    const std::wstring file = Real(path);
    HANDLE opened = INVALID_HANDLE_VALUE;
    const bool open = Try(patience, file, [&] {
        opened = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                             nullptr);
        return opened != INVALID_HANDLE_VALUE;
    });
    Handle h(opened);
    if (!open) {
        if (why) {
            *why = "cannot open " + Shown(path) + " (" + Error() + ")";
        }
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h.Get(), &size) || size.QuadPart < 0 || static_cast<unsigned long long>(size.QuadPart) > most) {
        if (why) {
            *why = Shown(path) + " is too large or its size cannot be read";
        }
        return false;
    }
    out->assign(static_cast<size_t>(size.QuadPart), 0);
    size_t at = 0;
    while (at < out->size()) {
        const size_t left = out->size() - at;
        const DWORD chunk = left > (1u << 24) ? (1u << 24) : static_cast<DWORD>(left);
        DWORD got = 0;
        if (!ReadFile(h.Get(), out->data() + at, chunk, &got, nullptr) || got != chunk) {
            if (why) {
                *why = "cannot read " + Shown(path) + " (" + Error() + ")";
            }
            return false;
        }
        at += chunk;
    }
    return true;
}

Held::State Held::Open(const std::string &path, bool alone, std::string *why)
{
    Close();
    const HANDLE h = CreateFileW(Real(path).c_str(), GENERIC_READ, alone ? 0 : FILE_SHARE_READ, nullptr,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (why) {
            *why = "cannot open " + Shown(path) + " (error " + std::to_string(error) + ")";
        }
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND || error == ERROR_INVALID_NAME
                   ? State::NotThere
                   : State::InUse;
    }
    if (alone) {
        CloseHandle(h);
    }
    else {
        handle_ = h;
    }
    return State::Open;
}

void Held::Close()
{
    if (handle_) {
        CloseHandle(handle_);
        handle_ = nullptr;
    }
}

bool ReadStart(const std::string &path, size_t count, std::vector<unsigned char> *out)
{
    Handle h(CreateFileW(Real(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!h.Ok()) {
        return false;
    }
    out->assign(count, 0);
    DWORD got = 0;
    if (!ReadFile(h.Get(), out->data(), static_cast<DWORD>(count), &got, nullptr)) {
        return false;
    }
    out->resize(got);
    return true;
}

bool KeepCopy(const std::string &path, Patience *patience, std::string *why)
{
    const std::wstring file = Real(path), bak = Real(path + ".bak"), bad = Real(path + ".bad");
    // Half of the time at most: the step after this one may have to wait, too.
    if (Try(patience, bak, [&] { return CopyFileW(file.c_str(), bak.c_str(), FALSE) != 0; }, Patience::kMost / 2)) {
        return true;
    }
    const DWORD error = GetLastError();
    if (InUse(error) && Try(patience, bad, [&] { return CopyFileW(file.c_str(), bad.c_str(), FALSE) != 0; })) {
        core_log("save files: %s cannot be replaced now (Windows error %lu): the file before this save is kept as .bad",
                 Shown(path + ".bak").c_str(), error);
        return true;
    }
    SetLastError(error);
    *why = "cannot copy " + Shown(path) + " to .bak (" + Error() + ")";
    return false;
}

void ClearAway(const std::string &path, Patience *patience)
{
    const std::wstring file = Real(path);
    Try(patience, file, [&] { return DeleteFileW(file.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND; });
}

double Now()
{
    static LARGE_INTEGER frequency{};
    if (frequency.QuadPart == 0) {
        QueryPerformanceFrequency(&frequency);
    }
    LARGE_INTEGER c{};
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart);
}

bool Write(const std::string &path, const std::vector<unsigned char> &bytes, bool backup, std::string *why,
           Times *times, Patience *patience)
{
    Times local;
    Times &t = times ? *times : local;
    Patience own;
    Patience *const wait = patience ? patience : &own;
    const std::string tmp = path + ".tmp";
    const std::wstring file = Real(path), tmpFile = Real(tmp);
    bool ok = false;
    double at = Now();
    {
        HANDLE created = INVALID_HANDLE_VALUE;
        const bool made = !Failing(Step::Create) && Try(wait, tmpFile, [&] {
            created = CreateFileW(tmpFile.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            return created != INVALID_HANDLE_VALUE;
        });
        Handle h(created);
        if (!made) {
            ok = Fail(why, Step::Create, "cannot create " + Shown(tmp) + " (" + Error() + ")");
        }
        else if (Failing(Step::Write) || !WriteBytes(h.Get(), bytes.data(), bytes.size())) {
            ok = Fail(why, Step::Write, "cannot write " + Shown(tmp) + " (" + Error() + ")");
        }
        else {
            const double written = Now();
            t.write = written - at;
            at = written;
            if (!FlushFileBuffers(h.Get()) || !h.Close() || Failing(Step::Flush)) {
                ok = Fail(why, Step::Flush, "cannot flush or close " + Shown(tmp) + " (" + Error() + ")");
            }
            else {
                ok = true;
            }
            t.flush = Now() - at;
        }
    }
    if (ok) {
        at = Now();
        std::vector<unsigned char> back;
        std::string readWhy;
        if (!ReadAll(tmp, bytes.size(), &back, &readWhy, wait) || back != bytes || Failing(Step::ReadBack)) {
            ok = Fail(why, Step::ReadBack, readWhy.empty() ? Shown(tmp) + " does not read back as written" : readWhy);
        }
        t.readBack = Now() - at;
    }
    at = Now();
    if (ok && backup && Exists(path)) {
        std::string no = "made to fail";
        if (Failing(Step::Backup) || !KeepCopy(path, wait, &no)) {
            ok = Fail(why, Step::Backup, no);
        }
    }
    if (ok && (Failing(Step::Replace) || !Try(wait, file, [&] {
            return MoveFileExW(tmpFile.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
        }))) {
        ok = Fail(why, Step::Replace, "cannot put " + Shown(tmp) + " in place of " + Shown(path) + " (" + Error() + ")");
    }
    if (ok) {
        t.replace = Now() - at;
    }
    if (!ok) {
        DeleteFileW(tmpFile.c_str());
    }
    if (wait->Waited() > 0) {
        core_log("save files: %s: another program had a file of this save open, or it cannot be written: waited %.0f ms, %s",
                 Shown(path).c_str(), wait->Waited(), ok ? "then written" : "and not written");
    }
    return ok;
}

bool Copy(const std::string &from, const std::string &to, size_t most, bool *read, std::string *why)
{
    std::vector<unsigned char> bytes;
    *read = ReadAll(from, most, &bytes, why);
    return *read && Write(to, bytes, false, why);
}

void SetRecycleForTest(void (*recycle)(const std::string &path))
{
    g_recycleForTest = recycle;
}

std::string RemoveOther(const std::string &path, bool recycle)
{
    if (!Exists(path)) {
        return "none";
    }
    if (!recycle) {
        return DeleteFileW(Real(path).c_str()) ? "deleted" : "not deleted (" + Error() + ")";
    }
    if (g_recycleForTest) {
        g_recycleForTest(path);
        DeleteFileW(Real(path).c_str());
        return "moved to the Recycle Bin";
    }
    switch (core::options::save_files::ToRecycleBin(Real(path))) {
    case core::options::save_files::Removed::Recycled: return "moved to the Recycle Bin";
    case core::options::save_files::Removed::NoRecycleBin: return "kept (the drive has no Recycle Bin)";
    default: return "kept (the delete failed)";
    }
}

} // namespace core::save::replace
