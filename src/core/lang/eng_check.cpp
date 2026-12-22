// See eng_check.h.
#include "core/lang/eng_check.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>

namespace core::lang {
namespace {

constexpr size_t kTitle = 16;
constexpr size_t kTextIndexEnd = 0x1f5c; // lang_load: the strings start here
constexpr size_t kTextIndex = 0x1c;      // 1000 entries of (offset, count)
constexpr int kTextGroups = 1000;
constexpr size_t kMessagesIndexEnd = 0x13898;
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
    return Verdict{false, text};
}

// A 0 at or after offset, inside the strings that start at base.
bool Terminated(const std::string &file, size_t base, uint32_t offset)
{
    const size_t at = base + offset;
    return at < file.size() && std::memchr(file.data() + at, 0, file.size() - at) != nullptr;
}

// The strings of a group: count strings from offset, each ending with a 0 inside the file.
bool GroupFits(const std::string &file, uint32_t offset, uint32_t count)
{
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
    return Verdict{true, {}};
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
    return Verdict{true, {}};
}

std::vector<std::string> KeyedNames(const std::string &text)
{
    std::vector<std::string> names;
    size_t i = 0;
    const size_t n = text.size();
    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c <= 0x20) {
            ++i;
        }
        else if (c == ';') {
            while (i < n && text[i] != '\n') {
                ++i;
            }
        }
        else if (c == '"') {
            ++i;
            while (i < n && text[i] != '"') {
                ++i;
            }
            ++i;
        }
        else {
            const size_t start = i;
            while (i < n && static_cast<unsigned char>(text[i]) > 0x20 && text[i] != '"' && text[i] != ';') {
                ++i;
            }
            names.push_back(text.substr(start, i - start));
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
    std::set<std::string> have;
    for (const std::string &name : KeyedNames(lang)) {
        have.insert(Lower(name));
    }
    long missing = 0;
    const std::string *first = nullptr;
    for (const std::string &name : want) {
        if (!have.count(Lower(name))) {
            if (!first) {
                first = &name;
            }
            ++missing;
        }
    }
    if (missing) {
        Verdict v = Bad("%ld names of the English file are missing, the first: ", missing);
        v.why += first->size() > 60 ? first->substr(0, 60) : *first;
        return v;
    }
    return Verdict{true, {}};
}

} // namespace core::lang
