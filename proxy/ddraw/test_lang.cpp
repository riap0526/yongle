// Offline test of core/lang (no DLL, no game files): the checks of a language's text files against the English ones
// (made-up files of the games' layouts), pack.ini, the choice of a folder, and the redirection of the game's file
// names in a languages folder of the test's own; our own texts and their translations (the lines, what does not fit, the
// values, letters the fonts do not have, several threads) and the conversion to and from the game's bytes (makes and
// removes test_lang_tmp\, writes test_lang.log).
#include "core/diag/guard.h"
#include "core/lang/cjk/utf8.h"
#include "core/lang/convert.h"
#include "core/lang/eng_check.h"
#include "core/lang/glyphs.h"
#include "core/lang/pack.h"
#include "core/lang/strings.h"
#include "core/options/menu_text.h"
#include "core/ui/notice.h"
#include "core/log.h"
#include "letters_font.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <type_traits>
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

// Group 1's text 1 in English and in the language, between others: why the file is not used, "" when it is.
std::string Codes(const char *english, const char *text)
{
    const auto file = [](const char *t) { return MakeText({{"Pause", "100%"}, {"First", t, "Last"}, {}, {"%d of %d"}}); };
    const Verdict v = CheckCodes(file(text), file(english));
    return v.ok ? "" : v.why.empty() ? "?" : v.why;
}

void FormatCodes()
{
    Check(Codes("Look at %s", "Kijk naar %s").empty() && Codes("%d of %s", "%d van de %s").empty() && Codes("Found %d.", "%d.").empty(),
          "codes: the same ones in other words");
    Check(Codes("Look at %s", "Kijk naar %d") == "the text 1.1 has %d, the English text %s", "codes: a number for a text: the file is not used, the text named");
    Check(Codes("Found %d", "%s") == "the text 1.1 has %s, the English text %d", "codes: a text for a number");
    Check(Codes("%d of %s", "%s van %d") == "the text 1.1 has %s %d, the English text %d %s", "codes: the other order");
    Check(Codes("%d of %s", "%d") == "the text 1.1 has %d, the English text %d %s", "codes: one missing");
    Check(Codes("%s", "Niets") == "the text 1.1 has no codes, the English text %s", "codes: none left");
    Check(Codes("Found %d", "%d %d") == "the text 1.1 has %d %d, the English text %d", "codes: one too many");
    Check(Codes("Found %d", "%d %s") == "the text 1.1 has %d %s, the English text %d", "codes: a text too many");
    Check(Codes("At %s, %d%% left", "Bij %s, %d over").empty() && Codes("At %s, %d left", "Bij %s, %d%% over").empty(),
          "codes: \"%%\" is free, more or fewer");
    Check(Codes("Look at %s", "Kijk naar %%s") == "the text 1.1 has no codes, the English text %s", "codes: \"%%s\" is no code");
    Check(Codes("Found %d", "%5d").empty() && Codes("Found %d", "%u").empty() && Codes("Found %d", "%ld").empty() && Codes("%s", "%-20.10s").empty(),
          "codes: what takes the same is the same, however it is written");
    const std::string wide = "the text 1.1 has a code with a number over 20";
    Check(Codes("%d of %d", "%99d%99d") == wide && Codes("%d", "%021d") == wide && Codes("%d", "%.4294967297d") == wide &&
              Codes("%30d", "%30d").empty() && Codes("%d", "%20d").empty(),
          "codes: ... but not one that asks for more characters than there is room for");
    Check(!Codes("%s", "%ls").empty() && !Codes("%d", "%f").empty() && !Codes("%f", "%d").empty(), "codes: a wide text, a fraction: not the same");
    const std::string loose = "the text 1.1 has a % that is no code; a percent sign is %% in it";
    Check(Codes("Found %d", "%d%") == loose && Codes("Found %d", "%d% s") == loose && Codes("Found %d", "%d %n") == loose,
          "codes: a '%' that is no code, at the end or before other letters, where values are put in");
    Check(Codes("Full", "100%").empty() && Codes("25%", "25 % ").empty() && Codes("A map is needed", "%s is nodig").empty(),
          "codes: a text without codes in English: anything (the game shows it as it is)");
    Check(Codes("\x01%d gold", "\x01%s goud") == "the text 1.1 has %s, the English text %d" && Codes("\x01%d gold", "\x01%d goud").empty(),
          "codes: after a control character");
    const std::string english = MakeText({{"%d", "Game"}, {}, {"%s"}, {"Go", "%s"}});
    Check(CheckCodes(english, english).ok && CheckCodes(MakeText({{"%s", "Spel"}, {}, {"%s"}, {"Ga", "%d"}}), english).why ==
                                                 "the text 0.0 has %s, the English text %d (and 1 more)",
          "codes: the first text and the last one of the file, and how many");
    // The texts of the language's file stand elsewhere: found by its own index.
    Check(CheckCodes(MakeText({{"%d", "Een veel langere tekst"}, {}, {"%s"}, {"Ga", "%s"}}), english).ok, "codes: other places in the file");
    // A group that starts at the zero after a control character: the game goes on past that zero.
    std::string inside = MakeText({{"Pauze\x01"}, {"", "%s", "x"}});
    Put32(inside, 0x1c + 8, 6); // "Pauze", 1, 0: where its zero is
    Check(CheckCodes(inside, MakeText({{"Pause"}, {"", "%s", "x"}})).ok, "codes: a group that starts at the end of a text");
    // The game counts a text that ends in a control character and the next one as one, but as a format it is read to its first zero.
    Check(CheckCodes(MakeText({{"A", "%d\n", "%d"}, {"B"}}), MakeText({{"A", "%d\n", "%s"}, {"B"}})).ok &&
              CheckCodes(MakeText({{"A", "%s\n", "%s"}, {"B"}}), MakeText({{"A", "%d\n", "%s"}, {"B"}})).why ==
                  "the text 0.1 has %s, the English text %d",
          "codes: a control character before the end");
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
    Put32(bad, 0x18 + 80 * 7 + 0x48, 0xfffec778); // the index's end and this go past 32 bits, into the file again
    v = CheckMessages(bad, english);
    Check(!v.ok && v.why.find("message 7") != std::string::npos, "messages: an offset that wraps round: not used");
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
    Check(names.size() == 3 && names[0] == "phrase_fire" && names[1] == "phrase_flood" && names[2] == "phrase_peace",
          "event messages: names read as the game reads them (comments, ';' in a sentence)");
    Check(KeyedNames("OTHER words\nA \"one\"\" too many\"\nB;c \"two\"\nD ; why\n\"three\"\nE") ==
              std::vector<std::string>({"a", "b;c", "d"}),
          "event messages: words without a sentence are no names; a word ends at a blank only");
    const auto whole = [&english](const char *lang, size_t missing) {
        const Verdict v = CheckKeyed(lang, english);
        return v.ok && v.missing.size() == missing;
    };
    Check(whole("phrase_PEACE \"Vrede\"\nPHRASE_fire \"Brand!\"\nPHRASE_flood \"Hoogwater\"\nPHRASE_extra \"x\"\n", 0),
          "event messages: every English name (another case, another order, one more)");
    // The slips of the original's own translations: a '"' too many, alone or as another sentence.
    Check(whole("PHRASE_fire \"Brand!\"\"\nPHRASE_flood \"Hoogwater\"\nPHRASE_peace \"Vrede\"\n", 0),
          "event messages: a \" right after a sentence");
    Check(whole("PHRASE_fire \"Brand!\" \"\nPHRASE_flood \"Hoogwater\"\nPHRASE_peace \"Vrede\"\n", 0),
          "event messages: a \" after a sentence and a space");
    Check(whole("PHRASE_fire \"Brand!\"\" \"\nPHRASE_flood \"Hoogwater\"\nPHRASE_peace \"Vrede\"\n", 0),
          "event messages: \" \" after a sentence");
    Check(whole("PHRASE_fire \"Brand!\"\"\"\nPHRASE_flood ; niet \"zo\"\n \"Hoogwater\"\nPHRASE_peace \"\"", 0),
          "event messages: \"\" after a sentence, a comment before one, an empty one");
    const Verdict part = CheckKeyed("PHRASE_fire \"Brand!\"\nPHRASE_peace \"Vrede\"\n", english);
    Check(part.ok && part.missing == std::vector<std::string>{"phrase_flood"},
          "event messages: a missing name: used, the name told");
    Check(whole("PHRASE_fire \"Brand!\"\nPHRASE_flood \"Hoogwater\"\nPHRASE_peace", 1),
          "event messages: the last name without a sentence: missing");
    Check(whole("PHRASE_fire;x \"Brand!\"\nPHRASE_flood \"Hoogwater\"\n\"PHRASE_peace \"Vrede\"\n", 2),
          "event messages: names with something else stuck to them are other words");
    const auto refused = [&english](const char *lang, const char *why) {
        const Verdict v = CheckKeyed(lang, english);
        return !v.ok && v.why.find(why) != std::string::npos;
    };
    Check(refused("PHRASE_fire \"Brand!\"\nPHRASE_flood Hoogwater\nPHRASE_peace \"Vrede\"\n", "line 2: no sentence"),
          "event messages: a name without its sentence: not used (the game would keep nothing)");
    Check(refused("PHRASE_fire \"Brand!\"\nPHRASE_flood \"Hoogwater\"\nPHRASE_peace \"Vrede\n", "line 3: a sentence without"),
          "event messages: a sentence that does not end: not used");
    Check(refused("PHRASE_fire \"Brand \\\r\n!\"\nPHRASE_flood \"Hoogwater\"\nPHRASE_peace \"Vrede\"\n", "line 1: a sentence with"),
          "event messages: a backslash in a sentence: not used");
    Check(refused("; niets\n", "none of the English") && refused("", "none of the English"), "event messages: no name at all: not used");
}

