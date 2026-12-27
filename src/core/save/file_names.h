// The names of save files between Windows and the games. A file's own name is UTF-16. The games know names and paths in
// the ANSI code page only, and Windows' ANSI functions put another letter where the code page has none: "?" or the
// letter that looks most like it, so under code page 950 a file "\u00c0thens.sav" is listed as "Athens.sav". A name listed so
// opens, replaces or deletes another file. So files are listed and opened by their own names here, and a name is given
// to a game only when it names that file and no other (Exact).
//
// A file whose own name the game cannot be given is known to it by one of ours, "file-" and eight digits made from the
// name (StandIn). The game keeps that one as it keeps any name (the last game saved), asks for it, and hands it back;
// Real finds the file again, also after a restart. No file ever has such a name because of us: the game reads and writes
// files of its own beside it (its save in ours, "<name>.svx.part"), never the file itself.
//
// Paths in our code are the games' (ANSI, with a name of ours where the file needs one), as they come from the game and
// go to it; Real makes the path for Windows' functions of one, right where they are called. A place that forgets it
// finds no file, never another one. A name to show or to log is UTF-8 (Shown).
//
// Threads: any (the names given are kept under a lock).
#pragma once

#include <string>

namespace core::save::file_names {

// Text of code page cp (0: the ANSI one) as UTF-16, as Windows' own ANSI functions read a path.
std::wstring FromAnsi(const std::string &text, unsigned cp = 0);
std::string Utf8(const std::wstring &text);

// The name in code page cp (0: the ANSI one): false when what those bytes name there is not exactly this name (a letter
// the code page has not, or one it has only another for).
bool Exact(const std::wstring &name, std::string *bytes, unsigned cp = 0);

// The name for the game that stands for a save of this name (without its extension) in the folder (the game's path of it,
// with the '\' at the end). "": there is none, for two files would have the same one, a file has it as its own name, or
// Windows' functions could not open the file (its path is too long for them).
std::string StandIn(const std::string &folder, const std::wstring &name);

// How many letters (UTF-16) such a save's own name may have in the folder; 0: none can be there.
int StandInRoom(const std::string &folder);

// The same name to the file system (letter case ignored).
bool SameName(const std::wstring &a, const std::wstring &b);

// Whether the path's file name is one of these (".sav" or ".svx", or no extension at all).
bool IsStandIn(const std::string &path);

// Whether it is one that cannot be told: a file has it as its own name while it stands for another, or it would stand
// for two. Real is "" then, and the game must not be given it either: it would open the first of these.
bool Unclear(const std::string &path);

// Deletes what a run that ended in the middle of a load or a save left in the folder under such names: copies, and files
// half written. Never a save. Not while one is read or written.
void DropLeftOver(const std::string &folder);

// The file a game's path names, for Windows' own functions. Of a name of ours the file it stands for (one this run gave
// it to, or else the one in the folder it is made from); "", which names no file, when that is not certain.
std::wstring Real(const std::string &path);
// The same to show or to log.
std::string Shown(const std::string &path);

// A folder with one '\' at the end ("" stays ""). Its last byte does not say whether there is one: in some code pages
// '\' is also the second byte of a letter.
std::string WithSeparator(std::string folder, unsigned cp = 0);

// As in another run: what each name stands for is found again.
void ForgetForTest();

} // namespace core::save::file_names
