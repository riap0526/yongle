// Checks that a game text file of another language can stand in for the English one the game was made with.
//
// The game reads its texts by position and never checks them: lang_get_string(group, index) counts strings from the
// group's offset without looking at the group's string count, and an event message whose name is missing from the
// file is a null pointer. A file of another edition or version (other groups, other counts) would show the wrong
// sentence or read past its buffer. So a file is used only when it has the same layout as the player's English one.
//
// Only bytes in, a verdict out: no files, no game (offline tests).
#pragma once

#include <string>
#include <vector>

namespace core::lang {

struct Verdict {
    bool ok;
    std::string why; // empty when ok: what does not match, for the log
};

// Interface texts (*Text.eng; both games): a 16-byte title, the group and string counts, 1000 index entries of
// (offset, count) up to 0x1f5c, then the strings. Same title and counts, the same count in every group, every offset
// inside the strings, and every group's strings ending inside the file.
Verdict CheckText(const std::string &lang, const std::string &english);

// Messages (*MM.eng): a 16-byte title, two counts, 1000 entries of 80 bytes up to 0x13898, then the strings; each
// entry's title, subtitle and body offsets at +0x44, +0x48, +0x4c. Same title and counts, every offset inside the
// strings with a terminating 0 after it.
Verdict CheckMessages(const std::string &lang, const std::string &english);

// The names of an event message file, read as the game reads it: ';' starts a comment to the end of the line, "..."
// is a sentence (a backslash before the line end continues it), any other run of characters above 0x20 is a name.
std::vector<std::string> KeyedNames(const std::string &text);

// Event messages: every name of the English file is in the language file (the game matches names without regard to
// case), so the game fills the same entries it fills from the English file.
Verdict CheckKeyed(const std::string &lang, const std::string &english);

} // namespace core::lang
