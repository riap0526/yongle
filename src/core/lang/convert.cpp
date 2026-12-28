// See convert.h.
#include "core/lang/convert.h"

#include "core/lang/cjk/font_set.h"
#include "core/lang/cjk/utf8.h"

#include <map>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace core::lang {
namespace {

// Windows-1252's 0x80 .. 0x9f; the undefined ones (0x81, 0x8d, 0x8f, 0x90, 0x9d) as their own number.
constexpr char16_t kHigh[32] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
};

} // namespace

std::string FromGame(std::string_view game)
{
    std::string out;
    out.reserve(game.size());
    for (const char ch : game) {
        const unsigned char byte = static_cast<unsigned char>(ch);
        const unsigned c = byte >= 0x80 && byte < 0xA0 ? kHigh[byte - 0x80] : byte;
        if (c < 0x80) {
            out += static_cast<char>(c);
        }
        else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
        else {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

std::string FromGameFile(std::string_view text)
{
    return cjk::LanguageHasFonts() && cjk::Classify(text) != cjk::Kind::OneByte ? std::string(text) : FromGame(text);
}

int GameByte(char32_t character)
{
    if (character < 0x80 || (character >= 0xA0 && character <= 0xFF)) {
        return static_cast<int>(character);
    }
    for (int i = 0; i < 32; ++i) {
        if (static_cast<char32_t>(kHigh[i]) == character) {
            return 0x80 + i;
        }
    }
    return -1;
}

std::string GameBytes(std::string_view text)
{
    std::string bytes;
    for (size_t at = 0; at < text.size();) {
        const cjk::Decoded d = cjk::Decode(text, at);
        if (d.character != cjk::kCutOff && d.character != cjk::kOwnFontMark) {
            const int byte = GameByte(d.character);
            bytes += byte < 0 ? '?' : static_cast<char>(byte);
        }
        at += static_cast<size_t>(d.bytes);
    }
    return bytes;
}

ForGame::ForGame(const char *text) : given_(text)
{
    const std::string_view all = text ? text : "";
    const cjk::Kind kind = cjk::Classify(all);
    if (kind == cjk::Kind::Plain || kind == cjk::Kind::OneByte ||
        (kind == cjk::Kind::NeedsFont && g_drawnInOwnFont.load(std::memory_order_acquire))) {
        return;
    }
    given_ = nullptr;
    bytes_ = GameBytes(all);
}

const char *KeptForGame(const char *text)
{
    const ForGame game(text);
    if (game.Get() == text) {
        return text;
    }
    static SRWLOCK lock = SRWLOCK_INIT;
    static std::map<const char *, std::string> &kept = *new std::map<const char *, std::string>; // never freed
    AcquireSRWLockExclusive(&lock);
    const char *answer = kept.try_emplace(text, game.Get()).first->second.c_str();
    ReleaseSRWLockExclusive(&lock);
    return answer;
}

} // namespace core::lang
