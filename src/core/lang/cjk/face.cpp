// See face.h.
#include "core/lang/cjk/face.h"

#include "core/diag/guard.h"
#include "core/log.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <new>

// The font drawing code that comes with Dear ImGui, compiled here a second time for its own use (Dear ImGui keeps its
// copy to itself). Its assertions are off: a bad font must not end the game (font_file.h checks it first).
#define STBTT_STATIC
#define STBTT_assert(x) ((void)0)
#define STB_TRUETYPE_IMPLEMENTATION
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wunused-but-set-variable"
#include "imstb_truetype.h"
#pragma clang diagnostic pop

namespace core::lang::cjk {
namespace {

constexpr size_t kBlockBytes = 64 * 1024;
constexpr int kMostMissingLogged = 100;
int g_missingLogged = 0;

// Characters that fill their square in Chinese, Japanese and Korean fonts. A font lacks those of the other scripts.
constexpr char32_t kFullSize[] = {
    0x570b, 0x56fd, 0x570d, 0x9ad4, 0x8eca, 0x6771, 0x66f8, 0x8981, 0x91cd, 0x91cf, 0x5bb6, 0x9f8d, 0x99ac, 0x9580,
    0x95dc, 0x4e8b, 0x4e2d, 0x8ecd, 0x6d77, 0x5e02, 0x8cbf, 0x6613, 0x795e, 0x5edf, 0x5efa, 0x7bc9, 0x9ede, 0x8a0a,
    0x606f, 0x8996, 0x6a94, 0x6848, 0x9078, 0x9805, // Chinese characters
    0x3042, 0x304a, 0x306a, 0x306b, 0x306d, 0x306e, 0x307b, 0x307e, 0x3080, 0x3086, 0x308c, 0x308f, 0x30a2, 0x30aa,
    0x30ad, 0x30b5, 0x30cd, 0x30db, 0x30e0, 0x30e9, // kana
    0xd55c, 0xae00, 0xad6d, 0xc2e0, 0xb3c4, 0xc2dc, 0xac74, 0xbb3c, 0xc2dd, 0xb7c9, 0xbb34, 0xc5ed, 0xad70, 0xb300,
    0xc815, 0xbcf4, // hangul
};
constexpr int kFullSizeCount = static_cast<int>(std::size(kFullSize));
constexpr int kFewestFullSize = 8;

int Round(float v)
{
    return static_cast<int>(std::floor(v + 0.5f));
}

// What stbtt_InitFont does, with the tables the checks went through (it would look for them itself and take a CFF table
// as 512 MB long): everything stb_truetype reads of a CFF table then lies in it. False: no outlines it can draw.
bool UseTables(const FontFile &file, stbtt_fontinfo *info)
{
    *info = {};
    info->data = const_cast<unsigned char *>(file.Data()); // never written to
    info->numGlyphs = file.GlyphCount();
    const FontFile::Table &table = file.CffTable();
    if (!table.size) {
        info->glyf = static_cast<int>(file.GlyfTable().offset);
        info->loca = static_cast<int>(file.LocaTable().offset);
        info->indexToLocFormat = file.LongLoca() ? 1 : 0;
        return true;
    }
    info->cff = stbtt__new_buf(file.Data() + table.offset, table.size);
    stbtt__buf b = info->cff;
    stbtt__buf_skip(&b, 2);
    stbtt__buf_seek(&b, stbtt__buf_get8(&b)); // the header's size
    stbtt__cff_get_index(&b);                 // names
    stbtt__buf top = stbtt__cff_index_get(stbtt__cff_get_index(&b), 0);
    stbtt__cff_get_index(&b); // strings
    info->gsubrs = stbtt__cff_get_index(&b);
    stbtt_uint32 kind = 2, glyphs = 0, fonts = 0, select = 0;
    stbtt__dict_get_ints(&top, 17, 1, &glyphs);
    stbtt__dict_get_ints(&top, 0x100 | 6, 1, &kind);
    stbtt__dict_get_ints(&top, 0x100 | 36, 1, &fonts);
    stbtt__dict_get_ints(&top, 0x100 | 37, 1, &select);
    info->subrs = stbtt__get_subrs(info->cff, top);
    if (kind != 2 || glyphs == 0 || glyphs >= table.size || fonts >= table.size || select >= table.size ||
        (fonts != 0) != (select != 0)) {
        return false;
    }
    if (fonts) {
        stbtt__buf_seek(&b, static_cast<int>(fonts));
        info->fontdicts = stbtt__cff_get_index(&b);
        info->fdselect = stbtt__buf_range(&b, static_cast<int>(select), static_cast<int>(table.size - select));
    }
    stbtt__buf_seek(&b, static_cast<int>(glyphs));
    info->charstrings = stbtt__cff_get_index(&b);
    return info->charstrings.size && stbtt__cff_index_count(&info->charstrings) >= info->numGlyphs;
}

// A glyph's outline (freed at the end) and the pixels it reaches. Worked out from the points themselves: what the file
// says of a glyph's size can be anything, and lines far outside the picture would still take their time.
struct Shape {
    stbtt_vertex *points = nullptr;
    int count = 0;
    int left = 0, top = 0, right = 0, bottom = 0;
    Shape(const stbtt_fontinfo &info, int glyph, float scale)
    {
        count = stbtt_GetGlyphShape(&info, glyph, &points);
        int x0 = 0x10000, y0 = 0x10000, x1 = -0x10000, y1 = -0x10000;
        const auto add = [&](int x, int y) {
            x0 = std::min(x0, x), x1 = std::max(x1, x);
            y0 = std::min(y0, y), y1 = std::max(y1, y);
        };
        for (int i = 0; i < count; ++i) {
            const stbtt_vertex &v = points[i];
            add(v.x, v.y);
            if (v.type == STBTT_vcurve || v.type == STBTT_vcubic) {
                add(v.cx, v.cy);
            }
            if (v.type == STBTT_vcubic) {
                add(v.cx1, v.cy1);
            }
        }
        if (count > 0) { // 16-bit points and a scale of at most 4: far inside the numbers
            left = static_cast<int>(std::floor(static_cast<float>(x0) * scale));
            top = static_cast<int>(std::floor(static_cast<float>(-y1) * scale));
            right = static_cast<int>(std::ceil(static_cast<float>(x1) * scale));
            bottom = static_cast<int>(std::ceil(static_cast<float>(-y0) * scale));
        }
    }
    ~Shape() { STBTT_free(points, nullptr); }
    Shape(const Shape &) = delete;
    Shape &operator=(const Shape &) = delete;
};

// Whether stb_truetype can draw a glyph of a CFF table. Its outline is a program whose parts call each other, and
// stb_truetype follows them ten deep without counting: a few bytes can take hours, or more points than the memory it
// asks for. So the program is walked here first the same way, counting its steps and points.
bool ProgramUsable(const stbtt_fontinfo &info, int glyph)
{
    constexpr int kMaxSteps = 50000, kDepth = 10, kMost = 48;
    stbtt__buf callers[kDepth], b = stbtt__cff_index_get(info.charstrings, glyph), subrs = info.subrs;
    bool haveSubrs = false, header = true, ended = false;
    float values[kMost];
    int depth = 0, n = 0, hints = 0, points = 0;
    for (int step = 0; !ended; ++step) {
        if (step == kMaxSteps || points > FontFile::kMaxPoints || b.cursor >= b.size) {
            return false;
        }
        const int op = stbtt__buf_get8(&b);
        if (op == 28 || op >= 32) { // a number
            if (n == kMost) {
                return false;
            }
            if (op == 255) {
                values[n++] = static_cast<float>(static_cast<stbtt_int32>(stbtt__buf_get32(&b))) / 0x10000;
            }
            else {
                stbtt__buf_skip(&b, -1);
                values[n++] = static_cast<float>(static_cast<stbtt_int16>(stbtt__cff_int(&b)));
            }
            continue;
        }
        switch (op) {
        case 0x0A: // a part of the font's
        case 0x1D: // a part of the whole file's
            if (op == 0x0A && !haveSubrs) {
                haveSubrs = true;
                if (info.fdselect.size) {
                    subrs = stbtt__cid_get_glyph_subrs(&info, glyph);
                }
            }
            if (n < 1 || depth == kDepth) {
                return false;
            }
            callers[depth++] = b;
            b = stbtt__get_subr(op == 0x0A ? subrs : info.gsubrs, static_cast<int>(values[--n]));
            continue;
        case 0x0B: // back
            if (depth == 0) {
                return false;
            }
            b = callers[--depth];
            continue;
        case 0x0E:
            ended = true;
            break;
        case 0x13: // the hints in use: a bit for each
        case 0x14:
            hints += header ? n / 2 : 0;
            header = false;
            stbtt__buf_skip(&b, (hints + 7) / 8);
            break;
        case 0x01: // hints
        case 0x03:
        case 0x12:
        case 0x17:
            hints += n / 2;
            break;
        case 0x04: // moves
        case 0x15:
        case 0x16:
            header = false;
            points += 2; // and the line that closes the outline before
            break;
        case 0x0C:
            stbtt__buf_get8(&b);
            points += 2;
            break;
        case 0x06: // lines along the axes: one for each number
        case 0x07:
            points += n;
            break;
        default: // lines of two numbers, curves of more
            points += n / 2;
            break;
        }
        n = 0;
    }
    // What is wrong in another way (an unknown sign, too few numbers for one) stb_truetype finds itself.
    stbtt__csctx count = STBTT__CSCTX_INIT(1);
    return stbtt__run_charstring(&info, glyph, &count) != 0;
}

} // namespace

core::diag::Feature &FontFeature()
{
    static core::diag::Feature feature{"language font (core/lang/cjk)"};
    return feature;
}

struct Face::Entry {
    enum State : unsigned char { Unknown, Measured, Drawn } state = Unknown;
    bool missing = false;
    int16_t advance = 0;
    int16_t x = 0, y = 0, width = 0, height = 0;
    int glyph = 0;
    const unsigned char *mask = nullptr;
};

struct Face::Outline {
    stbtt_fontinfo info;
};

struct Face::Job {
    Face *face;
    int glyph;
    Glyph out;
    bool ok;
};

Face::~Face()
{
    while (block_) { // one after another, not one inside another
        block_ = std::move(block_->before);
    }
}

void Face::MakeNow(void *p)
{
    Job &job = *static_cast<Job *>(p);
    Face &f = *job.face;
    stbtt_fontinfo &info = f.outline_->info;
    if (!UseTables(*f.file_, &info)) {
        return;
    }
    f.scale_ = static_cast<float>(f.look_.px) / static_cast<float>(f.file_->UnitsPerEm());
    job.ok = f.MeasureRows();
}

std::unique_ptr<Face> Face::Make(std::shared_ptr<const FontFile> file, const Look &look, std::string *why,
                                 size_t cacheBytes)
{
    std::unique_ptr<Face> face(new (std::nothrow) Face);
    if (!file || !face || look.px < 6 || look.px > 64) {
        *why = "not a usable size, or not enough memory";
        return nullptr;
    }
    const int side = 4 * look.px + 1;
    face->file_ = std::move(file);
    face->look_ = look;
    face->cacheBytes_ = cacheBytes;
    face->outline_.reset(new (std::nothrow) Outline{});
    face->scratch_.reset(new (std::nothrow) unsigned char[side * side]);
    face->boxMask_.reset(new (std::nothrow) unsigned char[side * side]);
    if (!face->outline_ || !face->scratch_ || !face->boxMask_) {
        *why = "not enough memory";
        return nullptr;
    }
    Job job{face.get(), 0, {}, false};
    if (!core::diag::Guarded(FontFeature(), &MakeNow, &job)) {
        *why = "an error while reading it";
        return nullptr;
    }
    if (!job.ok) {
        *why = "its outlines cannot be read, or it has too few Chinese, Japanese or Korean characters";
        return nullptr;
    }
    face->MakeBox();
    return face;
}

std::unique_ptr<Face> Face::Boxes(const Look &look)
{
    std::unique_ptr<Face> face(new (std::nothrow) Face);
    if (!face) {
        return nullptr;
    }
    face->look_ = look;
    face->band_ = {3 - look.px, 2}; // one pixel lower than the size, as the fonts' own characters are
    face->boxMask_.reset(new (std::nothrow) unsigned char[look.px * look.px]);
    if (!face->boxMask_) {
        return nullptr;
    }
    face->MakeBox();
    return face;
}

// The middle of the tops and of the ends of the full-size characters the font has.
bool Face::MeasureRows()
{
    int tops[kFullSizeCount], ends[kFullSizeCount], n = 0;
    for (const char32_t c : kFullSize) {
        const int glyph = file_->Glyph(c);
        Glyph g;
        if (!glyph || !Render(glyph, &g)) {
            continue;
        }
        int top = g.height, end = 0;
        for (int i = 0; i < g.width * g.height; ++i) {
            if (g.mask[i] >= kInk) {
                top = std::min(top, i / g.width);
                end = i / g.width + 1;
            }
        }
        if (end) {
            tops[n] = g.y + top;
            ends[n++] = g.y + end;
        }
    }
    if (n < kFewestFullSize) {
        return false;
    }
    std::sort(tops, tops + n);
    std::sort(ends, ends + n);
    band_ = {tops[(n - 1) / 2], ends[n / 2]};
    return band_.end > band_.top;
}

// Draws a glyph into scratch_; false when its outline is not usable.
bool Face::Render(int glyph, Glyph *out)
{
    *out = Glyph{};
    if (!file_->OutlineUsable(glyph) || (outline_->info.cff.size && !ProgramUsable(outline_->info, glyph))) {
        return false;
    }
    const Shape shape(outline_->info, glyph, scale_);
    const int x0 = shape.left, y0 = shape.top, w = shape.right - x0, h = shape.bottom - y0, most = 4 * look_.px;
    if (w <= 0 || h <= 0) {
        return true;
    }
    if (w > most || h > most || std::abs(x0) > most || std::abs(y0) > most) {
        return false;
    }
    const int stride = w + (look_.bold ? 1 : 0);
    unsigned char *s = scratch_.get();
    std::memset(s, 0, static_cast<size_t>(stride) * h);
    stbtt__bitmap picture{w, h, stride, s};
    constexpr float kFlat = 0.35f; // the error of a curve in pixels: what stbtt_MakeGlyphBitmap takes
    stbtt_Rasterize(&picture, kFlat, shape.points, shape.count, scale_, scale_, 0, 0, x0, y0, 1, nullptr);
    int left = stride, right = 0, top = h, bottom = 0;
    for (int y = 0; y < h; ++y) {
        unsigned char *row = s + y * stride;
        if (!look_.smooth) {
            for (int x = 0; x < w; ++x) {
                row[x] = row[x] >= kInk ? 255 : 0;
            }
        }
        if (look_.bold) {
            for (int x = w; x > 0; --x) {
                row[x] = std::max(row[x], row[x - 1]);
            }
        }
        for (int x = 0; x < stride; ++x) {
            if (row[x]) {
                left = std::min(left, x);
                right = std::max(right, x + 1);
                top = std::min(top, y);
                bottom = y + 1;
            }
        }
    }
    if (right == 0) {
        return true;
    }
    // Only the part with ink, its rows one after another.
    out->x = x0 + left;
    out->y = y0 + top;
    out->width = right - left;
    out->height = bottom - top;
    for (int y = 0; y < out->height; ++y) {
        std::memmove(s + y * out->width, s + (top + y) * stride + left, out->width);
    }
    out->mask = s;
    return true;
}

void Face::RenderNow(void *p)
{
    Job &job = *static_cast<Job *>(p);
    job.ok = job.face->Render(job.glyph, &job.out);
}

// The box drawn for a character the font does not have: one pixel inside its square, as high as the characters.
void Face::MakeBox()
{
    const int w = look_.px - 2, h = band_.end - band_.top;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            boxMask_[y * w + x] = (y == 0 || y == h - 1 || x == 0 || x == w - 1) ? 255 : 0;
        }
    }
    box_.advance = look_.px;
    box_.x = 1;
    box_.y = band_.top;
    box_.width = w;
    box_.height = h;
    box_.mask = boxMask_.get();
}

