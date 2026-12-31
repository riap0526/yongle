# Runs the offline tests in build\<game> (none of them is the game; build.ps1 -Game <game> first). Each test needs a
# different display back end, so the game's settings file next to ddraw.dll is rewritten for it and restored to the
# default at the end. The tests below are the core's; the game's own tests are in src\games\<game>\tests.ps1 (run
# after these, with the same Run function).
#   -Game     the game (a folder in src\games\ with a game.cmake); default emperor
#   test_entry  start-up path (static import, DPI before main)  -- any back end
#   test_wrap   logging wrapper around the real ddraw           -- backend = system
#   test_emu    our emulated DirectDraw and virtual display     -- backend = emulated, once with present = original
#               (frames shown on the calling thread) and once with present = display (output thread); covers the
#               screen ~1 s each; the panel must open only with present = display (hotkey Insert, and once
#               with ui.panel_key = Ctrl+F12); F11 screenshots and the F12 problem report
#   test_hotkey core/ui/hotkey: the hotkey syntax (no DLL)
#   test_options core/options: the options window with a fake painter (no DLL)
#   test_options_host core/options/options_host: the window in a game on a fake game layer (Hotkeys over it, the
#               pause menu, the picture under it put back, an error while drawing) (no DLL)
#   test_game_options core/options/game_options: the game's own options as rows on a fake game, a new player's
#               speeds (no DLL; makes and removes test_game_options_tmp\)
#   test_latest_page core/options/updates: the version line and "Check for updates" with a fake opener (no DLL; nothing
#               is opened)
#   test_save_files core/options/save_files: the save window's name rules, the filter, listing a folder, sorting and
#               dates in Windows' patterns (no DLL; makes and removes test_save_files_tmp\; the Recycle Bin is not used)
#   test_save_names core/save/file_names and core/save/plain_name: which names a code page has exactly (seven code
#               pages), the names the game knows other files by, and the English name offered for a city (no DLL; makes
#               and removes test_save_names_tmp\)
#   test_svx    core/save/svx and core/save/replace: the larger cities' save file built and read back, every kind of
#               damage refused, writing through a temporary file with each step made to fail (no DLL; makes and
#               removes test_svx_tmp\; the Recycle Bin is not used)
#   test_save_window core/options/save_window: the Load / Save / Delete window with a fake painter (selection, the
#               filter, the name box, clicks, the double click, keys, the sort button, what is drawn) (no DLL)
#   test_ime    core/input/ime: an input method's messages into the save window's box, on a fake of Windows' functions
#               (text finished, composed, dropped; clicks; the box gone; the candidates' place; an error) (no DLL)
#   test_save_host core/options/save_host: the save window in a game on a fake game layer, through the options
#               window's input slot (the hand-over to the game, a declined save, a file gone, Cancel, the sort setting,
#               an error) (no DLL; makes and removes test_save_host_tmp\; the Recycle Bin is not used)
#   test_save_minimap core/options/save_minimap and save_preview_loader: the save preview's minimap with fake
#               pictures, the painters' blit, and the previews read with a fake reader (the wait, the cache, a file
#               changed or held open, the reading thread, a fault on it switching the preview off) (no DLL; makes and
#               removes test_save_minimap_tmp\)
#   test_display_dialog core/options/display_dialog: the Display options dialog on a fake game layer (scale steps,
#               what it draws, its buttons, Cancel / OK / closed without OK) (no DLL; writes and removes engine.ini)
#   test_scale_limit the display scale's slider ends at the largest scale the screen or the window has room for; a
#               larger one in the settings file (no DLL; writes and removes engine.ini)
#   test_ini   core/settings/ini_text: changing values in the ini, keeping everything else (no DLL)
#   test_game_texts core/lang/game_texts: the game's own texts out of a language's files in lines (writes
#              test_game_texts.log, makes and removes test_game_texts_tmp\)
#   test_lang  core/lang: the language folder's file checks, pack.ini, the choice of a folder, the redirection; our own
#              texts and their translations, the conversion to and from the game's bytes (no DLL; writes
#              test_lang.log, makes and removes test_lang_tmp\)
#   test_made_letters core/lang/made_letters: the letters a font has no image of, put together from a small font's images;
#              an image missing, images of anything (no DLL, no files)
#   test_layout_table core/hook/layout_table: numbers of made-up code changed for a language and back, windows that
#              grow, bytes that are not the known ones, numbers with no room (no DLL; writes test_layout_table.log)
#   test_lang_check core/lang/check and core/options/language_check: the check of a language for whoever makes it: the
#              report, the files to go on with, what does not fit in the windows, where it is written (no DLL; writes
#              test_lang_check.log, makes and removes test_lang_check_tmp\)
#   test_cjk   core/lang/cjk: a language's own font, on one made in memory: UTF-8, the file's checks (cut off, damaged,
#              tables and outlines that do not fit), the pictures and the cache, the line the letters stand on,
#              widths, line breaks, links, drawing, the language's four fonts and an error (no DLL; writes
#              test_cjk.log, makes and removes test_cjk_tmp\)
#   test_font_text core/lang/font_text: texts in a language's own font through the game's two text functions, on a small
#              game made here: the place, the colors, the clip, what cannot be drawn, an error; a language folder with
#              fonts; how a text without blanks is broken and cut (no DLL; writes test_font_text.log, makes and
#              removes test_font_text_tmp\)
#   test_settings the settings model: load, requests, callbacks, saving (no DLL; rewrites the ini next to it,
#               which is put back to the default at the end; ~12 s)
#   test_not_saved what the player is told when the settings could not be read or saved (no DLL)
#   test_scroll core/scroll: cruise speed, easing, stop (no DLL; ~4 s)
#   test_camera core/scroll/camera: smooth scrolling's camera on a fake game (carries, edges, speed, keys, a fault)
#               (no DLL; writes test_camera.log; ~2 s)
#   test_drag   core/scroll/drag: middle-button drag scrolling on a fake game and system (click, drag, scales,
#               whole tiles, buttons, ends, the setting, the edge width, a fault) (no DLL; writes test_drag.log)
#   test_frame_timers core/sim/frame_timers: the games' frame timers around 2^31 and 2^32 ms of uptime, broken rules
#               seen (no DLL)
#   test_ambient core/sound/ambient_rate: the ambient sounds' N for a rate per second, R -> original -> R (no DLL)
#   test_sound  core/sound: the master volume and the pause while switched away on fake Miles functions and a fake
#               game (scaled, read back, live handles only; paused, same handle, timed music, a fault) (no DLL;
#               writes test_sound.log; ~1 s)
#   test_layer1 core/sound/layer1: the layer-1 ambient sounds (the file's lines, the three motions, coming down and
#               rising, the mix, the player on fake Miles functions: start, loop, pause, end, quiet, a fault) (no DLL;
#               writes test_layer1.log and makes and removes test_layer1_tmp\)
#   test_keys   core/input/keys: the key bindings on a fake game and system (the game's own posted F6/F7 passed or
#               not, options and Esc callbacks, Alt characters, the editor's actions, a fault) (no DLL; runs itself
#               twice; writes test_keys.log)
#   test_hotkeys_page core/options/hotkeys_page: the Hotkeys window's page from a fake action table, the panel's note
#               on a key in use (ours, the game's, none) (no DLL)
#   test_picture core/scroll/picture: smooth scrolling's picture on a fake game (the buffer, the extent, a clip past
#               the bottom, conversions, the drag, a fault) (no DLL; writes test_picture.log)
#   test_zoom   core/scroll/zoom: the city's zoom on a fake game (the wheel, the middle button, the map's limit,
#               the zoomed drawing, a scaling that fails) (no DLL; writes test_zoom.log)
#   test_logical core/display/logical_size: display scale rules (no DLL)
#   test_moved_rect core/display/moved_rect: a rectangle shown elsewhere, every buffer between no-access pages
#   test_city_layout core/display/city_layout: spare rows, the top bar's tiling, the sidebar filler's inset panel,
#               mirrored tiles and moved rows (no DLL)
#   test_scaled_rect core/display/scaled_rect: the China map's scaling, mouse mapping and backdrop
#               (no DLL)
#   test_common_sizes core/display/common_sizes: the panel's common sizes for a screen (no DLL)
#   test_city_zoom core/display/city_zoom and ShrinkRgb565: the zoom limit per map and screen, shrinking
#               (no DLL)
#   test_parallel core/platform/parallel: workers that are late, or never finish, while the caller waits (no DLL; ~10 s)
#   test_city_picture the city picture's strips and its PNG written a row at a time, read back (no DLL; writes and
#               deletes test_city_picture_*.png)
#   test_city_picture_core core/capture/city_picture: the city and minimap pictures on a fake game (the refusals, the
#               strips, the put-back order, a fault, the minimap's two key colors, file names) (no DLL; writes
#               test_city_picture_core.log)
#   test_framing core/display/framing: the framed full-screen picture geometry (no DLL)
#   test_tile_layout core/display/tile_layout: the shared tile walkers as the copies they replaced (no DLL)
#   test_surface_memory core/ddraw/surface_memory: spare rows with a canary below each emulated surface, guard
#               pages around it (no DLL)
#   test_perf   core/diag/perf: phases, samples per thread, averages, history, the rate log window (no DLL; ~1 s)
#   test_report core/diag/report: frame check counts, window event log, report numbers (no DLL)
#   test_exe_identity core/platform/exe_identity: SHA-256, the exe log line, the untested-exe notice (no DLL)
#   test_hook   core/hook/hook: a hook in and out, one that cannot be enabled or made (no DLL; makes and removes
#               test_hook.bin)
#   test_hook_threads   which threads MinHook stops for a hook: this process' own list, the whole computer's when that
#               one is not to be had, a thread that stands in the bytes that are written (no DLL)
#   test_guard  core/diag/guard: the exception log and feature guards (no DLL; writes test_guard.log)
#   test_env    core/diag/environment: modules, processor time per thread, priorities, affinity and its changes,
#               where our files are (no DLL; ~4 s)
#   test_stall  core/diag/stall: long passes sampled with their call stack (no DLL)
#   test_background core/diag/background: the smoke test's background mode and the input kept from the game (the
#               variables, the refusals, the window's messages, the end record); with the DLL in child processes:
#               no background hook without the variables, refused before any window shows (exit code 3)
#   test_autorun core/diag/autorun: the smoke test's script and steps on a fake game and clock (no DLL)
#   test_trace  core/diag/trace: the tick trace's hash (single-bit flips, fixed values), its file on a fake game,
#               pokes, snapshots, the pages' contents (rebuilt, another thread writing, the limit), a stop and a
#               fault (no DLL; writes and deletes test_trace_run.* and test_trace_pages.* next to it)
#   test_reimpl core/reimpl: replaced functions on fake game functions (the environment and its refusals, the
#               comparison of pure and stateful functions, the audit, faults, nesting, other threads, count-only, the
#               parameter scan, branch marks, the report) (no DLL; writes and deletes test_reimpl_* next to it)
#   test_notice core/ui/notice: our messages' queue for the game's notice boxes on a fake game layer (no DLL)
#   test_pause_menu core/options/pause_menu and replay: the pause menu on a fake game layer, Replay map's check
#               before its question (no DLL)
#   test_scroll_repeat core/ui/scroll_repeat: held scroll arrows at the original pace (no DLL)
#   test_map_right_click core/ui/map_right_click: the world map left with a right click: every sequence of four input
#               passes (no DLL)
#   test_dropdown_hit core/ui/dropdown_hit: the drop-down hit test fixed in place, on code of our own (no DLL;
#               writes test_dropdown_hit.log)
#   test_message_rows core/ui/message_rows: a side panel's messages one under another (wrapping, fitting, the
#               message under a row) (no DLL)
#   test_box_close core/ui/box_close: the window closed while a message box is open, on loops and a window procedure
#               written as the games' (the box left with its safe answer, then the usual end; the original's way stays
#               running, which is seen too) (no DLL; the window is never shown; ~3 s)
#   test_side_extras core/ui/side_extras: the speed and the pause button below the side panel on a fake game (what fits
#               at every height, what is drawn is what is clicked, redraws, input, automatic runs, a fault) (no DLL;
#               writes test_side_extras.log)
#   test_ddraw_log core/ddraw/ddraw_log: which DirectDraw calls are logged one by one, and that none is again after very
#               many calls (no DLL; writes test_ddraw_log.log)
#   test_message_list core/sim/message_list: a full message list on both games' layouts with fake game functions (the
#               oldest removed, what is kept, original, automatic runs, 2,000 messages, a fault) (no DLL; writes
#               test_message_list.log)
#   test_autosave core/save/autosave: how often, older copies, the predicted file, the faster compression and the
#               block writer on both games' rules with a fake game (automatic runs, a fault) (no DLL; writes
#               test_autosave.log and the folder test_autosave_files)
#   test_preview_colors core/display/preview_colors: the colorblind mode's building preview with fake drawing functions
#               hooked for real (off, on, clipped, mirrored, a fault; simulated color blindness) (no DLL; writes
#               test_preview_colors.log)
#   test_present_mode core/diag/present_mode: mode changes, errors counted, giving up, the once-a-second line, the
#               not-Direct3D-11 path (no DLL; writes test_present_mode.log)
#   test_affinity core/platform/affinity: scenarios on one processor in child processes, the last one
#               test_emu.exe with the DLL started on one processor (writes test_affinity_*.log; ~15 s)
#   test_screenshot core/capture/screenshot: the writer's queue limit, PNG level and processor time (no DLL; writes
#               and deletes shots\t8_*.png)
#   test_log    core/log: a log over 4 MB is renamed at start-up (no DLL; writes and deletes test_log*.log)
#   test_files  core/platform/files: where our files go, fake and real probes (no DLL; makes and removes
#               test_files_tmp\)
# -Interactive: also the checks that need real input (test_emu: the screenshot keys with present=display, the frozen
# cursor). They press real keys, take the foreground and move the cursor: run it with nobody at the computer. Without
# it those checks are SKIPPED and listed at the end.
# -GamePath: a folder with the game installed (its DATA\ folder is read, nothing is written). The game's own tests
# that read the player's image packs need it; without it they are not run and are listed at the end.
# -Set: all (the default: every test, one after another), screen (only the tests that show a window: $showsWindow
# below) or background (all the others: they can run while somebody uses the computer). The background tests run in
# folders of their own (build\<game>\t\<number>\, each with its own copy of the DLL, settings file and log; a failed
# test's stays, with its output.txt), -Jobs at a time;
# those that measure time ($runsAlone below) come last, one after another, at normal priority whatever this script's
# own is (in every set: they measure what the processor gives them, and one checks the priority). A window one of them
# shows is a failure: that test belongs in $showsWindow. The two sets can run at the same time.
# -List: only names the tests of the set, one a line, and runs none.
param([string]$Game = 'emperor', [switch]$Interactive, [string]$GamePath = '',
      [ValidateSet('all', 'screen', 'background')][string]$Set = 'all', [ValidateRange(1, 16)][int]$Jobs = 4,
      [switch]$List)
