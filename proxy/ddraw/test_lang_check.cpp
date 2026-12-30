// Offline test of the check of a language (core/lang/check, core/options/language_check; no DLL, no game): what the report says
// of each kind of mistake, that it agrees with what the game shows (core/lang/strings.h), the files to go on with, the names
// among the game's texts, the same for the game's own texts (a small game's files), which text a cut one is, what is measured in a window (every value of every choice, rows shown only
// with another one's value), and the job with a languages folder of its own (makes and removes test_lang_check_tmp\, writes
// test_lang_check.log).
//
//   test_lang_check count <folder>    a language's folder (common.txt, game.txt) judged with this game's texts: one line
//                                     "shown not_used not_translated changed other_values"
#include "core/game.h"
#include "core/lang/check.h"
#include "core/lang/font_text.h"
#include "core/lang/game_texts.h"
#include "core/lang/pack.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/options/language_check.h"
#include "core/options/menu_text.h"
#include "core/options/options_host.h"
#include "core/platform/files.h"

#include "made_font.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace co = core::options;
namespace lc = core::options::language_check;
using namespace core::lang;
using namespace std::string_literals;
using core::lang::check::GameTexts;
using core::lang::check::Given;
using core::lang::check::Made;
using core::lang::originals::NameText;
using core::lang::check::OurFile;
using core::lang::check::OurText;

// What the job asks of the options window's host: one window with one page of the test's own.
namespace core::options::options_host {
bool (*g_due)() = nullptr;
std::vector<Page> (*g_pages)() = nullptr;
void WhenIdle(bool (*due)(), void (*)(Painter &, const MenuLook &)) { g_due = due; }
void EachWindow(void (*use)(void *, Window &, std::vector<Page>, const std::string &), void *ctx)
{
    Window w;
    use(ctx, w, g_pages(), "Test options");
}
} // namespace core::options::options_host

// glyphs.cpp's Attach hashes the font files (core/platform/exe_identity); this test never attaches, so the hash is a stand-in
// that reads nothing.
namespace core::exe {
bool Sha256File(const wchar_t *, char *, std::uint64_t *) { return false; }
} // namespace core::exe

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-78s %s\n", what, ok ? "ok" : "FAILED");
    g_failures += ok ? 0 : 1;
}

bool Has(const std::string &text, const std::string &part)
{
    return text.find(part) != std::string::npos;
}

// Every letter 7 pixels wide, whatever its bytes.
class FakePainter : public co::Painter {
public:
    void Panel(int, int, int, int) override { ++drawn; }
    void Inset(int, int, int, int) override { ++drawn; }
    void ButtonBar(int, int, int, int) override { ++drawn; }
    void Frame(int, int, int, int) override { ++drawn; }
    void Strip(int, int, int) override { ++drawn; }
    void Check(int, int, bool) override { ++drawn; }
    void ArrowButton(int, int, co::Arrow, co::ArrowState) override { ++drawn; }
    void Knob(int, int) override { ++drawn; }
    void Thumb(int, int) override { ++drawn; }
    void Line(int, int, int) override { ++drawn; }
    void Text(const char *, int, int, co::Font) override { ++drawn; }
    int TextWidth(const char *t, co::Font) override
    {
        int letters = 0;
        for (; *t; ++t) {
            letters += (static_cast<unsigned char>(*t) & 0xc0) != 0x80 ? 1 : 0;
        }
        return 7 * letters;
    }
    void TipBox(int, int, int, int) override { ++drawn; }
    int drawn = 0;
};

const OurText kTexts[] = {
    {"a.changed", "Changed since", true},
    {"a.dash", "No print", true},
    {"a.empty", "Left empty", true},
    {"a.fine", "Fine: {0}%", true},
    {"a.letter", "Letters", true},
    {"a.missing", "Not there", true},
    {"a.values", "{0} of {1}", true},
    {"g.long", "Short", false},
    {"g.lines", "One\nTwo \\ three", false},
    {"g.twice", "Twice", false},
    {"notice.one", "A message", true},
};
const NameText kNames[] = {{2, 1}, {3, -1}};
const GameTexts kGame{kTexts, static_cast<int>(sizeof(kTexts) / sizeof(kTexts[0])), core::lang::originals::Names{kNames, 2}};

// Patterns with little of their own beside the values.
const OurText kFewTexts[] = {
    {"f.away", "Away: {0}", true},
    {"f.both", "Same", true},
    {"f.part", "{0}%", true},
    {"f.same", "The same", true},
    {"f.view", "View {0}", true},
    {"f.words", "{0} {1} {2} {3}", true},
};
const GameTexts kFew{kFewTexts, static_cast<int>(sizeof(kFewTexts) / sizeof(kFewTexts[0])),
                     core::lang::originals::Names{kNames, 2}};

unsigned char g_letterTable[224];

// What the games' fonts have here: all of Windows-1252 but the sharp s.
bool Shown(std::string *text)
{
    char32_t missing = 0;
    return Showable(text, g_letterTable, &missing);
}

std::string Print(const char *english)
{
    return Fingerprint(english);
}

std::string Common()
{
    return std::string("\xEF\xBB\xBF# a comment\r\n") +                 // 1
           "a.changed 12345678 r = Veranderd\r\n" +                    // 2
           "a.dash - = Zonder\r\n" +                                   // 3
           "a.empty " + Print("Left empty") + " = \r\n" +              // 4
           "a.fine " + Print("Fine: {0}%") + " r = Goed: {0}%\r\n" +   // 5
           "a.letter " + Print("Letters") + " = Stra\xc3\x9f" "e \xc5\x91 \xc5\x91\r\n" + // 6
           "a.values " + Print("{0} of {1}") + " = {0} van {2}\r\n" +  // 7
           "no line at all\r\n" +                                      // 8
           "g.lines " + Print("One\nTwo \\ three") + " = Een\\nTwee \\\\ drie\r\n" + // 9: belongs in game.txt
           "x.old 87654321 = Oud\r\n";                                 // 10
}

std::string Game()
{
    return "g.twice " + Print("Twice") + " = Eerst\n" +   // 1
           "g.twice " + Print("Twice") + " = Daarna\n" +  // 2
           "g.long " + Print("Short") + " = Een veel te lange tekst\n"; // 3
}

Given About(const std::string &common, const std::string &game, const GameTexts &texts = kGame)
{
    Given g(texts);
    g.product = "Test";
    g.version = "1.2";
    g.folder = "nl";
    g.info.ok = true;
    g.info.nameEn = "Dutch";
    g.showable = &Shown;
    OurFile c, m;
    c.name = "common.txt";
    c.there = true;
    c.text = common;
    m.name = "game.txt";
    m.there = true;
    m.text = game;
    g.ours = {c, m};
    return g;
}

