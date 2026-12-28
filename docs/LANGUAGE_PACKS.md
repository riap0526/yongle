# Making a language pack

A language pack translates *Emperor: Rise of the Middle Kingdom*, and Yongle's own windows and messages, into another language. Anyone can make one: it is a folder with text files, and you don't need to program. You can start with a few lines. Whatever a pack doesn't translate stays in English.

You need the English edition of the game, Yongle and a text editor that saves UTF-8, such as Notepad.

## What a pack can translate

A pack can have two kinds of files, and each kind works without the other:

- **Yongle's own text**: the Options window, the Pause menu, the load and save windows, and the messages that Yongle adds. This is about 460 short lines in two plain text files, `common.txt` and `game.txt`. Most of this page is about them.
- **The game's own text**: everything the original game says. This is much more, and it is in the game's own file format. See [The game's own files](#the-games-own-files).

Most packs use the fonts that come with the game. With Yongle, these fonts show every letter, quotation mark and dash of Catalan, Danish, Dutch, Estonian, Finnish, French, German, Icelandic, Italian, Norwegian, Portuguese, Spanish and Swedish. If a translated line has a letter or sign that the fonts can't show, such as the Polish letter ł or €, the game shows the English line instead, so languages such as Polish aren't supported yet.

This is how the letters look in the game:

![The letters of Western European languages in the game](../screenshots/language-letters.webp)

A pack can also have its own font files in its folder. Yongle then uses them for the letters that the game's fonts don't have, in its own text and in the game's text. So far this has only been made for Chinese. There is no Chinese pack for Yongle yet.

## Your first line

Start with a pack that has a single word in it: the name of the first tab in the Options window. The example is Dutch.

1. In the game's folder, next to `Emperor.exe`, make a folder called `languages`, and in it a folder called `nl`. Use the code of your language instead of `nl`, for example `fr`, `de` or `pt-BR`. The folder's name can only have letters, digits, `-` and `_`.
2. In that folder, make a file called `pack.ini`:

   ```ini
   [pack]
   format = 1
   name = Nederlands
   name_en = Dutch
   game = emperor
   check = on

   [credits]
   translators = Your name
   ```

3. In the same folder, make a file called `common.txt` with this line:

   ```text
   options.page.general - = Algemeen
   ```

4. Start the game, open the Options window and choose your language at the top of General. A new pack only appears there after you start the game again. If the setting is on *Auto* and the folder's name matches the language of your Windows, Yongle already uses the pack.
5. Close the window and open it again. The first tab now has your word on it.

If the language is not in the list, look for `check\report.txt` in the pack's folder, or in `Documents\My Games\Yongle\language_check` if there is no `check` folder. It says what is wrong with the pack.

## Going on from there

Because of the line `check = on`, Yongle checks the pack each time it loads it, and makes a folder called `check` in it with three files:

- `report.txt` says how much is translated, and lists the lines that are missing, wrong, out of date or too long.
- `common.txt` and `game.txt` have every line there is, each with its English above it. What you have translated so far is filled in.

If the game is in a folder that programs can't write to, such as Program Files, Yongle puts these files in `Documents\My Games\Yongle\language_check`.

This is a good way to work:

1. Copy `common.txt` and `game.txt` from the `check` folder to your language's folder, in place of the ones you have there.
2. Translate some lines and save the files.
3. In the game, change the language to English and close the Options window. Then open it, choose your language and close it again. This makes Yongle read your files again. Restarting the game does the same.
4. Read the new `report.txt`.

Yongle writes the files in the `check` folder again each time. So work in your language's folder, not in the `check` folder. If you did change a file there, your changed file is kept as `common.old.txt` or `game.old.txt` (then `common.old2.txt`, and so on).

## How to write a line

```text
# English: Zoom: {0}%
notice.zoom b70cd351 = Zoom: {0}%
```

- **The first part**, up to the first space, is the name of the line. Don't change it.
- **The code after it** (a mix of eight letters and digits) is made from the English text that you translated. When a new version of Yongle changes that English text, the code no longer matches. The game then shows the new English text, because your translation may no longer be right, and the report tells you. Translate the line again and replace the old code with the new one from the report. You can write `-` when you don't know the code, but then nobody can tell when the line is out of date.
- **After the `=`** comes your translation.
- **`{0}`, `{1}` and names in braces** are filled in by the game, for example with a number. Your line needs the same ones as the English. You can put them in another order.
- **`\n`** starts a new line, **`\\`** is a backslash, and **`\s`** is a space at the very start or end of the text.
- **Lines that start with `#`** are notes. The game skips them, so you can keep the English in the file.
- An **`r` before the `=`** (`notice.zoom b70cd351 r = …`) says that somebody has read the line over. The game doesn't look at it. It helps you to keep track.

Save the files as UTF-8.

## Making it fit

Many places in the game are narrow. When a translation is too long, the game cuts it off and ends it with `...`. The report lists the ones that are too long in the Options and Hotkeys windows, in the Pause menu and in the messages at the top of the city view, and says how much room there is. It doesn't measure other places, such as the load and save windows and the side panel. Look at those yourself while you play.

- In the Options window, the choices of a setting (the words between two arrows) have the least room: about 20 letters.
- A message at the top of the city view is one line of about 60 letters.
- The descriptions that appear when you point at a setting can be longer: the game breaks them into lines for you.

## The game's own files

These go in the same folder, with the same names as the English ones: `EmperorText.eng`, `EmperorMM.eng` and `Model\EmperorEventmsg.txt`. You can leave any of them out.

`Model\EmperorEventmsg.txt` is a text file. The `.eng` files are not: you need a program that can edit them. Yongle doesn't have one for you yet. We plan a simpler format for them: one line for each text, as in `common.txt`.

- Start from the files of the English edition. Yongle only uses a file that has the same groups with the same number of texts. If something doesn't match, that whole file stays in English and the report says why.
- If the pack has its own fonts, save the text in these files in UTF-8. Otherwise, save it in Windows-1252, not in UTF-8.
- The original game needs some of the texts in English, for example because it uses them as file names. You don't need to translate these: even if your pack changes them, Yongle uses the English ones. Players can see a few of them: the title of the game's window, the name a new player starts with, and the file names of the autosaves. In `EmperorText.eng`, the texts that stay in English are numbers 0, 5, 7 and 10 to 16 in group 9, all of groups 53 and 95, text 0 in group 96, and text 21 in group 197. Groups and texts are counted from 0. The report lists the ones your pack changed.

## Before you share it

- Take the line `check = on` out of `pack.ini`, and leave the `check` folder out.
- **Only share your own translation.** Please don't copy text from a translated edition of the game or from somebody else's translation, and don't put the game's English text in the pack.
- You can let a translation program or an AI make a first version. But a person has to read every line, and compare it with the English, before you share the pack. Please add a text file called `CREDITS.txt` to the folder, and say in it which parts were made that way and who read them.
- The names after `translators` in `pack.ini` are shown in the game, behind the Credits button in Options > General. Write the name you want to be known by. If you want to thank somebody for reading the translation, add `reviewed_by = Their name`. Ask people before you write down their names.

### License

Translations that come with Yongle are released under [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/): everyone may use them for anything, without asking. Please only send a translation if you agree to that.

Yongle itself is under the AGPL-3.0. We allow you to translate its English text and to release your translation under CC0.

### Sending it to us

Put the folder in a `.zip` file and attach it to a [new issue](https://github.com/riap0526/yongle/issues/new/choose). Say which version of Yongle you made it with, and that you agree to CC0. You don't need to know how to use Git.

A pack doesn't have to be complete. If you don't have time to keep it up to date, somebody else can go on with it: the report shows which lines are new or have changed.
