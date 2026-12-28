// Drawing a file's name whatever letters it has, in any language of the game. The letters the game's fonts have are drawn
// by the game, as they always were; all the others of a name are drawn in one language's own font, the one that has the
// most of them: the language in use, else one in the languages folder (Windows' display language first, then by the
// folders' names). Without any such font, and for a letter it does not have, a box is drawn: how many letters there are
// is seen, and none is taken for another letter.
//
// The games' fonts have no picture for some signs of the names either ('[', '&' and others): the game leaves a blank there
// and does not count it in the width. A name of the games' letters only is drawn and measured by the game as it is; in
// one with other letters such a sign is one of them, so that nothing is drawn over what follows it.
//
// Nothing here changes how other texts are drawn: the language in use keeps its fonts (cjk/font_set.h), and the game's
// text functions need not be hooked (font_text.h Attach). A font file is read when the first name asks for it.
//
// A part of a name (cut to its place, or what is in view of a text box) is drawn in the font chosen for the whole name.
// The width of two parts side by side is the sum of theirs.
//
// Failure: once the fonts are switched off after an error, '?' for each such letter, by the game. All languages' fonts
// share that switch (cjk/face.h), so an error in one read here takes them from the language in use too; a file is
// checked before anything is drawn with it (cjk/font_file.h).
//
// Threads: the game thread.
#pragma once

#include "core/lang/cjk/font_set.h"

#include <functional>
#include <string>
#include <vector>

namespace core::lang::name_text {

// A language folder with fonts of its own: the path with the separator at its end.
struct Folder {
    std::string path;
    cjk::FontNames fonts;
};
// The ones there are, in the order they are asked (core/lang/pack.h Prepare). letters: the game's letter table (the
// character - 0x20; 0: no picture), or nullptr: it has them all.
void SetFolders(std::vector<Folder> folders, const unsigned char *letters);

// The game's own way with letters of its fonts (Windows-1252 bytes).
struct Own {
    std::function<int(const char *bytes)> width;
    std::function<void(const char *bytes, int x)> draw;
};

// part, whole: UTF-8. Draw: font is the game's number for it, y as its text function takes it; returns where the pen
// ends, x + Width.
int Width(const std::string &part, const std::string &whole, const Own &own);
int Draw(const std::string &part, const std::string &whole, int x, int y, int font, const Own &own);

} // namespace core::lang::name_text
