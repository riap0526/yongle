// The language folder: languages\<code>\ next to the game's exe holds the game's own text files for another language
// (the same names and folders as the English ones), with a pack.ini that says what it is. The game layer hooks the
// functions that open those files and asks Redirect for each name; the core decides whether a language is in use,
// checks each file against the English one (core/lang/eng_check.h) and answers with the language's file or nothing.
// The folder can also hold our own texts in that language (common.txt: those both games share, game.txt: this game's;
// core/lang/strings.h), with or without the game's files.
//
// Without a languages folder, or when anything does not fit, nothing changes: the game reads its English files.
// Nothing here knows a game: the game layer names its files and its folder name for pack.ini's "game".
#pragma once

#include <string>
#include <vector>

namespace core::lang {

enum class FileKind {
    Text,     // *Text.eng (core/lang/eng_check.h CheckText)
    Messages, // *MM.eng (CheckMessages)
    Keyed,    // event messages (CheckKeyed)
};

// One of the game's text files: its name as the game opens it (relative to the game's folder) and its kind.
struct GameFile {
    const char *name;
    FileKind kind;
    GameFile(const char *name, FileKind kind) : name(name), kind(kind) {}
};

// What the game layer tells the core: pack.ini's name for this game ("zeus", "emperor"), its text files and the game
// address of its letter table (character - 0x20 -> the number of its image in a font, 0: none; core/lang/glyphs.h).
struct GameFiles {
    const char *game;
    const GameFile *files;
    int count;
    unsigned long letters;
    GameFiles(const char *game, const GameFile *files, int count, unsigned long letters)
        : game(game), files(files), count(count), letters(letters)
    {
    }
};

// pack.ini as read: the folder usable or not (and why not), the same for the game's own files in it, and what it is.
// The texts are UTF-8 ("" when missing or not UTF-8).
struct PackInfo {
    bool ok = false;
    std::string why;
    bool gameFilesOk = true;
    std::string gameFilesWhy;
    std::string name, nameEn;                            // [pack] name (in the language itself), name_en
    std::string madeFor;                                 // [pack] made_for: the version of ours it was made with (only told)
    std::string translators, translatorsEn, reviewedBy; // [credits] translators, translators_en, reviewed_by
};

// pack.ini's text: [pack] format = 1 (another or none: not usable); game missing or this game's name; encoding is that
// of the game's own files only (missing or 1252: the game's fonts have the letters of Windows-1252 only, with another
// one they are not used); our texts are always UTF-8.
PackInfo ReadPack(const std::string &ini, const char *game);

// Whether a folder name can be a language: letters, digits, '-' and '_' only (it is put into the game's file names).
bool FolderNameUsable(const std::string &name);

// The setting's two values that are no folder (core/lang/setting.h): the language Windows is shown in, and the game's own
// texts. A folder with one of these names is not used.
constexpr const char *kAuto = "auto";
constexpr const char *kEnglish = "english";

// Which of the usable folders "auto" takes (-1: none, the game's English files): the one named as Windows' display
// language (e.g. "nl-NL"), else the one named as its first part ("nl"); case does not matter.
int ChooseFolder(const std::vector<std::string> &usable, const std::string &uiLanguage);

// A usable language.
struct Language {
    std::string folder;
    PackInfo info;
};
// The usable languages in base's languages folder, by the folders' names, at most kMostLanguages (the options window's
// list has room for them, "auto" and "english"). log: why others are not usable.
constexpr size_t kMostLanguages = 30;
std::vector<Language> Languages(const GameFiles &files, const std::string &base, bool log);

// The game's folder as base ("": the current folder, when it is the exe's; the game opens its files by relative names),
// or false: no language can be used (why).
bool GameBase(std::string *base, const char **why);
// Windows' display language, e.g. "nl-NL".
std::string WindowsLanguage();

// A language read, not in use yet: its texts of ours, and which of the game's files of it can be used. Never freed (the
// game may hold names it was given).
struct Prepared;

// Looks for languages\ in base (the offline tests give a folder of their own), reads each folder's pack.ini, takes the
// wanted one (kAuto, kEnglish or a folder's name; ui: Windows' display language) and reads its texts of ours (letters:
// the letter table, or nullptr). Logs what it found. nullptr: the wanted folder is not there or not usable. check: every
// file of the game is checked now, and a language of which nothing can be used is nullptr; otherwise each file is checked
// when the game first asks for it.
const Prepared *Prepare(const GameFiles &files, const std::string &base, const std::string &want, const std::string &ui,
                        const unsigned char *letters, bool check);
// In use from now on: Redirect, Current and our own texts. nullptr: English. Game thread. Returns what was in use before.
const Prepared *Use(const Prepared *language);
// Its folder's name ("": English).
const std::string &Folder(const Prepared *language);

// At the start: Prepare without check, then Use; a wanted folder that is not usable: as kAuto. Before the game opens its
// text files.
void Setup(const GameFiles &files, const std::string &base, const std::string &want, const std::string &ui,
           const unsigned char *letters);

// Setup for the game: GameBase (else no language, logged), WindowsLanguage. Returns how many languages can be chosen.
int SetupForGame(const GameFiles &files, const std::string &want);

// Set to a number: our own texts are shown marked and that many percent longer (core/lang/strings.h UsePretended),
// whatever language is in use. The game's files stay as they are, and the language cannot be changed (true).
constexpr const wchar_t *kPretendVariable = L"IMPRESSIONS_PRETEND_LANGUAGE";
bool PretendIfAsked();

// The language's file to open instead of name (one of the game's files), or nullptr: open name itself. Each file is
// checked against the English one the first time it is asked for, and the verdict kept (logged once). The returned
// text stays valid until the program ends. gaps: the file has not every sentence of the English one, which has to be
// loaded too (event messages, core/lang/eng_check.h).
const char *Redirect(const char *name, bool *gaps = nullptr);

// The language in use ("" none): its folder name.
const std::string &Current();
// Whether the game's fonts can show a text of a pack.ini (core/lang/strings.h Showable, with the letter table given at the
// last Prepare); may change it as Showable does.
bool ShowableNow(std::string *text);
// Whether something the game reads is in English although a language is in use: a file of it that cannot be used, or
// sentences it lacks. Checks the files that were not asked for yet.
bool SomeEnglish();

} // namespace core::lang
