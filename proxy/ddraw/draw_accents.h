// For the offline tests with a fake game: a run in which every text of ours is translated to one with an accented letter
// and every text of the game has one too, to see that each is converted exactly once on its way to the game. In English
// a missing conversion changes nothing, so no other test can see it. Only with the environment variable DRAW_ACCENTS set.
//
// Ours is given as UTF-8 "\xc3\xa9o" + the English: the game must get "\xe9o". The game's own is "\xc3\xa9g" + the text
// (two letters in its character set, but valid UTF-8, so that a text taken for UTF-8 changes): it must come back as it
// was. Any other byte past 0x7f is a conversion left out or made twice. The log is in English: none of ours in it.
#pragma once

#include "core/lang/convert.h"
#include "core/lang/strings.h"
#include "core/log.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <mutex>
#include <set>
#include <string>

namespace accents {

inline int g_wrong = 0;
inline std::set<std::string> g_ours, g_games; // the texts seen, by their words

inline bool On()
{
    static const bool on = std::getenv("DRAW_ACCENTS") != nullptr;
    return on;
}

// onlyNew: nullptr for a text that was there already.
inline const char *Kept(const std::string &text, bool onlyNew = false)
{
    static std::mutex lock;
    static std::set<std::string> &kept = *new std::set<std::string>;
    const std::lock_guard<std::mutex> hold(lock);
    const auto put = kept.insert(text);
    return onlyNew && !put.second ? nullptr : put.first->c_str();
}

// A text of the fake game's lang_get_string.
inline const char *Game(const char *text)
{
    return On() && text && *text ? Kept(std::string("\xc3\xa9g") + text) : text;
}

// Every text asked for, with its key, to the file DRAW_KEYS names (tools compare it with the list of the texts): one line
// a text, the key, a tab and the English with its new lines as \n.
inline void NoteKey(const core::lang::Str &s)
{
    static const char *const path = std::getenv("DRAW_KEYS");
    if (!path || !*path || Kept(std::string("key ") + s.key + s.english, true) == nullptr) {
        return;
    }
    if (std::FILE *f = std::fopen(path, "ab")) {
        std::fprintf(f, "%s\t", s.key);
        for (const char *p = s.english; *p; ++p) {
            std::fputs(*p == '\n' ? "\\n" : std::string(1, *p).c_str(), f);
        }
        std::fputs("\n", f);
        std::fclose(f);
    }
}

inline const char *Translation(const core::lang::Str &s)
{
    NoteKey(s);
    return Kept(std::string("\xc3\xa9o") + s.english);
}

// Whether a shown text (UTF-8) is this one of ours, in either kind of run.
inline bool Is(const std::string &shown, const char *english)
{
    return shown == english || (On() && shown == std::string("\xc3\xa9o") + english);
}

inline std::string g_log;  // the log's file and what was in it before this run
inline long g_logBefore = 0;

inline std::string LogFrom(long from)
{
    std::string text;
    if (std::FILE *f = std::fopen(g_log.c_str(), "rb")) {
        std::fseek(f, from, SEEK_SET);
        char part[4096];
        while (const size_t n = std::fread(part, 1, sizeof(part), f)) {
            text.append(part, n);
        }
        std::fclose(f);
    }
    return text;
}

// log: the name of the file core_log writes to, beside the program.
inline void Begin(const char *log)
{
    if (On()) {
        char *program = nullptr;
        _get_pgmptr(&program);
        const std::string path = program ? program : "";
        g_log = path.substr(0, path.find_last_of("\\/") + 1) + log;
        g_logBefore = static_cast<long>(LogFrom(0).size());
        core_log("accents: this scenario's log"); // some log nothing: Result still knows that it reads the right file
        core::lang::g_lookup.store(&Translation);
    }
}

// Something that must hold in this run (the scenarios' own checks are for the English and do not count here).
inline void Must(bool ok, const char *what)
{
    if (On() && !ok) {
        ++g_wrong;
        std::printf("  ACCENTS: %s: FAILED\n", what);
    }
}

// What the fake game was given to draw, to measure or to keep.
inline void See(const char *kind, const char *text)
{
    if (!On() || !text) {
        return;
    }
    for (const char *p = text; *p; ++p) {
        if (static_cast<unsigned char>(*p) < 0x80) {
            continue;
        }
        if (std::strncmp(p, "\xe9o", 2) == 0) {
            g_ours.insert(p + 2);
        }
        else if (std::strncmp(p, "\xc3\xa9g", 3) == 0) {
            g_games.insert(p + 3);
            ++p;
        }
        else if (p[1] && std::strcmp(p + (static_cast<unsigned char>(p[1]) < 0x80 ? 1 : 2), "...") != 0) { // not a cut
            ++g_wrong;
            std::printf("  ACCENTS: %s: ", kind);
            for (const char *q = text; *q; ++q) {
                std::printf(static_cast<unsigned char>(*q) < 0x80 ? "%c" : "\\x%02x", static_cast<unsigned char>(*q));
            }
            std::printf("\n");
            return;
        }
    }
}

// What a window or the side panel is given (UTF-8, ours and the game's), as its painter hands it on.
inline void SeeShown(const char *kind, const std::string &text)
{
    if (On()) {
        See(kind, core::lang::ForGame(text.c_str()).Get());
    }
}

template <class Pages> const Pages &SeePages(const Pages &pages) // core/options/window.h's
{
    for (const auto &page : pages) {
        SeeShown("page", page.name);
        for (const auto &category : page.categories) {
            SeeShown("category", category.name);
            for (const auto &r : category.rows) {
                for (const std::string *s : {&r.label, &r.help, &r.unit, &r.button, &r.rightLabel, &r.rightLabel2}) {
                    SeeShown("row", *s);
                }
                for (const auto &c : r.choices) {
                    SeeShown("choice", c);
                }
                for (const auto &c : r.choiceHelp) {
                    SeeShown("choice's help", c);
                }
            }
        }
    }
    return pages;
}

template <class Data> const Data &SeeSide(const Data &d) // core/ui/side_rows.h's
{
    const auto row = [](const auto &r) {
        SeeShown("side row", r.name);
        SeeShown("side value", r.value);
    };
    row(d.unemployed);
    row(d.army);
    for (const auto &b : d.blocks) {
        SeeShown("side block", b.title);
        row(b.upset);
        for (const auto &r : b.rows) {
            row(r);
        }
        for (const auto &r : b.counted) {
            row(r);
        }
    }
    return d;
}

// The scenarios of a game's test that show texts, run again with accents; how many failed. run: the scenario's exit code.
template <class Run> int RunAgain(std::initializer_list<const char *> scenarios, const Run &run)
{
    int failed = 0;
    _putenv_s("DRAW_ACCENTS", "1");
    for (const char *name : scenarios) {
        std::printf("%s, with accents\n", name);
        std::fflush(stdout);
        if (const unsigned long code = run(name)) {
            std::printf("  scenario %s with accents FAILED (exit code %lu)\n", name, code);
            ++failed;
        }
    }
    _putenv_s("DRAW_ACCENTS", "");
    return failed;
}

// The exit code of such a run: 0 when nothing was wrong and a text was seen at all.
inline int Result()
{
    const std::string log = LogFrom(g_logBefore);
    if (log.empty()) {
        ++g_wrong;
        std::printf("  ACCENTS: no log in %s\n", g_log.c_str());
    }
    for (const char *ours : {"\xc3\xa9o", "\xe9o"}) {
        for (size_t at = log.find(ours); at != std::string::npos; at = log.find(ours, at)) {
            const size_t start = log.rfind('\n', at) + 1, end = std::min(log.find('\n', at), log.size());
            ++g_wrong;
            std::printf("  ACCENTS: a translated text in the log: %s\n", log.substr(start, end - start).c_str());
            at = end;
        }
    }
    const int seenOurs = static_cast<int>(g_ours.size()), seenGames = static_cast<int>(g_games.size());
    const bool ok = g_wrong == 0 && seenOurs + seenGames > 0;
    std::printf("  accents: %d of ours and %d of the game's seen, %d wrong%s\n", seenOurs, seenGames, g_wrong,
                ok ? "" : ": FAILED");
    return ok ? 0 : 1;
}

} // namespace accents
