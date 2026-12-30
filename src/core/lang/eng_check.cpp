// See eng_check.h.
#include "core/lang/eng_check.h"

#include "core/lang/cjk/utf8.h"
#include "core/lang/print_code.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <string_view>

namespace core::lang {
namespace {

constexpr size_t kTitle = 16;
constexpr size_t kTextIndexEnd = kTextStrings; // lang_load: the strings start here
constexpr size_t kTextIndex = 0x1c;      // 1000 entries of (offset, count)
constexpr int kTextGroups = 1000;
constexpr size_t kMessagesIndexEnd = kMessageStrings;
constexpr size_t kMessagesIndex = 0x18; // 1000 entries of 80 bytes
constexpr int kMessages = 1000;
constexpr size_t kMessageSize = 80;
constexpr size_t kMessageOffsets[] = {0x44, 0x48, 0x4c}; // title, subtitle, body

uint32_t U32(const std::string &s, size_t at)
{
    uint32_t v = 0;
    std::memcpy(&v, s.data() + at, 4);
    return v;
}

Verdict Bad(const char *fmt, long a = 0, long b = 0, long c = 0)
{
    char text[200];
    std::snprintf(text, sizeof(text), fmt, a, b, c);
    return Verdict{false, text, {}};
}

// A 0 at or after offset, inside the strings that start at base.
bool Terminated(const std::string &file, size_t base, uint32_t offset)
{
    const size_t at = base + offset; // offset first: a sum past 32 bits would point into the file again
    return offset < file.size() && at < file.size() && std::memchr(file.data() + at, 0, file.size() - at) != nullptr;
}

// The strings of a group: count strings from offset, each ending with a 0 inside the file.
bool GroupFits(const std::string &file, uint32_t offset, uint32_t count)
{
    if (offset >= file.size()) { // the sum below cannot go past 32 bits
        return count == 0;
    }
    size_t at = kTextIndexEnd + offset;
    for (uint32_t i = 0; i < count; ++i) {
        if (at >= file.size()) {
            return false;
        }
        const void *end = std::memchr(file.data() + at, 0, file.size() - at);
        if (!end) {
            return false;
        }
        at = static_cast<const char *>(end) - file.data() + 1;
    }
    return true;
}

// The length of the text at *at without the control characters before it; *at goes on to the next one. As the game counts: a zero
// after a control character ends no text, also when a group starts at that zero.
size_t LengthAt(const std::string &file, size_t *at)
{
    const auto control = [&file](size_t i) { return static_cast<unsigned char>(file[i]) < 0x20; };
    size_t start = *at;
    while (start < file.size() && file[start] != '\0' && control(start)) {
        ++start;
    }
    size_t end = start;
    while (end < file.size() && !(file[end] == '\0' && (end == kTextIndexEnd || file[end - 1] == '\0' || !control(end - 1)))) {
        ++end;
    }
    *at = end + 1;
    return end - start;
}

// The text at *at as sprintf reads it: up to its first zero. *at goes on as with LengthAt.
std::string_view TextAt(const std::string &file, size_t *at)
{
    const size_t bytes = LengthAt(file, at);
    const std::string_view text = std::string_view(file).substr(std::min(*at - 1 - bytes, file.size()), bytes);
    return text.substr(0, text.find('\0'));
}

struct Values {
    std::string kinds; // what each code takes: s a text, S a wide one, f a fraction, d anything else (a number of 4 bytes)
    std::string codes; // as they are written, for the log
    bool loose = false; // a '%' that is no code
    bool wide = false;  // a code asks for more characters than kWidest
};
constexpr int kWidest = 20; // the game's buffers have no room for "%999d", and nobody checks

Values ValuesOf(std::string_view text)
{
    Values v;
    for (size_t at = text.find('%'); at != std::string_view::npos; at = text.find('%', at)) {
        const size_t n = PrintCode(text, at);
        const std::string_view code = text.substr(at, n);
        if (n == 0) {
            v.loose = true;
        }
        else if (code != "%%") {
            const char last = code.back();
            v.kinds += last == 's' && code.find('l') != std::string_view::npos ? 'S' : last == 's' || last == 'f' ? last : 'd';
            v.codes.append(v.codes.empty() ? "" : " ").append(code);
            int number = 0;
            for (const char c : code) {
                number = c >= '0' && c <= '9' ? std::min(number * 10 + (c - '0'), 1000) : 0;
                v.wide = v.wide || number > kWidest;
            }
        }
        at += std::max<size_t>(n, 1);
    }
    return v;
}

std::string Lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

} // namespace

Verdict CheckText(const std::string &lang, const std::string &english)
{
    if (english.size() <= kTextIndexEnd) {
        return Bad("the English file is too short (%ld bytes)", static_cast<long>(english.size()));
    }
    if (lang.size() <= kTextIndexEnd) {
        return Bad("too short (%ld bytes)", static_cast<long>(lang.size()));
    }
    if (std::memcmp(lang.data(), english.data(), kTitle) != 0) {
        return Bad("its title is not the English file's");
    }
    if (U32(lang, 16) != U32(english, 16) || U32(lang, 20) != U32(english, 20)) {
        return Bad("%ld groups and %ld strings, the English file has other counts", static_cast<long>(U32(lang, 16)),
                   static_cast<long>(U32(lang, 20)));
    }
    const uint32_t strings = static_cast<uint32_t>(lang.size() - kTextIndexEnd);
    for (int g = 0; g < kTextGroups; ++g) {
        const size_t at = kTextIndex + 8 * static_cast<size_t>(g);
        const uint32_t offset = U32(lang, at), count = U32(lang, at + 4);
        if (count != U32(english, at + 4)) {
            return Bad("group %ld has %ld strings, the English file %ld", g, static_cast<long>(count),
                       static_cast<long>(U32(english, at + 4)));
        }
        if (offset > strings) {
            return Bad("group %ld starts after the end of the file", g);
        }
        if (count != 0 && !GroupFits(lang, offset, count)) {
            return Bad("group %ld runs past the end of the file", g);
        }
    }
    return Verdict{true, {}, {}};
}

Verdict CheckCodes(const std::string &lang, const std::string &english)
{
    std::string first;
    int wrong = 0;
    for (int g = 0; g < kTextGroups; ++g) {
        const size_t entry = kTextIndex + 8 * static_cast<size_t>(g);
        size_t at = kTextIndexEnd + U32(lang, entry), there = kTextIndexEnd + U32(english, entry);
        for (uint32_t i = 0, count = U32(english, entry + 4); i < count; ++i) {
            const Values t = ValuesOf(TextAt(lang, &at)), e = ValuesOf(TextAt(english, &there));
            const bool loose = t.loose && !e.loose, wide = t.wide && !e.wide;
            if (e.kinds.empty() || (t.kinds == e.kinds && !loose && !wide)) {
                continue;
            }
            if (wrong++ == 0) {
                first = "the text " + std::to_string(g) + "." + std::to_string(i) + " has " +
                        (loose  ? "a % that is no code; a percent sign is %% in it"
                         : wide ? "a code with a number over " + std::to_string(kWidest)
                                : (t.codes.empty() ? "no codes" : t.codes) + ", the English text " + e.codes);
            }
        }
    }
    if (wrong == 0) {
        return Verdict{true, {}, {}};
    }
    return Verdict{false, first + (wrong > 1 ? " (and " + std::to_string(wrong - 1) + " more)" : ""), {}};
}

Verdict CheckRoom(const std::string &lang, const std::string &english, const text_room::Rooms &rooms, bool editor)
{
    std::vector<text_room::Text> texts;
    for (int g = 0; g < kTextGroups; ++g) {
        const size_t entry = kTextIndex + 8 * static_cast<size_t>(g);
        size_t at = kTextIndexEnd + U32(lang, entry), there = kTextIndexEnd + U32(english, entry);
        for (uint32_t i = 0, count = U32(english, entry + 4); i < count; ++i) {
            const size_t bytes = LengthAt(lang, &at), was = LengthAt(english, &there);
            texts.push_back(text_room::Text{g, static_cast<int>(i), was, bytes});
        }
    }
    const std::vector<text_room::TooLong> tooLong = text_room::Check(rooms, texts, editor);
    if (tooLong.empty()) {
        return Verdict{true, {}, {}};
    }
    const std::string more = tooLong.size() > 1 ? " (and " + std::to_string(tooLong.size() - 1) + " more)" : "";
    return Verdict{false, "the text " + text_room::Tell(texts[tooLong[0].text], tooLong[0]) + more, {}};
}

Verdict CheckMessages(const std::string &lang, const std::string &english)
{
    if (english.size() <= kMessagesIndexEnd) {
        return Bad("the English file is too short (%ld bytes)", static_cast<long>(english.size()));
    }
    if (lang.size() <= kMessagesIndexEnd) {
        return Bad("too short (%ld bytes)", static_cast<long>(lang.size()));
    }
    if (std::memcmp(lang.data(), english.data(), kTitle) != 0) {
        return Bad("its title is not the English file's");
    }
    if (U32(lang, 16) != U32(english, 16) || U32(lang, 20) != U32(english, 20)) {
        return Bad("its counts (%ld, %ld) are not the English file's", static_cast<long>(U32(lang, 16)),
                   static_cast<long>(U32(lang, 20)));
    }
    for (int m = 0; m < kMessages; ++m) {
        for (size_t field : kMessageOffsets) {
            const uint32_t offset = U32(lang, kMessagesIndex + kMessageSize * static_cast<size_t>(m) + field);
            if (offset != 0 && !Terminated(lang, kMessagesIndexEnd, offset)) {
                return Bad("message %ld points past the end of the file", m);
            }
        }
    }
    return Verdict{true, {}, {}};
}

Verdict CheckTitles(const std::string &lang, const std::string &english, const text_room::Rooms &rooms)
{
    const auto length = [](const std::string &file, int m) {
        const uint32_t offset = U32(file, kMessagesIndex + kMessageSize * static_cast<size_t>(m) + kMessageOffsets[0]);
        return offset < file.size() - kMessagesIndexEnd ? std::strlen(file.c_str() + kMessagesIndexEnd + offset) : 0; // 0: the first text
    };
    for (int m = 0; m < kMessages; ++m) {
        const size_t bytes = length(lang, m);
        if (const size_t most = text_room::TitleTooLong(rooms, m, length(english, m), bytes)) {
            return Verdict{false,
                           "the title of message " + std::to_string(m) + " has " + std::to_string(bytes) + " bytes, the game has room for " +
                               std::to_string(most),
                           {}};
        }
    }
    return Verdict{true, {}, {}};
}

namespace {

bool Blank(char c)
{
    return static_cast<unsigned char>(c) <= 0x20;
}

// The next word's start, past blanks and comments (text.size(): none).
size_t NextWord(const std::string &text, size_t at)
{
    while (at < text.size()) {
        if (text[at] == ';') {
            while (at < text.size() && text[at] != '\r' && text[at] != '\n') {
                ++at;
            }
        }
        else if (Blank(text[at])) {
            ++at;
        }
        else {
            break;
        }
    }
    return at;
}

size_t WordEnd(const std::string &text, size_t at)
{
    while (at < text.size() && !Blank(text[at])) {
        ++at;
    }
    return at;
}

long LineOf(const std::string &text, size_t at)
{
    return 1 + static_cast<long>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(at), '\n'));
}

} // namespace

