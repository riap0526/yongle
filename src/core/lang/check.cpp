// See check.h.
#include "core/lang/check.h"

#include "core/lang/cjk/utf8.h"
#include "core/settings/ini_text.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>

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

// The characters the fonts do not have, each once: "ő (U+0151)".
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
            char code[24];
            std::snprintf(code, sizeof(code), " (U+%04lX)", static_cast<unsigned long>(d.character));
            const std::string item = letter + code;
            if (std::find(out.begin(), out.end(), item) == out.end()) {
                out.push_back(item);
            }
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

std::string At(const Given &given, size_t file, int line)
{
    return given.ours[file].name + ", line " + std::to_string(line);
}

// What the report says, part by part.
struct Parts {
    std::vector<std::string> notUsed, notTranslated, tooWide, look;
    int noLines = 0; // of notUsed: lines that are none, so no text of ours
};

void Read(const Given &given, std::map<std::string, Found> *lines, Parts *parts)
{
    for (size_t f = 0; f < given.ours.size(); ++f) {
        std::string_view rest = given.ours[f].text;
        if (rest.substr(0, 3) == "\xEF\xBB\xBF") {
            rest.remove_prefix(3);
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
                parts->notUsed.push_back(At(given, f, number) +
                                         ": this line is not in the form \"key fingerprint = translation\".");
                break;
            case LineKind::Text: {
                const auto before = lines->find(found.text.key);
                if (before != lines->end()) {
                    parts->look.push_back(At(given, before->second.file, before->second.line) + ", " + found.text.key +
                                          ": not read, because the same key comes again in " + At(given, f, number) + ".");
                }
                (*lines)[found.text.key] = found;
                break;
            }
            }
        }
    }
}

// What is wrong with a translation, each a sentence; empty: it is shown.
struct Wrong {
    std::vector<std::string> why;
    bool changed = false, values = false;
};

Wrong Judge(const Line &line, const char *english, bool (*showable)(std::string *))
{
    Wrong w;
    if (line.text.size() > kLongest) {
        w.why.push_back("The translation is too long (" + std::to_string(line.text.size()) + " bytes; the most is " +
                        std::to_string(kLongest) + ").");
    }
    if (!AllUtf8(line.text)) {
        w.why.push_back("The line is not in UTF-8. Save the file as UTF-8.");
    }
    else {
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

std::string Head(const Given &given, bool common)
{
    std::string s;
    const auto line = [&s](const std::string &text) { s += "# " + text + kEnd; };
    line(std::string(common ? "common.txt" : "game.txt") + " of the language " + given.folder + ", with the English above each text.");
    line("Written by " + given.product + " " + given.version + " because pack.ini has \"check = on\".");
    line("To go on translating: edit a copy of this file and put it in place of the language's own.");
    line("Do not put the check folder itself in a language you give to others.");
    s += kEnd;
    return s;
}

// One text of a file to go on with.
void Sheet(const OurText &t, const Found *found, const Wrong &wrong, std::string *out)
{
    std::string &s = *out;
    s += std::string("# English: ") + Escaped(t.english) + kEnd;
    for (const std::string &why : wrong.why) {
        s += "# " + why + kEnd;
    }
    s += std::string(t.key) + " " + (found ? found->text.fingerprint : Fingerprint(t.english)) +
         (found && found->text.readOver ? " r" : "") + " = " + (found ? Escaped(found->text.text) : std::string()) + kEnd + kEnd;
}

void Part(std::string *report, const char *title, const std::vector<std::string> &lines)
{
    if (lines.empty()) {
        return;
    }
    *report += std::string(kEnd) + title + " (" + std::to_string(lines.size()) + ")" + kEnd;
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
                                           : "the texts in " + f.lines + " are used (ddraw_proxy.log says how many)."));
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
    std::map<std::string, Found> lines;
    Read(given, &lines, &parts);
    std::vector<Shown> shown;
    made.common = Head(given, true);
    made.game = Head(given, false);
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
            wrong = Judge(found->text, t.english, given.showable);
            const std::string at = At(given, found->file, found->line) + ", " + t.key + ": ";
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
            if (found->text.fingerprint == "-") {
                parts.look.push_back(at + "it has no fingerprint, so nobody can tell when its English changes. Write " +
                                     Fingerprint(t.english) + " instead of -.");
            }
        }
        Sheet(t, found, wrong, t.common ? &made.common : &made.game);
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
        parts.look.push_back(At(given, found->file, found->line) + ", " + found->text.key + ": " + given.product + " " +
                             given.version + " has no text with this key.");
        const bool common = given.ours[found->file].name == "common.txt";
        std::string &sheet = common ? made.common : made.game;
        if (first[common]) {
            sheet += "# Texts that " + given.product + " " + given.version + " does not have:" + kEnd;
            first[common] = false;
        }
        sheet += found->text.key + " " + found->text.fingerprint + (found->text.readOver ? " r" : "") + " = " +
                 Escaped(found->text.text) + kEnd;
    }
    Cuts(given, shown, &parts, &made);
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
    Part(&r, "Something is wrong: the English is shown", parts.notUsed);
    Part(&r, "Too wide: cut with \"...\"", parts.tooWide);
    Part(&r, "Worth a look", parts.look);
    Part(&r, "The game's own text files", files);
    Part(&r, "Not translated yet: the English is shown", parts.notTranslated);
    return made;
}

} // namespace core::lang::check