void Report()
{
    const Given given = About(Common(), Game());
    const Made m = check::Make(given);
    const std::string &r = m.report;
    Check(m.shown == 5 && m.notUsed == 3 && m.notTranslated == 3 && m.shown + m.notUsed + m.notTranslated == kGame.count,
          "report: every text is counted once: shown, not used, not translated");
    Check(m.changed == 1 && m.otherValues == 1, "report: one changed, one with other values");
    Check(Has(r, "Test 1.2: check of languages\\nl (Dutch)"), "report: which language, by which version");
    Check(Has(r, "common.txt, line 2, a.changed: The English has changed. Once the translation is right for it, write " +
                     Print("Changed since") + " instead of 12345678."),
          "report: a text whose English changed, and what to write then");
    Check(Has(r, "common.txt, line 6, a.letter: The fonts do not have these characters: \xc3\x9f (U+00DF), \xc5\x91 (U+0151).\r\n"),
          "report: every character the fonts do not have, each once");
    Check(Has(r, "common.txt, line 7, a.values: The values in braces must be the same as in the English ({0}, {1}), not {0}, {2}."),
          "report: other values");
    Check(Has(r, "common.txt, line 8: this line is not in the form"), "report: a line that is none");
    Check(Has(r, " Not used because something is wrong: 3. ") && Has(r, ". Lines that are not in the right form: 1.\r\n"),
          "report: ... counted by itself, as it is no text");
    Check(!Has(check::Make(About("", "")).report, "Lines that are not"), "report: ... and not named when there is none");
    const Made two = check::Make(About("a.values 12345678 = {0} van {2} \xc5\x91\n", ""));
    Check(two.notUsed == 1 && Has(two.report, "Something is wrong: the English is shown (1)") && Has(two.report, "(U+0151). The English has") &&
              Has(two.report, "instead of 12345678. The values in braces"),
          "report: a text with three mistakes is one line");
    Check(Has(r, "a.missing: \"Not there\"") && Has(r, "a.empty: \"Left empty\""),
          "report: what is not translated, also where the line is there and empty");
    Check(Has(r, "common.txt, line 9, g.lines: it works here too, but belongs in game.txt."), "report: a line in the other file");
    Check(Has(r, "common.txt, line 3, a.dash: it has no fingerprint"), "report: no fingerprint");
    Check(Has(r, "game.txt, line 1, g.twice: not read, because the same key comes again in game.txt, line 2."),
          "report: a key twice");
    Check(Has(r, "common.txt, line 10, x.old: Test 1.2 has no text with this key."), "report: a key this version does not have");

    Given bad = About(Common(), Game());
    bad.ours[0].text += "a.missing " + Print("Not there") + " = caf\xe9\n";
    const Made one = check::Make(bad);
    Check(one.notUsed == 4 && Has(one.report, "a.missing: The line is not in UTF-8."), "report: a line that is not UTF-8");

    Given ends = About(Common(), Game());
    ends.ours[0].text += "a.missing " + Print("Not there") + " = \xc3\xa9\xc3\n"; // the last letter cut in the middle
    const Made half = check::Make(ends);
    Check(half.notUsed == 4 && Has(half.report, "a.missing: The line is not in UTF-8."), "report: a letter cut in the middle");

    Given no = About(Common(), Game());
    no.info.ok = false;
    no.info.why = "pack.ini: format 2 is not known to this version";
    const Made none = check::Make(no);
    Check(Has(none.report, "The language cannot be used: pack.ini: format 2 is not known to this version.") &&
              none.common.empty() && none.game.empty(),
          "report: a language that cannot be used: only why");

    Given files = About(Common(), Game());
    check::GameFileFound used, gone, other;
    used.name = "Text.eng";
    used.there = true;
    used.verdict = Verdict{true, {}, {"one", "two"}};
    used.changedNames = {"group 2, text 1: \"save.sav\" is a name"};
    gone.name = "MM.eng";
    other.name = "Events.txt";
    other.there = true;
    other.verdict = Verdict{false, "group 0 has 3 strings, the English file 2", {}};
    files.gameFiles = {used, gone, other};
    const std::string f = check::Make(files).report;
    Check(Has(f, "Text.eng: used.") && Has(f, "Text.eng: 2 sentences are not in it and stay in English: one, two.") &&
              Has(f, "Text.eng: group 2, text 1") && Has(f, "MM.eng: not there; the English one is used.") &&
              Has(f, "Events.txt: NOT USED, the English one is: group 0 has 3 strings, the English file 2."),
          "report: the game's own files");
    files.gameFiles[0].lines = "text.txt";
    files.gameFiles[1].lines = "mm.txt";
    files.gameFiles[2].lines = "eventmsg.txt";
    const std::string l = check::Make(files).report;
    Check(Has(l, "Text.eng: used, and not the texts in text.txt.") &&
              Has(l, "MM.eng: not there; the texts in mm.txt are used.") &&
              Has(l, "Events.txt: NOT USED, the texts in eventmsg.txt are: group 0 has 3 strings") && !Has(l, "the English one"),
          "report: ... with files in lines beside them");
    files.info.gameFilesOk = false;
    files.info.gameFilesWhy = "its letters are not the game's";
    files.gameFiles = {files.gameFiles[1]};
    const std::string u = check::Make(files).report;
    Check(Has(u, "None of them is used: its letters are not the game's.") &&
              Has(u, "MM.eng: the texts in mm.txt are used.") && !Has(u, "not there"),
          "report: ... the whole ones not used at all, those in lines are");
}

// The report and the game have to agree, whatever is in the files.
void Agreement()
{
    const std::vector<std::pair<std::string, std::string>> files = {
        {Common(), Game()}, {Game(), Common()}, {"", ""}, {Common() + Common(), ""},
        {"a.fine zz = {0}\na.dash - = {\na.values - = {1} {0}\na.missing - = " + std::string(kLongest + 1, 'x') + "\n", "a.fine - = {0}"}};
    bool agree = true;
    for (const auto &[common, game] : files) {
        const Made m = check::Make(About(common, game));
        UseStrings({StringFile{"common.txt", common}, StringFile{"game.txt", game}}, g_letterTable);
        int shown = 0;
        for (const OurText &t : kTexts) {
            const Str s = t.Text();
            shown += Tr(s) != s.english ? 1 : 0;
        }
        UseEnglish();
        agree = agree && shown == m.shown;
    }
    Check(agree, "agreement: as many texts are shown as the report says");
}

void Sheets()
{
    const Made m = check::Make(About(Common(), Game()));
    Check(Has(m.common, "# English: Fine: {0}%\r\na.fine " + Print("Fine: {0}%") + " r = Goed: {0}%\r\n"),
          "files: the English above the translation, read over kept");
    Check(Has(m.common, "# English: Not there\r\na.missing " + Print("Not there") + " = \r\n"),
          "files: an empty line with the fingerprint for what is not translated");
    Check(Has(m.common, "# The English has changed.") && Has(m.common, "a.changed 12345678 r = Veranderd\r\n"),
          "files: a changed one keeps its translation and its old fingerprint");
    Check(Has(m.game, "# English: One\\nTwo \\\\ three\r\ng.lines " + Print("One\nTwo \\ three") + " = Een\\nTwee \\\\ drie\r\n") &&
              !Has(m.common, "g.lines"),
          "files: a line that was in the other file is in its own; the escapes");
    Check(Has(m.common, "x.old 87654321 = Oud") && Has(m.game, "g.twice " + Print("Twice") + " = Daarna") && !Has(m.game, "Eerst"),
          "files: an unknown key is kept, the later of two is the one");
    const Made again = check::Make(About(m.common, m.game));
    Check(again.shown == m.shown && again.notUsed == m.notUsed && again.notTranslated == m.notTranslated &&
              again.common == m.common && again.game == m.game,
          "files: put in place of the language's own, they give the same again");
    const OurText spaces[] = {{"s", "  two  ", true}};
    const GameTexts only{spaces, 1, core::lang::originals::Names{nullptr, 0}};
    Given g(only);
    g.info.ok = true;
    OurFile c;
    c.name = "common.txt";
    c.text = "s " + Print("  two  ") + " = \\s een \\s";
    g.ours = {c};
    Line l;
    const std::string sheet = check::Make(g).common;
    const size_t at = sheet.find("\r\ns ") + 2;
    Check(ReadLine(sheet.substr(at, sheet.find('\r', at) - at), &l) == LineKind::Text && l.text == "  een  " &&
              Has(sheet, " = \\s een \\s\r\n"),
          "files: spaces at the ends come back as they were, written so that an editor does not lose them");
}

void Put32(std::string &s, size_t at, uint32_t v)
{
    std::memcpy(&s[at], &v, 4);
}

// A text file in the games' layout; counts as Zeus has them (the empty texts not counted).
std::string MakeText(const std::vector<std::vector<std::string>> &groups)
{
    std::string s(0x1f5c, '\0'), strings;
    std::memcpy(&s[0], "Test textfile", 13);
    uint32_t total = 0, used = 0;
    for (size_t g = 0; g < groups.size(); ++g) {
        uint32_t count = 0;
        Put32(s, 0x1c + 8 * g, static_cast<uint32_t>(strings.size()));
        for (const std::string &t : groups[g]) {
            strings += t + '\0';
            count += t.empty() ? 0 : 1;
        }
        Put32(s, 0x1c + 8 * g + 4, count);
        total += count;
        used += groups[g].empty() ? 0 : 1;
    }
    Put32(s, 16, used);
    Put32(s, 20, total);
    return s + strings;
}

