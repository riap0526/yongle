// Emperor's text as our UTF-8 (text is UTF-8 inside the engine): Windows-1252, or UTF-8 already in a language with fonts of
// its own (core/lang/convert.h).
#pragma once

#include <cstddef>

namespace emperor::text {

// The game's string as UTF-8; out is always terminated.
void GameToUtf8(const char *game, char *out, size_t size);

} // namespace emperor::text
