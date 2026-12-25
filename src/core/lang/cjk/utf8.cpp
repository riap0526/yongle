// See utf8.h.
#include "core/lang/cjk/utf8.h"

namespace core::lang::cjk {

Decoded Decode(std::string_view text, size_t at)
{
    const auto byte = [&](size_t i) { return static_cast<unsigned char>(text[i]); };
    const unsigned first = byte(at);
    if (first < 0x80) {
        return {first, 1};
    }
    int bytes = 0;
    char32_t c = 0;
    // The range of the second byte keeps out the forms that are longer than needed, the surrogates and what is
    // above U+10FFFF.
    unsigned low = 0x80, high = 0xBF;
    if (first >= 0xC2 && first <= 0xDF) {
        bytes = 2;
        c = first & 0x1F;
    }
    else if (first >= 0xE0 && first <= 0xEF) {
        bytes = 3;
        c = first & 0x0F;
        low = first == 0xE0 ? 0xA0 : 0x80;
        high = first == 0xED ? 0x9F : 0xBF;
    }
    else if (first >= 0xF0 && first <= 0xF4) {
        bytes = 4;
        c = first & 0x07;
        low = first == 0xF0 ? 0x90 : 0x80;
        high = first == 0xF4 ? 0x8F : 0xBF;
    }
    else {
        return {kBadByte, 1};
    }
    for (int i = 1; i < bytes; ++i) {
        if (at + i >= text.size()) {
            return {kCutOff, i};
        }
        const unsigned b = byte(at + i);
        if (b < low || b > high) {
            return {kBadByte, 1};
        }
        c = (c << 6) | (b & 0x3F);
        low = 0x80;
        high = 0xBF;
    }
    return {c, bytes};
}

bool InWindows1252(char32_t c)
{
    if (c < 0x80 || (c >= 0xA0 && c <= 0xFF)) {
        return true;
    }
    switch (c) {
    case 0x20AC: case 0x201A: case 0x0192: case 0x201E: case 0x2026: case 0x2020: case 0x2021: case 0x02C6:
    case 0x2030: case 0x0160: case 0x2039: case 0x0152: case 0x017D: case 0x2018: case 0x2019: case 0x201C:
    case 0x201D: case 0x2022: case 0x2013: case 0x2014: case 0x02DC: case 0x2122: case 0x0161: case 0x203A:
    case 0x0153: case 0x017E: case 0x0178:
        return true;
    default:
        return false;
    }
}

Kind Classify(std::string_view text)
{
    bool any = false, needs = false;
    for (size_t at = 0; at < text.size();) {
        const Decoded d = Decode(text, at);
        if (d.character == kBadByte || (d.character == kCutOff && !any)) {
            return Kind::OneByte;
        }
        if (d.character != kCutOff && d.character >= 0x80) {
            any = true;
            needs = needs || !InWindows1252(d.character);
        }
        at += d.bytes;
    }
    return needs ? Kind::NeedsFont : any ? Kind::Latin : Kind::Plain;
}

size_t CutAt(std::string_view text, size_t maxBytes)
{
    if (Classify(text) == Kind::OneByte) {
        return text.size() < maxBytes ? text.size() : maxBytes;
    }
    size_t at = 0;
    while (at < text.size()) {
        const Decoded d = Decode(text, at);
        if (d.character == kCutOff || at + d.bytes > maxBytes) {
            break;
        }
        at += d.bytes;
    }
    return at;
}

} // namespace core::lang::cjk