$ErrorActionPreference = 'Stop'
$showsWindow = @('test_emu', 'test_wrap', 'test_background', 'test_affinity') # (test_affinity starts test_emu)
$runsAlone = @('test_stall', 'test_perf', 'test_scroll', 'test_env', 'test_camera')
$startsFirst = @('offline_compare') # (one of its runs takes as long as all the others together: at the end it would be waited for)
if ($Interactive -and $Set -eq 'background') { throw '-Interactive presses keys and takes the foreground: not with -Set background' }
if ($Interactive) { $env:YONGLE_TEST_INTERACTIVE = '1' } else { Remove-Item Env:YONGLE_TEST_INTERACTIVE -ErrorAction SilentlyContinue }
$skipped = @()
$notRun = @() # the game's tests that need -GamePath, added by its tests.ps1
if ($GamePath) { $GamePath = (Resolve-Path $GamePath).Path }
$repo = Resolve-Path (Join-Path $PSScriptRoot '..\..')
$gameDir = Join-Path $repo "src\games\$Game"
if (-not (Test-Path (Join-Path $gameDir 'game.cmake'))) { throw "No game '$Game' (src\games\$Game\game.cmake)" }
$dir = Resolve-Path (Join-Path $repo "build\$Game")
# The game's settings file: the one .ini in its folder (GAME_INI_SOURCE in its game.cmake).
$default = @(Get-ChildItem -Path $gameDir -Filter '*.ini' -File)
if ($default.Count -ne 1) { throw "Expected one settings file (*.ini) in $gameDir, found $($default.Count)" }
$default = $default[0].FullName
$ini = Join-Path $dir (Split-Path $default -Leaf)
$log = Join-Path $dir 'ddraw_proxy.log'
$results = @()
$entries = @() # every test there is, as Run is called for it
$queue = @()   # those of -Set background, run at the end

