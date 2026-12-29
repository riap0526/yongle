// Offline test of core/lang/game_texts: the game's own texts out of a language folder's files in lines. A small game of its
// own keeps its files as the real ones do (an index of offsets into a buffer, a pointer to each event message) and finds a
// text as they do. What must hold: a translation that fits is found where the English was, everything else is byte for byte
// the English, and without a language nothing in the game's memory changes.
//
//   test_game_texts                                            the test
//   test_game_texts dump <the game's folder> <its text file> <language> <out> [<letters>]
//       a look at real files: every text the game would find with languages\<language> in that folder, one a line:
//       "<file>\t<key>\t<hex bytes>" (event messages: by the names in the player's file). letters: a file with the game's
//       letter table: as for a language without fonts of its own
//   test_game_texts room <the English text file> <text.txt or a whole file of a language> [<letters>]
//       which texts of a real language the game (the one this is built for) has no room for; fails when there is one, or when the
//       English itself does not fit (then a place is listed wrongly)
#include "core/hook/site.h"
#include "core/lang/eng_check.h"
#include "core/lang/font_text.h"
#include "core/lang/game_texts.h"
#include "core/lang/pack.h"
#include "core/lang/strings.h"
#include "core/lang/text_room.h"
#include "core/log.h"
#include TEXT_ROOMS

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// core/lang/glyphs.cpp's Attach hashes the font files; this test never attaches it.
namespace core::exe {
bool Sha256File(const wchar_t *, char *, std::uint64_t *)
{
    return false;
}
} // namespace core::exe

using namespace core::lang;
namespace gt = core::lang::game_texts;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-100s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

std::string Read(const std::string &path)
{
    std::string all;
    if (std::FILE *f = std::fopen(path.c_str(), "rb")) {
        char part[65536];
        for (size_t n; (n = std::fread(part, 1, sizeof(part), f)) > 0;) {
            all.append(part, n);
        }
        std::fclose(f);
    }
    return all;
}

void Write(const std::string &path, const std::string &data)
{
    if (std::FILE *f = std::fopen(path.c_str(), "wb")) {
        std::fwrite(data.data(), 1, data.size(), f);
        std::fclose(f);
    }
}

// The game: where its loading functions put what they read.
struct GameMemory {
    char *text = nullptr, *messages = nullptr;
    char index[0x1f5c] = {}, messagesIndex[0x13898] = {};
    std::vector<gt::EventName> names;
    std::vector<const char *> sentences;
    std::string sentencesText;
};
GameMemory g_memory;

unsigned long Address(const void *p)
{
    return static_cast<unsigned long>(reinterpret_cast<uintptr_t>(p));
}

char *Buffer(const std::string &data)
{
    char *b = new char[data.size() + 1];
    std::memcpy(b, data.data(), data.size());
    b[data.size()] = '\0';
    return b;
}

void LoadText(const std::string &file)
{
    if (g_memory.text) {
        std::memset(g_memory.text, 0xdd, 8); // freed: whoever finds a text here finds this
    }
    g_memory.text = Buffer(file.substr(0x1f5c));
    std::memcpy(g_memory.index, file.data() + 0x1c, 0x1f40);
}

void LoadMessages(const std::string &file)
{
    g_memory.messages = Buffer(file.substr(0x13898));
    std::memcpy(g_memory.messagesIndex, file.data(), 0x13898);
}

uint32_t U32(const char *at)
{
    uint32_t v = 0;
    std::memcpy(&v, at, 4);
    return v;
}

void Put32(std::string &s, size_t at, uint32_t v)
{
    std::memcpy(&s[at], &v, 4);
}

// As the game finds a text: it counts zeros from the group's start, not one after a control character, and passes over the
// control characters before the text.
const char *TextAt(int group, int index)
{
    const char *p = g_memory.text + U32(g_memory.index + 8 * group);
    for (; index > 0; ++p) {
        if (*p == 0 && (static_cast<unsigned char>(p[-1]) >= 0x20 || p[-1] == 0)) {
            --index;
        }
    }
    while (static_cast<unsigned char>(*p) < 0x20) {
        ++p;
    }
    return p;
}

// The same without passing over empty ones: what is there.
std::string ExactlyAt(int group, int index)
{
    const char *p = g_memory.text + U32(g_memory.index + 8 * group);
    for (; index > 0; ++p) {
        if (*p == 0 && (static_cast<unsigned char>(p[-1]) >= 0x20 || p[-1] == 0)) {
            --index;
        }
    }
    const char *end = p;
    while (!(*end == 0 && (end == p || static_cast<unsigned char>(end[-1]) >= 0x20))) {
        ++end;
    }
    return std::string(p, end);
}

const char *MessageAt(int message, int field)
{
    const uint32_t offset = U32(g_memory.messagesIndex + 0x18 + 80 * message + 0x44 + 4 * field);
    return offset ? g_memory.messages + offset : "";
}

constexpr gt::Fixed kFixed[] = {{2, 1}, {3, -1}};
gt::Game g_game{0, 0, 0, 0, kFixed, 2, 4, 9, 9, 30};
const GameFile kFiles[] = {{"Game_Text.eng", FileKind::Text},
                           {"Game_Editor_Text.eng", FileKind::Text},
                           {"Game_MM.eng", FileKind::Messages},
                           {"Model\\Game eventmsg.txt", FileKind::Keyed}};
const GameFiles kGame{"zeus", kFiles, 4, 0, true};

struct Group {
    int number;
    std::vector<std::string> texts;
    int count = -1; // what the index says; -1: as many as there are
};

std::string MakeText(const std::vector<Group> &groups)
{
    std::string s(0x1f5c, '\0'), strings;
    std::memcpy(&s[0], "Test textfile", 13);
    uint32_t total = 0;
    for (const Group &g : groups) {
        Put32(s, 0x1c + 8 * g.number, static_cast<uint32_t>(strings.size()));
        const int count = g.count < 0 ? static_cast<int>(g.texts.size()) : g.count;
        Put32(s, 0x1c + 8 * g.number + 4, static_cast<uint32_t>(count));
        total += static_cast<uint32_t>(count);
        for (const std::string &t : g.texts) {
            strings += t;
            strings += '\0';
        }
    }
    Put32(s, 16, static_cast<uint32_t>(groups.size()));
    Put32(s, 20, total);
    return s + strings;
}

