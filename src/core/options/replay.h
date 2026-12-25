// "Replay map" asks a check of the game layer's first, before the question whether to leave the city: whether the
// mission of the city in memory can be started again, and if not, what is missing. A mission that cannot be replayed
// is said in the game's own box and nothing else happens: no empty city, no other mission. Shared by every game layer;
// nothing here knows a game address.
//
// Threads: the game thread.
#pragma once

#include <string>
#include <utility>

namespace core::options::replay {

// What a check found. Built by one of the functions below, so that no field is forgotten.
class Answer {
public:
    enum class Kind {
        Yes,
        MissingFile, // a file of the mission is not there
        MissingCity, // the mission starts with the city of an earlier one, and that save is not there
        Other,       // a reason of the game layer's own, a whole sentence
    };

    static Answer Yes()
    {
        return Answer(Kind::Yes, {}, {});
    }
    // file: with its extension, as the player sees it in the folder (folder: its name alone).
    static Answer MissingFile(std::string file, std::string folder)
    {
        return Answer(Kind::MissingFile, std::move(file), std::move(folder));
    }
    static Answer MissingCity()
    {
        return Answer(Kind::MissingCity, {}, {});
    }
    static Answer Other(std::string sentence)
    {
        return Answer(Kind::Other, std::move(sentence), {});
    }

    bool Can() const
    {
        return kind_ == Kind::Yes;
    }
    Kind What() const
    {
        return kind_;
    }
    // The sentence for the player ("" when the mission can be replayed).
    std::string Text() const;

private:
    Answer(Kind kind, std::string text, std::string folder)
        : kind_(kind), text_(std::move(text)), folder_(std::move(folder))
    {
    }

    Kind kind_;
    std::string text_, folder_;
};

// A file's name without the characters the games' text drawing takes as codes or cannot draw (the games' own campaigns
// start with one, to sort them), a long one cut.
std::string ShownName(const std::string &name);

struct ReplayGame {
    using Check_fn = Answer (*)();
    using Show_fn = void (*)(const char *title, const char *text);
    using Confirm_fn = bool (*)();
    using Void_fn = void (*)();

    ReplayGame(const char *logPrefix, Check_fn check, Show_fn show, Confirm_fn confirm, Void_fn run)
        : logPrefix(logPrefix), check(check), show(show), confirm(confirm), run(run)
    {
    }

    const char *logPrefix;
    Check_fn check;     // only looks: the game's state stays as it is (nullptr: no check, the mission can be replayed)
    Show_fn show;       // the game's box with OK; returns once it is closed
    Confirm_fn confirm; // the question before leaving the city; true: Yes
    Void_fn run;        // the replay itself
};

// Replay map, chosen in the File menu or in the pause menu (fromPause: it comes back after OK or No).
void Ask(const ReplayGame &game, bool fromPause);

} // namespace core::options::replay
