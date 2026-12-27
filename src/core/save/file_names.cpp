// The names of save files between Windows and the games: see file_names.h.
#include "core/save/file_names.h"

#include "core/log.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <map>
#include <vector>

namespace core::save::file_names {
namespace {

constexpr char kStart[] = "file-"; // and eight digits
constexpr size_t kStartSize = sizeof(kStart) - 1, kNameSize = kStartSize + 8;
constexpr const wchar_t *kExtensions[] = {L".sav", L".svx"};

// The names given in this run and what each stands for; "": two names have it, so it stands for none.
SRWLOCK g_lock = SRWLOCK_INIT;
std::map<std::string, std::wstring> g_given;

struct Locked {
    Locked() { AcquireSRWLockExclusive(&g_lock); }
    ~Locked() { ReleaseSRWLockExclusive(&g_lock); }
    Locked(const Locked &) = delete;
    Locked &operator=(const Locked &) = delete;
};

// Made from the name alone, letter case ignored: the same in every run, and for a save in either format.
std::string Make(const std::wstring &name)
{
    std::wstring small(name.size(), L'\0');
    if (LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, name.c_str(), static_cast<int>(name.size()), small.data(),
                      static_cast<int>(small.size()), nullptr, nullptr, 0) != static_cast<int>(name.size())) {
        small = name;
    }
    uint32_t h = 2166136261u; // FNV-1a
    for (const wchar_t c : small) {
        for (const unsigned part : {static_cast<unsigned>(c) & 0xff, static_cast<unsigned>(c) >> 8}) {
            h = (h ^ part) * 16777619u;
        }
    }
    char out[kNameSize + 1];
    std::snprintf(out, sizeof(out), "%s%08x", kStart, static_cast<unsigned>(h));
    return out;
}

bool There(const std::wstring &path)
{
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// A path of the game's whose file name is one of ours, in its parts.
struct Parts {
    std::string folder, name, extension;
};
bool Split(const std::string &path, Parts *p)
{
    const std::wstring wide = FromAnsi(path);
    const size_t slash = wide.find_last_of(L"\\/:");
    const size_t from = slash == std::wstring::npos ? 0 : slash + 1;
    const size_t length = wide.size() - from; // of ASCII, or it is none of ours
    if ((length != kNameSize && length != kNameSize + 4) || length > path.size()) {
        return false;
    }
    p->folder = path.substr(0, path.size() - length);
    p->name = path.substr(path.size() - length, kNameSize);
    p->extension = path.substr(path.size() - length + kNameSize);
    for (size_t i = 0; i < kNameSize; ++i) {
        char &c = p->name[i];
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        if (i < kStartSize ? c != kStart[i] : !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    if (p->extension.empty()) {
        return true;
    }
    for (const wchar_t *e : kExtensions) {
        if (_wcsicmp(FromAnsi(p->extension).c_str(), e) == 0) {
            return true;
        }
    }
    return false;
}

// Each save's name (without its extension) in the folder.
template <typename F> void ForSaves(const std::wstring &folder, F each)
{
    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileW((folder + L"*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        const std::wstring file = d.cFileName;
        for (const wchar_t *e : kExtensions) {
            if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && file.size() > 4 &&
                _wcsicmp(file.c_str() + file.size() - 4, e) == 0) {
                each(file.substr(0, file.size() - 4));
            }
        }
    } while (FindNextFileW(h, &d));
    FindClose(h);
}

// What the name stands for, or "" with known false (none in this run) or true (more than one).
std::wstring Given(const std::string &name, bool *known)
{
    const Locked lock;
    const auto at = g_given.find(name);
    *known = at != g_given.end();
    return *known ? at->second : std::wstring();
}

// The name stands for this one from now on; false when it stood for another already: for none then.
bool Give(const std::string &name, const std::wstring &own)
{
    std::wstring other;
    {
        const Locked lock;
        const auto put = g_given.emplace(name, own);
        if (!put.second) {
            if (!put.first->second.empty() && !SameName(put.first->second, own)) {
                other.swap(put.first->second);
            }
            else {
                return !put.first->second.empty();
            }
        }
    }
    if (other.empty()) {
        core_log("save names: \"%s\" is known to the game as \"%s\"", Utf8(own).c_str(), name.c_str());
        return true;
    }
    core_log("save names: \"%s\" and \"%s\" would both be \"%s\" to the game: neither can be read", Utf8(other).c_str(),
             Utf8(own).c_str(), name.c_str());
    return false;
}

} // namespace

std::wstring FromAnsi(const std::string &text, unsigned cp)
{
    if (text.empty()) {
        return std::wstring();
    }
    const int size = static_cast<int>(text.size());
    const int n = MultiByteToWideChar(cp, 0, text.data(), size, nullptr, 0);
    std::wstring out(n > 0 ? static_cast<size_t>(n) : 0, L'\0');
    if (n > 0) {
        MultiByteToWideChar(cp, 0, text.data(), size, out.data(), n);
    }
    return out;
}

std::string Utf8(const std::wstring &text)
{
    if (text.empty()) {
        return std::string();
    }
    const int size = static_cast<int>(text.size());
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), size, nullptr, 0, nullptr, nullptr);
    std::string out(n > 0 ? static_cast<size_t>(n) : 0, '\0');
    if (n > 0) {
        WideCharToMultiByte(CP_UTF8, 0, text.data(), size, out.data(), n, nullptr, nullptr);
    }
    return out;
}

bool Exact(const std::wstring &name, std::string *bytes, unsigned cp)
{
    bytes->clear();
    if (name.empty()) {
        return false;
    }
    const int size = static_cast<int>(name.size());
    const int n = WideCharToMultiByte(cp, 0, name.data(), size, nullptr, 0, nullptr, nullptr);
    if (n <= 0) {
        return false;
    }
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(cp, 0, name.data(), size, out.data(), n, nullptr, nullptr);
    // Read back: this alone tells a letter that was replaced, by '?' or by one that looks like it.
    if (FromAnsi(out, cp) != name) {
        return false;
    }
    *bytes = out;
    return true;
}

bool SameName(const std::wstring &a, const std::wstring &b)
{
    return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

int StandInRoom(const std::string &folder)
{
    wchar_t full[MAX_PATH];
    const DWORD length = GetFullPathNameW((FromAnsi(folder) + L"x").c_str(), MAX_PATH, full, nullptr); // and one letter
    // The files for a moment have the name for the game, however short its own is.
    constexpr DWORD kLongest = kNameSize + sizeof(".svx.part.tmp") - 1;
    return length == 0 || length - 1 + kLongest >= MAX_PATH ? 0 : static_cast<int>(MAX_PATH - 1 - 4 - (length - 1));
}

std::string StandIn(const std::string &folder, const std::wstring &name)
{
    if (name.empty() || static_cast<int>(name.size()) > StandInRoom(folder)) {
        return std::string();
    }
    const std::wstring in = FromAnsi(folder);
    const std::string out = Make(name);
    for (const wchar_t *e : kExtensions) {
        if (There(in + FromAnsi(out) + e)) {
            return std::string();
        }
    }
    return Give(out, name) ? out : std::string();
}

void ForgetForTest()
{
    const Locked lock;
    g_given.clear();
}

bool IsStandIn(const std::string &path)
{
    Parts p;
    return Split(path, &p);
}

std::wstring Real(const std::string &path)
{
    Parts p;
    if (!Split(path, &p)) {
        return FromAnsi(path);
    }
    const std::wstring folder = FromAnsi(p.folder), extension = FromAnsi(p.extension);
    bool known = false;
    std::wstring own = Given(p.name, &known);
    // A file that really has this name is meant by it, or else the one it stands for: not certain, so neither.
    for (const wchar_t *e : kExtensions) {
        if (There(folder + FromAnsi(p.name) + e)) {
            return known ? std::wstring() : FromAnsi(path);
        }
    }
    if (!known) { // kept by the game from another run
        ForSaves(folder, [&](const std::wstring &name) {
            if (Make(name) == p.name) {
                known = true;
                Give(p.name, name);
            }
        });
        if (!known) {
            return FromAnsi(path);
        }
        own = Given(p.name, &known);
    }
    return own.empty() ? std::wstring() : folder + own + extension;
}

bool Unclear(const std::string &path)
{
    return IsStandIn(path) && Real(path).empty();
}

void DropLeftOver(const std::string &folder)
{
    const std::wstring in = FromAnsi(folder);
    std::vector<std::wstring> gone;
    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileW((in + FromAnsi(kStart) + L"*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        const std::wstring file = d.cFileName;
        const std::wstring tail = file.size() > kNameSize ? file.substr(kNameSize) : std::wstring();
        for (const wchar_t *t : {L".sav.part", L".sav.part.tmp", L".svx.part", L".svx.part.tmp"}) {
            if (_wcsicmp(tail.c_str(), t) == 0 && IsStandIn(Utf8(file.substr(0, kNameSize)))) {
                gone.push_back(file);
            }
        }
    } while (FindNextFileW(h, &d));
    FindClose(h);
    for (const std::wstring &file : gone) {
        const bool done = DeleteFileW((in + file).c_str()) != 0;
        core_log("save names: \"%s\", left by a run that ended too soon: %s", Utf8(file).c_str(),
                 done ? "deleted" : "could not be deleted");
    }
}

std::string Shown(const std::string &path)
{
    return Utf8(Real(path));
}

std::string WithSeparator(std::string folder, unsigned cp)
{
    const std::wstring wide = FromAnsi(folder, cp);
    if (!wide.empty() && wide.back() != L'\\' && wide.back() != L'/') {
        folder += '\\';
    }
    return folder;
}

} // namespace core::save::file_names