unsigned char *Face::Keep(size_t bytes)
{
    if (cached_ + bytes > cacheBytes_) {
        if (!full_) {
            full_ = true;
            core_log("language font: %d px: the pictures kept take %u KB; further characters are drawn anew each time",
                     look_.px, static_cast<unsigned>(cached_ / 1024));
        }
        return nullptr;
    }
    if (!block_ || block_->used + bytes > kBlockBytes) {
        std::unique_ptr<Block> next(new (std::nothrow) Block);
        if (!next || bytes > kBlockBytes) {
            return nullptr;
        }
        next->bytes.reset(new (std::nothrow) unsigned char[kBlockBytes]);
        if (!next->bytes) {
            return nullptr;
        }
        next->before = std::move(block_);
        block_ = std::move(next);
    }
    unsigned char *p = block_->bytes.get() + block_->used;
    block_->used += bytes;
    cached_ += bytes;
    return p;
}

bool Face::Has(char32_t c) const
{
    return c < 0x110000 && GlyphOf(c) != 0;
}

// A character's entry with its advance known; nullptr: not a character, or no memory.
Face::Entry *Face::Find(char32_t c)
{
    if (c >= 0x110000) {
        return nullptr;
    }
    std::unique_ptr<Entry[]> &page = pages_[c / 256];
    if (!page) {
        page.reset(new (std::nothrow) Entry[256]);
        if (!page) {
            return nullptr;
        }
    }
    Entry &e = page[c % 256];
    if (e.state == Entry::Unknown) {
        e.glyph = GlyphOf(c);
        e.missing = e.glyph == 0;
        e.advance = static_cast<int16_t>(
            e.missing ? look_.px
                      : std::clamp(Round(static_cast<float>(file_->Advance(e.glyph)) * scale_), 0, 4 * look_.px));
        e.state = Entry::Measured;
    }
    return &e;
}

