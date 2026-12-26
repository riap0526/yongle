#include "core/options/save_files.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include "core/lang/strings.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace core::options::save_files {
namespace {

// LoadRecycleBinAhead: its thread, and the file (written only while no thread runs).
bool g_aheadOn = true;
HANDLE g_aheadThread = nullptr;
std::wstring g_aheadFile;

void LoadAhead()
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
    if (!empty) {
        return;
    }
    std::wstring from = g_aheadFile;
    from.push_back(L'\0'); // a list, ending in two zeros
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI; // no FOF_ALLOWUNDO: for good
    SHFileOperationW(&op);
    DeleteFileW(g_aheadFile.c_str()); // when the shell did not
}

DWORD WINAPI AheadThread(void *)
{
    LoadAhead();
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

bool EqualNoCase(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        if (Lower(*a) != Lower(*b)) {
            return false;
        }
    }
    return *a == *b;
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

bool Openable(const std::string &name, int maxLength)
{
    // '?' and '*': a name the ANSI listing could not spell (the file cannot be opened by it).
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

std::vector<Entry> List(const std::string &folder, const char *ext, int maxLength)
{
    std::vector<Entry> out;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((folder + "*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return out;
    }
    const size_t extLen = std::strlen(ext);
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            continue;
        }
        const std::string file = fd.cFileName;
        // The whole extension: after the last '.', so "a.savx" and "a.sav.bak" are not listed.
        const size_t dot = file.rfind('.');
        if (dot == std::string::npos || dot == 0 || file.size() - dot != extLen || !EqualNoCase(file.c_str() + dot, ext)) {
            continue;
        }
        Entry e;
        e.file = file;
        e.name = file.substr(0, dot);
        e.written = (static_cast<uint64_t>(fd.ftLastWriteTime.dwHighDateTime) << 32) | fd.ftLastWriteTime.dwLowDateTime;
        e.size = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
        e.openable = Openable(e.name, maxLength);
        out.push_back(e);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return out;
}

void Sort(std::vector<Entry> &entries, Order order)
{
    std::stable_sort(entries.begin(), entries.end(), [order](const Entry &a, const Entry &b) {
        if (order == Order::Newest && a.written != b.written) {
            return a.written > b.written;
        }
        return CompareNoCase(a.name, b.name) < 0;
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

Removed ToRecycleBin(const std::string &path)
{
    // The game's paths are relative and in the ANSI code page: the full wide path, ending in two zeros.
    wchar_t wide[MAX_PATH];
    if (MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, wide, MAX_PATH) == 0) {
        return Removed::Failed;
    }
    wchar_t full[MAX_PATH + 2] = {};
    const DWORD n = GetFullPathNameW(wide, MAX_PATH, full, nullptr);
    if (n == 0 || n >= MAX_PATH) {
        return Removed::Failed;
    }
    full[n] = full[n + 1] = L'\0';
    // One existing file only: '?' and '*' are wildcards to the shell (a name the ANSI listing could not spell comes
    // with '?'), so such a path could take other files with it.
    if (std::wcspbrk(full, L"?*") != nullptr) {
        return Removed::Failed;
    }
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(full, GetFileExInfoStandard, &fa) || (fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        return Removed::Failed;
    }
    // A drive where the delete would be for good: no Recycle Bin (a network drive, some removable ones), Windows set
    // to remove files at once on it, or a file larger than its Recycle Bin.
    wchar_t root[MAX_PATH];
    SHQUERYRBINFO info{};
    info.cbSize = sizeof info;
    if (!GetVolumePathNameW(full, root, MAX_PATH) || FAILED(SHQueryRecycleBinW(root, &info)) ||
        !RecyclesOnDrive(root, (static_cast<uint64_t>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow)) {
        return Removed::NoRecycleBin;
    }
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = full;
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    if (SHFileOperationW(&op) != 0 || op.fAnyOperationsAborted) {
        return Removed::Failed;
    }
    return GetFileAttributesW(full) == INVALID_FILE_ATTRIBUTES ? Removed::Recycled : Removed::Failed;
}

void LoadRecycleBinAhead(const std::string &folder)
{
    if (!g_aheadOn) {
        return;
    }
    if (g_aheadThread) {
        if (WaitForSingleObject(g_aheadThread, 0) != WAIT_OBJECT_0) {
            return; // the last one still runs
        }
        CloseHandle(g_aheadThread);
        g_aheadThread = nullptr;
    }
    wchar_t wide[MAX_PATH], full[MAX_PATH];
    if (MultiByteToWideChar(CP_ACP, 0, (folder + "recycle_bin.tmp").c_str(), -1, wide, MAX_PATH) == 0) {
        return;
    }
    const DWORD n = GetFullPathNameW(wide, MAX_PATH, full, nullptr); // the thread must not depend on the folder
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