void Utf8Files()
{
    const std::string chinese = "\xe5\x9c\x8b", index(kTextStrings, '\xff');
    const auto refused = [](const std::string &file, unsigned from, const char *why) {
        const Verdict v = CheckUtf8(file, from, Verdict{true, {}, {}});
        return !v.ok && v.why.find(why) != std::string::npos;
    };
    const Verdict before{true, {}, {"PHRASE_x"}};
    const std::string western = MakeText({{"Caf\xe9"}}), plain = MakeText({{"Coffee"}});
    Check(JudgeWhole({"x", FileKind::Text}, western, plain, nullptr, false).ok && !JudgeWhole({"x", FileKind::Text}, western, plain, nullptr, true).ok,
          "UTF-8: a whole file of a language with fonts has to be in it");
    const Verdict v = CheckUtf8(index + chinese + '\0' + "Pause" + '\0' + chinese, kTextStrings, before);
    Check(v.ok && v.missing.size() == 1, "UTF-8: whole characters, the index is not looked at: as it was");
    Check(refused(index + chinese + '\0' + "Caf\xe9 x", kTextStrings, "byte 8035"), "UTF-8: a letter in another encoding: not used");
    Check(refused(index + chinese.substr(0, 2) + '\0' + chinese, kTextStrings, "not UTF-8"), "UTF-8: a character cut off by the text's end: not used");
    Check(refused(chinese + chinese.substr(0, 2), 0, "byte 3"), "UTF-8: ... by the file's end: not used");
    Check(CheckUtf8("", 0, before).ok, "UTF-8: an empty file: as it was");
}

