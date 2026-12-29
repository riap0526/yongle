// The room the game has for its texts. It copies some of them, often two or three behind each other with a number between, into a
// place of a fixed size and never looks at their lengths: its English fits. A translation that is longer would be written over
// what comes after that place, on the stack over the address the function returns to, and the game crashes. So the lengths are
// looked at when a language is read, and what does not fit stays in English.
//
// The game layer lists its places (Row) and which texts go into each. What counts is their sum: a long text is all right next to a
// short one. The lengths are the bytes the game gets (UTF-8, or a byte a letter), not letters.
//
// Texts that go into no place of the list get a limit no real translation comes near (Far), against broken files.
//
// Only numbers in and out: no files, no game (offline tests).
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace core::lang::text_room {

// One of the texts that go into a place: a text out of `first` .. `last` of a group (last kAll: to its end).
constexpr short kAll = 0x7fff;
struct Part {
    short group = -1; // -1: no part
    short first = 0, last = 0;
    short times = 1;  // so many of them, one behind the other
    bool or_ = false; // instead of the part before, which may come from several groups: the longest of both counts
};

constexpr int kMostParts = 10;
struct Row {
    int bytes; // of the place
    int other; // of it for what is no text of the files: the zero at the end, spaces, numbers, names a player gives
    bool editorOnly;
    Part parts[kMostParts];
};
// Messages `first`, first + step .. `last`, whose titles are copied into a place of so many bytes. The first row with a message counts.
struct Titles {
    int first, last, step, bytes;
};
struct Rooms {
    const Row *rows = nullptr;
    int count = 0;
    const char *editorFile = nullptr; // the text file with which editorOnly rows count (nullptr: none)
    const Titles *titles = nullptr;
    int titleCount = 0;
};

// A text by its place in the file, with its length in English and as it would be shown.
struct Text {
    int group, index;
    size_t english, bytes;
};

struct TooLong {
    size_t text;    // its number in the list given
    size_t bytes;   // of it, with those next to it in the place
    size_t most;    // that fit
};

// Which of the texts have to stay in English. Of a place that is too small it is the longest text of each part, until the rest
// fits: texts that are shown together are in one language then. Texts as long as the English one or shorter are never in it.
std::vector<TooLong> Check(const Rooms &rooms, const std::vector<Text> &texts, bool editor);

// How many bytes the title of a message can have when that is less than it has: english, bytes: the title's. 0: it fits, or it is as
// long as the English one or shorter.
size_t TitleTooLong(const Rooms &rooms, int message, size_t english, size_t bytes);

// More bytes than a translation of so many can have.
bool Far(size_t english, size_t bytes);

// For the log and the check of a whole file: "167.19: 612 bytes with the texts next to it, the game has room for 486".
std::string Tell(const Text &text, const TooLong &tooLong);

} // namespace core::lang::text_room
