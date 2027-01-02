# Making a language pack

A language pack translates *Emperor: Rise of the Middle Kingdom*, and Yongle's own windows and messages, into another language. Anyone can make one: it is a folder with text files, and you don't need to program. You can start with a few lines. Whatever a pack doesn't translate stays in English.

You need the English edition of the game, Yongle and a text editor that saves UTF-8, such as Notepad. For most of the game's own text, you also need [ENGConverter](#translating-the-eng-files-with-engconverter), a free program that other people made.

## What a pack can translate

The text in the game comes from several files. This table shows where to find the English for each kind of text, and the name of the file in your pack that the translation goes into. You don't have to translate everything: each file works without the others.

| What you translate | Where the English is | What to open it with | Your file in the pack |
|---|---|---|---|
| Yongle's own text: its Options window, Pause menu and messages | `common.txt` and `game.txt` in the `check` folder of your pack (Yongle makes them for you) | Notepad | `common.txt` and `game.txt` |
| Menus, buttons, and the names of buildings, goods and cities | `EmperorText.eng` | [ENGConverter](#translating-the-eng-files-with-engconverter), then Notepad | a translated copy of `EmperorText.eng` |
| Messages, the help, and the text of the main campaigns | `EmperorMM.eng` | [ENGConverter](#translating-the-eng-files-with-engconverter), then Notepad | a translated copy of `EmperorMM.eng` |
| What heroes and other cities write to you | `Model\EmperorEventmsg.txt` | Notepad | a translated copy of it, also in a folder called `Model` |

The files in the last column go in your language's folder, for example `languages\nl` next to `Emperor.exe`. The files of the game are in the game's folder: `EmperorText.eng` and `EmperorMM.eng` are next to `Emperor.exe`, and `Model` is a folder there. Don't change them there: work on copies in your pack.

**For now, translating the game's own text is harder than translating Yongle's own text:**

- Yongle can't show you the English of the `.eng` files yet, and Notepad can't open them properly. If you want to start now, use [ENGConverter](#translating-the-eng-files-with-engconverter). It turns an `.eng` file into a file that you can edit in Notepad, and back.
- ENGConverter can't write Chinese, Japanese or Korean in the way that Yongle needs (UTF-8). For these languages, we can't recommend a program for the `.eng` files yet. You can start with Yongle's own text.
- Only Yongle's own text can be translated line by line. For the game's own text, your pack needs a copy of the whole file, with your translations in it.
- If there is a problem with one text, for example because it has more letters than the game has room for, the game doesn't use that copy at all. `report.txt` says why.

In the next version, we plan to let Yongle write out all the English for you, one line for each text. Then you would only need Notepad. Until then, Yongle's own text is the easiest place to start.

Yongle's own text is about 470 short lines. The game's own text is much more.

A pack can only contain text and fonts for now. It can't change the speech or the videos. If you also own the game in another language, we plan to let you use the speech and the videos from your own copy in the next version of Yongle. They belong to the game's publisher, so please don't put them in a pack.

## The steps from start to finish

1. **Make a pack and try one translated line in the game**: [Your first line](#your-first-line). For Chinese, Japanese or Korean, the pack also needs [fonts](#fonts-for-chinese-japanese-and-korean).
2. **Translate Yongle's own text.** Yongle writes its English lines to two files in the `check` folder of your pack. Copy them and fill in the translations: [Going on from there](#going-on-from-there).
3. **Translate the game's own text.** Make translated copies of the game's files from the table above, and put them in your pack: [The game's own files](#the-games-own-files). If you prefer, do this part before you translate Yongle's own text.
4. **Check your work.** See whether everything [fits](#making-it-fit), and read `report.txt` again. It also says whether the game uses your copies of its files.
5. **Share the pack**: [Before you share it](#before-you-share-it).

## Which languages can be shown

This table shows the languages whose letters the game can display, so that you can make a pack for them. It doesn't mean that there is a translation already: see [Translation progress](TRANSLATIONS.md) for that.

| Languages | Can you make a pack? |
|---|---|
| Afrikaans, Albanian, Basque, Catalan, Danish, Dutch, Estonian, Faroese, Filipino, Finnish, French, Galician, German, Icelandic, Indonesian, Irish, Italian, Luxembourgish, Malay, Norwegian, Portuguese, Scottish Gaelic, Spanish, Swahili, Swedish | Yes. With Yongle, the game's own fonts show all the letters and quotation marks that these languages use. |
| Chinese, Simplified and Traditional | Yes, but the pack needs its own fonts. See [Fonts for Chinese, Japanese and Korean](#fonts-for-chinese-japanese-and-korean). So far, there is no Chinese pack for Yongle that translates the game's own text. |
| Japanese, Korean | Probably. It works in the same way as for Chinese, also with fonts in the pack, but we haven't tried it in the game yet. Korean words can be split at the end of a line. |
| Czech, Greek, Hungarian, Polish, Romanian, Russian, Turkish, Vietnamese, Welsh and others with letters that are not in the list below | Not yet. Adding a font to the pack doesn't help: at the moment, Yongle only accepts fonts for Chinese, Japanese and Korean. |

If your language isn't mentioned here, compare its alphabet with this list. The game's fonts can show the letters A to Z, and these letters and their capitals (there is no capital ß):

`á à â ä ã å æ ç é è ê ë í ì î ï ð ñ ó ò ô ö õ ø œ š ß þ ú ù û ü ý ÿ ž`

If a line of your translation has a letter or sign that can't be shown, such as the Polish letter ł or the sign €, the game shows that whole line in English.

This is how the letters look in the game:

![The letters of Western European languages in the game](../screenshots/language-letters.webp)

If you don't see a picture here, open [this page on GitHub](https://github.com/riap0526/yongle/blob/main/docs/LANGUAGE_PACKS.md#which-languages-can-be-shown).

## Your first line

Start with a pack that has a single word in it: the name of the first tab in the Options window. The example is Dutch.

1. In the game's folder, next to `Emperor.exe`, make a folder called `languages`, and in it a folder called `nl`. Use the code of your language instead of `nl`, for example `fr`, `de` or `pt-BR`. The folder's name can only have letters, digits, `-` and `_`.
2. In that folder, make a file called `pack.ini`. (When you save it in Notepad, choose "All files" under "Save as type". Otherwise, it becomes `pack.ini.txt`.) Write this in it:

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

   Write the name of your own language in place of `Nederlands` and `Dutch`, and your own name. Don't change `format = 1` and `game = emperor`.

3. In the same folder, make a file called `common.txt` with this line:

   ```text
   options.page.general - = Algemeen
   ```

4. Start the game, open the Options window and choose your language at the top of General. If the game was already running when you made the pack, restart it first: it only looks for new packs when it starts. If the setting is on *Auto* and the folder's name matches the language of your Windows, Yongle already uses the pack. If there is no folder for Chinese (Hong Kong) or Chinese (Macao), *Auto* uses `zh-TW` for them, and `zh-CN` for Chinese (Singapore).
5. Close the window and open it again. The first tab now has your word on it.

If the language is not in the list, look for `check\report.txt` in the pack's folder. If there is no `check` folder, look for `report.txt` in `Documents\My Games\Yongle\language_check\nl` (with the name of your language's folder instead of `nl`). It says what is wrong with the pack.

## Going on from there

Because of the line `check = on`, Yongle checks the pack each time it loads it, and makes a folder called `check` in it with three files:

- `report.txt` says how much is translated, and lists the lines that are missing, wrong, out of date or too long.
- `common.txt` and `game.txt` have every line there is, each with its English above it. What you have translated so far is filled in.

If the game is in a folder that programs can't write to, such as Program Files, Yongle puts these files in `Documents\My Games\Yongle\language_check\nl` instead (with the name of your language's folder instead of `nl`).

**Before you put a file from the `check` folder in place of one that you have worked on**, make sure that nothing gets lost:

- Make Yongle read your files again first: in the game, change the language to English and back, as described below. The files in the `check` folder only have what you had translated the last time Yongle read your files.
- Read the new `report.txt`. If it lists lines that are not in the right form, or lines that were not read, those translations may be missing from the files in the `check` folder. Correct them in your own file, and make Yongle read your files again.
- If you wrote notes of your own, on lines that start with `#`, copy them to another file first, and put them back into the new file. The files in the `check` folder never have them.

This is a good way to work:

1. Copy `common.txt` and `game.txt` from the `check` folder to your language's folder, in place of the ones you have there. You only need to do this the first time, and when a new version of Yongle has new lines. (Before you do it again, do the three things above.)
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

Save `common.txt` and `game.txt` as UTF-8. The rules for [the game's own files](#the-games-own-files) are different.

## Making it fit

Many places in the game are narrow. In Yongle's own windows, a translation that is too wide is cut off and ends with `...`. Most of the original game's windows don't cut it off: there, a long text can run over the edge of the window, or into the text next to it. If you see this, try a shorter translation.

The report lists the ones that are too wide in the Options and Hotkeys windows, in the Pause menu and in the messages at the top of the city view, and says how much room there is. It doesn't measure other places, such as the load and save windows, the side panel and the original game's windows. Look at those yourself while you play.

- In the Options window, the choices of a setting (the words between two arrows) have the least room: about 20 letters.
- A message at the top of the city view is one line of about 60 letters.
- The descriptions that appear when you point at a setting can be longer: the game breaks them into lines for you.

## Fonts for Chinese, Japanese and Korean

The game's own fonts have no Chinese, Japanese or Korean characters, so a pack for these languages needs fonts of its own. Make a folder called `fonts` in your language's folder, put the font files in it, and name them in `pack.ini`:

```ini
[fonts]
small = fonts/small.ttf
normal = fonts/normal.ttf
text = fonts/text.ttf
large = fonts/large.otf
```

| Name | Size | Where it is used |
|---|---|---|
| `small` | 12 pixels | the side panel and other narrow places |
| `normal` | 14 pixels | windows, reports and buttons |
| `text` | 16 pixels | the text of messages |
| `large` | 24 and 20 pixels | titles |

- You need all of them except `normal`. If you leave that one out, Yongle uses `small` there. You can use the same file for more than one size.
- The files have to be TrueType or OpenType fonts (`.ttf` or `.otf`) with one font in each file. A font collection (`.ttc`) doesn't work. A file can be up to 32 MB, and all fonts of a pack together up to 64 MB.
- The three smaller sizes are drawn without smooth edges. Pixel fonts, whose characters are designed dot by dot for one of these sizes, look best there. For `large`, an ordinary font is fine.
- The game draws the letters A to Z, numbers and common signs with its own fonts. All other characters use the fonts in the pack.
- If one of the fonts is missing or can't be used, the game doesn't use the pack at all. To see which font it is and why, open `ddraw_proxy.log` (in the game's folder, or in `Documents\My Games\Yongle` if the game is in a folder that programs can't write to) in Notepad, press Ctrl+F and search for `language font:`. The newest lines are at the end of the file.
- If a character is missing from a font, the game draws an empty box instead.
- In a pack with fonts, save every text file as UTF-8. If your pack has translated copies of the game's own files, such as `EmperorText.eng`, the text in them also has to be UTF-8. (In packs without fonts, such copies are saved as Windows-1252. `common.txt` and `game.txt` are always UTF-8.)
- Please only use fonts whose license allows you to share them, for example fonts under the SIL Open Font License, and put the license in the `fonts` folder. If you make a font file smaller by taking characters out, check what the license says about changed fonts. Some licenses ask you to give the font another name.

Players can use a Windows input method, for example a Chinese one, when they name a save or look for one, but not yet when they type a new player's name (see the [FAQ](FAQ.md#can-i-type-chinese-in-the-game)). They only see the characters if a language pack has a font with them; otherwise, they see empty boxes. The game's own list of player names is separate: your pack can translate it.

## The game's own files

Your pack can have translated copies of these files from the game's folder. Keep their names. You can leave any of them out.

| The game's file | Where your copy goes in your language's folder | Translate it with |
|---|---|---|
| `EmperorText.eng` | `EmperorText.eng` | [ENGConverter](#translating-the-eng-files-with-engconverter), then Notepad |
| `EmperorMM.eng` | `EmperorMM.eng` | [ENGConverter](#translating-the-eng-files-with-engconverter), then Notepad |
| `Model\EmperorEventmsg.txt` | `Model\EmperorEventmsg.txt` (make the folder `Model` first, and copy the file into it) | Notepad: change only the text between the quotation marks, and don't use `"` or `\` in it. Save it as ANSI (Windows-1252), or as UTF-8 if your pack has fonts |

In the next version, we plan to let Yongle write out the English of these files for you, one line for each text, as in `common.txt`.

- Start from the files of the English edition. Yongle only uses a file that has the same groups with the same number of texts. If something doesn't match, or if a text is too long for its place in the game, that whole file stays in English and the report says why.
- **`%d` and `%s`** are places where the game puts a number or a word. If an English text has any of these, your text needs the same ones in the same order. If they don't match in one text, that whole file is not used, and `report.txt` says which text is wrong.
- If the pack has its own fonts, save the text in these files in UTF-8. Otherwise, save it in Windows-1252, not in UTF-8. (Notepad on a Western European Windows calls it ANSI.)
- The original game needs some of the texts in English, for example because it uses them as file names. You don't need to translate these: even if your pack changes them, Yongle uses the English ones. You can share the file with these texts in English. Players can see a few of them: the title of the game's window, the name a new player starts with, and the file names of the autosaves. In `EmperorText.eng`, the texts that stay in English are numbers 0, 5, 7 and 10 to 16 in group 9, all of groups 53 and 95, text 0 in group 96, and text 21 in group 197. Each text has two numbers: the number of its group (`<group id="9">` in ENGConverter's file), and its own number in that group (`<string id="0">`). The report lists the ones your pack changed.
- When a player wins a mission, its name, its campaign and the city are saved in the list of high scores (View High Scores), in the language that the player was using. They stay in that language when the player chooses another one. If your pack has its own fonts, these names can't be read while the game is in English.

### Translating the `.eng` files with ENGConverter

[ENGConverter 0.5.1](https://github.com/bvschaik/citybuilding-tools/releases/tag/engconverter-v0.5.1) is a free Windows program. We didn't make it. You don't need to install it, but it has no digital signature, so Windows may warn you when you start it. We converted both `.eng` files to `.xml` and back with it, and all the texts were right, including the ones that we had changed. The game's own files stay as they are, because your copy is only in your pack: if something is wrong with it, change the language back to English.

1. Download `engconverter-0.5.1.exe` from the page above and start it.
2. Under **ENG to XML**, choose `EmperorText.eng` in the game's folder as the ENG file. (ENGConverter only reads it.) As the XML file, choose a new file outside the game's folder, for example `EmperorText.xml` on your desktop. Leave **Encoding** on **Windows-1252 - Default** and click **Convert**. When it is done, it says "Conversion OK".
3. Open `EmperorText.xml` in Notepad. Each text has a line like the first one here. Only change the words between `>` and `<`, as in the second one:

   ```xml
   <string id="0">File</string>
   <string id="0">Bestand</string>
   ```

   Don't delete any lines, and don't change the numbers. Save this `.xml` file as UTF-8. (In Notepad, use "Save as" and choose it next to "Encoding".) In the next step, ENGConverter writes the `.eng` file in Windows-1252 for you.
4. Under **XML to ENG**, choose your `EmperorText.xml`, and leave **Encoding** as it is. As the ENG file, choose `EmperorText.eng` in your language's folder, not in the game's folder. Click **Convert**.
5. In the game, make Yongle read your files again, as in [Going on from there](#going-on-from-there). `report.txt` says whether the game uses your file.

Do the same with `EmperorMM.eng`. There, the texts are the title, the subtitle and the content of each message. For example, in `<title x="0" y="10">About Emperor</title>`, only change `About Emperor`.

Some characters in these files have a special meaning. Leave them in your translation:

- **`&amp;`** is the sign `&`, and **`&lt;`** is the sign `<`.
- **`@P` and `@L`** in a message start a new paragraph and a new line. Also keep other codes with `@` and a capital letter, such as `@H` or `@G108`.
- **`@` with a number** makes a link to another message, for example `@101tower~`. Translate the word, and keep the `@101` before it, and the `~` after it if there is one. Some links have `&amp;` in place of a space, for example `@8market&amp;square`. If your words for such a link have a space, also write `&amp;` there.

## Before you share it

- Take the line `check = on` out of `pack.ini`, and leave the `check` folder out.
- **Only share your own translation.** Please don't copy text from a translated edition of the game or from somebody else's translation, and don't put the original game's English text in the pack. (The lines that start with `# English:` in `common.txt` and `game.txt` can stay.)
- **Only share your copies of the game's files when all of the text in them is translated**, except the texts that the game needs in English. What you haven't translated yet is still the game's own English, which belongs to its publisher. Until then, leave those copies out of the pack that you share. You can always share `common.txt` and `game.txt`, even if they are not finished.
- Using a translation program or an AI for a first version is fine, as long as a person has read the translation and compared it with the English before you share the pack. Please add a text file called `CREDITS.txt` to the folder, and say in it which parts were made that way and who read them.
- The names after `translators` in `pack.ini` are shown in the game when you click the Credits button in Options > General. Write the name you want to be known by. If you want to thank somebody for reading the translation, add `reviewed_by = Their name` below `translators`. Ask people before you write down their names.

### License

Translations that come with Yongle are released under [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/): everyone may use them for anything, without asking. Please only send a translation if you agree to that.

Yongle itself is under the AGPL-3.0. We allow you to translate its English text and to release your translation under CC0.

### Sending it to us

Put your language's folder in a `.zip` file and attach it to a [new issue](https://github.com/riap0526/yongle/issues/new/choose). Say which version of Yongle you made it with (it is in the first line of `report.txt`), and that you agree to CC0. You don't need to know how to use Git.

If you have a question while you translate, you can ask it on GitHub.

A pack doesn't have to be complete. (Only the copies of the game's files have to be, see [Before you share it](#before-you-share-it).) If you don't have time to keep it up to date, somebody else can go on with it: the report shows which lines are new or have changed.