void Packs()
{
    const std::string fonts = "[fonts]\nsmall = a.ttf\ntext = a.ttf\nlarge = a.ttf\n";
    PackInfo u = ReadPack("[pack]\nformat = 1\n" + fonts, "zeus");
    Check(u.ok && u.utf8 && u.gameFilesOk, "pack.ini: a language with fonts: the game's files in UTF-8");
    u = ReadPack("[pack]\nformat = 1\nencoding = UTF-8\n" + fonts, "zeus");
    Check(u.ok && u.utf8 && u.gameFilesOk, "pack.ini: ... said so");
    u = ReadPack("[pack]\nformat = 1\nencoding = 1252\n" + fonts, "zeus");
    Check(u.ok && !u.utf8 && u.gameFilesOk, "pack.ini: ... in 1252");
    u = ReadPack("[pack]\nformat = 1\nencoding = big5\n" + fonts, "zeus");
    Check(u.ok && !u.utf8 && !u.gameFilesOk && u.gameFilesWhy.find("only utf-8 or 1252") != std::string::npos,
          "pack.ini: ... in another encoding: only the game's own files are not used");
    u = ReadPack("[pack]\nformat = 1\nencoding = utf-8\n", "zeus");
    Check(u.ok && !u.utf8 && !u.gameFilesOk && u.gameFilesWhy.find("needs [fonts]") != std::string::npos,
          "pack.ini: UTF-8 without fonts: they are not used");
    Check(ReadPack("[pack]\nformat = 1\nname = Nederlands\n", "zeus").ok, "pack.ini: format 1");
    Check(ReadPack("[pack]\nformat = 1\nencoding = 1252\ngame = Zeus\n", "zeus").ok,
          "pack.ini: encoding 1252, this game (any case)");
    Check(!ReadPack("[pack]\nname = x\n", "zeus").ok, "pack.ini: no format: not used");
    Check(!ReadPack("[pack]\nformat = 2\n", "zeus").ok, "pack.ini: an unknown format: not used");
    PackInfo info = ReadPack("[pack]\nformat = 1\nencoding = 1250\n", "zeus");
    Check(info.ok && !info.gameFilesOk && !info.gameFilesWhy.empty(),
          "pack.ini: encoding 1250: only the game's own files are not used");
    info = ReadPack("\xef\xbb\xbf[pack]\r\nformat = 1\r\nname = Fran\xc3\xa7" "ais\r\nname_en = French\r\n"
                    "[credits]\r\ntranslators = Ren\xc3\xa9, Zo\xc3\xab\r\ntranslators_en = Rene\r\nreviewed_by = Ada\r\n",
                    "zeus");
    Check(info.ok && info.gameFilesOk && info.name == "Fran\xc3\xa7" "ais" && info.nameEn == "French" &&
              info.translators == "Ren\xc3\xa9, Zo\xc3\xab" && info.translatorsEn == "Rene" && info.reviewedBy == "Ada",
          "pack.ini: the names and the credits (UTF-8, a BOM, CRLF)");
    info = ReadPack("[pack]\nformat = 1\nname = Fran\xe7" "ais\nname_en = French\n[other]\ntranslators = x\n", "zeus");
    Check(info.ok && info.name.empty() && info.nameEn == "French" && info.translators.empty(),
          "pack.ini: a name that is not UTF-8 is left out; credits only from [credits]");
    Check(!ReadPack("[pack]\nformat = 1\ngame = emperor\n", "zeus").ok, "pack.ini: the other game: not used");
    Check(!ReadPack("[other]\nformat = 1\n", "zeus").ok, "pack.ini: format outside [pack]: not used");
    Check(FolderNameUsable("nl") && FolderNameUsable("zh-TW") && FolderNameUsable("pt_BR"), "folder names: codes");
    Check(!FolderNameUsable("") && !FolderNameUsable("a b") && !FolderNameUsable("..") &&
              !FolderNameUsable("fran\xe7" "ais"),
          "folder names: empty, spaces, dots, accents: not used");
    Check(ChooseFolder({"nl"}, "en-US") == -1, "choice: only one, not Windows': none");
    Check(ChooseFolder({"de", "nl"}, "nl-NL") == 1, "choice: several: Windows' language's first part");
    Check(ChooseFolder({"nl", "NL-be"}, "nl-BE") == 1, "choice: several: Windows' whole language first (any case)");
    Check(ChooseFolder({"de", "fr"}, "nl-NL") == -1, "choice: several, none Windows': none");
    Check(ChooseFolder({}, "nl-NL") == -1, "choice: none usable: none");
    const std::vector<std::string> both = {"zh-CN", "zh-TW"};
    for (const char *ui : {"zh-TW", "zh-HK", "zh-MO", "zh-Hant", "zh-Hant-HK", "zh-hant-tw"}) {
        Check(ChooseFolder(both, ui) == 1, (std::string("choice: Traditional Chinese: ") + ui).c_str());
        Check(ChooseFolder({"en", "zh-CN"}, ui) == -1, (std::string("choice: never the Simplified one: ") + ui).c_str());
    }
    for (const char *ui : {"zh-CN", "zh-SG", "zh-Hans", "zh-Hans-SG", "ZH-HANS-CN"}) {
        Check(ChooseFolder(both, ui) == 0, (std::string("choice: Simplified Chinese: ") + ui).c_str());
        Check(ChooseFolder({"en", "zh-TW"}, ui) == -1, (std::string("choice: never the Traditional one: ") + ui).c_str());
    }
    Check(ChooseFolder({"zh-CN", "zh-HK", "zh-TW"}, "zh-HK") == 1, "choice: Hong Kong: its own folder first");
    Check(ChooseFolder({"zh-TW", "zh-hk"}, "zh-HK") == 1, "choice: ... after the other one too, in any case");
    Check(ChooseFolder({"zh", "zh-TW"}, "zh-HK") == 0, "choice: ... then the one named zh, as for every language");
    Check(ChooseFolder({"zh-Hans-SG", "zh-CN"}, "zh-SG") == 1, "choice: zh-CN before others that are Simplified");
    Check(ChooseFolder({"zh-HK", "zh-TW", "zh-Hant"}, "zh-MO") == 1, "choice: zh-TW before others that are Traditional");
    Check(ChooseFolder({"zh-CN", "zh-Hant", "zh-HK"}, "zh-TW") == 1, "choice: no zh-TW: the first that is Traditional");
    Check(ChooseFolder({"zh-CN", "zh-HK"}, "zh-CN-x") == 0, "choice: more after the place");
    Check(ChooseFolder(both, "zh") == -1 && ChooseFolder(both, "zh-XX") == -1 && ChooseFolder(both, "zh-TWN") == -1 &&
              ChooseFolder(both, "zh-Hanta") == -1,
          "choice: Chinese that does not say which: none");
    Check(ChooseFolder({"zha-TW", "zh-TWx", "xzh-TW"}, "zh-HK") == -1, "choice: names that only look like it: none");
    Check(ChooseFolder({"nl-NL", "pt-BR"}, "nl-BE") == -1 && ChooseFolder({"pt-BR"}, "pt-PT") == -1 &&
              ChooseFolder(both, "ja-JP") == -1 && ChooseFolder(both, "") == -1,
          "choice: other languages: no other place's");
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
    const GameFiles game{"zeus", files, 3, 0, false};
    const std::string base = kTmp;
    RemoveTree(base);
    CreateDirectoryA(kTmp, nullptr);
    CreateDirectoryA((base + "Model").c_str(), nullptr);
    WriteFile(base + "Game_Text.eng", MakeText({{"Pause", "Game paused"}, {"Farm"}}));
    WriteFile(base + "Game_MM.eng", MakeMessages({{"Fire", "", "A house burned"}}));
    WriteFile(base + "Model\\Game eventmsg.txt", "PHRASE_fire \"A fire!\"\n");

    Setup(game, base, kAuto, "nl-NL", nullptr);
    Check(Current().empty() && Redirect("Game_Text.eng") == nullptr, "folder: no languages folder: the game's files");

    CreateDirectoryA((base + "languages").c_str(), nullptr);
    const std::string nl = base + "languages\\nl\\";
    CreateDirectoryA(nl.c_str(), nullptr);
    CreateDirectoryA((nl + "Model").c_str(), nullptr);
    WriteFile(nl + "Game_Text.eng", MakeText({{"Pauze", "Spel gepauzeerd"}, {"Boerderij"}}));
    WriteFile(nl + "Game_MM.eng", MakeMessages({{"Brand", "", "Een huis brandde"}}));
    WriteFile(nl + "Model\\Game eventmsg.txt", "PHRASE_FIRE \"Brand!\"\n");
    Setup(game, base, "nl", "en-US", nullptr);
    Check(Current().empty(), "folder: a folder without pack.ini: not used");

    WriteFile(nl + "pack.ini", "[pack]\r\nformat = 1\r\nname = Nederlands\r\n");
    Setup(game, base, "nl", "en-US", nullptr);
    Check(Current() == "nl", "folder: with pack.ini: used (the one asked for, whatever Windows' language)");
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
    Setup(game, base, "nl", "en-US", nullptr);
    Check(Redirect("Game_Text.eng") == nullptr, "folder: a text file with other counts: the English one");
    Check(Redirect("Game_MM.eng") != nullptr, "folder: ... the messages still the language's");
    DeleteFileA((nl + "Game_MM.eng").c_str());
    Setup(game, base, "nl", "en-US", nullptr);
    Check(Redirect("Game_MM.eng") == nullptr, "folder: a file the language does not have: the English one");

    // A whole file with a text the game has no room for, one in the editors' file, and files that are far too large.
    {
        static constexpr text_room::Row kRows[] = {{20, 1, false, {{0, 0, 0}, {0, 1, 1}}}, {9, 1, true, {{1, 0, 0}}}};
        static constexpr text_room::Rooms kRooms{kRows, 2, "game_editor.ENG"};
        const GameFile roomFiles[] = {{"Game_Text.eng", FileKind::Text}, {"Game_Editor.eng", FileKind::Text}};
        const GameFiles roomy{"zeus", roomFiles, 2, 0, false, &kRooms};
        WriteFile(base + "Game_Editor.eng", MakeText({{"Pause", "Game paused"}, {"Farm"}}));
        const auto use = [&](const char *name, const std::vector<std::vector<std::string>> &groups) {
            WriteFile(nl + name, MakeText(groups));
            Setup(roomy, base, "nl", "en-US", nullptr);
            return Redirect(name) != nullptr;
        };
        Check(use("Game_Text.eng", {{"Pauze", "Spel gepauzeer"}, {"Boerderijen"}}), "room: a whole file whose texts fit to the last byte: used");
        Check(!use("Game_Text.eng", {{"Pauze", "Spel gepauzeerd"}, {"Boerderij"}}), "room: ... a byte more: the English one");
        Check(use("Game_Text.eng", {{"\x03Pauze", "\x02\x02Spel gepauzeer"}, {"x"}}), "room: ... the control characters before a text do not count");
        Check(use("Game_Editor.eng", {{"Pauze", "Spel"}, {"Boerderi"}}) && !use("Game_Editor.eng", {{"Pauze", "Spel"}, {"Boerderij"}}),
              "room: the editors' file has places of its own (its name in any case)");
        Check(!use("Game_Text.eng", {{"Pauze", "Spel"}, {std::string(201, 'x')}}), "room: a text many times as long as the English: the English file");
        const Verdict v = CheckRoom(MakeText({{"Pauze", "Spel gepauzeerd"}, {std::string(300, 'x')}}), MakeText({{"Pause", "Game paused"}, {"Farm"}}), kRooms, false);
        Check(!v.ok && v.why == "the text 1.0: 300 bytes with the texts next to it, the game has room for 200 (and 1 more)", "room: what the log says");

        WriteFile(base + "Game_Editor.eng", MakeText({{"Pause", "Cannot find %s"}, {"Farm"}}));
        Check(use("Game_Editor.eng", {{"Pauze", "%s is er niet"}, {"x"}}) && !use("Game_Editor.eng", {{"Pauze", "%d is er niet"}, {"x"}}),
              "codes: a whole file with a code of another kind: the English one");

        static constexpr text_room::Titles kTitles[] = {{1, 3, 2, 8}};
        static constexpr text_room::Rooms kTitled{nullptr, 0, nullptr, kTitles, 1};
        const std::string mm = MakeMessages({{"Fire", "", "x"}, {"Rain", "", "x"}, {"Snow", "", "x"}, {"A long one", "", "x"}, {"Wind", "", "x"}});
        const auto titles = [&](const char *a, const char *b, const char *c, const char *d) {
            return CheckTitles(MakeMessages({{a, "", "x"}, {b, "Long enough", "Long enough"}, {c, "", "x"}, {d, "", "x"}, {"Windvlaag", "", ""}}), mm, kTitled);
        };
        Check(titles("Vuur en vlam", "Regen!!", "Sneeuwvlok", "Een lange!").ok, "titles: one that fits to the last byte; others have no limit");
        Check(titles("Vuur", "Regenbui", "Sneeuw", "Kort").why == "the title of message 1 has 8 bytes, the game has room for 7",
              "titles: a byte more");
        Check(!titles("Vuur", "Regen", "Sneeuw", "Een langere").ok, "titles: longer than an English one that does not fit either");
        std::string first = MakeMessages({{"", "", ""}, {"", "", ""}});
        first.replace(first.size() - 1, 1, std::string("The first text") + '\0');
        Check(CheckMessages(first, mm).ok && !CheckTitles(first, mm, kTitled).ok, "titles: a title without a place is the file's first text");
        static constexpr text_room::Titles kTwoRows[] = {{1, 1, 1, 8}, {1, 3, 1, 16}};
        static constexpr text_room::Rooms kBoth{nullptr, 0, nullptr, kTwoRows, 2};
        Check(text_room::TitleTooLong(kBoth, 1, 0, 8) == 7 && text_room::TitleTooLong(kBoth, 2, 0, 15) == 0 &&
                  text_room::TitleTooLong(kBoth, 2, 0, 16) == 15,
              "titles: the first row with a message counts");
        const GameFile messageFiles[] = {{"Game_MM.eng", FileKind::Messages}};
        const GameFiles titled{"zeus", messageFiles, 1, 0, false, &kTitled};
        WriteFile(nl + "Game_MM.eng", MakeMessages({{"Brand", "", "Een huis brandde"}, {"Regenbui", "", ""}}));
        Setup(titled, base, "nl", "en-US", nullptr);
        Check(Redirect("Game_MM.eng") == nullptr, "titles: a whole file with one that is too long: the English one");
        WriteFile(nl + "Game_MM.eng", MakeMessages({{"Een grote brand", "", "Een huis brandde"}, {"Regen", "", ""}}));
        Setup(titled, base, "nl", "en-US", nullptr);
        Check(Redirect("Game_MM.eng") != nullptr, "titles: ... with those that fit: used");

        WriteFile(nl + "Game_Text.eng", MakeText({{"Pauze", "Spel"}, {"Akker"}}) + std::string(16 * 1024 * 1024, '\0'));
        Setup(roomy, base, "nl", "en-US", nullptr);
        Check(Current() == "nl" && Redirect("Game_Text.eng") == nullptr, "size: a whole file that is far too large: the English one");
        const std::string head = "[pack]\nformat = 1\n#";
        const std::string xx = base + "languages\\xx\\";
        CreateDirectoryA(xx.c_str(), nullptr);
        WriteFile(xx + "common.txt", "a - = b\n");
        WriteFile(xx + "pack.ini", head + std::string(64 * 1024 - head.size(), '-'));
        Check(Languages(game, base, true).size() == 2, "size: a pack.ini of 64 KB: read");
        WriteFile(xx + "pack.ini", head + std::string(64 * 1024 - head.size() + 1, '-'));
        Check(Languages(game, base, true).size() == 1, "size: a larger one: that language is not used, the others are");
        RemoveTree(xx);
        DeleteFileA((nl + "Game_MM.eng").c_str());
        DeleteFileA((nl + "Game_Editor.eng").c_str());
        DeleteFileA((base + "Game_Editor.eng").c_str());
    }

    // Two languages: Windows' language decides; a broken pack.ini is not counted.
    const std::string de = base + "languages\\de\\";
    CreateDirectoryA(de.c_str(), nullptr);
    WriteFile(de + "pack.ini", "[pack]\nformat = 1\n");
    WriteFile(de + "Game_MM.eng", MakeMessages({{"Feuer", "", "Ein Haus"}}));
    Setup(game, base, kAuto, "de-DE", nullptr);
    Check(Current() == "de", "folder: two languages: Windows' one");
    Setup(game, base, kAuto, "fr-FR", nullptr);
    Check(Current().empty(), "folder: two languages, neither Windows': none");
    WriteFile(de + "pack.ini", "[pack]\nformat = 1\ngame = emperor\n");
    Setup(game, base, "de", "nl-NL", nullptr);
    Check(Current() == "nl", "folder: the one asked for is for another game: as auto");
    Setup(game, base, "NL", "fr-FR", nullptr);
    Check(Current() == "nl", "folder: asked for in another case");
    Setup(game, base, kEnglish, "nl-NL", nullptr);
    Check(Current().empty() && !SomeEnglish(), "folder: English asked for: none");
    const std::string bad = base + "languages\\bad name\\";
    CreateDirectoryA(bad.c_str(), nullptr);
    WriteFile(bad + "pack.ini", "[pack]\nformat = 1\n");
    WriteFile(bad + "common.txt", "a - = b\n");
    for (const char *reserved : {"English", "auto"}) {
        const std::string folder = base + "languages\\" + reserved + "\\";
        CreateDirectoryA(folder.c_str(), nullptr);
        WriteFile(folder + "pack.ini", "[pack]\nformat = 1\n");
        WriteFile(folder + "common.txt", "a - = b\n");
    }
    const std::vector<Language> all = Languages(game, base, true);
    Check(all.size() == 1 && all[0].folder == "nl" && all[0].info.name == "Nederlands",
          "folder: a name with a space, or one of the setting's own: not counted");

    // A language read beside the one in use, as a change while playing does.
    Setup(game, base, "nl", "", nullptr);
    const char *first = Redirect("Model\\Game eventmsg.txt");
    Check(Redirect("Game_Text.eng") == nullptr, "change: a file of another version");
    WriteFile(nl + "Game_Text.eng", MakeText({{"Pauze", "Spel gepauzeerd"}, {"Boerderij"}}));
    Check(Redirect("Game_Text.eng") == nullptr && SomeEnglish(), "change: the verdict on a file is kept while the language is in use");
    const Prepared *again = Prepare(game, base, "nl", "", nullptr, true);
    Check(again && Redirect("Game_Text.eng") == nullptr, "change: read beside: nothing changes yet");
    const Prepared *old = Use(again);
    Check(old && old != again && Redirect("Game_Text.eng") != nullptr, "change: in use: the same language's files are judged anew");
    Check(first && std::string(first) == nl + "Model\\Game eventmsg.txt", "change: a name handed out before is still there");
    Use(old);
    Check(Redirect("Game_Text.eng") == nullptr, "change: put back");
    Check(!Prepare(game, base, "xx", "", nullptr, true) && Current() == "nl", "change: a folder that is not there: nothing");
    Check(Prepare(game, base, kEnglish, "nl-NL", nullptr, true) != nullptr && Current() == "nl", "change: English can be prepared");
    WriteFile(nl + "Model\\Game eventmsg.txt", "PHRASE_FIRE \"Brand!");
    WriteFile(nl + "Game_Text.eng", "");
    Check(!Prepare(game, base, "nl", "", nullptr, true), "change: a language of which no file can be used: nothing");
    WriteFile(nl + "common.txt", "a - = b\n");
    Check(Prepare(game, base, "nl", "", nullptr, true) != nullptr, "change: ... with a text of ours: used");
    DeleteFileA((nl + "common.txt").c_str());
    WriteFile(base + "Model\\Game eventmsg.txt", "PHRASE_fire \"A fire!\"\nPHRASE_flood \"A flood!\"\n");
    WriteFile(nl + "Model\\Game eventmsg.txt", "PHRASE_FIRE \"Brand!\"\n");
    Setup(game, base, "nl", "", nullptr);
    bool gaps = false;
    Check(Redirect("Model\\Game eventmsg.txt", &gaps) && gaps && SomeEnglish(), "folder: event messages with a sentence missing: used, and told");

    // Our own texts, without any of the game's files.
    const Str pause{"side.pause", "Pause"}, zoom{"notice.zoom", "Zoom: {0}%"};
    Check(Tr(pause) == pause.english, "folder: no text of ours in the folder: the English, the same pointer");
    RemoveTree(base + "languages\\");
    CreateDirectoryA((base + "languages").c_str(), nullptr);
    CreateDirectoryA(nl.c_str(), nullptr);
    WriteFile(nl + "pack.ini", "[pack]\nformat = 1\nname = Nederlands\nencoding = 1250\n");
    Setup(game, base, "nl", "en-US", nullptr);
    Check(Current().empty(), "folder: only a pack.ini: not used");
    WriteFile(nl + "Game_MM.eng", MakeMessages({{"Brand", "", "Een huis brandde"}}));
    Setup(game, base, "nl", "en-US", nullptr);
    Check(Current().empty(), "folder: only a file of the game in an encoding it cannot show: not used");
    WriteFile(nl + "common.txt", "side.pause " + Fingerprint("Pause") + " r = Pauze\r\nnotice.zoom - = Inzoomen: {0}%\r\n");
    Setup(game, base, "nl", "en-US", nullptr);
    Check(Current() == "nl" && std::string(Tr(pause)) == "Pauze" && Format(zoom, 125) == "Inzoomen: 125%",
          "folder: only common.txt: used");
    Check(Redirect("Game_MM.eng") == nullptr, "folder: ... the game's file in an encoding it cannot show is not");
    WriteFile(nl + "game.txt", "side.pause - = Pauze!\n");
    Setup(game, base, "nl", "en-US", nullptr);
    Check(std::string(Tr(pause)) == "Pauze!" && Format(zoom, 1) == "Inzoomen: 1%", "folder: game.txt after common.txt");
    const char *kept = Tr(pause);
    DeleteFileA((nl + "common.txt").c_str());
    WriteFile(nl + "game.txt", "");
    Setup(game, base, "nl", "en-US", nullptr);
    Check(Current() == "nl" && Tr(pause) == pause.english, "folder: an empty file: the English");
    Check(std::string(kept) == "Pauze!", "folder: a text handed out before is still there");
    WriteFile(nl + "game.txt", "side.pause - = Pauze\n");
    Setup(game, base, "nl", "en-US", nullptr);
    Check(std::string(Tr(pause)) == "Pauze", "folder: only game.txt: used");
    WriteFile(nl + "game.txt", "side.pause - = Pauze\n" + std::string(5 * 1024 * 1024, '#'));
    Setup(game, base, "nl", "en-US", nullptr);
    Check(Tr(pause) == pause.english, "folder: a file that is far too large is not read");

    RemoveTree(base);
    Setup(game, base, "nl", "en-US", nullptr);
    Check(Tr(pause) == pause.english, "folder: gone: the English");
}

