// Offline test of core/save/file_names and core/save/plain_name (no DLL, no game): which names a code page has exactly
// (a table for the code pages of western Europe, central Europe, Taiwan, China, Japan, Korea and UTF-8), a folder's
// separator where a letter's second byte is one, the names that stand for a file the game cannot name (given, found again
// in another run, refused when not certain), and the English name offered for a city. Makes and removes
// test_save_names_tmp\.
#include "core/save/file_names.h"
#include "core/save/plain_name.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>

namespace fn = core::save::file_names;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-78s %s\n", what, ok ? "ok" : "FAILED");
    g_failures += ok ? 0 : 1;
}

constexpr unsigned kPages[] = {1252, 1250, 950, 936, 932, 949, 65001};
constexpr int kPageCount = sizeof(kPages) / sizeof(kPages[0]);

// Names, and the pages that have them exactly (in kPages' order).
struct Row {
    const wchar_t *name;
    const char *what;
    bool in[kPageCount];
};
const Row kRows[] = {
    {L"Athens", "Athens", {true, true, true, true, true, true, true}},
    {L"my_city (v2)", "my_city (v2)", {true, true, true, true, true, true, true}},
    {L"\u00c0thens", "A grave + thens", {true, false, false, false, false, false, true}},
    {L"Caf\u00e9", "Caf + e acute", {true, true, false, true, false, false, true}},
    {L"\u0141\u00f3d\u017a", "Lodz in Polish", {false, true, false, false, false, false, true}},
    {L"\u5929\u58c7", "Temple of Heaven, traditional", {false, false, true, true, true, true, true}},
    {L"\u5929\u575b", "Temple of Heaven, simplified", {false, false, false, true, false, false, true}},
    {L"\u30a2\u30c6\u30cd", "Athens in Japanese", {false, false, false, true, true, true, true}},
    {L"\uc544\ud14c\ub124", "Athens in Korean", {false, false, false, false, false, true, true}},
    {L"\u0e01", "a Thai letter", {false, false, false, false, false, false, true}},
    {L"\U0001f3db", "a picture (two units of UTF-16)", {false, false, false, false, false, false, true}},
    {L"a\uff21", "a full-width A", {false, false, true, true, true, true, true}},
    {L"a\u2019b", "a curly quote", {true, true, true, true, true, true, true}},
};

void Tables()
{
    for (const Row &r : kRows) {
        std::string wrong;
        for (int i = 0; i < kPageCount; ++i) {
            std::string bytes = "x";
            const bool exact = fn::Exact(r.name, &bytes, kPages[i]);
            // Whatever the table says: bytes given are this name read back, and none are given otherwise.
            const bool sound = exact ? fn::FromAnsi(bytes, kPages[i]) == r.name : bytes.empty();
            if (exact != r.in[i] || !sound) {
                wrong += " " + std::to_string(kPages[i]);
            }
        }
        char what[128];
        std::snprintf(what, sizeof(what), "exact: %s%s%s", r.what, wrong.empty() ? "" : ": wrong under", wrong.c_str());
        Check(wrong.empty(), what);
    }
    std::string bytes;
    Check(!fn::Exact(L"", &bytes) && bytes.empty(), "exact: no name");
    Check(!fn::Exact(std::wstring(L"a\xd800"), &bytes, 65001), "exact: half of a pair is no name, not even in UTF-8");
    // The names Windows would make of them, which are other files' names.
    char as[16] = "";
    WideCharToMultiByte(950, 0, L"\u00c0thens", -1, as, sizeof(as), nullptr, nullptr);
    std::printf("  code page 950 writes \\u00c0thens as \"%s\"\n", as);
    Check(std::string(as) == "Athens" || as[0] == '?', "... Windows writes another name for it, which Exact refuses");
}

void Folders()
{
    Check(fn::WithSeparator("Save\\Olaf") == "Save\\Olaf\\", "folder: a separator added");
    Check(fn::WithSeparator("Save\\Olaf\\") == "Save\\Olaf\\" && fn::WithSeparator("Save/") == "Save/",
          "folder: one that is there stays the only one");
    Check(fn::WithSeparator("").empty(), "folder: none stays none");
    // The second byte of this letter is the separator's in code page 950.
    const std::string own = "Save\\\xb3\x5c";
    Check(fn::WithSeparator(own, 950) == own + "\\", "folder: a letter whose second byte is the separator's: one added");
    Check(fn::WithSeparator(own + "\\", 950) == own + "\\", "folder: ... and only one");
    Check(fn::WithSeparator(own, 1252) == own, "folder: the same bytes in a code page of one byte a letter: it is one");
}