int Face::Advance(char32_t c)
{
    const Entry *e = Find(c);
    return e ? e->advance : look_.px;
}

Glyph Face::Get(char32_t c)
{
    Entry *e = Find(c);
    if (!e) {
        return box_;
    }
    Glyph g;
    if (e->state == Entry::Drawn && !e->missing) {
        g.x = e->x;
        g.y = e->y;
        g.width = e->width;
        g.height = e->height;
        g.mask = e->mask;
    }
    else if (!e->missing) {
        Job job{this, e->glyph, {}, false};
        const bool finished = core::diag::Guarded(FontFeature(), &RenderNow, &job);
        if (!finished) {
            Glyph blank; // the feature is off now: the caller draws the game's way from here on
            blank.advance = e->advance;
            return blank;
        }
        if (job.ok) {
            ++made_;
            g = job.out;
            const size_t bytes = static_cast<size_t>(g.width) * g.height;
            unsigned char *kept = bytes ? Keep(bytes) : nullptr;
            if (kept) {
                std::memcpy(kept, g.mask, bytes);
                g.mask = kept;
            }
            if (kept || !bytes) {
                e->x = static_cast<int16_t>(g.x);
                e->y = static_cast<int16_t>(g.y);
                e->width = static_cast<int16_t>(g.width);
                e->height = static_cast<int16_t>(g.height);
                e->mask = kept;
                e->state = Entry::Drawn;
            }
        }
        else {
            e->missing = true; // its advance stays: what was measured is what is drawn
        }
    }
    if (e->missing) {
        if (e->state != Entry::Drawn) {
            e->state = Entry::Drawn;
            if (g_missingLogged < kMostMissingLogged) {
                core_log("language font: %d px: U+%04X %s; a box is drawn%s", look_.px, static_cast<unsigned>(c),
                         e->glyph ? "is damaged in the font" : "is not in the font",
                         ++g_missingLogged == kMostMissingLogged ? " (further characters are not logged)" : "");
            }
        }
        g = box_;
    }
    g.advance = e->advance;
    return g;
}

} // namespace core::lang::cjk