// The strings files' lines and the fingerprints (test_lang_lines.inc).
void Lines()
{
    enum { Skipped, Text, NotUnderstood };
    const struct {
        const char *line;
        int kind;
        const char *key, *print;
        bool readOver;
        const char *text;
    } lines[] = {
#define LINE(line, kind, key, print, readOver, text) {line, kind, key, print, readOver, text},
#define PRINT(english, print)
#include "test_lang_lines.inc"
#undef LINE
#undef PRINT
    };
    for (const auto &c : lines) {
        Line l;
        const LineKind kind = ReadLine(c.line, &l);
        const bool same = kind == (c.kind == Text ? LineKind::Text : c.kind == Skipped ? LineKind::Skipped : LineKind::NotUnderstood);
        Check(same && (c.kind != Text || (l.key == c.key && l.fingerprint == c.print && l.readOver == c.readOver && l.text == c.text)),
              (std::string("line: ") + c.line).c_str());
    }
    const struct {
        const char *english, *print;
    } prints[] = {
#define LINE(line, kind, key, print, readOver, text)
#define PRINT(english, print) {english, print},
#include "test_lang_lines.inc"
#undef LINE
#undef PRINT
    };
    for (const auto &c : prints) {
        Check(Fingerprint(c.english) == c.print, (std::string("fingerprint: \"") + c.english + "\"").c_str());
    }
}

std::string LogText()
{
    std::string s;
    if (std::FILE *f = std::fopen("test_lang.log", "rb")) {
        char b[4096];
        size_t n;
        while ((n = std::fread(b, 1, sizeof(b), f)) > 0) {
            s.append(b, n);
        }
        std::fclose(f);
    }
    return s;
}

int Times(const std::string &text, const std::string &what)
{
    int n = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) {
        ++n;
    }
    return n;
}

