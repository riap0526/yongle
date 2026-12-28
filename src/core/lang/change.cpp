// See change.h.
#include "core/lang/change.h"

#include "core/diag/guard.h"
#include "core/hook/site.h"
#include "core/lang/game_texts.h"
#include "core/lang/hooks.h"
#include "core/lang/originals.h"
#include "core/lang/setting.h"
#include "core/log.h"
#include "core/ui/notice.h"

#include <cstring>
#include <string>
#include <vector>

namespace core::lang::change {
namespace {

using core::site::At;

constexpr size_t kTextIndexSize = 0x1f5c, kMessagesIndexSize = 0x13898; // lang_load's reads
constexpr int kEventFields = 5;

core::diag::Feature g_feature{"changing the language (core/lang/change)"};
core::diag::Feature g_backFeature{"going back to English (core/lang/change)"};
core::diag::Feature g_rebuiltFeature{"texts made again after a change of language (core/lang/change)"};

const Game *g_game = nullptr;
std::string g_base;
bool g_forTest = false; // g_base is given, and the hooks are not asked
bool g_asked = false;
std::string g_before; // the setting's value for the language in use

// What the game holds of its texts.
struct Held {
    DWORD text = 0, messages = 0, events[kEventFields] = {};
    std::vector<BYTE> textIndex, messagesIndex;
};

Held Hold()
{
    const Memory &m = g_game->memory;
    Held h;
    h.text = *At<DWORD>(m.text);
    h.messages = *At<DWORD>(m.messages);
    std::memcpy(h.events, At<DWORD>(m.events), sizeof(h.events));
    const BYTE *index = At<BYTE>(m.textIndex);
    h.textIndex.assign(index, index + kTextIndexSize);
    index = At<BYTE>(m.messagesIndex);
    h.messagesIndex.assign(index, index + kMessagesIndexSize);
    return h;
}

void PutBack(const Held &h)
{
    const Memory &m = g_game->memory;
    *At<DWORD>(m.text) = h.text;
    *At<DWORD>(m.messages) = h.messages;
    std::memcpy(At<DWORD>(m.events), h.events, sizeof(h.events));
    std::memcpy(At<BYTE>(m.textIndex), h.textIndex.data(), kTextIndexSize);
    std::memcpy(At<BYTE>(m.messagesIndex), h.messagesIndex.data(), kMessagesIndexSize);
}

struct Load {
    const char *why = nullptr; // what failed (nullptr: nothing)
    bool done = false;
};

// The files of the language in use (pack.h Redirect) loaded into the game.
void LoadNow(void *p)
{
    Load &load = *static_cast<Load *>(p);
    const Memory &m = g_game->memory;
    // In an editor the game has another text file. The messages' name is not the one last given: that is no file then.
    const std::string last = hooks::LastText();
    const char *text = last.empty() ? g_game->text : last.c_str();
    const char *langText = Redirect(text), *langMessages = Redirect(g_game->messages);
    *At<DWORD>(m.text) = 0;
    *At<DWORD>(m.messages) = 0;
    const int r = hooks::CallLangLoad(langText ? langText : text, langMessages ? langMessages : g_game->messages);
    if (r != 1 || *At<DWORD>(m.text) == 0 || *At<DWORD>(m.messages) == 0) {
        load.why = *At<DWORD>(m.text) == 0 ? "its texts could not be loaded" : "its messages could not be loaded";
        return;
    }
    if (langText) {
        originals::Keep(text);
    }
    else {
        game_texts::Texts(text);
    }
    if (!langMessages) {
        game_texts::Messages(g_game->messages);
    }
    bool gaps = false;
    const char *langEvents = Redirect(g_game->events, &gaps);
    if (!hooks::LoadEvents(At<DWORD>(m.events), langEvents, g_game->events, gaps, At<void>(m.eventNames))) {
        load.why = "its event messages could not be loaded";
        return;
    }
    load.done = true;
}

// prepared in use and its files loaded, or everything as it was.
bool TryLoad(const Prepared *prepared, const Held &held, core::diag::Feature &feature, const char *what)
{
    const Prepared *before = Use(prepared);
    Load load;
    if (core::diag::Guarded(feature, &LoadNow, &load) && load.done) {
        return true;
    }
    PutBack(held);
    Use(before);
    core_log("language: %s: %s; the language before is back", what, load.why ? load.why : "an error");
    return false;
}

struct Wanted {
    std::string value;
    const Prepared *prepared = nullptr;
};

void PrepareNow(void *p)
{
    Wanted &w = *static_cast<Wanted *>(p);
    const char *why = nullptr;
    if (!g_forTest && !GameBase(&g_base, &why)) {
        core_log("language: %s", why);
        return;
    }
    w.prepared = Prepare(g_game->files, g_base, w.value, WindowsLanguage(), At<unsigned char>(g_game->files.letters), true);
}

void Rebuilt()
{
    if (!core::diag::Guarded(g_rebuiltFeature, [](void *) { g_game->rebuilt(); }, nullptr)) {
        core_log("language: some texts on the screen may stay in the old language or be cut");
    }
}

// Not changed, and what now.
void Tell(const Str &then)
{
    core::ui::notice::PostAnywhere(core::ui::notice::kLanguageNotChanged, &then);
}

void Change(const std::string &value)
{
    if (const char *why = g_forTest ? nullptr : hooks::WhyFixed()) {
        core_log("language: not changed: %s", why);
        setting::Set(g_before);
        core::ui::notice::PostAnywhere(core::ui::notice::kLanguageNotUsed);
        return;
    }
    Wanted w{value, nullptr};
    // Without what makes the texts on the screen again, some would stay in the old language.
    if (!core::diag::Enabled(g_feature) || !core::diag::Enabled(g_rebuiltFeature) ||
        !core::diag::Guarded(g_feature, &PrepareNow, &w)) {
        setting::Set(g_before);
        Tell(core::ui::notice::kLanguageRestart);
        return;
    }
    if (!w.prepared) {
        setting::Set(g_before);
        core::ui::notice::PostAnywhere(core::ui::notice::kLanguageNotUsed);
        return;
    }
    const std::string from = Current(), &to = Folder(w.prepared);
    if (from.empty() && to.empty()) { // e.g. from "auto" to "english"
        g_before = value;
        return;
    }
    const Held held = Hold();
    if (TryLoad(w.prepared, held, g_feature, to.empty() ? kEnglish : to.c_str())) {
        g_before = value;
        core_log("language: changed: %s -> %s", from.empty() ? kEnglish : from.c_str(), to.empty() ? kEnglish : to.c_str());
        Rebuilt();
        return;
    }
    // Back as it was. English is the language that is always there: from now on that one.
    if (from.empty()) {
        setting::Set(g_before);
        Tell(core::ui::notice::kLanguageBack);
        return;
    }
    if (!to.empty() && TryLoad(nullptr, held, g_backFeature, kEnglish)) {
        setting::Set(kEnglish);
        g_before = kEnglish;
        core_log("language: English from now on");
        Rebuilt();
        Tell(core::ui::notice::kLanguageBack);
        return;
    }
    setting::Set(g_before);
    Tell(core::ui::notice::kLanguageRestart);
}

void Ask()
{
    g_asked = true;
}

// The fonts of the language in use had an error: English from now on, at least our own texts.
void LeaveLostFonts()
{
    core_log("language: %s: its fonts had an error", Current().c_str());
    const bool hooked = g_forTest || !hooks::WhyFixed();
    if (!hooked || !TryLoad(nullptr, Hold(), g_backFeature, kEnglish)) {
        Use(nullptr);
    }
    setting::Set(kEnglish);
    g_before = kEnglish;
    Rebuilt();
    Tell(core::ui::notice::kLanguageBack);
}

} // namespace

void Attach(const Game &game)
{
    g_game = &game;
    originals::Attach(game.text, game.memory.text, game.memory.textIndex, game.names, "");
    g_forTest = false;
    g_before = setting::Wanted();
    setting::OnChange(&Ask);
}

void AttachForTest(const Game &game, const char *base)
{
    g_game = &game;
    originals::Attach(game.text, game.memory.text, game.memory.textIndex, game.names, base);
    g_before = setting::Wanted();
    g_base = base;
    g_forTest = true;
    g_asked = false;
    g_feature.off = g_backFeature.off = g_rebuiltFeature.off = false;
    setting::OnChange(&Ask);
}

void OnLoop()
{
    const bool lost = g_game && FontsLost();
    if ((!g_asked && !lost) || !g_game->ready()) {
        return;
    }
    if (g_asked) {
        g_asked = false;
        const std::string value = setting::Wanted();
        if (value != g_before) { // changed and changed back before the window closed
            Change(value);
        }
    }
    if (lost && FontsLost()) {
        LeaveLostFonts();
    }
}

} // namespace core::lang::change
