// See font_text.h.
#include "core/lang/font_text.h"

#include "core/diag/guard.h"
#include "core/lang/cjk/utf8.h"
#include "core/lang/convert.h"
#include "core/lang/glyphs.h"
#include "core/lang/strings.h"
#include "core/lang/text_record.h"
#include "core/log.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace core::lang::font_text {
namespace {

using core::site::At;
using core::site::Original;

using Draw_fn = int(__cdecl *)(const char *text, int x, int y, int font, int color, int flag);
using Width_fn = int(__cdecl *)(const char *text, int font);

core::diag::Feature g_feature{"texts in the language's own font (core/lang/font_text)"};
const Game *g_game = nullptr;
const char *g_whyNot = "this game's text functions are not known";
bool g_functionsMatch = false; // they are the ones g_game says
Draw_fn o_draw = nullptr;
Width_fn o_width = nullptr;
bool g_attached = false;

// Looking at a font: its letters are drawn at (kAt, kAt) of the picture's corner, kBox pixels square; the largest
// letters of the games are 32 pixels high and 30 wide.
constexpr int kBox = 64, kAt = 16;
constexpr uint16_t kEmpty = cjk::LetterPictures::kEmpty; // a color no letter has
constexpr char kCapitals[] = "ABCDEFGHIKLMNOPRSTUVWXYZ"; // those that stand on the line and do not go below it
constexpr char kDigits[] = "0123456789";
constexpr size_t kMostState = 1024;
constexpr int kMostFonts = 32;
constexpr int kMostTries = 20; // to look at a font whose letters do not show

struct Known {
    int font = 0; // the game's number for it when it was looked at
    int tries = 0;
    bool ok = false;
    Look look{};
    cjk::LetterPictures letters{};
    std::vector<uint16_t> pixels; // of letters
    int without = 0;              // letters without a picture: the language's font has them
};
Known g_known[kMostFonts];

// How wide the game's letters are: known without a picture to draw to.
struct Widths {
    int font = 0;
    bool ok = false;
    cjk::LetterWidths letters{};
};
Widths g_widths[kMostFonts];

// Letters, digits and the signs of numbers and sentences: both games' fonts have all of these. The others are codes of the
// games' texts ('_', '#', '@', '$') or signs a font may not have.
bool FromTheGame(char32_t c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c < 0x80 && std::strchr("!\"%'()+,-./:;?", static_cast<char>(c)));
}

// As far as the game goes on when it draws a letter.
const cjk::LetterWidths &WidthsOf(int number, int font)
{
    Widths &w = g_widths[number];
    if (!w.ok || w.font != font) {
        for (char32_t c = cjk::LetterWidths::kFirst; c < cjk::LetterWidths::kEnd; ++c) {
            const char text[2] = {static_cast<char>(c), 0};
            const int width = FromTheGame(c) ? Original(o_width, g_game->width)(text, font) - g_game->fonts[number].over : 0;
            w.letters.of[c - cjk::LetterWidths::kFirst] = static_cast<unsigned char>(width > 0 && width < 256 ? width : 0);
        }
        w.font = font;
        w.ok = true;
    }
    return w.letters;
}

int Luminance(uint16_t c) // 0 .. 255000
{
    const int r = (c >> 11) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
    return 299 * r + 587 * g + 114 * b;
}

struct Dot {
    int x, y;
    uint16_t color;
    int light;
};
using Letter = std::vector<Dot>;

template <typename T> T MostFrequent(std::vector<T> values)
{
    std::sort(values.begin(), values.end());
    T best{};
    size_t most = 0;
    for (size_t i = 0; i < values.size();) {
        size_t end = i;
        while (end < values.size() && values[end] == values[i]) {
            ++end;
        }
        if (end - i > most) {
            most = end - i;
            best = values[i];
        }
        i = end;
    }
    return best;
}

