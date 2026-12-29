// Offline test of core/options/save_files (no DLL, no game): the name rules, the cleaned default name, the filter,
// listing a folder (makes and removes test_save_files_tmp\), sorting and the date in a user's Windows patterns. The
// Recycle Bin is not used (the test would fill the user's); only a file that is not there is tried.
#include "core/diag/guard.h"
#include "core/options/save_files.h"
#include "core/save/file_names.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace sf = core::options::save_files;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-72s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) ++g_failures;
}

void Same(const std::string &got, const char *want, const char *what)
{
    const bool ok = got == want;
    std::printf("%-72s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        std::printf("    got \"%s\", want \"%s\"\n", got.c_str(), want);
        ++g_failures;
    }
}

const unsigned char kWestern[] = {0xe9, 0xc9, 0xfc, 0};
const sf::ExtraLetters kExtra{kWestern, 1252};

void Rules()
{
    Check(sf::MaxNameLength(5 + 31 + 1) == 50, "the longest name: 50 with the longest player name");
    Check(sf::MaxNameLength(17) == 50, "... 50 with the multiplayer folder");
    Check(sf::MaxNameLength(60) == 35, "... 100 - folder - 5 when the folder is longer");
    Check(sf::MaxNameLength(120) == 0, "... never below 0");
    const char *ok = "aZ09 -_()+=!,'";
    bool all = true;
    for (const char *p = ok; *p; ++p) {
        all = all && sf::Typable(static_cast<unsigned char>(*p), kExtra, 1252);
    }
    Check(all, "typable: letters, digits, space and - _ ( ) + = ! , '");
    const char *no = ".%#&@[]\\/:*?\"<>|;$^`{}~";
    bool none = true;
    for (const char *p = no; *p; ++p) {
        none = none && !sf::Typable(static_cast<unsigned char>(*p), kExtra, 1252);
    }
    Check(none, "not typable: . % # & @ [ ] and what Windows refuses");
    Check(sf::Typable(0xe9, kExtra, 1252), "an extra letter where the ANSI code page is the game's");
    Check(!sf::Typable(0xe9, kExtra, 950), "... not under another code page");
    Check(!sf::Typable(0xe8, kExtra, 1252), "... not a letter outside the game's table");
    Check(!sf::Typable(0xe9, sf::ExtraLetters{}, 1252), "... not without a table");
    Check(sf::Openable("my_city (v2)", 50), "openable: an ordinary name");
    Check(!sf::Openable("v1.2 city", 50), "not openable: a '.' (the game cuts the name there)");
    Check(!sf::Openable(std::string(51, 'a'), 50), "not openable: longer than the limit");
    Check(sf::Openable(std::string(50, 'a'), 50), "openable: exactly the limit");
    Check(!sf::Openable("", 50), "not openable: empty");
    Same(sf::Clean("  New   Atlantis. #2 ", kExtra, 1252, 50), "New Atlantis 2", "clean: trimmed, no doubled spaces, no . or #");
    Same(sf::Clean("Caf\xe9", kExtra, 1252, 50), "Caf\xe9", "clean: an extra letter kept under its code page");
    Same(sf::Clean("Caf\xe9", kExtra, 950, 50), "Caf", "... dropped under another");
    Same(sf::Clean("abcdef ghij", kExtra, 1252, 7), "abcdef", "clean: cut to the limit, no space at the end");
    Same(sf::Clean("...", kExtra, 1252, 50), "", "clean: nothing typable is empty");
    Check(sf::Matches("autosave_replay", "AUTO"), "filter: ignores case");
    Check(sf::Matches("my_city (v2)", "(v2"), "filter: anywhere in the name");
    Check(!sf::Matches("Athens", "thebes"), "filter: not held");
    Check(sf::Matches("Athens", ""), "filter: empty holds everything");
    Check(!sf::Matches("ab", "abc"), "filter: longer than the name");
}

FILETIME g_now; // one "now" for every file, so that equal ages are equal times

void Touch(const std::string &path, int minutesAgo)
{
    HANDLE h = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    const FILETIME now = g_now;
    ULARGE_INTEGER t;
    t.LowPart = now.dwLowDateTime;
    t.HighPart = now.dwHighDateTime;
    t.QuadPart -= static_cast<ULONGLONG>(minutesAgo) * 60ull * 10000000ull;
    FILETIME ft{t.LowPart, t.HighPart};
    SetFileTime(h, nullptr, nullptr, &ft);
    CloseHandle(h);
}

