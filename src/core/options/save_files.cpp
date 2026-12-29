#include "core/options/save_files.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include "core/diag/guard.h"
#include "core/lang/strings.h"
#include "core/save/file_names.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <iterator>

namespace core::options::save_files {
namespace {

// The shell runs other programs' extensions here (cloud storage, virus scanners). An exception that none of them takes must
// not end the call of ours that asked for the move: a save, with the city's only good file just put in place. Off after
// that: what the shell held then is not known, so it is not asked again in this run.
core::diag::Feature g_recycleFeature{"old files into the Recycle Bin (core/options/save_files)"};
void (*g_shellForTest)(const wchar_t *file) = nullptr;

// LoadRecycleBinAhead: its thread, and the file (written only while no thread runs).
bool g_aheadOn = true;
HANDLE g_aheadThread = nullptr;
std::wstring g_aheadFile;

void LoadAhead(void *ours)
{
    // An empty one there already was left by a run that ended meanwhile; one with anything in it is not ours.
    const HANDLE h = CreateFileW(g_aheadFile.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                 nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return; // the folder cannot be written
    }
    LARGE_INTEGER size{};
    const bool empty = GetFileSizeEx(h, &size) && size.QuadPart == 0;
    CloseHandle(h);
    *static_cast<volatile bool *>(ours) = empty;
    if (!empty) {
        return;
    }
    std::wstring from = g_aheadFile;
    from.push_back(L'\0'); // a list, ending in two zeros
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI; // no FOF_ALLOWUNDO: for good
    if (g_shellForTest) {
        g_shellForTest(g_aheadFile.c_str());
    }
    else {
        SHFileOperationW(&op);
    }
    DeleteFileW(g_aheadFile.c_str()); // when the shell did not
}

// The first to ask the shell, and on a thread where nobody else would catch a fault of it: the game would end.
DWORD WINAPI AheadThread(void *)
{
    bool empty = false; // the file is there and ours
    if (!core::diag::GuardedLast(g_recycleFeature, &LoadAhead, &empty) && empty) {
        DeleteFileW(g_aheadFile.c_str());
    }
    return 0;
}

// The game's path buffer (100 bytes) holds the folder, the name, ".sav" (4) and the ending zero (1).
constexpr int kPathBuffer = 100, kExtAndZero = 5;
constexpr core::lang::Str kAm{"save.am", " AM"}, kPm{"save.pm", " PM"};

char Lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

int CompareNoCase(const std::string &a, const std::string &b)
{
    const size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        const unsigned char x = static_cast<unsigned char>(Lower(a[i])), y = static_cast<unsigned char>(Lower(b[i]));
        if (x != y) {
            return x < y ? -1 : 1;
        }
    }
    return a.size() == b.size() ? 0 : (a.size() < b.size() ? -1 : 1);
}

// a file's extension and one of ours (ASCII), ignoring ASCII case.
bool SameExtension(const wchar_t *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        const wchar_t c = *a >= L'A' && *a <= L'Z' ? static_cast<wchar_t>(*a - L'A' + L'a') : *a;
        if (c != static_cast<wchar_t>(Lower(*b))) {
            return false;
        }
    }
    return *a == 0 && *b == 0;
}

// One field of a date pattern: a run of the same letter.
struct Field {
    wchar_t letter;
    int count;
};

std::string Number(int value, int digits)
{
    char b[16];
    std::snprintf(b, sizeof b, "%0*d", digits, value);
    return b;
}

// A DWORD of the registry, or false when there is none.
bool RegistryDword(HKEY hive, const wchar_t *key, const wchar_t *name, DWORD *out)
{
    DWORD size = sizeof *out, type = 0;
    return RegGetValueW(hive, key, name, RRF_RT_REG_DWORD, &type, out, &size) == ERROR_SUCCESS;
}

