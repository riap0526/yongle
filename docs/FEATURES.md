**English** | [繁體中文](zh-TW/FEATURES.md) | [简体中文](zh-CN/FEATURES.md)

# Features

Back to the [README](../README.md). Most settings are in the Options window (F6, or Options on the main menu). All of Yongle's settings are also in `emperor_engine.ini`. See [Settings](../README.md#settings).

[Video](#video) · [Interface](#interface) · [Controls](#controls) · [Audio](#audio) · [Saves](#saves) · [Gameplay](#gameplay) · [Languages](#languages) · [Screenshots and troubleshooting](#screenshots-and-troubleshooting)

## Video

- **No display mode changes.** Your desktop resolution stays as it is. The game runs in a borderless full-screen window, and the picture is scaled up sharply. You can choose other ways to scale it (*Scaling* in Options > Video).

- **Any resolution, and a display scale that makes everything larger.** The game is drawn at your screen's resolution divided by the display scale (100 to 300%). For example, 200% on a 3840×2160 screen draws the game at 1920×1080, with everything twice as large. On screens more than 1080 pixels high, *Auto* draws the game 1080 pixels high. You can also choose a resolution yourself (*Resolution* in Options > Video). The smallest size is 1024×720. The side panel and the top bar reach the edges of the screen, and the city fills the rest.

- **Menus, briefings and loading screens get larger.** They are shown in a frame instead of stretched. Around them you can have a blurred picture of the last city you played, [a picture of your own](MENU_BACKGROUND.md), a border or pattern from the game, or black (*Menu screens* in Options > Video).

  ![The main menu over a blurred picture of the last city](../screenshots/main-menu.webp)

- **The empire map is shown at its normal size or larger**, over a blurred copy of itself or over your city (Options > Video). A right-click closes it. If a city is selected, a right-click on the map only deselects it.

  ![The empire map at its normal size](../screenshots/china-map.webp)

- **Windowed mode** with F5 or Alt+Enter. You can resize and maximize the window, and its size and position are remembered. You can also keep the mouse cursor inside it (*Window: keep the cursor inside* in Options > Video).

- **You can zoom the city with the mouse wheel**, from 50 to 150%. At 50%, everything looks twice as large; at 150%, you see more of the city at once. A click with the middle mouse button goes back to 100%. You can build and click at any zoom. On small maps, you can't zoom out as far. When you zoom out, the FPS is lower, because the game has more to draw. The zoom is not saved, but you can set the one the game starts with (*Starting city zoom* in Options > Video).

  ![The city zoomed in to 50%, with the zoom message](../screenshots/city-zoom.webp)

- **A smooth frame rate.** The picture updates at your monitor's refresh rate, instead of about 20 times a second as in the original. The game itself does not run faster.

- **Animations keep playing after Windows has run for about 25 days.** In the original, many animations stand still if Windows has run that long without a restart when you start the game. The text cursor and the arrow buttons next to numbers also have problems. With Yongle, these all work normally.

- **Colorblind mode** (Options > Video > City). While you place a building, the original shows green where you can build, yellow where you can build but the feng shui is poor, and red where you can't build. With this mode on, they are blue, orange with stripes, and dark gray, which are easier to tell apart. Under large monuments, the original also marks some tiles in dark green or dark red. These are dark blue or light gray. It is off by default.

  ![Colorblind mode: blue where you can build, dark gray where you can't](../screenshots/colorblind.webp)
  ![Colorblind mode: orange with stripes where the feng shui is poor](../screenshots/colorblind-feng-shui.webp)

- **You can skip the intro movie** (*Intro movie* in Options > General). The game's own files are not changed.

## Interface

- **Game speed, pause and info below the side panel**, when the game is drawn taller than about 820 pixels (at 1920×1080, for example). As far as there is room, you see how many people are unemployed or how many workers you need, how far away the nearest enemy army is (once the game has told you about it), and the mood of the mission's heroes. You can turn this off in Options > General > Interface.

- **An Options window in the game's own style**, with the game's settings and Yongle's together. Open it with **F6**, from the main menu, or from the Options menu in the city. Point at a setting to see what it does. *Restore defaults* resets only the section you are looking at. When you change the resolution or display scale, the game switches back after 15 seconds unless you choose to keep it. *Check for updates* opens the page of the latest version in your browser; Yongle itself does not use the internet.

  ![The Options window](../screenshots/options-window.webp)

- **You can choose where a building's information window opens**: next to the cursor (the default), in the center, or as in the original (*Building info window* in Options > General).

## Controls

- **You can change almost every key** in Options > Hotkeys, with a second key for each action. Click a key, then press the new one. Combinations with Ctrl, Shift and Alt work, and so do the side buttons of the mouse. Right-click a key to clear it. The game's own keys start out the same as in the original.

  ![The Hotkeys window](../screenshots/hotkeys.webp)

- **Esc closes windows and opens a Pause menu.** In the city, Esc first cancels the building tool or lets go of the selected company. If there is nothing to cancel, it opens the Pause menu, where you can load, save, replay the map, open the Options window or exit. In a confirmation box, Esc means No.

  ![The Pause menu](../screenshots/pause-menu.webp)

- **Smooth scrolling.** The city scrolls pixel by pixel, and starts and stops gently. Each scroll speed setting is the same on every computer.

- **You can drag the city with the middle mouse button.** Hold it over the city and move the mouse, and the city follows. You can turn this off (*Drag scrolling* in Options > General).

- **You can set how close to the edge of the screen the cursor needs to be to scroll the city** (*Edge scrolling: width* in Options > General): from 0 to 20 pixels (1 in the original). With 0, only the keys and dragging scroll the city.

- **The city keeps running while you scroll.** The original stops it. You can switch back (*Simulate while scrolling* in Options > General).

## Audio

- **Master volume and mute** for all music and sounds (Options > Audio). The game's own volume settings are kept.

- **Music and sounds pause when you switch to another program**, and continue where they left off when you come back. The original stops them and starts a different song. You can switch back to that (*When switched away* in Options > Audio).

- **Ambient sounds at a steady rate**, about one every two seconds on any computer. In the original, the rate depends on how fast the game runs. You can switch back to that (*Ambient sounds: how often* in Options > Audio).

- **Nature sounds that the original never played.** The game comes with recordings of birds, wind, crickets, frogs and wind chimes, but it never used them. Yongle plays one about every 30 seconds. Each one fades in, moves around you and fades out, as in the game's own sound design. You can turn them off (*Nature sounds* in Options > Audio).

## Saves

- **A bigger window for loading, saving and deleting games.** It shows 20 saves at a time, newest first or by name. In the load window, type part of a name to find a save, and double-click it to load it. The game asks before it saves over an existing file. Names can be up to 50 letters long, and you can copy and paste them. Delete doesn't ask first, but the file goes to the Windows Recycle Bin. If Windows can't keep it there, it is not deleted.

- **You see what is in a save before you load it.** The window shows the map, name, date, population and funds of the city in the save, and its campaign.

  ![The load window, with a preview of the selected save: its map, city name, campaign, date, population and funds](../screenshots/save-preview.webp)

- **You can open saves with file names in any language.** The original game couldn't open some of them. In the list, letters such as Chinese ones show as empty boxes if you don't have a language pack with those letters, but you can still load the save. You can type Chinese names for your saves with your Windows input method, and paste names in any language.

- **You can export your saves for the original game.** Yongle saves in its own format (`.svx`), which the original game can't open. In the load window, select a save and click **Export for the original game**. This makes a `.sav` copy in the same folder. Some saves can't be exported, for example if the city has ever gone past the original game's limits; point at the button to see why. The [FAQ](FAQ.md#are-my-saved-games-safe-can-i-go-back-to-the-original-game) explains how to go back to the original game.

- **If a save can't be opened, a message gives the likely reason.** The [FAQ](FAQ.md#the-game-says-it-cant-open-a-save-what-can-i-do) says what you can do about each one.

- **You can choose how often the game autosaves and how many autosaves it keeps** (Options > General > Autosave): every 1, 2, 3, 6 or 12 months of game time (every 6 in the original), and 2 to 10 autosaves (5 by default). Autosaves are numbered: `_1` is the newest, `_2` the one before it, and so on. When there are more, the oldest is deleted. *Resume Campaign* opens the last save you made yourself or the last autosave from a campaign, whichever is newer.

- **Replay map starts your mission or your Open Play city again from the beginning.** In Open Play, the original game only took you back to the Open Play options, with the default settings. Now the same city starts again with the settings you first chose. (If you chose Random City, you may get a different map when you have since added or removed maps of the city that the game picked.) Some campaign missions are set in a city you built earlier. When you replayed one of them, the original could give you the city from the end of the mission. Yongle keeps [copies of the saves](FAQ.md#where-are-yongles-files) from the start of these missions, so you get the right city. For missions you started with Yongle 0.3.0 or earlier, or without Yongle, there may be no copy. If a mission can't be replayed, a message says what is missing, and you stay where you are.

## Gameplay

- **The game's limits are raised, so your cities can grow much larger.** You will normally run out of land before you reach the new limits:
  - Buildings: 16,000 (was 4,000). Each piece of a farm field or a wall counts as a building.
  - People and animals out on the map at once: about 8,000 (was about 2,000).
  - Walker routes: about 4,000 (was about 1,000). Everyone on their way to a certain place, such as people moving in or making deliveries, uses a route. In the original, once all the routes were in use, nobody else could set out.
  - The army limit (100, including enemies) is unchanged, to keep the game balanced. You can have up to 12 armies, one for each fort.

  Once your city has gone past the original limits, it can't be exported for the original game, even if you make it smaller again.

- **Loading a city brings back lost room for people and animals.** In the original, part of the room for people and animals can be lost for good while you play. In the saves we checked, up to 4% of it was gone. Yongle brings it back every time you load a city or start a mission.

- **Steady game speed.** In the original, a big city at a high resolution runs slower than the speed you set, and 100% is as fast as your computer can go. With Yongle, the game keeps the speed you set, and 100% is one step above 90%. You can switch both back in Options > General. New players start at 80% game speed and 50% scroll speed. If you have played before, your settings stay the same.

- **You can change the difficulty and auto defend.** The game has both, but its own menus never let you change them. While you play a city, they are in the Options window (Options > General > Difficulty) and in the Options menu at the top of the screen.
  - *Difficulty* changes at once. The mission's result is based on the lowest difficulty you played it at, even if you raise it again later.
  - With *Auto defend*, your soldiers gather and march out by themselves when enemies come, and go back to their forts some time after the enemies have left. You can't change it while enemies are attacking. The original game has no switch for it. **Before you remove Yongle, turn auto defend off, save your city, and then export that save**, or auto defend stays on in that city.

- **Old messages are deleted automatically when the message list is full.** The game keeps at most 1,000 messages. When the list is full, the original drops every new message, so you no longer see requests, tributes and other news. Yongle deletes the oldest message instead, but never a tutorial message, one that you have open, or one that is still waiting to be shown. You can switch back to the original (*Full message list* in Options > General > Messages).

## Languages

- **You can play in another language and switch without restarting the game.** No language pack is included yet. To add a pack, put it in the `languages` folder next to `Emperor.exe` (make the folder if there is none), and keep the game's own English files. The game finds a new pack the next time you start it. Then choose the language at the top of Options > General. You can also switch in the middle of a city. Without a language pack, there is no language setting. *Auto*, the default, uses the language of Windows if there is a pack for it, and English if not. Text without a translation stays in English. *Credits*, also in Options > General, shows who translated your packs and who reported bugs or suggested improvements.

- **You can make a language pack yourself.** [Making a language pack](LANGUAGE_PACKS.md) explains how, and which languages can be shown. Yongle can also check your pack and list the lines that are missing, wrong, out of date or too long.

- **Accented letters show the right letter and line up with the others.** The original game's fonts show the wrong letter for some of them, such as à and â, and place them a few pixels too high or too low. Yongle fixes both, and adds letters and signs that the fonts don't have, such as ã, Ç and curly quotation marks. This only works with the English edition of the game.

## Screenshots and troubleshooting

- **You can take a screenshot of the whole city** with F10, or File > Save city screenshot. It is saved at the game's normal size, without the interface, whatever the zoom. The game stops for a moment while it is drawn.

  ![A whole city saved with F10 (reduced)](../screenshots/city-full.webp)

- **You can take a screenshot of the minimap** with Shift+F10, or File > Save minimap screenshot. It is twice the size of the minimap by default.

  ![A minimap saved with Shift+F10](../screenshots/minimap.webp)

- **You can take a screenshot of the game** with F11. All three kinds are saved in the `shots` folder. The game's own screenshots with Alt+1 to Alt+5 are not saved, because the game can't make them above 1024×768. Alt+1 to Alt+5 still select your army groups.

- **Tools for when something goes wrong.**
  - **F12** saves a problem report to attach to a bug report: screenshots, a mark in the log, and information about the display.
  - The **debug panel** (Insert) has settings for testing and for fixing the display, and shows the folder where Yongle keeps its files.
  - The **log** (`ddraw_proxy.log`) shows where in the program an error happened.
