// See message_text.h.
#include "core/lang/message_text.h"

#include "core/diag/guard.h"
#include "core/lang/cjk/draw.h"
#include "core/lang/font_text.h"
#include "core/lang/text_lines.h"
#include "core/lang/text_record.h"
#include "core/log.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace core::lang::message_text {
namespace {

using core::site::At;
using core::site::Original;

using Message_fn = void(__cdecl *)(const char *text, int x, int y, int width, int mode);

// The game draws a message's letters three rows lower than text_draw does at the same y.
constexpr int kLower = 3;
constexpr int kLargePitch = 20, kLargeFrom = 16; // the pitch of letters of so many pixels and more

const Game *g_game = nullptr;
Message_fn o_draw = nullptr;

// A line of the text, or a picture between two of them.
struct Block {
    int top, height;
    cjk::Line line;
    int indent;
    int picture; // 0: a line
    int width;   // of the picture
    int heading; // which of the fonts: 0 the text's, else a heading's
};

// The fonts of a text: its own, then one for each letter of Game::headings.
struct Fonts {
    std::vector<font_text::Drawing> all;
    int pitch;
};

// Which heading a line is: before, or a stronger one it has a mark for.
int HeadingOf(std::string_view line, const cjk::Format &format, int before)
{
    int heading = before;
    cjk::Walk walk(line, format);
    cjk::Item i;
    while (walk.Next(&i)) {
        const char *mark = i.type == cjk::Item::Code && i.character < 0x80 && i.character > ' ' && i.bytes == 2
                               ? std::strchr(g_game->headings, static_cast<char>(i.character))
                               : nullptr;
        if (mark) {
            const int found = static_cast<int>(mark - g_game->headings) + 1;
            heading = heading ? std::min(heading, found) : found;
        }
    }
    return heading;
}

// The blocks from top to bottom, and the height of all.
std::vector<Block> LayOut(std::string_view text, int width, const Fonts &fonts, int *height)
{
    const int pitch = fonts.pitch;
    std::vector<Block> blocks;
    int top = 0, indent = 0, link = cjk::kNoLink, heading = 0;
    for (size_t at = 0; at < text.size() && blocks.size() < kMostLines;) {
        cjk::Line line = cjk::NextLine(text, at, width, indent, fonts.all[heading].format, link);
        if (fonts.all.size() > 1) { // the mark is in the line whose width depends on it; only a stronger one changes it again
            for (int found; (found = HeadingOf(text.substr(line.begin, line.end - line.begin), fonts.all[0].format, heading)) != heading;) {
                heading = found;
                line = cjk::NextLine(text, at, width, indent, fonts.all[heading].format, link);
            }
        }
        // A picture stands under the line it is written in, but at the very start of a text there is no line before it.
        if (line.stop != cjk::Stop::Picture || line.end > line.begin || !blocks.empty()) {
            blocks.push_back(Block{top, pitch, line, indent, 0, 0, heading});
            top += pitch;
        }
        int pictureWidth = 0, pictureHeight = 0;
        if (line.stop == cjk::Stop::Picture && g_game->pictureSize(line.picture, &pictureWidth, &pictureHeight)) {
            const int rows = pictureHeight / kRow + 1; // as many of the game's lines are left free for it
            blocks.push_back(Block{top, rows * kRow, line, 0, line.picture, pictureWidth, 0});
            top += rows * kRow;
        }
        indent = line.stop == cjk::Stop::Paragraph ? cjk::kParagraphIndent : 0;
        link = line.linkAtNext;
        heading = line.stop == cjk::Stop::Full ? heading : 0;
        at = line.next;
    }
    *height = top;
    return blocks;
}

struct Job {
    const char *text;
    int x, y, width, mode;
    bool done;
};

void AddLinks(std::string_view line, const cjk::Format &format, int link, int x, int top, int pitch)
{
    for (const cjk::LinkSpan &span : cjk::Links(line, format, link)) {
        int *count = At<int>(g_game->linkCount), *next = At<int>(g_game->linkNext);
        if (*count >= kMostLinks || *next < 0 || *next >= kMostLinks) {
            return;
        }
        int *out = At<int>(g_game->links) + *next * kLinkFields;
        out[0] = x + span.x - 2;
        out[1] = x + span.end + 2;
        out[2] = top - 1;
        out[3] = top + pitch - 3;
        out[4] = span.number;
        ++*next;
        ++*count;
    }
}

// Counting needs no picture of the game's to draw to, and gives the same lines.
std::optional<font_text::Drawing> FontOf(int font, bool draws)
{
    auto d = draws ? font_text::DrawingFor(font, cjk::Codes::Rich, true) : font_text::FormatFor(font, cjk::Codes::Rich, true);
    if (d) {
        d->format.marks = g_game->headings;
    }
    return d;
}

void Message(void *p)
{
    Job &job = *static_cast<Job *>(p);
    const int font = *At<int>(g_game->font);
    const bool draws = job.mode == 0;
    auto d = FontOf(font, draws);
    cjk::Canvas canvas(nullptr, 0, 0, 0);
    if (!d || (draws && !font_text::CanvasNow(&canvas))) {
        return;
    }
    // The game draws the letters of a line that is there twice a pixel further apart: the second one is left of the first.
    const bool twice = g_game->twice && g_game->twice(font);
    cjk::LetterWidths apart;
    if (twice && d->format.letters) {
        apart = *d->format.letters;
        for (unsigned char &w : apart.of) {
            w = static_cast<unsigned char>(w ? w + 1 : 0);
        }
        d->format.letters = &apart;
    }
    const std::string text = font_text::Whole(job.text, *d->format.face);
    const int pitch = d->format.face->GetLook().px >= kLargeFrom ? kLargePitch : kRow;
    Fonts fonts{{*d}, pitch};
    if (*g_game->headings && text.find('@') != std::string::npos) {
        for (const char *letter = g_game->headings; *letter; ++letter) {
            const auto h = FontOf(g_game->headingFont(*letter), draws);
            const bool fits = h && (h->format.face->GetLook().px >= kLargeFrom ? kLargePitch : kRow) <= pitch;
            fonts.all.push_back(fits ? *h : *d);
        }
    }
    int height = 0;
    const std::vector<Block> blocks = LayOut(text, job.width, fonts, &height);
    if (g_game->pictureRows) {
        *At<int>(g_game->pictureRows) = 0;
    }
    *At<int>(g_game->insert) = 1;
    *At<int>(g_game->pen) = 0;
    *At<BYTE>(g_game->blanks) = 1;
    if (!draws) {
        *At<int>(g_game->total) = (height + kRow - 1) / kRow;
        *At<int>(g_game->height) += height;
        job.done = true;
        return;
    }
    const auto linkDrawing = font_text::DrawingFor(*At<int>(g_game->linkFont), cjk::Codes::Rich, true);
    const cjk::Style linkStyle = linkDrawing ? linkDrawing->style : d->style;
    const int from = *At<int>(g_game->first) * kRow, to = from + *At<int>(g_game->visible) * kRow;
    const int up = job.y - from;
    for (const Block &b : blocks) {
        const int end = b.top + b.height;
        if (end <= from || b.top >= to) {
            continue;
        }
        *At<int>(g_game->height) += std::min(end, to) - std::max(b.top, from);
        if (b.picture) { // cut off by the part the game draws to, as it does it
            const int middle = (*At<int>(g_game->columns) * kRow - b.width - 4) / 2;
            g_game->drawPicture(b.picture, job.x + middle - 4, up + b.top);
            continue;
        }
        // A line that is not whole there is left out; but the first one of a part that is lower than a line is not.
        if (b.top < from || (end > to && b.top > from)) {
            continue;
        }
        const std::string_view line = std::string_view(text).substr(b.line.begin, b.line.end - b.line.begin);
        const int x = job.x + b.indent, top = up + b.top;
        const font_text::Drawing &own = fonts.all[b.heading];
        const int baseline = top + (pitch - kRow) / 2 + kLower + own.baseline;
        for (int k = 0; k <= (twice ? 1 : 0); ++k) {
            cjk::DrawLine(canvas, line, x - k, baseline - k, own.format, own.style, &linkStyle, b.line.linkAtStart);
        }
        AddLinks(line, own.format, b.line.linkAtStart, x, top, pitch);
    }
    job.done = core::diag::Enabled(cjk::FontFeature());
}

void __cdecl Message_detour(const char *text, int x, int y, int width, int mode)
{
    const auto original = Original(o_draw, g_game->draw);
    const font_text::Place place(x, y, width, __builtin_return_address(0));
    const text_record::Text record('M', mode == 0 ? text : nullptr, place.x, place.y, place.width, *At<int>(g_game->font),
                                   CORE_TEXT_RECORD_CALLER);
    Job job{text, place.x, place.y, place.width, mode, false};
    if (!text || !font_text::Ours(text)) {
        original(text, job.x, job.y, job.width, mode);
        return;
    }
    int *const kept[] = {At<int>(g_game->height), At<int>(g_game->linkCount), At<int>(g_game->linkNext)};
    const int before[] = {*kept[0], *kept[1], *kept[2]};
    if (core::diag::Enabled(font_text::Feature())) {
        core::diag::Guarded(font_text::Feature(), &Message, &job);
    }
    if (!job.done) {
        for (int i = 0; i < 3; ++i) { // an error half way: the game's function adds all of it again
            *kept[i] = before[i];
        }
        original(text_lines::InsteadOf(text).c_str(), job.x, job.y, job.width, mode);
    }
}

} // namespace

bool Attach(const Game &game)
{
    g_game = &game;
    if (!core::site::Matches(game.draw) || !core::site::Install(game.draw, &Message_detour, o_draw)) {
        core_log("language font: %s at 0x%lx could not be hooked", game.draw.name, static_cast<unsigned long>(game.draw.address));
        font_text::Refuse("the game's messages could not be hooked");
        return false;
    }
    return true;
}

const core::site::Detour *Detours(const Game &game, int *count)
{
    g_game = &game;
    static core::site::Detour detours[1];
    detours[0] = core::site::Detour{&game.draw, reinterpret_cast<void *>(&Message_detour)};
    *count = 1;
    return detours;
}

} // namespace core::lang::message_text
