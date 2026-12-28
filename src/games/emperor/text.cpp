#include "games/emperor/text.h"

#include "core/lang/cjk/utf8.h"
#include "core/lang/convert.h"

#include <cstring>
#include <string>

namespace emperor::text {

void GameToUtf8(const char *game, char *out, size_t size)
{
    if (!out || size == 0) {
        return;
    }
    out[0] = '\0';
    if (!game) {
        return;
    }
    const std::string text = core::lang::FromGameFile(game);
    const size_t n = core::lang::cjk::CutAt(text, size - 1);
    std::memcpy(out, text.data(), n);
    out[n] = '\0';
}

} // namespace emperor::text
