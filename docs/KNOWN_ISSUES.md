# Known issues

Back to the [README](../README.md). If you run into something not listed here, please see [Reporting problems](../README.md#reporting-problems).

## Performance

- **Laptops and slower computers: lower the resolution first.** Raise the display scale (Options > Video), or choose *Auto* (1080 pixels high on taller screens). The game then draws fewer pixels; this helps more than any other setting.
- **City zoom above 100% is slower**: the game draws more of the city (at 150%, more than twice as much). If the game slows down, zoom in a little (toward 100%, or below it).
- **Laptops on battery are slower**, most noticeably when zoomed out. For the smoothest game, plug the laptop in, or set Windows' power mode to *Best performance* (Settings > System > Power & battery).

## Troubleshooting

- **Stutters or a picture that looks wrong:** try Direct3D 9: set **Renderer** to *Direct3D 9* in Options > Video > Display, and restart the game (the change takes effect at the next start). If you cannot change it in the game, set `renderer = direct3d` (not `direct3d9`) in the `[video]` section of `emperor_engine.ini` instead (see [Where are Yongle's files?](FAQ.md#where-are-yongles-files)). Please also report it, with the log.
- **Crashes or sound problems since 0.1.3:** since 0.1.3, Yongle's own work (showing the picture, saving screenshots) and the graphics driver run on the other processor cores, while the game itself stays on the single core the GOG release gives it. To check whether this is the cause, set `cpu_affinity = original` in the `[compat]` section of `emperor_engine.ini` and restart the game. Please also report it, with the log.
- **The empire map shows another city as yours:** the original game could mix up the cities when it loaded a save. The goals, trade and Replay map then also used the wrong city. Yongle no longer mixes them up, but a save that was made after this happened has the wrong city in it, and we can't repair it. Load an older save, from before it happened.

## Multiplayer

- **Multiplayer is currently not supported.** See [Does multiplayer work?](FAQ.md#does-multiplayer-work-and-the-campaign-creator)

## Display

- The map and campaign editors run at 1024×768 (centered), not at your resolution.
- City zoom is not available at the game's own 1024×768 or with its small tiles: the mouse wheel then changes the building category, as in the original.
- Small cosmetic quirks of the original are kept for now (e.g. text sitting slightly high in some dialog buttons and in the notices at the top of the city, Yongle's included).

## Installation

- **Antivirus or SmartScreen warnings:** `ddraw.dll` has no digital signature, so Windows or an antivirus program may warn about it. You can check the zip against the SHA256 given on the release page.
- **Windows Security's Controlled folder access:** when it protects Documents and has not allowed `Emperor.exe`, Yongle cannot write to `Documents\My Games\Yongle` (Windows may show a "blocked" notification). Yongle then keeps its files in `%LOCALAPPDATA%\Yongle` instead; the log's `files:` lines say so. To use Documents, allow `Emperor.exe` in Controlled folder access (*Allow an app through Controlled folder access*). See also [Where are Yongle's files?](FAQ.md#where-are-yongles-files)
- **Documents synced with OneDrive:** `Documents\My Games\Yongle` is also synced, log and screenshots included. Nothing is done about this yet; tell us if it is a problem.

## Tested so far

- Two computers with Windows 11: one with AMD graphics (2560×1440, 200 Hz), and a laptop with Intel integrated graphics (2560×1600, 120 Hz). We also tested changing Windows' display scaling and the desktop resolution while the game runs.
- **Not tested yet:** NVIDIA graphics, real 4K monitors, and moving the window from one monitor to another. Reports are welcome.

## The original game

- In heavily modified saves with many monuments, opening the Monuments panel can crash the game (this also happens without Yongle).
