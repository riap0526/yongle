// Offline test of games/emperor/player_file, run by test_relocation: the player's record written and read while another program
// has the file open, with a model of the game's two functions (no game, no DLL).
#pragma once

void PlayerFileTests(void (*check)(bool ok, const char *what));
