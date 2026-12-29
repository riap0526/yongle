// The C library's format codes (%d, %s) in a text of the game: some of its texts are given to sprintf as the format.
#pragma once

#include <cstddef>
#include <cstring>
#include <string_view>

namespace core::lang {

// The length of the code at text[at] ('%'), 2 for "%%"; 0: none.
inline size_t PrintCode(std::string_view text, size_t at)
{
    size_t i = at + 1;
    const auto is = [&](const char *any) { return i < text.size() && text[i] != '\0' && std::strchr(any, text[i]); };
    const auto digits = [&] {
        while (is("0123456789")) {
            ++i;
        }
    };
    if (is("%")) {
        return 2;
    }
    while (is("-+0#")) {
        ++i;
    }
    digits();
    if (is(".")) {
        const size_t point = i++;
        digits();
        if (i == point + 1) {
            i = point; // no number after it
        }
    }
    for (int l = 0; l < 2 && is(l == 0 ? "lh" : "l"); ++l) {
        ++i;
    }
    return is("sdiuxXfcp") ? i + 1 - at : 0;
}

} // namespace core::lang
