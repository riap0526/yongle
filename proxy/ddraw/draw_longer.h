// For the offline tests of the windows: our texts longer than the English, as a translation's may be, and whether what is
// drawn then still has its place. The letters put on are of two bytes each, so that a text cut in the middle of one shows.
#pragma once

#include "core/lang/strings.h"

#include <cstdio>
#include <string>
#include <vector>

namespace longer {

// A language in use whose texts are the English ones; the tests give the windows the longer texts themselves.
struct Language {
    Language() { core::lang::g_lookup.store([](const core::lang::Str &s) -> const char * { return s.english; }); }
    ~Language() { core::lang::g_lookup.store(nullptr); }
};

inline std::string Longer(const std::string &text, int percent)
{
    std::string s = text;
    for (size_t k = 0; k < (text.size() * static_cast<size_t>(percent) + 199) / 200; ++k) {
        s += "\xc3\xa9";
    }
    return s;
}

// No letter cut in two (the texts here have no others past 0x7f).
inline bool WholeLetters(const std::string &s)
{
    for (size_t k = 0; k < s.size(); ++k) {
        if (s[k] == '\xc3' ? k + 1 >= s.size() || s[++k] != '\xa9' : static_cast<unsigned char>(s[k]) >= 0x80) {
            return false;
        }
    }
    return true;
}

struct Drawn {
    std::string text;
    int x, y, w;
};
struct Bar {
    int x, y, w, h;
};

// Every text whole letters, inside x0..x1, none over another on its line, each one that starts in a bar (a button, a
// value's strip) inside it, and no bar over another.
inline bool InPlace(const std::vector<Drawn> &texts, const std::vector<Bar> &bars, int x0, int x1, const char *what)
{
    int wrong = 0;
    const auto tell = [&](const char *how, const std::string &a, const std::string &b) {
        ++wrong;
        std::printf("  %s: %s: \"%s\" %s\n", what, how, a.c_str(), b.c_str());
    };
    for (size_t i = 0; i < texts.size(); ++i) {
        const Drawn &t = texts[i];
        if (!WholeLetters(t.text)) {
            tell("a letter cut in two", t.text, "");
        }
        if (t.x < x0 || t.x + t.w > x1) {
            tell("outside", t.text, "");
        }
        for (size_t k = i + 1; k < texts.size(); ++k) {
            const Drawn &o = texts[k];
            if (t.y - o.y < 10 && o.y - t.y < 10 && t.x < o.x + o.w && o.x < t.x + t.w) {
                tell("over another", t.text, o.text);
            }
        }
        for (const Bar &b : bars) {
            const int middle = t.x + t.w / 2;
            if (t.y >= b.y && t.y < b.y + b.h && middle >= b.x && middle < b.x + b.w && (t.x < b.x || t.x + t.w > b.x + b.w)) {
                tell("wider than its button or strip", t.text, "");
            }
            if (t.y >= b.y && t.y < b.y + b.h && t.x < b.x && t.x + t.w > b.x) {
                tell("into a button or strip", t.text, "");
            }
        }
    }
    for (size_t i = 0; i < bars.size(); ++i) {
        if (bars[i].x < x0 || bars[i].x + bars[i].w > x1) {
            tell("a bar outside", "", "");
        }
        for (size_t k = i + 1; k < bars.size(); ++k) {
            if (bars[i].y == bars[k].y && bars[i].x < bars[k].x + bars[k].w && bars[k].x < bars[i].x + bars[i].w) {
                tell("a bar over another", "", "");
            }
        }
    }
    return wrong == 0;
}

} // namespace longer
