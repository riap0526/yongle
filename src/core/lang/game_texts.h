// The game's own texts out of a language folder's files in lines (text.txt, mm.txt, eventmsg.txt; the format of
// core/lang/strings.h, "<key> <fingerprint> [r] = <translation>"), so that a translation needs none of the game's English:
//
//   text.txt      the interface texts:  <group>.<index>
//   mm.txt        the messages:         <number>.title, .subtitle, .body
//   eventmsg.txt  the event messages:   the name of the sentence; #2, #3 for one that is in the file again
//
// The game loads its English file as always. Then the texts are made again in memory of ours, each with its translation
// when that fits, and only the game's index is changed: it finds a text by an offset from its buffer (an event message by a
// pointer), wherever that leads. The game's buffer stays where it is and is freed by the game; ours are never freed, since
// the game may hold a pointer into them. No file is written.
//
// A translation that does not fit is not shown, the English is: made from another English text; values (%d, #) that are not the
// English ones in the same order; a link of the English left out, a [tag] that is not in it; not UTF-8; a letter the fonts do not have
// (a language without fonts of its own); empty; longer than the room the game has for it (core/lang/text_room.h). So are the
// texts the game uses as names (Game::fixed).
//
// Failure: an error switches this off; the texts are the English ones from the next load on, and the index is only changed
// after everything was made.
//
// Threads: the game thread.
#pragma once

#include "core/lang/originals.h"
#include "core/lang/text_room.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace core::lang::game_texts {

// One of the game's texts that is not a text to it but a name.
using Fixed = originals::NameText;

// A mistake in a text of the English game: the words `wrong` in it are to be `right`. Only in the text with this fingerprint and
// this many bytes; one of another release of the game stays as it is. A text may have several, one row each. Words that are not in
// it exactly once stay, and the log says so.
struct Wrong {
    const char *name, *fingerprint;
    int bytes;
    const char *wrong, *right;
};
struct Wrongs {
    const Wrong *rows = nullptr;
    int count = 0;
};

// Interface texts that are the same in every language (unused places, names inside the program): the numbers first to last of a
// group. One without a translation is not told as left in English.
struct SameTexts {
    int group, first, last;
};

// What the game layer says about its files.
struct Game {
    unsigned long text, textIndex;         // the pointer to the texts; 1000 groups of (offset, count)
    unsigned long messages, messagesIndex; // the pointer to the messages' texts; the file's first 0x13898 bytes
    const Fixed *fixed;
    int fixedCount;
    int noticeGroup, noticeMost; // the group of the city's notices and the bytes one has room for
    int titleMost, eventMost;    // the bytes for an event message's title or reason (its name says so), and for the others
    // The mistakes: in the event messages (by a sentence's name), the interface texts (<group>.<index>), the messages
    // (<number>.<field>) and the text files of adventures (<adventure>:<field>).
    Wrongs wrongEvents = {}, wrongTexts = {}, wrongMessages = {}, wrongAdventures = {};
    // The text file of the editors, and what stays English in it besides `fixed`: names an editor puts into its boxes, from
    // where they are stored in a map.
    const char *editorFile = nullptr;
    const Fixed *editorFixed = nullptr;
    int editorFixedCount = 0;
    // The places without a check of the length that the interface texts go into.
    const text_room::Rooms *rooms = nullptr;
    const SameTexts *same = nullptr;
    int sameCount = 0;
};

// Before the languages are looked at (core/lang/hooks.h Attach). Without it a language's files in lines are not used.
void Attach(const Game &game);
bool Supported();
const Game *Attached(); // nullptr: none
// The game has mistakes to put right (Game::wrongEvents ...), in English too.
bool PutsRight();

// --- the lines ---

struct Entry {
    std::string fingerprint, text;
};
// A file's lines by their keys, in lower case.
struct Lines {
    std::string name; // for the log
    std::map<std::string, Entry, std::less<>> entries;
};
// The later of two lines with the same key counts. log: how many are not understood.
Lines ReadLines(const std::string &name, std::string_view file, bool log);

// How a language's texts are shown.
struct Letters {
    bool ownFonts;               // UTF-8; else the game's bytes
    const unsigned char *table;  // the game's letter table (core/lang/strings.h Showable), or nullptr
};
// text as the game is to hold it, or why it cannot be shown (nullptr: it can). What the game reads as something else than a
// letter ('@', '#', '[', '&') has none in its fonts: what is in the English text too, and the text's own [tags], can stay.
const char *Prepare(std::string *text, const Letters &letters, std::string_view english = {});

