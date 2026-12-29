// Offline test of the check of a language (core/lang/check, core/options/language_check; no DLL, no game): what the report says
// of each kind of mistake, that it agrees with what the game shows (core/lang/strings.h), the files to go on with, the names
// among the game's texts, which text a cut one is, what is measured in a window (every value of every choice, rows shown only
// with another one's value), and the job with a languages folder of its own (makes and removes test_lang_check_tmp\, writes
// test_lang_check.log).
//
//   test_lang_check count <folder>    a language's folder (common.txt, game.txt) judged with this game's texts: one line
//                                     "shown not_used not_translated changed other_values"
#include "core/game.h"
#include "core/lang/check.h"
#include "core/lang/pack.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/options/language_check.h"
#include "core/options/menu_text.h"
#include "core/options/options_host.h"
#include "core/platform/files.h"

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
              Has(l, "MM.eng: not there; the texts in mm.txt are used (ddraw_proxy.log says how many).") &&
              Has(l, "Events.txt: NOT USED, the texts in eventmsg.txt are: group 0 has 3 strings") && !Has(l, "the English one"),
          "report: ... with files in lines beside them");
    files.info.gameFilesOk = false;
    files.info.gameFilesWhy = "its letters are not the game's";
    files.gameFiles = {files.gameFiles[1]};
    const std::string u = check::Make(files).report;
    Check(Has(u, "None of them is used: its letters are not the game's.") &&
              Has(u, "MM.eng: the texts in mm.txt are used (ddraw_proxy.log says how many).") && !Has(u, "not there"),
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
    Job();
    List();
    std::printf("\n%s (%d failure(s))\n", g_failures ? "FAILED" : "ALL PASSED", g_failures);
    return g_failures ? 1 : 0;
}
