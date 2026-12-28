// For the offline tests of the game layers: the language changed while the game runs (core/lang/change.h), with functions
// that load the texts as the game's do (what they read where, what they free, what they leave when something fails:
// checked by disassembly in both games) and that can fail or fault at every step. After each one everything the player
// sees must be of one language: the game's texts, its messages, its event messages, ours, and the files it would open.
#pragma once

#include "core/display/virtual_display.h"
#include "core/diag/guard.h"
#include "core/hook/site.h"
#include "core/lang/change.h"
#include "core/lang/font_text.h"
#include "core/lang/game_texts.h"
#include "core/lang/hooks.h"
#include "core/lang/originals.h"
#include "core/lang/pack.h"
#include "core/lang/setting.h"
#include "core/lang/strings.h"
#include "core/options/fit.h"
#include "core/options/language_row.h"
#include "core/options/options_host.h"
#include "core/settings/settings.h"
#include "core/ui/notice.h"

#include "credits_window.h"
#include "draw_accents.h"
#include "made_font.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <vector>

namespace language_change {

using core::lang::change::Game;
using core::lang::change::Memory;
using Check_fn = void (*)(bool ok, const char *what);

const core::lang::Str kOurs{"test.language", "ours:en"};

// Where the game's functions go wrong.
enum class Fail {
    None,
    NoText,         // the text file cannot be opened: 0, nothing touched
    NoTextMemory,   // no memory for the texts: the pointer 0, everything else read, 1
    NoMessages,     // the messages file cannot be opened: 0, the texts loaded
    NoMessagesMemory,
    FaultFirst,     // before anything
    FaultText,      // the new texts there, half of the index
    FaultMessages,  // the texts loaded, the messages half
    EventsNothing,  // the event messages: no memory for the pointers
    EventsNoText,   // ... for the sentences
    EventsFault,
    kCount,
};

struct World {
    const Game *game = nullptr;
    std::string base;
    Fail fail = Fail::None;
    int failures = 0; // how many loads go wrong still
    std::map<const void *, size_t> sizes; // the buffers the game holds
    std::vector<std::string> opened;
    bool ready = true;
    int rebuilt = 0;
    std::string rebuiltIn; // the language in use then
    bool rebuiltFaults = false;
};
inline World g_world;

inline std::string Read(const std::string &path, bool *ok)
{
    std::string s;
    std::FILE *f = std::fopen(path.c_str(), "rb");
    *ok = f != nullptr;
    if (f) {
        char b[4096];
        for (size_t n; (n = std::fread(b, 1, sizeof(b), f)) > 0;) {
            s.append(b, n);
        }
        std::fclose(f);
    }
    return s;
}

inline void Write(const std::string &path, const std::string &data)
{
    if (std::FILE *f = std::fopen(path.c_str(), "wb")) {
        std::fwrite(data.data(), 1, data.size(), f);
        std::fclose(f);
    }
}

// The names the game passes are relative to its folder, a language's file has the test's folder in it already.
inline std::string PathOf(const char *name)
{
    const std::string n = name;
    return n.compare(0, g_world.base.size(), g_world.base) == 0 ? n : g_world.base + n;
}

inline void Fault()
{
    *reinterpret_cast<volatile int *>(16) = 1;
}

inline bool FailsNow(Fail f)
{
    if (g_world.fail == f && g_world.failures > 0) {
        --g_world.failures;
        return true;
    }
    return false;
}

inline DWORD Buffer(const std::string &data)
{
    char *b = new char[data.size() + 1];
    std::memcpy(b, data.data(), data.size());
    b[data.size()] = 0;
    g_world.sizes[b] = data.size();
    return reinterpret_cast<DWORD>(b);
}

// free: whoever reads it afterwards reads this.
inline void Free(DWORD p)
{
    void *b = reinterpret_cast<void *>(p);
    if (g_world.sizes.count(b)) {
        std::memset(b, 0xdd, g_world.sizes[b]);
    }
}

inline int __cdecl LangLoad(const char *text, const char *messages)
{
    using core::site::At;
    const Memory &m = g_world.game->memory;
    if (FailsNow(Fail::FaultFirst)) {
        Fault();
    }
    g_world.opened.push_back(text);
    bool ok = false;
    std::string s = Read(PathOf(text), &ok);
    if (!ok || FailsNow(Fail::NoText)) {
        return 0;
    }
    if (*At<DWORD>(m.text)) {
        Free(*At<DWORD>(m.text));
        *At<DWORD>(m.text) = 0;
    }
    *At<DWORD>(m.text) = FailsNow(Fail::NoTextMemory) ? 0 : Buffer(s.substr(0x1f5c));
    std::memcpy(At<char>(m.textIndex + 0x1f40), s.data(), 0x1c);
    if (FailsNow(Fail::FaultText)) {
        std::memcpy(At<char>(m.textIndex), s.data() + 0x1c, 0x10);
        Fault();
    }
    std::memcpy(At<char>(m.textIndex), s.data() + 0x1c, 0x1f40);

    s = Read(PathOf(messages), &ok);
    if (!ok || FailsNow(Fail::NoMessages)) {
        return 0;
    }
    if (*At<DWORD>(m.messages)) {
        Free(*At<DWORD>(m.messages));
        *At<DWORD>(m.messages) = 0;
    }
    *At<DWORD>(m.messages) = FailsNow(Fail::NoMessagesMemory) ? 0 : Buffer(s.substr(0x13898));
    if (FailsNow(Fail::FaultMessages)) {
        std::memcpy(At<char>(m.messagesIndex), s.data(), 0x40);
        Fault();
    }
    std::memcpy(At<char>(m.messagesIndex), s.data(), 0x13898);
    return 1;
}

constexpr const char *kNames[] = {"PHRASE_fire", "PHRASE_flood", "PHRASE_quake"};
constexpr int kNameCount = 3;

inline void *__fastcall KeyedLoad(void *self, void *, const char *file, const void *names)
{
    DWORD *o = static_cast<DWORD *>(self);
    o[0] = reinterpret_cast<DWORD>(names);
    o[1] = o[2] = o[4] = 0;
    o[3] = kNameCount;
    if (FailsNow(Fail::EventsNothing)) {
        o[3] = 0;
        return self;
    }
    DWORD *sentences = new DWORD[kNameCount]();
    o[1] = reinterpret_cast<DWORD>(sentences);
    g_world.opened.push_back(file);
    bool ok = false;
    const std::string s = Read(PathOf(file), &ok);
    if (!ok || FailsNow(Fail::EventsNoText)) {
        return self;
    }
    char *text = new char[s.size() + 1]();
    o[2] = reinterpret_cast<DWORD>(text);
    size_t at = 0;
    for (int i = 0; i < kNameCount; ++i) {
        const size_t name = s.find(std::string(kNames[i]) + " \"");
        if (name == std::string::npos) {
            continue;
        }
        const size_t from = name + std::strlen(kNames[i]) + 2, to = s.find('"', from);
        sentences[i] = reinterpret_cast<DWORD>(text + at);
        std::memcpy(text + at, s.data() + from, to - from);
        at += to - from + 1;
        if (i == 1 && FailsNow(Fail::EventsFault)) {
            Fault();
        }
    }
    return self;
}

// The files of one language; pad: where its strings start, so that the index differs too. skipped: an event message it
// lacks.
// Besides group 0: the groups with names among their texts that stay English (9 the name a new player starts with, 53 the
// autosaves, 95 the fields of an adventure's or a campaign's text file, 96 the file a new one is copied from), the cities'
// names (21) and the names a player can take (197, in Emperor with a last one that ends the list; Emperor: 342 too, and the
// last of 341 is the one a new emperor starts with).
constexpr int kLastOfWindow = 17, kLastOfNames = 21;
constexpr DWORD kStrings = 2 + 17 + 2 + 4 + 2 + 2 + (kLastOfNames + 1) + (kLastOfWindow + 1) + 3;
inline std::map<int, std::vector<std::string>> Groups(const std::string &what)
{
    const std::string of = what.substr(what.find(':')); // ":" and the language
    std::vector<std::string> window;
    for (int i = 0; i < kLastOfWindow; ++i) {
        window.push_back("line " + std::to_string(i) + of);
    }
    window.push_back("My Name" + of);
    std::vector<std::string> names = {"Ivan" + of, "Olaf" + of};
    for (int i = 2; i < kLastOfNames; ++i) {
        names.push_back("name " + std::to_string(i) + of);
    }
    names.push_back("-DONE-" + of);
    return {
        {0, {what, "second"}},
        {9, {"title" + of, "", "b" + of, "c" + of, "d" + of, "Your Name Here" + of, "e" + of, "map" + of, "editor" + of,
             "demo" + of, "web" + of, of == ":fr" ? "no zero" + of : "", "n12" + of, "n13" + of, "n14" + of, "n15" + of, "n16" + of}},
        {21, {"Sparta" + of, "Athens" + of}},
        {53, {"autosave" + of + ".sav", "replay" + of + ".SAV", "window" + of, "last" + of}},
        {95, {"Its_Title" + of, "Its_Introduction" + of}},
        {96, {"Template" + of, "not found" + of}},
        {197, names},
        {341, window},
        {342, {"Names" + of, "Olga" + of, "Vera" + of}}};
}

inline std::string TextFile(const std::string &what, int pad)
{
    const std::string of = what.substr(what.find(':'));
    const std::map<int, std::vector<std::string>> groups = Groups(what);
    std::string s(0x1f5c, '\0'), texts(static_cast<size_t>(pad), ' ');
    std::memcpy(&s[0], "Test textfile", 13);
    const DWORD count = static_cast<DWORD>(groups.size());
    std::memcpy(&s[16], &count, 4);
    std::memcpy(&s[20], &kStrings, 4);
    s[24] = what.back(); // the start of the file differs too
    for (const auto &g : groups) {
        const DWORD at[2] = {static_cast<DWORD>(texts.size()), static_cast<DWORD>(g.second.size())};
        std::memcpy(&s[0x1c + 8 * static_cast<size_t>(g.first)], at, 8);
        for (const std::string &t : g.second) {
            texts += t + '\0';
        }
        if ((g.first == 9 || g.first == 53) && of != ":en") { // more texts than the number says, which the English file has not
            texts += std::string("more") + '\0' + "and more" + '\0';
        }
    }
    return s + texts;
}

// A text as the games' lang_get_string finds it (0x507bf0 and 0x5278b0, the same instructions).
inline const char *GameText(int group, int index)
{
    using core::site::At;
    const Memory &m = g_world.game->memory;
    const char *p = reinterpret_cast<const char *>(*At<DWORD>(m.text) + *At<DWORD>(m.textIndex + 8 * static_cast<DWORD>(group)));
    for (; index > 0; ++p) {
        const unsigned char before = static_cast<unsigned char>(p[-1]);
        index -= *p == 0 && (before >= 0x20 || before == 0) ? 1 : 0;
    }
    while (static_cast<unsigned char>(*p) < 0x20) {
        ++p;
    }
    return p;
}

// A language with nothing but its texts in lines (core/lang/game_texts.h). Its files' start and index are the English ones':
// the last letter of its name is the one of "en" (NotIn).
constexpr const char *kLines = "ln";
inline bool g_linesRun = false; // the game layer has them, and the cases below ran

// The texts that are names to the game are the English ones, the others of their groups the language's. What is wrong, or
// "". Emperor has more of them.
// In a language in lines the text after an empty name is English too: the game finds that one for the name.
inline std::string NamesNotIn(const std::string &lang)
{
    const std::string more = std::strstr(g_world.game->text, "Emperor") ? "en" : lang;
    const bool lines = lang == kLines, english = lang == "en" || lines; // the files' numbers of texts are the English ones'
    const struct {
        int group, index;
        std::string want;
    } rows[] = {{9, 0, "title:en"}, {9, 2, "b:" + lang}, {9, 4, "d:" + lang}, {9, 5, "Your Name Here:en"}, {9, 6, "e:" + lang},
                {9, 7, "map:en"}, {9, 8, "editor:" + lang}, {9, 9, "demo:" + lang}, {9, 10, "web:en"},
                {9, 11, "n12:en"}, // empty in English and nl, not in fr: what the game finds for it in the English file
                {9, 12, "n12:" + (lines ? "en" : more)}, {9, 13, "n13:" + more}, {9, 14, "n14:" + more}, {9, 15, "n15:" + more},
                {9, 16, "n16:" + more},
                {9, 17, english ? "Sparta:" + lang : "more"}, {53, 4, english ? "Its_Title:en" : "more"}, // past their numbers
                {53, 0, "autosave:en.sav"}, {53, 1, "replay:en.SAV"}, {53, 3, "last:en"},
                {95, 0, "Its_Title:en"}, {95, 1, "Its_Introduction:en"}, {96, 0, "Template:en"}, {96, 1, "not found:" + lang},
                {21, 1, "Athens:" + lang}, {197, 0, "Ivan:" + lang}, {197, 20, "name 20:" + lang},
                {197, kLastOfNames, "-DONE-:" + more}, {341, 0, "line 0:" + lang}};
    for (const auto &r : rows) {
        if (GameText(r.group, r.index) != r.want) {
            return "text " + std::to_string(r.group) + "." + std::to_string(r.index) + ": " + GameText(r.group, r.index);
        }
    }
    return "";
}

inline std::string MessagesFile(const std::string &what, int pad)
{
    std::string s(0x13898, '\0');
    std::memcpy(&s[0], "Test MM file", 12);
    const DWORD count = 1000, used = 980, offset = 1 + static_cast<DWORD>(pad);
    std::memcpy(&s[16], &count, 4);
    std::memcpy(&s[20], &used, 4);
    std::memcpy(&s[0x18 + 0x44], &offset, 4);
    return s + std::string(static_cast<size_t>(offset), '\0') + what + '\0';
}

inline std::string EventsFile(const std::string &lang, int skipped)
{
    std::string s;
    for (int i = 0; i < kNameCount; ++i) {
        if (i != skipped) {
            s += std::string(kNames[i]) + " \"" + kNames[i] + ":" + lang + "\"\r\n";
        }
    }
    return s;
}

inline std::string Folder(const std::string &lang)
{
    return g_world.base + "languages\\" + lang + "\\";
}

struct Kept {
    std::vector<std::string> files, folders;
} inline g_kept;

inline void PutLanguage(const std::string &lang, int pad, int skipped)
{
    const std::string at = lang == "en" ? g_world.base : Folder(lang);
    for (const std::string &d : {at, at + "Model"}) {
        CreateDirectoryA(d.c_str(), nullptr);
        g_kept.folders.push_back(d);
    }
    const auto put = [](const std::string &path, const std::string &data) {
        Write(path, data);
        g_kept.files.push_back(path);
    };
    const core::lang::GameFiles &files = g_world.game->files;
    for (int i = 0; i < files.count; ++i) {
        const core::lang::GameFile &f = files.files[i];
        put(at + f.name, f.kind == core::lang::FileKind::Text
                             ? TextFile(std::string(std::strstr(f.name, "Editor") ? "editor:" : "text:") + lang, pad)
                         : f.kind == core::lang::FileKind::Messages ? MessagesFile("messages:" + lang, pad)
                                                                    : EventsFile(lang, skipped));
    }
    if (lang != "en") {
        put(at + "pack.ini", "[pack]\nformat = 1\nname = " + lang + "\n");
        put(at + "common.txt", "test.language - = ours:" + lang + "\n");
    }
}

// The language in lines: every English text of the game with the language's name in the place of "en".
inline void PutLines()
{
    const std::string at = Folder(kLines);
    CreateDirectoryA(at.c_str(), nullptr);
    g_kept.folders.push_back(at);
    const auto put = [&at](const char *name, const std::string &data) {
        Write(at + name, data);
        g_kept.files.push_back(at + name);
    };
    const auto line = [](const std::string &key, const std::string &english) {
        const size_t from = english.rfind(":en");
        const std::string text = from == std::string::npos ? english : english.substr(0, from) + ":" + kLines + english.substr(from + 3);
        return key + " " + core::lang::Fingerprint(english) + " = " + text + "\n";
    };
    std::string texts, events;
    for (const auto &[group, all] : Groups("text:en")) {
        for (size_t i = 0; i < all.size(); ++i) {
            texts += line(std::to_string(group) + "." + std::to_string(i), all[i]);
        }
    }
    for (const char *name : kNames) {
        events += line(name, std::string(name) + ":en");
    }
    put("text.txt", texts);
    put("mm.txt", line("0.title", "messages:en"));
    put("eventmsg.txt", events);
    put("pack.ini", "[pack]\nformat = 1\nname = ln\n");
    put("common.txt", std::string("test.language - = ours:") + kLines + "\n");
}

inline void RemoveAll()
{
    for (const std::string &f : g_kept.files) {
        DeleteFileA(f.c_str());
    }
    for (size_t i = g_kept.folders.size(); i-- > 0;) {
        RemoveDirectoryA(g_kept.folders[i].c_str());
    }
    g_kept = Kept{};
}

// Everything is of this language ("en": English); missing: the event message it takes from the English. what is wrong,
// or "".
inline std::string NotIn(const std::string &lang, int missing = -1, const char *text = "text:")
{
    using core::site::At;
    const Memory &m = g_world.game->memory;
    if (core::lang::Current() != (lang == "en" ? "" : lang)) {
        return "the files: " + core::lang::Current();
    }
    if (core::lang::Tr(kOurs) != "ours:" + lang) {
        return std::string("our texts: ") + core::lang::Tr(kOurs);
    }
    if (*At<DWORD>(m.text) == 0 || *At<DWORD>(m.messages) == 0) {
        return "no texts";
    }
    const char *t = reinterpret_cast<const char *>(*At<DWORD>(m.text)) + *At<DWORD>(m.textIndex);
    if (t != std::string(text) + lang) {
        return std::string("the game's texts: ") + t;
    }
    if (const std::string names = NamesNotIn(lang); !names.empty()) {
        return names;
    }
    if (*At<DWORD>(m.textIndex + 4) != 2 || *At<DWORD>(m.textIndex + 0x1f40 + 20) != kStrings ||
        *At<char>(m.textIndex + 0x1f40 + 24) != lang.back()) {
        return "the texts' index";
    }
    const char *mm = reinterpret_cast<const char *>(*At<DWORD>(m.messages)) + *At<DWORD>(m.messagesIndex + 0x18 + 0x44);
    if (mm != "messages:" + lang) {
        return std::string("the messages: ") + mm;
    }
    const DWORD *o = At<DWORD>(m.events);
    if (o[0] != reinterpret_cast<DWORD>(At<void>(m.eventNames)) || o[1] == 0 || o[2] == 0 || o[3] != kNameCount) {
        return "the event messages' object";
    }
    for (int i = 0; i < kNameCount; ++i) {
        const char *s = reinterpret_cast<const char *const *>(o[1])[i];
        const std::string want = std::string(kNames[i]) + ":" + (i == missing ? "en" : lang);
        if (!s || s != want) {
            return std::string("event message: ") + (s ? s : "none");
        }
    }
    return "";
}

inline int SettingIndex()
{
    return core::settings::Find("ui", "language");
}

// The player's choice in the options window.
inline void Choose(const char *value)
{
    core::settings::Request(SettingIndex(), value, false);
    core::settings::RunPending();
}

inline std::string Setting()
{
    return core::lang::setting::Wanted();
}

// The game's start: the event messages, then the texts, through the detours, in the language of the setting.
struct Detours {
    int(__cdecl *langLoad)(const char *, const char *);
    void *(__fastcall *keyedLoad)(void *, void *, const char *, const void *);
};

inline void Start(const Detours &d, const char *value)
{
    using core::site::At;
    const Game &g = *g_world.game;
    g_world.fail = Fail::None;
    g_world.failures = 0;
    core::lang::Setup(g.files, g_world.base, value, "xx-XX", nullptr);
    core::lang::setting::Set(value);
    core::lang::change::AttachForTest(g, g_world.base.c_str());
    d.keyedLoad(At<void>(g.memory.events), nullptr, g.events, At<void>(g.memory.eventNames));
    d.langLoad(g.text, g.messages);
    g_world.rebuilt = 0;
    g_world.opened.clear();
}

inline void Loop()
{
    core::lang::change::OnLoop();
}

inline bool Ready()
{
    return g_world.ready;
}

inline void Rebuilt()
{
    ++g_world.rebuilt;
    g_world.rebuiltIn = core::lang::Current();
    if (g_world.rebuiltFaults) {
        Fault();
    }
}

// game: the game layer's; its two functions are LangLoad and KeyedLoad above by now. logged: whether text is in the log.
// fonts: the game layer's text functions, for a language with fonts of its own.
inline void Run(const Game &real, const Detours &d, Check_fn check, bool (*logged)(const char *text),
                const core::lang::font_text::Game &fonts)
{
    static const Game game(real.files, real.text, real.messages, real.events, real.memory, real.names, &Ready, &Rebuilt);
    g_world.game = &game;
    g_world.base = "test_language_change\\";
    PutLanguage("en", 0, -1);
    CreateDirectoryA((g_world.base + "languages").c_str(), nullptr);
    g_kept.folders.push_back(g_world.base + "languages");
    PutLanguage("nl", 3, -1);
    PutLanguage("fr", 5, 1); // without one of the event messages
    PutLanguage("zz", 0, -1); // nothing in it can be used
    for (int i = 0; i < real.files.count; ++i) {
        Write(Folder("zz") + real.files.files[i].name, "none of these");
    }
    DeleteFileA((Folder("zz") + "common.txt").c_str());
    PutLanguage("zh", 7, -1); // with fonts of its own
    made_font::Bytes font = made_font::MakeFile(made_font::MakeGlyphs());
    made_font::FixSums(&font);
    made_font::WriteFont((Folder("zh") + "a.ttf").c_str(), font);
    g_kept.files.push_back(Folder("zh") + "a.ttf");
    Write(Folder("zh") + "pack.ini", "[pack]\nformat = 1\nname = zh\nencoding = 1252\n[fonts]\nsmall = a.ttf\ntext = a.ttf\nlarge = a.ttf\n");
    const bool lines = core::lang::game_texts::Supported();
    if (lines) {
        PutLines();
        core::lang::game_texts::EventName *table = core::site::At<core::lang::game_texts::EventName>(real.memory.eventNames);
        for (int i = 0; i <= kNameCount; ++i) {
            table[i] = {i, i < kNameCount ? kNames[i] : nullptr};
        }
    }
    core::lang::font_text::AttachForTest(&fonts);
    std::memset(core::site::At<char>(real.files.letters), 1, 224); // the game's fonts have every letter
    core::lang::setting::RegisterForTest(real.files, g_world.base);
    check(core::lang::setting::Offered().size() == (lines ? 5u : 4u), "change: every language offered");
    const auto is = [check](const std::string &lang, int missing, const char *what) {
        const std::string wrong = NotIn(lang, missing);
        check(wrong.empty(), what);
        if (!wrong.empty()) {
            std::printf("      not %s: %s\n", lang.c_str(), wrong.c_str());
        }
    };

    Start(d, core::lang::kAuto);
    is("en", -1, "change: started in English");
    const char *oldText = reinterpret_cast<const char *>(*core::site::At<DWORD>(game.memory.text));
    Loop();
    check(g_world.opened.empty() && g_world.rebuilt == 0, "change: nothing chosen: nothing loaded");

    // Chosen while a window is open: not before everything is closed.
    g_world.ready = false;
    Choose("nl");
    check(g_world.opened.empty(), "change: chosen: not changed at once");
    Loop();
    Loop();
    is("en", -1, "change: a window is open: still English");
    g_world.ready = true;
    Loop();
    is("nl", -1, "change: closed: everything in Dutch");
    check(g_world.rebuilt == 1 && g_world.rebuiltIn == "nl", "change: what was made of the old texts is made again, once");
    check(std::strcmp(oldText, "text:en") == 0, "change: the old texts are not freed");
    check(Setting() == "nl", "change: the setting stays");
    Loop();
    check(g_world.rebuilt == 1, "change: once");
    check(logged("language: changed: english -> nl"), "change: logged");

    // A language that lacks an event message: the English one, also when the game starts with it.
    Choose("fr");
    Loop();
    is("fr", 1, "change: to French: the event message it lacks is the English one");
    Start(d, "fr");
    is("fr", 1, "change: started in French: the same");
    Choose("english");
    Loop();
    is("en", -1, "change: back to English");
    const size_t files = g_world.opened.size();
    Choose("auto");
    Loop();
    check(g_world.opened.size() == files && Setting() == "auto", "change: another value, the same language: nothing loaded");
    Choose("nl");
    Choose("auto");
    Loop();
    check(g_world.opened.size() == files, "change: chosen and chosen back: nothing loaded");

    Choose("nl");
    Loop();
    const size_t dutch = g_world.opened.size();
    Choose("fr");
    Choose("nl");
    Loop();
    check(g_world.opened.size() == dutch && NotIn("nl").empty(), "change: ... also from a language");
    Choose("auto");
    Loop();
    is("en", -1, "change: auto, and Windows' language is not there: English");

    // In an editor the game has another text file.
    for (int i = 0; i < real.files.count; ++i) {
        if (std::strstr(real.files.files[i].name, "Editor")) {
            d.langLoad(real.files.files[i].name, "");
            Choose("nl");
            Loop();
            check(NotIn("nl", -1, "editor:").empty(), "change: in the editor: the editor's texts, and the messages");
            d.langLoad(game.text, "");
            is("nl", -1, "change: leaving the editor: the language's");
        }
    }

    // The game cannot open its text file again, and keeps what it has: the names in it are made already.
    Start(d, "nl");
    g_world.fail = Fail::NoText;
    g_world.failures = 1;
    check(d.langLoad(game.text, "") == 0 && NotIn("nl").empty() && !logged("its names stay as they are"),
          "change: a text file the game cannot open: the texts and the names it has stay");

    // Every step failing, once (English comes back) and every time (the language before stays).
    const char *const names[] = {"none", "no text file", "no memory for the texts", "no messages file",
                                 "no memory for the messages", "a fault before anything", "a fault in the texts",
                                 "a fault in the messages", "no memory for the event messages",
                                 "no memory for their sentences", "a fault in the event messages"};
    const auto missing = [](const std::string &lang) { return lang == "fr" ? 1 : -1; };
    const char *const ways[][2] = {{"english", "fr"}, {"nl", "fr"}, {"english", "nl"}, // nl: its own event messages fail
                                   {"fr", "nl"}, {"nl", "english"}, {"fr", "english"}};
    for (int f = 1; f < static_cast<int>(Fail::kCount); ++f) {
        for (const auto &way : ways) {
            for (int times : {1, 99}) {
                const char *from = way[0], *to = way[1];
                Start(d, from);
                const bool english = std::strcmp(from, "english") == 0, toEnglish = std::strcmp(to, "english") == 0;
                g_world.fail = static_cast<Fail>(f);
                g_world.failures = times;
                Choose(to);
                Loop();
                const std::string now = english || (times == 1 && !toEnglish) ? "en" : from;
                const std::string wrong = NotIn(now, missing(now));
                char what[160];
                std::snprintf(what, sizeof(what), "change: %s -> %s, %s, %s: all %s", from, to, names[f],
                              times == 1 ? "once" : "always", now.c_str());
                check(wrong.empty() && Setting() == (now == "en" ? "english" : now), what);
                if (!wrong.empty()) {
                    std::printf("      %s\n", wrong.c_str());
                }
                // The game loads its texts itself afterwards (an editor): the same language still.
                g_world.failures = 0;
                d.langLoad(game.text, "");
                check(NotIn(now, missing(now)).empty(), "change: ... and the files the game opens after it");
                // And another choice: carried out or not, but whole.
                Choose(to);
                Loop();
                const std::string next = Setting() == to ? (toEnglish ? "en" : to) : now;
                check(NotIn(next, missing(next)).empty(), "change: ... and the next choice");
            }
        }
    }
    check(logged("language: English from now on"), "change: a failure: logged");

    // The same with a language in lines: its texts are made from the English files, which the game loads then.
    if (lines) {
        Start(d, kLines);
        is(kLines, -1, "lines: started in a language in lines");
        check(!core::lang::SomeEnglish(), "lines: ... all of it");
        for (int i = 0; i < real.files.count; ++i) {
            if (std::strstr(real.files.files[i].name, "Editor")) {
                d.langLoad(real.files.files[i].name, "");
                check(std::strcmp(GameText(0, 0), "editor:en") == 0 && std::strcmp(GameText(21, 1), "Athens:en") == 0,
                      "lines: the editor's text file: by the English of that one; the cities, which it would store, in English");
                d.langLoad(game.text, "");
                is(kLines, -1, "lines: leaving the editor");
            }
        }
        g_linesRun = true;
        const char *const waysOfLines[][2] = {{"english", kLines}, {kLines, "english"}, {kLines, "nl"}, {"nl", kLines}, {"fr", kLines}, {"zh", kLines}};
        for (const auto &way : waysOfLines) {
            const std::string from = way[0], to = way[1];
            Start(d, from.c_str());
            Choose(to.c_str());
            Loop();
            is(to == "english" ? "en" : to, -1, ("lines: " + from + " -> " + to).c_str());
            d.langLoad(game.text, "");
            is(to == "english" ? "en" : to, -1, "lines: ... and when the game loads its texts again");
            for (int f = 1; f < static_cast<int>(Fail::kCount); ++f) {
                for (int times : {1, 99}) {
                    Start(d, from.c_str());
                    g_world.fail = static_cast<Fail>(f);
                    g_world.failures = times;
                    Choose(to.c_str());
                    Loop();
                    const std::string now = from == "english" || (times == 1 && to != "english") ? "en" : from;
                    char what[160];
                    std::snprintf(what, sizeof(what), "lines: %s -> %s, %s, %s: all %s", from.c_str(), to.c_str(), names[f],
                                  times == 1 ? "once" : "always", now.c_str());
                    is(now, missing(now), what);
                }
            }
        }
    }

    // The language is gone, or cannot be read: nothing changes.
    Start(d, "nl");
    MoveFileA((Folder("fr") + "pack.ini").c_str(), (Folder("fr") + "pack.off").c_str());
    Choose("fr");
    Loop();
    is("nl", -1, "change: a folder that went away: nothing changed");
    check(Setting() == "nl" && g_world.rebuilt == 0 && g_world.opened.empty(), "change: ... the setting back, nothing loaded");
    MoveFileA((Folder("fr") + "pack.off").c_str(), (Folder("fr") + "pack.ini").c_str());
    check(logged("(red): This language can't be used"), "change: ... the player is told");

    // An error while the language is read: the same, and no change after it in this run.
    const core::lang::GameFiles bad(real.files.game, real.files.files, real.files.count,
                                    16 - core::site::g_imageShift, real.files.utf8);
    const Game unreadable(bad, real.text, real.messages, real.events, real.memory, real.names, &Ready, &Rebuilt);
    Start(d, "nl");
    core::lang::change::AttachForTest(unreadable, g_world.base.c_str());
    Choose("fr");
    Loop();
    is("nl", -1, "change: a fault while it is read: nothing changed");
    Choose("english");
    Loop();
    is("nl", -1, "change: ... and no change after it");
    check(Setting() == "nl" && g_world.rebuilt == 0, "change: ... the setting back");

    // What is made again faults: the language is changed all the same.
    Start(d, "english");
    g_world.rebuiltFaults = true;
    Choose("nl");
    Loop();
    is("nl", -1, "change: a fault in what is made again: the language is changed");
    Choose("fr");
    Loop();
    is("nl", -1, "change: ... and not again in this run: the texts on the screen would stay in the old one");
    check(Setting() == "nl", "change: ... the setting back");
    g_world.rebuiltFaults = false;

    // As in the game, where both functions must be hooked: here they are not.
    Start(d, "nl");
    core::lang::change::Attach(game);
    Choose("fr");
    Loop();
    is("nl", -1, "change: the game's functions are not both hooked: nothing changed");
    check(Setting() == "nl" && g_world.opened.empty() && logged("language: not changed: the game's functions"),
          "change: ... the setting back, logged");

    // Often, with notices from another thread meanwhile.
    Start(d, "english");
    std::atomic<bool> stop{false};
    std::thread other([&stop] {
        while (!stop.load()) {
            core::ui::notice::Post(core::ui::notice::kGameNotSaved);
            Sleep(1);
        }
    });
    int wrong = 0;
    for (int i = 0; i < 30; ++i) {
        const char *const next[] = {"nl", "fr", "english"};
        Choose(next[i % 3]);
        Loop();
        wrong += !(i % 3 == 2 ? NotIn("en") : NotIn(next[i % 3], i % 3 == 1 ? 1 : -1)).empty();
    }
    stop = true;
    other.join();
    check(wrong == 0, "change: thirty times, notices from another thread meanwhile");

    // A folder with the game's files only, as the ones of a release in another language: what we show is fitted then too.
    check(!core::options::fit::On(), "change: in English nothing of ours is measured to fit");
    DeleteFileA((Folder("nl") + "common.txt").c_str());
    Choose("nl");
    Loop();
    check(core::lang::Current() == "nl" && !core::lang::g_lookup.load() && core::options::fit::On(),
          "change: a language without texts of ours: ours in English, and fitted");
    Choose("english");
    Loop();
    check(!core::options::fit::On(), "change: ... and not in English again");
    Write(Folder("nl") + "common.txt", "test.language - = ours:nl\n");

    // A language with fonts of its own: they come and go with its texts.
    namespace cjk = core::lang::cjk;
    const auto hasFonts = [] { return cjk::FontOf(cjk::Level::Side) != nullptr; };
    core::diag::Feature &fontFeature = cjk::FontFeature();
    Choose("zh");
    check(!hasFonts(), "fonts: chosen: not at once");
    Loop();
    is("zh", -1, "fonts: a language with fonts of its own");
    check(hasFonts(), "fonts: ... and its fonts");
    Choose("nl");
    Loop();
    check(NotIn("nl").empty() && !hasFonts(), "fonts: another language: none");
    for (const Fail f : {Fail::NoText, Fail::FaultMessages, Fail::EventsFault}) {
        Start(d, "zh");
        g_world.fail = f;
        g_world.failures = 99;
        Choose("nl");
        Loop();
        check(NotIn("zh").empty() && hasFonts(), "fonts: another language that fails: they stay with their texts");
        Start(d, "nl");
        g_world.fail = f;
        g_world.failures = 99;
        Choose("zh");
        Loop();
        check(NotIn("nl").empty() && !hasFonts(), "fonts: the change to it fails: neither its texts nor its fonts");
    }
    // An error in them: English at the next pass that allows it, once.
    Start(d, "zh");
    core::diag::Disable(fontFeature, "the test");
    g_world.ready = false;
    Loop();
    check(NotIn("zh").empty(), "fonts: an error while a window is open: nothing changed yet");
    g_world.ready = true;
    Loop();
    is("en", -1, "fonts: an error: everything in English");
    check(Setting() == "english" && g_world.rebuilt == 1 && logged("its fonts had an error"), "fonts: ... the setting too, logged");
    Loop();
    check(g_world.rebuilt == 1, "fonts: ... once");
    Choose("zh");
    Loop();
    check(NotIn("en").empty() && Setting() == "english", "fonts: ... it cannot be chosen again in this run");
    fontFeature.off = false;
    Start(d, "zh");
    core::diag::Disable(fontFeature, "the test");
    g_world.fail = Fail::NoText;
    g_world.failures = 99;
    Loop();
    Loop();
    check(core::lang::Current().empty() && core::lang::Tr(kOurs) == std::string("ours:en") && g_world.rebuilt == 1 &&
              Setting() == "english",
          "fonts: an error, and the English files cannot be loaded: our own texts at least, once");
    fontFeature.off = false;
    // ... and another language is chosen before the window is closed: that one.
    Start(d, "zh");
    core::diag::Disable(fontFeature, "the test");
    Choose("nl");
    Loop();
    Loop();
    check(NotIn("nl").empty() && Setting() == "nl" && g_world.rebuilt == 1, "fonts: an error, another language is chosen: that one");
    fontFeature.off = false;
    Start(d, "english");

    // A folder that looks usable and has nothing that is: not used, nothing loaded.
    g_world.opened.clear();
    Choose("zz");
    Loop();
    check(core::lang::Current().empty() && g_world.opened.empty(), "change: a language nothing of which can be used: not used");
}

// The options window's row (core/options/language_row.h): the names the player sees and what is said about each language.
inline void RunRow(const Game &real, Check_fn check)
{
    g_world.game = &real;
    g_world.base = "test_language_row\\";
    PutLanguage("en", 0, -1);
    CreateDirectoryA((g_world.base + "languages").c_str(), nullptr);
    g_kept.folders.push_back(g_world.base + "languages");
    const std::string longName(23, 'n');
    const char *const kChinese = "\xe4\xb8\xad\xe6\x96\x87"; // the game's fonts do not have these letters
    const struct {
        const char *folder;
        std::string ini, name;
    } languages[] = {
        {"aa", "name = Fran\xc3\xa7\x61is\nmade_for = 0.2.0\n[credits]\ntranslators = Zoe\n", "Fran\xc3\xa7\x61is"},
        {"bb", std::string("name = ") + kChinese + "\nname_en = Chinese\n[credits]\ntranslators = " + kChinese + "\ntranslators_en = Wang\n",
         "Chinese"},
        {"cc", std::string("name = ") + kChinese + "\n", "cc"},
        {"dd", "name = " + longName + "\xc3\xa9 and more\n", longName}, // cut in front of a letter of two bytes
    };
    for (const auto &l : languages) {
        PutLanguage(l.folder, 3, -1);
        Write(Folder(l.folder) + "pack.ini", "[pack]\nformat = 1\n" + l.ini);
    }
    std::memset(core::site::At<char>(real.files.letters), 1, 224);
    core::lang::setting::RegisterForTest(real.files, g_world.base);
    const auto &offered = core::lang::setting::Offered();
    check(core::options::language_row::Offered() && offered.size() == 4, "language row: four languages");
    // At most thirty of them.
    for (int i = 0; i < 28; ++i) {
        char name[8];
        std::snprintf(name, sizeof(name), "z%02d", i);
        const std::string at = Folder(name);
        CreateDirectoryA(at.c_str(), nullptr);
        g_kept.folders.push_back(at);
        Write(at + "pack.ini", "[pack]\nformat = 1\nname = " + std::string(name) + "\n");
        Write(at + "common.txt", "test.language - = ours\n");
        g_kept.files.push_back(at + "pack.ini");
        g_kept.files.push_back(at + "common.txt");
    }
    check(core::lang::Languages(real.files, g_world.base, false).size() == 30, "language row: thirty languages at most");
    // In use: the first, without one of its files.
    DeleteFileA((Folder("aa") + real.text).c_str());
    const core::lang::Lookup lookup = core::lang::g_lookup.load();
    core::lang::Setup(real.files, g_world.base, "aa", "xx-XX", core::site::At<unsigned char>(real.files.letters));
    if (accents::On()) {
        core::lang::g_lookup.store(lookup);
    }

    std::vector<core::options::Row> rows(1);
    core::options::Row &r = rows[0];
    r.id = "another";
    r.choices.assign(2 + offered.size(), "?");
    r.choiceHelp.assign(2 + offered.size(), "?");
    core::options::language_row::Names(rows);
    check(r.choices[2] == "?", "language row: another row stays as it is");
    r.id = "language";
    core::options::language_row::Names(rows);
    check(r.choices[0] == "?" && r.choices[1] == "?" && r.choiceHelp[1] == "?", "language row: Auto and English stay as they are");
    const std::string product = core::settings::GameNames("{product}");
    for (size_t i = 0; i < offered.size(); ++i) {
        const std::string &name = r.choices[2 + i], &help = r.choiceHelp[2 + i];
        accents::SeeShown("a language's tooltip", help);
        for (const auto &l : languages) {
            if (offered[i].folder == l.folder) {
                check(name == l.name, "language row: its own name; not in the game's fonts: the English one, or the folder's; cut");
            }
        }
        const std::string want = offered[i].folder == "aa" ? "The translation is by Zoe.\nMade for " + product + " 0.2.0.\n"
                                     "Some of the game's texts stay in English. " + product + "'s log says why."
                                 : offered[i].folder == "bb" ? "The translation is by Wang." : "";
        check(help == want, "language row: who translated it, for which version, and whether some stays English");
        if (help != want && !accents::On()) {
            std::printf("      %s: %s\n", offered[i].folder.c_str(), help.c_str());
        }
    }
    if (!accents::On()) { // with every letter given an accent the sentences are not the ones looked for
        credits_window::RunCredits(check);
    }
}

// The options window open over the game, as when the player chooses in it: the passes of the loop go on, and the language
// waits until the window is closed (its texts are the old language's). In "nl" before, English afterwards. modal: the input
// the window took (core::display::SetModalInput); pass: one pass of the game's loop.
struct NoArt : core::options::Painter {
    void Panel(int, int, int, int) override {}
    void Inset(int, int, int, int) override {}
    void ButtonBar(int, int, int, int) override {}
    void Frame(int, int, int, int) override {}
    void Strip(int, int, int) override {}
    void Check(int, int, bool) override {}
    void ArrowButton(int, int, core::options::Arrow, core::options::ArrowState) override {}
    void Knob(int, int) override {}
    void Thumb(int, int) override {}
    void Line(int, int, int) override {}
    void Text(const char *, int, int, core::options::Font) override {}
    int TextWidth(const char *, core::options::Font) override { return 0; }
    void TipBox(int, int, int, int) override {}
};

inline void RunWindow(Check_fn check, const core::display::ModalInput *const *modal, void (*pass)())
{
    namespace oh = core::options::options_host;
    namespace pm = core::options::pause_menu;
    static NoArt art;
    static const pm::PauseGame pause(
        "test", art, core::options::MenuLook{}, [](int *x, int *y) { *x = *y = 0; }, [] {}, [] {}, [] {},
        [](unsigned long) { return false; }, [](int) {}, [](unsigned, unsigned) { return false; });
    static const oh::OptionsGame window(
        pause, kOurs, [] { return std::vector<core::options::Page>{}; }, oh::kNoHotkeys,
        [](unsigned, unsigned) { return false; }, nullptr, 0, false, [](oh::GameFrame *) { return false; });
    oh::Attach(window);
    const auto page = [](core::options::Painter &) {
        std::vector<core::options::Page> pages(1);
        pages[0].categories.resize(1);
        return pages;
    };
    oh::OpenOver(kOurs, page);
    check(!oh::WindowOpen(), "reading: no window over the options window without it");
    check(NotIn("nl").empty() && oh::Open(0, 0) && oh::WindowOpen() && *modal, "change: the options window is open");
    oh::OpenOver(kOurs, page);
    (*modal)->message(WM_RBUTTONUP, 0, 0, 0, 0);
    check(oh::WindowOpen() && *modal, "reading: the window over the options window closed: the options window is there again");
    Choose("english");
    pass();
    pass();
    check(NotIn("nl").empty(), "change: ... a language chosen in it: not while it is open");
    (*modal)->message(WM_RBUTTONUP, 0, 0, 0, 0);
    check(!oh::WindowOpen() && NotIn("nl").empty(), "change: ... closed: not yet, the game's loop has not turned");
    pass();
    check(NotIn("en").empty(), "change: ... the next pass: changed");
}

// The names that become names of files: a city's for a save (its English one, or the player's own), and those the game
// copies for a player (the English ones, whatever the list shows). calls: each of the game layer's calls for one, its
// bytes in the game, a text it fetches there; select: the function called, selected: where it puts the text; attach: the
// game layer's Attach.
struct NameCall {
    DWORD call;
    BYTE bytes[8];
    int group, index;
    const char *name;
};
struct NamesOf {
    std::string (*city)();
    void (*setCity)(int number, const char *own); // the player's city: a number in group 21, or (own) a name
    std::vector<NameCall> calls;
    DWORD select, selected;
    void (*attach)();
};
inline DWORD g_selected = 0;
inline void __cdecl SelectText(int group, int index)
{
    *core::site::At<const char *>(g_selected) = GameText(group, index);
}

inline void RunNames(const Game &game, const Detours &d, const NamesOf &n, Check_fn check)
{
    using core::site::At;
    g_selected = n.selected;
    const auto original = [&] {
        for (const NameCall &c : n.calls) {
            std::memcpy(At<BYTE>(c.call), c.bytes, sizeof(c.bytes));
        }
    };
    const auto ours = [](const NameCall &c) { return std::memcmp(At<BYTE>(c.call), c.bytes, 5) != 0; };
    original();
    BYTE *const function = At<BYTE>(n.select);
    const DWORD to = reinterpret_cast<DWORD>(&SelectText) - reinterpret_cast<DWORD>(function + 5);
    function[0] = 0xe9;
    std::memcpy(function + 1, &to, 4);
    // One of them is not as known: that one stays, the others are ours.
    At<BYTE>(n.calls.back().call)[7] ^= 1;
    n.attach();
    bool others = true;
    for (size_t i = 0; i + 1 < n.calls.size(); ++i) {
        others = others && ours(n.calls[i]);
    }
    check(others && !ours(n.calls.back()), "names: a call that is not as known: it stays, the others are ours");
    original();
    n.attach();
    bool all = !n.calls.empty();
    for (const NameCall &c : n.calls) {
        const BYTE *const at = At<BYTE>(c.call);
        all = all && at[0] == 0xe8 && std::memcmp(at + 5, c.bytes + 5, 3) == 0 && ours(c);
    }
    check(all, "names: each call for a player's name: ours, the code after it as it was");
    const auto taken = [&](const char *language) {
        for (const NameCall &c : n.calls) {
            const BYTE *const at = At<BYTE>(c.call);
            DWORD rel = 0;
            std::memcpy(&rel, at + 1, 4);
            *At<const char *>(n.selected) = "";
            reinterpret_cast<void(__cdecl *)(int, int)>(reinterpret_cast<DWORD>(at) + 5 + rel)(c.group, c.index);
            if (*At<const char *>(n.selected) != std::string(c.name) + language) {
                return false;
            }
        }
        return true;
    };
    for (const char *lang : {"nl", "english"}) {
        Start(d, lang);
        core::lang::change::AttachForTest(game, g_world.base.c_str());
        check(taken(":en"), "names: one the game copies for a player: the English one, of each list");
        n.setCity(1, nullptr);
        check(n.city() == "Athens:en", "names: a city of the game: the English one");
        n.setCity(-1, "Nieuw Sparta");
        check(n.city() == "Nieuw Sparta", "names: a city with a name of its own: that name");
        n.setCity(-1, "01234567890123456789012345678901234567890");
        check(n.city() == "01234567890123456789012345678901", "names: ... not past its 32 bytes");
    }
    // The English file cannot be read: as the game has them.
    Start(d, "nl");
    core::lang::change::AttachForTest(game, "test_language_change_none\\");
    n.setCity(1, nullptr);
    check(taken(":nl") && n.city() == "Athens:nl", "names: no English file: as the game has them");
}

// Afterwards: English, and the folder gone.
inline void End()
{
    core::lang::Use(nullptr);
    core::lang::setting::OnChange(nullptr);
    RemoveAll();
}

} // namespace language_change