void Strings()
{
    // A text of ours cannot be handed to a function of the C library by mistake, as its format or otherwise.
    static_assert(!std::is_convertible_v<Str, const char *>);
    static constexpr Str kEarly{"a.early", "Early"}; // there before anything runs
    static_assert(kEarly.english[0] == 'E');

    UseEnglish();
    const Str plain{"t.plain", "Load"}, one{"t.one", "Saved {0}"}, two{"t.two", "{0} of {1}"},
        product{"t.product", "{product} saved {0}"};
    Check(Tr(plain) == plain.english, "text: no language: the English, the same pointer");
    Check(Format(two, 3, "x") == "3 of x" && Format(plain) == "Load", "text: no language: the values in the English");

    const auto use = [](const std::string &lines) { UseStrings({{"test", lines}}, nullptr); };
    const auto shown = [&](const Str &s, const std::string &text) {
        use(std::string(s.key) + " - = " + text + "\n");
        return std::string(Tr(s));
    };
    Check(shown(plain, "Laden") == "Laden", "text: a translation");
    Check(Tr(one) == one.english, "text: one the language does not have: the English, the same pointer");
    use("t.plain " + Fingerprint("Load") + " = Laden\n");
    Check(std::string(Tr(plain)) == "Laden", "text: made from this English");
    use("t.plain " + Fingerprint("Load it") + " r = Laden\n");
    Check(Tr(plain) == plain.english, "text: made from another English: the English");
    use("t.plain 0123 = Laden\n");
    Check(Tr(plain) == plain.english, "text: a fingerprint that is none: the English");

    // The values: put in by place, never read as a format.
    use("t.two - = {1}, {0}\n");
    Check(Format(two, "a", "b") == "b, a", "values: in another order");
    use("t.two - = {1}, {0}\n");
    Check(Format(two, "{1}", "{0}") == "{0}, {1}", "values: braces in a value stay as they are");
    Check(shown(one, "%s%n%d") == one.english, "values: %s%n%d instead of {0}: the English");
    Check(shown(one, "%s%n%d {0}") == "%s%n%d {0}" && Format(one, "x") == "%s%n%d x", "values: %s%n%d beside {0}: letters");
    Check(shown(one, "Bewaard") == one.english, "values: {0} left out: the English");
    Check(shown(one, "Bewaard {9}") == one.english, "values: {9}: the English");
    Check(shown(one, "{0} {0}") == one.english, "values: {0} twice: the English");
    Check(shown(one, "{0} {") == one.english && shown(one, "{0} }") == one.english && shown(one, "{0") == one.english &&
              shown(one, "{0} {}") == one.english,
          "values: a single brace: the English");
    Check(shown(plain, "Laden {0}") == plain.english, "values: one the English does not have: the English");
    Check(shown(product, "{0}: {product}") == "{0}: {product}" && shown(product, "{0}: Yongle") == product.english,
          "values: names such as {product} count too");
    const Str name{"product.name", "Tester"};
    Check(shown(name, "Proever") == "Proever", "name: as the language writes it");
    use("t.plain - = Laden\n");
    Check(Tr(name) == name.english, "name: the language has none: the English");
    for (const char *const wrong : {"", "{0}", "{product}", "Proever {", "\xff\xfe"}) {
        Check(shown(name, wrong) == name.english, "name: one that cannot be used: the English");
    }
    use("product.name 00000000 = Proever\n");
    Check(Tr(name) == name.english, "name: made from another English: the English");
    Check(FormatPattern("{0} {1} {2} {name} {", 1) == "1 {1} {2} {name} {", "values: too few given: left as written");
    Check(FormatPattern("{0}%, {1} %d", -5, 7u) == "-5%, 7 %d" && FormatPattern("{0}", std::string("y")) == "y" &&
              FormatPattern("{0}{1}", 1L, 2UL) == "12" && FormatPattern("{0}", static_cast<const char *>(nullptr)).empty(),
          "values: numbers and texts");
    Check(FormatPattern("{} {0}", 1) == "{} 1", "values: empty braces are none");
    use("t.plain - = Laden\n");
    const bool dutch = std::string(Tr(plain)) == "Laden";
    UseEnglish();
    Check(dutch && Tr(plain) == plain.english, "text: back to English: the same pointer");

    // Which line counts, and what is left out.
    use("t.plain - = een\nt.plain - = twee\n");
    Check(std::string(Tr(plain)) == "twee", "file: the same key twice: the later one");
    use("t.plain - = een\nt.plain - = \n");
    Check(Tr(plain) == plain.english, "file: ... also when it cannot be used");
    UseStrings({{"a", "t.plain - = een\nt.one - = een {0}\n"}, {"b", "t.plain - = twee\n"}}, nullptr);
    Check(std::string(Tr(plain)) == "twee" && Format(one, 1) == "een 1", "file: ... in two files: the later file's");
    use("\xef\xbb\xbft.plain - = Laden\r\n\r\n# x\r\nt.one - = Op {0}");
    Check(std::string(Tr(plain)) == "Laden" && Format(one, 1) == "Op 1", "file: a BOM, CRLF, no line end at the end");
    Check(shown(plain, "") == plain.english, "file: an empty translation: the English");
    Check(shown(plain, "caf\xe9 x") == plain.english, "file: not UTF-8: the English");
    Check(shown(plain, "caf\xc3") == plain.english && Times(LogText(), "t.plain: not UTF-8") == 2,
          "file: a character cut off: the English, the log says why");
    Check(shown(plain, "a\tb") == plain.english && shown(plain, std::string("a\0b", 3)) == plain.english,
          "file: a Tab or a zero byte: the English");
    Check(shown(plain, "a\\nb") == "a\nb", "file: a new line");
    Check(shown(plain, std::string(kLongest, 'a')).size() == kLongest &&
              shown(plain, std::string(kLongest + 1, 'a')) == plain.english,
          "file: too long: the English");
    use("t.one - = caf\xe9 {0}\nt.plain - = Laden\nnonsense\n");
    Check(std::string(Tr(plain)) == "Laden" && Tr(one) == one.english, "file: a bad line does not take the others with it");
    const std::string log = LogText();
    Check(log.find("test: 1 texts; 2 more not used (line 1, t.one: not UTF-8)") != std::string::npos,
          "file: the log has the numbers and the first bad line");
    use("t.x - = " "\xff\xfet\0.\0x\0\n");
    Check(Tr(plain) == plain.english, "file: another encoding altogether: the English");

    // The log once for each text that does not fit, and not without an end.
    use("log.once - = Bewaard\n");
    const Str once{"log.once", "Saved {0}"};
    for (int i = 0; i < 5; ++i) {
        Tr(once);
    }
    Check(Times(LogText(), "log.once: the English text is shown") == 1, "log: a text that does not fit: once");
    std::string many;
    std::vector<std::string> keys;
    for (int i = 0; i < 100; ++i) {
        keys.push_back("log.many" + std::to_string(i));
        many += keys.back() + " 00000000 = x\n";
    }
    use(many);
    for (const std::string &k : keys) {
        Tr(Str{k.c_str(), "y"});
    }
    const int logged = Times(LogText(), "log.many");
    Check(logged > 0 && logged <= 20 && Times(LogText(), "are not logged any more") == 1, "log: at most 20 of them");
    use("log.next 00000000 = x\n");
    Tr(Str{"log.next", "y"});
    Check(Times(LogText(), "log.next: the English text is shown") == 1, "log: another language: counted anew");
    use("t.plain 00000000 = Laden\n");
    const bool refused = Tr(plain) == plain.english;
    use("t.plain " + Fingerprint("Load") + " = Laden\n");
    const bool taken = std::string(Tr(plain)) == "Laden";
    use("t.plain 00000000 = Laden\n");
    Check(refused && taken && Tr(plain) == plain.english, "text: judged anew when a language is loaded");
}

// Letters the fonts do not have.
void Letters()
{
    unsigned char letters[224] = {}; // as the games': none for the space, '#' or a brace
    for (int c = 'A'; c <= 'z'; ++c) {
        letters[c - 0x20] = 1;
    }
    letters[0xe9 - 0x20] = 1; // e acute
    letters[0x8c - 0x20] = 1; // OE
    const Str s{"t.letters", "Saved"}, value{"t.value", "Saved {0} by {product}"};
    const auto shown = [&](const Str &str, const std::string &text) {
        UseStrings({{"test", std::string(str.key) + " - = " + text + "\n"}}, letters);
        return std::string(Tr(str));
    };
    Check(shown(s, "Enregistr\xc3\xa9 \xc5\x92\\nx") == "Enregistr\xc3\xa9 \xc5\x92\nx", "letters: the fonts have them");
    Check(shown(s, "zapisa\xc5\x82") == s.english, "letters: not in Windows-1252: the English");
    Check(shown(s, "x\xe2\x84\xa2") == s.english, "letters: in Windows-1252, not in the fonts: the English");
    Check(shown(s, "\xe5\xad\x98\xe6\xa1\xa3") == s.english, "letters: Chinese: the English");
    Check(shown(s, "x#") == s.english, "letters: a sign the fonts do not have: the English");
    Check(shown(s, "a\xc2\x81") == s.english, "letters: a character Windows-1252 leaves undefined: the English");
    Check(shown(value, "{product}: {0}") == value.english && (letters[':' - 0x20] = 1) &&
              shown(value, "{product}: {0}") == "{product}: {0}",
          "letters: a {value}'s braces are not letters");
    Check(shown(s, "a\xc2\xa0z") == "a z", "letters: a no-break space the fonts do not have: a space");
    letters[0xa0 - 0x20] = 1;
    Check(shown(s, "a\xc2\xa0z") == "a\xc2\xa0z", "letters: ... they have: kept");
    UseStrings({{"test", "t.letters - = a\xc2\x81\n"}}, nullptr);
    Check(Tr(s) == s.english, "letters: ... also when the fonts are not known");
    Check(LogText().find("t.letters: the game's fonts do not have U+0142") != std::string::npos, "letters: the log says which");
}

// Texts asked for on two threads while the language changes; what was handed out stays readable.
void Threads()
{
    const Str s{"t.thread", "English {0}"};
    std::atomic<bool> stop{false};
    std::atomic<int> wrong{0}, asked{0};
    const auto ask = [&] {
        std::vector<const char *> kept;
        while (!stop.load()) {
            const char *t = Tr(s);
            if (kept.size() < 2000) {
                kept.push_back(t);
            }
            const std::string text = t;
            if (text != s.english && text.compare(0, 9, "Taal {0} ") != 0) {
                ++wrong;
            }
            ++asked;
        }
        for (const char *t : kept) {
            const std::string text = t;
            wrong += text != s.english && text.compare(0, 9, "Taal {0} ") != 0;
        }
    };
    std::thread a(ask), b(ask);
    for (int i = 0; i < 1000; ++i) {
        UseStrings({{"test", "t.thread - = Taal {0} " + std::to_string(i) + "\n"}}, nullptr);
        if (i % 7 == 0) {
            UseEnglish();
        }
    }
    while (asked.load() < 1000) {
        Sleep(1);
    }
    stop = true;
    a.join();
    b.join();
    Check(wrong.load() == 0, "threads: 1,000 changes while two threads ask: always a whole text");

    // Two threads ask for the same text first, at the same moment: one answer, one line in the log.
    constexpr int kRounds = 300;
    const Str fits{"t.first_fits", "Load"}, not_{"t.first_not", "Load"};
    std::atomic<int> round{0}, ready{0}, different{0};
    const auto first = [&] {
        for (int i = 1; i <= kRounds; ++i) {
            ++ready;
            while (round.load() < i) {
            }
            different += std::strcmp(Tr(fits), "Laden") != 0 || Tr(not_) != not_.english;
        }
        ++ready;
    };
    std::thread c(first), d(first);
    for (int i = 1; i <= kRounds + 1; ++i) {
        while (ready.load() < 2 * i) { // both are done with the round before
            Sleep(0);
        }
        if (i <= kRounds) {
            UseStrings({{"first", "t.first_fits - = Laden\nt.first_not 00000000 = Laden\n"}}, nullptr);
            round = i;
        }
    }
    c.join();
    d.join();
    Check(different.load() == 0, "threads: two ask first together: the same answer");
    Check(Times(LogText(), "t.first_not: the English text is shown") == kRounds, "threads: ... and one line in the log");
    UseEnglish();
}