void Names()
{
    const std::string english = MakeText({{"Pause"}, {"x"}, {"word", "file", "word"}, {"", "a.sav", "", "b.sav"}});
    Check(check::ChangedNames(MakeText({{"Pauze"}, {"y"}, {"woord", "file", "woord"}, {"", "a.sav", "", "b.sav"}}), english, kGame)
              .empty(),
          "names: the others may be translated");
    const std::vector<std::string> changed =
        check::ChangedNames(MakeText({{"Pauze"}, {"y"}, {"woord", "bestand", "woord"}, {"", "a.sav", "", "c.sav"}}), english, kGame);
    Check(changed.size() == 2 && Has(changed[0], "group 2, text 1: \"file\" is a name the game itself looks for. The game uses the English one.") && Has(changed[1], "group 3, text 3: \"b.sav\""),
          "names: a translated one is told, also after empty texts the count leaves out");
    // A zero after a control character does not end a text; what follows a whole group is not one of its texts.
    const std::string odd("w\x05\0d", 4), oddToo("x\x05\0y", 4);
    Check(check::ChangedNames(MakeText({{"Pauze"}, {"y"}, {oddToo, "file", "woord"}, {"a.sav"}, {"erna"}}),
                              MakeText({{"Pause"}, {"x"}, {odd, "file", "word"}, {"a.sav"}, {"after"}}), kGame)
              .empty(),
          "names: counted as the game counts them, to the end of the group");
    // Spare zeros after a text (empty texts to the count), which a file written by a tool has not. The next text is the
    // one the game gets for the first of them.
    const std::string spare = MakeText({{"Pause"}, {"x"}, {"http://a", "", "", "", "editor"}, {"a.sav"}});
    const auto names = [&](const std::vector<std::string> &group) {
        return check::ChangedNames(MakeText({{"Pauze"}, {"y"}, group, {"a.sav"}}), spare, kGame);
    };
    Check(names({"http://a", "editor"}).empty() && names({"http://a", "", "editor"}).empty() &&
              names({"http://a", "", "", "", "", "", "editor"}).empty(),
          "names: spare zeros in one file and not, or not as many, in the other are no change");
    for (const std::vector<std::string> &group :
         {std::vector<std::string>{"http://a", "bewerker"}, {"http://a", "", "", "", "bewerker"}}) {
        const std::vector<std::string> told = names(group);
        Check(told.size() == 1 && Has(told[0], "group 2, text 1: \"editor\" is a name"),
              "names: ... a translated one is told with and without them");
    }
    Check(names({"http://a", ""}).empty(), "names: ... nothing after them: nothing to compare");
}

void Asked()
{
    Check(check::Asked("[pack]\nformat = 1\ncheck = on\n") && check::Asked("[Pack]\nCheck = ON\n"), "asked: check = on");
    Check(!check::Asked("[pack]\nformat = 1\n") && !check::Asked("[pack]\ncheck = off\n") &&
              !check::Asked("[credits]\ncheck = on\n"),
          "asked: not without it, with another value or in another section");
}

void Cuts()
{
    Given g = About("a.fine - = Goed: {0}%\na.values - = {0} van {1}\na.dash - = {0}\n", "g.long - = Een veel te lange tekst\n");
    g.cuts = {{"Een veel te lange tekst", "Een v...", 161, 60, "Test options: One"},
              {"Goed: 25%", "Goed...", 63, 40, "here"},
              {"Letters", "Le...", 49, 30, "here"},
              {"Goed: 30%", "Goed...", 63, 40, "here"},
              {"Something else", "So...", 98, 30, "here"},
              {"Letters and more", "...", 120, 99, "a message", true},
              {"Iets van anders", "I...", 105, 30, "here"}};
    const Made m = check::Make(g);
    Check(Has(m.report, "g.long: \"Een veel te lange tekst\" is 161 pixels wide and has 60 (Test options: One). It is shown as \"Een v...\"."),
          "cuts: the key, the widths, where, what is seen");
    Check(Has(m.report, "a.fine: \"Goed: 25%\"") && !Has(m.report, "Goed: 30%"),
          "cuts: a text with a value filled in, once whatever the value");
    Check(!Has(m.report, "\"Letters\" is"), "cuts: an English text is not the translator's");
    Check(Has(m.report, "(a text put together while playing): \"Something else\""), "cuts: one of no key");
    Check(Has(m.report, "(a text put together while playing): \"Iets van anders\""),
          "cuts: ... also when two values with a short word between them could be it");
    Check(Has(m.report, "is 120 bytes long and may have 99"), "cuts: in bytes");

    // Patterns with one value: two letters are enough. The space that keeps words together is no letter.
    Given few = About("f.away - = Vue loin {0}\nf.both - = Zelfde\nf.part - = {0}\xc2\xa0%\nf.same - = Zelfde\n"
                      "f.view - = Vue {0}\nf.words - = {0} {1} {2} {3}\n",
                      "", kFew);
    few.cuts = {{"Vue Risques", "Vue...", 77, 60, "here"},
                {"Vue Incendies", "Vue...", 91, 60, "here"},
                {"Vue loin d'ici", "Vue...", 98, 60, "here"},
                {"Vier woorden zijn dit", "V...", 147, 60, "here"},
                {"100\xc2\xa0%", "1...", 35, 20, "here"},
                {"Zelfde", "Z...", 42, 20, "here"}};
    const Made f = check::Make(few);
    Check(f.shown == kFew.count, "cuts: every pattern here is used");
    Check(Has(f.report, "f.view: \"Vue Risques\"") && !Has(f.report, "Incendies"), "cuts: a short text with one value has its key");
    Check(Has(f.report, "f.away: \"Vue loin d'ici\""), "cuts: of two patterns, the one with more of its own");
    Check(Has(f.report, "(a text put together while playing): \"Vier woorden zijn dit\"") &&
              Has(f.report, "(a text put together while playing): \"100\xc2\xa0%\""),
          "cuts: ... not one with nearly nothing of its own");
    Check(Has(f.report, "f.both, f.same: \"Zelfde\"") && f.tooWide == 5, "cuts: a text of two keys names both");
    Check(m.tooWide == 5, "cuts: counted");

    // The space that keeps words together is drawn as a space where the fonts do not have it.
    const unsigned char had = g_letterTable[0xa0 - 0x20];
    g_letterTable[0xa0 - 0x20] = 0;
    Given other = About("a.dash - = Quoi\xc2\xa0?\n", "");
    other.cuts = {{"Quoi ?", "Q...", 42, 30, "here"}};
    Check(Has(check::Make(other).report, "a.dash: \"Quoi ?\" is 42 pixels wide"), "cuts: a text drawn with another space");
    g_letterTable[0xa0 - 0x20] = had;
}

co::Row Choice(const char *id, std::vector<std::string> choices, const char *onlyWith = "", int value = 0)
{
    co::Row r;
    r.kind = co::Kind::Choice;
    r.id = id;
    r.label = id;
    r.choices = std::move(choices);
    r.shownIfId = onlyWith;
    r.shownIfValue = value;
    return r;
}

// A page with a choice that shows another one, which has a value too wide for its box, and enough rows to scroll.
std::vector<co::Page> Pages()
{
    co::Page page;
    page.name = "Page";
    co::Category one;
    one.name = "One";
    one.rows.push_back(Choice("gate", {"off", "on"}));
    one.rows.push_back(Choice("inner", {"a", "b", "c", "the value at the end of the list"}, "gate", 1));
    for (int i = 0; i < 20; ++i) {
        co::Row r;
        r.kind = co::Kind::Check;
        r.label = "row " + std::to_string(i);
        one.rows.push_back(r);
    }
    co::Row last;
    last.kind = co::Kind::Check;
    last.label = "the last row of all, which has a name that is far too long for the place it has in the window";
    one.rows.push_back(last);
    co::Row key;
    key.kind = co::Kind::Key;
    key.label = "key";
    co::Category two;
    two.name = "Two";
    two.rows.push_back(key);
    page.categories = {one, two};
    return {page};
}

