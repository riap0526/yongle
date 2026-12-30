// For the offline tests of the game layers: the options window's "Credits" (core/options/credits_page.h), with languages
// and helpers made up here. Before RunCredits the game's letters have to be known (core/lang Setup): a name in other
// letters is not shown.
#pragma once

#include "core/lang/pack.h"
#include "core/options/credits_page.h"
#include "core/options/window.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace credits_window {

namespace co = core::options;

// Seven pixels for each byte; draws nothing.
struct Measure : co::Painter {
    void Panel(int, int, int, int) override {}
    void Inset(int, int, int, int) override {}
    void ButtonBar(int, int, int, int) override {}
    void Frame(int, int, int, int) override {}
    void Strip(int, int, int) override {}
    void Check(int, int, bool) override {}
    void ArrowButton(int, int, co::Arrow, co::ArrowState) override {}
    void Knob(int, int) override {}
    void Thumb(int, int) override {}
    void Line(int, int, int) override {}
    void Text(const char *, int, int, co::Font) override {}
    int TextWidth(const char *t, co::Font) override { return 7 * static_cast<int>(std::strlen(t)); }
    void TipBox(int, int, int, int) override {}
};

inline core::lang::Language Made(const char *folder, const char *name, const char *nameEn, const char *by, const char *byEn,
                                 const char *checked)
{
    core::lang::Language l;
    l.folder = folder;
    l.info.ok = true;
    l.info.name = name;
    l.info.nameEn = nameEn;
    l.info.translators = by;
    l.info.translatorsEn = byEn;
    l.info.reviewedBy = checked;
    return l;
}

// The page as text: "[title]" and the lines, each ended by '|'.
inline std::string Shown()
{
    Measure p;
    std::string out;
    const std::vector<co::Page> pages = co::credits::Pages(p);
    for (const co::Page &page : pages) {
        for (const co::Category &c : page.categories) {
            for (const co::Row &r : c.rows) {
                out += r.kind == co::Kind::Header ? "[" + r.label + "]" : r.kind == co::Kind::Text ? r.label + "|" : "?";
            }
        }
    }
    return out;
}

inline void RunCredits(void (*check)(bool ok, const char *what))
{
    const char *const kNobody[] = {nullptr};
    const char *const kTwo[] = {"Here: Ann Example, Bob Example", "There: Cal Example", nullptr};
    const char *const kOther = "\xe4\xb8\xad\xe6\x96\x87"; // the game's fonts do not have these letters
    const auto same = [check](const std::string &want, const char *what) {
        const std::string got = Shown();
        check(got == want, what);
        if (got != want) {
            std::printf("      got  %s\n      want %s\n", got.c_str(), want.c_str());
        }
    };
    std::vector<core::lang::Language> languages = {Made("aa", "Dansk", "Danish", "", "", "")};
    co::credits::SetLanguagesForTest(&languages);
    std::vector<co::Row> rows;
    co::credits::Rows(rows, kNobody);
    check(rows.empty(), "credits: nobody named: no button");
    co::credits::Rows(rows, kTwo);
    check(rows.size() == 1 && rows[0].kind == co::Kind::Button && rows[0].press && !rows[0].note && !rows[0].button.empty(),
          "credits: helpers: a button");
    same("[Bug reports and suggestions]Here: Ann Example, Bob Example|There: Cal Example|",
         "credits: a language without names is not in the list; the helpers a line for each place");

    rows.clear();
    languages.clear();
    co::credits::Rows(rows, kTwo);
    check(rows.size() == 1, "credits: no language at all, only helpers: a button");
    same("[Bug reports and suggestions]Here: Ann Example, Bob Example|There: Cal Example|",
         "credits: no language at all: only the helpers");

    rows.clear();
    languages = {Made("aa", "Dansk", "Danish", "Zo\xc3\xab Example", "", "")};
    co::credits::Rows(rows, kNobody);
    check(rows.size() == 1, "credits: a language with a translator: a button");
    same("[Dansk]The translation is by Zo\xc3\xab Example.|", "credits: a language's translator, no title for others");

    languages.push_back(Made("bb", kOther, "Other", kOther, "Wang Example", "Cleo Example"));
    languages.push_back(Made("cc", kOther, "", kOther, "", ""));
    languages.push_back(Made("dd", "Svenska", "", "", "", "Dee Example"));
    co::credits::Rows(rows, kTwo);
    same("[Dansk]The translation is by Zo\xc3\xab Example.|"
         "[Other]The translation is by Wang Example.|The translation was checked by Cleo Example.|"
         "[cc]Some of the names have letters that the game can't show. They are in|languages\\cc\\pack.ini.|"
         "[Svenska]The translation was checked by Dee Example.|"
         "[Bug reports and suggestions]Here: Ann Example, Bob Example|There: Cal Example|",
         "credits: each language; names that cannot be drawn: the English ones, or where to read them");

    // Many names: broken into lines that fit; not without end.
    std::string many;
    for (int i = 0; i < 400; ++i) {
        many += (i ? ", " : "") + std::string("N\xc3\xa9 Example") + std::to_string(i);
    }
    languages = {Made("aa", "Dansk", "", many.c_str(), "", "")};
    co::credits::Rows(rows, kNobody); // no others after the language
    Measure p;
    const std::vector<co::Page> pages = co::credits::Pages(p);
    const std::vector<co::Row> &lines = pages[0].categories[0].rows;
    bool fit = true;
    size_t bytes = 0;
    for (const co::Row &r : lines) {
        fit = fit && p.TextWidth(r.label.c_str(), co::Font::Label) <= co::Window::kTextLineW;
        bytes += r.label.size();
    }
    const bool cut = fit && lines.size() > 10 && bytes < 1100 && lines.back().label.ends_with("...");
    check(cut, "credits: many names in lines that fit, cut at a limit");
    if (!cut) {
        std::printf("      %d lines, %d bytes, all fit: %d, the last: %s\n", static_cast<int>(lines.size()), static_cast<int>(bytes),
                    fit, lines.back().label.c_str());
    }
    co::credits::SetLanguagesForTest(nullptr);
}

} // namespace credits_window