std::string Bytes(const wchar_t *name, unsigned page)
{
    char b[64] = "";
    WideCharToMultiByte(page, 0, name, -1, b, sizeof(b), nullptr, nullptr);
    return b;
}

void Names()
{
    using core::save::plain_name::Plain;
    const struct {
        std::string city;
        const char *want, *what;
    } rows[] = {
        {"Athens", "Athens", "Athens"},
        {"Lin'an", "Lin'an", "Lin'an"},
        {"New  Sparta ", "New  Sparta ", "spaces are the save window's to clean"},
        {"Sparta 2 (old)", "Sparta 2 (old)", "digits and brackets"},
        {Bytes(L"Krak\u00f3w", 1252), "Krakow", "Krakow with its mark, Windows-1252"},
        {Bytes(L"\u0141\u00f3d\u017a", 1250), "Lodz", "Lodz with its marks, Windows-1250"},
        {Bytes(L"Krak\u00f3w", CP_UTF8), "Krakow", "Krakow with its mark, UTF-8"},
        {Bytes(L"\u0141\u00f3d\u017a", CP_UTF8), "Lodz", "Lodz with its marks, UTF-8"},
        {Bytes(L"V\u7dcf 1", CP_UTF8), "City", "a letter beside a Japanese one, UTF-8"},
        {Bytes(L"Stra\u00dfburg", 1252), "Strassburg", "a letter that is two in English"},
        {Bytes(L"\u00c6gina", 1252), "AEgina", "a capital that is two"},
        {Bytes(L"\u5929\u58c7", 950), "City", "Chinese in Big5"},
        {Bytes(L"\u5929\u575b", 936), "City", "Chinese in GBK"},
        {Bytes(L"\u5929\u58c7", CP_UTF8), "City", "Chinese in UTF-8"},
        {Bytes(L"\u5929\u58c7", 950) + " 2", "City", "Chinese and a number: not the number alone"},
        {Bytes(L"\u5929", 950), "City", "one Chinese letter"},
        {Bytes(L"\u9ad4", 950) + " 2", "City", "one whose bytes are both letters, and a number"},
        {"New \xe9\xe8\xea\xe9", "City", "four small letters with marks in a row: two Chinese ones"},
        {"New " + Bytes(L"\u57ce", 936), "City", "one that would put a capital inside a word"},
        {Bytes(L"\u00c9lan Vital", 1252), "Elan Vital", "a capital with its mark at the start"},
        {Bytes(L"NEW \u00c9L\u00c9A", 1252), "NEW ELEA", "capitals with their marks among capitals"},
        {Bytes(L"\u30a2\u30c6\u30cd", 932), "City", "Japanese"},
        {Bytes(L"\uc544\ud14c\ub124", 949), "City", "Korean"},
        {"...", "City", "no letter"},
        {"    ", "City", "only spaces"},
        {"1999", "1999", "a number"},
        {"", "", "no city"},
        {std::string(32, '\xb3'), "City", "32 bytes that are no name"},
    };
    for (const auto &r : rows) {
        const std::string got = Plain(r.city);
        char what[128];
        std::snprintf(what, sizeof(what), "city: %s: \"%s\"", r.what, got.c_str());
        Check(got == r.want, what);
        for (const char c : got) {
            if (static_cast<unsigned char>(c) >= 0x80) {
                Check(false, "city: only ASCII");
            }
        }
    }
}

const std::wstring kTmp = L"test_save_names_tmp\\";
const std::string kTmpGame = "test_save_names_tmp\\";