void Measured()
{
    UseStrings({StringFile{"t", "hotkeys.press_key - = Druk nu op een toets van het toetsenbord\n"}}, nullptr);
    FakePainter real;
    std::vector<check::Cut> cuts;
    co::Window w;
    co::Texts texts;
    texts.pressKey = Tr(co::menu_text::kPressKey);
    w.SetTexts(texts);
    lc::Measure(w, Pages(), "Test options", real, &cuts);
    UseEnglish();
    const auto cut = [&](const std::string &text) {
        return std::find_if(cuts.begin(), cuts.end(), [&](const check::Cut &c) { return c.text == text; });
    };
    const auto value = cut("the value at the end of the list");
    Check(value != cuts.end() && value->room == 144 && value->wide == 7 * 32 && value->where == "Test options: One",
          "measured: a value that is not chosen, of a row that another one shows");
    const std::string last = "the last row of all, which has a name that is far too long for the place it has in the window";
    Check(cut(last) != cuts.end(), "measured: a row that is only seen after scrolling");
    Check(std::count_if(cuts.begin(), cuts.end(), [&](const check::Cut &c) { return c.text == last; }) == 1,
          "measured: ... once, however often it is drawn");
    Check(cut("Druk nu op een toets van het toetsenbord") != cuts.end(), "measured: a key box that waits for a key");
    Check(real.drawn == 0, "measured: nothing is drawn");

    std::vector<co::Page> settable = Pages();
    settable[0].categories[0].rows[0].value.set = [](const void *, int) {};
    const std::vector<co::Page> at = lc::AtValues(settable, 1, 6);
    const auto &rows = at[0].categories[0].rows;
    Check(rows[0].value.get(rows[0].value.ctx) == 1 && rows[1].value.get(rows[1].value.ctx) == 2 && !rows[0].value.set,
          "measured: the values of a pass; nothing can be set");
}

void WriteText(const std::string &path, const std::string &text)
{
    if (std::FILE *f = std::fopen(path.c_str(), "wb")) {
        std::fwrite(text.data(), 1, text.size(), f);
        std::fclose(f);
    }
}

std::string ReadText(const std::string &path)
{
    std::string all;
    if (std::FILE *f = std::fopen(path.c_str(), "rb")) {
        char part[4096];
        for (size_t n; (n = std::fread(part, 1, sizeof(part), f)) > 0;) {
            all.append(part, n);
        }
        std::fclose(f);
    }
    return all;
}

void RemoveTree(const std::string &dir) // only this test's own folder
{
    WIN32_FIND_DATAA found;
    const HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &found);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const std::string name = found.cFileName;
            if (name == "." || name == "..") {
                continue;
            }
            const std::string path = dir + "\\" + name;
            if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                RemoveTree(path);
            }
            else {
                DeleteFileA(path.c_str());
            }
        } while (FindNextFileA(h, &found));
        FindClose(h);
    }
    RemoveDirectoryA(dir.c_str());
}

void Job()
{
    const std::string base = "test_lang_check_tmp\\";
    RemoveTree("test_lang_check_tmp");
    for (const char *dir : {"", "languages", "languages\\nl", "languages\\de", "languages\\fr", "languages\\es", "languages\\bad name",
                            "ours"}) {
        CreateDirectoryA((base + dir).c_str(), nullptr);
    }
    const std::string text = MakeText({{"Pause"}, {"x"}, {"word", "file", "word"}, {"", "a.sav"}});
    static const GameFile files[] = {{"Text.eng", FileKind::Text}, {"MM.eng", FileKind::Messages},
                                     {"Edit.eng", FileKind::Text}};
    static const GameFiles game{"test", files, 3, 0, true};
    const std::string nl = base + "languages\\nl\\", de = base + "languages\\de\\", bad = base + "languages\\bad name\\";
    WriteText(base + "Text.eng", text);
    WriteText(nl + "Text.eng", MakeText({{"Pauze"}, {"x"}, {"woord", "bestand", "woord"}, {"", "a.sav"}}));
    WriteText(base + "Edit.eng", text);
    WriteText(nl + "Edit.eng", MakeText({{"Pauze"}, {"x"}, {"woord", "file", "woord"}, {"", "b.sav"}}));
    WriteText(nl + "pack.ini", "[pack]\nformat = 1\nname_en = Dutch\ncheck = on\n");
    WriteText(nl + "common.txt", Common());
    WriteText(nl + "game.txt", Game() + "notice.one " + Print("A message") + " = " + std::string(120, 'm') + "\n" +
                                  "options.updates_failed - = Het lukt niet om uw browser te openen, sorry. Dit is de pagina:\\n{0}\n");
    WriteText(de + "pack.ini", "[pack]\nformat = 2\ncheck = on\n");
    WriteText(de + "common.txt", "");
    WriteText(base + "languages\\fr\\pack.ini", "[pack]\nformat = 1\n");
    WriteText(base + "languages\\fr\\common.txt", "a.fine - = Bien: {0}%\n");
    WriteText(base + "languages\\es\\pack.ini", "[pack]\nformat = 2\n"); // no language either, and nobody asked
    WriteText(bad + "pack.ini", "[pack]\nformat = 1\ncheck = on\n");
    WriteText(bad + "game.txt", "");

    core_game_info info = *core_game();
    info.latest_page = "https://example.org/a/page/with/a/long/address/of/its/own/for/the/latest/version/of/the/game";
    core_game_set(&info);
    co::options_host::g_pages = &Pages;
    lc::Attach(game, kGame);
    lc::SetFoldersForTest(base, nullptr);
    FakePainter real;
    const co::MenuLook look;
    Setup(game, base, "nl", "en-US", g_letterTable);
    Check(lc::DueForTest(), "job: due once a language was read");
    lc::RunForTest(real, look);
    Check(!lc::DueForTest(), "job: once");
    const std::string report = ReadText(nl + "check\\report.txt");
    Check(Has(report, "check of languages\\nl (Dutch)") && Has(report, "common.txt, line 2, a.changed"),
          "job: the report is in the language's folder");
    Check(Has(report, "Text.eng: used.") && Has(report, "group 2, text 1: \"file\"") && Has(report, "MM.eng: not there"),
          "job: ... with the game's own files and the names in them");
    Check(Has(report, "Edit.eng: group 3, text 1: \"a.sav\""), "job: ... also in the editor's texts");
    Check(Has(report, "the value at the end of the list"), "job: ... and what does not fit");
    Check(Has(report, "notice.one: ") && Has(report, "is 120 bytes long and may have 99"), "job: ... also a message in the city");
    Check(Has(report, "options.updates_failed: ") && Has(report, "under Check for updates"),
          "job: ... also the lines for a browser that can't be opened");
    Check(Has(ReadText(de + "check\\report.txt"), "cannot be used: pack.ini: format 2 is not known to this version") &&
              Has(ReadText(bad + "check\\report.txt"), "the folder's name can only have letters"),
          "job: a folder that is no language gets a report that says why");
    Check(GetFileAttributesA((base + "languages\\fr\\check").c_str()) == INVALID_FILE_ATTRIBUTES &&
              GetFileAttributesA((base + "languages\\es\\check").c_str()) == INVALID_FILE_ATTRIBUTES,
          "job: nothing for a language that did not ask, usable or not");

    const std::string first = ReadText(nl + "check\\common.txt");
    Setup(game, base, "nl", "en-US", g_letterTable);
    Check(lc::DueForTest(), "job: due again after the language was read again");
    lc::RunForTest(real, look);
    Check(!first.empty() && ReadText(nl + "check\\common.txt") == first && ReadText(nl + "check\\common.old.txt").empty(),
          "job: the same again: nothing is put aside");
    WriteText(nl + "check\\common.txt", first + "# my own work\n");
    Setup(game, base, "nl", "en-US", g_letterTable);
    lc::RunForTest(real, look);
    Check(ReadText(nl + "check\\common.txt") == first && ReadText(nl + "check\\common.old.txt") == first + "# my own work\n",
          "job: a file somebody worked on is kept beside the new one");
    // The language changed: the check's own file is written over, and what was kept stays, also when there is more to keep.
    WriteText(nl + "common.txt", Common() + "a.missing - = Er wel\n");
    Setup(game, base, "nl", "en-US", g_letterTable);
    lc::RunForTest(real, look);
    const std::string second = ReadText(nl + "check\\common.txt");
    Check(second != first && Has(second, " = Er wel\r\n") && ReadText(nl + "check\\common.old.txt") == first + "# my own work\n" &&
              ReadText(nl + "check\\common.old2.txt").empty(),
          "job: the check's own file is written over, what was kept stays");
    std::string changed = second;
    changed.replace(changed.find("Er wel"), 6, "Aanwezig");
    WriteText(nl + "check\\common.txt", changed);
    Setup(game, base, "nl", "en-US", g_letterTable);
    lc::RunForTest(real, look);
    Check(ReadText(nl + "check\\common.txt") == second && ReadText(nl + "check\\common.old.txt") == first + "# my own work\n" &&
              ReadText(nl + "check\\common.old2.txt") == changed,
          "job: a second one is kept as well");
    WriteText(nl + "common.txt", Common());
    WriteText(base + "Edit.eng", MakeText({{"Found %d"}}));
    WriteText(nl + "Edit.eng", MakeText({{"%s"}}));
    Setup(game, base, "nl", "en-US", g_letterTable);
    lc::RunForTest(real, look);
    Check(Has(ReadText(nl + "check\\report.txt"), "Edit.eng: NOT USED, the English one is: the text 0.0 has %s, the English text %d."),
          "job: a whole file with a code of another kind: the report says which text");

    Setup(game, base, "fr", "en-US", g_letterTable);
    lc::RunForTest(real, look);
    Check(GetFileAttributesA((base + "languages\\fr\\check").c_str()) == INVALID_FILE_ATTRIBUTES,
          "job: nothing for a language in use that did not ask");

    wchar_t ours[MAX_PATH];
    GetFullPathNameW(L"test_lang_check_tmp\\ours\\", MAX_PATH, ours, nullptr);
    RemoveTree(nl + "check");
    lc::SetFoldersForTest(base, ours);
    Setup(game, base, "nl", "en-US", g_letterTable);
    lc::RunForTest(real, look);
    Check(Has(ReadText(base + "ours\\language_check\\nl\\report.txt"), "languages\\nl") &&
              GetFileAttributesA((nl + "check").c_str()) == INVALID_FILE_ATTRIBUTES,
          "job: where the game's folder cannot be written: beside our settings file");
    lc::SetFoldersForTest(base, nullptr);
    WriteText(nl + "check", "a file in the way");
    Setup(game, base, "nl", "en-US", g_letterTable);
    lc::RunForTest(real, look);
    const std::wstring beside = std::wstring(core_files_folder()) + L"language_check\\";
    const std::string made(beside.begin(), beside.end()); // the test's own folder
    Check(ReadText(nl + "check") == "a file in the way" && Has(ReadText(made + "nl\\report.txt"), "languages\\nl"),
          "job: a file in the way of the folder stays, the report is beside our settings file");
    RemoveTree(made + "nl");
    RemoveDirectoryA(made.c_str());
    Use(nullptr);
    core_game_set(nullptr);
    RemoveTree("test_lang_check_tmp");
}

