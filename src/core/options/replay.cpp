// Replay map's check, message and question: see replay.h.
#include "core/options/replay.h"

#include "core/lang/strings.h"
#include "core/log.h"
#include "core/options/menu_text.h"
#include "core/options/pause_menu.h"

#include <utility>

namespace core::options::replay {

Answer Answer::MissingFile(std::string file, std::string folder)
{
    constexpr std::size_t kExtension = 4; // stays when the name is cut
    return Answer(Kind::MissingFile,
                  NamedText(menu_text::kReplayMissingFile, std::move(file), kExtension, std::move(folder)));
}

Answer Answer::MissingCity()
{
    return Answer(Kind::MissingCity, core::lang::Tr(menu_text::kReplayMissingCity));
}

void Ask(const ReplayGame &game, bool fromPause)
{
    const Answer answer = game.check ? game.check() : Answer::Yes();
    if (!answer.Can()) {
        core_log("%s: replay: not possible: %s", game.logPrefix, answer.Text().ForLog().c_str());
        game.show(core::lang::Tr(menu_text::kReplayCant), answer.Text());
        if (fromPause) {
            pause_menu::Reopen();
        }
        return;
    }
    pause_menu::AfterConfirm(game.confirm(), fromPause, game.run, game.logPrefix, "replay");
}

} // namespace core::options::replay