void Put(const std::wstring &name)
{
    CloseHandle(CreateFileW((kTmp + name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
}

// Two names of three letters each that are given the same digits (a name is made from its letters by FNV-1a).
bool TwoAlike(std::wstring *a, std::wstring *b)
{
    const auto name = [](uint32_t i) {
        return std::wstring{static_cast<wchar_t>(0x4e00 + i % 20000), static_cast<wchar_t>(0x4e00 + i / 20000 * 7),
                            static_cast<wchar_t>(0x5000 + i % 311)};
    };
    std::unordered_map<uint32_t, uint32_t> seen;
    for (uint32_t i = 0; i < 1000000; ++i) {
        uint32_t h = 2166136261u;
        for (const wchar_t c : name(i)) {
            h = (h ^ (c & 0xffu)) * 16777619u;
            h = (h ^ (static_cast<uint32_t>(c) >> 8)) * 16777619u;
        }
        const auto put = seen.emplace(h, i);
        if (!put.second) {
            *a = name(put.first->second);
            *b = name(i);
            return true;
        }
    }
    return false;
}

void StandIns()
{
    CreateDirectoryW(L"test_save_names_tmp", nullptr);
    const std::wstring thai = L"\u0e01\u0e02", other = L"\u0e01\u0e03", accent = L"\u00c9\u0e01";
    Put(thai + L".sav");
    Put(other + L".svx");
    const std::string a = fn::StandIn(kTmpGame, thai), b = fn::StandIn(kTmpGame, other);
    Check(a.size() == 13 && b.size() == 13 && a != b && fn::IsStandIn(a) && fn::IsStandIn(kTmpGame + a + ".sav") &&
              fn::IsStandIn(kTmpGame + a + ".SVX"), "stand-in: two names, two of ours, known as such");
    Check(fn::StandIn(kTmpGame, thai) == a, "stand-in: the same one every time");
    Check(fn::Real(kTmpGame + a + ".sav") == kTmp + thai + L".sav" && fn::Real(kTmpGame + b + ".svx") == kTmp + other + L".svx",
          "stand-in: each finds its own file");
    Check(fn::Real(kTmpGame + a + ".svx") == kTmp + thai + L".svx", "stand-in: ... also one that is still to be written");
    for (const char *tail : {".svx.part", ".sav.part", ".svx.tmp", ".svc", ".txt"}) {
        Check(!fn::IsStandIn(a + tail) && fn::Real(kTmpGame + a + tail) == kTmp + fn::FromAnsi(a + tail),
              "stand-in: a file of ours beside it keeps the name it has");
    }
    for (const char *no : {"file-1234567", "file-123456789", "file-1234567g", "File_12345678", "xfile-12345678", "", "file-"}) {
        Check(!fn::IsStandIn(no), "stand-in: another name is none");
    }
    Check(fn::Shown(kTmpGame + a + ".sav") == fn::Utf8(kTmp + thai + L".sav"), "stand-in: shown as the file's own name");

    // Another run: the game kept only the name.
    fn::ForgetForTest();
    Check(fn::Real(kTmpGame + b + ".svx") == kTmp + other + L".svx" && fn::Real(kTmpGame + a + ".sav") == kTmp + thai + L".sav",
          "stand-in: another run finds the same files");
    fn::ForgetForTest();
    DeleteFileW((kTmp + thai + L".sav").c_str());
    Check(fn::Real(kTmpGame + a + ".sav") == kTmp + fn::FromAnsi(a) + L".sav", "stand-in: another run, the file gone: no other file");
    Check(fn::StandIn(kTmpGame, L"\u00e9\u0e01") == fn::StandIn(kTmpGame, accent),
          "stand-in: the same file name in small and capital letters: the same one");

    // What a run that ended too soon left goes; no save, and no file of another name.
    const wchar_t *const left[] = {L".sav.part", L".sav.part.tmp", L".svx.part", L".SVX.PART.TMP"};
    const wchar_t *const stay[] = {L".sav", L".svx", L".svx.bak", L".part", L".sav.party"};
    const std::wstring stem = fn::FromAnsi(a);
    for (const wchar_t *t : left) {
        Put(stem + t);
    }
    for (const wchar_t *t : stay) {
        Put(stem + t);
    }
    Put(L"file-othernam.svx.part");
    Put(thai + L".sav.part");
    fn::DropLeftOver(kTmpGame);
    const auto here = [](const std::wstring &name) { return GetFileAttributesW((kTmp + name).c_str()) != INVALID_FILE_ATTRIBUTES; };
    bool gone = true, kept = here(L"file-othernam.svx.part") && here(thai + L".sav.part");
    for (const wchar_t *t : left) {
        gone = gone && !here(stem + t);
    }
    for (const wchar_t *t : stay) {
        kept = kept && here(stem + t);
        DeleteFileW((kTmp + stem + t).c_str());
    }
    DeleteFileW((kTmp + L"file-othernam.svx.part").c_str());
    DeleteFileW((kTmp + thai + L".sav.part").c_str());
    Check(gone, "stand-in: what a run that ended too soon left is deleted");
    Check(kept, "stand-in: ... no save, and no file of another name");

    // A file that has such a name itself.
    Put(fn::FromAnsi(b) + L".sav");
    Check(fn::StandIn(kTmpGame, other).empty(), "stand-in: a file has it as its own name: none is given");
    fn::ForgetForTest();
    Check(fn::Real(kTmpGame + b + ".sav") == kTmp + fn::FromAnsi(b) + L".sav", "stand-in: ... that file is that file");
    DeleteFileW((kTmp + fn::FromAnsi(b) + L".sav").c_str());
    fn::StandIn(kTmpGame, other);
    Put(fn::FromAnsi(b) + L".sav");
    Check(fn::Real(kTmpGame + b + ".svx").empty() && fn::Real(kTmpGame + b + ".sav").empty(),
          "stand-in: ... which came after it was given: neither file");
    DeleteFileW((kTmp + fn::FromAnsi(b) + L".sav").c_str());
    DeleteFileW((kTmp + other + L".svx").c_str());

    // Two names that would have the same one.
    fn::ForgetForTest();
    std::wstring one, two;
    const bool found = TwoAlike(&one, &two);
    Put(one + L".sav");
    Put(two + L".sav");
    const std::string first = fn::StandIn(kTmpGame, one);
    Check(found && !first.empty() && fn::StandIn(kTmpGame, two).empty() && fn::StandIn(kTmpGame, one).empty() &&
              fn::Real(kTmpGame + first + ".sav").empty(), "stand-in: two names with the same one: neither file");
    fn::ForgetForTest();
    Check(fn::Real(kTmpGame + first + ".sav").empty(), "stand-in: ... nor in another run");
    DeleteFileW((kTmp + one + L".sav").c_str());
    DeleteFileW((kTmp + two + L".sav").c_str());

    // In a folder whose path is so long that the files for a moment have no room: none.
    {
        wchar_t here[MAX_PATH];
        const int length = static_cast<int>(GetFullPathNameW(L"x", MAX_PATH, here, nullptr)) - 1;
        const int longest = MAX_PATH - 1 - 26 - length; // "file-12345678.svx.part.tmp"
        const std::string fits = std::string(static_cast<size_t>(longest - 1), 'd') + "\\", over = "d" + fits;
        Check(fn::StandInRoom(fits) == 22 && fn::StandInRoom(over) == 0 && !fn::StandIn(fits, L"\u0e01").empty() &&
                  fn::StandIn(over, L"\u0e01").empty(),
              "stand-in: a folder without room for the files for a moment: none");
        fn::ForgetForTest();
    }

    // The longest name whose file Windows' functions still open.
    fn::ForgetForTest();
    const int room = fn::StandInRoom(kTmpGame);
    const std::wstring most(static_cast<size_t>(room), L'\u0e01');
    HANDLE h = CreateFileW((kTmp + most + L".sav").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    Check(room > 20 && h != INVALID_HANDLE_VALUE, "stand-in: a name as long as the folder has room for: a file");
    CloseHandle(h);
    DeleteFileW((kTmp + most + L".sav").c_str());
    Check(!fn::StandIn(kTmpGame, most).empty() && fn::StandIn(kTmpGame, most + L"\u0e01").empty() && fn::StandIn(kTmpGame, L"").empty(),
          "stand-in: one letter longer, or none: none is given");
    Check(RemoveDirectoryW(L"test_save_names_tmp") != 0, "stand-in: nothing left");
}

} // namespace

int main()
{
    std::printf("the ANSI code page: %u\n", GetACP());
    Tables();
    Folders();
    StandIns();
    Names();
    std::printf("%s (%d failure(s))\n", g_failures ? "FAILED" : "PASSED", g_failures);
    return g_failures ? 1 : 0;
}
