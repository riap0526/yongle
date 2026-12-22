// Offline test of core/lang (no DLL, no game files): the checks of a language's text files against the English ones
// (made-up files of the games' layouts), pack.ini, the choice of a folder, and the redirection of the game's file
// names in a languages folder of the test's own (makes and removes test_lang_tmp\).
#include "core/lang/eng_check.h"
#include "core/lang/glyphs.h"
#include "core/lang/pack.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// glyphs.cpp's Attach hashes the font files (core/platform/exe_identity, which needs the output and the game
// info); these tests never attach, so the hash is a stand-in that reads nothing.
namespace core::exe {
bool Sha256File(const wchar_t *, char *, std::uint64_t *)
{
    return false;
}
} // namespace core::exe

namespace {

using namespace core::lang;

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-78s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

void Put32(std::string &s, size_t at, uint32_t v)
{
    std::memcpy(&s[at], &v, 4);
}

// A text file in the games' layout: groups[g] = the strings of group g (only the first few groups used).
std::string MakeText(const std::vector<std::vector<std::string>> &groups, const char *title = "Test textfile")
{
    std::string s(0x1f5c, '\0');
    std::memcpy(&s[0], title, std::strlen(title));
    std::string strings;
    uint32_t total = 0, used = 0;
    for (size_t g = 0; g < groups.size(); ++g) {
        Put32(s, 0x1c + 8 * g, static_cast<uint32_t>(strings.size()));
        Put32(s, 0x1c + 8 * g + 4, static_cast<uint32_t>(groups[g].size()));
        for (const std::string &t : groups[g]) {
            strings += t;
            strings += '\0';
        }
        total += static_cast<uint32_t>(groups[g].size());
        used += groups[g].empty() ? 0 : 1;
    }
    Put32(s, 16, used);
    Put32(s, 20, total);
    Put32(s, 24, 1234); // a word count: not compared
    return s + strings;
}

// A messages file in the games' layout: messages[m] = title, subtitle, body ("" = none).
std::string MakeMessages(const std::vector<std::vector<std::string>> &messages)
{
    std::string s(0x13898, '\0');
    std::memcpy(&s[0], "Test MM file.", 13);
    Put32(s, 16, 1000);
    Put32(s, 20, 980);
    std::string strings(1, '\0');
    for (size_t m = 0; m < messages.size(); ++m) {
        for (size_t f = 0; f < 3; ++f) {
            if (!messages[m][f].empty()) {
                Put32(s, 0x18 + 80 * m + 0x44 + 4 * f, static_cast<uint32_t>(strings.size()));
                strings += messages[m][f];
                strings += '\0';
            }
        }
    }
    return s + strings;
}

void Texts()
{
    const std::string english = MakeText({{"Pause", "Game paused"}, {}, {"Farm", "Fishery", "Hunter"}});
    Check(CheckText(english, english).ok, "text: the English file against itself");
    Check(CheckText(MakeText({{"Pauze", "Spel gepauzeerd"}, {}, {"Boerderij", "Visserij", "Jager"}}), english).ok,
          "text: other strings, the same groups and counts");
    Verdict v = CheckText(MakeText({{"Pauze", "Spel gepauzeerd"}, {}, {"Boerderij", "Visserij"}}), english);
    Check(!v.ok && v.why.find("2 groups and 4 strings") != std::string::npos,
          "text: fewer strings in all: not used");
    v = CheckText(MakeText({{"Pauze", "Spel gepauzeerd", "Extra"}, {}, {"Boerderij", "Visserij"}}), english);
    Check(!v.ok && v.why.find("group 0 has 3 strings, the English file 2") != std::string::npos,
          "text: the same total, a group with more strings: not used, the group named");
    v = CheckText(MakeText({{"Pause", "Game paused"}, {}, {"Farm", "Fishery", "Hunter"}}, "Other textfile"), english);
    Check(!v.ok && v.why.find("title") != std::string::npos, "text: another title: not used");
    std::string cut = MakeText({{"Pauze", "Spel gepauzeerd"}, {}, {"Boerderij", "Visserij", "Jager"}});
    cut.resize(cut.size() - 3); // the last string without its end
    v = CheckText(cut, english);
    Check(!v.ok && v.why.find("group 2 runs past") != std::string::npos, "text: strings past the file's end: not used");
    std::string farOff = MakeText({{"Pauze", "Spel gepauzeerd"}, {}, {"Boerderij", "Visserij", "Jager"}});
    Put32(farOff, 0x1c + 8 * 500, 0x7fffffff); // an unused group's offset outside the strings
    v = CheckText(farOff, english);
    Check(!v.ok && v.why.find("group 500 starts after") != std::string::npos,
          "text: an unused group's offset past the end: not used");
    Check(!CheckText(std::string(100, 'x'), english).ok, "text: a file shorter than the index: not used");
    Check(!CheckText(english, std::string(10, 'x')).ok, "text: an English file too short: not used");
}

void Messages()
{
    const std::string english = MakeMessages({{"Fire", "", "A house burned"}, {"Riot", "In the city", "Angry people"}});
    Check(CheckMessages(english, english).ok, "messages: the English file against itself");
    Check(CheckMessages(MakeMessages({{"Brand", "", "Een huis"}, {"Oproer", "In de stad", "Boze mensen"}}), english).ok,
          "messages: other strings");
    std::string bad = MakeMessages({{"Brand", "", "Een huis"}});
    Put32(bad, 0x18 + 80 * 7 + 0x48, 0x100000); // a subtitle past the end
    Verdict v = CheckMessages(bad, english);
    Check(!v.ok && v.why.find("message 7") != std::string::npos, "messages: an offset past the end: not used");
    std::string counts = MakeMessages({{"Brand", "", "Een huis"}});
    Put32(counts, 20, 970);
    Check(!CheckMessages(counts, english).ok, "messages: other counts: not used");
}

void Keyed()
{
    const std::string english = "; event messages\r\n"
                                "PHRASE_fire \"A fire!\"\r\n"
                                "PHRASE_flood \"The river \\\r\nrises\"   ; a comment \"with quotes\"\r\n"
                                "PHRASE_peace\t\"Peace; at last\"\r\n";
    const std::vector<std::string> names = KeyedNames(english);
    Check(names.size() == 3 && names[0] == "PHRASE_fire" && names[1] == "PHRASE_flood" && names[2] == "PHRASE_peace",
          "event messages: names read as the game reads them (comments, ';' in a sentence)");
    Check(CheckKeyed("phrase_PEACE \"Vrede\"\nPHRASE_fire \"Brand!\"\nPHRASE_flood \"Hoogwater\"\nPHRASE_extra \"x\"\n",
                     english)
              .ok,
          "event messages: every English name (another case, another order, one more)");
    Verdict v = CheckKeyed("PHRASE_fire \"Brand!\"\nPHRASE_peace \"Vrede\"\n", english);
    Check(!v.ok && v.why.find("1 names") != std::string::npos && v.why.find("PHRASE_flood") != std::string::npos,
          "event messages: a missing name: not used, the name in the log");
}

void Packs()
{
    Check(ReadPack("[pack]\nformat = 1\nname = Nederlands\n", "zeus").ok, "pack.ini: format 1");
    Check(ReadPack("[pack]\nformat = 1\nencoding = 1252\ngame = Zeus\n", "zeus").ok,
          "pack.ini: encoding 1252, this game (any case)");
    Check(!ReadPack("[pack]\nname = x\n", "zeus").ok, "pack.ini: no format: not used");
    Check(!ReadPack("[pack]\nformat = 2\n", "zeus").ok, "pack.ini: an unknown format: not used");
    Check(!ReadPack("[pack]\nformat = 1\nencoding = 1250\n", "zeus").ok, "pack.ini: encoding 1250: not used");
    Check(!ReadPack("[pack]\nformat = 1\ngame = emperor\n", "zeus").ok, "pack.ini: the other game: not used");
    Check(!ReadPack("[other]\nformat = 1\n", "zeus").ok, "pack.ini: format outside [pack]: not used");
    Check(FolderNameUsable("nl") && FolderNameUsable("zh-TW") && FolderNameUsable("pt_BR"), "folder names: codes");
    Check(!FolderNameUsable("") && !FolderNameUsable("a b") && !FolderNameUsable("..") &&
              !FolderNameUsable("fran\xe7" "ais"),
          "folder names: empty, spaces, dots, accents: not used");
    Check(ChooseFolder({"nl"}, "en-US") == 0, "choice: the only one");
    Check(ChooseFolder({"de", "nl"}, "nl-NL") == 1, "choice: several: Windows' language's first part");
    Check(ChooseFolder({"nl", "NL-be"}, "nl-BE") == 1, "choice: several: Windows' whole language first (any case)");
    Check(ChooseFolder({"de", "fr"}, "nl-NL") == -1, "choice: several, none Windows': none");
    Check(ChooseFolder({}, "nl-NL") == -1, "choice: none usable: none");
}

const char kTmp[] = "test_lang_tmp\\";

void WriteFile(const std::string &path, const std::string &data)
{
    std::FILE *f = std::fopen(path.c_str(), "wb");
    if (f) {
        std::fwrite(data.data(), 1, data.size(), f);
        std::fclose(f);
    }
}

void RemoveTree(const std::string &dir)
{
    WIN32_FIND_DATAA d;
    HANDLE h = FindFirstFileA((dir + "*").c_str(), &d);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!std::strcmp(d.cFileName, ".") || !std::strcmp(d.cFileName, "..")) {
                continue;
            }
            const std::string p = dir + d.cFileName;
            if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                RemoveTree(p + "\\");
            }
            else {
                DeleteFileA(p.c_str());
            }
        } while (FindNextFileA(h, &d));
        FindClose(h);
    }
    RemoveDirectoryA(dir.c_str());
}

