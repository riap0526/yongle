#include "core/options/hotkeys_page.h"

#include "core/input/keys.h"
#include "core/options/menu_text.h"
#include "core/options/setting_rows.h"
#include "core/settings/settings.h"
#include "core/ui/hotkey.h"

#include <utility>

namespace core::options::hotkeys_page {

using core::lang::Tr;

namespace keys = core::input::keys;
namespace mt = core::options::menu_text;
namespace sr = core::options::setting_rows;

Page Build(const KeyPageGame &game)
{
    Category c{"", {}};
    Row columns;
    columns.kind = Kind::Columns;
    columns.label = ""; // no "Action" (the titles are above the list)
    columns.rightLabel = Tr(mt::kColumnKey);
    columns.rightLabel2 = Tr(mt::kColumnAlternative);
    c.rows.push_back(std::move(columns));
    for (int s = 0; s < keys::kSectionCount; ++s) {
        sr::Header(c.rows, mt::KeySection(s));
        if (s == keys::kGlobal) { // ours first
            sr::Add(c.rows, "ui", "panel_key");
            sr::Add(c.rows, "debug", "screenshot_key");
            sr::Add(c.rows, "debug", "report_key");
            sr::Add(c.rows, "ui", "city_picture_key");
            sr::Add(c.rows, "ui", "minimap_picture_key");
        }
        for (int a = 0; a < keys::ActionCount(); ++a) {
            const keys::ActionInfo &info = keys::Action(a);
            if (info.section != s) {
                continue;
            }
            const size_t before = c.rows.size();
            sr::Add(c.rows, "keys", info.key);
            if (c.rows.size() == before || sr::Dry() || info.textGroup <= 0) {
                continue;
            }
            // The overlays: the game's own names, "See Water" as "Water overlay" (Augustus's).
            const std::string name = game.overlayName(info.textGroup, info.textIndex);
            if (!name.empty()) {
                c.rows.back().label = core::lang::Format(mt::kOverlayName, name);
            }
        }
    }
    return Page{Tr(mt::kHotkeysTitle), {std::move(c)}};
}

std::string OverlayWord(const std::string &gameText)
{
    const std::string see = Tr(mt::kOverlaySee);
    return gameText.compare(0, see.size(), see) == 0 ? gameText.substr(see.size()) : gameText;
}

const char *KeyNote(unsigned vk, unsigned mods, GameKeyNote gameNote)
{
    static std::string text;
    const core::lang::Str *ours = nullptr;
    if ((vk == VK_F5 && mods == 0) || (vk == VK_RETURN && mods == core::ui::kModAlt)) {
        ours = &mt::kKeyNoteWindow;
    }
    else if (vk == VK_F7 && mods == core::ui::kModShift) {
        ours = &mt::kKeyNoteResolution;
    }
    if (ours) {
        // Only the debug panel shows this, with a font that has no other letters: the English name.
        text = core::settings::GameNames(Tr(*ours));
        return text.c_str();
    }
    return gameNote ? gameNote(vk, mods) : nullptr;
}

} // namespace core::options::hotkeys_page