void Listing()
{
    const std::string dir = "test_save_files_tmp\\";
    GetSystemTimeAsFileTime(&g_now);
    CreateDirectoryA("test_save_files_tmp", nullptr);
    CreateDirectoryA("test_save_files_tmp\\folder.sav", nullptr);
    Touch(dir + "Athens.sav", 30);
    Touch(dir + "autosave_replay.SAV", 5);
    Touch(dir + "v1.2 city.sav", 10);
    Touch(dir + "bravo.sav", 30);
    Touch(dir + "other.savx", 1);
    Touch(dir + "backup.sav.bak", 1);
    Touch(dir + ".sav", 1);
    Touch(dir + std::string(51, 'L') + ".sav", 60);
    auto list = sf::List(dir, ".sav", 50, false);
    Check(list.size() == 5, "list: the .sav files only (not .savx, .sav.bak, \".sav\" or a folder)");
    sf::Sort(list, sf::Order::Newest);
    const bool newest = list.size() == 5 && list[0].shownName == "autosave_replay" && list[1].shownName == "v1.2 city" &&
                        list[2].shownName == "Athens" && list[3].shownName == "bravo" && list[4].shownName == std::string(51, 'L');
    Check(newest, "sort newest first; the same time by name, ignoring case");
    Check(list.size() == 5 && list[0].real == L"autosave_replay.SAV" &&
              list[0].shownFile == "autosave_replay.SAV" && list[0].gameFile == "autosave_replay.SAV" &&
              list[0].gameName == "autosave_replay", "the file's own name is kept (any case)");
    sf::Sort(list, sf::Order::Name);
    const bool byName = list.size() == 5 && list[0].shownName == "Athens" && list[1].shownName == "autosave_replay" &&
                        list[2].shownName == "bravo";
    Check(byName, "sort by name, ignoring case");
    bool open = true;
    for (const auto &e : list) {
        const bool want = !(e.shownName == "v1.2 city" || e.shownName.size() == 51);
        open = open && e.openable == want && e.gameName == (want ? e.shownName : "") && e.gameFile.empty() != want;
    }
    Check(open, "the names with a '.' or too long are listed but not openable");
    Check(sf::List("test_save_files_missing\\", ".sav", 50, true).empty(), "a folder that is not there: nothing");
    for (const char *f : {"Athens.sav", "autosave_replay.SAV", "v1.2 city.sav", "bravo.sav", "other.savx",
                          "backup.sav.bak", ".sav"}) {
        DeleteFileA((dir + f).c_str());
    }
    DeleteFileA((dir + std::string(51, 'L') + ".sav").c_str());
    RemoveDirectoryA("test_save_files_tmp\\folder.sav");
    RemoveDirectoryA("test_save_files_tmp");
}