# Runs a block with this process at the priority a test needs: a program gets its starter's when it starts, and raised
# afterwards it would already have looked at it.
function At-Priority($name, [scriptblock]$block) {
    $me = Get-Process -Id $PID
    $was = $me.PriorityClass
    if ($runsAlone -contains $name) { $me.PriorityClass = 'Normal' }
    try { & $block } finally { $me.PriorityClass = $was }
}

# What a test's output says beside its exit code.
function Read-Output($name, $label, $out) {
    $out | Where-Object { $_ -match 'FAILED|RESULT' } | ForEach-Object { "  $_" }
    $out | Where-Object { $_ -cmatch ' SKIPPED ' } | ForEach-Object { $script:skipped += "$name ($label): $($_ -replace '\s+SKIPPED.*$', '')" }
    $out | Where-Object { $_ -match 'BltFast cost' } | ForEach-Object { "  $_" }
}

function Run($name, $backend, [string[]]$testArgs, $present = 'display', $extra = '') {
    $of = if ($showsWindow -contains $name) { 'screen' } else { 'background' }
    $entry = [pscustomobject]@{ Number = $script:entries.Count + 1; Test = $name; Set = $of; Backend = $backend
                                Present = $present; Extra = $extra; Arguments = $testArgs; Environment = @{} }
    $script:entries += $entry
    Get-ChildItem Env:TEST_* | ForEach-Object { $entry.Environment[$_.Name] = $_.Value }
    if ($List) {
        if ($Set -eq 'all' -or $Set -eq $of) {
            $given = ($entry.Environment.Keys | Sort-Object | ForEach-Object { "$_=$($entry.Environment[$_])" }) -join ' '
            "{0:000} {1} {2}/{3} {4} | {5} | {6}" -f $entry.Number, $name, $backend, $present, ($testArgs -join ' '),
                ($extra -replace "`r`n", '\n'), $given
        }
        return
    }
    if ($Set -ne 'all' -and $Set -ne $of) { return }
    if ($Set -eq 'background') {
        $script:queue += $entry
        return
    }
    Set-Content -Path $ini -Value "[video]`r`nbackend = $backend`r`npresent = $present`r`n$extra" -Encoding ascii
    Push-Location $dir
    try {
        $out = At-Priority $name { & ".\$name.exe" @testArgs }
        $code = $LASTEXITCODE
    } finally { Pop-Location }
    Read-Output $name "$backend/$present" $out
    $script:results += [pscustomobject]@{ Test = $name; Backend = "$backend/$present"; Exit = $code }
}