// Whether Windows moves a file of this size into the Recycle Bin of the drive at root, as Explorer's settings say:
// not when a policy turns the Recycle Bin off (NoRecycleFiles), not when the drive is set to remove files at once
// (its NukeOnDelete), not when the file is larger than the drive's Recycle Bin (its MaxCapacity, in megabytes). The
// drive's settings are under its volume GUID; without them Windows' defaults (the Recycle Bin on) hold.
bool RecyclesOnDrive(const wchar_t *root, uint64_t size)
{
    DWORD v = 0;
    const wchar_t *policies = L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer";
    if ((RegistryDword(HKEY_CURRENT_USER, policies, L"NoRecycleFiles", &v) && v != 0) ||
        (RegistryDword(HKEY_LOCAL_MACHINE, policies, L"NoRecycleFiles", &v) && v != 0)) {
        return false;
    }
    wchar_t volume[64];
    if (!GetVolumeNameForVolumeMountPointW(root, volume, 64)) {
        return true;
    }
    const wchar_t *open = std::wcschr(volume, L'{'), *close = std::wcschr(volume, L'}');
    if (!open || !close || close < open) {
        return true;
    }
    std::wstring key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\BitBucket\\Volume\\";
    key.append(open, close + 1);
    if (RegistryDword(HKEY_CURRENT_USER, key.c_str(), L"NukeOnDelete", &v) && v != 0) {
        return false;
    }
    if (RegistryDword(HKEY_CURRENT_USER, key.c_str(), L"MaxCapacity", &v) && size > static_cast<uint64_t>(v) << 20) {
        return false;
    }
    return true;
}

} // namespace

int MaxNameLength(int folderLength)
{
    return std::max(0, std::min(kMaxName, kPathBuffer - folderLength - kExtAndZero));
}

bool Typable(unsigned char c, const ExtraLetters &extra, unsigned acp)
{
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
        return true;
    }
    if (std::strchr(" -_()+=!,'", c) != nullptr && c != 0) {
        return true;
    }
    if (c >= 0x80 && extra.letters && extra.codepage != 0 && extra.codepage == acp) {
        return std::strchr(reinterpret_cast<const char *>(extra.letters), c) != nullptr;
    }
    return false;
}

bool TypableLetter(char32_t c)
{
    if (c < 0xa0 || c > 0x10ffff || (c & 0xfffe) == 0xfffe) {
        return false; // ASCII is Typable's; the control characters after it; no characters
    }
    struct Range {
        char32_t from, to;
    };
    static constexpr Range kNot[] = {
        {0xad, 0xad},       // a hyphen that does not show
        {0x034f, 0x034f},   // no width
        {0x061c, 0x061c},   // direction
        {0x115f, 0x1160},   // Korean fillers
        {0x1680, 0x1680},   // a space
        {0x180b, 0x180f},   // forms
        {0x2000, 0x200f},   // spaces, no width, direction
        {0x2028, 0x202f},   // ends of lines, direction, a space
        {0x205f, 0x206f},   // a space, no width, direction
        {0x2800, 0x2800},   // an empty Braille cell
        {0x3164, 0x3164},   // a Korean filler
        {0xd800, 0xf8ff},   // halves of characters, private ones
        {0xfdd0, 0xfdef},   // no characters
        {0xfe00, 0xfe0f},   // forms
        {0xfeff, 0xfeff},   // no width
        {0xffa0, 0xffa0},   // a Korean filler
        {0xfff0, 0xfffd},   // marks in place of others
        {0xe0000, 0x10ffff}, // tags, forms, private ones
    };
    return std::none_of(std::begin(kNot), std::end(kNot), [c](const Range &r) { return c >= r.from && c <= r.to; });
}

bool Openable(const std::string &name, int maxLength)
{
    return !name.empty() && name.find_first_of(".?*") == std::string::npos && static_cast<int>(name.size()) <= maxLength;
}

