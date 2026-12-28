// See eng_check.h.
#include "core/lang/eng_check.h"

#include "core/lang/cjk/utf8.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>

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

std::vector<std::string> KeyedNames(const std::string &english)
{
    std::vector<std::string> names;
    for (size_t at = NextWord(english, 0); at < english.size();) {
        const size_t end = WordEnd(english, at), next = NextWord(english, end);
        if (english[at] != '"' && next < english.size() && english[next] == '"') {
            names.push_back(Lower(english.substr(at, end - at)));
            const size_t close = english.find('"', next + 1);
            at = close == std::string::npos ? english.size() : NextWord(english, close + 1);
        }
        else {
            at = next;
        }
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
