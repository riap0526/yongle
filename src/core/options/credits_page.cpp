// See credits_page.h.
#include "core/options/credits_page.h"

#include "core/lang/cjk/utf8.h"
#include "core/lang/setting.h"
#include "core/lang/strings.h"
#include "core/options/language_row.h"
#include "core/options/menu_text.h"
#include "core/options/options_host.h"
#include "core/options/setting_rows.h"
#include "core/settings/settings.h"

#include <string>

namespace core::options::credits {
namespace {

namespace mt = core::options::menu_text;
using core::lang::Str;
using core::lang::Tr;

constexpr size_t kMostBytes = 1000; // of one language's names: pack.ini is somebody else's file

const char *const *g_helpers = nullptr;
const std::vector<core::lang::Language> *g_forTest = nullptr;

const std::vector<core::lang::Language> &Languages()
{
    return g_forTest ? *g_forTest : core::lang::setting::Offered();
}

bool Named(const core::lang::PackInfo &info)
{
    return !info.translators.empty() || !info.translatorsEn.empty() || !info.reviewedBy.empty();
}

bool Any()
{
    for (const core::lang::Language &l : Languages()) {
        if (Named(l.info)) {
            return true;
        }
    }
    return g_helpers && *g_helpers;
}

void Press()
{
    options_host::OpenOver(mt::kCreditsTitle, &Pages);
}

void Title(std::vector<Row> &rows, const std::string &text)
{
    Row r;
    r.kind = Kind::Header;
    r.label = text;
    rows.push_back(std::move(r));
}

// A text in as many rows as it needs.
void Lines(std::vector<Row> &rows, Painter &p, std::string text)
{
    if (text.size() > kMostBytes) {
        text.resize(core::lang::cjk::CutAt(text, kMostBytes));
        text += "...";
    }
    for (std::string &line : WrapText(p, text, Window::kTextLineW, Font::Label)) {
        Row r;
        r.kind = Kind::Text;
        r.label = std::move(line);
        rows.push_back(std::move(r));
    }
}

void AboutLanguage(std::vector<Row> &rows, Painter &p, const core::lang::Language &language)
{
    const core::lang::PackInfo &info = language.info;
    const std::string name = language_row::Drawable(info.name, info.nameEn);
    Title(rows, name.empty() ? language.folder : name);
    const std::string by = language_row::Drawable(info.translators, info.translatorsEn);
    const std::string checked = language_row::Drawable(info.reviewedBy, "");
    if (!by.empty()) {
        Lines(rows, p, core::lang::Format(mt::kLanguageBy, by));
    }
    if (!checked.empty()) {
        Lines(rows, p, core::lang::Format(mt::kCreditsChecked, checked));
    }
    if ((by.empty() && !info.translators.empty()) || (checked.empty() && !info.reviewedBy.empty())) {
        Lines(rows, p, core::lang::Format(mt::kCreditsNotShown, language.folder)); // names in letters there are no images of
    }
}

} // namespace

void Rows(std::vector<Row> &rows, const char *const *helpers)
{
    g_helpers = helpers;
    if (setting_rows::Dry() || !Any()) {
        return;
    }
    Row r;
    r.kind = Kind::Button;
    r.id = "credits";
    r.label = Tr(mt::kCreditsLabel);
    r.button = Tr(mt::kCreditsTitle);
    r.help = core::settings::GameNames(Tr(mt::kCreditsTip));
    r.press = &Press;
    rows.push_back(std::move(r));
}

std::vector<Page> Pages(Painter &p)
{
    Category all;
    for (const core::lang::Language &l : Languages()) {
        if (Named(l.info)) {
            AboutLanguage(all.rows, p, l);
        }
    }
    if (g_helpers && *g_helpers) {
        Title(all.rows, Tr(mt::kCreditsHelpers));
        std::string names;
        for (const char *const *name = g_helpers; *name; ++name) {
            names += (names.empty() ? "" : ", ") + std::string(*name);
        }
        Lines(all.rows, p, names);
    }
    Page page;
    page.categories.push_back(std::move(all));
    return {page};
}

void SetLanguagesForTest(const std::vector<core::lang::Language> *languages)
{
    g_forTest = languages;
}

} // namespace core::options::credits