# Starts a test of the background set in a folder of its own.
function Start-Apart($entry, $root) {
    $own = Join-Path $root ('{0:000}' -f $entry.Number) # (short: some tests make paths near the 260 characters)
    New-Item -ItemType Directory -Path $own | Out-Null
    foreach ($f in "$($entry.Test).exe", 'ddraw.dll', 'ddraw.syms') { Copy-Item (Join-Path $dir $f) $own }
    $syms = Join-Path $dir "$($entry.Test).syms" # (test_guard has its own)
    if (Test-Path $syms) { Copy-Item $syms $own }
    Set-Content -Path (Join-Path $own (Split-Path $ini -Leaf)) -Encoding ascii -Value `
        "[video]`r`nbackend = $($entry.Backend)`r`npresent = $($entry.Present)`r`n$($entry.Extra)"
    Get-ChildItem Env:TEST_* | ForEach-Object { Remove-Item "Env:$($_.Name)" }
    foreach ($k in $entry.Environment.Keys) { Set-Item "Env:$k" $entry.Environment[$k] }
    $start = @{ FilePath = (Join-Path $own "$($entry.Test).exe"); WorkingDirectory = $own; PassThru = $true; NoNewWindow = $true
                RedirectStandardOutput = (Join-Path $own 'output.txt'); RedirectStandardError = (Join-Path $own 'errors.txt') }
    $given = @($entry.Arguments | Where-Object { $_ } | ForEach-Object { if ($_ -match '\s') { "`"$_`"" } else { $_ } })
    if ($given.Count) { $start.ArgumentList = $given }
    $p = At-Priority $entry.Test { Start-Process @start }
    $null = $p.Handle # (kept open: without it the exit code is lost)
    [pscustomobject]@{ Entry = $entry; Folder = $own; Process = $p; Began = Get-Date; Window = '' }
}