// The rows most of the letters start and end at.
void Rows(const std::vector<Letter> &letters, int *top, int *end)
{
    std::vector<int> tops, ends;
    for (const Letter &l : letters) {
        const auto [first, last] = std::minmax_element(l.begin(), l.end(), [](const Dot &a, const Dot &b) { return a.y < b.y; });
        tops.push_back(first->y);
        ends.push_back(last->y + 1);
    }
    *top = MostFrequent(tops);
    *end = MostFrequent(ends);
}

// The letters' pixels fall into two groups by lightness: the letter and its edge. The color of a group is its most
// frequent one (the letters' curves have mixed colors in between), and the edge is on the side where the middle of its
// pixels is, over all letters. In a large font and in a soft shadow the edge's most frequent color is one of the mixed ones,
// nearly the ground's: the edge has the color a tenth from the end that is furthest from the letter then, by lightness.
// The middle of a soft shadow's colors is where it ends.
cjk::Style TwoColors(const std::vector<Letter> &letters, const GameFont &font)
{
    std::vector<double> lights;
    for (const Letter &l : letters) {
        for (const Dot &d : l) {
            lights.push_back(d.light);
        }
    }
    std::sort(lights.begin(), lights.end());
    double low = lights.front(), high = lights.back(); // not the quarters: an edge may have fewer pixels than one
    const auto middle = [&] { return (low + high) / 2; };
    for (int i = 0; i < 8; ++i) {
        const auto split = std::lower_bound(lights.begin(), lights.end(), middle());
        if (split == lights.begin() || split == lights.end()) {
            break;
        }
        const auto mean = [](auto from, auto to) {
            double sum = 0;
            for (auto k = from; k != to; ++k) {
                sum += *k;
            }
            return sum / static_cast<double>(to - from);
        };
        low = mean(lights.begin(), split);
        high = mean(split, lights.end());
    }
    std::vector<uint16_t> colors[2]; // darker, lighter
    double offX = 0, offY = 0;
    int counted = 0;
    for (const Letter &l : letters) {
        double x[2] = {}, y[2] = {};
        int n[2] = {};
        for (const Dot &d : l) {
            const int k = d.light < middle() ? 0 : 1;
            colors[k].push_back(d.color);
            x[k] += d.x;
            y[k] += d.y;
            ++n[k];
        }
        if (n[0] > 0 && n[1] > 0) {
            offX += x[1] / n[1] - x[0] / n[0];
            offY += y[1] / n[1] - y[0] / n[0];
            ++counted;
        }
    }
    const int edge = font.main == Main::Darker ? 1 : 0; // the group that is the edge
    const auto side = [&](double sum) {
        const double v = counted > 0 ? sum / counted : 0;
        const int s = std::abs(v) < 0.3 ? 0 : v > 0 ? 1 : -1;
        return edge == 1 ? s : -s;
    };
    if (colors[0].empty() || colors[1].empty()) {
        const uint16_t only = MostFrequent(colors[0].empty() ? colors[1] : colors[0]);
        return cjk::Style{only, only, 0, 0};
    }
    cjk::Style style{MostFrequent(colors[1 - edge]), MostFrequent(colors[edge]), side(offX), side(offY)};
    if (font.main == Main::Soft || font.level == cjk::Level::Title) {
        std::vector<uint16_t> &from = colors[edge];
        std::sort(from.begin(), from.end(), [edge](uint16_t a, uint16_t b) {
            return edge == 1 ? Luminance(a) > Luminance(b) : Luminance(a) < Luminance(b);
        });
        style.edge = from[from.size() / 10];
        if (font.main == Main::Soft) {
            style.fade = from[from.size() / 2];
            style.fades = true;
        }
    }
    return style;
}

struct LookJob {
    int font;
    const GameFont *kind;
    Known *known;
};

