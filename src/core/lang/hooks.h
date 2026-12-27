// The language folder's hooks (core/lang/pack.h): the game's two functions that open its text files, given by the
// game layer as sites (their addresses and first bytes are the game's), the same in both games:
//   lang_load(text file, messages file): __cdecl, the caller pops; returns 0 when the text file cannot be opened.
//   keyed_text_load(this, file, names): __thiscall, ret 8; the event messages, before WinMain (the C runtime's start).
// Each name the game passes that is one of its text files becomes the language's file when that one is usable;
// anything else (an empty name, a name that is not a file) goes to the game as it is.
#pragma once

#include "core/hook/site.h"
#include "core/lang/pack.h"

#include <string>

namespace core::lang::hooks {

// At the exe's entry point (before the C runtime's start, which loads the event messages): chooses the language
// (core/lang/pack.h SetupForGame) and, when there is a language to choose, installs the two hooks (also when English is in
// use: the player may choose the other one while playing). A site that does not match, or a hook that cannot be
// installed, is logged and left as the game has it.
void Attach(const core::site::Site &langLoad, const core::site::Site &keyedLoad, const GameFiles &files);

// For a change of the language while the game runs (core/lang/change.h), on the game thread. The game's functions without
// our detours: the caller gives the files to open.
int CallLangLoad(const char *text, const char *messages); // lang_load's answer
// events: the game's object; language: nullptr: the English file. gaps: a sentence the language's file lacks is the
// English one. False: something could not be loaded (the object holds nothing usable then).
bool LoadEvents(void *events, const char *language, const char *english, bool gaps, const void *names);
// The text file the game asked for last ("": none yet).
const std::string &LastText();
// Why the language cannot be changed in this run; nullptr: it can.
const char *WhyFixed();

// The offline tests: the two detours (lang_load's, keyed_text_load's, in that order), for the sites given.
const core::site::Detour *Detours(const core::site::Site &langLoad, const core::site::Site &keyedLoad, int *count);

} // namespace core::lang::hooks
