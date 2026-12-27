// A file name offered for a city: see plain_name.h.
#include "core/save/plain_name.h"

#include "core/lang/cjk/utf8.h"
#include "core/lang/convert.h"

#include <cstddef>

namespace core::save::plain_name {
namespace {

// Windows-1252 from 0x80; nullptr: nothing English stands for it. The quotes and dashes are the plain ones.
constexpr const char *kWestern[128] = {
    nullptr, nullptr, ",", nullptr, ",", nullptr, nullptr, nullptr, nullptr, nullptr, "S", nullptr, "OE", nullptr, "Z", nullptr,
    nullptr, "'", "'", "'", "'", nullptr, "-", "-", nullptr, nullptr, "s", nullptr, "oe", nullptr, "z", "Y",
    " ", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, "-", nullptr, nullptr,
    nullptr, nullptr, nullptr, nullptr, "'", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
    "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",
    "D", "N", "O", "O", "O", "O", "O", nullptr, "O", "U", "U", "U", "U", "Y", "Th", "ss",
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o", nullptr, "o", "u", "u", "u", "u", "y", "th", "y",
};

struct Letter {
    unsigned char byte;
    const char *plain;
    bool only; // a letter there and none in Windows-1252: a name with it is in Windows-1250
};

// The Polish letters of Windows-1250 (the same 18 bytes the game's font table has for them).
constexpr Letter kPolish[] = {
    {0xb9, "a", true},  {0xa5, "A", true},  {0xea, "e", false}, {0xca, "E", false}, {0xe6, "c", false}, {0xc6, "C", false},
    {0xf1, "n", false}, {0xd1, "N", false}, {0xb3, "l", true},  {0xa3, "L", true},  {0xf3, "o", false}, {0xd3, "O", false},
    {0x9f, "z", true},  {0x8f, "Z", true},  {0xbf, "z", true},  {0xaf, "Z", true},  {0x9c, "s", false}, {0x8c, "S", false},
};

const Letter *Polish(unsigned char byte)
{
    for (const Letter &l : kPolish) {
        if (l.byte == byte) {
            return &l;
        }
    }
    return nullptr;
}

bool EnglishLetter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

// The Polish letters Windows-1252 has not.
char PolishPlain(char32_t c)
{
    constexpr char32_t kLetters[] = {0x105, 0x104, 0x107, 0x106, 0x119, 0x118, 0x142, 0x141, 0x144,
                                     0x143, 0x15b, 0x15a, 0x17a, 0x179, 0x17c, 0x17b};
    constexpr char kPlain[] = "aAcCeElLnNsSzZzZ";
    for (size_t i = 0; i < sizeof(kPlain) - 1; ++i) {
        if (kLetters[i] == c) {
            return kPlain[i];
        }
    }
    return 0;
}

// The name one byte a character: UTF-8 is taken apart first. False: a character Windows-1252 has not, nor Polish.
bool Western(const std::string &name, std::string *out)
{
    using core::lang::cjk::Kind;
    const Kind kind = core::lang::cjk::Classify(name);
    if (kind == Kind::Plain || kind == Kind::OneByte) {
        *out = name;
        return true;
    }
    out->clear();
    for (size_t at = 0; at < name.size();) {
        const core::lang::cjk::Decoded d = core::lang::cjk::Decode(name, at);
        const char polish = PolishPlain(d.character);
        const int byte = polish ? polish : core::lang::GameByte(d.character);
        if (byte < 0) {
            return false;
        }
        *out += static_cast<char>(byte);
        at += static_cast<size_t>(d.bytes);
    }
    return true;
}

} // namespace

std::string Plain(const std::string &name)
{
    if (name.empty()) {
        return name;
    }
    std::string bytes;
    if (!Western(name, &bytes)) {
        return kCity;
    }
    bool polish = false;
    for (const char ch : bytes) {
        const Letter *l = Polish(static_cast<unsigned char>(ch));
        polish = polish || (l && l->only);
    }
    std::string out;
    int marked = 0; // letters beyond ASCII in a row
    bool letters = false, digits = false;
    for (const char ch : bytes) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c < 0x80) {
            marked = 0;
            letters = letters || EnglishLetter(ch);
            digits = digits || (ch >= '0' && ch <= '9');
            out += ch;
            continue;
        }
        const Letter *l = polish ? Polish(c) : nullptr;
        const char *plain = l ? l->plain : kWestern[c - 0x80];
        // The bytes of Chinese, Japanese or Korean are letters of Windows-1252 too: often more of them in a row than any
        // name has, or a capital in the middle of a word. (Not always: one such letter can still pass for "As".)
        const bool small = !out.empty() && out.back() >= 'a' && out.back() <= 'z';
        if (!plain || ++marked > 2 || (small && plain[0] >= 'A' && plain[0] <= 'Z')) {
            return kCity;
        }
        out += plain;
    }
    // Without one English letter of its own beside them, such letters are more likely one of those.
    const bool beyond = out != bytes;
    return letters || (digits && !beyond) ? out : kCity;
}

} // namespace core::save::plain_name
