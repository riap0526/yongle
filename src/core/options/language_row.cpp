#include "core/options/language_row.h"

#include "core/lang/cjk/utf8.h"
#include "core/lang/setting.h"
#include "core/options/menu_text.h"
#include "core/settings/settings.h"

#include <string>

namespace core::options::language_row {
namespace {

namespace mt = core::options::menu_text;
namespace setting = core::lang::setting;

constexpr size_t kLongestName = 24; // bytes: about the value's box

// The first of the two that the game's fonts can show, else "".
std::string Drawable(std::string own, std::string english)
{
    if (!own.empty() && core::lang::ShowableNow(&own)) {
        return own;
    }
    return !english.empty() && core::lang::ShowableNow(&english) ? english : std::string();
}

std::string With(const core::lang::Str &text, const std::string &value)
{
    return core::lang::FormatPattern(core::settings::GameNames(core::lang::Tr(text)), value);
}

} // namespace

bool Offered()
{
    return !setting::Offered().empty();
}

void Names(std::vector<Row> &rows)
{
    if (rows.empty() || rows.back().id != "language") {
        return;
    }
    Row &r = rows.back();
    // The choices are the setting's: "auto", "english", then the languages in their order.
    const auto &languages = setting::Offered();
    const size_t before = r.choices.size() - languages.size();
    for (size_t i = 0; i < languages.size(); ++i) {
        const core::lang::PackInfo &info = languages[i].info;
        std::string name = Drawable(info.name, info.nameEn);
        if (name.size() > kLongestName) {
            name.resize(core::lang::cjk::CutAt(name, kLongestName));
        }
        r.choices[before + i] = name.empty() ? languages[i].folder : name;
        std::string help;
        const auto line = [&help](const std::string &text) { help += (help.empty() ? "" : "\n") + text; };
        const std::string by = Drawable(info.translators, info.translatorsEn);
        if (!by.empty()) {
            line(With(mt::kLanguageBy, by));
        }
        std::string version = info.madeFor;
        if (!version.empty() && core::lang::ShowableNow(&version)) {
            line(With(mt::kLanguageMadeFor, version));
        }
        if (languages[i].folder == core::lang::Current() && core::lang::SomeEnglish()) {
            line(With(mt::kLanguageSomeEnglish, ""));
        }
        r.choiceHelp[before + i] = help;
    }
}

} // namespace core::options::language_row