// Every text with values, made by the C library's format as it once was and by ours; the samples all differ, so that two
// values in the wrong order show.
void Sentences()
{
    namespace mt = core::options::menu_text;
    namespace nt = core::ui::notice;
    UseEnglish();
    const auto old = [](const char *format, auto... values) {
        char text[512];
        std::snprintf(text, sizeof(text), format, values...);
        return std::string(text);
    };
    const char *const s = "{1} %s", *const t = "B {0}", *const u = "%d C";
    Check(Format(nt::kZoomFormat, 125) == old("Zoom: %d%%", 125), "sentence: the zoom");
    Check(Format(mt::kKeepCountdown, 15) == old("The previous setting comes back in %d s.", 15), "sentence: the countdown");
    Check(Format(mt::kKeyInUse, s, t) == old("%s is taken by \"%s\".", s, t),
          "sentence: a key in use");
    Check(Format(mt::kOverlayName, s) == old("%s overlay", s), "sentence: an overlay's name");
    Check(Format(mt::kReplayMissingFile, s, t) == old("The file \"%s\" is missing from the %s folder.", s, t),
          "sentence: a file missing for a replay");
    Check(Format(mt::kUpdatesFailed, s) == old("Your browser could not be opened. The page is:\n%s", s),
          "sentence: no browser");
    Check(Format(mt::kSaved, s) == old("Saved %s", s), "sentence: when a city was saved");
    Check(Format(mt::kSaveDateAfter, s, t, 117) == old("%s %s %d", s, t, 117) &&
              Format(mt::kSaveDateBefore, s, 584, t) == old("%s %d %s", s, 584, t),
          "sentence: a preview's date, before and after year 1");
    Check(Format(mt::kSaveMission, s, 3) == old("%s, episode %d", s, 3), "sentence: an episode");
    Check(Format(mt::kSideUnemployedValue, 206, 8) == old("%d (%d%%)", 206, 8) &&
              Format(mt::kSideMonths, 7) == old("%d months", 7) && Format(mt::kSideDiscontented, 4) == old("%d discontented", 4),
          "sentence: the side panel's");
    const Str resolution{"dialog.display.resolution", "Resolution: {0} x {1}"};
    Check(Format(resolution, 2048, 1152) == old("Resolution: %d x %d", 2048, 1152), "sentence: the resolution");
    Check(Format(Str{"t.untested", "Untested {0}: {1} was made for the {2}."}, s, t, u) ==
              old("Untested %s: %s was made for the %s.", s, t, u),
          "sentence: three texts");
}

// A text for the game to hold on to.
void Kept()
{
    const char *const plain = "Load", *const french = "\xc3\x89t\xc3\xa9", *const other = "\xc3\x89t\xc3\xa9s";
    const char *const kept = KeptForGame(french);
    Check(KeptForGame(plain) == plain, "kept: ASCII only: the same pointer");
    Check(std::string(kept) == "\xc9t\xe9" && KeptForGame(french) == kept, "kept: converted once, the same pointer again");
    Check(std::string(KeptForGame(other)) == "\xc9t\xe9s" && std::string(kept) == "\xc9t\xe9", "kept: another text beside it");
}

