**English** | [繁體中文](zh-TW/FAQ.md) | [简体中文](zh-CN/FAQ.md)

# FAQ

Back to the [README](../README.md).

**[About Yongle](#about-yongle)**

- [Is there a macOS or Linux version?](#is-there-a-macos-or-linux-version)
- [Which versions of Emperor does Yongle work with?](#which-versions-of-emperor-does-yongle-work-with)
- [Can I type Chinese in the game?](#can-i-type-chinese-in-the-game)
- [Can I play on an older version of Windows?](#can-i-play-on-an-older-version-of-windows)
- [Are my saved games safe? Can I go back to the original game?](#are-my-saved-games-safe-can-i-go-back-to-the-original-game)
- [The game says it can't open a save. What can I do?](#the-game-says-it-cant-open-a-save-what-can-i-do)
- [The original game looks zoomed in without Yongle. What can I do?](#the-original-game-looks-zoomed-in-without-yongle-what-can-i-do)
- [Does Yongle change how the game plays?](#does-yongle-change-how-the-game-plays)
- [Does multiplayer work? And the Campaign Creator?](#does-multiplayer-work-and-the-campaign-creator)
- [Can I use Yongle together with cnc-ddraw, dgVoodoo or another ddraw.dll?](#can-i-use-yongle-together-with-cnc-ddraw-dgvoodoo-or-another-ddrawdll)
- [Is there a version for the other Impressions city builders?](#is-there-a-version-for-the-other-impressions-city-builders)

**[Display and settings](#display-and-settings)**

- [The text is too small on my screen. Can it be larger?](#the-text-is-too-small-on-my-screen-can-it-be-larger)
- [Why don't the menus have a full-screen background?](#why-dont-the-menus-have-a-full-screen-background)
- [The screen looks wrong after I changed a setting. How do I undo it?](#the-screen-looks-wrong-after-i-changed-a-setting-how-do-i-undo-it)
- [How do I skip the intro movie?](#how-do-i-skip-the-intro-movie)
- [Why Direct3D 11 by default?](#why-direct3d-11-by-default)
- [How do I switch the renderer?](#how-do-i-switch-the-renderer)

**[Files and the log](#files-and-the-log)**

- [Where are Yongle's files?](#where-are-yongles-files)
- [What is the log for, and what is in it?](#what-is-the-log-for-and-what-is-in-it)
- [I updated from 0.1.3 or earlier and my game is under Program Files](#i-updated-from-013-or-earlier-and-my-game-is-under-program-files)

## About Yongle

### Is there a macOS or Linux version?

Not for now. Yongle works inside the original Windows `Emperor.exe`, so it runs where that runs. Native macOS and Linux versions are a long-term goal, for after we have rewritten enough of the game that Yongle no longer needs the original `Emperor.exe`. This is a goal, not a promise.

- **Linux:** a player reports that the game with Yongle works through **Proton** (for example by adding the GOG game to Steam as a non-Steam game, or with a launcher such as Heroic that uses Proton or Wine).
- **macOS:** no reports yet. Tools that run Windows games on a Mac in the same way as Proton, such as **CrossOver** (Wine-based), may work. If you try one, please tell us how it went.

### Which versions of Emperor does Yongle work with?

Yongle is made and tested with the **English GOG release**, version 1.0.1.0 (the `Emperor.exe` SHA256 is in the [README](../README.md#requirements)). GOG only sells the English edition. Other languages were only sold on the original retail CDs; those editions, and other releases, have not been tested: Yongle may work with them, but it may have problems, or some of its features may not work.

To play the English edition in another language, you need a language pack. None is included yet, but you can [make one yourself](LANGUAGE_PACKS.md). A language pack doesn't change the speech or the videos. If you also own the game in another language, we plan to let you use the speech and the videos from your own copy in the next version.

With any `Emperor.exe` other than the tested one, Yongle shows "Untested Emperor.exe" at the top of the screen for 20 seconds at the start, and the log says which exe it is. Before changing the game, Yongle also checks that it knows the parts of `Emperor.exe` it is about to change. If it doesn't, it makes none of its game changes: you get the original game at its own 1024×768, shown in Yongle's window, and the log says so at the start. If you have another version, please tell us how it went, with the log.

**Use an unmodified `Emperor.exe`.** An exe changed by another tool, such as a widescreen patch, may stop Yongle from working, or cause problems: Yongle only checks the parts it changes itself, not everything such a tool may have changed. Even if everything else works, the larger limits and Yongle's own save format only work with the tested `Emperor.exe`. With any other, your cities have the original game's limits, such as 4,000 buildings. The game then saves `.sav` files, as it does without Yongle, and your `.svx` saves can't be opened with that exe. If you have used such a tool, restore the original exe (for example by reinstalling or verifying the game in GOG Galaxy) before installing Yongle.

### Can I type Chinese in the game?

Yes, for the names of your saves. When you save a game, type the name with your Windows input method. It also works in the filter box of the windows for loading and deleting: type part of a name to find a save. You can also paste text in any language into these boxes with Ctrl+V.

You can't type Chinese yet when you name a new player: that name can only have English letters, numbers and some accented letters.

To see the Chinese characters, you need a language pack with a Chinese font in your `languages` folder, even if you play in English. So far, Yongle doesn't come with one. Without one, you see an empty box for each character, but the file still gets the name you typed, and you can load the save.

We have tried this with Microsoft's input methods for Traditional Chinese (Bopomofo), Simplified Chinese (Pinyin) and Japanese. Others, such as Korean ones, use the same code in the game, but we haven't tried them, so please tell us if yours doesn't work. To see Japanese or Korean characters, you need a language pack with a font that has them.

### Can I play on an older version of Windows?

Yongle is made for Windows 10 and 11, but we have only tested it on Windows 11. In theory it can also start on Windows 7 SP1 and 8.1, and on 32-bit Windows, but we haven't tested those either:

- **Windows 7 and 8.1** need Microsoft's **Universal C Runtime** update (KB2999226) first; without it `ddraw.dll` cannot load and the game does not start (delete `ddraw.dll` to play without Yongle again).
- Some newer display features are only in Windows 10 and later. On older versions, Yongle uses what Windows has instead, or leaves the feature out.
- **32-bit Windows** gives the game less memory, so a full city screenshot of a very large city may not be possible (you get a message instead).

You are welcome to try. We may not be able to help if Yongle does not start on these versions; if it runs, please report problems in the game as usual (see [Reporting problems](../README.md#reporting-problems)).

### Are my saved games safe? Can I go back to the original game?

Yes. The original game can't open the files Yongle writes, and they don't appear in its load window. Before you go back, export the saves you want to play in the original game.

Yongle opens the original game's saves, maps and campaigns, and opening one does not change it. When you save, Yongle writes its own kind of file, and its name ends in `.svx`. If you save under the name of an original save (`.sav`), the old file goes to the Recycle Bin.

If you turned on *Auto defend* in a city, turn it off there and save the city before you export it. The original game has no switch for it.

To go back to the original game:

1. In Yongle, open the load window, select a save you want to keep and click **Export for the original game**. Yongle writes a copy that ends in `.sav` to the same folder, and the original game can open it. Do this for each save you want to keep.
2. Close the game and delete `ddraw.dll`. If the original game then looks zoomed in, see [what you can do](#the-original-game-looks-zoomed-in-without-yongle-what-can-i-do). If you played the original game in a window before you installed Yongle, it now starts in full screen, because Yongle sets it that way. To go back to a window, press F5, then close the game and start it again. Until you restart the original game, most of its window may stay black.

If you are in the middle of a campaign, finish it before you remove Yongle. Some missions go back to a city you built in an earlier mission. If you won that earlier mission with Yongle, its city can't be exported, and the original game returns to the campaign menu instead of starting the new mission.

Some saves can't be exported. For those, the text on the button is red. Point at the button to see why. A city that has ever gone past the original game's limits can't be exported, even if you make it smaller again.

The exported file is a copy of the city at that moment. If you save under the same name in Yongle again, that copy goes to the Recycle Bin, so export the save again when you need it. If you export an autosave, give the `.sav` copy a name of your own in Windows. Otherwise, Yongle renumbers it together with that autosave and later deletes both, without using the Recycle Bin.

The exported copy has the same name as the save. If the name has characters your Windows isn't set up for, such as Chinese ones on an English Windows, the original game may not be able to open the copy. In that case, rename the copy in Windows and use only English letters.

Please don't rename a `.svx` file to `.sav`. The original game can't read it and crashes.

### The game says it can't open a save. What can I do?

The message gives the likely reason. Nothing in the save file is changed.

- **"This save is damaged":** part of the file is missing or wrong, for example because it wasn't copied completely. Load an older save or an autosave. If you have a copy of the file somewhere else, use that one.
- **"This save is from a newer version":** install the latest version of Yongle.
- **"Another program may be using it":** a backup or sync program, for example, may have the file open. Wait a moment, or close that program, and try again.
- **"The disk may be full":** free some space on the disk that the game is on, and try again.
- **"This city is too large":** the city is larger than the original game allows, and Yongle's larger limits aren't working. Restart the game and try again. If that doesn't help, please [report it](../README.md#reporting-problems), with the log.
- **"Please restart the game":** something went wrong in Yongle. Restart the game and load the save again. Please report this too.

### The original game looks zoomed in without Yongle. What can I do?

When the display scale in Windows is above 100% (Settings > System > Display), Windows enlarges old programs. Part of the original game's picture can then be cut off. This doesn't happen with Yongle. For the original game, you can change it in Windows:

1. In the game's folder, right-click `Emperor.exe` and choose **Properties**.
2. Open the **Compatibility** tab and click **Change high DPI settings**.
3. Tick **Override high DPI scaling behavior**, and choose **Application** in the list below it.
4. Click **OK** in both windows, and start the game again.

You don't need to undo this if you use Yongle again later.

### Does Yongle change how the game plays?

Very little so far: Yongle fixes some of the original game's bugs, and cities can have more buildings, and more people and animals on the map at once, than the original game allows. Until a city goes past the original limits, the higher ones change nothing. Once a city has gone past the original limits, you can't export it for the original game anymore, even if you make it smaller again (see [Are my saved games safe?](#are-my-saved-games-safe-can-i-go-back-to-the-original-game)). Options also lets you change the game's own difficulty and auto defend, which the game has but never lets you change (see [FEATURES](FEATURES.md)). The other changes are about the display, the sound and the controls. Later, guided by what players ask for, Yongle may add gameplay improvements, closer to what Augustus does for *Caesar III* than to a strictly faithful remake. They would be options you choose.

### Does multiplayer work? And the Campaign Creator?

Multiplayer is currently not supported. On the main menu, Multiplayer Scenarios is shown in red and only tells you so. None of Yongle's features have been made or tested for multiplayer, and some, such as larger limits, could make your game differ from the other players'. To play multiplayer, remove `ddraw.dll` from the game folder: the game is then the original. The Campaign Creator (`EmperorEdit.exe`) works as before; it and the map editor run at the game's own 1024×768, centered on the screen.

### Can I use Yongle together with cnc-ddraw, dgVoodoo or another `ddraw.dll`?

No. Each of them is a file called `ddraw.dll` in the game folder, and there can only be one. Yongle already does what they are usually used for with this game (a borderless full screen or a window at any resolution, with sharp scaling). Keep a backup of the other `ddraw.dll` if you want to switch back.

### Is there a version for the other Impressions city builders?

Yes, for *Zeus + Poseidon*: [Pericles](https://github.com/riap0526/pericles) is Yongle's sister project, built on the same engine and with the same approach. For the other games, have a look at these community projects:

- [Julius](https://github.com/bvschaik/julius) and [Augustus](https://github.com/Keriew/augustus) for *Caesar III*.
- [Akhenaten](https://github.com/dalerank/Akhenaten) for *Pharaoh*.

## Display and settings

### The text is too small on my screen. Can it be larger?

Yes: raise the **Display scale** (Options > Video), or choose *Auto*. On a screen more than 1080 pixels high, *Auto* enlarges the game as if the screen were 1080 pixels high. Everything in the game is drawn larger, text included, on every screen of the game. Sharper, scalable fonts may be looked at later.

### Why don't the menus have a full-screen background?

The game's menu pictures are 1024×768 pixels and its loading screens 800×600, a 4:3 shape. Most screens today are wider (16:9) and have many more pixels. In the main menu, the panel is part of the picture, and the game draws its buttons at fixed places on top. So Yongle can only enlarge the whole picture, buttons included. To fill a 16:9 screen, the menus would have to be stretched by a third, or lose a quarter of their height at the top and bottom. On a 21:9 screen, it would be even more. Doing it well would take newly drawn pictures, and changes to how the menus are drawn.

This is easier in *Caesar III* and *Pharaoh*. The pictures of their main menus have no panels in them, and projects such as Augustus and Akhenaten draw the panels and buttons themselves, so they can enlarge just the picture.

We don't include upscaled versions of the original pictures. They are still the publisher's pictures, and we don't share the game's files. We also don't use images that were made or upscaled by AI.

You can choose what is shown around the menus. By default, it's a blurred picture of the last city you played. You can [use a picture of your own](MENU_BACKGROUND.md) instead. It is also shown around the menus and not behind the buttons, and it is blurred and darkened too, but you can change how much. For three other looks, see *Menu screens* in Options > Video.

If you would like to draw new pictures for Yongle that fit the style of the original game, without using AI, please contact us on GitHub.

### The screen looks wrong after I changed a setting. How do I undo it?

- **Resolution and display scale** ask "Keep this setting?" after a change: choose Revert, or wait 15 seconds and the old value comes back.
- For the other screen settings, open the **debug panel** (Insert), which has the settings for fixing the display, and change it back there.
- If the game cannot be used at all, close it and change the setting in `emperor_engine.ini` (the file explains each one; see [Where are Yongle's files?](#where-are-yongles-files) for where it is). To start again with every setting at its default, delete both `emperor_engine.ini` and `emperor_engine.ini.bak`. The game's own options (game speed, volumes and so on) are kept either way.

### How do I skip the intro movie?

Set **Intro movie** to `skip` in Options > General, or `intro_movie = skip` in the `[ui]` section of `emperor_engine.ini`. It takes effect the next time the game starts. Yongle does not change the game's own `Emperor.ini`: without Yongle the game does what that file says, and if it already has `PlayIntroMovie=no` in its `[Config]` section, the movie is skipped either way.

### Why Direct3D 11 by default?

Direct3D 11 and Direct3D 9 draw practically the same picture, and on the computers we have tested they run at about the same speed. Direct3D 11 is the default because:

- It needs a little less CPU time per frame than Direct3D 9.
- The `sharp_bilinear` scaling option is done in one step in Direct3D 11 and in two in Direct3D 9 (the result looks almost the same).

Direct3D 9 stays available, and Yongle switches to it automatically if Direct3D 11 cannot start. If you see stutters, flickering or a picture that looks wrong, try Direct3D 9 (below) and please report it with the log.

### How do I switch the renderer?

Yongle uses Direct3D 11 by default (`renderer = auto`; Direct3D 9 only if Direct3D 11 cannot start). If you see stutters or a picture that looks wrong, try Direct3D 9: set **Renderer** to *Direct3D 9* in Options > Video > Display, and restart the game (the change takes effect at the next start). If you cannot change it in the game, set `renderer = direct3d` (not `direct3d9`) in the `[video]` section of `emperor_engine.ini` instead. *Direct3D 11* (`renderer = direct3d11`) forces Direct3D 11. If Direct3D 9 helps, please report it with the log (see [Reporting problems](../README.md#reporting-problems)).

## Files and the log

### Where are Yongle's files?

It depends on whether Windows lets a standard user (not an administrator) write to the game folder:

- **Yes** (most installs outside Program Files, e.g. `D:\Games\Emperor`): in the **game folder**, next to `ddraw.dll`. This includes games installed by GOG Galaxy in its default folder, `C:\Program Files (x86)\GOG Galaxy\Games` or `C:\Program Files\GOG Galaxy\Games`: GOG Galaxy lets standard users write there, even though it is under Program Files.
- **No** (e.g. a game copied or installed elsewhere under `C:\Program Files (x86)`): in **`Documents\My Games\Yongle`** (your Documents folder, wherever Windows keeps it). If Yongle cannot write there either, for example because Windows Security's *Controlled folder access* blocks `Emperor.exe`, they are in `%LOCALAPPDATA%\Yongle` instead.

Running the game as administrator doesn't change which folder is used, so there is always one set of files. The debug panel (Insert) shows the folder at the bottom, with an **Open folder** button; the log's `files:` lines say why it was chosen.

The files:

- `ddraw_proxy.log`: the log. If it is over 4 MB, it is renamed to `ddraw_proxy.old.log` at the next start. You can delete it at any time.
- `emperor_engine.ini`: the settings. When a new version of Yongle first starts, it brings the file's descriptions up to date (your values are kept) and keeps the file as it was in `emperor_engine.ini.bak`; the same backup is written when old settings are cleaned up. If the file is missing, Yongle makes a new one, with your values from `emperor_engine.ini.bak` if that file exists and with the defaults if not.
- `menu_background_auto.png`: a picture of the last city you played, for the menu backdrop.
- `shots\`: screenshots (F11), full city and minimap screenshots (F10, Shift+F10) and problem reports (F12).

Yongle also makes some files in the places where the game keeps its own:

- In the folder with your saved games: your saves (`.svx`), and files whose names begin with `start_` and end in `.svc`. Some missions go on in a city that you built in an earlier one. For each of these, Yongle keeps a save from its start in a `start_` file, so that Replay map can start it again. If you delete these files, you may not be able to replay those missions. When you delete a player in the game, that player's saves and the `start_` files are deleted too. They don't go to the Recycle Bin.
- Also in that folder: the autosaves. `autosave_history_1.svx` (or `autosave_1.svx` outside a campaign) is the newest, `_2` the one before it, and so on. `autosave_replay.svx` is the save from the start of the mission that you began last, and its older copies end in `-old1`, `-old2` and so on.
- Also in that folder: cities from earlier missions of a campaign. These files end in `.svc` too, but their names don't begin with `start_`. Some later missions start with one of these cities, so please don't delete them before you have finished the campaign. Files that end in `.svc.bak` or `.svc.bad` are older copies that Yongle doesn't use.
- The `languages` folder in the game folder has your language packs. Without it, you can only play in English.

Before you uninstall, export the saves you want to play in the original game (see [Are my saved games safe?](#are-my-saved-games-safe-can-i-go-back-to-the-original-game)). If you are in the middle of a campaign, finish it first. Then delete `ddraw.dll`. You can also delete `ddraw.syms` (it only helps the log describe errors), the `languages` folder (if there is one) and Yongle's own files (the first list above), or the whole `Documents\My Games\Yongle` or `%LOCALAPPDATA%\Yongle` folder if they are there. Your saves stay in the game's own save folder. Yongle does not change the game's installed files.

### What is the log for, and what is in it?

`ddraw_proxy.log` is how we find and fix problems. Yongle changes how the game draws, scrolls and runs, and most problems only happen on some computers, so when you report one, the log tells us what Yongle did on yours: which renderer and resolution it used, which settings were in effect, how long each frame took, and the details of any error. Julius, Augustus and Akhenaten write a similar log file for the same reason.

- **Nothing is sent anywhere.** Yongle has no network code. The log stays on your computer, and only you decide whether to share it.
- **What it contains:** Yongle's settings, your screen resolution and refresh rate, the number of processors, the renderer and display driver, programs that load into the game (for example the Steam overlay), timings, and error details.
- **What it does not contain:** your email, accounts, computer name, IP address or saved games.
- **File paths:** the log shows where the game and Yongle's files are, for example `Documents\My Games\Yongle` inside your Windows user folder. That folder usually has your Windows user name, so the name can appear in the log. If you'd rather not share your user name, replace it with something else before posting the log publicly; the log is just as useful to us.
- You can delete the log at any time; Yongle starts a new one at the next start.

### I updated from 0.1.3 or earlier and my game is under Program Files

This is only about game folders that Windows doesn't let a standard user write to. GOG Galaxy's default folder is not one of them (see [Where are Yongle's files?](#where-are-yongles-files)).

At the first start, Yongle copies your settings to `Documents\My Games\Yongle`. There can be two older copies of `emperor_engine.ini`: one in the game folder, and one in Windows' VirtualStore, where earlier versions' files went when the game did not run as administrator (`%LOCALAPPDATA%\VirtualStore\`, followed by the game folder's path without `C:\`). Yongle takes the newer one. From then on the copy in `Documents\My Games\Yongle` is the one used; editing the one in the game folder has no effect. Older logs and screenshots are left where they were.
