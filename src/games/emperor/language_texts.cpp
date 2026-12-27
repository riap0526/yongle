// What the check of a language (core/options/language_check.h) has to know about this game: all our texts, and which of
// the game's own are names and no texts for the player. See language.h.
#include "games/emperor/language.h"

#include "core/options/language_check.h"

namespace emperor::language {
namespace {

#include "games/emperor/our_texts.inc"

const core::lang::check::GameTexts kTexts{kOurs, static_cast<int>(sizeof(kOurs) / sizeof(kOurs[0])), Names()};

} // namespace

void AttachCheck()
{
    core::options::language_check::Attach(Files(), kTexts);
}

} // namespace emperor::language
