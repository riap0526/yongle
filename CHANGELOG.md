# Changelog

All notable changes to Yongle. Downloads, with the SHA256 of each zip, are on the [Releases](https://github.com/riap0526/yongle/releases) page. To upgrade, replace `ddraw.dll` and `ddraw.syms` in the game folder and keep your `emperor_engine.ini`: new settings take their defaults when they are missing (from 0.2.0 on, the file's descriptions are also brought up to date at the first start, with your values kept).

## 0.4.0 (2027-01-01)

### Added

- **The game's limits are raised, so cities can grow much larger.** A city can have 16,000 buildings (was 4,000), about 8,000 people and animals at once (was 2,000) and 4,000 walker routes (was 1,000). The army limit (100, including enemies) is unchanged, to keep the game balanced. You can have up to 12 armies. The original save format has no room for larger cities, so Yongle now uses its own format (`.svx`).
- **You can export your saves for the original game.** Select a save in the load window and click "Export for the original game". A copy that ends in `.sav` is written to the same folder. A city that has ever gone past the original game's limits can't be exported.
- **A bigger window for loading, saving and deleting games.** It shows 20 saved games at a time, newest first or by name, with a filter box, and each file's name and save time on the right. Saving starts with your city's name, and names can be up to 50 letters. Deleted games go to the Recycle Bin.
- **The load and save window shows the selected game's map, date, population and funds.** The map is drawn as the side panel's small map draws it, next to the city's name and the campaign. The file is read in the background, and this doesn't change it.
- **Copy and paste text in the load and save window's name and filter boxes.** Ctrl+A selects everything; Ctrl+C, Ctrl+X and Ctrl+V (or Ctrl+Insert, Shift+Delete and Shift+Insert) use the Windows clipboard.
- **You can name your saves in Chinese.** Your Windows input method now works in the name box when you save, and in the filter box when you load or delete. Its list of characters opens just below the box. To see the characters, you need a language pack with a Chinese font. You can't type Chinese in player names yet.
- **Autosave settings: how often and how many.** Options > General has two new autosave settings: save the city every 1, 2, 3, 6 or 12 months, and keep 2 to 10 autosaves. They are numbered, and _1 is always the newest. The save at the start of a mission keeps older copies too, as -old1 and -old2.
- **Replay map tells you when a mission can't be replayed.** Saved games from other players often need a campaign or city map you don't have. The game now says what is missing and leaves your city open, instead of starting an empty city.
- **You can now set a larger display scale.** The most is 150 % on a 1920×1080 screen (was 140 %), 200 % on 2560×1440 (was 185 %) and 300 % on 3840×2160 (was 250 %). The game can also run at 1280×720. From 720 to 767 pixels high, the sidebar's box with the minimap and the messages is a little shorter.
- **Language packs: play in another language and switch without restarting the game.** Put a pack in the `languages` folder next to the game and choose the language in Options > General > General. When you close the window, all text changes, including Yongle's own. Text that a pack doesn't translate stays in English. No language pack is included yet. (part of [Pericles #2](https://github.com/riap0526/pericles/issues/2) by [Travahar](https://github.com/Travahar))
- **You can make your own language pack: there is a guide, and Yongle checks the pack for you.** Its report lists the lines that are missing, wrong, out of date or too long. It also gives you files with every line of Yongle's own text in English, for you to fill in. See [Making a language pack](docs/LANGUAGE_PACKS.md).
- **A Credits button shows who translated your language packs, reported bugs or suggested improvements.** It is in Options > General.
- **You can close the empire map with a right-click.** Right-click the background around the map to go back to your city, even if a city is selected. On the map itself, a right-click first deselects the selected city, as before; if no city is selected, it closes the map. ([Pericles #1](https://github.com/riap0526/pericles/issues/1) by [Travahar](https://github.com/Travahar))

### Changed

- **The original game can't open saves made with this version unless you export them.** Every save is now in Yongle's own format (`.svx`). Your original saves still open in Yongle.
- **Multiplayer is currently not supported.** Multiplayer Scenarios on the main menu is red and only says so. To play multiplayer, remove `ddraw.dll`.
- **The game starts faster.** On our test computer, the window now appears after about 1 second instead of about 10.
- **Replay map in Open Play restarts your city with the settings you first chose.** It no longer opens the options window.
- **The empire map stays sharp when the game is less than 786 pixels high.** It keeps its normal size; the top and bottom edges are cut off, but no cities.

### Fixed

- With the city zoomed out, a selection frame that reached the right or bottom part of the view selected no soldiers; those selected before walked there instead. Now it works.
- In windowed mode, the game could open where you couldn't see it, for example after you unplugged a monitor. The window now opens in the center of the screen instead.
- In windowed mode, the window's position wasn't remembered on a monitor to the left of or above your main one. Now it is.
- The sliders for display scale, starting city zoom and empire map scale went up to values that did nothing. Each now stops at the highest value that makes a difference.
- If you last played the original game in its own window mode, the game ran at 640×480 the first time you used Yongle. It now uses your resolution setting.
- If the environment variable SDL_VIDEODRIVER was set in Windows, the game could start without a picture. Yongle now ignores that variable.
- Your settings could be lost if another program had the settings file open when the game started. Yongle now leaves the file alone, uses the default settings and tells you.
- If the settings file was saved as Unicode (UTF-16), for example in Notepad, Yongle used the default settings without telling you. It now reads the file correctly.
- Starting the game with a saved game on the command line (`/sg=`) left loading text, such as "Loading the crossbows...", over the city. It now disappears when the city opens.

### Original game bug fixes

- Loading a save could make the game use another city as yours. This is fixed, but saves made after it happened stay wrong.
- Empty housing plots looked like small houses after you loaded a save. They now look empty, but plots saved again with that picture keep it until someone moves in.
- Replaying a mission set in an earlier mission's city could bring back the city from the end of the mission, not the start.
- When your city for a later mission was missing or couldn't be saved, no message appeared. A message now explains what to do.
- If another program had your city's file open, the next mission in that city didn't start. The game now retries for about a second.
- Starting or saving while another program was using your player file (`Save\<name>.dat`) stopped the game with an error. It now keeps running.
- Curly quotation marks and accented letters such as à, ä and Ç showed as other letters or not at all. They now show correctly.
- Accented letters and signs such as ß stood higher or lower than the letters around them. They now line up.
- The titles of help pages were a little to the right of the center of their windows. They are now centered.
- Accents on capital letters in help page titles were drawn over the window's frame. The titles are now lower, so the accents fit.
- Loading a `.sav` while another program was using it could empty your city. If it can't be opened, your city stays as it was.
- Loading a damaged `.sav` could crash the game. A message now says it's damaged, and the city you were playing stays open.
- Over time, fewer people could be out in your city at once. Loading a city now brings the lost room back.
- Some animations could freeze if you started the game after Windows had run for about 25 days without a restart. They now play normally. ([Pericles #8](https://github.com/riap0526/pericles/issues/8) by [Remilia-D](https://github.com/Remilia-D))
- Closing the window while a message box was open left the game running in the background. The game now closes the box and exits.
- Saves whose names had letters Windows wasn't set up for, such as Chinese, couldn't be opened. You can now load, export and delete them.

### Upgrade notes

- Before you remove Yongle or go back to an older version, export the saves you want to keep. If you are in the middle of a campaign, finish it first. The original game and older versions of Yongle can't open `.svx` files.
- Your `.sav` files still open. When you save under the name of one, the old file goes to the Recycle Bin.
- If your display scale was set higher than your screen allowed, the game used the largest scale that fit. The largest scale that fits is now higher, so everything may look a little larger. For example, on a 2560×1440 screen, a setting of 200 % gave you 185 % before and now gives you 200 %. To keep the old size, set it to 185 %. Auto does not change. If you set a fixed resolution less than 768 pixels high, the game raised the height to 768 before. Now it only raises heights below 720, to 720. For example, 1280×720 ran at 1280×768 before and now runs at 1280×720.
- A shortcut that starts the game with one of your saves (`Emperor.exe /sg=Save\...\name.sav`) still works. When you save under that name, the old `.sav` goes to the Recycle Bin, and the shortcut then opens the new `.svx` instead. If the shortcut names the `.sav` and both files are there, Yongle opens the newer one. A shortcut can also name the `.svx` file itself.
- The regular autosaves now have numbered names (`autosave_history_1.svx`, `_2` and so on, the newest first) instead of one file for each half of the year. Without Yongle, the game writes its own names again. If one of your own saves has a name like these, such as `autosave_history_5` (or `autosave_5`, the name outside a campaign), rename it before you play with this version. Yongle can't tell it from an autosave and will delete it, sometimes at the first autosave, without using the Recycle Bin.
- New settings: `language` and `save_window_sort` in `[ui]`; `autosave_interval` and `autosave_count` in `[gameplay]`. They take their defaults when they are missing; no setting was renamed.

## 0.3.0 (2026-12-04)

### Added

- **Old messages are deleted automatically when the message list is full.** The game keeps at most 1,000 messages. Once the list was full, the original dropped every new message, so requests, tributes and other news never appeared. Now the oldest message is removed to make room. You can switch back in Options > General > Messages.
- **Game speed, pause and info below the side panel.** When the game is drawn taller than about 820 pixels, the space below the side panel shows the game speed, a Pause button, unemployment, enemy armies on their way, and your heroes' moods. The taller, the more is shown. Turn it off in Options > General > Interface.
- **Colorblind mode.** Colors that are easier to tell apart while you place a building. In the game, green, yellow and red show where you can build, where the feng shui is poor and where you can't build. With the new setting on, they are blue, orange with stripes and dark gray. Off by default: Options > Video > City.
- **A "Check for updates" button.** Options > General shows your version of Yongle and has a button that opens the page of the latest version in your browser. Yongle itself does not use the internet.

### Changed

- **Clearer speed and frame settings.** The two game speed settings and Frame output are now described in plain words. Your settings stay the same.
- **Several messages at once.** The side panel's message box now lists as many messages as fit. Click one to open it.

### Fixed

- The log file could grow by gigabytes when the game was left running for days. Now it stays small.

### Original game bug fixes

- Items in the File and Options menus at the top of the screen could only be clicked near their left edge. Now the whole row works.

### Upgrade notes

- New settings: `message_list_full` in `[gameplay]`, `colorblind_mode` in `[video]` and `side_extras` in `[ui]`. They take their defaults when they are missing; no setting was renamed.

## 0.2.1 (2026-11-23)

### Added

- **Drag scrolling.** Hold the middle mouse button over the city and move the mouse: the city follows it. The cursor is hidden while you drag and comes back where you pressed. A click without moving still goes back to 100 % zoom. It can be turned off in Options.
- **Difficulty and auto defend.** The game has both, but never lets you change them. While you play a city alone, they are now in Options > General > Difficulty and in the Options menu. Auto defend sends your soldiers out by themselves when enemies come. The game has no switch for it: turn it off before removing Yongle.
- **Edge scrolling width.** How close to the edge of the screen the cursor has to be to scroll the city, from 1 pixel (as before) to 20, or 0 for none. In Options.
- **A black frame for the menus.** Options > Video > Menu screens has a new choice, *Framed*: the menus, briefings and other full-screen pictures in a fret border with black around them.

### Changed

- **New scroll speeds.** With smooth scrolling, each scroll speed setting is now the same on every computer, and slower than before. If you used 30 %, try 50 %.
- **Nature sounds follow the game's 3D sound design.** Each comes down from above, moves around you and rises away, as the game's files describe, now in stereo.
- **Esc on the end-of-mission screens** now does nothing, instead of asking whether to quit the game. Videos still skip with Esc.
- **Options window buttons.** The button under the mouse turns darker, like the game's own buttons, instead of getting a thick frame. Value boxes now reach the arrows.
- **Screenshots from the city view only.** The city and minimap screenshot keys work only when no window or message is open. Otherwise a message tells you why.
- **A notice for other versions of the game.** With any `Emperor.exe` other than the English GOG release 1.0.1.0, "Untested Emperor.exe" shows for 20 seconds at the start.
- **No error sound for Alt with a letter.** Alt with a letter that has no action no longer makes the Windows error sound.

### Fixed

- Yongle's messages (for example "City screenshot saved") were lost when a window or message was open at that moment. They now appear when you are back in the city.
- Loading a saved game kept the zoom you had before. It now goes back to the starting zoom (Options > Video > City).
- At every zoom level, the view now stops at the map's east and south edges in the same place as the original game.
- In the Exit game, Replay map and Exit to main menu boxes, the title and text now sit in the middle of the box.
- In the Pause menu, the button under the mouse now turns darker like the game's own buttons, instead of getting a thick frame.
- New players on the GOG version started at the install's speeds instead of 80 % game speed and 50 % scroll speed. They now get these.
- A new resolution chosen on a menu screen (for example with Shift+F7) now applies at once, not only after you go to another screen.
- A fixed resolution with an odd width (for example 1365×768) drew the picture slanted. The width is now made one pixel smaller.
- Below 786 pixels high (for example 1366×768), the empire map sat in the top left corner next to the city. It is now centered, framed and shrunk to fit.
- Esc with a sidebar window open sometimes opened the help for a sidebar button.
- The Options window could stay on the screen after closing the mission goals or a similar screen.
- Changing the resolution or window mode made the back of the mission goals black. The help and About screens now close first.
- After a pause, the city sometimes played many ambient sounds at once.
- With `backend = system`, Alt+1 to Alt+5 save the game's own BMP screenshot again (the game runs at its own sizes there).

### Original game bug fixes

- Holding a list's scroll arrow scrolled far too fast on modern computers. It now scrolls one line every 50 ms, as on computers of the time.

### For bug reports

- At every start, the log records which `Emperor.exe` runs: its size, time stamp and SHA-256.

### Upgrade notes

- `menu_screens = parchment` is now called `panel` (the look is the same). Your file is changed at the first start; the file as it was is kept as `emperor_engine.ini.bak`.
- `framed` in `menu_screens` is now the new black frame. A file from 0.1.2 or earlier that still has `framed` there gets the new look, not `panel`.
- New settings: `drag_scroll` and `edge_scroll_width` in `[gameplay]`. They take their defaults when they are missing.

## 0.2.0 (2026-11-09)

### Added

- **Options window.** A new settings window that looks like the game's own dialogs. It has the game's settings (game speed, scroll speed, autosave, messages, volumes) and Yongle's settings together, on General, Video and Audio pages. Open it with F6, from the Options menu in the city, or from the main menu (Options replaces Visit Website). If you change the resolution or display scale, the game asks "Keep this setting?" and switches back after 15 seconds if you don't answer. The game's own settings are still saved in the game's files.
- **Key rebinding** in Options > Hotkeys. Almost every key can be changed, with two keys per action. Ctrl, Shift, Alt and the mouse side buttons work too. The default keys are the same as the original game. The "Game paused" message shows your pause key.
- **Esc closes windows and opens a Pause menu.** Esc now closes any open window, like a right click. This includes confirmation boxes, which before could only be closed with the mouse. In the city, Esc cancels the building tool or the selected company first; if there is nothing to cancel, it opens the Pause menu (Continue, Replay map, Load game, Save game, Delete game, Options, Exit to main menu, Exit game). In the city, Esc no longer asks if you want to quit: **to quit, use Exit game** in the Pause menu or the File menu. On the menu screens (campaigns, Open Play, high scores and so on), Esc goes back, like a right click. On the main menu, Esc asks before quitting instead of quitting right away.
- **Full city and minimap screenshots.** F10 saves the whole city as one PNG, at the game's normal size and without the interface. Shift+F10 saves the minimap. Both are also in the File menu. A big city gives a picture of about 9000×4500 pixels.
- **City zoom with the mouse wheel**, from 50 % to 150 %, toward the cursor. A "Zoom" message shows the current level. The middle mouse button goes back to 100 %. Over the sidebar, the wheel still changes the building category. The starting zoom can be set in Options > Video. Saved games are not affected.
- **Unused nature sounds, on by default.** The game comes with recordings of birds, wind, crickets, frogs and wind chimes that it never actually played. Yongle now plays them now and then in the city, moving slowly around you. To turn them off, use Options > Audio > Unused nature sounds, or set `nature_sounds = off` in `[audio]`.
- **Master volume and mute** for all music and sounds (Options > Audio). The game's own volume settings are kept.
- **Skip the intro movie** (Options > General Settings).

### Changed

- **The display scale applies to every screen**, not just the city: menus, briefings and loading screens get bigger too. *Menu screens* now only sets the background around them (city, parchment or original), and so does *Loading screens* (framed or original).
- **Yongle's messages use the game's message boxes** at the top of the city, with errors in red like the game's.
- **New default speeds for new players**: 80 % game speed and 30 % scroll speed (the original defaults are 90 % and 60 %). If you have played before, your settings stay the same.
- **Yongle's files go to Documents when needed.** If the game folder needs administrator rights to write to (for example under `C:\Program Files (x86)`), Yongle's settings, log and screenshots now go to `Documents\My Games\Yongle` instead of Windows' VirtualStore. Your settings are copied there at the first start.
- **`emperor_engine.ini` is updated when you upgrade.** It gets the new version's descriptions and keeps your values. The old file is saved as `emperor_engine.ini.bak`. If the file is missing, it is created again.
- **The settings panel is now a debug panel** (Insert), for testing and for fixing the display if something goes wrong. All other settings are in Options.
- **Ctrl+arrow keys are free for your own bindings.** In the original game they scroll like the arrow keys alone; now they do nothing until you bind them in Options > Hotkeys. F6, F7 and F8 are no longer passed to the game.
- **No new ambient sounds while Yongle's windows are open**, the same as with the game's own dialogs.

### Fixed

- Full screen is no longer pushed up by the compatibility setting that GOG installs. Since 0.1.1, Yongle moved the window back each time; now it doesn't get moved at all.
- Alt+1 to Alt+5 crashed the game above 1024×768, because they also try to save a BMP screenshot the game can't make at larger sizes. The BMP is no longer saved. Calling back your companies works as before.
- The city no longer jumps forward for a moment after you close a window or the Pause menu.

### For bug reports

- The log now records how Windows shows the game's picture, and F12 reports include the latest changes, to help track down the rare black squares.

### Upgrade notes

- In `emperor_engine.ini`, `[display]` is now `[video]` and `[sound]` is now `[audio]`. The China map is now called the empire map (`empire_map` and so on), and some values of `menu_screens` and `loading_screen` were renamed. Your file is converted at the first start and keeps your values.
- Keys are in the new `[keys]` section. Each action can have two keys, separated by a comma.
- `present = original` is no longer offered in Options or the debug panel, because neither works with it. If your file has it, it becomes `display`. You can still set it by hand for troubleshooting.

## 0.1.3 (2026-11-02)

### Changed

- **The music and the sounds pause when you switch away** (Alt+Tab, clicking another window, minimizing) and go on where they were when you come back. The original game stops them all and starts another song when you return; set `background_sound = original` in the new `[sound]` section to keep that.
- **Ambient sounds no longer depend on your resolution and computer.** The game plays a random city sound once in about 300 passes of its main loop, so a fast computer at 1024×768 was very noisy (about one per second) and a large resolution far quieter (about one in four seconds). Now it is about one every two seconds whatever the resolution (`[sound] ambient_sounds = 0.5`; also 0.25, 0.75, 1.0, or `original`).
- **Direct3D 11 is always the default** (`renderer = auto`); Steam's FPS counter no longer makes it stop for seconds at a time. Yongle's own work and the graphics driver now run on the other processor cores, while the game stays on the one core the GOG release gives it (`[compat] cpu_affinity`, for troubleshooting only).
- **Screenshots no longer slow the game down** (F11, F12).
- **Output scaling can be switched at once**: `nearest`, `linear` (new) or `sharp_bilinear`, in Display options and the settings panel. `renderer = direct3d` now has sharp bilinear too.
- **Menus and loading screens**: a new `original` look (the whole 1024×768 picture at its own size, black around); the blur and brightness of the city behind the menus can be set (`background_blur`, `background_brightness`). The screens before a mission and the editors have parchment around them instead of the city you played last, since the next mission is usually on another map (your own `menu_background` picture is still shown there).
- **China map**: a scale of your own (`china_map_scale`, in percent) and the city as you left it behind the map (`china_map_background = city`).

### Fixed

- **Clicks on the sidebar or the top bar no longer reach the city.** While holding a building or a road, a click on a sidebar button could also build right under the sidebar, or under the top bar (since 0.1.0, whenever the smooth-scrolled view had stopped between two tiles). The cursor's tile and the construction preview now stop at the edge of the city as you see it.

### Upgrade notes

- `china_map_integer` is gone: if you had it `on`, the China map (China map = scaled) now fills the map area; use China map: scale to set the size you want. The old line is removed from `emperor_engine.ini` at the first start (the file as it was is kept as `emperor_engine.ini.bak`).
- `framed` and `black` in `loading_screen` / `menu_screens` are now called `scaled` and `scaled_black`; your file is updated at the first start (also kept as `.bak`).

## 0.1.2 (2026-10-30)

### Changed

- **Direct3D 9 when the Steam overlay is in the game.** Steam's in-game FPS counter made Direct3D 11 stop for about 2.5 seconds at a time, so `renderer = auto` (new in `[display]`) picked Direct3D 9 when the Steam overlay was loaded, at about 25 % fewer frames per second. (0.1.3 removes the cause and always uses Direct3D 11.)
- **Screenshots no longer freeze the game** (F11, F12; worst on laptops). Pictures are saved in the background, one at a time, at most six waiting.
- **No more jumping city when the computer cannot keep up.** When the game falls far behind, Yongle stops catching up on all the missed simulation steps at once; the game runs slower for a moment instead of skipping ahead.
- The log is limited: over 4 MB it is renamed to `ddraw_proxy.old.log` at the next start.
- The README is shorter; the known issues, the roadmap, building and the menu background are in [docs/](docs/).

### Fixed

- **Error logs show Yongle's function names.** In 0.1.0 and 0.1.1 the symbol table `ddraw.syms` did not match the DLL, so crash reports only had addresses.
- In a window, the picture is laid out again once you let go of the window's edge, not while you drag it.

### For bug reports

- The log records what runs alongside the game (overlays and recorders, the power plan, how much processor time the game gets) and samples long freezes.

## 0.1.1 (2026-10-25)

### Fixed

- **Full screen did not cover the screen on GOG installs**: the game sat about 30 pixels too high (the top bar was cut off) and the Windows taskbar stayed on top of it. GOG installs Emperor with a Windows compatibility setting (`DWM8And16BitMitigation`) that moves the game window up each time the game changes its display mode; Yongle now places its window past that setting and puts it back whenever it is moved off the screen. The setting itself is left as GOG installed it.

### Changed

- The log notes when a Windows compatibility setting is active.

## 0.1.0 (2026-10-25)

First public release, for *Emperor: Rise of the Middle Kingdom* (GOG, version 1.0.1.0). Use 0.1.1 or later instead: on GOG installs, 0.1.0 does not cover the whole screen.

- The game at your monitor's resolution and refresh rate, with the interface laid out for wide and high-resolution screens (display scale 100–250 % or Auto).
- Pixel-smooth scrolling and a steady game speed in large cities.
- Menus and the China map at their own size over a blurred backdrop; windowed mode (F5 / Alt+Enter).
- Yongle's settings in the game's own Display options, plus a settings panel (Insert).