using Tags = std::vector<std::string>;
// Why a translation does not go with its English (nullptr: it does). tags: nullptr: its [tags] are to be the English text's.
// Else (an event message, in which the game puts something in the place of each): the English text's or these, and any may be
// left out; one it cannot fill in ends the text there, and one of another kind of message may ask for what is not there.
const char *Misfit(std::string_view english, std::string_view translation, const Tags *tags);

// Reasons of Translate and of those below that whoever makes the language is told more about (core/lang/check.h).
inline constexpr char kNoTranslation[] = "no translation";
inline constexpr char kOtherEnglish[] = "it was made from another English text";
inline constexpr char kNoLetters[] = "the game's fonts do not have all of its letters";
inline constexpr char kNotUtf8[] = "not UTF-8";
inline constexpr char kNoRoom[] = "it is longer than the room the game has for it";
inline constexpr char kIsName[] = "it is a name the game itself looks for, which stays in English";

// The bytes for an English text of the game, or false: it stays. *why: the reason, nullptr when there is nothing to
// translate in it.
struct Asked {
    std::string_view key, english;
    const Tags *tags;
};
bool Translate(const Lines &lines, const Letters &letters, const Asked &asked, std::string *out, const char **why);

// --- the files ---

struct Result {
    int used = 0, left = 0; // translated; in English although there is something to translate
    int right = 0;          // mistakes put right in those that are in English
    std::string first;      // the first of those and why
};

// What becomes of one text, for the check of a language: each the game looks for in the lines, and a name that has a line.
struct Told {
    std::string key;           // in lower case
    std::string english;       // the game's bytes, with its mistakes put right
    std::string fingerprint;   // of the text as the game has it
    const char *why = nullptr; // it stays in English; nullptr: it is translated
    size_t bytes = 0, most = 0; // kNoRoom: with what is next to it, and the room; translated: most > 0: the game cuts it there
    bool needsNone = false;    // it has no translation and is the same in every language (Game::same)
};
using AllTold = std::vector<Told>;

// A whole text file of the game as it is after loading, in English.
struct MadeTexts {
    std::string texts;             // starts with a zero, which belongs to no text: the game looks at the byte before one
    std::vector<uint32_t> offsets; // each group's, in texts; kStays: a group without texts that starts nowhere
};
constexpr uint32_t kStays = 0xffffffff;
// english: the file; editor: it is the editors'; false: it is no such file (nothing made). told: every text by its number, and
// nothing is logged.
bool MakeTexts(const std::string &english, const Lines &lines, const Letters &letters, const Game &game, MadeTexts *made,
               Result *result, bool editor = false, AllTold *told = nullptr);

struct MadeMessages {
    std::string texts;
    std::vector<uint32_t> offsets; // three a message; 0: it has none, or stays where it is
};
bool MakeMessages(const std::string &english, const Lines &lines, const Letters &letters, const Game &game, MadeMessages *made,
                  Result *result, AllTold *told = nullptr);

// The event messages, in the game's object (core/lang/hooks.cpp Events): its table of names (a number and a name each, the
// last name nullptr), a pointer to each sentence (nullptr: none) and how many there are.
struct EventName {
    int number;
    const char *name;
};
struct MadeEvents {
    std::string texts;
    std::vector<std::pair<int, size_t>> places; // which sentence is where in texts
};
void MakeEvents(const EventName *names, const char *const *sentences, int count, const Lines &lines, const Letters &letters,
                const Game &game, MadeEvents *made, Result *result, AllTold *told = nullptr);

// The texts of the game's file name (as the game opens it) in the language in use, when it has them in lines, and the mistakes in
// those that are English put right: right after the game loaded the English file. Nothing when the game has not loaded that one,
// or when there is nothing to change.
void Texts(const char *name);
void Messages(const char *name);
void Events(const char *name, const EventName *names, const char **sentences, int count);
// The mistakes in the sentences that are English (Game::wrongEvents), put right in memory of ours: after Events, whose fingerprints
// are the game's own English's. In English too.
void PutRight(const EventName *names, const char **sentences, int count);
// The same for a field of an adventure's text file; false: nothing to put right (or an error).
bool RightAdventure(std::string_view adventure, std::string_view field, std::string_view english, std::string *out);

} // namespace core::lang::game_texts
