// A sentence for a message box, with or without a file's name in it. The game's box is one line, as wide as its text, and
// what lies past the screen's sides is not seen: a long name is cut, as little as the screen needs (pause_menu FitText);
// the log has the whole of it.
//
// The name is kept in the game's bytes, one a letter, and cut there; the sentence comes out as UTF-8.
#pragma once

#include <cstddef>
#include <cstring>
#include <string>
#include <utility>

#include "core/lang/convert.h"
#include "core/lang/strings.h"

namespace core::options {

class NamedText {
public:
    // A whole sentence, UTF-8, shown as it is.
    NamedText(std::string sentence) : whole_(std::move(sentence)) {}
    NamedText(const char *sentence) : whole_(sentence) {}
    // sentence: {0} is the name, {1} the folder, if there is one (both in the game's bytes). ending: the name's last
    // letters, which stay when it is cut (4: its extension).
    NamedText(const core::lang::Str &sentence, std::string name, std::size_t ending = 0, std::string folder = {})
        : sentence_(sentence), named_(true), name_(std::move(name)), shown_(Shown(name_)), folder_(std::move(folder)),
          ending_(ending < shown_.size() ? ending : 0)
    {
    }

    // For the box: the whole name, or only its first letters, "..." and its ending.
    std::string Whole() const
    {
        return named_ ? With(shown_) : whole_;
    }
    std::string Cut(std::size_t letters) const
    {
        std::string s = shown_.substr(0, letters);
        while (!s.empty() && s.back() == ' ') {
            s.pop_back();
        }
        return With(s + "..." + shown_.substr(shown_.size() - ending_));
    }
    // How many letters Cut can choose from; 0 without a name.
    std::size_t Letters() const
    {
        return shown_.size() - ending_;
    }

    // For the log: the name as the file has it.
    std::string ForLog() const
    {
        return named_ ? With(name_) : whole_;
    }

    // A name as the games' text drawing shows it. Left out are the characters it takes as codes or cannot draw (the games'
    // own campaigns start with one, to sort them). It draws '_' as a space, but measures it as a wider letter.
    static std::string Shown(const std::string &name)
    {
        std::string s;
        for (const char c : name) {
            if (c == '_') {
                s += ' ';
            }
            else if (!std::strchr("#&@[]^{}", c)) {
                s += c;
            }
        }
        return s;
    }

private:
    std::string With(const std::string &name) const
    {
        return folder_.empty() ? core::lang::Format(sentence_, core::lang::FromGame(name))
                               : core::lang::Format(sentence_, core::lang::FromGame(name), core::lang::FromGame(folder_));
    }

    std::string whole_;
    core::lang::Str sentence_ = core::lang::Str(nullptr, nullptr); // (only with a name)
    bool named_ = false;
    std::string name_, shown_, folder_;
    std::size_t ending_ = 0;
};

} // namespace core::options