// The game's letter alone in the corner.
Letter Drawn(char c, int font, uint16_t *pixels, int pitch)
{
    for (int y = 0; y < kBox; ++y) {
        std::fill_n(pixels + y * pitch, kBox, kEmpty);
    }
    const char text[2] = {c, 0};
    Original(o_draw, g_game->draw)(text, kAt, kAt, font, 0, 0);
    Letter out;
    for (int y = 0; y < kBox; ++y) {
        for (int x = 0; x < kBox; ++x) {
            const uint16_t color = pixels[y * pitch + x];
            if (color != kEmpty) {
                out.push_back(Dot{x - kAt, y - kAt, color, Luminance(color)});
            }
        }
    }
    return out;
}

// All the letters as they are, each cut to what is drawn of it.
void TakeLetters(Known &known, const GameFont &kind, int font, uint16_t *pixels, int pitch)
{
    using Pictures = cjk::LetterPictures;
    constexpr int kCount = static_cast<int>(std::size(Pictures{}.of));
    size_t starts[kCount] = {};
    known.pixels.clear();
    known.without = 0;
    known.letters = Pictures{};
    known.letters.mask = kind.main == Main::Mask;
    for (int i = 0; i < kCount; ++i) {
        const char c = static_cast<char>(cjk::LetterWidths::kFirst + i);
        if (!FromTheGame(static_cast<char32_t>(c))) {
            continue;
        }
        const Letter l = Drawn(c, font, pixels, pitch);
        if (l.empty()) {
            ++known.without;
            continue;
        }
        const auto [left, right] = std::minmax_element(l.begin(), l.end(), [](const Dot &a, const Dot &b) { return a.x < b.x; });
        const auto [top, bottom] = std::minmax_element(l.begin(), l.end(), [](const Dot &a, const Dot &b) { return a.y < b.y; });
        Pictures::Picture &out = known.letters.of[i];
        out = Pictures::Picture{left->x, top->y, right->x - left->x + 1, bottom->y - top->y + 1, nullptr};
        starts[i] = known.pixels.size();
        known.pixels.resize(starts[i] + static_cast<size_t>(out.width * out.height), kEmpty);
        for (const Dot &d : l) {
            known.pixels[starts[i] + static_cast<size_t>((d.y - out.y) * out.width + d.x - out.x)] = d.color;
        }
    }
    for (int i = 0; i < kCount; ++i) { // now that the pixels stay where they are
        if (known.letters.of[i].width > 0) {
            known.letters.of[i].pixels = known.pixels.data() + starts[i];
        }
    }
}

void LookNow(void *p)
{
    LookJob &job = *static_cast<LookJob *>(p);
    auto *pixels = *At<uint16_t *>(g_game->pixels);
    const int pitch = *At<int>(g_game->pitch) / 2;
    const auto all = [&](const char *characters) {
        std::vector<Letter> letters;
        for (const char *c = characters; *c; ++c) {
            Letter l = Drawn(*c, job.font, pixels, pitch);
            if (!l.empty()) {
                letters.push_back(std::move(l));
            }
        }
        return letters;
    };
    const std::vector<Letter> capitals = all(kCapitals), digits = all(kDigits);
    if (capitals.empty() || digits.empty()) {
        return;
    }
    Look &look = job.known->look;
    Rows(capitals, &look.rows.capitalsTop, &look.rows.capitalsEnd);
    Rows(digits, &look.rows.digitsTop, &look.rows.digitsEnd);
    look.style = job.kind->main == Main::Mask ? cjk::Style{0, 0, 0, 0} : TwoColors(capitals, *job.kind);
    TakeLetters(*job.known, *job.kind, job.font, pixels, pitch);
    job.known->ok = true;
}

// The picture the game draws to now is there and as we write it.
bool PictureThere()
{
    return *At<uint16_t *>(g_game->pixels) && *At<int>(g_game->pitch) / 2 >= kBox && *At<int>(g_game->format) == 2;
}