// --- the game's own texts ---

namespace gt = core::lang::game_texts;

// A messages file in the games' layout: {title, body} from message 1 on.
std::string MakeMessages(const std::vector<std::pair<std::string, std::string>> &messages)
{
    std::string s(0x13898, '\0'), strings(1, '\0');
    std::memcpy(&s[0], "Test MM file.", 13);
    for (size_t m = 0; m < messages.size(); ++m) {
        for (const auto &[text, at] : {std::pair{messages[m].first, 0x44}, std::pair{messages[m].second, 0x4c}}) {
            Put32(s, 0x18 + 80 * (m + 1) + static_cast<size_t>(at), static_cast<uint32_t>(strings.size()));
            strings += text + '\0';
        }
    }
    return s + strings;
}

const std::string kEnglishText = MakeText({{"Pause", "Game paused"}, {"x"}, {"word", "file", "word"}, {"", "a.sav"},
                                           {"Found %d", "Teh end", "Free 40", "Caf\xe9\tbar"}, {"A notice"}});
const std::string kEnglishMessages = MakeMessages({{"Road", "See @2the roads"}, {"Well", "Water"}});
const char kEnglishEvents[] = "; a comment \"here\"\r\nWORDS between PHRASE_a \"Hello [name]\"\r\nPHRASE_b_title \"T\"\r\nPHRASE_none \"\"\r\n"
                              "PHRASE_b_title \"Second\"\r\nPHRASE_c \"@Pone\r\ntwo\"\r\n";

const gt::SameTexts kSameText[] = {{4, 2, 2}};
const text_room::Row kRoomRows[] = {{20, 1, false, {{0, 1, 1}}}};
const text_room::Titles kRoomTitles[] = {{1, 1, 1, 10}};
const text_room::Rooms kTestRooms{kRoomRows, 1, "Edit.eng", kRoomTitles, 1};

const gt::Game &TestGame()
{
    static const std::string print = Print("Teh end");
    static const gt::Wrong wrong[] = {{"4.1", print.c_str(), 7, "Teh", "The"}};
    static const gt::Game game{0, 0, 0, 0, kNames, 2, 5, 6, 5, 20, {}, {wrong, 1}, {}, {}, "Edit.eng", nullptr, 0, &kTestRooms,
                               kSameText, 1};
    return game;
}

Given GameAbout(const std::string &text, const std::string &messages, const std::string &events)
{
    Given g = About(Common(), Game());
    g.game = &TestGame();
    g.letters = gt::Letters{false, g_letterTable};
    g.gameLines = {check::GameLines{{"text.txt", true, text}, FileKind::Text, "Text.eng", kEnglishText},
                   check::GameLines{{"mm.txt", true, messages}, FileKind::Messages, "MM.eng", kEnglishMessages},
                   check::GameLines{{"eventmsg.txt", true, events}, FileKind::Keyed, "Events.txt", kEnglishEvents}};
    return g;
}

