// [ui] language: which language of the languages folder (core/lang/pack.h) is in use. "auto" (the default), "english" or a
// folder's name. The folders are looked for once, at start-up before the settings file is read, so that their names are
// values of the setting; a value whose folder is not there counts as "auto" and stays in the file as the player wrote it.
//
// Threads: Register in DllMain (kernel32 and the C library's files only); the rest on the game thread.
#pragma once

#include "core/lang/pack.h"

#include <string>
#include <vector>

namespace core::lang::setting {

// Before the settings file is read.
void Register(const GameFiles &files);

// The languages there were at start-up. None: the setting is in the file only, and the windows do not show it.
const std::vector<Language> &Offered();

// The setting's value now: kAuto, kEnglish or a folder's name. kAuto before Register.
std::string Wanted();

// Called on the game thread when the player changed it (not for the value read at start-up). One; nullptr: none.
void OnChange(void (*changed)());

// Game thread: sets it and saves the file, without OnChange (after a language could not be used).
void Set(const std::string &value);

// The smoke test: as the player choosing the next language of the list, after the last one English. False: none to choose.
bool NextForRun();

// The offline tests: Register for a game's folder of their own (before Register, once).
void RegisterForTest(const GameFiles &files, const std::string &base);

} // namespace core::lang::setting
