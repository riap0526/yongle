// See check.h.
#include "core/lang/check.h"

#include "core/lang/cjk/utf8.h"
#include "core/lang/convert.h"
#include "core/settings/ini_text.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

namespace core::lang::check {
namespace {

constexpr const char *kEnd = "\r\n"; // the files are opened in Windows' own editor

bool SameWord(const std::string &a, const char *b)
{
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    const std::string_view other = b;
    return a.size() == other.size() &&
           std::equal(a.begin(), a.end(), other.begin(), [&](char x, char y) { return lower(x) == lower(y); });
}

// The {values} of a text, sorted, and each brace that belongs to none (as core/lang/strings.cpp compares them).
std::vector<std::string> Values(std::string_view text)
{
    std::vector<std::string> out;
    for (size_t at = 0; at < text.size();) {
        const size_t n = ValueAt(text, at);
        if (n > 0 || text[at] == '{' || text[at] == '}') {
            out.emplace_back(text.substr(at, n > 0 ? n : 1));
        }
        at += n > 0 ? n : 1;
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string Listed(const std::vector<std::string> &items)
{
    std::string out;
    for (const std::string &s : items) {
        out += (out.empty() ? "" : ", ") + s;
    }
    return out.empty() ? "none" : out;
}

// As a line of a strings file has it (ReadLine undoes it).
std::string Escaped(std::string_view text)
{
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const bool atEnd = i == 0 || i + 1 == text.size();
        if (c == '\n') {
            out += "\\n";
        }
        else if (c == '\\') {
            out += "\\\\";
        }
        else if (c == ' ' && atEnd) {
            out += "\\s";
        }
        else {
            out += c;
        }
    }
    return out;
}

std::string Quoted(std::string_view text)
{
    return "\"" + Escaped(text) + "\"";
}

// "ő (U+0151)", once.
void AddLetter(const std::string &letter, char32_t character, std::vector<std::string> *out)
{
    char code[24];
    std::snprintf(code, sizeof(code), " (U+%04lX)", static_cast<unsigned long>(character));
    if (std::find(out->begin(), out->end(), letter + code) == out->end()) {
        out->push_back(letter + code);
    }
}

// The characters the fonts do not have, each once.
std::vector<std::string> MissingLetters(const std::string &text, bool (*showable)(std::string *))
{
    std::vector<std::string> out;
    if (!showable) {
        return out;
    }
    for (size_t at = 0; at < text.size();) {
        if (const size_t value = ValueAt(text, at)) {
            at += value;
            continue;
        }
        const cjk::Decoded d = cjk::Decode(text, at);
        const std::string letter = text.substr(at, static_cast<size_t>(d.bytes));
        std::string asked = letter;
        if (d.character != '\n' && !showable(&asked)) {
            AddLetter(letter, d.character, &out);
        }
        at += static_cast<size_t>(d.bytes);
    }
    return out;
}

// As core/lang/strings.cpp reads a translation.
bool AllUtf8(const std::string &text)
{
    for (size_t at = 0; at < text.size();) {
        const cjk::Decoded d = cjk::Decode(text, at);
        if (d.character == cjk::kBadByte || d.character == cjk::kCutOff) {
            return false;
        }
        at += static_cast<size_t>(d.bytes);
    }
    return true;
}

// One line of the language's files, the last with its key.
struct Found {
    size_t file = 0;
    int line = 0;
    Line text;
};

std::string At(const std::vector<OurFile> &files, size_t file, int line)
{
    return files[file].name + ", line " + std::to_string(line);
}

std::string Lower(std::string s)
{
    for (char &c : s) {
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    }
    return s;
}

// What the report says, part by part.
struct Parts {
    std::vector<std::string> notUsed, notTranslated, tooWide, look;
    int noLines = 0; // of notUsed: lines that are none, so no text of ours
};

// What *lines has not, for a file that is to take the place of the one read.
struct Aside {
    std::map<std::string, std::vector<std::string>> earlier; // by key: the translations before the last one
    std::vector<std::string> notUnderstood;                  // whole lines
};

// aside: given for the game's own texts. Their keys count in any case; *lines has them in lower case then.
void Read(const std::vector<OurFile> &files, std::map<std::string, Found> *lines, Parts *parts, Aside *aside = nullptr)
{
    for (size_t f = 0; f < files.size(); ++f) {
        std::string_view rest = files[f].text;
        if (rest.substr(0, 3) == "\xEF\xBB\xBF") {
            rest.remove_prefix(3);
        }
        if (rest.substr(0, 2) == "\xFF\xFE" || rest.substr(0, 2) == "\xFE\xFF") {
            ++parts->noLines;
            parts->notUsed.push_back(files[f].name + ": the file is in UTF-16, so nothing in it can be read. Save it as UTF-8.");
            continue;
        }
        for (int number = 1; !rest.empty(); ++number) {
            const size_t end = rest.find('\n');
            std::string_view line = rest.substr(0, end);
            rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
            if (!line.empty() && line.back() == '\r') {
                line.remove_suffix(1);
            }
            Found found{f, number, {}};
            switch (ReadLine(line, &found.text)) {
            case LineKind::Skipped: break;
            case LineKind::NotUnderstood:
                ++parts->noLines;
                parts->notUsed.push_back(At(files, f, number) +
                                         ": this line is not in the form \"key fingerprint = translation\".");
                if (aside) {
                    aside->notUnderstood.emplace_back(line);
                }
                break;
            case LineKind::Text: {
                const std::string key = aside ? Lower(found.text.key) : found.text.key;
                const auto before = lines->find(key);
                if (before != lines->end()) {
                    parts->look.push_back(At(files, before->second.file, before->second.line) + ", " + found.text.key +
                                          ": not read, because the same key comes again in " + At(files, f, number) + ".");
                    if (const std::string &text = before->second.text.text; aside && !text.empty() && text != found.text.text) {
                        aside->earlier[key].push_back("An earlier line with this key, which is not read: " + Escaped(text));
                    }
                }
                (*lines)[key] = found;
                break;
            }
            }
        }
    }
}

// What the report says of the characters of a used text that are boxes in a language with fonts. at: the text's place.
void TellBoxes(const Given &given, const std::string &at, const std::string &text, std::vector<std::string> *look)
{
    std::vector<std::string> letters;
    for (size_t i = 0; given.letters.ownFonts && given.boxed && i < text.size();) {
        const cjk::Decoded d = cjk::Decode(text, i);
        const std::string letter = text.substr(i, static_cast<size_t>(d.bytes));
        if (d.character >= 0x80 && given.boxed(letter)) {
            AddLetter(letter, d.character, &letters);
        }
        i += letter.size();
    }
    if (!letters.empty()) {
        look->push_back(at + "the fonts do not have these characters, so the game draws a box for each: " + Listed(letters) + ".");
    }
}

// What is wrong with a translation, each a sentence; empty: it is shown.
struct Wrong {
    std::vector<std::string> why;
    bool changed = false, values = false;
};

// ownFonts: the language has fonts. A text that needs one is drawn with it, whatever the font does not have.
Wrong Judge(const Line &line, const char *english, bool (*showable)(std::string *), bool ownFonts)
{
    Wrong w;
    if (line.text.size() > kLongest) {
        w.why.push_back("The translation is too long (" + std::to_string(line.text.size()) + " bytes; the most is " +
                        std::to_string(kLongest) + ").");
    }
    if (!AllUtf8(line.text)) {
        w.why.push_back("The line is not in UTF-8. Save the file as UTF-8.");
    }
    else if (!ownFonts || cjk::Classify(line.text) != cjk::Kind::NeedsFont) {
        const std::vector<std::string> letters = MissingLetters(line.text, showable);
        if (!letters.empty()) {
            w.why.push_back("The fonts do not have these characters: " + Listed(letters) + ".");
        }
    }
    const std::string now = Fingerprint(english);
    if (line.fingerprint != "-" && line.fingerprint != now) {
        w.changed = true;
        w.why.push_back("The English has changed. Once the translation is right for it, write " + now + " instead of " +
                        line.fingerprint + ".");
    }
    const std::vector<std::string> ours = Values(english), theirs = Values(line.text);
    if (ours != theirs) {
        w.values = true;
        w.why.push_back("The values in braces must be the same as in the English (" + Listed(ours) + "), not " +
                        Listed(theirs) + ".");
    }
    return w;
}

// Whether a text on the screen was made from the translation: the same, or the same with something for each {value}.
bool MadeFrom(std::string_view pattern, std::string_view text)
{
    size_t from = 0; // in text
    bool gap = false; // a value came just before: the next literal may start later
    size_t start = 0;
    const auto literal = [&](std::string_view s, bool last) {
        if (s.empty()) {
            return !last || gap || from == text.size();
        }
        const size_t at = !gap ? (text.substr(from, s.size()) == s ? from : std::string_view::npos)
                          : last ? (text.size() >= from + s.size() && text.substr(text.size() - s.size()) == s
                                        ? text.size() - s.size()
                                        : std::string_view::npos)
                                 : text.find(s, from);
        if (at == std::string_view::npos) {
            return false;
        }
        from = at + s.size();
        return !last || from == text.size();
    };
    for (size_t at = 0; at < pattern.size();) {
        const size_t n = ValueAt(pattern, at);
        if (n == 0) {
            ++at;
            continue;
        }
        if (!literal(pattern.substr(start, at - start), false)) {
            return false;
        }
        gap = true;
        at += n;
        start = at;
    }
    return literal(pattern.substr(start), true);
}

// What a pattern has of its own beside its {values}.
struct Own {
    int letters = 0; // without spaces
    int values = 0;
};
Own OwnOf(std::string_view pattern)
{
    Own own;
    for (size_t at = 0; at < pattern.size();) {
        if (const size_t n = ValueAt(pattern, at); n > 0) {
            ++own.values;
            at += n;
            continue;
        }
        const cjk::Decoded d = cjk::Decode(pattern, at);
        own.letters += d.character != ' ' && d.character != 0xA0 ? 1 : 0; // 0xA0: the space that keeps words together
        at += static_cast<size_t>(d.bytes);
    }
    return own;
}

struct Shown {
    const char *key;
    std::string text;
};

// The key a cut text belongs to ("": none of the language's): the same text (every key that has it, as any of them may
// be the one that is cut), else the one with the most letters of its own that it can be made from.
std::string KeyOf(const std::string &text, const std::vector<Shown> &shown)
{
    std::string same;
    const Shown *best = nullptr;
    int most = 0;
    for (const Shown &s : shown) {
        if (s.text == text) {
            same += (same.empty() ? "" : ", ") + std::string(s.key);
            continue;
        }
        const Own own = OwnOf(s.text);
        // With little between or beside the values ("{0} {1} {2}", "{0} van {1}", "{0}%") it would be any text's. A single
        // value leaves the rest at an end of the text, where two letters tell enough.
        const int least = own.values == 1 ? 2 : 4;
        if (own.values > 0 && own.letters >= least && own.letters > most && MadeFrom(s.text, text)) {
            best = &s;
            most = own.letters;
        }
    }
    return !same.empty() ? same : best ? best->key : "";
}

void Cuts(const Given &given, const std::vector<Shown> &shown, Parts *parts, Made *made)
{
    std::vector<std::string> told;
    for (const Cut &c : given.cuts) {
        const std::string key = KeyOf(c.text, shown);
        const std::string once = (key.empty() ? c.text : key) + "\n" + std::to_string(c.room);
        const bool english = std::any_of(given.texts.ours, given.texts.ours + given.texts.count,
                                         [&](const OurText &t) { return c.text == t.english; });
        if ((key.empty() && english) || std::find(told.begin(), told.end(), once) != told.end()) {
            continue; // an English text is not the translator's to make shorter
        }
        told.push_back(once);
        ++made->tooWide;
        parts->tooWide.push_back((key.empty() ? std::string("(a text put together while playing)") : key) + ": " +
                                 Quoted(c.text) + " is " + std::to_string(c.wide) + (c.bytes ? " bytes long and may have " : " pixels wide and has ") +
                                 std::to_string(c.room) + " (" + c.where + "). It is shown as " + Quoted(c.shown) + ".");
    }
}

// name: "common.txt"; last: what is to be kept in mind about giving it to others.
std::string Head(const Given &given, const std::string &name, const std::string &last)
{
    std::string s;
    const auto line = [&s](const std::string &text) { s += "# " + text + kEnd; };
    line(name + " of the language " + given.folder + ", with the English above each text.");
    line("Written by " + given.product + " " + given.version + " because pack.ini has \"check = on\".");
    line("To go on translating: edit a copy of this file and put it in place of the language's own.");
    line(last);
    s += kEnd;
    return s;
}

// A line of a language's file as it was.
std::string LineOf(const std::string &key, const Line &line)
{
    return key + " " + line.fingerprint + (line.readOver ? " r" : "") + " = " + Escaped(line.text) + kEnd;
}

// One text of a file to go on with. now: the English text's fingerprint; found: nullptr when it is not translated.
void Sheet(const std::string &key, const std::string &english, const std::string &now, const Found *found,
           const std::vector<std::string> &wrong, std::string *out)
{
    std::string &s = *out;
    s += "# English: " + Escaped(english) + kEnd;
    for (const std::string &why : wrong) {
        s += "# " + why + kEnd;
    }
    s += (found ? LineOf(key, found->text) : LineOf(key, Line{key, now, false, {}})) + kEnd;
}

// texts: how many the lines are about; -1: one each.
void Part(std::string *report, const char *title, const std::vector<std::string> &lines, int texts = -1)
{
    if (lines.empty()) {
        return;
    }
    *report += std::string(kEnd) + title + " (" + std::to_string(texts < 0 ? static_cast<int>(lines.size()) : texts) + ")" + kEnd;
    for (const std::string &line : lines) {
        *report += "  " + line + kEnd;
    }
}

std::vector<std::string> GameFiles(const Given &given)
{
    std::vector<std::string> out;
    for (const GameFileFound &f : given.gameFiles) {
        if (!f.there) {
            out.push_back(f.name + ": " + (given.info.gameFilesOk ? "not there; " : "") +
                          (f.lines.empty() ? "the English one is used."
                                           : "the texts in " + f.lines + " are used."));
        }
        else if (!f.verdict.ok) {
            out.push_back(f.name + ": NOT USED, " +
                          (f.lines.empty() ? "the English one is: " : "the texts in " + f.lines + " are: ") + f.verdict.why + ".");
        }
        else {
            out.push_back(f.name + ": used" + (f.lines.empty() ? "." : ", and not the texts in " + f.lines + "."));
        }
        if (!f.verdict.missing.empty()) {
            out.push_back(f.name + ": " + std::to_string(f.verdict.missing.size()) +
                          " sentences are not in it and stay in English: " + Listed(f.verdict.missing) + ".");
        }
        for (const std::string &name : f.changedNames) {
            out.push_back(f.name + ": " + name);
        }
    }
    return out;
}

// --- the game's own texts ---

// What became of each text of a file; false: its English is not there, or is no such file.
bool Tell(const Given &given, const GameLines &g, game_texts::AllTold *told)
{
    const game_texts::Lines lines = game_texts::ReadLines(g.file.name, g.file.text, false);
    game_texts::Result result;
    switch (g.kind) {
    case FileKind::Text: {
        game_texts::MadeTexts made;
        return game_texts::MakeTexts(g.english, lines, given.letters, *given.game, &made, &result, false, told);
    }
    case FileKind::Messages: {
        game_texts::MadeMessages made;
        return game_texts::MakeMessages(g.english, lines, given.letters, *given.game, &made, &result, told);
    }
    case FileKind::Keyed: break;
    }
    // The game has one sentence for each name: the last one in the file.
    const std::vector<KeyedSentence> sentences = KeyedSentences(g.english);
    std::map<std::string, size_t> last;
    for (size_t i = 0; i < sentences.size(); ++i) {
        last[Lower(sentences[i].name)] = i;
    }
    std::vector<game_texts::EventName> names;
    std::vector<const char *> texts;
    std::map<std::string, std::string> spelled;
    for (size_t i = 0; i < sentences.size(); ++i) {
        const std::string name = Lower(sentences[i].name);
        if (last[name] == i) {
            names.push_back({static_cast<int>(i), sentences[i].name.c_str()});
            texts.push_back(sentences[i].sentence.c_str());
            spelled[name] = sentences[i].name;
        }
    }
    game_texts::MadeEvents made;
    game_texts::MakeEvents(names.data(), texts.data(), static_cast<int>(names.size()), lines, given.letters, *given.game, &made,
                           &result, told);
    for (game_texts::Told &t : *told) { // as the file spells them
        const size_t number = std::min(t.key.find('#'), t.key.size());
        t.key = spelled[t.key.substr(0, number)] + t.key.substr(number);
    }
    return !sentences.empty();
}

// An English text of the game as one line that can be read.
std::string ShownEnglish(const std::string &game)
{
    std::string s = FromGame(game);
    for (char &c : s) {
        c = static_cast<unsigned char>(c) < 0x20 && c != '\n' ? ' ' : c;
    }
    return s;
}

// Whether the text has a [tag]: the game then takes brackets in it.
bool HasTag(std::string_view text)
{
    for (size_t at = text.find('['); at != std::string_view::npos; at = text.find('[', at + 1)) {
        const size_t end = text.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_0123456789", at + 1);
        if (end != std::string_view::npos && text[end] == ']' && end > at + 1 && !(text[at + 1] >= '0' && text[at + 1] <= '9')) {
            return true;
        }
    }
    return false;
}

// The characters of a translation that the fonts do not have. What the English has as well, and a [tag], are no letters to
// the game.
std::vector<std::string> MissingFor(const Given &given, const std::string &english, const std::string &text)
{
    const bool tag = HasTag(text);
    std::string letters;
    for (const char c : text) {
        const unsigned char u = static_cast<unsigned char>(c);
        const bool code = u < 0x20 || (u < 0x80 && english.find(c) != std::string::npos) || (tag && (c == '[' || c == ']' || c == '_'));
        letters += code ? ' ' : c;
    }
    return MissingLetters(letters, given.showable);
}

// What is wrong with a translation the game does not use, as a sentence for whoever made it.
std::string WhyNot(const Given &given, FileKind kind, const game_texts::Told &t, const Line &line)
{
    if (t.why == game_texts::kOtherEnglish) {
        return "It was made from another English text. Once the translation is right for this one, write " + t.fingerprint +
               " instead of " + line.fingerprint + ".";
    }
    if (t.why == game_texts::kNotUtf8) {
        return "The line is not in UTF-8. Save the file as UTF-8.";
    }
    if (t.why == game_texts::kNoRoom) {
        return "It is too long: " + std::to_string(t.bytes) + " bytes" +
               (kind == FileKind::Text ? " together with the texts that are shown next to it" : "") + ", and the game has room for " +
               std::to_string(t.most) + ".";
    }
    if (t.why == game_texts::kNoLetters) {
        if (const std::vector<std::string> missing = MissingFor(given, t.english, line.text); !missing.empty()) {
            return "The fonts do not have these characters: " + Listed(missing) + ".";
        }
    }
    std::string s = t.why;
    s[0] = s[0] >= 'a' && s[0] <= 'z' ? static_cast<char>(s[0] - 32) : s[0];
    return s + ".";
}

// The texts without a translation: from the first to the last of those that are next to each other in the file.
class Runs {
public:
    explicit Runs(std::string file) : file_(std::move(file)) {}
    void Add(const std::string &key)
    {
        first_ = count_ == 0 ? key : first_;
        last_ = key;
        ++count_;
    }
    void End()
    {
        if (count_ > 0) {
            lines_.push_back(file_ + ": " + first_ + (count_ > 1 ? " to " + last_ + " (" + std::to_string(count_) + " texts)" : ""));
        }
        count_ = 0;
    }
    const std::vector<std::string> &Lines() const { return lines_; }

private:
    std::string file_, first_, last_;
    int count_ = 0;
    std::vector<std::string> lines_;
};

// What the report says of the game's own texts, and of which files.
struct GameParts {
    std::vector<std::string> notTranslated, notWritten;
    Parts more;
};

void GameFile(const Given &given, const GameLines &g, Made *made, GameParts *parts)
{
    if (g.wholeUsed) {
        parts->notWritten.push_back(g.file.name + " was not written this time, because the language has a whole " + g.from +
                                    ", which is used.");
        return;
    }
    game_texts::AllTold told;
    if (!Tell(given, g, &told)) {
        parts->notWritten.push_back(g.file.name + " was not written this time, because the game's " + g.from + " could not be read.");
        return;
    }
    const std::vector<OurFile> files = {g.file};
    std::map<std::string, Found> lines;
    Aside aside;
    Read(files, &lines, &parts->more, &aside);
    GameSheet sheet{g.file.name, Head(given, g.file.name, "The English in it is the game's: do not give this file to others. share\\" +
                                                              g.file.name + " has your translations without it." + kEnd +
                                                              "# Lines of your own that start with # are not copied into this file."),
                    "# " + g.file.name + " of the language " + given.folder + ", without the game's English. This one can be given to others." +
                        kEnd + kEnd};
    Runs runs(g.file.name);
    std::set<std::string> names, used; // of the event messages; the keys whose line the game takes, or would without a mistake
    int noPrint = 0;
    for (const game_texts::Told &t : told) {
        const std::string key = Lower(t.key);
        names.insert(key.substr(0, key.find('#')));
        const auto line = lines.find(key);
        const Found *found = t.why == game_texts::kNoTranslation || line == lines.end() ? nullptr : &line->second;
        std::vector<std::string> wrong;
        // The game looks for the number only where the name alone has a line, and that line may have been an empty one.
        std::string written = t.key;
        if (const size_t number = key.find('#'); number != std::string::npos) {
            const auto plain = lines.find(key.substr(0, number));
            written.resize(plain == lines.end() || plain->second.text.text.empty() ? number : written.size());
        }
        if (found) {
            used.insert(key);
            runs.End();
            sheet.share += LineOf(written, found->text);
            const std::string at = At(files, 0, found->line) + ", " + t.key + ": ";
            if (t.why) {
                ++made->gameNotUsed;
                wrong.push_back(WhyNot(given, g.kind, t, found->text));
                parts->more.notUsed.push_back(at + wrong[0]);
            }
            else {
                ++made->gameShown;
            }
            if (!t.why && t.most > 0) {
                parts->more.look.push_back(at + "it has " + std::to_string(t.bytes) + " bytes and the game has room for " +
                                           std::to_string(t.most) + ", so its end is cut off.");
            }
            if (!t.why) {
                TellBoxes(given, at, found->text.text, &parts->more.look);
            }
            if (found->text.fingerprint == "-") {
                ++noPrint;
                wrong.push_back("It has no fingerprint. Write " + t.fingerprint + " instead of -.");
            }
        }
        else if (!t.needsNone) {
            ++made->gameNotTranslated;
            runs.Add(t.key);
        }
        if (const auto earlier = aside.earlier.find(key); earlier != aside.earlier.end()) {
            wrong.insert(wrong.end(), earlier->second.begin(), earlier->second.end());
            aside.earlier.erase(earlier);
        }
        if (found || !t.needsNone || !wrong.empty()) {
            Sheet(written, ShownEnglish(t.english), t.fingerprint, found, wrong, &sheet.text);
        }
        if (line != lines.end()) {
            lines.erase(line);
        }
    }
    runs.End();
    parts->notTranslated.insert(parts->notTranslated.end(), runs.Lines().begin(), runs.Lines().end());
    if (noPrint > 0) {
        parts->more.look.push_back(g.file.name + ": " + std::to_string(noPrint) + (noPrint == 1 ? " line has" : " lines have") +
                                   " no fingerprint. The new file beside this report says what to write there.");
    }
    // What is left: keys the game does not have, and the sentences of a name before its last one. No translation is lost.
    std::vector<const Found *> rest;
    for (const auto &[key, found] : lines) {
        if (!found.text.text.empty()) {
            rest.push_back(&found);
            used.insert(key);
        }
    }
    std::sort(rest.begin(), rest.end(), [](const Found *a, const Found *b) { return a->line < b->line; });
    if (!rest.empty() || !aside.earlier.empty()) {
        sheet.text += std::string("# Lines the game does not use:") + kEnd;
    }
    for (const Found *found : rest) {
        const std::string key = Lower(found->text.key);
        const size_t number = std::min(key.find('#'), key.size());
        const std::string at = At(files, 0, found->line) + ", " + found->text.key + ": ";
        if (g.kind != FileKind::Keyed || !names.count(key.substr(0, number))) {
            parts->more.look.push_back(at + "the game has no text to translate with this key.");
        }
        else if (number < key.size()) {
            parts->more.look.push_back(at + (used.count(key.substr(0, number))
                                                 ? std::string("the game does not use this line.")
                                                 : "the game takes the line with the name alone. Write this key without " +
                                                       key.substr(number) + "."));
        }
        for (const std::string &earlier : aside.earlier[key]) {
            sheet.text += "# " + earlier + kEnd;
        }
        aside.earlier.erase(key);
        sheet.text += LineOf(found->text.key, found->text);
        sheet.share += LineOf(found->text.key, found->text);
    }
    for (const auto &[key, earlier] : aside.earlier) { // the last line of these has no translation
        for (const std::string &line : earlier) {
            sheet.text += "# " + key + ": " + line + kEnd;
        }
    }
    if (!aside.notUnderstood.empty()) {
        sheet.text += std::string("# Lines that are not in the right form:") + kEnd;
    }
    for (const std::string &line : aside.notUnderstood) {
        sheet.text += line + kEnd;
    }
    made->gameSheets.push_back(std::move(sheet));
}

// The files of the language itself that have the game's English in them, as those with the English above each text have.
std::vector<std::string> WithEnglish(const Given &given)
{
    std::vector<std::string> out;
    for (const GameLines &g : given.gameLines) {
        if (("\n" + g.file.text).find("\n# English:") != std::string::npos) {
            out.push_back(g.file.name);
        }
    }
    return out;
}

uint32_t U32(const std::string &d, size_t at)
{
    uint32_t v = 0;
    std::memcpy(&v, d.data() + at, sizeof(v));
    return v;
}

constexpr size_t kIndex = 0x1c, kTexts = 0x1f5c; // the text file's index of 1000 groups (offset, count), its texts

// A group's texts, up to where the next group starts (its count leaves out the empty ones in one of the games). A zero after
// a control character does not end one.
std::vector<std::string> GroupOf(const std::string &d, int group)
{
    std::vector<std::string> out;
    const uint32_t from = U32(d, kIndex + 8 * static_cast<size_t>(group));
    size_t to = d.size();
    for (size_t g = 0; g < 1000; ++g) {
        const uint32_t other = U32(d, kIndex + 8 * g);
        if (other > from) {
            to = std::min<size_t>(to, kTexts + other);
        }
    }
    size_t start = kTexts + from;
    for (size_t at = start; at < to; ++at) {
        const unsigned char before = static_cast<unsigned char>(d[at - 1]);
        if (d[at] == '\0' && (before >= 0x20 || before == 0)) {
            out.push_back(d.substr(start, at - start));
            start = at + 1;
        }
    }
    return out;
}

// The text the game gets for this number: an empty one is passed over. nullptr: none in the group.
const std::string *Got(const std::vector<std::string> &group, size_t i)
{
    while (i < group.size() && group[i].empty()) {
        ++i;
    }
    return i < group.size() ? &group[i] : nullptr;
}

} // namespace

bool Asked(const std::string &ini)
{
    std::vector<core::settings::IniLine> lines;
    std::vector<int> invalid;
    core::settings::ReadIni(ini, &lines, &invalid);
    bool on = false;
    for (const core::settings::IniLine &l : lines) {
        if (SameWord(l.section, "pack") && SameWord(l.key, "check")) {
            on = SameWord(l.value, "on");
        }
    }
    return on;
}

std::vector<std::string> ChangedNames(const std::string &lang, const std::string &english, const GameTexts &texts)
{
    std::vector<std::string> out;
    if (lang.size() < kTexts || english.size() < kTexts) {
        return out;
    }
    for (int k = 0; k < texts.names.count; ++k) {
        const originals::NameText &n = texts.names.list[k];
        if (n.group < 0 || n.group >= 1000) {
            continue;
        }
        const std::vector<std::string> ours = GroupOf(english, n.group), theirs = GroupOf(lang, n.group);
        // The English file may have spare zeros after a text, which a file written by a tool has not: compared is what the
        // game gets. In a whole group an empty one is told of as the text after it.
        for (size_t i = 0; i < ours.size() && i < theirs.size(); ++i) {
            const std::string *const our = Got(ours, i), *const their = Got(theirs, i);
            if ((n.index < 0 ? !ours[i].empty() : static_cast<size_t>(n.index) == i) && our && their && *our != *their) {
                out.push_back("group " + std::to_string(n.group) + ", text " + std::to_string(i) + ": " + Quoted(*our) +
                              " is a name the game itself looks for. The game uses the English one.");
            }
        }
    }
    return out;
}

Made Make(const Given &given)
{
    Made made;
    Parts parts;
    std::string &r = made.report;
    r = given.product + " " + given.version + ": check of languages\\" + given.folder +
        (given.info.nameEn.empty() ? "" : " (" + given.info.nameEn + ")") + kEnd;
    r += std::string("This file is written while pack.ini has \"check = on\". Take that line out, and leave the check folder "
                     "out, before you give the language to others.") +
         kEnd;
    if (!given.info.ok) {
        r += std::string(kEnd) + "The language cannot be used: " + given.info.why +
             ". It is not in the list of languages, and nothing else was checked." + kEnd;
        return made;
    }
    const size_t start = r.size();
    std::map<std::string, Found> lines;
    Read(given.ours, &lines, &parts);
    std::vector<Shown> shown;
    const char *const keep = "Do not put the check folder itself in a language you give to others.";
    made.common = Head(given, "common.txt", keep);
    made.game = Head(given, "game.txt", keep);
    for (int i = 0; i < given.texts.count; ++i) {
        const OurText &t = given.texts.ours[i];
        const auto it = lines.find(t.key);
        const Found *found = it == lines.end() || it->second.text.text.empty() ? nullptr : &it->second;
        Wrong wrong;
        if (!found) {
            ++made.notTranslated;
            parts.notTranslated.push_back(std::string(t.key) + ": " + Quoted(t.english));
        }
        else {
            wrong = Judge(found->text, t.english, given.showable, given.letters.ownFonts);
            const std::string at = At(given.ours, found->file, found->line) + ", " + t.key + ": ";
            if (wrong.why.empty()) {
                ++made.shown;
                std::string drawn = found->text.text;
                if (given.showable) {
                    given.showable(&drawn); // a letter may be drawn as another one (a space that keeps words together)
                }
                shown.push_back(Shown{t.key, std::move(drawn)});
            }
            else {
                // One line for each text, as the numbers at the start count texts.
                std::string line = at + wrong.why[0];
                for (size_t n = 1; n < wrong.why.size(); ++n) {
                    line += " " + wrong.why[n];
                }
                parts.notUsed.push_back(std::move(line));
                ++made.notUsed;
                made.changed += wrong.changed ? 1 : 0;
                made.otherValues += wrong.values ? 1 : 0;
            }
            const std::string its = t.common ? "common.txt" : "game.txt";
            if (given.ours[found->file].name != its) {
                parts.look.push_back(at + "it works here too, but belongs in " + its + ".");
            }
            if (wrong.why.empty()) {
                TellBoxes(given, at, found->text.text, &parts.look);
            }
            if (found->text.fingerprint == "-") {
                parts.look.push_back(at + "it has no fingerprint, so nobody can tell when its English changes. Write " +
                                     Fingerprint(t.english) + " instead of -.");
            }
        }
        Sheet(t.key, t.english, Fingerprint(t.english), found, wrong.why, t.common ? &made.common : &made.game);
        if (it != lines.end()) {
            lines.erase(it);
        }
    }
    // What is left has a key this version does not have.
    bool first[2] = {true, true};
    std::vector<std::pair<std::pair<size_t, int>, const Found *>> rest;
    for (const auto &[key, found] : lines) {
        rest.push_back({{found.file, found.line}, &found});
    }
    std::sort(rest.begin(), rest.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    for (const auto &[at, found] : rest) {
        parts.look.push_back(At(given.ours, found->file, found->line) + ", " + found->text.key + ": " + given.product + " " +
                             given.version + " has no text with this key.");
        const bool common = given.ours[found->file].name == "common.txt";
        std::string &sheet = common ? made.common : made.game;
        if (first[common]) {
            sheet += "# Texts that " + given.product + " " + given.version + " does not have:" + kEnd;
            first[common] = false;
        }
        sheet += LineOf(found->text.key, found->text);
    }
    Cuts(given, shown, &parts, &made);
    GameParts game;
    for (const GameLines &g : given.gameLines) {
        if (given.game) {
            GameFile(given, g, &made, &game);
        }
    }
    if (const std::vector<std::string> english = WithEnglish(given); given.game && !english.empty()) {
        r.insert(start, "In the language's folder, these files have the game's English in them: " + Listed(english) +
                            ". Do not give that to others. Before you do, put the files with the same names from the share folder in "
                            "their place, or take the lines that start with \"# English:\" out." +
                            (game.more.noLines > 0 ? " Put the lines that are not in the right form right first: the files in the share "
                                                     "folder do not have them."
                                                   : "") +
                            kEnd);
    }
    std::vector<std::string> files = GameFiles(given);
    if (!given.info.gameFilesOk) {
        files.insert(files.begin(), "None of them is used: " + given.info.gameFilesWhy + ".");
    }
    r += std::string(kEnd) + given.product + "'s own texts: " + std::to_string(given.texts.count) + ". In the language: " +
         std::to_string(made.shown) + ". Not used because something is wrong: " + std::to_string(made.notUsed) +
         ". Not translated: " + std::to_string(made.notTranslated) + ". Too wide: " + std::to_string(made.tooWide) + "." +
         (parts.noLines > 0 ? " Lines that are not in the right form: " + std::to_string(parts.noLines) + "." : std::string()) + kEnd;
    r += std::string("common.txt and game.txt beside this file have every text with its English, to go on with.") + kEnd;
    for (const OurFile &f : given.ours) {
        if (!f.there) {
            r += f.name + " is not in the language's folder." + kEnd;
        }
    }
    if (!made.gameSheets.empty()) {
        const int not_ = made.gameNotUsed, none = made.gameNotTranslated;
        std::vector<std::string> names;
        for (const GameSheet &s : made.gameSheets) {
            names.push_back(s.name);
        }
        r += std::string(kEnd) + "The game's own texts: " + std::to_string(made.gameShown + not_ + none) + ". In the language: " +
             std::to_string(made.gameShown) + ". Not used because something is wrong: " + std::to_string(not_) + ". Not translated: " +
             std::to_string(none) + "." +
             (game.more.noLines > 0 ? " Lines that are not in the right form: " + std::to_string(game.more.noLines) + "." : std::string()) +
             kEnd + "Beside this file are also " + Listed(names) + ", with the game's English above each text. Do not give these to others: " +
             "the English in them is the game's. The files with the same names in the share folder have your translations without it, " +
             "for a language you give to others." + kEnd;
    }
    for (const std::string &line : game.notWritten) {
        r += line + kEnd;
    }
    Part(&r, "Something is wrong: the English is shown", parts.notUsed);
    Part(&r, "Too wide: cut with \"...\"", parts.tooWide);
    Part(&r, "Worth a look", parts.look);
    Part(&r, "The game's own text files", files);
    Part(&r, "Not translated yet: the English is shown", parts.notTranslated);
    Part(&r, "The game's own texts: something is wrong, the English is shown", game.more.notUsed);
    Part(&r, "The game's own texts: worth a look", game.more.look);
    Part(&r, "The game's own texts: not translated yet, the English is shown", game.notTranslated, made.gameNotTranslated);
    return made;
}

} // namespace core::lang::check