std::vector<KeyedSentence> KeyedSentences(const std::string &english)
{
    std::vector<KeyedSentence> out;
    for (size_t at = NextWord(english, 0); at < english.size();) {
        const size_t end = WordEnd(english, at), next = NextWord(english, end);
        if (english[at] != '"' && next < english.size() && english[next] == '"') {
            const size_t close = std::min(english.find('"', next + 1), english.size());
            out.push_back(KeyedSentence{english.substr(at, end - at), english.substr(next + 1, close - next - 1)});
            at = NextWord(english, close + 1);
        }
        else {
            at = next;
        }
    }
    return out;
}

std::vector<std::string> KeyedNames(const std::string &english)
{
    std::vector<std::string> names;
    for (const KeyedSentence &k : KeyedSentences(english)) {
        names.push_back(Lower(k.name));
    }
    return names;
}

Verdict CheckKeyed(const std::string &lang, const std::string &english)
{
    const std::vector<std::string> want = KeyedNames(english);
    if (want.empty()) {
        return Bad("the English file has no names");
    }
    const std::set<std::string> names(want.begin(), want.end());
    std::set<std::string> have;
    for (size_t at = NextWord(lang, 0); at < lang.size();) {
        const size_t end = WordEnd(lang, at);
        std::string word = Lower(lang.substr(at, end - at));
        const size_t next = NextWord(lang, end);
        if (!names.count(word)) {
            at = next;
            continue;
        }
        if (next < lang.size() && lang[next] != '"') {
            return Bad("line %ld: no sentence after a name; the game would read none of the file", LineOf(lang, at));
        }
        if (next == lang.size()) {
            break; // the last name without a sentence: only that one is missing
        }
        const size_t close = lang.find('"', next + 1);
        if (close == std::string::npos) {
            return Bad("line %ld: a sentence without its closing \"", LineOf(lang, next));
        }
        if (lang.find('\\', next) < close) {
            return Bad("line %ld: a sentence with a \\ in it", LineOf(lang, next));
        }
        have.insert(std::move(word));
        at = NextWord(lang, close + 1);
    }
    if (have.empty()) {
        return Bad("it has none of the English file's names");
    }
    Verdict v{true, {}, {}};
    for (const std::string &name : want) {
        if (!have.count(name)) {
            v.missing.push_back(name);
        }
    }
    return v;
}

Verdict CheckUtf8(const std::string &lang, unsigned from, Verdict ok)
{
    for (size_t at = from; at < lang.size();) {
        const cjk::Decoded d = cjk::Decode(lang, at);
        if (d.character == cjk::kBadByte || d.character == cjk::kCutOff) {
            return Bad("not UTF-8 (byte %ld)", static_cast<long>(at));
        }
        at += static_cast<size_t>(d.bytes);
    }
    return ok;
}

} // namespace core::lang
