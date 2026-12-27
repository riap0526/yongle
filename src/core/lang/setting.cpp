// See setting.h.
#include "core/lang/setting.h"

#include "core/settings/settings.h"

#include <iterator>

namespace core::lang::setting {
namespace {

using core::settings::Effect;
using core::settings::Item;
using core::settings::Type;

// The values that are no folder, and their names in the debug panel; the folders come after them.
const char *const kValues[] = {"auto", "english"};
const char *const kLabels[] = {"auto (the language Windows uses)", "english (the original English texts)"};

int g_index = -1;
void (*g_changed)() = nullptr;
bool g_setting = false; // Set is at work

// What the setting's item points to: made once, never changed.
struct Choices {
    std::vector<Language> languages;
    std::vector<std::string> labels;
    std::vector<const char *> values, shown;
};

// base: the game's folder (nullptr: found).
const Choices &Made(const GameFiles *files, const std::string *given)
{
    static const Choices &choices = *[files, given] {
        Choices *c = new Choices;
        std::string base = given ? *given : std::string();
        const char *why = nullptr;
        if (files && (given || GameBase(&base, &why))) {
            c->languages = Languages(*files, base, false);
        }
        c->values.assign(std::begin(kValues), std::end(kValues));
        c->labels.assign(std::begin(kLabels), std::end(kLabels));
        for (const Language &l : c->languages) {
            c->values.push_back(l.folder.c_str());
            c->labels.push_back(l.info.nameEn.empty() ? l.folder : l.folder + " (" + l.info.nameEn + ")");
        }
        for (const std::string &label : c->labels) {
            c->shown.push_back(label.c_str());
        }
        return c;
    }();
    return choices;
}

void RegisterItem(const GameFiles &files, const std::string *base)
{
    Item item = Item{"ui", "language", "Language",
              "The language of the game's texts. auto: the language Windows uses, if it is in the languages folder, "
              "otherwise English; english: the original English texts; or the name of a folder in the languages folder.",
              Type::Choice, "auto", Effect::Live, true, true, 0, 0, 0, nullptr, kValues, kLabels, 2};
    const Choices &c = Made(&files, base);
    item.choices = c.values.data();
    item.choiceLabels = c.shown.data();
    item.choiceCount = static_cast<int>(c.values.size());
    item.inPanel = item.editable = !c.languages.empty();
    g_index = core::settings::Register(item);
    core::settings::OnChange(g_index, [](int, const char *, bool initial) {
        if (!initial && !g_setting && g_changed) {
            g_changed();
        }
        return true;
    });
}

} // namespace

void Register(const GameFiles &files)
{
    RegisterItem(files, nullptr);
}

void RegisterForTest(const GameFiles &files, const std::string &base)
{
    RegisterItem(files, &base);
}

const std::vector<Language> &Offered()
{
    return Made(nullptr, nullptr).languages;
}

std::string Wanted()
{
    if (g_index < 0) {
        return kAuto;
    }
    char value[core::settings::kValueSize];
    core::settings::Value(g_index, value, sizeof(value));
    return value;
}

void OnChange(void (*changed)())
{
    g_changed = changed;
}

void Set(const std::string &value)
{
    if (g_index >= 0) {
        g_setting = true;
        core::settings::Request(g_index, value.c_str(), true);
        core::settings::RunPending();
        g_setting = false;
    }
}

bool NextForRun()
{
    const std::vector<Language> &languages = Offered();
    if (languages.empty()) {
        return false;
    }
    const std::string now = Wanted();
    std::string next = languages[0].folder;
    for (size_t i = 0; i < languages.size(); ++i) {
        if (languages[i].folder == now) {
            next = i + 1 < languages.size() ? languages[i + 1].folder : kEnglish;
        }
    }
    core::settings::Request(g_index, next.c_str(), false);
    core::settings::RunPending();
    return true;
}

} // namespace core::lang::setting