void OfTheGame()
{
    const std::string text = "0.0 " + Print("Pause") + " r = Pauze\r\n" +      // 1
                             "0.1 12345678 = Stil\r\n" +                       // 2
                             "1.0 " + Print("x") + " = \xc3\x9f \xc3\x9f[]\r\n" + // 3
                             "2.1 " + Print("file") + " = bestand\r\n" +       // 4
                             "4.0 " + Print("Found %d") + " = Gevonden\r\n" +  // 5
                             "4.1 - = Het eind\r\n" +                          // 6
                             "9.9 11111111 r = Weg\r\n" +                      // 7
                             "this is no line\r\n" +                           // 8
                             "4.3 " + Print("Caf\xe9\tbar") + " = \r\n" +      // 9
                             "5.0 " + Print("A notice") + " = Een melding\r\n" + // 10
                             "9.8 11111111 = \r\n" +                          // 11
                             "8.8 11111111 = Ook weg\r\n";                    // 12
    const std::string messages = "1.TITLE " + Print("Road") + " = Weg\n1.body " + Print("See @2the roads") + " = Zie de wegen\n";
    const std::string events = "phrase_B_title " + Print("T") + " r = Eerst\nPHRASE_b_title#2 " + Print("Second") +
                               " = Tweede\nPHRASE_a " + Print("Hello [name]") + " = Dag [naam]\n";
    const Given given = GameAbout(text, messages, events);
    const Made m = check::Make(given);
    const std::string &r = m.report;
    Check(m.shown == 5 && m.notUsed == 3 && m.notTranslated == 3, "game: our own texts are counted as before");
    Check(m.gameShown == 5 && m.gameNotUsed == 6 && m.gameNotTranslated == 6 &&
              Has(r, "The game's own texts: 17. In the language: 5. Not used because something is wrong: 6. Not translated: 6. Lines that "
                     "are not in the right form: 1.\r\n"),
          "game: every text is counted once: used, not used, not translated");
    Check(Has(r, "  text.txt, line 2, 0.1: It was made from another English text. Once the translation is right for this one, write " +
                     Print("Game paused") + " instead of 12345678.\r\n"),
          "game: a translation of another English text, and what to write then");
    Check(Has(r, "  text.txt, line 3, 1.0: The fonts do not have these characters: \xc3\x9f (U+00DF).\r\n"),
          "game: the letters the fonts do not have, each once");
    Check(Has(r, "  text.txt, line 4, 2.1: It is a name the game itself looks for, which stays in English.\r\n") &&
              Has(r, "  text.txt, line 5, 4.0: Its values (%d, %s, #) are not the English text's in the same order.\r\n") &&
              Has(r, "  mm.txt, line 2, 1.body: A link of the English text (@ and a number) is not in it.\r\n") &&
              Has(r, "  eventmsg.txt, line 3, PHRASE_a: A [tag] that is not in the English text.\r\n") &&
              Has(r, "  text.txt, line 8: this line is not in the form"),
          "game: a name, values, a link, a tag, a line that is none");
    Check(Has(r, "The game's own texts: something is wrong, the English is shown (7)"), "game: ... each a line of the report");
    Check(Has(r, "  text.txt, line 7, 9.9: the game has no text to translate with this key.\r\n") &&
              Has(r, "  text.txt: 1 line has no fingerprint.") &&
              Has(r, "  text.txt, line 10, 5.0: it has 11 bytes and the game has room for 6, so its end is cut off.\r\n") &&
              Has(r, "  eventmsg.txt, line 2, PHRASE_b_title#2: it has 6 bytes and the game has room for 5, so its end is cut off.\r\n") &&
              !Has(r, "Eerst") && !Has(r, "phrase_B_title"),
          "game: worth a look: an unknown key, no fingerprint, one that is cut; not the first of two sentences of a name");
    Check(Has(r, "not translated yet, the English is shown (6)\r\n  text.txt: 2.0\r\n  text.txt: 2.2\r\n  text.txt: 4.3\r\n  mm.txt: 2.title to "
                 "2.body (2 texts)\r\n  eventmsg.txt: PHRASE_c\r\n"),
          "game: what is not translated, those next to each other as one; not a name, nor one that needs none, nor an empty one");
    Check(Has(r, "Beside this file are also text.txt, mm.txt, eventmsg.txt") && Has(r, "Do not give these to others"),
          "game: that the English is not to be given to others");

    const std::string &t = m.gameSheets[0].text, &e = m.gameSheets[2].text;
    Check(m.gameSheets.size() == 3 && m.gameSheets[0].name == "text.txt" && Has(t, "do not give this file to others. share\\text.txt has"),
          "game files: which, and that at their start");
    Check(Has(t, "\r\n\r\n# English: Pause\r\n0.0 " + Print("Pause") + " r = Pauze\r\n\r\n# English: Game paused\r\n# It was made from another"),
          "game files: the English above the translation, read over kept, what is wrong");
    Check(Has(t, "# English: The end\r\n# It has no fingerprint. Write " + Print("Teh end") + " instead of -.\r\n4.1 - = Het eind\r\n"),
          "game files: a mistake of the game's put right, the fingerprint that of the game's text");
    Check(Has(t, "# English: Caf\xc3\xa9 bar\r\n4.3 " + Print("Caf\xe9\tbar") + " = \r\n") &&
              Has(e, "# English: @Pone \\ntwo\r\nPHRASE_c "),
          "game files: in UTF-8, one line each");
    Check(!Has(t, "Free 40") && !Has(t, "a.sav") && Has(t, "# English: file\r\n# It is a name") && !Has(e, "PHRASE_none"),
          "game files: not what needs no translation; a name only when it has a line");
    Check(Has(t, "# Lines the game does not use:\r\n9.9 11111111 r = Weg\r\n8.8 11111111 = Ook weg\r\n") && !Has(t, "9.8") &&
              Has(t, "# Lines that are not in the right form:\r\nthis is no line\r\n") && !Has(m.gameSheets[0].share, "no line") &&
              Has(e, "# English: Second\r\nPHRASE_b_title#2 ") && Has(e, "# Lines the game does not use:\r\nphrase_B_title " + Print("T") + " r = Eerst\r\n"),
          "game files: no translation is lost");
    const Made again = check::Make(GameAbout(t, m.gameSheets[1].text, e));
    Check(again.gameSheets[0].text == t && again.gameSheets[1].text == m.gameSheets[1].text && again.gameSheets[2].text == e &&
              again.gameSheets[0].share == m.gameSheets[0].share && again.gameShown == 5 && again.gameNotUsed == 6 && again.gameNotTranslated == 6,
          "game files: put in place of the language's own, they give the same again");
    const std::string &s = m.gameSheets[0].share;
    Check(Has(s, "0.0 " + Print("Pause") + " r = Pauze\r\n") && Has(s, "0.1 12345678 = Stil\r\n") && Has(s, "9.9 11111111 r = Weg\r\n") &&
              !Has(s, "English: ") && !Has(s, "paused") && !Has(s, "2.0") && Has(m.gameSheets[2].share, "= Eerst\r\n"),
          "game files: to share: what is translated, no English of the game");

    const Made none = check::Make(GameAbout("", "", ""));
    Check(none.gameNotTranslated == 16 && Has(none.report, "  text.txt: 0.0 to 5.0 (9 texts)\r\n  mm.txt: 1.title to 2.body (4 texts)\r\n") &&
              Has(none.gameSheets[2].text, "# English: Second\r\nPHRASE_b_title " + Print("Second") + " = \r\n") && !Has(none.gameSheets[2].text, "#2"),
          "game: a language without a line: every text, of a name with two sentences the last");

    const Made tooLong = check::Make(GameAbout("0.1 - = Het spel staat nu even stil\n", "1.title - = De lange weg\n", "PHRASE_a - = \xe9\n"));
    Check(Has(tooLong.report, "0.1: It is too long: 27 bytes together with the texts that are shown next to it, and the game has room for 19.") &&
              Has(tooLong.report, "1.title: It is too long: 12 bytes, and the game has room for 9.") &&
              Has(tooLong.report, "PHRASE_a: The line is not in UTF-8. Save the file as UTF-8."),
          "game: too long for the game, not UTF-8");

    unsigned char kept[224];
    std::memcpy(kept, g_letterTable, sizeof(kept));
    for (const char c : std::string("[]_%#@")) { // as in the games' tables: what is a code to them has no image
        g_letterTable[c - 0x20] = 0;
    }
    const Made codes = check::Make(GameAbout("4.0 - = %d \xc3\x9f\n", "", "PHRASE_a - = Dag [name] \xc3\x9f\nPHRASE_c - = @P\xc3\xa9\xc3\xa9n\n"));
    const Made loose = check::Make(GameAbout("5.0 - = Een [] melding\n4.1 - = 5%% eind\n1.0 - = [1]\n", "", ""));
    // A sentence of the game that lacks its [tag]: a translation may have it.
    const std::string printC = Print("@Pone\r\ntwo");
    const gt::Wrong lacking[] = {{"PHRASE_c", printC.c_str(), 2, "one", "[name]"}};
    gt::Game lacks = TestGame();
    lacks.wrongEvents = {lacking, 1};
    Given tagged = GameAbout("", "", "PHRASE_c - = @P[name] \xc3\x9f\n");
    tagged.game = &lacks;
    const Made tag = check::Make(tagged);
    std::memcpy(g_letterTable, kept, sizeof(kept));
    Check(Has(codes.report, "4.0: The fonts do not have these characters: \xc3\x9f (U+00DF).\r\n") &&
              Has(codes.report, "PHRASE_a: The fonts do not have these characters: \xc3\x9f (U+00DF).\r\n") && codes.gameShown == 1,
          "game: the codes of a text are no missing letters");
    Check(Has(loose.report, "5.0: The fonts do not have these characters: [ (U+005B), ] (U+005D).\r\n") &&
              Has(loose.report, "1.0: The fonts do not have these characters: [ (U+005B), ] (U+005D).\r\n") &&
              Has(loose.report, "4.1: It has more or fewer %% than the English text.\r\n") &&
              Has(tag.report, "PHRASE_c: The fonts do not have these characters: \xc3\x9f (U+00DF).\r\n"),
          "game: ... brackets that are no [tag] are, those of a [tag] are not; %% told as what it is");
    Given own = GameAbout("5.0 - = Een \xc5\x91\xc5\x91\n4.0 - = \xc3\x9f %d @L\n0.0 11111111 = \xc5\x91\n", "", "");
    own.letters.ownFonts = true;
    own.boxed = [](const std::string &letter) { return letter == "\xc5\x91"; };
    const Made boxes = check::Make(own);
    Check(boxes.gameShown == 2 && Has(boxes.report, "line 1, 5.0: the fonts do not have these characters, so the game draws a box for each: "
                                                    "\xc5\x91 (U+0151).\r\n") && !Has(boxes.report, "4.0: the fonts") &&
              !Has(boxes.report, "0.0: the fonts"),
          "game: a language with fonts: the letters that are boxes in it, not in a text that is not used");

    // What would be lost with the file put in place of the language's own.
    const Made twice = check::Make(GameAbout("0.0 - = Eerste\n0.0 - = Tweede\n0.1 - = Weg?\n0.1 - =\n9.9 - = Oud\n9.9 - = Nieuw\n9.8 - = Kwijt\n9.8 - = \n4.2 - = Niet nodig\n4.2 - = \n"
                                             "2.1 - =\n", "", ""));
    const std::string &w = twice.gameSheets[0].text, earlier = "# An earlier line with this key, which is not read: ";
    Check(Has(w, earlier + "Eerste\r\n0.0 - = Tweede\r\n") && Has(w, earlier + "Weg?\r\n0.1 " + Print("Game paused") + " = \r\n") &&
              Has(w, "# " + earlier.substr(2) + "Oud\r\n9.9 - = Nieuw\r\n") && Has(w, earlier + "Niet nodig\r\n4.2 ") &&
              Has(w, "# 9.8: " + earlier.substr(2) + "Kwijt\r\n") &&
              !Has(twice.gameSheets[0].share, "earlier") &&
              !Has(check::Make(GameAbout("0.0 - = \n0.0 - = Pauze\n0.0 - = Pauze\n", "", "")).gameSheets[0].text, "earlier") && Has(w, "# Lines of your own that start with # are not copied"),
          "game files: the lines before the last one of a key are in it");
    Check(twice.gameNotUsed == 0 && !Has(w, "\n2.1 ") && !Has(twice.report, "text.txt, line 4: this"),
          "game: a line without a translation is no mistake: not of a name, nor without the blank at its end");
    const std::string second = "PHRASE_b_title " + Print("T") + " = \nPHRASE_b_title#2 " + Print("Second") + " = Twee\n";
    const Made last = check::Make(GameAbout("", "", second));
    const std::string &one = last.gameSheets[2].share;
    Check(last.gameShown == 1 && Has(one, "PHRASE_b_title " + Print("Second") + " = Twee\r\n") && !Has(one, "#2") &&
              check::Make(GameAbout("", "", one)).gameShown == 1 && check::Make(GameAbout("", "", last.gameSheets[2].text)).gameShown == 1,
          "game files: the last sentence of a name is found again without a line for the first");
    const Made alone = check::Make(GameAbout("", "", "PHRASE_b_title#2 " + Print("Second") + " = Twee\n"));
    Check(alone.gameShown == 0 && Has(alone.report, "line 1, PHRASE_b_title#2: the game takes the line with the name alone. Write this key without #2.\r\n") &&
              !Has(r, "with the name alone") && Has(alone.gameSheets[2].share, " = Twee\r\n"),
          "game: a number without a line for the name alone: told, and kept");
    const Made both = check::Make(GameAbout("", "", "PHRASE_b_title " + Print("Second") + " = Een\nPHRASE_b_title#2 " + Print("Second") + " = Twee\n"));
    Check(both.gameShown == 1 && Has(both.report, "line 2, PHRASE_b_title#2: the game does not use this line.\r\n"),
          "game: ... with one");
    const Made wide = check::Make(GameAbout(std::string("\xff\xfe" "0\0.\0", 6), "", ""));
    Check(Has(wide.report, "  text.txt: the file is in UTF-16, so nothing in it can be read. Save it as UTF-8.\r\n") && wide.gameNotUsed == 0,
          "game: a file in UTF-16: told once");
    const std::string english = "In the language's folder, these files have the game's English in them: ";
    Check(!Has(r, english) && Has(check::Make(GameAbout(t, "", e)).report, english + "text.txt, eventmsg.txt. Do not give that to others.") &&
              Has(check::Make(GameAbout(t, "", e)).report, "Put the lines that are not in the right form right first") &&
              !Has(check::Make(GameAbout("", "", e)).report, "right form right first"),
          "game: the language's own files with the game's English in them are told");

    Given parts = GameAbout(text, messages, events);
    parts.gameLines[0].wholeUsed = true;
    parts.gameLines[1].english.clear();
    const Made some = check::Make(parts);
    Check(some.gameSheets.size() == 1 && Has(some.report, "text.txt was not written this time, because the language has a whole Text.eng, which is used.\r\n") &&
              Has(some.report, "mm.txt was not written this time, because the game's MM.eng could not be read.\r\n") && some.gameShown == 1,
          "game: no list where a whole file is used or the English cannot be read");
    parts.game = nullptr;
    const Made without = check::Make(parts), before = check::Make(About(Common(), Game()));
    Check(without.report == before.report && without.gameSheets.empty() && !Has(before.report, "The game's own texts:"),
          "game: nothing of it for a game that takes no texts in lines");
    Given bad = GameAbout(text, messages, events);
    bad.info.ok = false;
    Check(check::Make(bad).gameSheets.empty(), "game: ... or a language that cannot be used");
}

