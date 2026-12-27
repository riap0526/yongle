# Builds the 32-bit proxy ddraw.dll for one game (C entry point + C++20 core + the game's layer, src/games/<game>/)
# with CMake and llvm-mingw.
# Output: build\<game>\ddraw.dll, ddraw.syms, the game's settings file and the offline tests. Copy ddraw.dll into the
# game's folder yourself; keep an unmodified copy of the game.
#   -Game     the game (a folder in src\games\ with a game.cmake); default emperor
#   -Matched  zeus only: build the matched functions (src\games\zeus\reimpl\matched\) into ddraw.dll, for a test build;
#             without it they are left out (a release never has them). Every build says which, so a build directory
#             that was configured the other way is set back.
#   -Jobs     how many files are compiled at once; 0 (the default): 3 while somebody uses the computer (a key or the
#             mouse in the last 5 minutes), otherwise 8
# One build at a time on the whole computer, whatever checkout it is of: another one waits and says so. Two side by side
# take each other's processors, and both end later than one after the other. build\<game>\build_times.txt has a line for
# every build: how long it waited, how long it took.
param(
    [string]$Game = 'emperor',
    [string]$Toolchain = 'C:\tools\llvm-mingw-20261006-ucrt-x86_64',
    [string]$CMake = 'C:\tools\cmake-4.4.4-windows-x86_64\bin\cmake.exe',
    [switch]$Matched,
    [ValidateRange(0, 64)][int]$Jobs = 0
)
$ErrorActionPreference = 'Stop'
# The build runs at below normal priority (the compilers inherit it): a parallel build takes every processor, and the
# user's own programs and a running game should keep the time they need. It is as fast when nothing else runs, and the
# output does not depend on it. IMPRESSIONS_TOOL_PRIORITY=normal keeps the normal priority.
# Put back when the script ends (also on exit or an error): run with & from another script or a terminal, it shares
# that PowerShell process, whose later commands must not stay lowered.
$priorityWas = (Get-Process -Id $PID).PriorityClass
if ($env:IMPRESSIONS_TOOL_PRIORITY -ne 'normal') { (Get-Process -Id $PID).PriorityClass = 'BelowNormal' }
$turn = New-Object System.Threading.Mutex($false, 'Local\impressions-engine-build')
$myTurn = $false
try {
$root = Resolve-Path (Join-Path $PSScriptRoot '..\..')
if (-not (Test-Path (Join-Path $root "src\games\$Game\game.cmake"))) { throw "No game '$Game' (src\games\$Game\game.cmake)" }
$gameOptions = @()
if ($Game -eq 'zeus') {
    $gameOptions = @("-DZEUS_MATCHED=$(if ($Matched) { 'ON' } else { 'OFF' })")
    "matched functions in ddraw.dll: $(if ($Matched) { 'yes (a test build)' } else { 'no' })"
}
elseif ($Matched) { throw "-Matched is for zeus only" }
$out = Join-Path $root "build\$Game"
$env:PATH = (Join-Path $Toolchain 'bin') + ';' + $env:PATH

# SDL3 is built once into build\sdl3-i686-install (tools\build\build_sdl3.ps1), which git does not hold. A linked git
# worktree of this repository has no build\ of its own at first: it uses the main checkout's SDL3 (the same library
# and version; only this checkout's sources are compiled).
$sdl = @()
if (-not (Test-Path (Join-Path $root 'build\sdl3-i686-install\lib\cmake\SDL3'))) {
    $gitEnv = @(Get-ChildItem Env: | Where-Object { $_.Name -like 'GIT_*' } |
                ForEach-Object { [pscustomobject]@{ Name = $_.Name; Value = $_.Value } })
    foreach ($v in $gitEnv) { Remove-Item "Env:$($v.Name)" -ErrorAction SilentlyContinue }  # not a hook's repository
    $common = & git -C $root rev-parse --path-format=absolute --git-common-dir 2>$null
    foreach ($v in $gitEnv) { Set-Item "Env:$($v.Name)" $v.Value }
    if ($LASTEXITCODE -eq 0 -and $common) {
        $mainSdl = Join-Path (Split-Path ($common -replace '/', '\') -Parent) 'build\sdl3-i686-install\lib\cmake\SDL3'
        if (Test-Path $mainSdl) {
            "SDL3 from the main checkout: $mainSdl"
            $sdl = @("-DSDL3_DIR=$($mainSdl -replace '\\','/')")
        }
    }
}

# The turn: Windows gives it back when a build's process ends, however it ends, so none waits for a build that is gone.
# After 90 minutes it goes on beside the other one: a late build is better than none.
$began = Get-Date
while (-not $myTurn -and ((Get-Date) - $began).TotalMinutes -lt 90) {
    try { $myTurn = $turn.WaitOne(0) }
    catch [System.Threading.AbandonedMutexException] { $myTurn = $true } # (its last holder ended without giving it back)
    if (-not $myTurn) {
        $minutes = [int][math]::Floor(((Get-Date) - $began).TotalMinutes)
        if ($minutes -ne $saidAt) { "waiting for another build to end ($minutes min)"; $saidAt = $minutes }
        Start-Sleep -Seconds 2
    }
}
$waited = ((Get-Date) - $began).TotalSeconds
if (-not $myTurn) { 'another build has been going on for 90 minutes: not waited for any longer' }
if ($Jobs -eq 0) {
    if (-not ('ImpressionsBuild.Input' -as [type])) { Add-Type -Namespace ImpressionsBuild -Name Input -MemberDefinition @'
[StructLayout(LayoutKind.Sequential)] public struct Last { public uint size; public uint time; }
[DllImport("user32.dll")] static extern bool GetLastInputInfo(ref Last l);
public static double IdleSeconds() {
    var l = new Last(); l.size = 8;
    return GetLastInputInfo(ref l) ? unchecked((uint)System.Environment.TickCount - l.time) / 1000.0 : 0;
}
'@ }
    $Jobs = if ([ImpressionsBuild.Input]::IdleSeconds() -lt 300) { 3 } else { 8 }
}
$began = Get-Date

# compile_commands.json in the output folder: the exact command of every file, for checks that ask the compiler about
# the code again. It does not change what is built.
& $CMake -S $root -B $out -G 'MinGW Makefiles' `
    "-DCMAKE_TOOLCHAIN_FILE=$(Join-Path $root 'tools\cmake\llvm-mingw-i686.cmake')" `
    "-DLLVM_MINGW_ROOT=$($Toolchain -replace '\\','/')" `
    "-DENGINE_GAME=$Game" '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON' @sdl @gameOptions
if ($LASTEXITCODE -ne 0) { throw "configure failed ($LASTEXITCODE)" }
& $CMake --build $out -j $Jobs
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
$line = '{0} waited {1:N0} s, built in {2:N0} s, {3} at once' -f $began.ToString('yyyy-MM-dd HH:mm:ss'), $waited,
    ((Get-Date) - $began).TotalSeconds, $Jobs
$line
Add-Content -Path (Join-Path $out 'build_times.txt') -Value $line -Encoding ascii

# Show machine type, exports and imports so the export table can be checked.
& (Join-Path $Toolchain 'bin\llvm-objdump.exe') -p (Join-Path $out 'ddraw.dll') |
    Select-String -Pattern 'file format|Export Table|^\s+\d+\s+0x|DLL Name'
} finally {
    if ($myTurn) { $turn.ReleaseMutex() }
    $turn.Dispose()
    (Get-Process -Id $PID).PriorityClass = $priorityWas
}