std::string MakeMessages(const std::vector<std::vector<std::string>> &messages)
{
    std::string s(0x13898, '\0');
    std::memcpy(&s[0], "Test MM file.", 13);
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

std::string Line(const std::string &key, const std::string &english, const std::string &text)
{
    return key + " " + Fingerprint(english) + " = " + text + "\n";
}

const char *Why(const char *english, const char *translation, const gt::Tags *tags = nullptr)
{
    return gt::Misfit(english, translation, tags);
}

void Codes()
{
    Check(!Why("Pause", "Pauze") && !Why("%d of %s", "%d van %s") && !Why("100%", "100 procent") && !Why("Go", "5% meer"),
          "codes: a translation with the same ones, or with a plain '%' where nothing is put in");
    Check(Why("%d of %s", "%s van %d") && Why("%d", "geen") && Why("geen", "%d") && Why("%s", "%d") && Why("%d%%", "%d"),
          "codes: other values, or in another order (the game takes them by their order): not used");
    Check(Why("%d gold", "%d goud, 5% meer") && !Why("%d gold", "%d goud, 5%% meer") == false,
          "codes: a loose '%' in a text with values, or a \"%%\" the English has not: not used");
    Check(!Why("# people", "Mensen: #") && Why("# people", "Mensen") && Why("# of #", "#"), "codes: the game's number '#'");
    Check(!Why("@86Control panel", "@86a@86b") && Why("@86Control panel", "Paneel") && !Why("@Pone@Ltwo", "een twee"),
          "codes: a link has to be there, more of them and other line ends are the translation's affair");
    Check(!Why("@86Control panel", "@86a @87b") && !Why("Panel", "@999a") && Why("Panel", "@1000a") && Why("@86Control panel", "@86a @99999"),
          "codes: a link to another message too; not to one past the last");
    Check(!Why("[city_name] fell", "Gevallen: [City_Name]") && Why("[city_name] fell", "Gevallen") &&
              !Why("[amount] [item]", "[amount] [itemshort]") && !Why("a [ b", "a b") && !Why("[1]", "x"),
          "codes: without a list of the game's tags: the English text's own");
    const gt::Tags tags{"[a_city]", "[city_name]"};
    Check(!Why("[city_name] fell", "[a_city]", &tags) && !Why("[city_name] fell", "Gevallen", &tags) &&
              Why("[city_name] fell", "[nothing]", &tags) && !Why("[odd] fell", "[odd]", &tags),
          "codes: with it: the English text's or these, and any may be left out");
    const gt::Tags none;
    Check(Why("a [reason] b", "[reason] [reason_phrase]", &none) && Why("[city_name] fell", "[city name] viel", &none) &&
              Why("[city_name] fell", "[city_name viel", &none) && Why("fell", "[] viel", &none) && !Why("fell", "viel]", &none) &&
              !Why("[item] fell", "[itemshort] viel", &none),
          "codes: ... what would end the text there, or ask for what the message has not: not used");

    const auto prepared = [](std::string text, bool own, const unsigned char *table) {
        const char *why = gt::Prepare(&text, gt::Letters{own, table});
        return why ? std::string("!") : text;
    };
    unsigned char table[224] = {};
    table['a' - 0x20] = table[0xe9 - 0x20] = 1;
    Check(prepared("a\xc3\xa9 a", false, table) == "a\xe9 a" && prepared("b", false, table) == "!" &&
              prepared("\xe6\x9a\xab", false, table) == "!",
          "letters: the game's fonts: its own bytes; a letter they do not have: not used");
    Check(prepared("\xe6\x9a\xab\xe5\x81\x9c", true, table) == "\xe6\x9a\xab\xe5\x81\x9c" && prepared("\xe9", true, table) == "!" &&
              prepared("", true, table) == "!",
          "letters: a language's own fonts: UTF-8 as it is; not UTF-8, or empty: not used");
    Check(prepared("a\n", true, table) == "a" && prepared("a\n\n", false, table) == "a" && prepared("\n", true, table) == "!",
          "letters: no control character at the end, after which the game would not see where the text ends");

    // What the game reads as something else has no letter in its table.
    std::memset(table, 1, sizeof(table));
    for (const char c : std::string("[]@#&%_")) {
        table[c - 0x20] = 0;
    }
    const auto with = [&table](std::string text, const char *english) {
        const char *why = gt::Prepare(&text, gt::Letters{false, table}, english);
        return why ? std::string("!") : text;
    };
    Check(with("Brand in [city_name]", "Fire in [city_name]") == "Brand in [city_name]" && with("@PEen @86twee&drie", "@POne @86two&three") == "@PEen @86twee&drie" &&
              with("#: 5% van %d", "#: 5% of %d") == "#: 5% van %d" && with("Dag, [player_name]", "Hail, player_name]") == "Dag, [player_name]",
          "letters: the codes of the English text have none, and stay");
    Check(with("Knop:\t@86twee", "Button:\t@86two") == "Knop: @86twee", "letters: ... a tab is a blank");
    Check(with("Brand & rook", "Fire") == "!" && with("\xe6\x9a\xab [city_name]", "[city_name]") == "!", "letters: ... another one: not used");

    const gt::Lines lines = gt::ReadLines("x", "\xEF\xBB\xBF# comment\r\n1.0 - = Een\r\nPHRASE_A - r = Twee\n1.0 - = Drie\nbad\n", true);
    Check(lines.entries.size() == 2 && lines.entries.at("1.0").text == "Drie" && lines.entries.at("phrase_a").text == "Twee",
          "lines: a mark at the start, comments, a key again (the later one), names in any case");
}

std::vector<Group> Groups()
{
    return {{0, {"Pause", "Game paused", "", "Speed %d"}},
            {5, {"after the count", "and more"}, 0}, // shares its place with nothing; its texts have no keys
            {1, {"\x01Go", "Caf\xe9"}},
            {2, {"Farm", "farm.dat", "Fishery"}},
            {3, {"names", "of things"}},
            {4, {"A long notice", "Short", "Extra text"}, 2}};
}

void Made()
{
    std::string english = MakeText(Groups());
    // Group 6 starts where group 1 does and has no texts of its own; 7 is not used at all.
    Put32(english, 0x1c + 8 * 6, U32(english.data() + 0x1c + 8 * 1));
    const gt::Lines lines = gt::ReadLines(
        "x", Line("0.0", "Pause", "Pauze") + Line("0.1", "Another", "Spel") + Line("0.3", "Speed %d", "Snelheid %d") +
                 Line("1.0", "Go", "Ga") + Line("1.1", "Caf\xe9", "Koffie") + Line("6.0", "Go", "Fout") + Line("2.0", "Farm", "Boerderij") +
                 "2.1 - = fout\n3.0 - = fout\n" + Line("2.2", "Fishery", "Visserij") + Line("4.0", "A long notice", "Lange melding") +
                 Line("4.2", "Extra text", "Nog meer") + Line("5.0", "after the count", "Fout"), true);
    gt::MadeTexts made;
    gt::Result result;
    Check(gt::MakeTexts(english, lines, gt::Letters{false, nullptr}, g_game, &made, &result), "made: a text file");
    LoadText(english);
    const auto now = [&](int g, int i) { return std::string(TextAt(g, i)); };
    std::vector<std::string> before;
    for (int g = 0; g < 8; ++g) {
        for (int i = 0; i < 4; ++i) {
            before.push_back(now(g, i));
        }
    }
    // As core/lang/game_texts does with the game's index.
    const char *kept = Buffer(made.texts);
    for (int g = 0; g < 1000; ++g) {
        const uint32_t offset = static_cast<uint32_t>(Address(kept) + made.offsets[g] - Address(g_memory.text));
        std::memcpy(g_memory.index + 8 * g, &offset, 4);
    }
    Check(now(0, 0) == "Pauze" && now(0, 3) == "Snelheid %d" && now(2, 0) == "Boerderij" && now(2, 2) == "Visserij",
          "made: the translations where the English was");
    Check(now(0, 1) == "Game paused" && now(4, 1) == "Short", "made: from another English text, or none: English");
    Check(ExactlyAt(0, 2).empty() && now(0, 2) == "Snelheid %d", "made: an empty one stays, and the game passes over it");
    Check(now(1, 0) == "Ga" && ExactlyAt(1, 0) == "\x01Ga" && now(1, 1) == "Koffie", "made: the control character before a text");
    Check(now(2, 1) == "farm.dat" && now(3, 0) == "names" && now(3, 1) == "of things", "made: names stay, whatever the lines say");
    Check(now(6, 0) == "Ga" && now(5, 0) == "after the count" && now(5, 1) == "and more",
          "made: a group without a count: its texts are there, in English or as the group's at the same place");
    Check(now(4, 0) == "Lange melding" && now(4, 2) == "Nog meer", "made: a text after a group's count can have a line");
    Check(now(0, 4) == now(5, 0) && now(0, 4) == before[5 * 4], "made: past a group's end comes the next one, as before");
    if (result.used != 8 || result.left != 2) {
        std::printf("      %d used, %d left, first: %s\n", result.used, result.left, result.first.c_str());
    }
    Check(result.used == 8 && result.left == 2 && result.first == "0.1: it was made from another English text",
          "made: how many, and the first that is not");
    // Texts that nobody has to translate: not told as left, unless there is a line and it cannot be used.
    static constexpr gt::SameTexts kSame[] = {{4, 0, 1}, {0, 1, 1}};
    gt::Game same = g_game;
    same.same = kSame;
    same.sameCount = 2;
    result = {};
    Check(gt::MakeTexts(english, lines, gt::Letters{false, nullptr}, same, &made, &result) && result.used == 8 && result.left == 1 &&
              result.first == "0.1: it was made from another English text",
          "made: a text that is the same in every language and has no line is not told as left in English");
    static constexpr gt::SameTexts kOther[] = {{4, 2, 3}, {4, 0, 0}, {3, 1, 1}};
    same.same = kOther;
    same.sameCount = 3;
    result = {};
    Check(gt::MakeTexts(english, lines, gt::Letters{false, nullptr}, same, &made, &result) && result.left == 2,
          "made: ... the one before it, after it or in another group is");
    std::string bad = english;
    Put32(bad, 0x1c + 8 * 7, 1 << 20);
    Check(gt::MakeTexts(bad, lines, gt::Letters{false, nullptr}, g_game, &made, &result) && made.offsets[7] == gt::kStays &&
              made.offsets[0] != gt::kStays,
          "made: a group without texts that starts nowhere stays where it is; the others are made");
    Put32(bad, 0x1c + 8 * 7 + 4, 1);
    Check(!gt::MakeTexts(bad, lines, gt::Letters{false, nullptr}, g_game, &made, &result) &&
              !gt::MakeTexts("short", lines, gt::Letters{false, nullptr}, g_game, &made, &result),
          "made: a file that is none: nothing");
}

// The room of the game's places (core/lang/text_room.h).
namespace tr = core::lang::text_room;
constexpr tr::Row kRows[] = {
    {20, 4, false, {{0, 0, 0}, {0, 1, 1}}},                         // two behind each other
    {13, 1, false, {{1, 0, tr::kAll, 2}}},                           // the longest of a group, twice
    {11, 1, false, {{2, 0, 1}, {3, 0, tr::kAll, 1, true}}},          // out of one group or the other
    {9, 1, true, {{4, 0, 0}}},                                       // only in the editor
};
constexpr tr::Rooms kRooms{kRows, 4, "Game_Editor_Text.eng"};

std::string Long(const std::vector<tr::Text> &texts, bool editor = false)
{
    std::string out;
    for (const tr::TooLong &t : tr::Check(kRooms, texts, editor)) {
        out += std::to_string(texts[t.text].group) + "." + std::to_string(texts[t.text].index) + ":" + std::to_string(t.bytes) + ">" +
               std::to_string(t.most) + " ";
    }
    return out;
}

void Room()
{
    Check(Long({{0, 0, 5, 8}, {0, 1, 5, 8}}).empty() && Long({{0, 0, 5, 8}, {0, 1, 5, 9}}) == "0.0:17>16 0.1:17>16 ",
          "room: two texts that fit to the last byte; a byte more: both are English");
    Check(Long({{0, 0, 5, 5}, {0, 1, 5, 40}}) == "0.1:45>16 " && Long({{0, 0, 5, 1}, {0, 1, 5, 15}}).empty() &&
              Long({{0, 0, 5, 15}, {0, 1, 5, 1}}).empty() &&
              Long({{0, 0, 5, 3}, {0, 1, 5, 40}}) == "0.1:43>16 ",
          "room: one that is no longer than its English stays; a long one next to a short one fits");
    Check(Long({{0, 0, 12, 12}, {0, 1, 12, 12}}).empty(), "room: English that does not fit is not looked at");
    Check(Long({{1, 0, 3, 6}, {1, 1, 3, 6}, {1, 7, 3, 6}}).empty() && Long({{1, 0, 3, 6}, {1, 1, 3, 7}, {1, 2, 3, 8}}) == "1.2:16>12 1.1:14>12 ",
          "room: a text that is there twice counts twice; the longest go one after the other until the rest fits");
    Check(Long({{2, 0, 3, 4}, {3, 5, 3, 10}, {2, 2, 3, 30}}).empty() && Long({{2, 0, 3, 11}, {3, 5, 3, 12}}) == "3.5:12>10 2.0:11>10 ",
          "room: texts instead of each other: the longest of both groups, not the sum; one that is not in the list is not looked at");
    Check(Long({{4, 0, 3, 9}}).empty() && Long({{4, 0, 3, 9}}, true) == "4.0:9>8 ", "room: a place of the editor's counts there only");
    Check(!tr::Far(3, 200) && tr::Far(3, 201) && !tr::Far(100, 800) && tr::Far(100, 801) && Long({{9, 0, 3, 201}}) == "9.0:201>200 " &&
              Long({{9, 0, 3, 200}}).empty(),
          "room: a text of no place: only what is many times as long as the English");
    Check(tr::Tell({167, 19, 246, 600}, {0, 640, 486}) == "167.19: 640 bytes with the texts next to it, the game has room for 486",
          "room: what the log says");

    // In a file: the lengths are the bytes the game gets, without the control characters before a text.
    gt::Game game = g_game;
    game.rooms = &kRooms;
    const std::string english = MakeText({{0, {"\x02One", "Two"}}, {1, {"a", "b"}}, {4, {"Short", "Other"}}});
    const std::string six = "\xd0\x9e\xd0\xb4\xd0\xb8"; // three letters, six bytes
    const auto make = [&](const std::string &one, const std::string &two, bool editor, gt::Result *result) {
        gt::MadeTexts made;
        const gt::Lines lines = gt::ReadLines("x", "0.0 - = " + one + "\n0.1 - = " + two + "\n1.0 - = cc\n4.0 - = " + six + "abc\n4.1 - = Ander\n", false);
        *result = {};
        gt::MakeTexts(english, lines, gt::Letters{true, nullptr}, game, &made, result, editor);
        std::string all = made.texts;
        std::replace(all.begin(), all.end(), '\0', '|');
        return all;
    };
    gt::Result result;
    Check(make(six + "ab", six + "ab", false, &result) == "|\x02" + six + "ab|" + six + "ab|cc|b|" + six + "abc|Ander|| |" && result.left == 1,
          "room: a file whose translations fit, to the last byte");
    Check(make(six + "ab", six + "abc", false, &result) == "|\x02One|Two|cc|b|" + six + "abc|Ander|| |" && result.used == 3 && result.left == 3 &&
              result.first == "0.0: it is longer than the room the game has for it",
          "room: a byte more: these two in English, the others translated, and the places of all of them right");
    Check(make("a", "b", true, &result) == "|\x02" "a|b|cc|b|Short|Ander|| |", "room: ... the editor's file has its own places");
    const std::string control = MakeText({{0, {"One", "Two"}}, {1, {"\x02sixsix", "b"}}});
    gt::MadeTexts one;
    result = {};
    gt::MakeTexts(control, gt::ReadLines("x", "1.0 - = sevenss\n", false), gt::Letters{true, nullptr}, game, &one, &result, false);
    Check(result.used == 0 && one.texts.find("sixsix") != std::string::npos,
          "room: the control characters before the English text are not part of its length");
    // The titles of messages, one by one.
    static constexpr tr::Titles kTitles[] = {{1, 3, 2, 8}};
    static constexpr tr::Rooms kTitled{nullptr, 0, nullptr, kTitles, 1};
    game.rooms = &kTitled;
    const std::string messages = MakeMessages({{"Fire", "Sub", "Body"}, {"Rain", "Sub", "Body"}, {"Snow", "", ""}, {"Hail", "", ""}});
    gt::MadeMessages mm;
    result = {};
    gt::MakeMessages(messages,
                     gt::ReadLines("x", "0.title - = Vuur en vlam\n1.title - = Regenbui\n1.subtitle - = Regenachtig\n1.body - = Het regent\n"
                                        "2.title - = Sneeuwvlok\n3.title - = Hagel!!\n", false),
                     gt::Letters{true, nullptr}, game, &mm, &result);
    std::string shown = mm.texts;
    std::replace(shown.begin(), shown.end(), '\0', '|');
    Check(shown == "|Vuur en vlam|Regenachtig|Het regent|Sneeuwvlok|Hagel!!|" && mm.offsets[3] == 0 && result.used == 5,
          "titles: one that is a byte too long is English, its message and the other titles are translated");
    game.rooms = nullptr;
    Check(make(six + "ab", six + "abc", false, &result).find("One") == std::string::npos, "room: a game that lists none: all translated");
    Check(make(std::string(201, 'x'), "b", false, &result).find("One") != std::string::npos &&
              result.first == "0.0: it is many times as long as the English text",
          "room: ... but for one that is many times as long");
}

// Places of a file where the game's way to find a text matters.
void MadeEdges()
{
    // The first group of the file is not the first number: the numbers without texts start there too. Its first text is
    // empty, and one ends in a control character: the game does not see that one's end.
    const std::string english = MakeText({{1, {"", "After"}}, {5, {"One\n", "Two", "Three"}}});
    const gt::Lines lines = gt::ReadLines("x", Line("1.1", "After", "Na") + Line("5.1", "Three", "Drie"), true);
    gt::MadeTexts made;
    gt::Result result;
    Check(gt::MakeTexts(english, lines, gt::Letters{false, nullptr}, g_game, &made, &result), "edges: a text file");
    LoadText(english);
    Check(std::string(TextAt(1, 1)) == "After" && std::string(TextAt(5, 1)) == "Three", "edges: (as the game finds them)");
    const char *kept = Buffer(made.texts);
    for (int g = 0; g < 1000; ++g) {
        const uint32_t offset = static_cast<uint32_t>(Address(kept) + made.offsets[g] - Address(g_memory.text));
        std::memcpy(g_memory.index + 8 * g, &offset, 4);
    }
    Check(std::string(TextAt(1, 1)) == "Na", "edges: after an empty first text; a group that shares its start with unused ones");
    Check(std::string(TextAt(5, 1)) == "Drie", "edges: after a text whose end the game does not see");

    // The editors' file: more of it are names.
    const gt::Fixed inEditor[] = {{5, 1}};
    gt::Game game = g_game;
    game.editorFixed = inEditor;
    game.editorFixedCount = 1;
    gt::MadeTexts ofEditor, ofGame;
    Check(gt::MakeTexts(english, lines, gt::Letters{false, nullptr}, game, &ofEditor, &result, true) &&
              gt::MakeTexts(english, lines, gt::Letters{false, nullptr}, game, &ofGame, &result) &&
              ofEditor.texts.find("Drie") == std::string::npos && ofEditor.texts.find("Na") != std::string::npos &&
              ofGame.texts.find("Drie") != std::string::npos,
          "edges: a name an editor would store: English in the editors' file, translated in the game's");

    // An empty text that is a name: the game takes the next one that is not empty for it.
    const std::string names = MakeText({{2, {"Farm", "", "", "Editor", "Fishery"}, 2}});
    gt::Result ofNames;
    Check(gt::MakeTexts(names, gt::ReadLines("x", Line("2.0", "Farm", "Boerderij") + Line("2.3", "Editor", "Fout") + Line("2.4", "Fishery", "Visserij"), true),
                        gt::Letters{false, nullptr}, g_game, &made, &ofNames) &&
              made.texts.find("Editor") != std::string::npos && made.texts.find("Visserij") != std::string::npos && ofNames.used == 2 && ofNames.left == 0,
          "edges: the text the game finds for an empty name is one too, and not counted");

    std::string messages = MakeMessages({{"Fire", "", "Burned"}});
    messages[0x13898] = 'x'; // what is at the start is no message's
    gt::MadeMessages all;
    Check(gt::MakeMessages(messages, gt::ReadLines("x", Line("0.title", "Fire", "Brand") + Line("0.subtitle", "xFire", "Fout"), true),
                           gt::Letters{false, nullptr}, g_game, &all, &result) &&
              all.offsets[0] != 0 && all.offsets[1] == 0,
          "edges: a message without a subtitle gets none");
}

int CountInLog(const char *what)
{
    const std::string log = Read("test_game_texts.log");
    int n = 0;
    for (size_t at = 0; (at = log.find(what, at)) != std::string::npos; ++at) {
        ++n;
    }
    return n;
}

// The mistakes in the English sentences.
void PutRight()
{
    const std::string first = "Dear [leader_name], I am [leader_name].", second = "Hail, player_name].", other = "Cher [leader_name], je suis";
    const std::string firstPrint = Fingerprint(first), secondPrint = Fingerprint(second);
    const int firstBytes = static_cast<int>(first.size());
    const gt::Wrong wrong[] = {{"PHRASE_a", firstPrint.c_str(), firstBytes, "[leader_name],", "[player_name],"},
                               {"PHRASE_b", secondPrint.c_str(), static_cast<int>(second.size()), "player_name]", "[player_name]"},
                               {"PHRASE_a", firstPrint.c_str(), firstBytes, "I am", "I was"},
                               {"PHRASE_c", firstPrint.c_str(), firstBytes, "[leader_name]", "x"},
                               {"PHRASE_c", firstPrint.c_str(), firstBytes, "Dear me", "x"}};
    gt::Game game = g_game;
    game.wrongEvents = {};
    const gt::EventName names[] = {{0, "phrase_A"}, {1, "PHRASE_b"}, {2, "PHRASE_c"}, {3, "PHRASE_none"}, {4, nullptr}};
    const auto after = [&](std::vector<const char *> sentences) {
        gt::PutRight(names, sentences.data(), static_cast<int>(sentences.size()));
        std::string all;
        for (const char *s : sentences) {
            all += (s ? s : "-") + std::string("|");
        }
        return all;
    };
    gt::Attach(game);
    Check(!gt::PutsRight() && after({first.c_str(), second.c_str()}) == first + "|" + second + "|", "wrong: a game without any: nothing");
    game.wrongEvents = {wrong, 5};
    gt::Attach(game);
    Check(gt::PutsRight() && after({first.c_str(), second.c_str(), nullptr, nullptr}) ==
                                 "Dear [player_name], I was [leader_name].|Hail, [player_name].|-|-|",
          "wrong: two in one sentence, by the name of the sentence; one that is not there");
    Check(CountInLog("language: 3 of the 5 mistakes in the English event messages put right") == 1, "wrong: ... told");
    Check(after({nullptr, nullptr, first.c_str(), first.c_str()}) == "-|-|" + first + "|" + first + "|" &&
              CountInLog("language: PHRASE_c: \"[leader_name]\" is not in it exactly once; it stays") == 1 &&
              CountInLog("language: PHRASE_c: \"Dear me\" is not in it exactly once; it stays") == 1,
          "wrong: words that are in it twice, or not at all: they stay, and the log says so");
    const std::string longer = first + " ", same = "Dear [leader_name], I am [leader_name]!";
    Check(after({other.c_str(), first.c_str()}) == other + "|" + first + "|" && after({longer.c_str()}) == longer + "|" && after({same.c_str()}) == same + "|",
          "wrong: other bytes (another release, a translation): as they are");
}

void RemoveFolder()
{
    for (const char *f : {"languages\\nl\\pack.ini", "languages\\nl\\text.txt", "languages\\nl\\mm.txt", "languages\\nl\\eventmsg.txt",
                          "languages\\nl\\Game_Text.eng", "Game_Text.eng", "Game_Editor_Text.eng", "Game_MM.eng", "Model\\Game eventmsg.txt"}) {
        DeleteFileA((std::string("test_game_texts_tmp\\") + f).c_str());
    }
    for (const char *d : {"languages\\nl", "languages", "Model", ""}) {
        RemoveDirectoryA((std::string("test_game_texts_tmp\\") + d).c_str());
    }
}

// Everything the game has, as bytes.
std::string AllOf(const GameMemory &m)
{
    std::string s(m.index, sizeof(m.index));
    s.append(m.messagesIndex, sizeof(m.messagesIndex));
    s.append(reinterpret_cast<const char *>(m.sentences.data()), m.sentences.size() * sizeof(const char *));
    return s;
}

void InTheGame()
{
    RemoveFolder();
    const std::string base = "test_game_texts_tmp\\", nl = base + "languages\\nl\\";
    for (const char *d : {"test_game_texts_tmp", "test_game_texts_tmp\\Model", "test_game_texts_tmp\\languages", "test_game_texts_tmp\\languages\\nl"}) {
        CreateDirectoryA(d, nullptr);
    }
    const std::string text = MakeText(Groups());
    std::vector<Group> other = Groups();
    other[3].texts = {"Farm", "farm.dat", "Harbor"};
    const std::string editor = MakeText(other);
    const std::string messages = MakeMessages({{"Fire", "", "A house burned"}, {"Riot", "In the city", "Angry"}});
    Write(base + "Game_Text.eng", text);
    Write(base + "Game_Editor_Text.eng", editor);
    Write(base + "Game_MM.eng", messages);
    Write(base + "Model\\Game eventmsg.txt", "PHRASE_fire \"Fire\"\r\n");
    Write(nl + "pack.ini", "[pack]\nformat = 1\n");
    Write(nl + "text.txt", Line("0.0", "Pause", "Pauze") + Line("2.2", "Fishery", "Visserij") + Line("4.0", "A long notice", "Een lange melding"));
    Write(nl + "mm.txt", Line("0.title", "Fire", "Brand") + Line("1.body", "Angry", "Boos"));
    Write(nl + "eventmsg.txt", Line("PHRASE_fire", "Fire in [city_name]", "Brand in [city_name]") +
                                   Line("PHRASE_twice", "First", "Eerste") + Line("PHRASE_twice#2", "Second", "Tweede") +
                                   Line("PHRASE_tag", "By [leader_name]", "Door [nobody]") + Line("PHRASE_broken", "Of leader_name]", "Van [leader_name]") +
                                   Line("PHRASE_reason_long", "Because", "Omdat het zo is") + Line("PHRASE_other", "Another", "Van [leader_name]"));
    const std::vector<gt::EventName> names = {{0, "phrase_fire"}, {1, "PHRASE_none"}, {2, "PHRASE_twice"}, {3, "PHRASE_tag"},
                                              {4, "PHRASE_broken"}, {5, "PHRASE_reason_long"}, {6, "PHRASE_city"}, {7, "PHRASE_other"}, {8, nullptr}};
    const std::vector<const char *> sentences = {"Fire in [city_name]", nullptr, "Second", "By [leader_name]",
                                                 "Of leader_name]", "Because", "[city_name] and [leader_name]", "Another"};
    const auto load = [&](const std::string &file, const char *name) {
        LoadText(file);
        LoadMessages(messages);
        g_memory.names = names;
        g_memory.sentences = sentences;
        gt::Texts(name);
        gt::Messages("Game_MM.eng");
        gt::Events("Model\\Game eventmsg.txt", g_memory.names.data(), g_memory.sentences.data(), 8);
    };
    g_game = gt::Game{Address(&g_memory.text), Address(g_memory.index), Address(&g_memory.messages), Address(g_memory.messagesIndex),
                      kFixed, 2, 4, 9, 9, 30};
    static const std::string s_broken = Fingerprint("Of leader_name]");
    static const gt::Wrong s_wrong[] = {{"PHRASE_BROKEN", s_broken.c_str(), 15, "leader_name]", "[leader_name]"}};
    static constexpr gt::Fixed kInEditor[] = {{0, 1}, {4, -1}};
    g_game.wrongEvents = {s_wrong, 1};
    g_game.editorFile = "game_editor_text.ENG";
    g_game.editorFixed = kInEditor;
    g_game.editorFixedCount = 2;

    Check(Languages(kGame, base, false).empty(), "folder: only files in lines, and the game does not take them: no language");
    gt::Attach(g_game);
    Check(Languages(kGame, base, false).size() == 1, "folder: only files in lines: a language");

    // No language: nothing of the game's changes.
    Setup(kGame, base, kEnglish, "nl-NL", nullptr);
    LoadText(text);
    LoadMessages(messages);
    g_memory.names = names;
    g_memory.sentences = sentences;
    const std::string before = AllOf(g_memory);
    gt::Texts("Game_Text.eng");
    gt::Messages("Game_MM.eng");
    gt::Events("Model\\Game eventmsg.txt", g_memory.names.data(), g_memory.sentences.data(), 8);
    Check(AllOf(g_memory) == before, "game: without a language its memory is as it was");

    Setup(kGame, base, "nl", "", nullptr);
    Check(Current() == "nl" && !SomeEnglish(), "game: the language is in use");
    // Each of the three alone tells that something stayed in English.
    LoadText(text);
    gt::Texts("Game_Text.eng");
    Check(SomeEnglish(), "game: told: the texts");
    Setup(kGame, base, "nl", "", nullptr);
    LoadMessages(messages);
    gt::Messages("Game_MM.eng");
    Check(SomeEnglish(), "game: told: the messages");
    Setup(kGame, base, "nl", "", nullptr);
    g_memory.sentences = sentences;
    gt::Events("Model\\Game eventmsg.txt", g_memory.names.data(), g_memory.sentences.data(), 8);
    Check(SomeEnglish(), "game: told: the event messages");
    Setup(kGame, base, "nl", "", nullptr);
    load(text, "Game_Text.eng");
    const auto now = [&](int g, int i) { return std::string(TextAt(g, i)); };
    Check(now(0, 0) == "Pauze" && now(2, 2) == "Visserij" && now(0, 1) == "Game paused" && now(5, 1) == "and more",
          "game: the texts in the language, the others in English");
    Check(std::string(MessageAt(0, 0)) == "Brand" && std::string(MessageAt(0, 2)) == "A house burned" &&
              std::string(MessageAt(1, 2)) == "Boos" && std::string(MessageAt(0, 1)).empty(),
          "game: the messages; one it has not stays none");
    const auto event = [&](int i) { return std::string(g_memory.sentences[static_cast<size_t>(i)] ? g_memory.sentences[static_cast<size_t>(i)] : "-"); };
    Check(event(0) == "Brand in [city_name]" && event(1) == "-" && event(6) == "[city_name] and [leader_name]",
          "game: the event messages; one without a line in English, one that is not there not there");
    Check(event(2) == "Tweede", "game: a name twice in the file: the line of the sentence the game kept");
    Check(event(3) == "By [leader_name]", "game: a [tag] that is not in the English: English");
    Check(event(4) == "Van [leader_name]", "game: the English spelled a tag wrong: a right one is taken");
    Check(event(7) == "Another", "game: ... in that sentence only");
    Check(SomeEnglish(), "game: some texts stayed in English, and it is told");
    Check(CountInLog("4.0 has 17 bytes and the game has room for 9") == 2 && // loaded twice until here
              CountInLog("phrase_reason_long has 15 bytes and the game has room for 9") == 2,
          "game: a translation the game cuts is told, once a load");
    const std::string loaded = AllOf(g_memory);
    gt::Texts("Game_Text.eng");
    gt::Messages("Game_MM.eng");
    Check(AllOf(g_memory) == loaded, "game: asked again without a load: nothing changes");

    // The editors' text file in the place of the game's: the old buffer is freed; what is the same text has the same line.
    LoadText(editor);
    gt::Texts("Game_Editor_Text.eng");
    gt::Messages(""); // as the game does when only the texts change
    Check(now(0, 0) == "Pauze" && now(2, 2) == "Harbor" && now(4, 0) == "A long notice" && std::string(MessageAt(0, 0)) == "Brand",
          "game: the editor's texts, by the English of that file; the messages stay");
    LoadText(text);
    gt::Texts("Game_Editor_Text.eng"); // not the file that was loaded
    Check(now(0, 0) == "Pause", "game: another file than the one in its memory: untouched");

    // Files that are not as expected: English, and it is told.
    std::string odd = text;
    Put32(odd, 0x1c + 8 * 7, 1 << 20);
    Put32(odd, 0x1c + 8 * 7 + 4, 1);
    Write(base + "Game_Text.eng", odd);
    Setup(kGame, base, "nl", "", nullptr);
    LoadText(odd);
    gt::Texts("Game_Text.eng");
    Check(now(0, 0) == "Pause" && SomeEnglish() && CountInLog("Game_Text.eng: the English texts (the file is not as expected)") == 1,
          "game: a file whose texts cannot be made: English, and told");
    DeleteFileA((base + "Game_Text.eng").c_str());
    Setup(kGame, base, "nl", "", nullptr);
    LoadText(text);
    gt::Texts("Game_Text.eng");
    Check(now(0, 0) == "Pause" && SomeEnglish() && CountInLog("(the file could not be read)") == 1, "game: ... a file that is gone");
    Put32(odd, 0x1c + 8 * 7 + 4, 0);
    Write(base + "Game_Text.eng", odd);
    LoadText(odd);
    gt::Texts("Game_Text.eng");
    Check(now(0, 0) == "Pauze" && U32(g_memory.index + 8 * 7) == 1 << 20, "game: a group without texts that starts nowhere: as it was");
    Write(base + "Game_Text.eng", text);

    // A whole file of the language comes first.
    std::vector<Group> whole = Groups();
    whole[0].texts[0] = "Heel";
    Write(nl + "Game_Text.eng", MakeText(whole));
    Setup(kGame, base, "nl", "", nullptr);
    Check(Redirect("Game_Text.eng") && !GivenLines("Game_Text.eng").lines && GivenLines("Game_MM.eng").lines,
          "game: a whole file of the language: that one, the lines for the others");
    Write(nl + "Game_Text.eng", "no such file");
    Setup(kGame, base, "nl", "", nullptr);
    Check(!Redirect("Game_Text.eng") && GivenLines("Game_Text.eng").lines, "game: ... when it cannot be used: the lines");
    DeleteFileA((nl + "Game_Text.eng").c_str());

    // The mistakes in the English texts: with a language, in what it leaves in English; without one, in all.
    {
        static std::vector<std::string> s_prints;
        s_prints.reserve(16);
        const auto row = [](const char *name, const std::string &english, const char *wrong, const char *right) {
            s_prints.push_back(Fingerprint(english));
            return gt::Wrong{name, s_prints.back().c_str(), static_cast<int>(english.size()), wrong, right};
        };
        gt::Wrong longer = row("1.1", "Caf\xe9", "Caf", "x"); // the fingerprint of the text, but not its length
        ++longer.bytes;
        static const gt::Wrong texts[] = {row("0.0", "Pause", "Pau", "A longer pau"), row("0.3", "Speed %d", "Speed", "The speed"),
                                          row("1.0", "Go", "Go", "Gone"), row("2.1", "farm.dat", "farm", "x"), row("2.2", "Fishery", "Fish", "F"),
                                          row("2.2", "Fishery", "ery", "ing"), row("4.1", "Short", "o", "a"), row("4.0", "A long notice", "n", "x"),
                                          row("4.2", "Another", "Extra", "x"), row("2.0", "Harm", "H", "x"),
                                          row("0.1", "Game paused", "paused", "stopped"), longer};
        static const gt::Wrong pages[] = {row("0.BODY", "A house burned", "A house", "Two houses"), row("0.title", "Fire", "Fire", "Fires"),
                                          row("1.title", "Riot", "Riots", "x")};
        gt::Game game = g_game;
        game.wrongTexts = {texts, 12};
        game.wrongMessages = {pages, 3};
        gt::Attach(game);
        const auto fresh = [&](const char *language, const std::string &file, const char *name) {
            Setup(kGame, base, language, "", nullptr);
            LoadText(file);
            LoadMessages(messages);
            const std::string was = AllOf(g_memory);
            gt::Texts(name);
            gt::Messages("Game_MM.eng");
            return AllOf(g_memory) != was;
        };
        const int told = CountInLog(" texts from ");
        Check(fresh(kEnglish, text, "Game_Text.eng") && now(0, 0) == "A longer pause" && now(0, 1) == "Game stopped" && now(0, 3) == "The speed %d" &&
                  now(2, 0) == "Farm" && now(2, 2) == "Fing" && now(3, 1) == "of things" && now(4, 1) == "Shart" && now(5, 1) == "and more",
              "mistakes: put right in English, two in one text; the texts after them are where they were");
        Check(ExactlyAt(1, 0) == "\x01Gone" && ExactlyAt(0, 2).empty(), "mistakes: the control character before a text; an empty one");
        Check(now(2, 1) == "farm.dat" && now(4, 2) == "Extra text", "mistakes: a name stays, and a text with another fingerprint");
        Check(now(1, 1) == "Caf\xe9", "mistakes: a text of another length stays");
        Check(now(4, 0) == "A long notice" && CountInLog("language: 4.0: \"n\" is not in it exactly once; it stays") == 1,
              "mistakes: words that are in it twice: they stay, and it is told");
        Check(std::string(MessageAt(0, 2)) == "Two houses burned" && std::string(MessageAt(0, 0)) == "Fires" &&
                  std::string(MessageAt(1, 0)) == "Riot" && std::string(MessageAt(0, 1)).empty() && std::string(MessageAt(1, 2)) == "Angry",
              "mistakes: in the messages; the others stay");
        Check(CountInLog("language: Game_Text.eng: 7 of the 12 mistakes in the English put right") == 1 &&
                  CountInLog("language: Game_MM.eng: 2 of the 3 mistakes in the English put right") == 1 && !SomeEnglish(),
              "mistakes: how many is told, and no text counts as left in English");
        Check(CountInLog(" texts from ") == told, "mistakes: without a language nothing is told of its texts");
        const std::string once = AllOf(g_memory);
        gt::Texts("Game_Text.eng");
        gt::Messages("Game_MM.eng");
        gt::Messages("");
        gt::Messages(nullptr);
        Check(AllOf(g_memory) == once, "mistakes: asked again without a load: nothing changes");
        Check(fresh(kEnglish, editor, "Game_Editor_Text.eng") && now(0, 0) == "A longer pause" && now(0, 1) == "Game paused",
              "mistakes: the editors' file too, but for a name an editor would store");
        fresh("nl", text, "Game_Text.eng");
        Check(now(0, 0) == "Pauze" && now(2, 2) == "Visserij" && now(0, 3) == "The speed %d" && now(4, 1) == "Shart" && std::string(MessageAt(0, 0)) == "Brand" &&
                  std::string(MessageAt(0, 2)) == "Two houses burned" && std::string(MessageAt(1, 2)) == "Boos" && SomeEnglish(),
              "mistakes: with a language, only where it has no translation; one made from the wrong English is used");
        LoadText(editor);
        gt::Texts("Game_Text.eng"); // not the file that was loaded
        Check(now(0, 0) == "Pause", "mistakes: another file than the one in its memory: untouched");
        game.wrongTexts = {texts + 8, 2};
        game.wrongMessages = {pages + 2, 1};
        gt::Attach(game);
        Check(!fresh(kEnglish, text, "Game_Text.eng"), "mistakes: none in these files: the game's memory is as it was");
        DeleteFileA((base + "Game_Text.eng").c_str());
        game.wrongTexts = {texts, 12};
        gt::Attach(game);
        const char *unread = "language: Game_Text.eng: the mistakes in the English stay (the file could not be read)";
        const int unreadBefore = CountInLog(unread);
        Check(!fresh(kEnglish, text, "Game_Text.eng") && CountInLog(unread) == unreadBefore + 1, "mistakes: a file that cannot be read: as it was, and it is told");
        const int noName = CountInLog("the mistakes in the English stay");
        gt::Messages("");
        gt::Texts("");
        Check(CountInLog("the mistakes in the English stay") == noName, "mistakes: a load without a file of that kind: nothing is told");
        Write(base + "Game_Text.eng", text);
        // The game's own folder is the current one, and it opens its files by their names alone.
        char before[MAX_PATH];
        Check(GetCurrentDirectoryA(MAX_PATH, before) > 0 && SetCurrentDirectoryA(base.c_str()), "mistakes: (the folder is the current one)");
        Setup(kGame, "", kEnglish, "", nullptr);
        LoadText(text);
        LoadMessages(messages);
        gt::Texts("Game_Text.eng");
        gt::Messages("Game_MM.eng");
        Check(now(0, 0) == "A longer pause" && std::string(MessageAt(0, 0)) == "Fire", "mistakes: put right in the game's own folder, as the game names its files");
        SetCurrentDirectoryA(before);
        std::string out = "-";
        static const gt::Wrong trips[] = {row("My Trip:Adventure_Title", "My tripp", "tripp", "trip")};
        Check(!gt::RightAdventure("My Trip", "Adventure_Title", "My tripp", &out), "mistakes: a game without any in its adventures");
        game.wrongAdventures = {trips, 1};
        gt::Attach(game);
        Check(gt::RightAdventure("My Trip", "ADVENTURE_title", "My tripp", &out) && out == "My trip", "mistakes: in an adventure's text file");
        out = "-";
        Check(!gt::RightAdventure("My Trip", "Adventure_Title", "My tripq", &out) && !gt::RightAdventure("Your Trip", "Adventure_Title", "My tripp", &out) &&
                  !gt::RightAdventure("My Trip", "Adventure_Complete", "My tripp", &out) && out == "-",
              "mistakes: ... another text, adventure or field: as it is");
        gt::Game only = g_game;
        only.wrongEvents = {};
        only.wrongAdventures = {trips, 1};
        gt::Attach(only);
        Check(gt::PutsRight(), "mistakes: any of the four kinds is something to put right");
        gt::Attach(g_game);
    }

    // The language with nothing but lines, checked at once (as when it is chosen in the game); and gone again.
    const Prepared *p = Prepare(kGame, base, "nl", "", nullptr, true);
    Check(p != nullptr, "change: a language of lines only can be chosen");
    Use(nullptr);
    load(text, "Game_Text.eng");
    Check(now(0, 0) == "Pause" && std::string(MessageAt(0, 0)) == "Fire" && event(0) == "Fire in [city_name]" && !SomeEnglish(),
          "change: back to English: all of it");
    Write(nl + "text.txt", "nothing\n");
    Write(nl + "mm.txt", "");
    DeleteFileA((nl + "eventmsg.txt").c_str());
    Check(!Prepare(kGame, base, "nl", "", nullptr, true), "change: files without a line: nothing to choose");
    RemoveFolder();
}

// A real language against the real places.
int RealRoom(int argc, char **argv)
{
    const std::string english = Read(argv[2]), other = Read(argv[3]);
    const std::string table = argc > 4 ? Read(argv[4]) : std::string();
    const tr::Rooms &rooms = TEXT_GAME::language::kTextRooms;
    const bool editor = rooms.editorFile && std::string(argv[2]).find(rooms.editorFile) != std::string::npos;
    if (english.size() < 0x1f5c || other.empty() || (argc > 4 && table.size() != 224)) {
        std::printf("a file cannot be read\n");
        return 1;
    }
    // The English itself, as if every text of it were a translation a byte longer than its English: a place it does not fit into
    // is listed wrongly.
    std::vector<tr::Text> own;
    LoadText(english);
    for (int g = 0; g < 1000 && std::string(argv[2]).find("MM.eng") == std::string::npos; ++g) {
        for (int i = 0; i < static_cast<int>(U32(english.data() + 0x1c + 8 * g + 4)); ++i) {
            const size_t bytes = std::strlen(TextAt(g, i));
            own.push_back(tr::Text{g, i, bytes > 0 ? bytes - 1 : 0, bytes});
        }
    }
    int wrong = 0;
    if (std::string(argv[2]).find("MM.eng") != std::string::npos) {
        const bool whole = other.compare(0, 16, english, 0, 16) == 0;
        gt::MadeMessages made;
        gt::Result with, without;
        gt::Game game = g_game;
        const gt::Letters letters{argc <= 4, argc > 4 ? reinterpret_cast<const unsigned char *>(table.data()) : nullptr};
        if (!whole) {
            const gt::Lines lines = gt::ReadLines("mm.txt", other, true);
            gt::MakeMessages(english, lines, letters, game, &made, &without);
            game.rooms = &rooms;
            gt::MakeMessages(english, lines, letters, game, &made, &with);
        }
        const Verdict v = whole ? CheckMessages(other, english) : Verdict{true, {}, {}};
        const Verdict titles = whole && v.ok ? CheckTitles(other, english, rooms) : v;
        std::printf("%d texts translated, %d titles have no room; %s\n%s\n", without.used, without.used - with.used,
                    titles.ok ? "fits" : titles.why.c_str(), titles.ok && without.used == with.used ? "ROOM: PASS" : "ROOM: FAIL");
        return titles.ok && without.used == with.used ? 0 : 1;
    }
    for (const tr::TooLong &t : tr::Check(rooms, own, editor)) {
        ++wrong;
        std::printf("the English does not fit: %s\n", tr::Tell(own[t.text], t).c_str());
    }
    int left = 0;
    if (other.compare(0, 16, english, 0, 16) == 0) {
        const Verdict v = CheckText(other, english), room = v.ok ? CheckRoom(other, english, rooms, editor) : v;
        left = room.ok ? 0 : 1;
        std::printf("a whole file: %s\n", room.ok ? "fits" : room.why.c_str());
    }
    else {
        const gt::Letters letters{argc <= 4, argc > 4 ? reinterpret_cast<const unsigned char *>(table.data()) : nullptr};
        gt::MadeTexts made;
        gt::Result with, without;
        gt::Game game = g_game;
        game.fixedCount = 0;
        const gt::Lines lines = gt::ReadLines("text.txt", other, true);
        gt::MakeTexts(english, lines, letters, game, &made, &without, editor);
        game.rooms = &rooms;
        gt::MadeTexts again;
        gt::MakeTexts(english, lines, letters, game, &again, &with, editor);
        left = without.used - with.used;
        std::printf("%d texts translated, %d of them have no room\n", without.used, left);
    }
    std::printf("%s\n", wrong + left == 0 ? "ROOM: PASS" : "ROOM: FAIL");
    return wrong + left == 0 ? 0 : 1;
}

// Every text the game would find, for comparing with files made in another way.
int Dump(char **argv)
{
    const std::string base = std::string(argv[2]) + "\\", textName = argv[3], language = argv[4];
    static constexpr gt::Fixed kReallyFixed[] = {{9, 0}, {9, 5}, {9, 7}, {9, 10}, {9, 11}, {53, -1}, {95, -1}, {96, 0}};
    g_game = gt::Game{Address(&g_memory.text), Address(g_memory.index), Address(&g_memory.messages), Address(g_memory.messagesIndex),
                      kReallyFixed, 8, 19, 99, 199, 999};
    const auto lines = [&](const char *name) { return gt::ReadLines(name, Read(base + "languages\\" + language + "\\" + name), true); };
    static constexpr gt::Fixed kEditor[] = {{21, -1}, {331, -1}, {139, -1}, {196, -1}, {44, 37}, {44, 38}};
    g_game.editorFixed = kEditor;
    g_game.editorFixedCount = 6;
    const std::string table = argv[6] ? Read(argv[6]) : std::string();
    if (argv[6] && table.size() != 224) {
        return 1;
    }
    const gt::Letters letters{!argv[6], argv[6] ? reinterpret_cast<const unsigned char *>(table.data()) : nullptr};
    gt::Result result;
    const std::string text = Read(base + textName), messages = Read(base + "Zeus_MM.eng"), events = Read(base + "Model\\Zeus eventmsg.txt");
    LoadText(text);
    LoadMessages(messages);
    gt::MadeTexts texts;
    gt::MadeMessages made;
    if (!gt::MakeTexts(text, lines("text.txt"), letters, g_game, &texts, &result, textName.find("Editor") != std::string::npos) || !gt::MakeMessages(messages, lines("mm.txt"), letters, g_game, &made, &result)) {
        return 1;
    }
    const char *kept = Buffer(texts.texts), *keptMessages = Buffer(made.texts);
    for (int g = 0; g < 1000; ++g) {
        const uint32_t offset = static_cast<uint32_t>(Address(kept) + texts.offsets[g] - Address(g_memory.text));
        std::memcpy(g_memory.index + 8 * g, &offset, 4);
    }
    for (int i = 0; i < 3000; ++i) {
        if (made.offsets[i]) {
            const uint32_t offset = static_cast<uint32_t>(Address(keptMessages) + made.offsets[i] - Address(g_memory.messages));
            std::memcpy(g_memory.messagesIndex + 0x18 + 80 * (i / 3) + 0x44 + 4 * (i % 3), &offset, 4);
        }
    }
    // The names and their sentences, as the file has them; the last sentence of a name counts.
    const std::vector<std::string> names = KeyedNames(events);
    std::vector<std::string> found(names.size());
    for (size_t at = 0; at < events.size();) {
        size_t end = events.find('\n', at);
        end = end == std::string::npos ? events.size() : end;
        const std::string line = events.substr(at, end - at);
        at = end + 1;
        const size_t name = line.find_first_not_of(" \t"), stop = line.find_first_of(" \t", name);
        const size_t from = line.find('"'), to = from == std::string::npos ? from : line.find('"', from + 1);
        if (name == std::string::npos || line[name] == ';' || stop == std::string::npos || to == std::string::npos || from < stop) {
            continue;
        }
        for (size_t i = 0; i < names.size(); ++i) {
            if (_stricmp(names[i].c_str(), line.substr(name, stop - name).c_str()) == 0) {
                found[i] = line.substr(from + 1, to - from - 1);
            }
        }
    }
    for (size_t i = 0; i < names.size(); ++i) {
        g_memory.names.push_back({static_cast<int>(i), names[i].c_str()});
        g_memory.sentences.push_back(found[i].c_str());
    }
    gt::MadeEvents event;
    gt::MakeEvents(g_memory.names.data(), g_memory.sentences.data(), static_cast<int>(names.size()), lines("eventmsg.txt"), letters,
                   g_game, &event, &result);
    for (const auto &[i, at] : event.places) {
        g_memory.sentences[static_cast<size_t>(i)] = Buffer(event.texts.substr(at));
    }

    std::FILE *out = std::fopen(argv[5], "wb");
    if (!out) {
        return 1;
    }
    const auto put = [out](const char *file, const std::string &key, const std::string &value) {
        std::fprintf(out, "%s\t%s\t", file, key.c_str());
        for (const char c : value) {
            std::fprintf(out, "%02x", static_cast<unsigned char>(c));
        }
        std::fputc('\n', out);
    };
    for (int g = 0; g < 1000; ++g) {
        const int count = static_cast<int>(U32(text.data() + 0x1c + 8 * g + 4));
        for (int i = 0; i < count; ++i) {
            std::string s = ExactlyAt(g, i);
            const size_t start = s.find_first_not_of("\1\2\3\4\5\6\7\10\11\12\13\14\15\16\17\20\21\22\23\24\25\26\27\30\31\32\33\34\35\36\37");
            put("text", std::to_string(g) + "." + std::to_string(i), start == std::string::npos ? "" : s.substr(start));
        }
    }
    constexpr const char *kFields[] = {"title", "subtitle", "body"};
    for (int m = 0; m < 1000; ++m) {
        for (int f = 0; f < 3; ++f) {
            if (U32(messages.data() + 0x18 + 80 * m + 0x44 + 4 * f) != 0) {
                put("mm", std::to_string(m) + "." + kFields[f], MessageAt(m, f));
            }
        }
    }
    for (size_t i = 0; i < names.size(); ++i) {
        put("events", names[i], g_memory.sentences[i]);
    }
    std::fclose(out);
    return 0;
}

} // namespace

int main(int argc, char **argv)
{
    std::remove("test_game_texts.log");
    core_log_open(GetModuleHandleW(nullptr), "test_game_texts.log");
    if ((argc == 6 || argc == 7) && std::strcmp(argv[1], "dump") == 0) {
        return Dump(argv);
    }
    if ((argc == 4 || argc == 5) && std::strcmp(argv[1], "room") == 0) {
        return RealRoom(argc, argv);
    }
    Codes();
    Made();
    Room();
    MadeEdges();
    InTheGame();
    PutRight(); // (from here on the game takes files in lines)
    std::printf("\n%s (%d failure(s))\n", g_failures ? "FAILED" : "ALL PASSED", g_failures);
    return g_failures ? 1 : 0;
}
