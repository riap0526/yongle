// For whoever makes a language: what is wrong with its files, what is not translated yet and what does not fit, and the
// files to go on with, each text under its English. Asked for with "check = on" in pack.ini's [pack].
//
// Only texts in, texts out: no files, no windows, no game (offline tests). core/options/language_check.h gathers what is
// needed and writes the result. The report is in English only: it is for the translator, who reads the English anyway, and can
// be read by others when it is sent along.
#pragma once

#include "core/lang/eng_check.h"
#include "core/lang/originals.h"
#include "core/lang/pack.h"
#include "core/lang/strings.h"

#include <string>
#include <vector>

namespace core::lang::check {

// One text of ours, as the game layer lists them all (made from the code: src/games/<game>/our_texts.inc).
struct OurText {
    const char *key, *english;
    bool common; // it belongs in common.txt (both games have it), else in game.txt
    Str Text() const { return Str(key, english); }
};

// names: the game's own texts that are names to it, not for the player; the game has the English ones whatever a language says.
struct GameTexts {
    GameTexts(const OurText *ours, int count, const originals::Names &names) : ours(ours), count(count), names(names) {}
    const OurText *ours; // sorted by key
    int count;
    originals::Names names;
};

// pack.ini's [pack] check = on.
bool Asked(const std::string &ini);

// The names (above) that are not the English ones in a language's text file that CheckText lets through: "group 9, text 5:
// ...". Both are the whole files.
std::vector<std::string> ChangedNames(const std::string &lang, const std::string &english, const GameTexts &texts);

struct OurFile {
    std::string name; // "common.txt"
    bool there = false;
    std::string text;
};

struct GameFileFound {
    std::string name;
    bool there = false;
    Verdict verdict{false, {}, {}};
    std::vector<std::string> changedNames;
    std::string lines = {}; // the language's file with the same texts in lines ("text.txt"), when there is one
};

// A text that was longer than its place.
struct Cut {
    std::string text, shown; // whole, and as it is on the screen
    int wide = 0, room = 0;  // pixels, or bytes
    std::string where;       // "Pericles options: General"
    bool bytes = false;
};

struct Given {
    explicit Given(const GameTexts &texts) : texts(texts) {}
    const GameTexts &texts;
    std::string product, version, folder; // "Pericles", "0.2.0", the language's folder name
    PackInfo info;                        // not ok: nothing but why is told
    std::vector<OurFile> ours;            // in the order the game reads them: common.txt, game.txt
    std::vector<GameFileFound> gameFiles;
    // Whether the fonts have every character of a text; nullptr: not asked.
    bool (*showable)(std::string *text) = nullptr;
    std::vector<Cut> cuts;
};

struct Made {
    std::string report;       // report.txt
    std::string common, game; // common.txt and game.txt to go on with ("" when pack.ini cannot be used)
    // Of the texts the game has: shown in the language; there but not used; without a translation. Together all of them.
    int shown = 0, notUsed = 0, notTranslated = 0;
    int changed = 0, otherValues = 0; // of notUsed: the English changed; other {values}
    int tooWide = 0;
};

Made Make(const Given &given);

} // namespace core::lang::check
