// See text_lines.h.
#include "core/lang/text_lines.h"

#include "core/diag/guard.h"
#include "core/lang/cjk/utf8.h"
#include "core/lang/font_text.h"
#include "core/log.h"

#include <algorithm>
#include <string>

namespace core::lang::text_lines {
namespace {

using core::site::At;
using core::site::Function;
using core::site::Original;

using Wrapped_fn = void(__cdecl *)(const char *text, int x, int y, int width, int font, int color);
using Draw_fn = int(__cdecl *)(const char *text, int x, int y, int font, int color, int flag);
using Centered_fn = void(__cdecl *)(const char *text, int x, int y, int width, int font, int color, int flag);

const Game *g_game = nullptr;
Wrapped_fn o_wrapped = nullptr, o_centered = nullptr;

struct Job {
    const char *text;
    int x, y, width, font, color;
    bool centered, done;
};

// A line of the game's letters only, in a paragraph of the language's: in the same font, as wide as it was measured.
std::string InOwnFont(std::string line)
{
    if (!line.empty() && !font_text::Takes(line)) {
        line += "\xE2\x80\x8B";
        static_assert(cjk::kOwnFontMark == 0x200B);
    }
    return line;
}

// The game's loop: it sets three of its variables before every line, and draws one line also of an empty text.
void Lines(void *p)
{
    Job &job = *static_cast<Job *>(p);
    const auto d = font_text::FormatFor(job.font, cjk::Codes::Plain, false);
    if (!d) {
        return;
    }
    job.done = true;
    const std::string all = font_text::Whole(job.text, *d->format.face);
    int y = job.y;
    size_t at = 0;
    for (int n = 0; n < kMostLines; ++n) {
        const cjk::Line line = cjk::NextLine(all, at, job.width, 0, d->format);
        const std::string text = InOwnFont(all.substr(line.begin, line.end - line.begin));
        *At<int>(g_game->insert) = 1;
        *At<int>(g_game->pen) = 0;
        *At<BYTE>(g_game->blanks) = 1;
        if (job.centered) {
            Function<Centered_fn>(g_game->drawCentered)(text.c_str(), job.x, y, job.width, job.font, job.color, 0);
        }
        else {
            Function<Draw_fn>(g_game->draw)(text.c_str(), job.x, y, job.font, job.color, 0);
        }
        int *widest = At<int>(g_game->widest);
        *widest = std::max(*widest, *At<int>(g_game->pen));
        const int pitch = *At<int>(g_game->lineHeight) + kBetween + d->more;
        y += pitch;
        *At<int>(g_game->height) += pitch;
        at = line.next;
        if (at >= all.size()) {
            break;
        }
    }
}

void Draw(Job &job, Wrapped_fn original, const void *caller)
{
    const font_text::Place place(job.x, job.y, job.width, caller);
    job.x = place.x;
    job.y = place.y;
    job.width = place.width;
    if (!font_text::Ours(job.text)) {
        original(job.text, job.x, job.y, job.width, job.font, job.color);
        return;
    }
    if (core::diag::Enabled(font_text::Feature())) {
        core::diag::Guarded(font_text::Feature(), &Lines, &job);
    }
    if (!job.done) {
        original(InsteadOf(job.text).c_str(), job.x, job.y, job.width, job.font, job.color);
    }
}

void __cdecl Wrapped_detour(const char *text, int x, int y, int width, int font, int color)
{
    Job job{text, x, y, width, font, color, false, false};
    Draw(job, Original(o_wrapped, g_game->wrapped), __builtin_return_address(0));
}

void __cdecl Centered_detour(const char *text, int x, int y, int width, int font, int color)
{
    Job job{text, x, y, width, font, color, true, false};
    Draw(job, Original(o_centered, g_game->wrappedCentered), __builtin_return_address(0));
}

} // namespace

bool Attach(const Game &game)
{
    g_game = &game;
    for (const core::site::Site *s : {&game.wrapped, &game.wrappedCentered, &game.drawCentered}) {
        if (!core::site::Matches(*s)) {
            core_log("language font: %s at 0x%lx does not match", s->name, static_cast<unsigned long>(s->address));
            font_text::Refuse("the game's paragraphs do not match");
            return false;
        }
    }
    if (!core::site::Install(game.wrapped, &Wrapped_detour, o_wrapped) ||
        !core::site::Install(game.wrappedCentered, &Centered_detour, o_centered)) {
        font_text::Refuse("the game's paragraphs could not be hooked");
        return false;
    }
    return true;
}

std::string InsteadOf(const char *text)
{
    const std::string all = font_text::Instead(text);
    std::string out;
    for (const char c : all) {
        if (c != '?' || out.empty() || out.back() != '?') {
            out += c;
        }
    }
    return out;
}

int Count(const char *text, int width, int font, int lineHeight, int *pitch)
{
    if (!g_game || !text || !font_text::Takes(text) || !font_text::Works()) {
        return 0;
    }
    const auto d = font_text::FormatFor(font, cjk::Codes::Plain, false);
    if (!d) {
        return 0;
    }
    const std::string all = font_text::Whole(text, *d->format.face);
    *pitch = lineHeight + kBetween + d->more;
    int lines = 0;
    size_t at = 0;
    do {
        at = cjk::NextLine(all, at, width, 0, d->format).next;
    } while (++lines < kMostLines && at < all.size());
    return lines;
}

const core::site::Detour *Detours(const Game &game, int *count)
{
    g_game = &game;
    static core::site::Detour detours[2];
    detours[0] = core::site::Detour{&game.wrapped, reinterpret_cast<void *>(&Wrapped_detour)};
    detours[1] = core::site::Detour{&game.wrappedCentered, reinterpret_cast<void *>(&Centered_detour)};
    *count = 2;
    return detours;
}

} // namespace core::lang::text_lines
