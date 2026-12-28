// The language folder (core/lang): Emperor's text files read from languages\<code>\ when a usable language is there.
#pragma once

#include "core/lang/font_text.h"
#include "core/lang/glyphs.h"
#include "core/lang/message_text.h"
#include "core/lang/originals.h"
#include "core/lang/pack.h"
#include "core/lang/text_cut.h"
#include "core/lang/text_lines.h"
#include "games/emperor/site.h"

namespace emperor::language {

// [ui] language (core/lang/setting.h): from DllMain, before the settings file is read.
void RegisterSettings();

// At the exe's entry point, before the C runtime's start (it loads the event messages): chooses the language and,
// when there is one, hooks lang_load and keyed_text_load.
void Attach();

// After Attach: the check of a language for whoever makes it (core/options/language_check.h; language_texts.cpp).
void AttachCheck();

// Late in emperor_attach (after every module that checks the first bytes of text_get_width or text_char_width): each
// font's own images for the accented letters (core/lang/glyphs.h), with or without a language, when the
// letter table and the font files are the English edition's. Then, when a language folder has fonts of its own, what
// draws them (core/lang/font_text.h).
void AttachGlyphs();

// The game's fonts as the texts in a language's own font need them (core/lang/font_text.h), for the offline tests.
const core::lang::font_text::Game &FontGame();
const core::lang::text_lines::Game &LinesGame();
const core::lang::message_text::Game &MessageGame();
const core::lang::text_cut::Game &CutGame();

// The offline tests (src/games/emperor/test_restore.cpp): the two detours (lang_load's, keyed_text_load's), and the
// game's files as the core is told them; the four detours of the letters (core/lang/glyphs.h Detours).
const Detour *Detours(int *count);
const Detour *GlyphDetours(int *count);
// The English edition the letters are made for (core/lang/glyphs.h English, CheckEdition).
const core::lang::glyphs::English &GlyphEnglish();
const core::lang::GameFiles &Files();
// The game's texts that stay English in every language (core/lang/originals.h).
core::lang::originals::Names Names();

} // namespace emperor::language