// The look of the game's font (nullptr: it cannot be told now; after kMostTries none of this is used any more). Only with
// PictureThere. The corner of the picture, the clip and the variables of the game's drawing are as before afterwards, also
// after an error.
const Look *LookAt(int number, int font)
{
    if (number < 0 || number >= g_game->count || number >= kMostFonts) {
        return nullptr;
    }
    Known &known = g_known[number];
    if (known.font != font) {
        known = Known{};
        known.font = font;
    }
    if (known.ok) {
        return &known.look;
    }
    ++known.tries;
    auto *pixels = *At<uint16_t *>(g_game->pixels);
    const int pitch = *At<int>(g_game->pitch) / 2;
    static uint16_t corner[kBox * kBox];
    static BYTE state[kMostState];
    std::memcpy(state, At<BYTE>(g_game->state), g_game->stateSize);
    for (int y = 0; y < kBox; ++y) {
        std::memcpy(corner + y * kBox, pixels + y * pitch, kBox * sizeof(uint16_t));
    }
    int *clip = At<int>(g_game->clip);
    clip[0] = clip[2] = kBox;
    clip[1] = clip[3] = 0;
    *At<int>(g_game->plain) = 1;
    LookJob job{font, &g_game->fonts[number], &known};
    core::diag::Guarded(g_feature, &LookNow, &job);
    for (int y = 0; y < kBox; ++y) {
        std::memcpy(pixels + y * pitch, corner + y * kBox, kBox * sizeof(uint16_t));
    }
    std::memcpy(At<BYTE>(g_game->state), state, g_game->stateSize);
    if (known.ok) {
        const Look &l = known.look;
        core_log("language font: the game's font %d: capitals in rows %d..%d, digits %d..%d; %04x, edge %04x at %d,%d%s", number,
                 l.rows.capitalsTop, l.rows.capitalsEnd, l.rows.digitsTop, l.rows.digitsEnd, l.style.main, l.style.edge,
                 l.style.edgeX, l.style.edgeY, l.style.fades ? ", soft" : "");
        if (known.without) {
            core_log("language font: the game's font %d: %d letters or signs have no picture", number, known.without);
        }
    }
    else {
        if (known.tries == 1) {
            core_log("language font: the game's font %d: its letters could not be looked at", number);
        }
        if (known.tries >= kMostTries && core::diag::Enabled(g_feature)) {
            core::diag::Disable(g_feature, "the letters of one of the game's fonts do not show");
        }
    }
    return known.ok ? &known.look : nullptr;
}

bool g_oursNext = false;
// The OnSide objects there are, the innermost last; what is known of them is kept here, as an error may jump out of the
// function whose they are, and the stack they were on is then another's.
struct Size {
    const OnSide *object;
    std::optional<cjk::Level> all;
};
constexpr int kMostSizes = 8;
Size g_sizes[kMostSizes];
int g_sizeCount = 0;
const Place *g_place = nullptr;

} // namespace

cjk::Level LevelOf(const GameFont &font, bool body)
{
    const Size *size = g_sizeCount > 0 ? &g_sizes[g_sizeCount - 1] : nullptr;
    if (size && size->all) {
        return *size->all;
    }
    if (font.level == cjk::Level::Heading && body) {
        return cjk::Level::Text; // the lines of a body are as far apart as a heading is high, edge included
    }
    if (font.level != cjk::Level::Normal) {
        return font.level;
    }
    return size ? cjk::Level::Side : body ? cjk::Level::Text : cjk::Level::Normal;
}

