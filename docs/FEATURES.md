# Features

Back to the [README](../README.md). Most settings are in the Options window (F6, the Options menu in the city, or the main menu). All of them are also in `emperor_engine.ini`. See [Settings](../README.md#settings).

## Display

- **No display mode changes.** Your desktop resolution stays as it is. The game runs in a borderless full-screen window and is scaled up sharply (nearest pixels, with a one-pixel blend at the edges). You can also pick plain nearest pixels or smooth scaling (Options > Video > Scaling).

- **Smooth frame rate.** The picture updates at your monitor's refresh rate instead of the original's ~20 frames a second. The game's own timing (simulation, animations) doesn't change.

- **Any resolution.** The game runs at your screen's resolution divided by the display scale (100–300 % in 5 % steps, or *Auto*, which makes it 1080 pixels high on bigger screens, e.g. 1920×1080 on a 2560×1440 monitor). The smallest size is 1024×720. A scale that would make the game smaller is lowered to the largest one that fits: 150 % on a 1920×1080 screen, 200 % on 2560×1440 and 300 % on 3840×2160. From 720 to 767 pixels high, the sidebar's box with the minimap and the messages is a little shorter. The sidebar and top bar reach the edges of the screen, the city fills the rest, and dialogs are centered.

- **Every screen uses the display scale.** Menus, briefings and loading screens get bigger along with the city. They are shown in a frame instead of stretched, and only made smaller if they don't fit. Around the menus you can have a blurred, darkened picture of the last city you played (or a picture of your own, see [MENU_BACKGROUND.md](MENU_BACKGROUND.md)), the game's own panel pattern, a fret border with black around, or black like the original (*Menu screens*).

  ![The main menu over a blurred picture of the last city](../screenshots/main-menu.webp)

- **Empire map** at its normal size or bigger (to fit the screen, or by a percentage), centered over a blurred copy of itself or over your city. You can close the empire map with a right-click. If a city is selected, a right-click on the map itself deselects it first.

  ![The empire map at its normal size](../screenshots/china-map.webp)

- **Windowed mode**: F5 or Alt+Enter. You can move, resize and maximize the window, and the game adjusts to the new size. The window's size and position are remembered. You can also keep the mouse cursor inside the window.

- **Information window position.** You can choose where a building's information window opens: as in the original, in the center, or next to the cursor (default).

- **Game speed, pause and info below the side panel.** The space below the side panel shows the game speed in percent, with arrows to change it (10 to 100 %, as in the game's own speed options), and a button that pauses the game and lets it go on, like the P key. Under them, as far as the height allows: how many people are unemployed (or how many workers are needed), how many months away the nearest enemy army is, once the game has told you of it, or that enemies are in the city, and every hero of the mission with their mood; those who are angry, unhappy or neglected are in red. On a lower screen the titles go first, then the lines between the parts, then the row of the unemployed, then the heroes are counted by mood, and at last only how many are discontented. There is room for them when the game is drawn taller than about 820 pixels, for example 1536×864 or 1920×1080. Every screen with your city's side panel shows them (reports, companies, heroes, the empire map); they can be clicked on the city screen. The info is brought up to date while you are on the city screen. The panel around them uses the game's own carved frame. Options > General > Interface turns them off: the space is then plain leather.

## Options and keys

- **Options window.** A settings window that looks like the game's own dialogs, made from the game's panels, buttons and font. It has the game's settings (game speed, scroll speed, autosave, messages, music, speech and sound volumes) and Yongle's settings together, on General, Video and Audio pages. Open it with **F6**, from the Options menu in the city (General Settings, Video, Audio, Hotkeys, Difficulty), or from **Options** on the main menu. Hover over a setting to see what it does. *Restore defaults* resets only the section you are looking at. At the bottom of the General page is your version of Yongle, with a *Check for updates* button: it opens the page of the latest version in your browser, so you can compare the two. Yongle itself does not use the internet. If you change the resolution or display scale, the game asks "Keep this setting?" and switches back after 15 seconds if you don't answer. The game's own settings are still saved in the game's files, so they are the same without Yongle.

  ![The Options window, General page](../screenshots/options-window.webp)

- **Key rebinding** (Options > Hotkeys). You can change almost every key in the game (scrolling, rotating, speed, pause, building categories, overlays, bookmarks, army companies) and Yongle's own keys, with a main and an alternative key for each action. Click a key, then press the new one (Ctrl, Shift and Alt combinations work). Right-click a key to clear it. The mouse side buttons can be used too. If a key is already used, or the game needs it for itself, the window tells you instead of taking it. The default keys are the same as the original game, and the "Game paused" message shows your pause key.

  ![The Hotkeys window](../screenshots/hotkeys.webp)

- **Esc closes windows**, like a right click, including confirmation boxes. In the city, Esc cancels the building tool or the selected company first; otherwise it opens the **Pause menu** (Continue, Replay map, Load game, Save game, Delete game, Options, Exit to main menu, Exit game). The game is paused while the menu is open. On the menu screens, Esc goes back like a right click, and on the main menu it asks before quitting.

  ![The Pause menu](../screenshots/pause-menu.webp)

- **The File menu** has the same items, plus the two city screenshots: Replay map, Load game, Save game, Save city screenshot, Save minimap screenshot, Delete game, Exit to main menu, Exit game.

- **Load, save and delete window.** Load game, Save game and Delete game, from the File menu or the Pause menu, open a bigger window in the game's style. It shows 20 saved games at a time. The button at the bottom left sorts them newest first or by name, and the choice is remembered. Type in the box above the list to show only the names that contain what you typed. When saving, that box holds the name, starting with your city's name; the game asks before it saves over a file. Double-click a game to load it, or to save over it. On the right are the file's name and when it was saved, in your Windows date format. Names can be up to 50 letters long. Delete moves the file to the Windows Recycle Bin without asking; if Windows would not keep it there, the file is not deleted. Cancel from the Pause menu goes back to it. Saved games stay in the game's own folder. The list shows Yongle's saves (`.svx`) and the original game's (`.sav`).
- **You can open saved games whose file names are in any language.** In the load, save and delete window, every saved game is listed by its file name, whatever language Windows is set to. You can load, overwrite, export and delete it. The original game showed some of these names with question marks and couldn't open the files. The game's own fonts only have English and Western European letters. To show other letters, such as Chinese, Japanese or Polish, this window uses the font of any language pack in your `languages` folder, whichever language you play in. If you don't have a language pack with a letter, you see an empty box in its place, but you can still load the save. In the name box, you can still type only English letters and some accented ones, but you can give a save any other name by renaming its file in Windows. For a new save, the window suggests the English name of your city, even if you play in another language.

- **Preview of the selected saved game.** In the load, save and delete window, the right side shows the selected game below its name and save time: its map, drawn as the side panel's small map draws it and turned the way the city was turned when it was saved (without walkers, soldiers or the view frame), then the city's name, the campaign's name, the date, and the population and funds with the game's own icons. The file is read in the background a moment after you select it; "Reading..." shows only when that takes longer than half a second, and a file that is not a saved game of this version shows "No preview for this file." The boxes for the name and the filter take Ctrl+A (select everything), Ctrl+C, Ctrl+X and Ctrl+V, and Ctrl+Insert, Shift+Delete and Shift+Insert, with the Windows clipboard; letters the game's names can't hold are left out when you paste.

- **You can export your saves for the original game.** Yongle saves in its own format (`.svx`), which the original game can't open. Open the load window, select a save and click **Export for the original game**. Yongle writes a `.sav` copy to the same folder and keeps the `.svx` file. It asks first if there is already a `.sav` with that name. When a save can't be exported, the text on the button is red. Point at the button to see why. See the [FAQ](FAQ.md#are-my-saved-games-safe-can-i-go-back-to-the-original-game).

- **Difficulty and auto defend.** The game has both, but its own menus never let you change them. While you play a city alone, they are in Options > General > Difficulty, and the Options menu has Difficulty and Auto defend too.
  - *Difficulty* changes at once, one level at a time, as the game itself does it. The mission's result counts the lowest difficulty you played it at: once you lower it, raising it again later does not change that.
  - *Auto defend* is the game's own Auto Combat: when enemies come, your soldiers gather and march out by themselves, and some time after the enemies have left they go back to their forts. The army panel shows "Auto Combat On" while it is on. It can't be changed while enemies are attacking.
  - Both are saved in the game's own files and saved games, as the game keeps them. The game without Yongle has no switch for auto defend: **turn it off before you remove Yongle**, or it stays on.

- **Replay map starts your mission or your Open Play city again from the beginning.** In Open Play, the original game only opened the options window again, with its default settings. Now the same city starts again with the settings you first chose. If you chose Random City and have added or removed maps of that city since, you may get a different map. Some campaign missions are set in the city you built in an earlier mission. In the original game, if you won such a mission and then replayed it from an older save, you could get the city from the end of the mission, not the start. Yongle now keeps a copy of the save from the start of each of these missions and replays the mission from there. For missions you started before this version, there may be no copy. If a mission can't be replayed, a message says what is missing (a campaign file, a city map file or the save of the city the mission starts with), and you stay in your city, or on the screen after the lost mission. The copies are in the same folder as your saved games. Their names begin with `start_` and end in `.svc`, and the load window doesn't show them. Deleting the player in the game deletes them too. You can also delete them yourself, but then you may not be able to replay those missions.

- **Autosave settings** (Options > General, after the game's own Autosave switch). *How often*: every 1, 2, 3, 6 or 12 months (6, twice a year, is the original). *How many*: 2 to 10 autosaves (default 5). They are numbered: `autosave_history_1.svx` (or `autosave_1.svx` outside a campaign) is always the newest, `_2` the one before it, and the oldest one past the number is deleted, so the half of the year no longer decides which file is written. *Resume Campaign* opens the newest. The save at the start of a mission keeps its name, `autosave_replay.svx`, and its older copies are `-old1`, `-old2` and so on. You can export them for the original game like your own saves.

- **New players start at 80 % game speed and 50 % scroll speed** (the original defaults are 90 % and 60 %), which work better with smooth scrolling. If you have played before, your settings stay the same.

- **Intro movie**: play it (default) or skip it (Options > General Settings). The game's own files are not changed.

## Gameplay feel

- **Smooth scrolling.** The city scrolls pixel by pixel and eases in and out. Each scroll speed setting has its own steady speed, the same on every computer, from slow at 10 % to fast at 100 %.
- **Drag scrolling.** Hold the middle mouse button over the city and move the mouse: the city follows it. The cursor is hidden while you drag and comes back where you pressed. A click without moving still goes back to 100 % zoom. You can turn it off in Options (*Drag scrolling*).
- **Edge scrolling width.** How close to the edge of the screen the cursor has to be to scroll the city: 1 pixel as in the original, up to 20, or 0 to scroll only with the keys and the mouse (Options, *Edge scrolling: width*).
- **City zoom.** Turn the mouse wheel over the city to zoom out and see more, or zoom in to see it bigger, in steps of 25 % from 50 % to 150 % (less on small maps, so the view stays inside the map). A "Zoom" message at the top shows the current level. The spot under the cursor stays in place, and the zoom is animated when smooth scrolling is on. The middle mouse button goes back to 100 %. Over the sidebar, the wheel still changes the building category. Clicking, building, selecting and sounds all work at any zoom, and the sidebar and menus keep their size. You can set the zoom the game starts with (*Starting city zoom* in Options > Video); zooming with the wheel is not saved, and saved games are not affected. Zooming out is slower, because the game has more of the city to draw.

  ![The city zoomed out to 50 %, with the zoom message](../screenshots/city-zoom.webp)

- **Colorblind mode.** While you place a building, the original shows green where you can build, yellow where you can build but the feng shui is poor, and red where you can't build. With color blindness, these can look the same. With Colorblind mode on (Options > Video > City), they are blue, orange with stripes, and dark gray. The tiles that large monuments mark are darker blue or light gray. Off by default. Nothing else in the game changes color.

  ![Colorblind mode: blue where you can build, dark gray where you can't](../screenshots/colorblind.webp)
  ![Colorblind mode: orange with stripes where the feng shui is poor](../screenshots/colorblind-feng-shui.webp)

- **Steady game speed.** In the original, a big city at a high resolution runs slower, because the simulation waits for the drawing. Yongle catches up on the missed simulation steps (like Augustus), so the game runs at the speed you set at any resolution. Time spent in a window or the Pause menu is not caught up, so the city doesn't jump when you close it.
- **Predictable 100 % speed.** In the original, 100 % runs as fast as your computer can draw. By default Yongle limits it to a steady speed, one step above 90 % (you can switch back to the original).
- **The city keeps running while you scroll** (the original pauses it; you can switch this back).
- **Old messages are deleted automatically when the message list is full.** The game keeps at most 1,000 messages. Once the list is full, the original drops every new message, so requests, tributes and other news never appear. Yongle removes the oldest message instead, so the list always has the newest 1,000. A message whose window has not opened yet, the one you have open, and the tutorial's messages are never removed. Nothing is shown when this happens. You can switch back to the original in Options > General > Messages (*Full message list*).
- **Your cities are no longer limited to 4,000 buildings.** The original game stops at 4,000 buildings, and at about 2,000 people and animals out on the map at once. Each piece of a farm field or a wall counts as a building. Yongle has room for 16,000 buildings and about 8,000 people and animals, so you will normally run out of land first. The higher limits change nothing until your city goes past the original ones. After that, the city can't be exported for the original game, even if you make it smaller again.
- **Loading a city brings back lost room for people and animals.** The original game has room for 1,999 people and animals on the map at a time, and some of that room can be lost for good while you play: in the saved games we checked, up to 4 % of it was gone. Yongle makes it free again every time you load a city or start a mission. This fix is always on.
- **Animations keep playing after Windows has run for about 25 days.** In the original, many animations stand still if you start the game after Windows has run that long without a restart. The blinking cursor in text boxes doesn't show either, and holding down an arrow button next to a number counts only one step. With Yongle, these all work normally. This fix is always on.

## Sound

- **Master volume and mute** for all music and sounds (Options > Audio). The game's own volume settings are kept.
- **Music and sounds pause when you switch away** (Alt+Tab, clicking another window, minimizing) and continue where they left off when you come back. The original stops them and starts a different song (you can switch back to that).
- **Ambient sounds at a steady rate**, about one every two seconds on any computer and at any resolution. In the original, the rate depends on how fast the game runs (you can switch back to that).
- **Unused nature sounds.** The game comes with recordings of birds, wind, crickets, frogs and wind chimes that it never actually played. Yongle plays them now and then in the city, about every 30 seconds. Each one fades in, moves around you and fades out, as the game designed it for 3D sound, recreated in stereo. The Ambient sounds slider also sets their volume. On by default; you can turn them off in Options > Audio > Nature sounds.

## Languages

- **You can play in another language and switch without restarting the game.** The Language setting is at the top of Options > General > General when there is at least one usable language pack in the `languages` folder next to the game. It lists each pack by its language's own name. You can switch even in the middle of a city; the text changes when you close the window. *Auto*, the default, uses the same language as Windows if there is a pack for it, and English if not. If a pack can't be used, nothing changes; if loading it fails partway through, the text goes back to English. A message tells you, and in the rare case that English can't be loaded either, it asks you to save and restart the game. No language pack is included yet.
- **A language pack is a folder with translated text files.** They go in `languages\<code>\` next to Emperor.exe, with the same names as the English ones: `EmperorText.eng`, `EmperorMM.eng` and `Model\EmperorEventmsg.txt`. Any of them can be left out; that file stays English. The folder also needs a `pack.ini` file containing `[pack]`, `format = 1` and `name = <the language's name>`. Yongle compares each file with the English file in the game folder, so keep the English files there. If its groups or the number of lines in them don't match, the whole file stays English, and `ddraw_proxy.log` says why. In `EmperorEventmsg.txt`, only the messages that are missing stay English. The text in these files can only have Western European letters (the Windows-1252 code page). If the pack has its own fonts in its folder, the text can also have Chinese characters, and is saved in UTF-8. Languages such as Polish aren't supported yet. A pack you add while the game is running appears the next time you start it. Keep group 53 of `EmperorText.eng` unchanged: its lines are the file names of the game's automatic saves (such as `autosave_1.sav`), not text, and Yongle doesn't protect them yet. If they are changed, the automatic saves get the changed names. If a name has characters Windows can't use in a file name, the game can't make that save and shows "Unable to save!".
- **Yongle can check a language pack for you.** Write `check = on` in the `[pack]` part of its `pack.ini`. Each time the pack is loaded, Yongle writes a report into the pack's `check` folder, with the lines that are missing, wrong, out of date (the English text has changed since) or too long. It measures the length in the Options and Hotkeys windows, the Pause menu and the messages at the top of the city view. The folder also gets files with every line and the English text, for you to fill in. [Making a language pack](LANGUAGE_PACKS.md) explains all of it.
- **A Credits button shows who translated your language packs.** It is in Options > General when at least one of your packs names its translators.
- **Accented letters show the right letter and line up with the others.** In the original game, some fonts show the wrong letter for some accented letters, such as à and â, and accented letters sit a few pixels too high or too low. Yongle fixes both. Other letters and signs, such as ã, Ç and curly quotation marks, are missing from the game's fonts. Yongle makes them from parts of the letters and signs that the fonts do have, such as the tilde of ñ for ã. These fixes are for the English edition of the game. In other editions, the letters look the same as without Yongle.

## Screenshots and tools

- **Full city screenshot** (F10, or File > Save city screenshot). Saves the whole city, as far as you can scroll, as one PNG at the game's normal size, without the interface, whatever the zoom. A big city gives a picture of about 9000×4500 pixels. The game pauses for a moment while the city is drawn, and the file is saved in the background while you keep playing.

  ![A whole city saved with F10 (reduced)](../screenshots/city-full.webp)

- **Minimap screenshot** (Shift+F10, or File > Save minimap screenshot), twice the size of the minimap by default.

  ![A minimap saved with Shift+F10](../screenshots/minimap.webp)

- **F11** saves a screenshot of the game to `shots\`. Messages like "screenshot saved" or the zoom level appear in the game's own message boxes.
- The game's own **Alt+1 to Alt+5** BMP screenshots are not saved, because the game can't make them above 1024×768 (calling back your companies works as usual). With `backend = system`, where the game runs at its own sizes, they are saved as before.

- **F12** writes a problem report (a mark in the log, screenshots, statistics, recent display changes) to attach to bug reports.

- **Debug panel** (Insert): settings for testing and for fixing the display if something goes wrong, plus the folder where Yongle keeps its files. "Show all settings" lists everything else.

- **Error details in the log.** If something goes wrong, the log (`ddraw_proxy.log`) shows where, with function names and source lines (from `ddraw.syms`).

- **The Campaign Creator** (`EmperorEdit.exe`, the game's separate editor) works as before.