std::string Clean(const std::string &text, const ExtraLetters &extra, unsigned acp, int maxLength)
{
    std::string out;
    for (char ch : text) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (!Typable(c, extra, acp)) {
            continue;
        }
        if (c == ' ' && (out.empty() || out.back() == ' ')) {
            continue; // no leading or doubled spaces
        }
        out += ch;
    }
    if (static_cast<int>(out.size()) > maxLength) {
        out.resize(static_cast<size_t>(std::max(0, maxLength)));
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

std::wstring Widen(const std::string &text, unsigned acp)
{
    if (text.empty()) {
        return std::wstring();
    }
    const int n = MultiByteToWideChar(acp, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(n > 0 ? static_cast<size_t>(n) : 0, L'\0');
    if (n > 0) {
        MultiByteToWideChar(acp, 0, text.data(), static_cast<int>(text.size()), out.data(), n);
    }
    return out;
}

std::string Narrow(const std::wstring &text, unsigned acp)
{
    std::string out;
    for (const wchar_t w : text) {
        if (w >= 0xd800 && w <= 0xdfff) {
            continue; // half of a character outside the basic plane: never one byte
        }
        char b[8];
        BOOL usedDefault = FALSE;
        // UTF-8 takes no "used default" flag; a character of one byte there is ASCII.
        const int n = WideCharToMultiByte(acp, acp == CP_UTF8 ? 0 : WC_NO_BEST_FIT_CHARS, &w, 1, b, sizeof b, nullptr,
                                          acp == CP_UTF8 ? nullptr : &usedDefault);
        if (n == 1 && !usedDefault) {
            out += b[0];
        }
    }
    return out;
}

bool Matches(const std::string &name, const std::string &filter)
{
    if (filter.empty()) {
        return true;
    }
    if (filter.size() > name.size()) {
        return false;
    }
    for (size_t i = 0; i + filter.size() <= name.size(); ++i) {
        size_t k = 0;
        while (k < filter.size() && Lower(name[i + k]) == Lower(filter[k])) {
            ++k;
        }
        if (k == filter.size()) {
            return true;
        }
    }
    return false;
}

Entry Named(const std::wstring &file, int maxLength)
{
    namespace names = core::save::file_names;
    const size_t dot = file.rfind(L'.');
    const std::wstring own = file.substr(0, dot);
    Entry e;
    e.real = file;
    e.shownFile = names::Utf8(file);
    e.shownName = names::Utf8(own);
    std::string name;
    if (names::Exact(own, &name) && Openable(name, maxLength)) {
        e.openable = true;
        e.gameName = name;
        e.gameFile = name + (dot == std::wstring::npos ? "" : names::Utf8(file.substr(dot))); // the extension is ASCII
    }
    return e;
}

std::vector<Entry> List(const std::string &folder, const char *ext, int maxLength, bool standIns)
{
    namespace names = core::save::file_names;
    std::vector<Entry> out;
    std::vector<size_t> others; // the rows that need another name for the game
    // By their own names: the ANSI functions list a file under another one's name, and stop for good at a name longer
    // than their 260 bytes.
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((names::Real(folder) + L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return out;
    }
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            continue;
        }
        const std::wstring file = fd.cFileName;
        // The whole extension: after the last '.', so "a.savx" and "a.sav.bak" are not listed.
        const size_t dot = file.rfind(L'.');
        if (dot == std::wstring::npos || dot == 0 || !SameExtension(file.c_str() + dot, ext)) {
            continue;
        }
        Entry e = Named(file, maxLength);
        if (!e.openable && standIns) {
            others.push_back(out.size());
            names::StandIn(folder, file.substr(0, dot));
        }
        e.written = (static_cast<uint64_t>(fd.ftLastWriteTime.dwHighDateTime) << 32) | fd.ftLastWriteTime.dwLowDateTime;
        e.size = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
        out.push_back(std::move(e));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    // Once every file is seen: only now is it known that no two have the same one.
    for (const size_t i : others) {
        Entry &e = out[i];
        const size_t dot = e.real.rfind(L'.');
        e.gameName = names::StandIn(folder, e.real.substr(0, dot));
        e.openable = !e.gameName.empty();
        e.gameFile = e.openable ? e.gameName + names::Utf8(e.real.substr(dot)) : "";
    }
    return out;
}

namespace {
// A letter no file's name has (the box takes none, but the path is made from the name as it is).
bool NoFile(const std::wstring &name)
{
    return name.empty() || name.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos;
}
} // namespace

bool Nameable(const std::string &name, int maxLength, int standInRoom)
{
    namespace names = core::save::file_names;
    const std::wstring own = names::FromAnsi(name, CP_UTF8);
    std::string game;
    if (NoFile(own)) {
        return false;
    }
    if (names::Exact(own, &game) && Openable(game, maxLength)) {
        return !names::IsStandIn(game);
    }
    return maxLength > 0 && static_cast<int>(own.size()) <= standInRoom;
}

std::string GameName(const std::string &folder, const std::string &name, int maxLength, bool standIns)
{
    namespace names = core::save::file_names;
    const std::wstring own = names::FromAnsi(name, CP_UTF8);
    std::string game;
    if (NoFile(own)) {
        return std::string();
    }
    if (names::Exact(own, &game) && Openable(game, maxLength)) {
        return names::IsStandIn(game) ? std::string() : game;
    }
    return standIns && maxLength > 0 ? names::StandIn(folder, own) : std::string();
}

void Sort(std::vector<Entry> &entries, Order order)
{
    std::stable_sort(entries.begin(), entries.end(), [order](const Entry &a, const Entry &b) {
        if (order == Order::Newest && a.written != b.written) {
            return a.written > b.written;
        }
        return CompareNoCase(a.shownName, b.shownName) < 0;
    });
}

std::string FormatTime(int year, int month, int day, int hour, int minute, const std::wstring &datePattern,
                       const std::wstring &timePattern)
{
    // The date: d, M and y fields and the separators / - . and space only; anything else is year-month-day.
    std::vector<Field> fields;
    std::string seps; // the separator after each field but the last
    bool usable = !datePattern.empty();
    for (size_t i = 0; usable && i < datePattern.size();) {
        const wchar_t c = datePattern[i];
        if (c == L'd' || c == L'M' || c == L'y') {
            size_t j = i;
            while (j < datePattern.size() && datePattern[j] == c) {
                ++j;
            }
            const int n = static_cast<int>(j - i);
            if ((c != L'y' && n > 2) || (c == L'y' && n > 5)) {
                usable = false; // a day or month name (ddd, MMM)
            }
            fields.push_back({c, n});
            i = j;
        }
        else if (c == L'/' || c == L'-' || c == L'.' || c == L' ') {
            if (fields.empty() || seps.size() >= fields.size()) {
                usable = false; // a separator before the first field, or two in a row
            }
            seps += static_cast<char>(c);
            ++i;
        }
        else {
            usable = false; // an era, a quoted text, a letter of another field
        }
    }
    if (usable) {
        bool d = false, m = false, y = false;
        for (const Field &f : fields) {
            d = d || f.letter == L'd';
            m = m || f.letter == L'M';
            y = y || f.letter == L'y';
        }
        usable = fields.size() == 3 && d && m && y && seps.size() == 2;
    }
    std::string date;
    if (!usable) {
        date = Number(year, 4) + "-" + Number(month, 2) + "-" + Number(day, 2);
    }
    else {
        for (size_t k = 0; k < fields.size(); ++k) {
            const Field &f = fields[k];
            if (f.letter == L'd') {
                date += Number(day, f.count == 2 ? 2 : 1);
            }
            else if (f.letter == L'M') {
                date += Number(month, f.count == 2 ? 2 : 1);
            }
            else if (f.count <= 2) {
                date += Number(year % 100, f.count == 2 ? 2 : 1);
            }
            else {
                date += Number(year, 4);
            }
            if (k < seps.size()) {
                date += seps[k];
            }
        }
    }
    // The time: a 24-hour clock when the pattern has H, otherwise 12 hours with AM / PM.
    std::string time;
    const size_t big = timePattern.find(L'H');
    if (big != std::wstring::npos) {
        const bool two = timePattern.find(L"HH") != std::wstring::npos;
        time = Number(hour, two ? 2 : 1) + ":" + Number(minute, 2);
    }
    else {
        const bool two = timePattern.find(L"hh") != std::wstring::npos;
        const int h12 = hour % 12 == 0 ? 12 : hour % 12;
        time = Number(h12, two ? 2 : 1) + ":" + Number(minute, 2) + core::lang::Tr(hour < 12 ? kAm : kPm);
    }
    return date + " " + time;
}

std::string FormatFileTime(uint64_t written)
{
    FILETIME ft{static_cast<DWORD>(written & 0xffffffffu), static_cast<DWORD>(written >> 32)};
    FILETIME local;
    SYSTEMTIME st;
    if (!FileTimeToLocalFileTime(&ft, &local) || !FileTimeToSystemTime(&local, &st)) {
        return "";
    }
    wchar_t date[80] = L"", time[80] = L"";
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SSHORTDATE, date, 80);
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_STIMEFORMAT, time, 80);
    return FormatTime(st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, date, time);
}

