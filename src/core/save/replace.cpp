// Writing a save file without losing the old one: see replace.h.
#include "core/save/replace.h"

#include "core/options/save_files.h"

#include <windows.h>

#include <cstring>
#include <cwchar>

namespace core::save::replace {
namespace {

Step g_fail = Step::None;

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
    }
    return "?";
}

void SetFailForTest(Step s)
{
    g_fail = s;
}

Step FailFromEnvironment()
{
    wchar_t v[32] = {};
    const DWORD n = GetEnvironmentVariableW(L"IMPRESSIONS_SAVE_FAIL", v, 32);
    if (n == 0 || n >= 32) {
        return Step::None;
    }
    for (DWORD i = n; i > 0 && v[i - 1] == L' '; --i) {
        v[i - 1] = 0; // a test runner pads its variables
    }
    for (Step s : {Step::Part, Step::Create, Step::Write, Step::Flush, Step::ReadBack, Step::Backup, Step::Replace}) {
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
    const DWORD a = GetFileAttributesA(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool ReadAll(const std::string &path, size_t most, std::vector<unsigned char> *out, std::string *why)
{
    Handle h(CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                         nullptr));
    if (!h.Ok()) {
        if (why) {
            *why = "cannot open " + path + " (" + Error() + ")";
        }
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h.Get(), &size) || size.QuadPart < 0 || static_cast<unsigned long long>(size.QuadPart) > most) {
        if (why) {
            *why = path + " is too large or its size cannot be read";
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
                *why = "cannot read " + path + " (" + Error() + ")";
            }
            return false;
        }
        at += chunk;
    }
    return true;
}

bool ReadStart(const std::string &path, size_t count, std::vector<unsigned char> *out)
{
    Handle h(CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                         nullptr));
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

bool Write(const std::string &path, const std::vector<unsigned char> &bytes, bool backup, std::string *why)
{
    const std::string tmp = path + ".tmp";
    bool ok = false;
    {
        Handle h(CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (Failing(Step::Create) || !h.Ok()) {
            ok = Fail(why, Step::Create, "cannot create " + tmp + " (" + Error() + ")");
        }
        else if (Failing(Step::Write) || !WriteBytes(h.Get(), bytes.data(), bytes.size())) {
            ok = Fail(why, Step::Write, "cannot write " + tmp + " (" + Error() + ")");
        }
        else if (!FlushFileBuffers(h.Get()) || !h.Close() || Failing(Step::Flush)) {
            ok = Fail(why, Step::Flush, "cannot flush or close " + tmp + " (" + Error() + ")");
        }
        else {
            ok = true;
        }
    }
    if (ok) {
        std::vector<unsigned char> back;
        std::string readWhy;
        if (!ReadAll(tmp, bytes.size(), &back, &readWhy) || back != bytes || Failing(Step::ReadBack)) {
            ok = Fail(why, Step::ReadBack, readWhy.empty() ? tmp + " does not read back as written" : readWhy);
        }
    }
    if (ok && backup && Exists(path) &&
        (Failing(Step::Backup) || !CopyFileA(path.c_str(), (path + ".bak").c_str(), FALSE))) {
        ok = Fail(why, Step::Backup, "cannot copy " + path + " to .bak (" + Error() + ")");
    }
    if (ok && (Failing(Step::Replace) ||
               !MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))) {
        ok = Fail(why, Step::Replace, "cannot put " + tmp + " in place of " + path + " (" + Error() + ")");
    }
    if (!ok) {
        DeleteFileA(tmp.c_str());
    }
    return ok;
}

std::string RemoveOther(const std::string &path, bool recycle)
{
    if (!Exists(path)) {
        return "none";
    }
    if (!recycle) {
        return DeleteFileA(path.c_str()) ? "deleted" : "not deleted (" + Error() + ")";
    }
    switch (core::options::save_files::ToRecycleBin(path)) {
    case core::options::save_files::Removed::Recycled: return "moved to the Recycle Bin";
    case core::options::save_files::Removed::NoRecycleBin: return "kept (the drive has no Recycle Bin)";
    default: return "kept (the delete failed)";
    }
}

} // namespace core::save::replace
