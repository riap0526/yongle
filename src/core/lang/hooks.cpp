// See hooks.h.
#include "core/lang/hooks.h"

#include "core/diag/guard.h"
#include "core/lang/game_texts.h"
#include "core/lang/originals.h"
#include "core/lang/setting.h"
#include "core/log.h"

#include <string>

namespace core::lang::hooks {
namespace {

using core::site::Original;
using core::site::Site;

using LangLoad_fn = int(__cdecl *)(const char *text, const char *messages);
// __thiscall taken as __fastcall (this in ecx, edx unused, the same stack arguments and ret 8), so that the detour
// and the trampoline have one type.
using KeyedLoad_fn = void *(__fastcall *)(void *self, void *unused, const char *file, const void *names);

LangLoad_fn o_langLoad = nullptr;
KeyedLoad_fn o_keyedLoad = nullptr;
const Site *g_langLoad = nullptr;
const Site *g_keyedLoad = nullptr;
core::diag::Feature g_feature{"language folder (core/lang)"};

bool g_pretended = false;
std::string g_lastText; // the text file the game asked for last
bool g_given = false; // the game has loaded a file of a language

struct Names {
    const char *in[2];
    const char *out[2];
    bool texts;        // lang_load's (else the event messages')
    bool gaps = false; // the event messages lack some that the English ones have
};

void RedirectNow(void *p)
{
    Names &n = *static_cast<Names *>(p);
    for (int i = 0; i < 2; ++i) {
        const char *to = n.in[i] ? Redirect(n.in[i], n.texts ? nullptr : &n.gaps) : nullptr;
        n.out[i] = to ? to : n.in[i];
        if (!n.texts) {
            return;
        }
    }
    if (n.in[0]) {
        g_lastText = n.in[0];
    }
}

// The language's files for the game's names; the game's own names when the feature is off or fails. After an error
// the texts that the game has already stay, and ours with them.
void Choose(Names *n)
{
    n->out[0] = n->in[0];
    n->out[1] = n->in[1];
    if (core::diag::Enabled(g_feature) && !core::diag::Guarded(g_feature, &RedirectNow, n)) {
        core_log("language: the game's English texts from now on (an error)");
        if (!g_given) {
            Use(nullptr);
        }
        n->out[0] = n->in[0];
        n->out[1] = n->in[1];
        n->gaps = false;
    }
    g_given = g_given || n->out[0] != n->in[0] || n->out[1] != n->in[1] || (game_texts::Supported() && !Current().empty());
}

void *CallKeyed(void *self, const char *file, const void *names)
{
    return Original(o_keyedLoad, *g_keyedLoad)(self, nullptr, file, names);
}

// keyed_text_load's object: +0 the names, +4 a pointer per name (0: no sentence was read for it), +8 the sentences,
// +0xc how many names, +0x10 0. It is set to nothing first; +4 or +8 stay 0 when something could not be loaded.
struct Events {
    const void *names;
    const char **sentences;
    char *text;
    int count;
    int unused;
};

bool Loaded(const Events &e)
{
    return e.sentences && e.text;
}

int __cdecl LangLoad_detour(const char *text, const char *messages)
{
    Names n{{text, messages}, {text, messages}, true};
    Choose(&n);
    const int r = Original(o_langLoad, *g_langLoad)(n.out[0], n.out[1]);
    if (n.out[0] != n.in[0]) { // also when only the texts were read: the game has them then
        originals::Keep(n.in[0]);
    }
    else {
        game_texts::Texts(n.in[0]);
    }
    if (n.out[1] == n.in[1]) {
        game_texts::Messages(n.in[1]);
    }
    return r;
}

// __thiscall as __fastcall: this in ecx, edx unused, the two arguments on the stack, popped by the callee (ret 8).
void *__fastcall KeyedLoad_detour(void *self, void *, const char *file, const void *names)
{
    Names n{{file, nullptr}, {file, nullptr}, false};
    Choose(&n);
    if (n.out[0] == file) {
        LoadEvents(self, nullptr, file, false, names);
        return self;
    }
    if (LoadEvents(self, n.out[0], file, n.gaps, names)) {
        return self;
    }
    core_log("language: the event messages could not be loaded; the English ones");
    return CallKeyed(self, file, names);
}

int g_languages = 0;

void SetupNow(void *p)
{
    g_languages = SetupForGame(*static_cast<const GameFiles *>(p), setting::Wanted());
    g_pretended = PretendIfAsked();
}

} // namespace

bool LoadEvents(void *events, const char *language, const char *english, bool gaps, const void *names)
{
    Events &e = *static_cast<Events *>(events);
    if (!language) {
        CallKeyed(events, english, names);
        if (Loaded(e)) {
            game_texts::Events(english, static_cast<const game_texts::EventName *>(names), e.sentences, e.count);
            game_texts::PutRight(static_cast<const game_texts::EventName *>(names), e.sentences, e.count);
        }
        return Loaded(e);
    }
    Events other{};
    if (gaps) {
        CallKeyed(events, english, names);
        if (!Loaded(e)) {
            return false;
        }
        other = e; // the function forgets it without freeing it
    }
    CallKeyed(events, language, names);
    if (!Loaded(e)) {
        return false;
    }
    for (int i = 0; gaps && i < e.count && i < other.count; ++i) {
        if (!e.sentences[i]) {
            e.sentences[i] = other.sentences[i];
        }
    }
    game_texts::PutRight(static_cast<const game_texts::EventName *>(names), e.sentences, e.count);
    return true;
}

int CallLangLoad(const char *text, const char *messages)
{
    return Original(o_langLoad, *g_langLoad)(text, messages);
}

const std::string &LastText()
{
    return g_lastText;
}

const char *WhyFixed()
{
    if (g_pretended) {
        return "the texts are shown marked and longer, to look at the windows";
    }
    if (!o_langLoad || !o_keyedLoad) {
        return "the game's functions that load its texts are not both hooked";
    }
    return core::diag::Enabled(g_feature) ? nullptr : "an error earlier in this run";
}

void Attach(const Site &langLoad, const Site &keyedLoad, const GameFiles &files)
{
    g_langLoad = &langLoad;
    g_keyedLoad = &keyedLoad;
    const bool langOk = core::site::Matches(langLoad);
    const bool keyedOk = core::site::Matches(keyedLoad);
    if (!langOk) {
        core_log("language: %s at 0x%lx does not match; the game's English interface and message texts",
                 langLoad.name, static_cast<unsigned long>(langLoad.address));
    }
    if (!keyedOk) {
        core_log("language: %s at 0x%lx does not match; the game's English event messages", keyedLoad.name,
                 static_cast<unsigned long>(keyedLoad.address));
    }
    if (!langOk && !keyedOk) {
        core::diag::Disable(g_feature, "the sites do not match");
        return;
    }
    if (!core::diag::Guarded(g_feature, &SetupNow, const_cast<GameFiles *>(&files))) {
        core_log("language: the game's English texts (an error while looking at the languages folder)");
        Use(nullptr);
        return;
    }
    if (g_languages == 0 && !game_texts::PutsRight()) {
        return; // no language to choose and nothing to put right: no hooks
    }
    if (langOk && !core::site::Install(langLoad, &LangLoad_detour, o_langLoad)) {
        core_log("language: %s could not be hooked; the game's English interface and message texts", langLoad.name);
    }
    if (keyedOk && !core::site::Install(keyedLoad, &KeyedLoad_detour, o_keyedLoad)) {
        core_log("language: %s could not be hooked; the game's English event messages", keyedLoad.name);
    }
}

const core::site::Detour *Detours(const Site &langLoad, const Site &keyedLoad, int *count)
{
    g_langLoad = &langLoad;
    g_keyedLoad = &keyedLoad;
    static core::site::Detour detours[2];
    detours[0] = core::site::Detour{&langLoad, reinterpret_cast<void *>(&LangLoad_detour)};
    detours[1] = core::site::Detour{&keyedLoad, reinterpret_cast<void *>(&KeyedLoad_detour)};
    *count = 2;
    return detours;
}

} // namespace core::lang::hooks
