// The save files for our save window (Yongle and Pericles): which names may be typed, how long they may be, listing
// the saves folder, sorting, the filter, the date shown for a file and the delete into the Recycle Bin. Nothing here
// knows a game address: the game layer gives the folder (the game's own save_dir_path) and the letters its text box
// takes beyond ASCII.
//
// Why the rules are what they are: the game opens a save by a path it builds in a 100-byte buffer ("save\" + player
// + "\" + name + ".sav" + the ending zero) and cuts a listed name at its first '.', so a name with a '.' or one too
// long for that buffer would make the game read or overwrite another file. Such files are listed but not offered to
// the game. The game's file functions are the ANSI ones: letters beyond ASCII are taken only where the Windows ANSI
// code page is the one the game's font draws.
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

// A name the game can be given (to read, or to save over): not empty, no '.', not longer than maxLength; no '?' or '*'
// (FindFirstFileA writes '?' for a letter the ANSI code page has not, and the file cannot be opened by that name).
bool Openable(const std::string &name, int maxLength);

// A name made from any text (the city's name as the default name): the typable characters only, spaces trimmed and
// not doubled, at most maxLength.
std::string Clean(const std::string &text, const ExtraLetters &extra, unsigned acp, int maxLength);

// Text in the ANSI code page acp (a name) as UTF-16, and back (the clipboard's text). Narrow takes each character
// on its own: one that is not exactly one byte in acp (a letter the code page has not, a double-byte letter) is left
// out, so no half of one turns into another letter.
std::wstring Widen(const std::string &text, unsigned acp);
std::string Narrow(const std::wstring &text, unsigned acp);

// The filter: the name holds the text, ignoring ASCII case (an empty filter holds everything).
bool Matches(const std::string &name, const std::string &filter);

struct Entry {
    std::string name;     // without the extension
    std::string file;     // the file's name as listed (with the extension)
    uint64_t written = 0; // the last write time (FILETIME, UTC)
    uint64_t size = 0;    // bytes
    bool openable = false;
    std::string note;     // a line about the file for the player (a save of another format: why it cannot be read)
};

// The files in folder (a path ending in '\') whose whole extension is ext (".sav"; case ignored): regular files only,
// not folders. maxLength: the Openable limit.
std::vector<Entry> List(const std::string &folder, const char *ext, int maxLength);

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
// Bin): nothing is deleted (NoRecycleBin). A path with a wildcard, a folder or a file that is not there: Failed.
enum class Removed { Recycled, NoRecycleBin, Failed };
Removed ToRecycleBin(const std::string &path);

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