void Convert()
{
    bool all = true;
    for (int i = 1; i < 256; ++i) {
        for (int k = 1; k < 256; ++k) {
            const char two[3] = {static_cast<char>(i), static_cast<char>(k), 0};
            const std::string ours = FromGame(two);
            all = all && cjk::Classify(ours) != cjk::Kind::OneByte && std::string(ForGame(ours.c_str()).Get()) == two;
        }
    }
    Check(all, "convert: every two bytes of the game's, in and out again");
    Check(FromGame("caf\xe9 \x8c\x99") == "caf\xc3\xa9 \xc5\x92\xe2\x84\xa2", "convert: from the game");
    const char *ascii = "Load a saved game";
    const ForGame same(ascii);
    Check(same.Get() == ascii, "convert: ASCII only: the same pointer");
    const std::string both = FormatPattern("{0} \xc3\xa9t\xc3\xa9", FromGame("caf\xe9"));
    Check(std::string(ForGame(both.c_str()).Get()) == "caf\xe9 \xe9t\xe9", "convert: the game's \xe9 and ours in one text");
    const char *raw = "caf\xe9 x";
    Check(ForGame(raw).Get() == raw, "convert: the game's bytes that came in unconverted: as they are");
    Check(std::string(ForGame("a\xe5\xad\x98z").Get()) == "a?z", "convert: a character without a byte: ?");
    Check(std::string(ForGame("\xc3\xa9" "a\xc3").Get()) == "\xe9" "a", "convert: cut off at the end: left out");
    Check(std::string(ForGame(nullptr).Get()).empty() && std::string(ForGame("").Get()).empty(), "convert: nothing");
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
    at(0xc9) = 106; // É
    at(0xd3) = 120; // Ó
    at(0xd6) = 123; // Ö
    n = Changes(table, nullptr, 0, kCapitalE | kCapitalO, c);
    Check(n == 6 && value(n, 0xc8) == 115 && value(n, 0xca) == 116 && value(n, 0xd6) == 120 && value(n, 0xd3) == 121 &&
              value(n, 0xd4) == 122 && value(n, 0xd2) == 123,
          "glyphs: capital E, and the four O in their other order");
    n = Changes(table, nullptr, 0, kCapitalE | kPlainE, c);
    Check(n == 3 && value(n, 0xc9) == 115 && value(n, 0xca) == 116, "glyphs: 106 a plain E: É is 115");
    // Which are the font's own and which are made: never both; È by the font.
    int own = 0, ours = 0;
    bool both = false;
    for (int ch = 0x80; ch < 0x100; ++ch) {
        const unsigned char k = static_cast<unsigned char>(ch);
        own += HasImage(k, 0) ? 1 : 0;
        ours += IsMade(k, 0) ? 1 : 0;
        both = both || (HasImage(k, kCapitalE) && IsMade(k, kCapitalE)) || (HasImage(k, 0) && IsMade(k, 0));
    }
    Check(own == 53 && ours == 35 && !both && HasImage(0xc8, 0) && IsMade(0xc8, kCapitalE) && !IsMade('a', 0) && !IsMade(0x80, 0),
          "glyphs: the fonts' own letters and the made ones");
    // Which characters have an image never changes (the per-string functions only ask that).
    bool same = true;
    for (unsigned s = 0; s < 16; ++s) {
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

// --- The letters the fonts do not have, as the game draws and measures them: the four functions as the games have them, on
// a table and image entries here. ---
namespace in_game {

using letters_font::Font;
using letters_font::Picture;
using made_letters::kNone;

constexpr int kFontFirst[3] = {0, 40, 300}, kLine = 9;
Font g_font[3]; // by group
unsigned char g_table[224];
unsigned char g_entries[600 * 72];
std::map<int, std::vector<BYTE>> g_pixels; // plain rows, as the game holds an image that is not packed
struct Drawing {
    int x = 0, y = 0;
    Picture picture;
};
Drawing g_drawn;
int g_drawings = 0;
bool g_reads = true;
bool g_drawFaults = false; // the game's own drawing fails, in the middle
bool g_longRun = false;    // more pixels at a time than the font of one color is drawn with

unsigned char *Entry(int image)
{
    return image >= 0 && image < 600 ? g_entries + 72 * image : nullptr;
}

int LineHeight()
{
    return kLine;
}

Picture Shown(const unsigned char *e)
{
    const int w = *reinterpret_cast<const short *>(e + 0x14), h = *reinterpret_cast<const short *>(e + 0x16);
    const BYTE *from = *reinterpret_cast<BYTE *const *>(e);
    Picture p(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w;) {
            int n = 1, step = 1;
            if (e[0x33]) {
                step = *from++;
                n = step;
                g_longRun = g_longRun || (step != 0xff && step > 16);
                if (step == 0xff) { // nothing there
                    x += *from++;
                    continue;
                }
            }
            for (; n > 0; --n, ++x, from += 2) {
                p.At(x, y) = static_cast<uint16_t>(from[0] | from[1] << 8); // over the edge: caught by At in a checked build
            }
        }
    }
    return p;
}

int Draw(int font, int character, int x, int y, int line, bool measure)
{
    const int number = g_table[character & 0xff];
    if (number == 0) {
        return 0;
    }
    const unsigned char *e = Entry(font + number - 1);
    if (g_drawFaults) {
        *reinterpret_cast<volatile int *>(16) = 1;
    }
    const unsigned char two[] = {0xca, 0xd1};
    if (!measure) {
        const int h = *reinterpret_cast<const short *>(e + 0x16);
        g_drawn = {x, y - glyphs::GameLift(static_cast<unsigned char>((character & 0xff) + 0x20), h, line, two, 2), Shown(e)};
        ++g_drawings;
    }
    return *reinterpret_cast<const short *>(e + 0x14);
}

int __cdecl DrawGlyph(int font, int character, int x, int y)
{
    return Draw(font, character, x, y - 3, kLine, false);
}

int __cdecl RichDrawGlyph(int font, int character, int x, int y, int measure)
{
    return Draw(font, character, x, y, 11, measure != 0);
}

int __cdecl TextWidth(const char *text, int font)
{
    const int space = font == kFontFirst[1] ? 10 : 6, apart = font == kFontFirst[1] ? 1 : 0;
    int width = 0;
    for (int i = 0; i < 10000 && text[i]; ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        const int number = c < 0x20 ? 0 : g_table[c - 0x20];
        if (c == ' ') {
            width += space;
        }
        else if (number != 0) {
            width += *reinterpret_cast<const short *>(Entry(font + number - 1) + 0x14) + apart;
        }
    }
    return width;
}

int __cdecl CharWidth(int character, int font)
{
    const unsigned char c = static_cast<unsigned char>(character);
    const int number = c < 0x20 ? 0 : g_table[c - 0x20];
    return c == 0 ? 0 : c == ' ' ? 4 : number == 0 ? 0 : *reinterpret_cast<const short *>(Entry(font + number - 1) + 0x14) + 1;
}

int GroupOf(int font)
{
    return font == kFontFirst[1] ? 1 : font == kFontFirst[2] ? 2 : 0;
}

// The font's images by number; the table has its letters in that order. For a font that is not known there would be some too.
bool Read(int group, int number, Picture *out)
{
    if (!g_reads) {
        return false;
    }
    for (const auto &image : g_font[group > 0 ? group : 1]) {
        if (--number == 0) {
            *out = image.second;
            return true;
        }
    }
    return false;
}

bool g_readFaults = false;

bool ReadOrFault(int group, int number, Picture *out)
{
    return g_readFaults ? *reinterpret_cast<volatile const int *>(16) != 0 : Read(group, number, out);
}

void Test()
{
    using namespace glyphs;
    g_font[1] = letters_font::Make(made_letters::Stroke::Light);
    g_font[2] = letters_font::Make(made_letters::Stroke::Edged);
    for (int group = 1; group <= 2; ++group) {
        int number = 0;
        for (const auto &image : g_font[group]) {
            const Picture &p = image.second;
            const int at = kFontFirst[group] + number++;
            g_table[image.first - 0x20] = static_cast<unsigned char>(number);
            for (const uint16_t v : p.pixels) {
                g_pixels[at].push_back(static_cast<BYTE>(v & 0xff));
                g_pixels[at].push_back(static_cast<BYTE>(v >> 8));
            }
            unsigned char *e = Entry(at);
            const BYTE *const pixels = g_pixels[at].data();
            std::memset(e, 0x55, 72);
            std::memcpy(e, &pixels, 4);
            *reinterpret_cast<short *>(e + 0x14) = static_cast<short>(p.width);
            *reinterpret_cast<short *>(e + 0x16) = static_cast<short>(p.height);
            e[0x33] = 0;
        }
    }
    // As the games' tables: some of the letters without an image have another letter's, some none, the no-break space too.
    for (const unsigned char c : {0x85, 0x92, 0xc3, 0xd5, 0xa0, 0x80}) {
        g_table[c - 0x20] = g_table[0xe0 - 0x20];
    }
    const auto site = [](const char *name, const void *function) {
        core::site::Site s{name, reinterpret_cast<DWORD>(function), {}};
        std::memcpy(s.expect, function, sizeof(s.expect));
        return s;
    };
    static const core::site::Site draw = site("draw", reinterpret_cast<const void *>(&DrawGlyph)),
                                  rich = site("rich", reinterpret_cast<const void *>(&RichDrawGlyph)),
                                  text = site("text", reinterpret_cast<const void *>(&TextWidth)),
                                  one = site("one", reinterpret_cast<const void *>(&CharWidth));
    static const Sites sites{draw, rich, text, one};
    static const unsigned switches[3] = {0, 0, kEdged};
    static const unsigned char two[] = {0xca, 0xd1};
    unsigned char english[224];
    std::memcpy(english, g_table, sizeof(english));
    const Game game{reinterpret_cast<DWORD>(g_table), nullptr, 0, Fonts{switches, 3, &GroupOf},
                    Heights{&Entry, &LineHeight, 11, two, 2}, English{nullptr, 0, english}};
    int count = 0;
    const core::site::Detour *d = Detours(sites, game, &count);
    const auto drawIt = reinterpret_cast<decltype(&DrawGlyph)>(d[0].detour);
    const auto richIt = reinterpret_cast<decltype(&RichDrawGlyph)>(d[1].detour);
    const auto widthOf = reinterpret_cast<decltype(&TextWidth)>(d[2].detour);
    const auto widthOfOne = reinterpret_cast<decltype(&CharWidth)>(d[3].detour);

    // What the fonts can show, asked before anything is made.
    const unsigned char *shown = Prepare(sites, game);
    Check(shown && shown['A' - 0x20] && !shown['#' - 0x20] && shown[0xe9 - 0x20] && shown[0xc7 - 0x20] && shown[0x93 - 0x20] &&
              shown[0xa0 - 0x20] && !shown[0x80 - 0x20] && !shown[0xa9 - 0x20],
          "made: shown: the font's own and the made ones, not a sign with another letter's image");
    std::string sentence = "\xc3\x87" "a \xe2\x80\x9c" "b\xe2\x80\x9d", euro = "a \xe2\x82\xac";
    char32_t missing = 0;
    Check(shown && Showable(&sentence, shown, &missing) && !Showable(&euro, shown, &missing) && missing == 0x20ac,
          "made: a text of ours with them is used, one with the euro sign is not");
    static unsigned char nothing[224];
    const std::string before = sentence;
    UseLetters(shown);
    core::lang::Prepare(GameFiles{"test", nullptr, 0, 0, false}, "", kEnglish, "", nothing, false);
    Check(ShowableNow(&sentence) && !ShowableNow(&euro) && sentence == before, "made: ... also for the names in a pack.ini");
    UseLetters(nullptr);
    core::lang::Prepare(GameFiles{"test", nullptr, 0, 0, false}, "", kEnglish, "", nothing, false);
    Check(!ShowableNow(&sentence), "made: ... another edition: its own table tells");
    unsigned char otherTable[224];
    std::memcpy(otherTable, english, sizeof(otherTable));
    otherTable[0xe0 - 0x20] ^= 1;
    Check(!Prepare(sites, Game{game.table, nullptr, 0, game.fonts, game.heights, English{nullptr, 0, otherTable}}),
          "made: another edition's table: nothing is told");
    Detours(sites, game, &count);

    // Every character of both fonts, and one that is not known, before and with the letters made.
    struct Seen {
        int width[4];
        Drawing drawn[2];
    };
    std::vector<unsigned char> entries(g_entries, g_entries + sizeof(g_entries));
    unsigned char outside[224];
    bool kept = true;
    const int fonts[] = {kFontFirst[1], kFontFirst[2], kFontFirst[1] + 1};
    const auto look = [&](int font, int c) {
        Seen s{};
        const char alone[] = {static_cast<char>(c), 0}, twice[] = {'a', static_cast<char>(c), ' ', static_cast<char>(c), 0};
        g_drawn = {};
        s.width[0] = drawIt(font, c - 0x20, 5, 50);
        s.drawn[0] = g_drawn;
        g_drawn = {};
        s.width[1] = richIt(font, c - 0x20, 5, 50, 0);
        s.drawn[1] = g_drawn;
        const int drawings = g_drawings;
        kept = kept && richIt(font, c - 0x20, 5, 50, 1) == s.width[1] && g_drawings == drawings;
        s.width[2] = widthOf(alone, font);
        s.width[3] = widthOfOne(c, font);
        kept = kept && widthOf(twice, font) == widthOf("a ", font) + 2 * s.width[2];
        kept = kept && std::memcmp(outside, g_table, sizeof(outside)) == 0 &&
               std::memcmp(entries.data(), g_entries, sizeof(g_entries)) == 0;
        return s;
    };
    std::map<std::pair<int, int>, Seen> was;
    std::memcpy(outside, g_table, sizeof(outside));
    for (const int font : fonts) {
        for (int c = 0x21; c < 0x100; ++c) {
            was[{font, c}] = look(font, c);
        }
    }
    Check(kept, "made: not in use: the table and the images as the game has them after every call");
    MakeForTest(&Read);
    std::memcpy(outside, g_table, sizeof(outside));
    bool all = true, onlyOurs = true;
    for (int c = 0x20; c < 0x100; ++c) {
        const unsigned char k = static_cast<unsigned char>(c);
        all = all && (!IsMade(k, 0) || g_table[c - 0x20] != 0);
        onlyOurs = onlyOurs && (g_table[c - 0x20] == english[c - 0x20] || (IsMade(k, 0) && english[c - 0x20] == 0) || c == 0xa0);
    }
    Check(all && onlyOurs && g_table[0xa0 - 0x20] == 0, "made: in the table between calls every one has a number, the no-break space none");
    const auto sameDrawing = [](const Drawing &a, const Drawing &b, bool height) {
        return a.x == b.x && (!height || a.y == b.y) && a.picture.width == b.picture.width && a.picture.pixels == b.picture.pixels;
    };
    bool same = true, right = true, sizes = true, places = true, own = true, unknown = true;
    for (const int font : fonts) {
        const int group = GroupOf(font);
        const made_letters::Kind kind(group == 2 ? made_letters::Stroke::Edged : made_letters::Stroke::Light, false);
        const made_letters::Own images = [group](unsigned char c) {
            const auto at = g_font[group].find(c);
            return at == g_font[group].end() ? nullptr : &at->second;
        };
        for (int c = 0x21; c < 0x100; ++c) {
            const unsigned char k = static_cast<unsigned char>(c);
            const Seen a = was[{font, c}], b = look(font, c);
            made_letters::Made m;
            int up = 0;
            const int apart = font == kFontFirst[1] ? 1 : 0;
            if (c == 0xa0) {
                same = same && b.width[0] == 0 && b.width[1] == 0 && b.width[2] == widthOf(" ", font) && b.width[3] == 4;
            }
            else if (group != 0 && IsMade(k, 0)) {
                right = right && made_letters::Make(k, kind, images, &m) && b.drawn[0].picture.pixels == m.picture.pixels &&
                        b.drawn[1].picture.pixels == m.picture.pixels && b.drawn[0].picture.width == m.picture.width;
                sizes = sizes && b.width[0] == m.picture.width && b.width[1] == m.picture.width &&
                        b.width[2] == m.picture.width + apart && b.width[3] == m.picture.width + 1;
                places = places && b.drawn[0].x == 5 && b.drawn[0].y == 47 - m.up && b.drawn[1].y == 50 - m.up;
                Picture given;
                int from = 0;
                right = right && Letter(group, k, &given, &from) && given.pixels == m.picture.pixels && from == m.up;
            }
            else {
                const bool moved = group != 0 && made_letters::OwnUp(k, kind, images, &up);
                bool *const as = group == 0 ? &unknown : &same;
                *as = *as && sameDrawing(a.drawn[0], b.drawn[0], !moved) && sameDrawing(a.drawn[1], b.drawn[1], !moved) &&
                      std::memcmp(a.width, b.width, sizeof(a.width)) == 0;
                own = own && (!moved || (b.drawn[0].y == 47 - up && b.drawn[1].y == 50 - up));
            }
        }
    }
    Check(!g_longRun, "made: never more than 16 pixels at a time");
    Check(same, "made: every other character is drawn and measured as before, pixel by pixel");
    Check(right, "made: the picture on the screen is the one put together, in both kinds of text");
    Check(sizes, "made: ... as wide for the game's four functions as it is");
    Check(places, "made: ... the letter in it on the line of the plain ones");
    Check(own, "made: ç, ø, Ø and ß on the line too");
    Check(unknown, "made: a font that is not known: as the game draws it");
    Check(kept, "made: the table and the images back after every call, a text as wide as its letters");
    const std::string longText(10050, '\xc7');
    Check(widthOf(longText.c_str(), kFontFirst[2]) == 10000 * widthOf("\xc7", kFontFirst[2]), "made: a text without an end: 10000 characters, as the game");
    Picture given;
    int up = 99;
    Check(Letter(1, 0xe9, &given, &up) && up == 4 - 3 && given.pixels == g_font[1].at(0xe9).pixels && !Letter(0, 0xe9, &given, &up) &&
              !Letter(3, 0xe9, &given, &up) && !Letter(1, 0x80, &given, &up),
          "made: for a module that draws itself: the font's own letter and how far up");
    Check(GamesNumber(0xd0, g_table[0xd0 - 0x20]) == 0 && g_table[0xd0 - 0x20] != 0 && GamesNumber(0x92, 1) == english[0x92 - 0x20],
          "made: ... and the number the game has for one");
    // The game's drawing fails in the middle and whoever called it goes on: nothing of the letter stays.
    static core::diag::Feature window{"a window that draws (test)"};
    struct Call {
        decltype(&DrawGlyph) draw;
    } call{drawIt};
    const int nWide = widthOf("n", kFontFirst[1]);
    g_drawFaults = true;
    const bool failed = !core::diag::Guarded(window, [](void *p) { static_cast<Call *>(p)->draw(kFontFirst[1], 0xcb - 0x20, 5, 50); }, &call);
    g_drawFaults = false;
    Check(failed && std::memcmp(entries.data(), g_entries, sizeof(g_entries)) != 0, "made: a fault in the game's drawing: the letter's image is left");
    Check(widthOf("n", kFontFirst[1]) == nWide && std::memcmp(outside, g_table, sizeof(outside)) == 0 &&
              std::memcmp(entries.data(), g_entries, sizeof(g_entries)) == 0,
          "made: ... and gone before the next letter");
    // The images cannot be read: each as the game has it.
    g_reads = false;
    MakeForTest(&Read);
    std::memcpy(outside, g_table, sizeof(outside));
    bool games = true;
    for (int c = 0x80; c < 0x100; ++c) {
        const Seen b = look(kFontFirst[2], c), &a = was[{kFontFirst[2], c}];
        games = games && (c == 0xa0 || (sameDrawing(a.drawn[0], b.drawn[0], !IsMade(static_cast<unsigned char>(c), 0)) &&
                                        std::memcmp(a.width, b.width, sizeof(a.width)) == 0));
    }
    Check(games && kept, "made: the images cannot be read: every letter as without this");
    g_reads = true;
    MakeForTest(nullptr);
    Check(std::memcmp(g_table, english, sizeof(english)) == 0, "made: no longer in use: the game's table");
    Check(shown && shown['A' - 0x20] && shown[0xe9 - 0x20] && !shown[0xc7 - 0x20] && !shown[0x93 - 0x20] && !shown[0xa0 - 0x20] &&
              GamesNumber(0xd0, 7) == 7 && !Letter(1, 0xe9, &given, &up),
          "made: ... and only the font's own letters are shown");
    // A font with the pairs the other way round, and the capital E's: the same letters made.
    std::map<int, Picture> straight;
    MakeForTest(&Read);
    for (int c = 0x80; c < 0x100; ++c) {
        if (IsMade(static_cast<unsigned char>(c), 0) && Letter(1, static_cast<unsigned char>(c), &given, &up)) {
            straight[c] = given;
        }
    }
    MakeForTest(nullptr);
    static const unsigned turned[3] = {0, kLower, kEdged};
    const Game other{game.table, nullptr, 0, Fonts{turned, 3, &GroupOf}, game.heights, game.english};
    const auto turn = [] {
        for (const auto &[a, b] : {std::pair{0xe0, 0xe2}, {0xe8, 0xea}, {0xec, 0xee}, {0xf2, 0xf4}, {0xf9, 0xfb}}) {
            std::swap(g_table[a - 0x20], g_table[b - 0x20]);
        }
    };
    Detours(sites, other, &count);
    turn();
    MakeForTest(&Read);
    bool alike = straight.size() > 30;
    for (const auto &[c, picture] : straight) {
        alike = alike && Letter(1, static_cast<unsigned char>(c), &given, &up) && given.pixels == picture.pixels;
    }
    Check(alike, "made: the same from a font that has its images in another order");
    MakeForTest(nullptr);
    turn();
    Check(std::memcmp(g_table, english, sizeof(english)) == 0, "made: ... the table back");
    // A fault while one is made: the game's own from then on. (Last: the feature stays off.) In the font whose table is
    // changed for the call as well, and in a text with a letter made before: its number is changed already.
    Detours(sites, other, &count);
    turn();
    std::memcpy(english, g_table, sizeof(english));
    MakeForTest(&ReadOrFault);
    const int plain = TextWidth("a", kFontFirst[1]), wider = widthOf("a\xc7", kFontFirst[1]);
    g_readFaults = true;
    Check(wider > plain && widthOf("a\xc7\xcf", kFontFirst[1]) == plain && std::memcmp(g_table, english, sizeof(english)) == 0,
          "made: a fault in a text, one letter already changed: measured as the game does, its own table back");
    const int drawings = g_drawings;
    Check(drawIt(kFontFirst[1], 0xc7 - 0x20, 5, 50) == 0 && g_drawings == drawings && std::memcmp(g_table, english, sizeof(english)) == 0 &&
              std::memcmp(entries.data(), g_entries, sizeof(g_entries)) == 0 && widthOf("a\xc7", kFontFirst[1]) == TextWidth("a", kFontFirst[1]),
          "made: ... and images, and from then on");
    drawIt(kFontFirst[1], 0xe0 - 0x20, 5, 50);
    Check(std::memcmp(g_table, english, sizeof(english)) == 0, "made: ... nothing put back over it later");
    Check(!Letter(1, 0xc7, &given, &up), "made: ... nothing for the others either");
}

} // namespace in_game

// Our texts marked and longer, without a language (UsePretended, PretendIfAsked).
void Pretended()
{
    const std::string open = "\xc2\xbf", close = "\xc2\xa1";
    UseEnglish();
    SetEnvironmentVariableW(kPretendVariable, nullptr);
    PretendIfAsked();
    const Str load{"t.load", "Load"}, again{"t.other", "Load"};
    Check(Tr(load) == load.english, "pretended: not asked for: the English itself");
    SetEnvironmentVariableW(kPretendVariable, L"0      ");
    PretendIfAsked();
    Check(Tr(load) == open + "Load" + close, "pretended: 0 (padded with spaces): only marked");
    Check(Tr(load) == Tr(load) && Tr(again) == Tr(load), "pretended: the same text, the same pointer");
    const char *const before = Tr(load);
    UsePretended(100);
    Check(Tr(load) == open + "Load ene" + close, "pretended: twice as long");
    Check(before == open + "Load" + close, "pretended: a text handed out before stays");
    const Str values{"t.values", "{0}% of {1}\nAll"};
    Check(Tr(values) == open + "{0}% of {1} enenene en\nAll en" + close,
          "pretended: every line longer, the {values} as they are");
    Check(Format(values, 5, "x") == open + "5% of x enenene en\nAll en" + close, "pretended: ... and filled in");
    const Str numbers{"t.numbers", "{0} ({1}%)"}, comma{"t.comma", ","}, none{"t.none", ""};
    Check(std::string(Tr(numbers)) == numbers.english && std::string(Tr(comma)) == "," && std::string(Tr(none)).empty(),
          "pretended: without a letter of its own: as it is");
    std::string text = Tr(values);
    unsigned char letters[224];
    std::memset(letters, 1, sizeof(letters));
    char32_t missing = 0;
    Check(Showable(&text, letters, &missing), "pretended: letters the games can show");
    UseEnglish();
    SetEnvironmentVariableW(kPretendVariable, nullptr);
    Check(Tr(load) == load.english, "pretended: over");
}

} // namespace

