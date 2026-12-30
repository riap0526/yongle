# Emperor's own offline tests, dot-sourced by proxy\ddraw\run_tests.ps1 -Game emperor after the core's tests ($repo,
# $dir, $GamePath, $notRun and Run come from it; none of these is the game):
#   test_restore the failure fallbacks of the game layer: real detours on a copy of the game's address range with
#               fake game functions that fault on purpose; one child process per scenario (no DLL)
#   test_sg3    core/assets/sg3 on the player's own DATA\China_Interface.sg3, if present (no DLL;
#               nothing written)
#   test_save_preview games/emperor/save_preview: a save's preview read from the file alone (a save made in the game's
#               container read back; cut short, wrong headers, versions and sizes refused) (no DLL)
#   test_replay games/emperor/replay, open_play and campaign_file: Replay map in every kind of game, the start found in
#               both save formats, Open Play started again, what is missing said, faults (no DLL)
#   test_loading_status games/emperor/fullscreen: when the loading screens' status line is cleared (a start straight into
#               a city, through the main menu, while loading), with a fake framing (no DLL)
#   test_relocation games/emperor/relocation and larger_tables: the larger tables' list and hooks on a copy of the
#               player's own Emperor.exe's image (no DLL; the exe is only read); the saves in our own format
#               (save_svx): written, read, refused, every failure; the player's record while another program has it
#               (player_file) (no DLL)
#   test_text_layout games/emperor/text_layout: the numbers of the windows' texts for a language with fonts of its own,
#               on the player's own Emperor.exe's image (--exe; no DLL; the exe is only read)
#   test_game_text games/emperor/language and core/lang: messages, paragraphs, notices and names in a language's own font
#               next to the game's own code, on the same image and with the player's EmperorMM.eng (no DLL; only read)
Run 'test_save_preview' 'emulated' @()
# With the player's own campaigns and city maps when -GamePath has them (read only).
if ($GamePath -and (Test-Path (Join-Path $GamePath 'Campaigns'))) { Run 'test_replay' 'emulated' @((Resolve-Path $GamePath).Path) }
else {
    Run 'test_replay' 'emulated' @()
    $script:notRun += "test_replay's look at the game's campaigns and city maps: no Campaigns folder"
}
Run 'test_loading_status' 'emulated' @()
# The larger tables: the switch always; the list and the hooks on the player's own Emperor.exe 1.0.1.0 when -GamePath
# has it (read only; a copy of its image in the test's memory).
$emperorExe = if ($GamePath) { Join-Path $GamePath 'Emperor.exe' } else { '' }
if ($emperorExe -and (Test-Path $emperorExe)) { Run 'test_relocation' 'emulated' @('--exe', (Resolve-Path $emperorExe).Path) }
else {
    Run 'test_relocation' 'emulated' @()
    $script:notRun += "test_relocation's list and hooks on Emperor.exe: no Emperor.exe"
}
if ($emperorExe -and (Test-Path $emperorExe)) { Run 'test_text_layout' 'emulated' @('--exe', (Resolve-Path $emperorExe).Path) }
else { $script:notRun += "test_text_layout: no Emperor.exe" }
$messages = if ($GamePath) { Join-Path $GamePath 'EmperorMM.eng' } else { '' }
if ($emperorExe -and (Test-Path $emperorExe) -and (Test-Path $messages)) {
    Run 'test_game_text' 'emulated' @('--exe', (Resolve-Path $emperorExe).Path, '--messages', (Resolve-Path $messages).Path)
}
else { $script:notRun += "test_game_text: no Emperor.exe or EmperorMM.eng" }
# The sidebar edge scenario of test_restore reads the player's own China_Interface pack (run_tests.ps1 -GamePath).
$pack = if ($GamePath) { Join-Path $GamePath 'DATA\China_Interface.sg3' } else { '' }
if ($pack -and (Test-Path $pack)) { $env:TEST_RESTORE_PACK = (Resolve-Path $pack).Path; "  the game's pack: $pack" }
else { $pack = ''; $script:notRun += "test_restore's sidebar edge scenario, test_sg3: no DATA\China_Interface.sg3" }
# Its box scenario runs the box's own code from the player's Emperor.exe (read only).
if ($emperorExe -and (Test-Path $emperorExe)) { $env:TEST_RESTORE_EXE = (Resolve-Path $emperorExe).Path }
else { $script:notRun += "test_restore's box of the game: no Emperor.exe" }
Run 'test_restore' 'emulated' @()
Remove-Item Env:TEST_RESTORE_PACK, Env:TEST_RESTORE_EXE -ErrorAction SilentlyContinue
# The same pack: the dialog panel tiles must decode exactly as the Python reader decodes them (hash from
# the Python reader, GOG Emperor 1.0.1.0).
if ($pack) { Run 'test_sg3' 'emulated' @((Resolve-Path $pack).Path, '348', '144', 'f2d0332b') }