// The same through the job. From here on this test's game takes texts in lines.
void GameJob()
{
    gt::Attach(TestGame());
    const std::string base = "test_lang_check_tmp\\", nl = base + "languages\\nl\\", check = nl + "check\\";
    RemoveTree("test_lang_check_tmp");
    for (const char *dir : {"", "languages", "languages\\nl", "ours"}) {
        CreateDirectoryA((base + dir).c_str(), nullptr);
    }
    static const GameFile files[] = {{"Edit.eng", FileKind::Text}, {"Text.eng", FileKind::Text}, {"MM.eng", FileKind::Messages},
                                     {"Events.txt", FileKind::Keyed}};
    static const GameFiles game{"test", files, 4, 0, true};
    WriteText(base + "Text.eng", kEnglishText);
    WriteText(base + "Edit.eng", MakeText({{"Only the editor's"}}));
    WriteText(base + "MM.eng", kEnglishMessages);
    WriteText(base + "Events.txt", kEnglishEvents);
    WriteText(nl + "pack.ini", "[pack]\nformat = 1\nname_en = Dutch\ncheck = on\n");
    WriteText(nl + "common.txt", Common());
    WriteText(nl + "text.txt", "0.0 " + Print("Pause") + " = Pauze\n");
    WriteText(nl + "Events.txt", "PHRASE_a \"Dag [name]\"\r\n");
    co::options_host::g_pages = &Pages;
    lc::Attach(game, kGame);
    FakePainter real;
    const co::MenuLook look;
    const auto run = [&](const wchar_t *ours) {
        lc::SetFoldersForTest(base, ours);
        Setup(game, base, "nl", "en-US", g_letterTable);
        lc::RunForTest(real, look);
    };
    run(nullptr);
    const std::string report = ReadText(check + "report.txt"), text = ReadText(check + "text.txt"), share = ReadText(check + "share\\text.txt");
    Check(Has(report, "In the language: 1. Not used because something is wrong: 0. Not translated: 12.") && Has(text, "= Pauze\r\n") &&
              Has(text, "# English: Game paused\r\n") && !Has(text, "Only the editor's") && Has(share, "= Pauze\r\n") && !Has(share, "paused"),
          "game job: the lists and the files to share, from the game's text file and not the editors'");
    Check(Has(ReadText(check + "mm.txt"), "# English: Water\r\n") && ReadText(check + "eventmsg.txt").empty() &&
              Has(report, "eventmsg.txt was not written this time, because the language has a whole Events.txt, which is used."),
          "game job: also without a file in lines; not where the language has the whole file");
    WriteText(check + "text.txt", text + "# my own work\n");
    WriteText(check + "share\\text.txt", share + "# my own work\n");
    run(nullptr);
    Check(ReadText(check + "text.txt") == text && ReadText(check + "text.old.txt") == text + "# my own work\n" &&
              ReadText(check + "share\\text.txt") == share && ReadText(check + "share\\text.old.txt") == share + "# my own work\n",
          "game job: a file somebody worked on is kept beside the new one");
    WriteText(nl + "text.txt", "0.0 - = Pauze\nno line\0 of it\n"s);
    run(nullptr);
    const std::string zero = ReadText(check + "text.txt");
    WriteText(check + "text.txt", zero.substr(0, zero.find("of it")) + "of mine" + zero.substr(zero.find("of it") + 5));
    run(nullptr);
    Check(ReadText(check + "text.txt") == zero && Has(ReadText(check + "text.old2.txt"), "of mine"),
          "game job: ... also when it was changed after a zero in it");
    WriteText(nl + "text.txt", text); // as whoever makes the language puts it into the folder
    run(nullptr);
    const std::string again = ReadText(check + "report.txt");
    Check(ReadText(check + "text.txt") == text && ReadText(check + "share\\text.txt") == share &&
              Has(again, "have the game's English in them: text.txt.") && Has(again, report.substr(report.find("\r\n\r\n"))),
          "game job: put into the language's folder: the same again, and that it is not to be given to others");
    RemoveTree(check + "share");
    WriteText(nl + "check\\share", "a file in the way");
    WriteText(nl + "text.txt", "0.0 - = Even wachten\n");
    run(nullptr);
    Check(ReadText(check + "report.txt").rfind("These files could not be written: share\\text.txt, share\\mm.txt. If they are there", 0) == 0 &&
              Has(ReadText(check + "text.txt"), "= Even wachten\r\n") && ReadText(check + "share") == "a file in the way",
          "game job: a file that cannot be written: the others are, and the report beside them says which");
    std::remove((check + "share").c_str());
    WriteText(nl + "text.txt", text);
    WriteText(nl + "Events.txt", "PHRASE_a and no sentence\r\n");
    run(nullptr);
    Check(Has(ReadText(check + "report.txt"), "Events.txt: NOT USED") && Has(ReadText(check + "eventmsg.txt"), "PHRASE_a " + Print("Hello [name]") + " = \r\n"),
          "game job: a list where the language's whole file cannot be used");
    WriteText(nl + "Events.txt", "PHRASE_a \"Caf\xe9\"\r\n");
    run(nullptr);
    Check(ReadText(check + "report.txt").find("Events.txt: NOT USED") == std::string::npos, "game job: a whole file in Windows-1252: used");
    made_font::Bytes font = made_font::MakeFile(made_font::MakeGlyphs());
    made_font::FixSums(&font);
    made_font::WriteFont((nl + "a.ttf").c_str(), font);
    made_font::Made more = made_font::MakeGlyphs();
    more.Add(made_font::Box(0, 0, 500, 800), 1200, made_font::kUnused); // which a.ttf, the large one, does not have
    font = made_font::MakeFile(more);
    made_font::FixSums(&font);
    made_font::WriteFont((nl + "b.ttf").c_str(), font);
    static const core::site::Site no{"none", 0, {}}; // the fonts are only loaded here, nothing is drawn
    static const font_text::Game drawing(no, no, [](int) { return -1; }, nullptr, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    font_text::AttachForTest(&drawing);
    WriteText(nl + "pack.ini", "[pack]\nformat = 1\nname_en = Dutch\ncheck = on\n[fonts]\nsmall = b.ttf\ntext = b.ttf\nlarge = a.ttf\n");
    run(nullptr);
    Check(Current() == "nl" && Has(ReadText(check + "report.txt"), "Events.txt: NOT USED"),
          "game job: ... but not in a language with fonts, as the game does");
    // Our own texts there, next to what is on the screen.
    const std::string han = made_font::Utf8(made_font::kHan[0]);
    g_letterTable['~' - 0x20] = 0; // a sign the game's fonts do not have and the language's do
    WriteText(nl + "common.txt", "a.dash - = " + han + " ~\na.missing - = " + han + made_font::Utf8(made_font::kUnused) + "\xe3\x80\x80\xe2\x80\x8b\xc3\xa9\xc2\xa9\na.letter - = Los ~\n");
    run(nullptr);
    g_letterTable['~' - 0x20] = 1;
    int shown = 0;
    for (const OurText &t : kTexts) {
        shown += Tr(t.Text()) != t.english ? 1 : 0;
    }
    const std::string ourReport = ReadText(check + "report.txt");
    Check(shown == 2 && Has(ourReport, "In the language: 2. Not used because something is wrong: 1.") &&
              Has(ourReport, "line 3, a.letter: The fonts do not have these characters: ~ (U+007E).") && !Has(ourReport, "a.dash: the fonts") &&
              Has(ourReport, "line 2, a.missing: the fonts do not have these characters, so the game draws a box for each: " +
                                   made_font::Utf8(made_font::kUnused) + " (U+9F98), \xc2\xa9 (U+00A9).\r\n"),
          "game job: a language with fonts: as many of our texts are used as the report says");
    Use(nullptr);
    font_text::AttachForTest(nullptr);
    WriteText(nl + "pack.ini", "[pack]\nformat = 1\nname_en = Dutch\ncheck = on\n");
    RemoveTree(nl + "check");
    wchar_t ours[MAX_PATH];
    GetFullPathNameW(L"test_lang_check_tmp\\ours\\", MAX_PATH, ours, nullptr);
    run(ours);
    Check(ReadText(base + "ours\\language_check\\nl\\text.txt") == text && ReadText(base + "ours\\language_check\\nl\\share\\text.txt") == share,
          "game job: beside our settings file where the game's folder cannot be written");
    Use(nullptr);
    RemoveTree("test_lang_check_tmp");
}

// The texts of the game this test was built for.
#include OUR_TEXTS
const GameTexts kAllTexts{kOurs, static_cast<int>(sizeof(kOurs) / sizeof(kOurs[0])), core::lang::originals::Names{nullptr, 0}};

int CountFolder(const std::string &folder)
{
    Given g(kAllTexts);
    g.info.ok = true;
    for (const char *name : {"common.txt", "game.txt"}) {
        OurFile f;
        f.name = name;
        f.text = ReadText(folder + "\\" + name);
        g.ours.push_back(f);
    }
    const Made m = check::Make(g);
    std::printf("%d %d %d %d %d\n", m.shown, m.notUsed, m.notTranslated, m.changed, m.otherValues);
    return 0;
}

void List()
{
    bool sorted = true;
    for (int i = 1; i < kAllTexts.count; ++i) {
        sorted = sorted && std::strcmp(kOurs[i - 1].key, kOurs[i].key) < 0;
    }
    Check(sorted && kAllTexts.count > 300, "list: this game's texts, sorted, each key once");
    const Str &press = co::menu_text::kPressKey;
    Check(std::any_of(kOurs, kOurs + kAllTexts.count,
                      [&](const OurText &t) { return std::strcmp(t.key, press.key) == 0 && std::strcmp(t.english, press.english) == 0; }),
          "list: a text of the code is in it");
}

} // namespace

int main(int argc, char **argv)
{
    std::memset(g_letterTable, 1, sizeof(g_letterTable));
    g_letterTable[0xdf - 0x20] = 0;
    if (argc == 3 && std::strcmp(argv[1], "count") == 0) {
        return CountFolder(argv[2]);
    }
    std::remove("test_lang_check.log");
    core_log_open(GetModuleHandleW(nullptr), "test_lang_check.log");
    Report();
    Agreement();
    Sheets();
    Names();
    Asked();
    Cuts();
    Measured();
    OfTheGame();
    Job();
    List();
    GameJob(); // the last: from here on the game takes files in lines
    std::printf("\n%s (%d failure(s))\n", g_failures ? "FAILED" : "ALL PASSED", g_failures);
    return g_failures ? 1 : 0;
}
