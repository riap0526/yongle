// Our own texts for players in another language. The English stays in the code, where the text belongs, with a key
// beside it:
//
//     const Str kZoom{"notice.zoom", "Zoom: {0}%"};
//
// and is shown through Tr (the translation, else the English) or Format (the same with its values put in). A
// translation comes from the language folder's common.txt and game.txt (core/lang/pack.h), one line each:
//
//     <key> <fingerprint> [r] = <translation>
//
// UTF-8. The fingerprint is the first 8 hex digits of the SHA-256 of the English the translation was made from ("-": not
// known); "r" says that somebody has read it over (nothing here depends on it). In the translation \n is a new line, \\ a
// backslash and \s a space (needed only at its start or end). Lines that start with '#' and blank lines are skipped;
// a key's later line replaces an earlier one, also one in the file read before.
//
// A translation that does not fit is not shown at all, the English is: made from another English text, other {values}
// than the English, a letter the game's fonts do not have (in a language without fonts of its own), not UTF-8, too long, empty. A translation is never a format
// string of the C library: its only special parts are the {values}, and Str does not turn into a const char * by itself.
//
// Everything but loading is in this header, so a file that only holds texts needs nothing else linked.
#pragma once

#include <atomic>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace core::lang {

struct Str {
    const char *key;
    const char *english;
    constexpr Str(const char *key, const char *english) : key(key), english(english) {}
};

// Set while a language's strings are in use (UseStrings); nullptr: English.
using Lookup = const char *(*)(const Str &);
inline std::atomic<Lookup> g_lookup{nullptr};
// How often the strings were changed (UseTable): who keeps a text compares it with the count from when it was made.
inline std::atomic<int> g_changes{0};
// A language folder is in use (pack.h Use), also one without texts of ours: the game's own texts are of any length then.
inline std::atomic<bool> g_folder{false};

// The text to show, UTF-8. Any thread. Without a usable translation it is s.english itself, the same pointer; a
// translation's text stays valid until the program ends, also after another language was chosen.
inline const char *Tr(const Str &s)
{
    const Lookup lookup = g_lookup.load(std::memory_order_acquire);
    return lookup ? lookup(s) : s.english;
}

// The length of the {value} at text[at], 0 when there is none: letters, digits and '_' between braces.
inline size_t ValueAt(std::string_view text, size_t at)
{
    if (text[at] != '{') {
        return 0;
    }
    for (size_t i = at + 1; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '}') {
            return i > at + 1 ? i + 1 - at : 0;
        }
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_')) {
            return 0;
        }
    }
    return 0;
}

// One value for Format: a number or a text (UTF-8).
class Value {
public:
    Value(int v) : text_(std::to_string(v)) {}
    Value(long v) : text_(std::to_string(v)) {}
    Value(unsigned v) : text_(std::to_string(v)) {}
    Value(unsigned long v) : text_(std::to_string(v)) {}
    Value(const char *v) : text_(v ? v : "") {}
    Value(const std::string &v) : text_(v) {}
    const std::string &Text() const { return text_; }

private:
    std::string text_;
};

// pattern with {0}, {1}... replaced by the values, in one pass: a value that itself has "{1}" in it stays as it is. A
// number past the values and a {name} are left as written (names such as {product} are filled in before, on the pattern).
template <typename... Values> std::string FormatPattern(std::string_view pattern, const Values &...values)
{
    const Value list[] = {Value(values)..., Value("")}; // the last one only keeps the array from being empty
    constexpr size_t count = sizeof...(Values);
    std::string out;
    for (size_t at = 0; at < pattern.size();) {
        const size_t length = ValueAt(pattern, at);
        size_t index = 0;
        bool number = length > 0 && length <= 4; // {0} .. {99}
        for (size_t i = at + 1; number && i + 1 < at + length; ++i) {
            number = pattern[i] >= '0' && pattern[i] <= '9';
            index = index * 10 + static_cast<size_t>(pattern[i] - '0');
        }
        if (number && index < count) {
            out += list[index].Text();
            at += length;
        }
        else {
            const size_t n = length > 0 ? length : 1;
            out.append(pattern, at, n);
            at += n;
        }
    }
    return out;
}

template <typename... Values> std::string Format(const Str &s, const Values &...values)
{
    return FormatPattern(Tr(s), values...);
}

// --- loading (core/lang/pack.cpp; strings.cpp) ---

// The first 8 hex digits of the English's SHA-256.
std::string Fingerprint(std::string_view english);

// One line of a strings file, without its line end.
struct Line {
    std::string key, fingerprint;
    bool readOver = false;
    std::string text; // the escapes undone
};
enum class LineKind { Skipped, Text, NotUnderstood }; // Skipped: blank or a comment
LineKind ReadLine(std::string_view line, Line *out);

// Whether the game's fonts can show the text: every character is in Windows-1252 and has an image in the game's letter
// table (character - 0x20 -> the number of its image, 0: none; or a list of our own made like it, core/lang/pack.h
// UseLetters; nullptr: only Windows-1252 is asked), or is a space or a new line. The {values} are not looked at. A no-break space the fonts do not have becomes a plain one. missing: the first character they do not have.
bool Showable(std::string *text, const unsigned char *letters, char32_t *missing);

// The longest translation, in bytes.
constexpr size_t kLongest = 4096;

struct StringFile {
    std::string name; // for the log
    std::string text;
};

// The strings of these files (a later file's line replaces an earlier one's), not in use yet; logs how many of each file
// are usable and why others are not. Never freed. ownFont: the language has fonts, for the texts with a character that
// Windows-1252 does not have; the others are drawn in the game's.
struct Table;
const Table *ReadStrings(const std::vector<StringFile> &files, const unsigned char *letters, bool ownFont = false);
int Count(const Table *table); // how many texts it has
// The strings from now on (nullptr: English). Texts handed out before stay valid.
void UseTable(const Table *table);
void UseStrings(const std::vector<StringFile> &files, const unsigned char *letters); // both
void UseEnglish();
// The English of a translation as it is shown, when it was asked for before and has nothing put in; else nullptr. For a
// language whose font was lost.
const char *EnglishOf(std::string_view shown);
// For the translator: a text of a language that had to be cut on the screen, logged once (at most 100 of a language).
void NoteCut(std::string_view text, int width);

// For looking at the windows without a translation (kPretendVariable, core/lang/pack.h): every text of ours as "\u00bf",
// the English, letters that make each of its lines `longer` percent longer, "\u00a1". A text on the screen without the two
// marks was never given to Tr; one without the second was cut. A text without a letter of its own ("{0}%") stays.
void UsePretended(int longer);

} // namespace core::lang
