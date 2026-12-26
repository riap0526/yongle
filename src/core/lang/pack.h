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

// pack.ini as read: the folder usable or not (and why not), the same for the game's own files in it, and who it is.
// The texts are UTF-8 ("" when missing or not UTF-8).
struct PackInfo {
    bool ok = false;
    std::string why;
    bool gameFilesOk = true;
    std::string gameFilesWhy;
    std::string name, nameEn;                            // [pack] name (in the language itself), name_en
    std::string translators, translatorsEn, reviewedBy; // [credits] translators, translators_en, reviewed_by
};

// pack.ini's text: [pack] format = 1 (another or none: not usable); game missing or this game's name; encoding is that
// of the game's own files only (missing or 1252: the game's fonts have the letters of Windows-1252 only, with another
// one they are not used); our texts are always UTF-8.
PackInfo ReadPack(const std::string &ini, const char *game);

// Whether a folder name can be a language: letters, digits, '-' and '_' only (it is put into the game's file names).
bool FolderNameUsable(const std::string &name);

// Which of the usable folders to use (-1: none, the game's English files): the only one; with several, the one named
// as Windows' display language (e.g. "nl-NL"), else the one named as its first part ("nl"); case does not matter.
int ChooseFolder(const std::vector<std::string> &usable, const std::string &uiLanguage);

// Looks for languages\ in base ("" in the game: the game's current folder, which must be the exe's folder; the
// offline tests give a folder of their own), reads each folder's pack.ini, chooses one (uiLanguage: Windows' display
// language name, e.g. "nl-NL") and puts its texts of ours in use (core/lang/strings.h; letters: the letter table, or
// nullptr). Logs what it found. Once, before the game opens its text files.
void Setup(const GameFiles &files, const std::string &base, const std::string &uiLanguage, const unsigned char *letters);

// Setup for the game: base "" when the current folder is the exe's, else no language (logged); Windows' display
// language.
void SetupForGame(const GameFiles &files);

// Set to a number: our own texts are shown marked and that many percent longer (core/lang/strings.h UsePretended),
// whatever language is in use. The game's files stay as they are.
constexpr const wchar_t *kPretendVariable = L"IMPRESSIONS_PRETEND_LANGUAGE";
void PretendIfAsked();

// The language's file to open instead of name (one of the game's files), or nullptr: open name itself. Each file is
// checked against the English one the first time it is asked for, and the verdict kept (logged once). The returned
// text stays valid until the next Setup.
const char *Redirect(const char *name);

// The language in use ("" none): its folder name.
const std::string &Current();

} // namespace core::lang
