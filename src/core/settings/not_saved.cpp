#include "core/settings/not_saved.h"

#include "core/game.h"
#include "core/lang/cjk/utf8.h"
#include "core/lang/strings.h"
#include "core/output/sdl_output.h"
#include "core/settings/settings.h"
#include "core/ui/notice.h"

#include <string>

namespace {

using namespace core::ui::notice;

std::string Shown(const core::lang::Str &text)
{
    const char *const file = core_game()->ini_file_utf8;
    const std::string shown = core::lang::Format(text, file);
    return core::lang::cjk::Classify(shown) == core::lang::cjk::Kind::NeedsFont // letters the output's line does not have
               ? core::lang::FormatPattern(text.english, file)
               : shown;
}

void TellNotSaved()
{
    core::output::SetNotice(Shown(kSettingsNotSaved).c_str(), 10000);
}

} // namespace

extern "C" void core_settings_notices(void)
{
    core::settings::SetNotSaved(&TellNotSaved);
    if (core::settings::Unread()) {
        core::output::SetNoticeFromFirstFrame(Shown(kSettingsNotRead).c_str(), 20000);
    }
}