namespace {

// Plain data only: nothing in the abandoned call is destroyed.
struct Shell {
    wchar_t full[MAX_PATH + 2] = {}; // ending in two zeros
    uint64_t size = 0;
    Removed result = Removed::Failed;
};

void ShellBody(void *p)
{
    Shell &s = *static_cast<Shell *>(p);
    if (g_shellForTest) {
        g_shellForTest(s.full);
    }
    else {
        // A drive where the delete would be for good: no Recycle Bin (a network drive, some removable ones), Windows set
        // to remove files at once on it, or a file larger than its Recycle Bin.
        wchar_t root[MAX_PATH];
        SHQUERYRBINFO info{};
        info.cbSize = sizeof info;
        if (!GetVolumePathNameW(s.full, root, MAX_PATH) || FAILED(SHQueryRecycleBinW(root, &info)) ||
            !RecyclesOnDrive(root, s.size)) {
            s.result = Removed::NoRecycleBin;
            return;
        }
        SHFILEOPSTRUCTW op{};
        op.wFunc = FO_DELETE;
        op.pFrom = s.full;
        op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
        if (SHFileOperationW(&op) != 0 || op.fAnyOperationsAborted) {
            return;
        }
    }
    s.result = GetFileAttributesW(s.full) == INVALID_FILE_ATTRIBUTES ? Removed::Recycled : Removed::Failed;
}

} // namespace