// Files as Windows really has them: two that the ANSI functions may list under one name, one of the ANSI code page's own
// letters, and one whose name those functions cannot hold at all.
void RealNames()
{
    const std::wstring dir = L"test_save_files_real\\";
    CreateDirectoryW(L"test_save_files_real", nullptr);
    const std::wstring grave = L"\u00c0thens.sav", temple = L"\u5929\u795e.sav", thai = L"\u0e01.sav";
    // As long as the path of this folder leaves room for (Windows takes 259 letters in all): with 128 letters or more it
    // is, in a code page of two bytes a letter, too long for the ANSI functions (260 bytes with ".sav").
    constexpr size_t kPath = 259, kMost = 140, kFewest = 128;
    wchar_t here[1024];
    const DWORD length = GetFullPathNameW(dir.c_str(), 1024, here, nullptr);
    const size_t room = length + 4 < kPath ? std::min<size_t>(kPath - 4 - length, kMost) : 1;
    const std::wstring lengthy = std::wstring(room, L'\u5929') + L".sav";
    const bool tooLong = room >= kFewest;
    if (!tooLong) {
        std::printf("NOT TESTED: real names: one the ANSI functions cannot hold: this folder's path (%lu letters) leaves "
                    "room for %u letters, and it takes %u\n", length, static_cast<unsigned>(room), static_cast<unsigned>(kFewest));
    }
    const std::wstring names[] = {grave, L"Athens.sav", lengthy, temple, thai, L"Zakros.sav"};
    for (const std::wstring &n : names) {
        CloseHandle(CreateFileW((dir + n).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
    }
    const auto list = sf::List("test_save_files_real\\", ".sav", 50, false);
    auto find = [&](const std::wstring &n) {
        const sf::Entry *found = nullptr;
        for (const auto &e : list) {
            found = e.real == n ? &e : found;
        }
        return found;
    };
    bool all = list.size() == 6, given = true;
    for (const std::wstring &n : names) {
        const sf::Entry *e = find(n);
        all = all && e;
        // The game's name of a file, read as Windows reads it, is that file's; else the game is given none.
        given = given && e && e->openable == !e->gameFile.empty() && (!e->openable || core::save::file_names::Real(e->gameFile) == n);
    }
    Check(all, tooLong ? "real names: every file listed, also after one the ANSI functions cannot hold"
                     : "real names: every file listed");
    if (tooLong && (GetACP() == 932 || GetACP() == 936 || GetACP() == 949 || GetACP() == 950)) {
        // What the length is for: the ANSI functions end their list there; the last name comes after it.
        WIN32_FIND_DATAA found;
        const HANDLE h = FindFirstFileA("test_save_files_real\\*.sav", &found);
        int seen = h != INVALID_HANDLE_VALUE;
        while (h != INVALID_HANDLE_VALUE && FindNextFileA(h, &found)) {
            ++seen;
        }
        if (h != INVALID_HANDLE_VALUE) {
            FindClose(h);
        }
        Check(seen == 4, "real names: ... and that one does end the ANSI functions' list");
    }
    Check(given, "real names: the name for the game is that very file's, or none");
    std::string grave1;
    const sf::Entry *a = find(L"Athens.sav"), *g = find(grave), *t = find(thai);
    Check(a && a->openable && a->gameFile == "Athens.sav" && a->shownFile == "Athens.sav", "real names: Athens is Athens");
    Check(g && g->gameFile != "Athens.sav" && g->shownName == "\xc3\x80thens" &&
              g->openable == core::save::file_names::Exact(L"\u00c0thens", &grave1),
          "real names: one with a mark is not Athens; for the game only where the code page has it");
    Check(t && t->openable == (GetACP() == 65001 || GetACP() == 874), "real names: a letter the code page has not: not for the game");
    // With names that stand for the others: every file can be opened, and its name for the game is that very file's.
    namespace fn = core::save::file_names;
    const auto full = sf::List("test_save_files_real\\", ".sav", 50, true);
    bool every = full.size() == 6, same = true;
    for (const auto &e : full) {
        every = every && e.openable && fn::Real("test_save_files_real\\" + e.gameFile) == dir + e.real;
        for (const auto &was : list) {
            same = same && (was.real != e.real || !was.openable || was.gameFile == e.gameFile);
        }
    }
    Check(every, "real names: with names that stand for them, every file has one, and it is that file's");
    Check(same, "real names: ... a file the game can name keeps its own");
    const std::string there = "test_save_files_real\\";
    const std::string thaiGame = sf::GameName(there, "\xe0\xb8\x81", 50, true);
    Check(!thaiGame.empty() && fn::Real(there + thaiGame + ".sav") == dir + thai && sf::GameName(there, "Athens", 50, true) == "Athens",
          "name for the game: the file's own, or the one that stands for it");
    Check(sf::GameName(there, "\xe0\xb8\x81", 50, false).empty() == !(GetACP() == 65001 || GetACP() == 874),
          "name for the game: none where none may stand for it");
    Check(sf::GameName(there, "file-0123abcd", 50, true).empty() && !sf::Nameable("file-0123abcd", 50, 100),
          "name for the game: not one that looks like ours");
    Check(sf::Nameable("Athens", 50, 0) && !sf::Nameable("", 50, 100) && !sf::Nameable("Athens", 0, 100) &&
              sf::Nameable("\xe0\xb8\x81", 50, 1) &&
              sf::Nameable("\xe0\xb8\x81\xe0\xb8\x81", 50, 1) == (GetACP() == 65001 || GetACP() == 874) &&
              !sf::Nameable("a/\xe0\xb8\x81", 50, 100) && !sf::Nameable("a?", 50, 100) &&
              !sf::Nameable("..\\a", 50, 100) && sf::GameName(there, "..\\a", 50, true).empty(),
          "name for the game: whether there can be one");
    for (const std::wstring &n : names) {
        DeleteFileW((dir + n).c_str());
    }
    Check(RemoveDirectoryW(L"test_save_files_real") != 0, "real names: nothing left");
}

void Dates()
{
    Same(sf::FormatTime(1999, 12, 5, 14, 32, L"yyyy/M/d", L"tt hh:mm:ss"), "1999/12/5 02:32 PM", "Taiwan: yyyy/M/d, 12 hours");
    Same(sf::FormatTime(1999, 12, 5, 14, 32, L"M/d/yyyy", L"h:mm:ss tt"), "12/5/1999 2:32 PM", "US: M/d/yyyy, h tt");
    Same(sf::FormatTime(1999, 12, 5, 14, 32, L"dd/MM/yyyy", L"HH:mm:ss"), "05/12/1999 14:32", "UK: dd/MM/yyyy, 24 hours");
    Same(sf::FormatTime(1999, 12, 5, 9, 5, L"dd.MM.yyyy", L"H:mm:ss"), "05.12.1999 9:05", "Germany: dd.MM.yyyy, H");
    Same(sf::FormatTime(1999, 1, 2, 0, 7, L"yyyy-MM-dd", L"HH:mm"), "1999-01-02 00:07", "ISO with leading zeros");
    Same(sf::FormatTime(1999, 1, 2, 0, 7, L"d/M/yy", L"h:mm tt"), "2/1/99 12:07 AM", "two-digit year; midnight is 12 AM");
    Same(sf::FormatTime(1999, 12, 5, 12, 0, L"M/d/yyyy", L"h:mm tt"), "12/5/1999 12:00 PM", "noon is 12 PM");
    Same(sf::FormatTime(1999, 12, 5, 14, 32, L"d MMM yyyy", L"HH:mm"), "1999-12-05 14:32", "a month name: year-month-day");
    Same(sf::FormatTime(1999, 12, 5, 14, 32, L"gg y/M/d", L"HH:mm"), "1999-12-05 14:32", "an era: year-month-day");
    Same(sf::FormatTime(1999, 12, 5, 14, 32, L"yyyy'\x5e74'M", L"HH:mm"), "1999-12-05 14:32", "quoted text: year-month-day");
    Same(sf::FormatTime(1999, 12, 5, 14, 32, L"", L""), "1999-12-05 2:32 PM", "no patterns: year-month-day, 12 hours");
    Same(sf::FormatTime(1999, 12, 5, 14, 32, L"yyyy//M/d", L"HH:mm"), "1999-12-05 14:32", "two separators in a row");
}

void Recycle()
{
    Check(sf::ToRecycleBin(L"test_save_files_missing.sav") == sf::Removed::Failed,
          "recycle: a file that is not there: failed, nothing deleted");
    CreateDirectoryA("test_save_files_dir.sav", nullptr);
    Check(sf::ToRecycleBin(L"test_save_files_dir.sav") == sf::Removed::Failed, "recycle: a folder: failed, not deleted");
    RemoveDirectoryA("test_save_files_dir.sav");
    HANDLE h = CreateFileA("test_save_files_a1.sav", GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    CloseHandle(h);
    Check(sf::ToRecycleBin(L"test_save_files_a?.sav") == sf::Removed::Failed &&
              GetFileAttributesA("test_save_files_a1.sav") != INVALID_FILE_ATTRIBUTES,
          "recycle: a wildcard is refused; the file it matches stays");
    DeleteFileA("test_save_files_a1.sav");
    Check(!sf::Openable("caf?", 50) && !sf::Openable("a*", 50), "not openable: '?' or '*' (a name the listing could not spell)");
}

int g_shellCalls = 0;

// A program that extends the shell faults: with the file still there, or once it has gone.
void Faults(const wchar_t *)
{
    ++g_shellCalls;
    *static_cast<volatile int *>(nullptr) = 1;
}

void DeletesAndFaults(const wchar_t *file)
{
    ++g_shellCalls;
    DeleteFileW(file);
    *static_cast<volatile int *>(nullptr) = 1;
}

struct Outer {
    sf::Removed removed = sf::Removed::Recycled;
    bool wentOn = false;
};

void RecycleFaults()
{
    const char *f = "test_save_files_fault.sav";
    const wchar_t *wide = L"test_save_files_fault.sav";
    auto make = [&] { CloseHandle(CreateFileA(f, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr)); };
    auto there = [&] { return GetFileAttributesA(f) != INVALID_FILE_ATTRIBUTES; };
    static core::diag::Feature saves{"a save that is in place (the test's)"};
    make();
    sf::SetShellForTest(&Faults);
    Outer o;
    const bool ran = core::diag::Guarded(saves, [](void *p) {
        Outer &out = *static_cast<Outer *>(p);
        out.removed = sf::ToRecycleBin(L"test_save_files_fault.sav");
        out.wentOn = true;
    }, &o);
    Check(ran && o.wentOn && core::diag::Enabled(saves) && o.removed == sf::Removed::Failed && there() && g_shellCalls == 1,
          "recycle: the shell faults: only the move fails, the save around it goes on; the file stays");
    Check(sf::ToRecycleBin(wide) == sf::Removed::Failed && there() && g_shellCalls == 1,
          "recycle: ... the shell is not asked again in this run");
    CreateDirectoryA("test_save_files_ahead", nullptr);
    sf::SetRecycleBinAheadForTest(true);
    sf::LoadRecycleBinAhead("test_save_files_ahead\\");
    Check(!sf::WaitForRecycleBinAhead(60000) && g_shellCalls == 1, "recycle: ... nor its parts loaded ahead");
    // It is the first to ask the shell, on a thread of its own: a fault there must not end the game either.
    std::printf("(a fault on the thread that loads its parts: without a guard this program ends here)\n");
    sf::SetShellForTest(&Faults);
    sf::LoadRecycleBinAhead("test_save_files_ahead\\");
    Check(sf::WaitForRecycleBinAhead(60000) && g_shellCalls == 2, "recycle: a fault while its parts are loaded ahead: caught");
    Check(sf::ToRecycleBin(wide) == sf::Removed::Failed && there() && g_shellCalls == 2,
          "recycle: ... the shell is not asked again after that either");
    Check(RemoveDirectoryA("test_save_files_ahead"), "recycle: ... its empty file is gone");
    sf::SetShellForTest(&DeletesAndFaults);
    Check(sf::ToRecycleBin(wide) == sf::Removed::Recycled && !there(), "recycle: it faults once the file has gone: gone is said");
    sf::SetShellForTest(nullptr);
    DeleteFileA(f);
}

// The shell's parts loaded ahead: its own empty file made and gone again, every time it is asked for, nobody else's file touched.
void RecycleBinAhead()
{
    const char *const dir = "test_save_files_ahead\\", *const file = "test_save_files_ahead\\recycle_bin.tmp";
    auto there = [&] { return GetFileAttributesA(file) != INVALID_FILE_ATTRIBUTES; };
    sf::SetRecycleBinAheadForTest(false);
    sf::LoadRecycleBinAhead(dir);
    Check(!sf::WaitForRecycleBinAhead(0), "ahead: switched off: nothing started");
    sf::SetRecycleBinAheadForTest(true);
    sf::LoadRecycleBinAhead(dir); // the folder is not there
    Check(sf::WaitForRecycleBinAhead(60000), "ahead: a folder that is not there: ends by itself");
    CreateDirectoryA("test_save_files_ahead", nullptr);
    sf::LoadRecycleBinAhead(dir);
    const bool loaded = GetModuleHandleA("propsys.dll") != nullptr;
    Check(sf::WaitForRecycleBinAhead(60000) && !there(), "ahead: its file is gone again");
    std::printf("  propsys.dll loaded: before the end %d, after %d\n", loaded,
                GetModuleHandleA("propsys.dll") != nullptr);
    HANDLE h = CreateFileA(file, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    CloseHandle(h);
    sf::LoadRecycleBinAhead(dir);
    Check(sf::WaitForRecycleBinAhead(60000) && !there(), "ahead: again, over an empty one an earlier run left: gone");
    h = CreateFileA(file, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD wrote = 0;
    WriteFile(h, "x", 1, &wrote, nullptr);
    CloseHandle(h);
    sf::LoadRecycleBinAhead(dir);
    Check(sf::WaitForRecycleBinAhead(60000) && there(), "ahead: a file of that name with something in it: left alone");
    DeleteFileA(file);
    Check(RemoveDirectoryA("test_save_files_ahead"), "ahead: nothing left in the folder");
}

// Only with --recycle (by hand: it puts one small file into the user's Recycle Bin): a relative path recycled.
void RecycleForReal()
{
    const char *f = "test_save_files_recycle.sav";
    const wchar_t *wide = L"test_save_files_recycle.sav";
    HANDLE h = CreateFileA(f, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    CloseHandle(h);
    const sf::Removed r = sf::ToRecycleBin(wide);
    Check(r == sf::Removed::Recycled && GetFileAttributesA(f) == INVALID_FILE_ATTRIBUTES,
          "recycle (--recycle): a relative path goes into the Recycle Bin");
    DeleteFileA(f);
}

} // namespace

int main(int argc, char **argv)
{
    core::diag::InstallExceptionLog();
    Rules();
    Listing();
    RealNames();
    Dates();
    Recycle();
    RecycleFaults();
    RecycleBinAhead();
    if (argc > 1 && std::strcmp(argv[1], "--recycle") == 0) {
        RecycleForReal();
    }
    std::printf("%s (%d failure(s))\n", g_failures ? "FAILED" : "PASSED", g_failures);
    return g_failures ? 1 : 0;
}