namespace {

// Measured with the edge's pixel whether the edge is at the side or not, without looking at the game's font: a width may
// be asked for when nothing can be drawn.
// Letters and digits are the game's own, as those of a number the game draws next to the text are.
cjk::Format FormatOf(cjk::Face *face, const GameFont &kind, cjk::Codes codes, int font)
{
    cjk::Format format(face, codes, kind.main == Main::Mask ? 0 : 1, kind.blank);
    format.letters = &WidthsOf(static_cast<int>(&kind - g_game->fonts), font);
    return format;
}

const GameFont *FontNumbered(int font, int *number)
{
    *number = g_game->number(font);
    return *number >= 0 && *number < g_game->count ? &g_game->fonts[*number] : nullptr;
}

// A byte that is a letter or sign the game's fonts show (core/lang/glyphs.h).
bool ShownByte(char byte)
{
    const unsigned char c = static_cast<unsigned char>(byte);
    return glyphs::HasImage(c, 0) || glyphs::IsMade(c, 0) || c == 0xa0;
}

// While the fonts are there for the languages' names only, the one-byte letters of the game's own texts may look like one
// character of ours: two of them like one of two bytes, an e with an accent, a no-break space and the closing quotation
// mark of French like a Chinese one. One such character alone is not taken for a text of ours then; one with a byte that no
// text for the game's fonts has is.
bool SurelyOurs(std::string_view text)
{
    int doubtful = 0;
    for (size_t at = 0; at < text.size();) {
        const cjk::Decoded d = cjk::Decode(text, at);
        if (d.character < cjk::kCutOff && !cjk::InWindows1252(d.character)) {
            const std::string_view bytes = text.substr(at, static_cast<size_t>(d.bytes));
            if (d.character >= 0x800 && !std::all_of(bytes.begin(), bytes.end(), &ShownByte)) {
                return true;
            }
            ++doubtful;
        }
        at += static_cast<size_t>(d.bytes);
    }
    return doubtful > 1;
}

// A name the player typed is in one byte a letter; in a sentence of the language's it stands among characters of three.
bool AmongOurs(std::string_view text)
{
    for (size_t at = 0; at < text.size();) {
        const cjk::Decoded d = cjk::Decode(text, at);
        if (d.character < cjk::kCutOff && d.character >= 0x800 && !cjk::InWindows1252(d.character)) {
            return true;
        }
        at += static_cast<size_t>(d.bytes);
    }
    return false;
}

struct Job {
    const char *text;
    int x, y, font, color;
    cjk::Codes codes;
    bool done;
    int width;
};

void WidthNow(void *p)
{
    Job &job = *static_cast<Job *>(p);
    int number;
    const GameFont *f = FontNumbered(job.font, &number);
    cjk::Face *face = f ? cjk::FontOf(LevelOf(*f, false)) : nullptr;
    if (face) {
        job.width = cjk::Measure(Whole(job.text, *face), FormatOf(face, *f, job.codes, job.font));
        job.done = true;
    }
}

void DrawNow(void *p)
{
    Job &job = *static_cast<Job *>(p);
    const std::optional<Drawing> d = DrawingFor(job.font, job.codes, false);
    cjk::Canvas canvas(nullptr, 0, 0, 0);
    if (!d || !CanvasNow(&canvas)) {
        return;
    }
    const cjk::Format &format = d->format;
    const std::string text = Whole(job.text, *format.face);
    cjk::Style style = d->style;
    const int baseline = job.y + d->baseline;
    int number, end;
    if (FontNumbered(job.font, &number)->main == Main::Mask) {
        cjk::Style black = style;
        black.main = 0;
        style.main = static_cast<uint16_t>(job.color);
        int x = job.x;
        if (*At<int>(g_game->plain) == 0) {
            if (*At<int>(g_game->outline) != 0) {
                cjk::DrawLine(canvas, text, x, baseline - 1, format, black);
                cjk::DrawLine(canvas, text, x, baseline + 1, format, black);
            }
            else if (*At<int>(g_game->shadow) != 0) {
                cjk::DrawLine(canvas, text, x + 1, baseline + 1, format, black);
                --x;
            }
        }
        end = cjk::DrawLine(canvas, text, x, baseline, format, style) - x + job.x;
    }
    else {
        end = cjk::DrawLine(canvas, text, job.x, baseline, format, style);
    }
    if (end == job.x && !core::diag::Enabled(cjk::FontFeature())) {
        return; // an error in the font: nothing was drawn
    }
    *At<int>(g_game->pen) += end - job.x;
    *At<int>(g_game->characters) += static_cast<int>(std::strlen(job.text));
    Original(o_draw, g_game->draw)("", job.x, job.y, job.font, job.color, 0);
    job.done = true;
}

struct InFaceJob {
    cjk::Face *face;
    std::string_view text;
    int x, y, font;
    bool done;
};

void DrawInNow(void *p)
{
    InFaceJob &job = *static_cast<InFaceJob *>(p);
    int number;
    const GameFont *f = FontNumbered(job.font, &number);
    cjk::Canvas canvas(nullptr, 0, 0, 0);
    if (!f || f->main == Main::Mask || !CanvasNow(&canvas)) { // Mask: the color is the caller's, and there is none
        return;
    }
    const Look *look = LookAt(number, job.font);
    if (!look) {
        return;
    }
    const cjk::Format format(job.face, cjk::Codes::None, look->style.edgeX, 0);
    const int baseline = job.y + cjk::Baseline(look->rows, job.face->Rows(), look->style.HasEdge());
    cjk::DrawLine(canvas, job.text, job.x, baseline, format, look->style);
    job.done = core::diag::Enabled(cjk::FontFeature()); // else an error in the font: nothing was drawn
}

// Whether the game's functions are given our texts as they are (core/lang/convert.h).
void Tell()
{
    g_drawnInOwnFont.store(g_attached && Works() && cjk::FontOf(cjk::Level::Side), std::memory_order_release);
}

int __cdecl Draw_detour(const char *text, int x, int y, int font, int color, int flag)
{
    const cjk::Codes codes = std::exchange(g_oursNext, false) ? cjk::Codes::None : cjk::Codes::Plain;
    const Place place(x, y, -1, __builtin_return_address(0));
    const text_record::Text record('T', text, place.x, place.y, place.width, font, CORE_TEXT_RECORD_CALLER);
    const auto original = Original(o_draw, g_game->draw);
    if (!Ours(text)) {
        return original(text, place.x, place.y, font, color, flag);
    }
    Job job{text, place.x, place.y, font, color, codes, false, 0};
    if (core::diag::Enabled(g_feature)) {
        core::diag::Guarded(g_feature, &DrawNow, &job);
    }
    return job.done ? 0 : original(Instead(text).c_str(), place.x, place.y, font, color, flag);
}

// text_get_width's detour before anything else. False: the game's own.
bool WidthOf(const char *text, int font, int *width)
{
    const cjk::Codes codes = std::exchange(g_oursNext, false) ? cjk::Codes::None : cjk::Codes::Plain;
    if (!Ours(text)) {
        return false;
    }
    Job job{text, 0, 0, font, 0, codes, false, 0};
    if (core::diag::Enabled(g_feature)) {
        core::diag::Guarded(g_feature, &WidthNow, &job);
    }
    if (!job.done) {
        job.width = Original(o_width, g_game->width)(Instead(text).c_str(), font);
    }
    *width = job.width;
    return true;
}

int __cdecl Width_detour(const char *text, int font)
{
    int width = 0;
    return WidthOf(text, font, &width) ? width : Original(o_width, g_game->width)(text, font);
}

} // namespace

