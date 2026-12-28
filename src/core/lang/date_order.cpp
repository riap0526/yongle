// See date_order.h.
#include "core/lang/date_order.h"

#include "core/diag/guard.h"
#include "core/lang/cjk/font_set.h"
#include "core/lang/convert.h"
#include "core/lang/font_text.h"

#include <algorithm>
#include <cstdio>
#include <limits>
#include <utility>

namespace core::lang::date_order {
namespace {

using DrawLang_fn = int(__cdecl *)(int group, int text, int x, int y, int font, int color);
using DrawPlaced_fn = int(__cdecl *)(int group, int text, int x, int y, int font, int color, int fromX, int fromY);
using Draw_fn = int(__cdecl *)(const char *text, int x, int y, int font, int color, int flag);
using Year_fn = int(__cdecl *)(int style, int year, int x, int y, int font, int color);
using Lang_fn = const char *(__cdecl *)(int group, int text);
using Width_fn = int(__cdecl *)(const char *text, int font);

const Game *g_game = nullptr;
diag::Feature g_feature{"dates in the language's order (core/lang/date_order)"};

template <typename F> F Call(DWORD address)
{
    return reinterpret_cast<F>(address + site::g_imageShift);
}

int &Pen()
{
    return *site::At<int>(g_game->pen);
}

const char *Lang(int group, int text)
{
    const char *t = Call<Lang_fn>(g_game->lang)(group, text);
    return t ? t : "";
}

// The dates are ours to draw: without the language's font the words of a sentence would not be found in English again.
bool On()
{
    return diag::Enabled(g_feature) && font_text::Works() && cjk::LanguageHasFonts();
}

struct Kept {
    bool there;
    int group, text, x, y, font, color;
} g_month{};

struct Job {
    bool there;        // a month
    const char *month; // nullptr: the text below
    int group, text, year;
    char *out;
    size_t size;
};

void PutTogether(void *p)
{
    const Job &job = *static_cast<Job *>(p);
    const auto words = [](int group, int text) { return FromGameFile(Lang(group, text)); };
    const std::string month = !job.there ? std::string() : job.month ? FromGameFile(job.month) : words(job.group, job.text);
    const std::string all = g_game->date(month, job.year, words(g_game->eraGroup, g_game->before),
                                         words(g_game->eraGroup, g_game->after));
    std::string date; // without the blanks a missing month leaves
    for (const char c : all) {
        if (c != ' ' || (!date.empty() && date.back() != ' ')) {
            date += c;
        }
    }
    if (!date.empty() && date.back() == ' ') {
        date.pop_back();
    }
    std::snprintf(job.out, job.size, "%s", date.c_str());
}

} // namespace

void Attach(const Game &game)
{
    g_game = &game;
}

int __cdecl Month(int group, int text, int x, int y, int font, int color)
{
    if (!On()) {
        g_month.there = false;
        return Call<DrawLang_fn>(g_game->drawLang)(group, text, x, y, font, color);
    }
    g_month = Kept{true, group, text, x, y, font, color};
    return 0;
}

int __cdecl MonthPlaced(int group, int text, int x, int y, int font, int color, int fromX, int fromY)
{
    if (!On()) {
        g_month.there = false;
        return Call<DrawPlaced_fn>(g_game->drawPlaced)(group, text, x, y, font, color, fromX, fromY);
    }
    return Month(group, text, x, y, font, color);
}

int __cdecl Year(int style, int year, int x, int y, int font, int color)
{
    return YearUpTo(std::numeric_limits<int>::max(), style, year, x, y, font, color);
}

int YearUpTo(int end, int style, int year, int x, int y, int font, int color)
{
    const Kept month = std::exchange(g_month, Kept{});
    char date[160];
    Job job{month.there, nullptr, month.group, month.text, year, date, sizeof(date)};
    if (!On() || !diag::Guarded(g_feature, &PutTogether, &job)) {
        if (month.there) { // the month that was kept, and the year right of it
            Pen() = 0;
            Call<DrawLang_fn>(g_game->drawLang)(month.group, month.text, month.x, month.y, month.font, month.color);
            x = month.x + Pen();
        }
        return Call<Year_fn>(g_game->drawYear)(style, year, x, y, font, color);
    }
    Pen() = 0;
    if (month.there) {
        const auto width = Call<Width_fn>(g_game->width);
        x = std::min(month.x, end - width(date, month.font));
        const int drawn = Call<Draw_fn>(g_game->draw)(date, x, month.y, month.font, month.color, 0);
        Pen() -= width(Lang(month.group, month.text), month.font);
        return drawn;
    }
    return Call<Draw_fn>(g_game->draw)(date, x, y, font, color, 0);
}

bool Text(const char *month, int year, char *out, size_t size)
{
    Job job{month != nullptr, month, 0, 0, year, out, size};
    return On() && diag::Guarded(g_feature, &PutTogether, &job);
}

bool Before(const char *era)
{
    return era == Lang(g_game->eraGroup, g_game->before);
}

} // namespace core::lang::date_order