void Folder()
{
    const GameFile files[] = {{"Game_Text.eng", FileKind::Text},
                              {"Game_MM.eng", FileKind::Messages},
                              {"Model\\Game eventmsg.txt", FileKind::Keyed}};
    const GameFiles game{"zeus", files, 3};
    const std::string base = kTmp;
    RemoveTree(base);
    CreateDirectoryA(kTmp, nullptr);
    CreateDirectoryA((base + "Model").c_str(), nullptr);
    WriteFile(base + "Game_Text.eng", MakeText({{"Pause", "Game paused"}, {"Farm"}}));
    WriteFile(base + "Game_MM.eng", MakeMessages({{"Fire", "", "A house burned"}}));
    WriteFile(base + "Model\\Game eventmsg.txt", "PHRASE_fire \"A fire!\"\n");

    Setup(game, base, "nl-NL");
    Check(Current().empty() && Redirect("Game_Text.eng") == nullptr, "folder: no languages folder: the game's files");

    CreateDirectoryA((base + "languages").c_str(), nullptr);
    const std::string nl = base + "languages\\nl\\";
    CreateDirectoryA(nl.c_str(), nullptr);
    CreateDirectoryA((nl + "Model").c_str(), nullptr);
    WriteFile(nl + "Game_Text.eng", MakeText({{"Pauze", "Spel gepauzeerd"}, {"Boerderij"}}));
    WriteFile(nl + "Game_MM.eng", MakeMessages({{"Brand", "", "Een huis brandde"}}));
    WriteFile(nl + "Model\\Game eventmsg.txt", "PHRASE_FIRE \"Brand!\"\n");
    Setup(game, base, "en-US");
    Check(Current().empty(), "folder: a folder without pack.ini: not used");

    WriteFile(nl + "pack.ini", "[pack]\r\nformat = 1\r\nname = Nederlands\r\n");
    Setup(game, base, "en-US");
    Check(Current() == "nl", "folder: with pack.ini: used (the only one, whatever Windows' language)");
    const char *text = Redirect("game_text.ENG");
    Check(text && std::string(text) == nl + "Game_Text.eng", "folder: the text file redirected (name in any case)");
    Check(Redirect("Game_Text.eng") == text, "folder: ... the same answer the second time");
    const char *mm = Redirect("Game_MM.eng");
    Check(mm && std::string(mm) == nl + "Game_MM.eng", "folder: the messages file redirected");
    const char *keyed = Redirect("Model\\Game eventmsg.txt");
    Check(keyed && std::string(keyed) == nl + "Model\\Game eventmsg.txt", "folder: the event messages redirected");
    Check(Redirect("") == nullptr && Redirect("Other.eng") == nullptr, "folder: other names: as they are");

    // A text file of another version: the English one; the others still the language's.
    WriteFile(nl + "Game_Text.eng", MakeText({{"Pauze"}, {"Boerderij"}}));
    Setup(game, base, "en-US");
    Check(Redirect("Game_Text.eng") == nullptr, "folder: a text file with other counts: the English one");
    Check(Redirect("Game_MM.eng") != nullptr, "folder: ... the messages still the language's");
    DeleteFileA((nl + "Game_MM.eng").c_str());
    Setup(game, base, "en-US");
    Check(Redirect("Game_MM.eng") == nullptr, "folder: a file the language does not have: the English one");

    // Two languages: Windows' language decides; a broken pack.ini is not counted.
    const std::string de = base + "languages\\de\\";
    CreateDirectoryA(de.c_str(), nullptr);
    WriteFile(de + "pack.ini", "[pack]\nformat = 1\n");
    WriteFile(de + "Game_MM.eng", MakeMessages({{"Feuer", "", "Ein Haus"}}));
    Setup(game, base, "de-DE");
    Check(Current() == "de", "folder: two languages: Windows' one");
    Setup(game, base, "fr-FR");
    Check(Current().empty(), "folder: two languages, neither Windows': none");
    WriteFile(de + "pack.ini", "[pack]\nformat = 1\ngame = emperor\n");
    Setup(game, base, "fr-FR");
    Check(Current() == "nl", "folder: the other one for another game: the only usable one");
    const std::string bad = base + "languages\\bad name\\";
    CreateDirectoryA(bad.c_str(), nullptr);
    WriteFile(bad + "pack.ini", "[pack]\nformat = 1\n");
    Setup(game, base, "fr-FR");
    Check(Current() == "nl", "folder: a folder name with a space: not counted");

    RemoveTree(base);
}