bool Takes(std::string_view text)
{
    switch (cjk::Classify(text)) {
    case cjk::Kind::NeedsFont: return cjk::LanguageHasFonts() || SurelyOurs(text);
    case cjk::Kind::Latin: return cjk::LanguageHasFonts(); // ours without such a letter come in the game's bytes
    case cjk::Kind::OneByte: return cjk::LanguageHasFonts() && AmongOurs(text);
    default: return false;
    }
}

bool Ours(const char *text)
{
    return text && Takes(text) && !(Works() && !cjk::FontOf(cjk::Level::Side));
}

void OursNext()
{
    g_oursNext = true;
}

// The stack grows down: an object at a lower address than a new one was left by an error that jumped out of its function.
OnSide::OnSide()
{
    AfterError();
    if (g_sizeCount > 0 && g_sizes[g_sizeCount - 1].object == this) {
        --g_sizeCount; // left at this very place
    }
    if (g_sizeCount < kMostSizes) {
        g_sizes[g_sizeCount++] = Size{this, std::nullopt};
    }
}

OnSide::OnSide(cjk::Level all) : OnSide()
{
    if (g_sizes[g_sizeCount - 1].object == this) {
        g_sizes[g_sizeCount - 1].all = all;
    }
}

OnSide::~OnSide()
{
    AfterError();
    if (g_sizeCount > 0 && g_sizes[g_sizeCount - 1].object == this) {
        --g_sizeCount;
    }
}

