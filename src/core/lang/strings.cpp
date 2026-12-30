// See strings.h.
#include "core/lang/strings.h"

#include "core/lang/cjk/utf8.h"
#include "core/lang/convert.h"
#include "core/log.h"
#include "core/platform/sha256.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <set>

namespace core::lang {
namespace {

struct Entry {
    std::string text, fingerprint;
    // 0: not asked for yet, 1: used, -1: the English. The English is only known when a text is first asked for, so what
    // depends on it is judged then; every thread comes to the same answer.
    mutable std::atomic<int> verdict{0};
    mutable std::atomic<const char *> english{nullptr}; // once it is used
};
using Texts = std::map<std::string, Entry, std::less<>>;

} // namespace

// One loaded language: what was judged and logged goes with it when another is loaded.
struct Table {
    Texts texts;
    mutable std::atomic<int> logged{0};
};

namespace {

// Never freed: texts of an earlier table may still be on a screen or in another thread's hands.
std::atomic<const Table *> g_table{nullptr};
constexpr size_t kCutsLogged = 100;

// The {values} of a text, sorted, and each brace that belongs to none.
std::vector<std::string> Values(std::string_view text)
{
    std::vector<std::string> out;
    for (size_t at = 0; at < text.size();) {
        const size_t n = ValueAt(text, at);
        if (n > 0) {
            out.emplace_back(text.substr(at, n));
            at += n;
            continue;
        }
        if (text[at] == '{' || text[at] == '}') {
            out.emplace_back(1, text[at]);
        }
        ++at;
    }
    std::sort(out.begin(), out.end());
    return out;
}

// Why a translation does not fit its English (nullptr: it does).
const char *Misfit(const Entry &e, const char *english)
{
    if (e.fingerprint != "-" && e.fingerprint != Fingerprint(english)) {
        return "it was made from another English text";
    }
    if (Values(e.text) != Values(english)) {
        return "its {values} are not the English text's";
    }
    return nullptr;
}

void LogMisfit(const Table &table, const char *key, const char *why)
{
    constexpr int kLines = 20;
    const int n = table.logged.fetch_add(1);
    if (n < kLines) {
        core_log("language: %s: the English text is shown (%s)", key, why);
    }
    else if (n == kLines) {
        core_log("language: other texts whose translation does not fit are not logged any more");
    }
}

const char *Translation(const Str &s)
{
    const Table *table = g_table.load(std::memory_order_acquire);
    if (!table || !s.key || !s.english) {
        return s.english;
    }
    const auto it = table->texts.find(std::string_view(s.key));
    if (it == table->texts.end()) {
        return s.english;
    }
    const Entry &e = it->second;
    int verdict = e.verdict.load(std::memory_order_acquire);
    if (verdict == 0) {
        const char *why = Misfit(e, s.english);
        verdict = why ? -1 : 1;
        if (!why) {
            e.english.store(s.english);
        }
        int before = 0;
        if (e.verdict.compare_exchange_strong(before, verdict) && why) {
            LogMisfit(*table, s.key, why);
        }
    }
    return verdict > 0 ? e.text.c_str() : s.english;
}

std::atomic<int> g_longer{0};

bool AsciiLetter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

// english with every line longer (UsePretended); "" when it has no letter outside its {values}.
std::string Pretended(std::string_view english, int longer)
{
    std::string out = "\xc2\xbf";
    int characters = 0;
    bool letters = false;
    const auto lengthen = [&] {
        const int more = (characters * longer + 99) / 100;
        for (int i = 0; i < more; ++i) {
            out += i % 8 == 0 ? ' ' : i % 2 == 0 ? 'n' : 'e'; // short words: they can go on another line
        }
        characters = 0;
    };
    for (size_t at = 0; at < english.size();) {
        if (const size_t value = ValueAt(english, at)) {
            out.append(english, at, value);
            at += value;
            characters += 3; // about a number's
            continue;
        }
        const char c = english[at++];
        if (c == '\n') {
            lengthen();
        }
        else if ((static_cast<unsigned char>(c) & 0xc0) != 0x80) {
            ++characters;
        }
        letters = letters || AsciiLetter(c);
        out += c;
    }
    lengthen();
    return letters ? out + "\xc2\xa1" : std::string();
}

// The same text the same pointer, as a translation's; kept until the program ends.
const char *Pretend(const Str &s)
{
    static std::mutex lock;
    static std::map<std::string, std::string> &made = *new std::map<std::string, std::string>;
    if (!s.english) {
        return s.english;
    }
    const int longer = g_longer.load();
    const std::lock_guard<std::mutex> hold(lock);
    std::string &text = made[std::to_string(longer) + " " + s.english];
    if (text.empty()) {
        text = Pretended(s.english, longer);
        if (text.empty()) {
            text = s.english;
        }
    }
    return text.c_str();
}

bool Space(char c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

bool OneWord(std::string_view s)
{
    return !s.empty() && std::none_of(s.begin(), s.end(), Space);
}

bool AllUtf8(std::string_view text)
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

// What became of a file's lines, for one line in the log.
struct Count {
    int used = 0, refused = 0;
    std::string first; // the first refused one and why

    void Refuse(int line, const std::string &key, const std::string &why)
    {
        if (refused++ == 0) {
            first = "line " + std::to_string(line) + (key.empty() ? "" : ", " + key) + ": " + why;
        }
    }
};

// Why a line's translation cannot be used whatever its English is ("": it can). text: may change (Showable).
std::string Unusable(std::string *text, const unsigned char *letters, bool ownFont)
{
    if (text->empty()) {
        return "no translation";
    }
    if (text->size() > kLongest) {
        return "too long";
    }
    if (!AllUtf8(*text)) {
        return "not UTF-8";
    }
    char32_t missing = 0;
    if (!(ownFont && cjk::Classify(*text) == cjk::Kind::NeedsFont) && !Showable(text, letters, &missing)) {
        char code[16];
        std::snprintf(code, sizeof(code), "U+%04lX", static_cast<unsigned long>(missing));
        return std::string("the game's fonts do not have ") + code;
    }
    return {};
}

void Read(const StringFile &file, const unsigned char *letters, bool ownFont, Texts *table)
{
    std::string_view rest = file.text;
    if (rest.substr(0, 3) == "\xEF\xBB\xBF") {
        rest.remove_prefix(3);
    }
    Count count;
    for (int number = 1; !rest.empty(); ++number) {
        const size_t end = rest.find('\n');
        std::string_view line = rest.substr(0, end);
        rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        Line l;
        switch (ReadLine(line, &l)) {
        case LineKind::Skipped: continue;
        case LineKind::NotUnderstood:
            count.Refuse(number, {}, "not \"<key> <fingerprint> [r] = <translation>\"");
            continue;
        case LineKind::Text: break;
        }
        // The key's later line counts, also when it cannot be used.
        table->erase(l.key);
        const std::string why = Unusable(&l.text, letters, ownFont);
        if (!why.empty()) {
            count.Refuse(number, l.key, why);
            continue;
        }
        Entry &e = (*table)[l.key];
        e.text = std::move(l.text);
        e.fingerprint = std::move(l.fingerprint);
        ++count.used;
    }
    if (count.refused > 0) {
        core_log("language: %s: %d texts; %d more not used (%s)", file.name.c_str(), count.used, count.refused,
                 count.first.c_str());
    }
    else {
        core_log("language: %s: %d texts", file.name.c_str(), count.used);
    }
}

} // namespace

std::string Fingerprint(std::string_view english)
{
    char hex[65];
    core::sha256::Of(english.data(), english.size(), hex);
    return std::string(hex, 8);
}

LineKind ReadLine(std::string_view line, Line *out)
{
    size_t start = 0;
    while (start < line.size() && Space(line[start])) {
        ++start;
    }
    if (start == line.size() || line[start] == '#') {
        return LineKind::Skipped;
    }
    const size_t keyEnd = line.find(' ');
    const size_t printEnd = keyEnd == std::string_view::npos ? keyEnd : line.find(' ', keyEnd + 1);
    if (printEnd == std::string_view::npos) {
        return LineKind::NotUnderstood;
    }
    const std::string_view key = line.substr(0, keyEnd), print = line.substr(keyEnd + 1, printEnd - keyEnd - 1);
    std::string_view rest = line.substr(printEnd);
    // Editors take the blank at the end of a line without a translation away.
    const bool readOver = rest.substr(0, 5) == " r = " || rest == " r =";
    if (!OneWord(key) || !OneWord(print) || (!readOver && rest.substr(0, 3) != " = " && rest != " =")) {
        return LineKind::NotUnderstood;
    }
    rest.remove_prefix(std::min<size_t>(readOver ? 5 : 3, rest.size()));
    out->key = key;
    out->fingerprint = print;
    out->readOver = readOver;
    out->text.clear();
    for (size_t i = 0; i < rest.size(); ++i) {
        const char next = rest[i] == '\\' && i + 1 < rest.size() ? rest[i + 1] : '\0';
        if (next == 'n' || next == '\\' || next == 's') {
            out->text += next == 'n' ? '\n' : next == 's' ? ' ' : '\\';
            ++i;
        }
        else {
            out->text += rest[i];
        }
    }
    return LineKind::Text;
}

bool Showable(std::string *text, const unsigned char *letters, char32_t *missing)
{
    constexpr char32_t kNoBreakSpace = 0xA0;
    std::string out;
    for (size_t at = 0; at < text->size();) {
        const size_t value = ValueAt(*text, at);
        if (value > 0) {
            out.append(*text, at, value);
            at += value;
            continue;
        }
        const cjk::Decoded d = cjk::Decode(*text, at);
        const int byte = GameByte(d.character);
        const bool has = d.character == ' ' || d.character == '\n' ||
                         (byte >= 0x20 && cjk::InWindows1252(d.character) && (!letters || letters[byte - 0x20] != 0));
        if (!has && d.character != kNoBreakSpace) {
            *missing = d.character;
            return false;
        }
        if (has) {
            out.append(*text, at, static_cast<size_t>(d.bytes));
        }
        else {
            out += ' ';
        }
        at += static_cast<size_t>(d.bytes);
    }
    *text = std::move(out);
    return true;
}

const Table *ReadStrings(const std::vector<StringFile> &files, const unsigned char *letters, bool ownFont)
{
    Table *table = new Table;
    for (const StringFile &file : files) {
        Read(file, letters, ownFont, &table->texts);
    }
    return table;
}

int Count(const Table *table)
{
    return table ? static_cast<int>(table->texts.size()) : 0;
}

void UseTable(const Table *table)
{
    if (table) {
        g_table.store(table, std::memory_order_release);
    }
    g_lookup.store(table ? &Translation : nullptr, std::memory_order_release);
    g_changes.fetch_add(1, std::memory_order_release);
}

void UseStrings(const std::vector<StringFile> &files, const unsigned char *letters)
{
    UseTable(ReadStrings(files, letters));
}

void UseEnglish()
{
    UseTable(nullptr);
}

void NoteCut(std::string_view text, int width)
{
    static std::mutex s_mutex;
    static std::set<std::string, std::less<>> s_noted;
    static const Table *s_of = nullptr;
    const Table *table = g_lookup.load() == &Translation ? g_table.load() : nullptr;
    const std::lock_guard<std::mutex> lock(s_mutex);
    if (table != s_of) {
        s_noted.clear();
        s_of = table;
    }
    if (!table || s_noted.size() >= kCutsLogged || s_noted.count(text)) {
        return;
    }
    s_noted.emplace(text);
    const std::string s(text);
    core_log("language: too wide for its place (%d pixels), cut: %s%s", width, s.c_str(),
             s_noted.size() == kCutsLogged ? " (the last one logged)" : "");
}

const char *EnglishOf(std::string_view shown)
{
    const Table *table = g_table.load(std::memory_order_acquire);
    if (table) {
        for (const auto &[key, e] : table->texts) {
            if (e.english.load() && e.text == shown) {
                return e.english.load();
            }
        }
    }
    return nullptr;
}

void UsePretended(int longer)
{
    g_longer.store(std::clamp(longer, 0, 200));
    g_lookup.store(&Pretend, std::memory_order_release);
}

} // namespace core::lang