# The background set: -Jobs at a time, then the ones that measure time, one after another.
function Invoke-Background {
    Add-Type -TypeDefinition @'
using System; using System.Collections.Generic; using System.Runtime.InteropServices; using System.Text;
public static class ShownWindows {
    delegate bool Each(IntPtr w, IntPtr p);
    [DllImport("user32.dll")] static extern bool EnumWindows(Each e, IntPtr p);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr w, StringBuilder s, int n);
    [DllImport("kernel32.dll")] static extern IntPtr OpenProcess(uint access, bool inherit, uint pid);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern bool QueryFullProcessImageName(IntPtr h, uint f, StringBuilder s, ref uint n);
    // The visible windows of programs under a folder: "program's path|window class".
    public static string[] Under(string folder) {
        var found = new List<string>();
        EnumWindows((w, p) => {
            if (!IsWindowVisible(w)) return true;
            uint pid; GetWindowThreadProcessId(w, out pid);
            IntPtr h = OpenProcess(0x1000, false, pid);
            if (h == IntPtr.Zero) return true;
            var path = new StringBuilder(1024); uint n = 1024;
            if (QueryFullProcessImageName(h, 0, path, ref n) && path.ToString().StartsWith(folder, StringComparison.OrdinalIgnoreCase)) {
                var c = new StringBuilder(256); GetClassName(w, c, 256);
                found.Add(path + "|" + c);
            }
            CloseHandle(h);
            return true;
        }, IntPtr.Zero);
        return found.ToArray();
    }
}
'@
    $root = Join-Path $dir 't'
    if (Test-Path $root) { Remove-Item $root -Recurse -Force }
    New-Item -ItemType Directory -Path $root | Out-Null
    $waiting = New-Object System.Collections.Queue
    $script:queue | Where-Object { $startsFirst -contains $_.Test } | ForEach-Object { $waiting.Enqueue($_) }
    $script:queue | Where-Object { $startsFirst + $runsAlone -notcontains $_.Test } | ForEach-Object { $waiting.Enqueue($_) }
    $last = New-Object System.Collections.Queue
    $script:queue | Where-Object { $runsAlone -contains $_.Test } | ForEach-Object { $last.Enqueue($_) }
    $running = @()
    try {
        while ($waiting.Count -or $last.Count -or $running.Count) {
            while ($waiting.Count -and $running.Count -lt $Jobs) { $running += Start-Apart $waiting.Dequeue() $root }
            if (-not $waiting.Count -and -not $running.Count -and $last.Count) { $running += Start-Apart $last.Dequeue() $root }
            Start-Sleep -Milliseconds 30
            foreach ($w in [ShownWindows]::Under("$root\")) {
                $path, $class = $w -split '\|', 2
                $running | Where-Object { $path.StartsWith("$($_.Folder)\", [StringComparison]::OrdinalIgnoreCase) } | ForEach-Object { $_.Window = $class }
            }
            foreach ($r in @($running | Where-Object { $_.Process.HasExited })) {
                $running = @($running | Where-Object { $_ -ne $r })
                $e = $r.Entry
                $code = $r.Process.ExitCode
                Read-Output $e.Test "$($e.Backend)/$($e.Present)" (Get-Content (Join-Path $r.Folder 'output.txt'))
                if ($r.Window) {
                    "  $($e.Test): FAILED, it showed a window (class $($r.Window)): it belongs in `$showsWindow"
                    if ($code -eq 0) { $code = 'window' }
                }
                $script:results += [pscustomobject]@{ Test = $e.Test; Backend = "$($e.Backend)/$($e.Present)"; Exit = $code
                                                      Seconds = [math]::Round(((Get-Date) - $r.Began).TotalSeconds, 1); Number = $e.Number }
                $r.Process.Dispose()
                if ($code -ne 0) { "  $($e.Test): exit code $code, its files are in $($r.Folder)" }
                if ($code -eq 0) { Remove-Item $r.Folder -Recurse -Force -ErrorAction SilentlyContinue } # (a failed one's stays)
            }
        }
    } finally {
        $running | ForEach-Object { if (-not $_.Process.HasExited) { $_.Process.Kill() } }
    }
    $script:results = @($script:results | Sort-Object Number)
}

if (-not $List -and $Set -ne 'background') { Remove-Item $log -ErrorAction SilentlyContinue }
Run 'test_entry' 'emulated' @()
Run 'test_wrap' 'system' @('.\ddraw.dll')
Run 'test_emu' 'emulated' @('.\ddraw.dll', 'nopanel') 'original'
Run 'test_emu' 'emulated' @('.\ddraw.dll', 'panel') 'display'
Run 'test_emu' 'emulated' @('.\ddraw.dll', 'panel-ctrlf12') 'display' "[ui]`r`npanel_key = Ctrl+F12"
Run 'test_files' 'emulated' @()
Run 'test_hotkey' 'emulated' @()
Run 'test_options' 'emulated' @()
Run 'test_options_host' 'emulated' @()
Run 'test_game_options' 'emulated' @()
Run 'test_latest_page' 'emulated' @()
Run 'test_save_files' 'emulated' @()
Run 'test_save_names' 'emulated' @()
Run 'test_svx' 'emulated' @()
Run 'test_save_window' 'emulated' @()
Run 'test_ime' 'emulated' @()
Run 'test_save_host' 'emulated' @()
Run 'test_save_minimap' 'emulated' @()
Run 'test_display_dialog' 'emulated' @()
Run 'test_scale_limit' 'emulated' @()
Run 'test_ini' 'emulated' @()
Run 'test_lang' 'emulated' @()
Run 'test_made_letters' 'emulated' @()
Run 'test_game_texts' 'emulated' @()
Run 'test_layout_table' 'emulated' @()
Run 'test_lang_check' 'emulated' @()
Run 'test_cjk' 'emulated' @()
Run 'test_font_text' 'emulated' @()
Run 'test_settings' 'emulated' @()
Run 'test_scroll' 'emulated' @()
Run 'test_camera' 'emulated' @()
Run 'test_drag' 'emulated' @()
Run 'test_frame_timers' 'emulated' @()
Run 'test_ambient' 'emulated' @()
Run 'test_sound' 'emulated' @()
Run 'test_layer1' 'emulated' @()
Run 'test_keys' 'emulated' @()
Run 'test_hotkeys_page' 'emulated' @()
Run 'test_picture' 'emulated' @()
Run 'test_zoom' 'emulated' @()
Run 'test_logical' 'emulated' @()
Run 'test_common_sizes' 'emulated' @()
Run 'test_city_zoom' 'emulated' @()
Run 'test_parallel' 'emulated' @()
Run 'test_not_saved' 'emulated' @()
Run 'test_city_picture' 'emulated' @()
Run 'test_city_picture_core' 'emulated' @()
Run 'test_framing' 'emulated' @()
Run 'test_tile_layout' 'emulated' @()
Run 'test_moved_rect' 'emulated' @()
Run 'test_city_layout' 'emulated' @()
Run 'test_scaled_rect' 'emulated' @()
Run 'test_surface_memory' 'emulated' @()
Run 'test_perf' 'emulated' @()
Run 'test_report' 'emulated' @()
Run 'test_exe_identity' 'emulated' @()
Run 'test_hook' 'emulated' @()
Run 'test_hook_threads' 'emulated' @()
Run 'test_guard' 'emulated' @()
Run 'test_env' 'emulated' @()
Run 'test_stall' 'emulated' @()
Run 'test_background' 'emulated' @('.\ddraw.dll')
Run 'test_autorun' 'emulated' @()
Run 'test_trace' 'emulated' @()
Run 'test_reimpl' 'emulated' @()
Run 'test_notice' 'emulated' @()
Run 'test_pause_menu' 'emulated' @()
Run 'test_scroll_repeat' 'emulated' @()
Run 'test_map_right_click' 'emulated' @()
Run 'test_dropdown_hit' 'emulated' @()
Run 'test_message_rows' 'emulated' @()
Run 'test_box_close' 'emulated' @()
Run 'test_side_extras' 'emulated' @()
Run 'test_ddraw_log' 'emulated' @()
Run 'test_message_list' 'emulated' @()
Run 'test_autosave' 'emulated' @()
Run 'test_preview_colors' 'emulated' @()
Run 'test_present_mode' 'emulated' @()
Run 'test_affinity' 'emulated' @()
Run 'test_screenshot' 'emulated' @()
Run 'test_log' 'emulated' @()
# The game's own tests ($repo, $dir, $GamePath, $notRun and Run are available to it).
$gameTests = Join-Path $gameDir 'tests.ps1'
if (Test-Path $gameTests) { . $gameTests }
foreach ($n in $showsWindow + $runsAlone) { if ($entries.Test -notcontains $n) { throw "no test $n (`$showsWindow, `$runsAlone)" } }
if ($List) { return }
if ($Set -eq 'background') { Invoke-Background } else { Copy-Item $default $ini -Force }
Remove-Item Env:YONGLE_TEST_INTERACTIVE -ErrorAction SilentlyContinue
$results | Format-Table -AutoSize
if ($Set -ne 'all') {
    $other = if ($Set -eq 'screen') { 'background' } else { 'screen' }
    $rest = @($entries | Where-Object { $_.Set -eq $other }).Count
    if ($results.Count + $rest -ne $entries.Count) { throw "$($results.Count) tests run and $rest left out are not the $($entries.Count) there are" }
    "Set $($Set): $($results.Count) of $($entries.Count) tests; the other $rest are run_tests.ps1 -Set $other."
}
if ($skipped.Count -gt 0) {
    "Skipped (need real input; run_tests.ps1 -Interactive with nobody at the computer):"
    $skipped | ForEach-Object { "  $_" }
}
if ($notRun.Count -gt 0) {
    "Not run (need the game's files; run_tests.ps1 -GamePath <a folder with the game installed>):"
    $notRun | ForEach-Object { "  $_" }
}
if ($results | Where-Object { $_.Exit -ne 0 }) { exit 1 }