void OnSide::AfterError() const
{
    while (g_sizeCount > 0 && g_sizes[g_sizeCount - 1].object < this) {
        --g_sizeCount;
    }
}

Place::Place(int x, int y, int width, const void *) : x(x), y(y), width(width), before_(g_place)
{
    if (before_ && before_ <= this) {
        before_ = nullptr;
    }
    if (!before_) {
        g_place = this;
    }
}

Place::~Place()
{
    if (g_place == this) {
        g_place = nullptr;
    }
}

std::optional<Drawing> FormatFor(int font, cjk::Codes codes, bool body)
{
    int number;
    const GameFont *f = FontNumbered(font, &number);
    cjk::Face *face = f ? cjk::FontOf(LevelOf(*f, body)) : nullptr;
    if (!face) {
        return std::nullopt;
    }
    return Drawing{FormatOf(face, *f, codes, font), {}, 0, f->more};
}

std::optional<Drawing> DrawingFor(int font, cjk::Codes codes, bool body)
{
    if (!PictureThere()) { // while the game changes its display mode
        return std::nullopt;
    }
    std::optional<Drawing> d = FormatFor(font, codes, body);
    const Look *look = d ? LookAt(g_game->number(font), font) : nullptr;
    if (!look || !core::diag::Enabled(g_feature)) {
        return std::nullopt;
    }
    d->style = look->style;
    d->baseline = cjk::Baseline(look->rows, d->format.face->Rows(), look->style.HasEdge());
    d->style.letters = &g_known[g_game->number(font)].letters;
    d->style.letterLine = d->baseline;
    return d;
}

bool CanvasNow(cjk::Canvas *out)
{
    if (!PictureThere()) {
        return false;
    }
    const int pitch = *At<int>(g_game->pitch) / 2;
    const int *clip = At<int>(g_game->clip);
    *out = cjk::Canvas(*At<uint16_t *>(g_game->pixels), pitch, pitch, std::max(0, clip[0]));
    out->top = std::max(0, clip[1]);
    out->right = std::min(pitch, clip[2]);
    out->left = std::max(0, clip[3]);
    return true;
}

std::string Whole(std::string_view text, const cjk::Face &face)
{
    if (cjk::Classify(text) != cjk::Kind::OneByte) {
        return cjk::WithPlainLetters(text, face);
    }
    std::string all;
    for (size_t at = 0; at < text.size();) {
        const cjk::Decoded d = cjk::Decode(text, at);
        const std::string_view one = text.substr(at, static_cast<size_t>(d.bytes));
        all += d.character == cjk::kBadByte ? FromGame(one) : std::string(one);
        at += one.size();
    }
    return cjk::WithPlainLetters(all, face);
}

// What the game's own functions get instead of a text that cannot be drawn in the language's font (any more).
std::string Instead(const char *text)
{
    Tell();
    const char *english = EnglishOf(text);
    return GameBytes(english ? english : text);
}

core::diag::Feature &Feature()
{
    return g_feature;
}

