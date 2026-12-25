// Replay map's check, message and question: see replay.h.
#include "core/options/replay.h"

#include "core/log.h"
#include "core/options/menu_text.h"
#include "core/options/pause_menu.h"

#include <cstdio>
#include <cstring>

namespace core::options::replay {

std::string Answer::Text() const
{
    switch (kind_) {
    case Kind::Yes: return "";
    case Kind::MissingFile: {
        char text[300];
        std::snprintf(text, sizeof(text), menu_text::kReplayMissingFile, ShownName(text_).c_str(), folder_.c_str());
        return text;
    }
    case Kind::MissingCity: return menu_text::kReplayMissingCity;
    case Kind::Other: return text_;
    }
    return "";
}

std::string ShownName(const std::string &name)
{
    // Long enough for every file that comes with the games; the box has one line, which grows with its text, and must
    // fit on a screen 800 pixels wide.
    constexpr std::size_t kLongest = 36, kEnd = 4;
    std::string s;
    for (const char c : name) {
        if (!std::strchr("#&@[]^{}", c)) {
            s += c;
        }
    }
    if (s.size() > kLongest) { // the end stays: it is the extension
        s = s.substr(0, kLongest - 3 - kEnd) + "..." + s.substr(s.size() - kEnd);
    }
    return s;
}

void Ask(const ReplayGame &game, bool fromPause)
{
    const Answer answer = game.check ? game.check() : Answer::Yes();
    if (!answer.Can()) {
        const std::string text = answer.Text();
        core_log("%s: replay: not possible: %s", game.logPrefix, text.c_str());
        game.show(menu_text::kReplayCant, text.c_str());
        if (fromPause) {
            pause_menu::Reopen();
        }
        return;
    }
    pause_menu::AfterConfirm(game.confirm(), fromPause, game.run, game.logPrefix, "replay");
}

} // namespace core::options::replay