// The letter tables (core/lang/glyphs.h Changes) on a made-up table with Zeus's values for the letters concerned.
void Glyphs()
{
    using namespace core::lang::glyphs;
    unsigned char table[224] = {};
    auto at = [&](unsigned char c) -> unsigned char & { return table[c - 0x20]; };
    at('a') = 1;
    at(0xe0) = 120; // à -> Ó (wrong)
    at(0xe2) = 84;  // â
    at(0xe8) = 87;  // è
    at(0xea) = 88;  // ê
    at(0xec) = 91;
    at(0xee) = 92;
    at(0xf2) = 95;
    at(0xf4) = 96;
    at(0xf9) = 99;
    at(0xfb) = 100;
    at(0xc8) = 116; // È
    at(0xca) = 115; // Ê
    at(0xd2) = 122; // Ò
    at(0xd4) = 121; // Ô
    at(0xe4) = 102; // ä -> Ñ (wrong)
    const Fix fixes[] = {{0xe0, 83}, {0xe4, 81}};
    Change c[kMaxChanges];
    auto value = [&](int n, unsigned char ch) {
        for (int i = 0; i < n; ++i) {
            if (c[i].index == ch - 0x20) {
                return static_cast<int>(c[i].value);
            }
        }
        return -1; // not changed
    };
    int n = Changes(table, nullptr, 0, 0, c);
    Check(n == 0, "glyphs: no fixes, no switches: nothing changes");
    n = Changes(table, fixes, 2, 0, c);
    Check(n == 2 && value(n, 0xe0) == 83 && value(n, 0xe4) == 81, "glyphs: the fixes alone");
    n = Changes(table, fixes, 2, kLower, c);
    Check(value(n, 0xe0) == 84 && value(n, 0xe2) == 83 && value(n, 0xe8) == 88 && value(n, 0xea) == 87 &&
              value(n, 0xec) == 92 && value(n, 0xee) == 91 && value(n, 0xf2) == 96 && value(n, 0xf4) == 95 &&
              value(n, 0xf9) == 100 && value(n, 0xfb) == 99 && value(n, 0xe4) == 81 && value(n, 0xc8) == -1,
          "glyphs: lower case switched: the five pairs exchanged on the fixed values, capitals as they are");
    n = Changes(table, nullptr, 0, kCapitalE | kCapitalO, c);
    Check(n == 4 && value(n, 0xc8) == 115 && value(n, 0xca) == 116 && value(n, 0xd2) == 121 && value(n, 0xd4) == 122,
          "glyphs: capital E and O switched");
    // Which characters have an image never changes (the per-string functions only ask that).
    bool same = true;
    for (unsigned s = 0; s < 8; ++s) {
        n = Changes(table, fixes, 2, s, c);
        for (int i = 0; i < n; ++i) {
            same = same && (c[i].value != 0) == (table[c[i].index] != 0);
        }
    }
    Check(same, "glyphs: every combination: the same characters have an image");
    // The heights.
    Check(PlainLetter(0xe0) == 'a' && PlainLetter(0xe6) == 'a' && PlainLetter(0xca) == 'E' && PlainLetter(0xd4) == 'O' &&
              PlainLetter(0x8c) == 'O' && PlainLetter(0xdc) == 'U' && PlainLetter(0xf1) == 'n',
          "glyphs: plain letters of à, æ, Ê, Ô, Œ, Ü, ñ");
    Check(PlainLetter('a') == 0 && PlainLetter(0xe7) == 0 && PlainLetter(0xc7) == 0 && PlainLetter(0xbf) == 0 &&
              PlainLetter(0x85) == 0 && PlainLetter(0xd7) == 0 && PlainLetter(0xf7) == 0,
          "glyphs: no plain letter for a, ç, Ç, ¿, …, × and ÷ (left as the game draws them)");
    const unsigned char two[] = {0xea, 0xe6};
    Check(GameLift(0xe0, 15, 11, two, 2) == 4 && GameLift(0xe0, 10, 11, two, 2) == 0 && GameLift('a', 15, 11, two, 2) == 0 &&
              GameLift(0xe7, 15, 11, two, 2) == 0 && GameLift(0xea, 20, 11, two, 2) == 2 &&
              GameLift(0xe6, 5, 11, two, 2) == 2 && GameLift(0xea, 20, 11, nullptr, 0) == 9,
          "glyphs: the game's lift: height - line (at least 0), none below 0x80 or for ç, 2 for the listed ones");
}

} // namespace

int main()
{
    Glyphs();
    Texts();
    Messages();
    Keyed();
    Packs();
    Folder();
    std::printf("\n%s (%d failure(s))\n", g_failures ? "FAILED" : "ALL PASSED", g_failures);
    return g_failures ? 1 : 0;
}