void Offer(const Game &game)
{
    g_game = &game;
    g_whyNot = nullptr;
    g_functionsMatch = true;
    for (const core::site::Site *s : {&game.draw, &game.width}) {
        if (!core::site::Matches(*s)) {
            core_log("language font: %s at 0x%lx does not match", s->name, static_cast<unsigned long>(s->address));
            g_whyNot = "the game's text functions do not match";
            g_functionsMatch = false;
        }
    }
    if (game.stateSize > kMostState || game.count > kMostFonts) {
        g_whyNot = "too many fonts or variables";
        g_functionsMatch = false;
    }
}

const char *WhyNot()
{
    return g_whyNot ? g_whyNot : Works() ? nullptr : "an error before";
}

bool Attach(bool needed)
{
    if (!g_game || WhyNot()) {
        return false;
    }
    if (!needed) {
        g_whyNot = "no language had fonts of its own when the game was started";
        return true;
    }
    // text_get_width: the accented letters' hook asks first, else (another edition's fonts) a hook of our own.
    if (Width_fn shared = glyphs::AskWidthFirst(&WidthOf)) {
        o_width = shared;
    }
    else if (!core::site::Install(g_game->width, &Width_detour, o_width)) {
        core_log("language font: %s could not be hooked", g_game->width.name);
        g_whyNot = "the game's text functions could not be hooked";
        return false;
    }
    if (!core::site::Install(g_game->draw, &Draw_detour, o_draw)) {
        core_log("language font: %s could not be hooked", g_game->draw.name);
        g_whyNot = "the game's text functions could not be hooked";
        return false;
    }
    g_attached = true;
    Tell();
    core_log("language font: texts with letters the game's fonts do not have are drawn in the language's own");
    return true;
}

void Refuse(const char *why)
{
    g_whyNot = why;
    core_log("language font: %s", why);
}

void Use(const cjk::FontSet *fonts)
{
    cjk::UseSet(fonts);
    Tell();
}

void Spare(const cjk::FontSet *fonts)
{
    cjk::UseSpare(fonts);
    Tell();
}

bool Works()
{
    return core::diag::Enabled(g_feature) && core::diag::Enabled(cjk::FontFeature());
}

bool CanShow(std::string_view text)
{
    return g_drawnInOwnFont.load() && cjk::Classify(text) == cjk::Kind::NeedsFont && Takes(text) &&
           cjk::HasAll(cjk::Level::Normal, text);
}

bool CanDrawIn()
{
    return g_functionsMatch && Works() && PictureThere();
}

int WidthIn(cjk::Face *face, std::string_view text)
{
    const cjk::Format format(face, cjk::Codes::None, 0, 0);
    return cjk::Measure(text, format) - (text.empty() ? 0 : format.tail);
}

bool DrawIn(cjk::Face *face, std::string_view text, int x, int y, int font)
{
    if (!CanDrawIn()) {
        return false;
    }
    InFaceJob job{face, text, x, y, font, false};
    core::diag::Guarded(g_feature, &DrawInNow, &job);
    return job.done;
}

const core::site::Detour *Detours(int *count)
{
    static core::site::Detour detours[2];
    detours[0] = core::site::Detour{&g_game->draw, reinterpret_cast<void *>(&Draw_detour)};
    detours[1] = core::site::Detour{&g_game->width, reinterpret_cast<void *>(&Width_detour)};
    *count = 2;
    return detours;
}

void AttachForTest(const Game *game)
{
    g_game = game;
    g_whyNot = game ? nullptr : "not in this test";
    g_attached = g_functionsMatch = game != nullptr;
    g_feature.off = false;
    g_oursNext = false;
    g_sizeCount = 0;
    g_place = nullptr;
    std::fill(std::begin(g_known), std::end(g_known), Known{});
    std::fill(std::begin(g_widths), std::end(g_widths), Widths{});
    Tell();
}

const Look *LookOf(int number)
{
    return number >= 0 && number < kMostFonts && g_known[number].ok ? &g_known[number].look : nullptr;
}

} // namespace core::lang::font_text