Removed ToRecycleBin(const std::wstring &path)
{
    // The paths are relative to the game's folder.
    Shell s;
    wchar_t (&full)[MAX_PATH + 2] = s.full;
    const DWORD n = path.empty() ? 0 : GetFullPathNameW(path.c_str(), MAX_PATH, full, nullptr);
    if (n == 0 || n >= MAX_PATH) {
        return Removed::Failed;
    }
    full[n] = full[n + 1] = L'\0';
    // One existing file only: '?' and '*' are wildcards to the shell, so such a path could take other files with it.
    if (std::wcspbrk(full, L"?*") != nullptr) {
        return Removed::Failed;
    }
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(full, GetFileExInfoStandard, &fa) || (fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        return Removed::Failed;
    }
    s.size = (static_cast<uint64_t>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow;
    if (!core::diag::Enabled(g_recycleFeature)) {
        return Removed::Failed;
    }
    if (!core::diag::GuardedLast(g_recycleFeature, &ShellBody, &s)) { // the file may have gone before the exception
        return GetFileAttributesW(full) == INVALID_FILE_ATTRIBUTES ? Removed::Recycled : Removed::Failed;
    }
    return s.result;
}

void SetShellForTest(void (*shell)(const wchar_t *file))
{
    g_shellForTest = shell;
    g_recycleFeature.off = false;
}

void LoadRecycleBinAhead(const std::string &folder)
{
    if (!g_aheadOn || !core::diag::Enabled(g_recycleFeature)) {
        return;
    }
    if (g_aheadThread) {
        if (WaitForSingleObject(g_aheadThread, 0) != WAIT_OBJECT_0) {
            return; // the last one still runs
        }
        CloseHandle(g_aheadThread);
        g_aheadThread = nullptr;
    }
    wchar_t full[MAX_PATH];
    const DWORD n = GetFullPathNameW(core::save::file_names::Real(folder + "recycle_bin.tmp").c_str(), MAX_PATH, full,
                                     nullptr); // the thread must not depend on the folder
    if (n == 0 || n >= MAX_PATH || std::wcspbrk(full, L"?*") != nullptr) {
        return;
    }
    g_aheadFile = full;
    g_aheadThread = CreateThread(nullptr, 0, &AheadThread, nullptr, 0, nullptr);
}

void SetRecycleBinAheadForTest(bool on)
{
    g_aheadOn = on;
}

bool WaitForRecycleBinAhead(unsigned long ms)
{
    if (!g_aheadThread) {
        return false;
    }
    const bool done = WaitForSingleObject(g_aheadThread, ms) == WAIT_OBJECT_0;
    CloseHandle(g_aheadThread);
    g_aheadThread = nullptr;
    return done;
}

} // namespace core::options::save_files
