// See hooks.h.
#include "core/lang/hooks.h"

#include "core/diag/guard.h"
#include "core/log.h"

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

struct Names {
    const char *in[2];
    const char *out[2];
};

void RedirectNow(void *p)
{
    Names &n = *static_cast<Names *>(p);
    for (int i = 0; i < 2; ++i) {
        const char *to = n.in[i] ? Redirect(n.in[i]) : nullptr;
        n.out[i] = to ? to : n.in[i];
    }
}

// The language's files for the game's names; the game's own names when the feature is off or fails.
void Choose(Names *n)
{
    n->out[0] = n->in[0];
    n->out[1] = n->in[1];
    if (core::diag::Enabled(g_feature) && !core::diag::Guarded(g_feature, &RedirectNow, n)) {
        core_log("language: the game's English texts from now on (an error)");
        n->out[0] = n->in[0];
        n->out[1] = n->in[1];
    }
}

int __cdecl LangLoad_detour(const char *text, const char *messages)
{
    Names n{{text, messages}, {text, messages}};
    Choose(&n);
    return Original(o_langLoad, *g_langLoad)(n.out[0], n.out[1]);
}

// __thiscall as __fastcall: this in ecx, edx unused, the two arguments on the stack, popped by the callee (ret 8).
void *__fastcall KeyedLoad_detour(void *self, void *, const char *file, const void *names)
{
    Names n{{file, nullptr}, {file, nullptr}};
    Choose(&n);
    return Original(o_keyedLoad, *g_keyedLoad)(self, nullptr, n.out[0], names);
}

void SetupNow(void *p)
{
    SetupForGame(*static_cast<const GameFiles *>(p));
    PretendIfAsked();
}

} // namespace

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
        return;
    }
    if (Current().empty()) {
        return; // nothing to redirect: no hooks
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
