// See names.h.
#include "core/lang/names.h"

#include "core/diag/guard.h"
#include "core/lang/cjk/utf8.h"
#include "core/lang/game_texts.h"
#include "core/lang/pack.h"
#include "core/lang/strings.h"
#include "core/log.h"

#include <map>
#include <memory>
#include <optional>

namespace core::lang::names {
namespace {

using game_texts::Lines;

core::diag::Feature g_feature{"names in the language (core/lang/names)"};
constexpr size_t kMostKept = 4096; // answers; there are far fewer names in a game

// What was read of a language. Texts that were handed out stay: a Store is never freed.
struct Store {
    std::optional<Lines> names;                                  // read when the first one is asked for
    std::map<std::string, std::optional<Lines>, std::less<>> adventures;
    std::map<std::string, const char *, std::less<>> shown;      // every answer by what was asked; nullptr: as it is
};
Store *g_store = nullptr;
int g_of = -1; // core/lang/strings.h g_changes when it was made

// The store of the language in use.
Store &Now()
{
    const int changes = g_changes.load(std::memory_order_acquire);
    if (!g_store || g_of != changes) {
        g_store = new Store;
        g_of = changes;
    }
    return *g_store;
}

Lines Read(const std::string &file)
{
    std::string text, name;
    return ReadOfLanguage(file, &text, &name) ? game_texts::ReadLines(name, text, true) : Lines{name, {}};
}

struct Asked {
    std::string kept;       // what it is remembered by
    std::string key;        // in its file
    std::string_view adventure, english;
    size_t most;            // bytes; 0: any
    const char *text = nullptr;
};

void AskNow(void *p)
{
    Asked &a = *static_cast<Asked *>(p);
    Store &store = Now();
    const auto known = store.shown.find(a.kept);
    if (known != store.shown.end()) {
        a.text = known->second;
        return;
    }
    const Lines *lines = nullptr;
    if (a.adventure.empty()) {
        if (!store.names) {
            store.names = Read("names.txt");
        }
        lines = &*store.names;
    }
    else {
        std::optional<Lines> &file = store.adventures[std::string(a.adventure)];
        if (!file) {
            file = Read("adventures\\" + std::string(a.adventure) + ".txt");
        }
        lines = &*file;
    }
    std::string text;
    const char *why = nullptr;
    if (!lines->entries.empty()) {
        if (game_texts::Translate(*lines, CurrentLetters(), game_texts::Asked{a.key, a.english, nullptr}, &text, &why)) {
            if (a.most && text.size() > a.most) {
                core_log("language: %s: %s has %d bytes and the game has room for %d: it is cut", lines->name.c_str(),
                         a.key.c_str(), static_cast<int>(text.size()), static_cast<int>(a.most));
                text.resize(CurrentLetters().ownFonts ? cjk::CutAt(text, a.most) : a.most);
            }
            char *kept = new char[text.size() + 1];
            text.copy(kept, text.size());
            kept[text.size()] = '\0';
            a.text = kept;
        }
        else if (why && lines->entries.count(a.key)) { // a name without a line is any player's
            core_log("language: %s: %s: the English one is shown (%s)", lines->name.c_str(), a.key.c_str(), why);
        }
    }
    if (store.shown.size() >= kMostKept) {
        store.shown.clear();
    }
    store.shown[a.kept] = a.text;
}

const char *Ask(Asked &a)
{
    return core::diag::Guarded(g_feature, &AskNow, &a) ? a.text : nullptr;
}

bool InUse()
{
    return core::diag::Enabled(g_feature) && game_texts::Supported() && !Current().empty();
}

} // namespace

const char *Shown(Kind kind, std::string_view name)
{
    if (name.empty() || !InUse()) {
        return nullptr;
    }
    constexpr const char *kKinds[] = {"city.", "leader.", "adventure."};
    const std::string which = kKinds[static_cast<int>(kind)];
    std::string kept = which + std::string(name);
    Store &store = Now();
    if (const auto known = store.shown.find(kept); known != store.shown.end()) {
        return known->second; // asked for with every picture of the map
    }
    Asked a{std::move(kept), which + Fingerprint(name), {}, name, kind == Kind::Adventure ? 0 : kLongest};
    return Ask(a);
}

const char *AdventureText(std::string_view adventure, std::string_view field, std::string_view english)
{
    // The name becomes a part of a path: without a separator it stays in the folder.
    if (adventure.empty() || !InUse() || adventure.find_first_of("\\/:*?\"<>|") != std::string_view::npos) {
        return nullptr;
    }
    std::string key(field);
    for (char &c : key) {
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    }
    Asked a{"adventure\\" + std::string(adventure) + "\\" + key + "\\" + Fingerprint(english), key, adventure, english, 0};
    return Ask(a);
}

} // namespace core::lang::names
