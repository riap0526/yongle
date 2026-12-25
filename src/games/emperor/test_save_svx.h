// Offline test of games/emperor/save_svx and game_load (with larger_tables), part of test_relocation: on the copy of
// your own Emperor.exe's image that test_relocation loaded with the larger tables, with a model of the game's saving
// and loading, and the game's own CFile::Write, Flush and Close with Windows' answers made up. No game, no DLL.
#pragma once

// check: prints and counts one result.
void SaveSvxTests(void (*check)(bool ok, const char *what));
// What the notice stub calls with each text posted.
void SaveSvxNotice(const char *text);
