// The save files for our save window (Yongle and Pericles): which names may be typed, how long they may be, listing
// the saves folder, sorting, the filter, the date shown for a file and the delete into the Recycle Bin. Nothing here
// knows a game address: the game layer gives the folder (the game's own save_dir_path) and the letters its text box
// takes beyond ASCII.
//
// Why the rules are what they are: the game opens a save by a path it builds in a 100-byte buffer ("save\" + player
// + "\" + name + ".sav" + the ending zero) and cuts a listed name at its first '.', so a name with a '.' or one too
// long for that buffer would make the game read or overwrite another file. The game's file functions are the ANSI ones:
// a name the ANSI code page does not have exactly would be another file's (core/save/file_names). Such files are listed
// by their own names and given to the game under one of ours (file_names::StandIn), where the game layer reads and
// writes the files for it; else they are not offered to it. A letter beyond ASCII is taken from the keyboard only where
// the ANSI code page is the one the game's font draws; from an input method or the clipboard, which give the letter
// itself, any that shows.
//
// Threads: any (no globals).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace core::options::save_files {

// The letters a game's text box takes beyond ASCII (the game's own table) and the code page they are in.
struct ExtraLetters {
    const unsigned char *letters = nullptr; // zero-terminated
    unsigned codepage = 0;                  // 1252 (western) or 1250 (central european); 0: none
};

// The longest name for a folder path of this many bytes (the game's 100-byte path buffer; at most kMaxName).
constexpr int kMaxName = 50;
int MaxNameLength(int folderLength);

// A character a player may type into a name (ASCII letters and digits, space, - _ ( ) + = ! , ' and the game's extra
// letters when the ANSI code page is theirs). acp: the ANSI code page in use (GetACP; a parameter for the tests).
bool Typable(unsigned char c, const ExtraLetters &extra, unsigned acp);

// The same for a letter beyond ASCII from an input method or the clipboard, for a name the game need not have in its code
// page: every one that shows (no control character, no space but the common ones, none that only turns the direction of the
// text or picks another form of a letter, no private one).
bool TypableLetter(char32_t c);

// A name the game can be given (to read, or to save over): not empty, no '.', not longer than maxLength; no '?' or '*'
// (no file has them).
bool Openable(const std::string &name, int maxLength);

// A name made from any text (the city's name as the default name): the typable characters only, spaces trimmed and
// not doubled, at most maxLength.
std::string Clean(const std::string &text, const ExtraLetters &extra, unsigned acp, int maxLength);

// Text in the ANSI code page acp (a name) as UTF-16, and back (the clipboard's text). Narrow takes each character
// on its own: one that is not exactly one byte in acp (a letter the code page has not, a double-byte letter) is left
// out, so no half of one turns into another letter.
std::wstring Widen(const std::string &text, unsigned acp);
std::string Narrow(const std::wstring &text, unsigned acp);

// The filter: the name holds the text, ignoring ASCII case (an empty filter holds everything). Both UTF-8.
bool Matches(const std::string &name, const std::string &filter);

// A listed file. Which file a row is, is its own name (real), never one of the others: what is done with a row is done
// with that file.
struct Entry {
    std::wstring real;     // the file's own name, with the extension
    std::string shownName; // the same in UTF-8, to show, sort and filter: without the extension
    std::string shownFile; // ... and with it
    // The name for the game's functions (ANSI), without and with the extension: its own where that names this file and
    // no other, or one that stands for it (file_names::StandIn); else both are "" and the file is not openable.
    std::string gameName, gameFile;
    uint64_t written = 0; // the last write time (FILETIME, UTC)
    uint64_t size = 0;    // bytes
    bool openable = false;
    std::string note;     // a line about the file for the player (a save of another format: why it cannot be read)
};

// The entry of a file of this name (with its extension), without its time and size.
Entry Named(const std::wstring &file, int maxLength);

// The files in folder (the game's path of it, ending in '\') whose whole extension is ext (".sav"; case ignored):
// regular files only, not folders. maxLength: the Openable limit. standIns: the others get a name that stands for them.
std::vector<Entry> List(const std::string &folder, const char *ext, int maxLength, bool standIns);

// The game's name for a save of this name (UTF-8, without its extension) in the folder, whether there is one or not: its
// own, or (standIns) one that stands for it. "": it cannot have one, or it looks like one of those itself.
std::string GameName(const std::string &folder, const std::string &name, int maxLength, bool standIns);
// Whether there can be one, without a look at the disk. standInRoom: file_names::StandInRoom, or 0 for none of those.
bool Nameable(const std::string &name, int maxLength, int standInRoom);

enum class Order { Newest, Name };
void Sort(std::vector<Entry> &entries, Order order); // Newest: newest first, then by name; Name: ignoring ASCII case

// The date and time of a file for the player, in the order of the user's Windows short date and with its 12 or 24
// hour clock, in digits (AM / PM in English: the games' fonts have no other letters). datePattern / timePattern:
// Windows' LOCALE_SSHORTDATE / LOCALE_STIMEFORMAT; a date pattern with anything but d, M, y and the separators
// / - . and space is replaced by year-month-day.
std::string FormatTime(int year, int month, int day, int hour, int minute, const std::wstring &datePattern,
                       const std::wstring &timePattern);
// The same for a FILETIME (UTC), with the user's patterns and time zone.
std::string FormatFileTime(uint64_t written);

// Moves the file into the Recycle Bin. Where Windows would remove it for good instead (no Recycle Bin on the drive,
// the drive set to remove files at once, a policy that turns the Recycle Bin off, a file larger than the drive's Recycle
// Bin): nothing is deleted (NoRecycleBin). A path with a wildcard, a folder or a file that is not there: Failed. So is every
// file after an exception in the shell (a program that extends it): the file stays, and no more are moved in this run.
enum class Removed { Recycled, NoRecycleBin, Failed };
Removed ToRecycleBin(const std::wstring &path);
// For the offline tests: called in the shell's place with the full path (nullptr: the shell); on again after an exception.
void SetShellForTest(void (*shell)(const wchar_t *file));

// The first move into the Recycle Bin in a process loads some 26 DLLs of Windows, which takes longer than the move
// itself (about 140 ms against 60, more when the disk is busy), and the game stands still meanwhile; Windows unloads
// some of them again after a few minutes without a move. So ahead of a move that may come, on a thread of its own: the
// same shell function deletes an empty file of ours in this folder (ending in '\'), which loads nearly all of them.
// Nothing reaches the Recycle Bin. When it fails, the move is as slow as before.
void LoadRecycleBinAhead(const std::string &folder);
// For the offline tests: off (nothing is started), or the thread waited for (true: it ran to its end).
void SetRecycleBinAheadForTest(bool on);
bool WaitForRecycleBinAhead(unsigned long ms);

} // namespace core::options::save_files