int main(int argc, char **argv)
{
    if (argc == 4 && std::strcmp(argv[1], "keyed") == 0) { // a look at real files: test_lang keyed <language's> <English>
        const auto read = [](const char *path) {
            std::string all;
            if (std::FILE *f = std::fopen(path, "rb")) {
                char part[65536];
                for (size_t n; (n = std::fread(part, 1, sizeof(part), f)) > 0;) {
                    all.append(part, n);
                }
                std::fclose(f);
            }
            return all;
        };
        const std::string english = read(argv[3]);
        const Verdict v = CheckKeyed(read(argv[2]), english);
        std::printf("%d names; %s %s; %d missing%s%s\n", static_cast<int>(KeyedNames(english).size()), v.ok ? "used" : "not used",
                    v.why.c_str(), static_cast<int>(v.missing.size()), v.missing.empty() ? "" : ", the first ",
                    v.missing.empty() ? "" : v.missing[0].c_str());
        return v.ok ? 0 : 1;
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0); // what was checked before a crash is there to read
    std::remove("test_lang.log");
    core_log_open(GetModuleHandleW(nullptr), "test_lang.log");
    core::diag::InstallExceptionLog(); // the guard catches the faults (as in the DLL)
    Glyphs();
    Texts();
    FormatCodes();
    Messages();
    Keyed();
    Utf8Files();
    Packs();
    Folder();
    Lines();
    Strings();
    Letters();
    Threads();
    Convert();
    Sentences();
    Kept();
    Pretended();
    in_game::Test();
    std::printf("\n%s (%d failure(s))\n", g_failures ? "FAILED" : "ALL PASSED", g_failures);
    return g_failures ? 1 : 0;
}
