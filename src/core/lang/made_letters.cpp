// See made_letters.h.
#include "core/lang/made_letters.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>

namespace core::lang::made_letters {
namespace {

// The part of a picture that has pixels: right and bottom are after the last one.
struct Box {
    int left = 0, top = 0, right = 0, bottom = 0;
    int Width() const { return right - left; }
    int Height() const { return bottom - top; }
};

Box Ink(const Picture &p)
{
    Box b{p.width, p.height, 0, 0};
    for (int y = 0; y < p.height; ++y) {
        for (int x = 0; x < p.width; ++x) {
            if (p.At(x, y) != kNone) {
                b.left = std::min(b.left, x);
                b.top = std::min(b.top, y);
                b.right = std::max(b.right, x + 1);
                b.bottom = std::max(b.bottom, y + 1);
            }
        }
    }
    return b.right == 0 ? Box{} : b;
}

// Red, green and blue together, 0 .. 765.
int Light(uint16_t c)
{
    return (c >> 11) * 255 / 31 + ((c >> 6) & 31) * 255 / 31 + (c & 31) * 255 / 31;
}
constexpr int kEdgeLight = 300; // an edge's color is not lighter than this, the letter's is

// A half, given twice: to the nearest whole number, from the middle to the even one.
int Half(int twice)
{
    const int down = twice >= 0 ? twice / 2 : -((1 - twice) / 2);
    if (twice % 2 == 0) {
        return twice / 2;
    }
    return down % 2 == 0 ? down : down + 1;
}

// Every pixel there is, over what is there.
void Put(Picture *out, const Picture &p, int left, int top)
{
    for (int y = 0; y < p.height; ++y) {
        for (int x = 0; x < p.width; ++x) {
            if (p.At(x, y) != kNone && out->Inside(x + left, y + top)) {
                out->At(x + left, y + top) = p.At(x, y);
            }
        }
    }
}

Picture Part(const Picture &p, const Box &b)
{
    Picture out(std::max(0, b.Width()), std::max(0, b.Height()));
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            if (p.Inside(x + b.left, y + b.top)) {
                out.At(x, y) = p.At(x + b.left, y + b.top);
            }
        }
    }
    return out;
}

// Upside down, or turned by half a turn.
Picture Turned(const Picture &p, bool sidewaysToo)
{
    Picture out(p.width, p.height);
    for (int y = 0; y < p.height; ++y) {
        for (int x = 0; x < p.width; ++x) {
            out.At(sidewaysToo ? p.width - 1 - x : x, p.height - 1 - y) = p.At(x, y);
        }
    }
    return out;
}

struct Point {
    int x, y;
    bool operator==(const Point &) const = default;
};

// Where the plain letter lies in the image of the letter with an accent. The two images are not always the same drawing,
// so: the feet (head: the heads) at most reach rows apart, and the most pixels alike.
Point Lay(const Picture &body, const Picture &plain, bool head = false, int reach = 1)
{
    const auto sort = [](uint16_t c) { return c == kNone ? 0 : Light(c) > kEdgeLight ? 2 : 1; };
    const Box a = Ink(body), b = Ink(plain);
    const int foot = head ? a.top - b.top : a.bottom - b.bottom;
    int best = 0;
    std::optional<Point> at;
    for (int k = 0; k <= 2 * reach; ++k) { // foot, one up, one down, two up ...
        const int dy = foot + (k % 2 == 1 ? -(k + 1) / 2 : k / 2);
        for (int dx = -3; dx < body.width - plain.width + 4; ++dx) {
            int score = 0;
            for (int y = b.top; y < b.bottom; ++y) {
                for (int x = 0; x < plain.width; ++x) {
                    const uint16_t p = body.Inside(x + dx, y + dy) ? body.At(x + dx, y + dy) : kNone;
                    const uint16_t q = plain.At(x, y);
                    score += p == q && p != kNone ? 3 : sort(p) == sort(q) ? 1 : -1;
                }
            }
            if (!at || score > best) {
                best = score;
                at = Point{dx, dy};
            }
        }
    }
    return at.value_or(Point{0, foot});
}

struct Accent {
    unsigned char character;
    char plain;           // the letter it goes on
    unsigned char source; // a letter that has the accent
    char under;           // that letter without it
};
constexpr Accent kAccents[] = {
    {0xcb, 'E', 0xdc, 'U'}, {0x9f, 'Y', 0xdc, 'U'}, {0xff, 'y', 0xfc, 'u'}, {0xdd, 'Y', 0xd3, 'O'}, // Ë Ÿ ÿ Ý
    {0xfd, 'y', 0xf3, 'o'}, {0xc3, 'A', 0xd1, 'N'}, {0xe3, 'a', 0xf1, 'n'}, {0xd5, 'O', 0xd1, 'N'}, // ý Ã ã Õ
    {0xf5, 'o', 0xf1, 'n'}, {0xc8, 'E', 0xc0, 'A'}, {0xcf, 'I', 0xef, 'i'},                         // õ È Ï
};
constexpr Accent kCarons[] = {
    // a circumflex upside down: Š Ž š ž
    {0x8a, 'S', 0xdb, 'U'}, {0x8e, 'Z', 0xdb, 'U'}, {0x9a, 's', 0xfb, 'u'}, {0x9e, 'z', 0xfb, 'u'},
};
// The font's own letters that a circumflex or a tilde is on: where the middle of an accent goes.
constexpr std::pair<char, unsigned char> kMiddles[] = {
    {'A', 0xc2}, {'E', 0xca}, {'I', 0xce}, {'O', 0xd4}, {'U', 0xdb}, {'N', 0xd1},
    {'a', 0xe2}, {'e', 0xea}, {'i', 0xee}, {'o', 0xf4}, {'u', 0xfb}, {'n', 0xf1},
};
// The letters whose accents are above them, for how high the font's own accents go.
struct Above {
    char plain;
    const char *accented;
};
constexpr Above kCapitals[] = {{'A', "\xc0\xc1\xc2\xc4\xc5"}, {'E', "\xc8\xc9\xca"}, {'I', "\xcc\xcd\xce"},
                               {'O', "\xd2\xd3\xd4\xd6"},     {'U', "\xd9\xda\xdb\xdc"}, {'N', "\xd1"}};
constexpr Above kSmall[] = {{'a', "\xe0\xe1\xe2\xe4\xe5"}, {'e', "\xe8\xe9\xea\xeb"}, {'i', "\xec\xed\xee\xef"},
                            {'o', "\xf2\xf3\xf4\xf6"},     {'u', "\xf9\xfa\xfb\xfc"}, {'n', "\xf1"}};
constexpr unsigned char kOthers[] = {
    0xc7, 0xd0, 0xf0, 0xde, 0xfe,                   // Ç Ð ð Þ þ
    0xab, 0xbb, 0x8b, 0x9b,                         // « » ‹ ›
    0x91, 0x92, 0x82, 0x93, 0x94, 0x84,             // ‘ ’ ‚ “ ” „
    0x96, 0x97, 0x85, 0xb7, 0xaa, 0xba,             // – — … · ª º
};

struct Mark {
    Picture picture;
    int gap;         // from its lowest row to the letter's highest
    int middleTwice; // where its middle is in the plain letter's columns, twice
};

class Composer {
public:
    Composer(const Kind &kind, const Own &own) : kind_(kind), own_(own) {}

    std::optional<Made> Make(unsigned char c);
    int Up(unsigned char c);
    // An image that has to be there was not (or had not the shape it should have): what came out is of no use.
    bool Failed() const { return failed_; }

private:
    void Fail() const { failed_ = true; }
    bool Edged() const { return kind_.stroke == Stroke::Edged; }
    // Which of two colors is more the letter's.
    int Rank(uint16_t c) const { return kind_.stroke == Stroke::Dark ? -Light(c) : Light(c); }

    const Picture &Image(unsigned char c) const
    {
        static const Picture kNothing = [] { // one pixel: everything after can go on
            Picture one(1, 1);
            one.pixels[0] = 0xffff;
            return one;
        }();
        const Picture *p = own_(c);
        if (!p || Ink(*p).right == 0) {
            Fail();
            return kNothing;
        }
        return *p;
    }

    Mark AccentOf(unsigned char accented, char plain) const;
    int MiddleTwice(char plain) const;
    int Limit(char plain) const;
    Picture Rim(const Picture &p) const;
    void Over(Picture *out, const Picture &p, int left, int up) const;
    Made SetOn(char plain, const Mark &mark) const;

    int Last(const Picture &p) const;
    std::vector<Point> Neck(const Picture &small, const Picture &c, Point at, const std::vector<Point> &from) const;
    int Bowl(const Picture &p) const;
    Picture Cedilla() const;
    Picture Hung(const Picture &small, const Picture &c, const Picture &big, int dx, int dy) const;

    Picture Eth(bool capital) const;
    Picture Thorn(bool capital) const;

    Picture Nib() const;
    Picture Drawn(const std::vector<Point> &points, int width, int height) const;
    Picture Rows(const Picture &p, int y) const;
    Picture Beside(const std::vector<std::pair<const Picture *, int>> &parts) const;
    Picture Longer(const Picture &p, int width) const;
    Picture Chevron(bool right) const;
    Picture Smaller(char plain) const;
    std::optional<Picture> Sign(unsigned char c) const;

    const Kind &kind_;
    const Own &own_;
    mutable bool failed_ = false;
};

// Everything of the accented letter above the plain letter's first row.
Mark Composer::AccentOf(unsigned char accented, char plain) const
{
    const Picture &p = Image(accented), &base = Image(static_cast<unsigned char>(plain));
    const Point at = Lay(p, base);
    const int top = Ink(base).top + at.y;
    const Picture part = Part(p, Box{0, 0, p.width, std::max(top, 1)});
    const Box box = Ink(part);
    if (box.right == 0) {
        Fail();
        return Mark{Picture(1, 1), 0, 0};
    }
    return Mark{Part(part, box), top - box.bottom, box.left + box.right - 2 * at.x};
}

// Where the middle of an accent on this letter goes, in the letter's columns, twice.
int Composer::MiddleTwice(char plain) const
{
    for (const auto &[letter, accented] : kMiddles) {
        if (letter == plain) {
            return AccentOf(accented, plain).middleTwice;
        }
    }
    const Box box = Ink(Image(static_cast<unsigned char>(plain)));
    return box.left + box.right;
}

// How far above a plain letter's first row the font's own accented letters go.
int Composer::Limit(char plain) const
{
    const bool capital = plain < 'a';
    if (capital && kind_.shortCapitals) {
        return 4;
    }
    int most = -99;
    const auto look = [&](const Above &a) {
        const Picture &base = Image(static_cast<unsigned char>(a.plain));
        for (const char *c = a.accented; *c; ++c) {
            if (const Picture *p = own_(static_cast<unsigned char>(*c))) {
                most = std::max(most, Ink(base).top - Ink(*p).top + p->height - base.height);
            }
        }
    };
    if (capital) {
        std::for_each(std::begin(kCapitals), std::end(kCapitals), look);
    }
    else {
        std::for_each(std::begin(kSmall), std::end(kSmall), look);
    }
    return most;
}

// An accent cut off its letter, or turned, has lost a part of its edge: the edge's color above and below all of its own
// color, on a picture one row taller at both ends (the upper one only when it is used).
Picture Composer::Rim(const Picture &p) const
{
    // The dark color most of O's outermost pixels have: inside is the darker shadow.
    const Picture &o = Image('O');
    const auto there = [&o](int x, int y) { return o.Inside(x, y) && o.At(x, y) != kNone; };
    std::vector<uint16_t> dark;
    for (int y = 0; y < o.height; ++y) {
        for (int x = 0; x < o.width; ++x) {
            if (there(x, y) && Light(o.At(x, y)) <= kEdgeLight &&
                !(there(x - 1, y) && there(x + 1, y) && there(x, y - 1) && there(x, y + 1))) {
                dark.push_back(o.At(x, y));
            }
        }
    }
    uint16_t edge = kNone;
    std::ptrdiff_t most = 0;
    for (const uint16_t c : dark) {
        const std::ptrdiff_t n = std::count(dark.begin(), dark.end(), c);
        if (n > most) {
            most = n;
            edge = c;
        }
    }
    Picture out(p.width, p.height + 2);
    Put(&out, p, 0, 1);
    std::vector<Point> full;
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            if (out.At(x, y) != kNone && Light(out.At(x, y)) > kEdgeLight) {
                full.push_back(Point{x, y});
            }
        }
    }
    for (const Point &at : full) {
        for (const int y : {at.y - 1, at.y + 1}) {
            if (out.Inside(at.x, y) && out.At(at.x, y) == kNone) {
                out.At(at.x, y) = edge;
            }
        }
    }
    return Ink(out).top == 0 ? out : Part(out, Box{0, 1, out.width, out.height});
}

// The letter's color over everything, an edge only where nothing is.
void Composer::Over(Picture *out, const Picture &p, int left, int up) const
{
    for (int y = 0; y < p.height; ++y) {
        for (int x = 0; x < p.width; ++x) {
            const uint16_t c = p.At(x, y);
            if (c == kNone || !out->Inside(x + left, y + up)) {
                continue;
            }
            uint16_t &there = out->At(x + left, y + up);
            if (there == kNone || !Edged() || Light(c) > std::max(kEdgeLight, Light(there))) {
                there = c;
            }
        }
    }
}

// The letter with the accent: the letter's image, taller by what the accent needs.
Made Composer::SetOn(char plain, const Mark &mark) const
{
    const Picture &base = Image(static_cast<unsigned char>(plain));
    const int top = Ink(base).top;
    const int middle = MiddleTwice(plain);
    const Picture m = Edged() ? Rim(mark.picture) : mark.picture;
    const int x = Half(middle - m.width);
    const int gap = Edged() ? mark.gap : std::max(mark.gap, 1); // a free row where the height allows it
    int y = top - gap - m.height + (Edged() ? 1 : 0); // below 0: rows to add
    const int empty = Edged() && Ink(m).top != 0 ? 1 : 0;
    y += std::max(0, top - y - empty - Limit(plain)); // no higher than the font's own
    const int left = std::max(0, -x), up = std::max(0, -y);
    Made out{Picture(std::max(base.width + left, x + left + m.width), base.height + up), up};
    Put(&out.picture, m, x + left, y + up);
    Put(&out.picture, base, left, up);
    if (Edged()) { // the letter's own edge does not cover the accent
        Over(&out.picture, m, x + left, y + up);
    }
    return out;
}

// The row after the letter's last one, without its edge.
int Composer::Last(const Picture &p) const
{
    if (!Edged()) {
        return Ink(p).bottom;
    }
    int last = -1;
    for (int y = 0; y < p.height; ++y) {
        for (int x = 0; x < p.width; ++x) {
            if (p.At(x, y) != kNone && Light(p.At(x, y)) > kEdgeLight) {
                last = y;
            }
        }
    }
    if (last < 0) {
        Fail();
        return Ink(p).bottom;
    }
    return last + 1;
}

// Inside c's own outline the hook goes on up, through the pale row or the shadow under the bowl, to the stroke: the pixels
// there that are nearer to the letter's color than c's own, from the given ones up. at: where c lies in c-cedilla.
std::vector<Point> Composer::Neck(const Picture &small, const Picture &c, Point at, const std::vector<Point> &from) const
{
    std::vector<Point> found, todo = from;
    int top = small.height;
    for (const Point &p : from) {
        top = std::min(top, p.y);
    }
    const auto through = [&](int x, int y) {
        if (y < top - 3 || !small.Inside(x, y) || small.At(x, y) == kNone || !c.Inside(x - at.x, y - at.y)) {
            return false;
        }
        const uint16_t own = c.At(x - at.x, y - at.y);
        return own != kNone && Rank(small.At(x, y)) - Rank(own) > 120;
    };
    while (!todo.empty()) {
        const Point p = todo.back();
        todo.pop_back();
        for (int dx = -1; dx <= 1; ++dx) {
            for (int dy = -1; dy <= 0; ++dy) {
                const Point near{p.x + dx, p.y + dy};
                if (through(near.x, near.y) && std::find(found.begin(), found.end(), near) == found.end()) {
                    found.push_back(near);
                    todo.push_back(near);
                }
            }
        }
    }
    return found;
}

// The row of the stroke at the bottom of c or C, where the hook hangs: in the middle third of the letter, the lowest row that
// is (nearly) as much the letter's color as any in its lower half. The hook goes as far below it in both, whatever pale or
// shadow rows are between.
int Composer::Bowl(const Picture &p) const
{
    const Box box = Ink(p);
    const int third = box.Width() / 3, columns = box.Width() - 2 * third;
    const auto near = [&](int y) {
        int sum = 0;
        for (int x = box.left + third; x < box.right - third; ++x) {
            sum += p.At(x, y) == kNone ? -999 : Rank(p.At(x, y));
        }
        return sum;
    };
    const int from = (box.top + box.bottom) / 2;
    int best = near(from);
    for (int y = from + 1; y < box.bottom; ++y) {
        best = std::max(best, near(y));
    }
    int row = box.bottom - 1;
    while (row > from && near(row) < best - 38 * columns) {
        --row;
    }
    return row;
}

// C with the hook of c-cedilla.
Picture Composer::Cedilla() const
{
    const Picture &small = Image(0xe7), &c = Image('c'), &big = Image('C');
    const Point at = Lay(small, c, true);
    if (!Edged()) {
        return Hung(small, c, big, Ink(small).left - Ink(c).left, at.y); // both start with the same bowl
    }
    const auto own = [&](int x, int y) { return small.At(x, y) != kNone && Light(small.At(x, y)) > kEdgeLight; };
    const int end = Last(c) + at.y; // the row of c's own edge: only what is the letter's color belongs to the hook
    Box hook{small.width, end, 0, Ink(small).bottom};
    for (int y = std::max(0, end); y < small.height; ++y) {
        for (int x = 0; x < small.width; ++x) {
            if (own(x, y)) {
                hook.left = std::min(hook.left, x);
                hook.right = std::max(hook.right, x + 1);
            }
        }
    }
    if (hook.right == 0 || end < 0) {
        Fail();
        return big;
    }
    hook.left = std::max(0, hook.left - 1);
    hook.right = std::min(small.width, hook.right + 1 + 1);
    const Box c_box = Ink(c), b_box = Ink(big);
    const int x = std::max(0, Half(b_box.left + b_box.right + hook.left + hook.right - 2 * at.x - c_box.left - c_box.right -
                                   hook.Width()));
    const int y = end - at.y + Bowl(big) - Bowl(c);
    Picture out(big.width, std::max(big.height, y + hook.Height()));
    Put(&out, big, 0, 0);
    Over(&out, Part(small, hook), x, y);
    std::vector<Point> bright;
    for (int i = hook.left; i < hook.right; ++i) {
        if (own(i, end)) {
            bright.push_back(Point{i, end});
        }
    }
    for (const Point &p : Neck(small, c, at, bright)) {
        const int i = p.x - hook.left + x, j = p.y - end + y;
        const uint16_t color = small.At(p.x, p.y);
        if (out.Inside(i, j) && (out.At(i, j) == kNone || Rank(color) > Rank(out.At(i, j)))) {
            out.At(i, j) = color;
        }
    }
    return out;
}

// The cedilla in a font without edges. The foot of C's right end is lower than its bowl, so what belongs to the cedilla is
// told column by column: all below c's own last pixel there that hangs together with the lowest row.
Picture Composer::Hung(const Picture &small, const Picture &c, const Picture &big, int dx, int dy) const
{
    const auto end = [](const Picture &p, int x) { // the row after a column's last pixel
        for (int y = p.height; x >= 0 && x < p.width && y > 0; --y) {
            if (p.At(x, y - 1) != kNone) {
                return y;
            }
        }
        return 0;
    };
    const int last = Ink(small).bottom - 1;
    const auto free = [&](int x, int y) {
        return y <= last && small.Inside(x, y) && small.At(x, y) != kNone && y >= end(c, x - dx) + dy;
    };
    std::vector<Point> hook, todo;
    for (int x = 0; x < small.width; ++x) {
        if (free(x, last)) {
            hook.push_back(Point{x, last});
        }
    }
    if (hook.empty()) {
        Fail();
        return big;
    }
    todo = hook;
    while (!todo.empty()) {
        const Point p = todo.back();
        todo.pop_back();
        for (int i = -1; i <= 1; ++i) {
            for (int j = -1; j <= 1; ++j) {
                const Point near{p.x + i, p.y + j};
                if (free(near.x, near.y) && std::find(hook.begin(), hook.end(), near) == hook.end()) {
                    hook.push_back(near);
                    todo.push_back(near);
                }
            }
        }
    }
    int top = last;
    for (const Point &p : hook) {
        top = std::min(top, p.y);
    }
    const Box c_box = Ink(c), b_box = Ink(big);
    const int right = Half(b_box.left + b_box.right - c_box.left - c_box.right) - dx;
    const int down = Bowl(big) - Bowl(c) - dy;
    std::vector<Point> neck;
    std::copy_if(hook.begin(), hook.end(), std::back_inserter(neck), [top](const Point &p) { return p.y == top; });
    for (const Point &p : Neck(small, c, Point{dx, dy}, neck)) {
        if (std::find(hook.begin(), hook.end(), p) == hook.end()) {
            hook.push_back(p);
        }
    }
    Picture out(big.width, std::max(big.height, last + down + 1));
    Put(&out, big, 0, 0);
    for (const Point &p : hook) {
        const uint16_t color = small.At(p.x, p.y);
        if (out.Inside(p.x + right, p.y + down)) {
            uint16_t &there = out.At(p.x + right, p.y + down);
            if (there == kNone || Rank(color) > Rank(there)) {
                there = color;
            }
        }
    }
    for (const Point &p : hook) { // a neck longer than C's own shadow is high: c's beside it
        for (const int i : {p.x - 1, p.x + 1}) {
            if (p.y < top && small.Inside(i, p.y) && small.At(i, p.y) != kNone && out.Inside(i + right, p.y + down) &&
                out.At(i + right, p.y + down) == kNone) {
                out.At(i + right, p.y + down) = small.At(i, p.y);
            }
        }
    }
    return out;
}

// D with the hyphen across its stem. An edged font's small one: d, its stem above the bowl leaning to the left, a short bar
// across that.
Picture Composer::Eth(bool capital) const
{
    const Picture &hyphen = Image('-');
    const Picture bar = Part(hyphen, Ink(hyphen));
    if (!capital && Edged()) {
        const Picture &d = Image('d');
        const int bowl = Ink(Image('o')).top + 1; // the first row of o's own color
        Picture out(d.width, d.height);
        for (int y = 0; y < d.height; ++y) {
            Put(&out, Part(d, Box{0, y, d.width, y + 1}), -(std::max(0, bowl - y) * 3 / 4), y);
        }
        const int middle = (Ink(d).top + bowl) / 2;
        int from = out.width, to = -1; // the stem there
        for (int x = 0; x < out.width; ++x) {
            if (out.Inside(x, middle) && out.At(x, middle) != kNone) {
                from = std::min(from, x);
                to = x;
            }
        }
        if (to < 0) {
            Fail();
            return out;
        }
        const int keep = std::min(bar.width, to - from + 1 + 4), half = keep / 2; // two columns out on both sides
        Picture cut(keep, bar.height);
        Put(&cut, Part(bar, Box{0, 0, half, bar.height}), 0, 0);
        Put(&cut, Part(bar, Box{bar.width - (keep - half), 0, bar.width, bar.height}), half, 0);
        Over(&out, cut, std::max(0, (from + to + 1 - keep) / 2), middle - bar.height / 2);
        return out;
    }
    const Picture &base = Image(capital ? 'D' : 'd');
    const Box box = Ink(base);
    const int left = std::max(1, bar.width / 3);
    Picture out(base.width + left, base.height);
    Put(&out, base, left, 0);
    Put(&out, bar, 0, (box.top + box.bottom) / 2 - bar.height / 2);
    return out;
}

// The stem of I behind the bowl of P, the bowl moved down; an edged font's: p with the top of b.
Picture Composer::Thorn(bool capital) const
{
    if (!capital && Edged()) {
        const Picture &b = Image('b'), &p = Image('p');
        Picture out(std::max(b.width, p.width), std::max(b.height, p.height));
        Put(&out, p, 0, 0);
        Put(&out, Part(b, Box{0, 0, b.width, Ink(p).top + 1}), 0, 0);
        return out;
    }
    const Picture &p = Image(capital ? 'P' : 'p'), &i = Image(capital ? 'I' : 'i');
    const Box box = Ink(p), stem = Ink(i);
    const int down = std::max(2, (box.Height() + 1) / 4);
    Picture out(p.width, p.height);
    Put(&out, Part(p, Box{0, 0, p.width, p.height - down}), 0, down);
    Put(&out, Part(i, Box{stem.left, 0, stem.right, i.height}), box.left, 0);
    return out;
}

// The pen strokes are drawn with: the full stop; in a font with a shadow a row of I, which is its two colors side by side.
Picture Composer::Nib() const
{
    if (Edged()) {
        const Picture &dot = Image('.');
        return Part(dot, Ink(dot));
    }
    const Picture &i = Image('I');
    const Box box = Ink(i);
    const int y = (box.top + box.bottom) / 2;
    return Part(i, Box{box.left, y, box.right, y + 1});
}

Picture Composer::Drawn(const std::vector<Point> &points, int width, int height) const
{
    const Picture nib = Nib();
    Picture out(width + nib.width - 1, height + nib.height - 1);
    for (const Point &p : points) {
        for (int y = 0; y < nib.height; ++y) {
            for (int x = 0; x < nib.width; ++x) {
                const uint16_t c = nib.At(x, y);
                uint16_t &there = out.At(p.x + x, p.y + y);
                if (c != kNone && (there == kNone || Rank(c) > Rank(there))) {
                    there = c;
                }
            }
        }
    }
    return out;
}

// The picture moved so that its first pixels are on row y.
Picture Composer::Rows(const Picture &p, int y) const
{
    const Box box = Ink(p);
    y = std::max(0, y);
    Picture out(p.width, y + box.Height());
    Put(&out, Part(p, Box{0, box.top, p.width, box.bottom}), 0, y);
    return out;
}

// Side by side on the rows they have; the number: columns after each.
Picture Composer::Beside(const std::vector<std::pair<const Picture *, int>> &parts) const
{
    int width = 0, height = 0;
    for (const auto &[p, gap] : parts) {
        width += p->width + gap;
        height = std::max(height, p->height);
    }
    Picture out(width, height);
    int x = 0;
    for (const auto &[p, gap] : parts) {
        Put(&out, *p, x, 0);
        x += p->width + gap;
    }
    return out;
}

// A dash as long as asked: its middle column repeated.
Picture Composer::Longer(const Picture &p, int width) const
{
    const Box box = Ink(p);
    const int half = (box.left + box.right) / 2, more = std::max(0, width - p.width);
    Picture out(p.width + more, p.height);
    Put(&out, Part(p, Box{0, 0, half, p.height}), 0, 0);
    const Picture column = Part(p, Box{half, 0, half + 1, p.height});
    for (int k = 0; k < more; ++k) {
        Put(&out, column, half + k, 0);
    }
    Put(&out, Part(p, Box{half, 0, p.width, p.height}), half + more, 0);
    return out;
}

// One guillemet, in the middle of x.
Picture Composer::Chevron(bool right) const
{
    const Box x_box = Ink(Image('x'));
    const int nib = Nib().height;
    const int arm = std::max(2, (x_box.Height() - nib + 1) / (Edged() ? 2 : 3));
    std::vector<Point> points;
    for (int k = 0; k <= arm; ++k) {
        for (const int y : {arm - k, arm + k}) {
            points.push_back(Point{right ? arm - k : k, y});
        }
    }
    const Picture p = Drawn(points, arm + 1, 2 * arm + 1);
    const int top = std::max(0, (x_box.top + x_box.bottom - p.height) / 2);
    Picture out(p.width, top + p.height);
    Put(&out, p, 0, top);
    return out;
}

// A letter at about five eighths, high: every pixel the mean of what it covers, there when half of that is. For the edged
// fonts, whose letters have mixed colors at their sides anyway.
Picture Composer::Smaller(char plain) const
{
    const Picture &whole = Image(static_cast<unsigned char>(plain));
    const Picture p = Part(whole, Ink(whole));
    const int width = std::max(4, (p.width * 5 + 4) / 8), height = std::max(5, (p.height * 5 + 4) / 8);
    const int top = Ink(Image('A')).top;
    Picture out(width, top + height);
    const auto shared = [](int a, int aSize, int b, int bSize) { // how much of a's and b's stretches is the same
        return std::max(0, std::min((a + 1) * aSize, (b + 1) * bSize) - std::max(a * aSize, b * bSize));
    };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            int all = 0, red = 0, green = 0, blue = 0;
            for (int j = 0; j < p.height; ++j) {
                for (int i = 0; i < p.width; ++i) {
                    const uint16_t c = p.At(i, j);
                    const int part = c == kNone ? 0 : shared(x, p.width, i, width) * shared(y, p.height, j, height);
                    all += part;
                    red += part * (c >> 11);
                    green += part * ((c >> 6) & 31);
                    blue += part * (c & 31);
                }
            }
            if (all > 0 && 2 * all >= p.width * p.height) {
                const auto mean = [all](int sum) { return (2 * sum + all) / (2 * all); };
                const int g = mean(green);
                out.At(x, top + y) = static_cast<uint16_t>(mean(red) << 11 | (g << 1 | g >> 4) << 5 | mean(blue));
            }
        }
    }
    return out;
}

std::optional<Picture> Composer::Sign(unsigned char c) const
{
    const int gap = Edged() ? 0 : 1;
    const Picture &comma = Image(','), &dot = Image('.');
    const int top = Ink(Image('\'')).top;
    uint16_t color = kNone;
    int apart = 1; // in a font of one color no shadow parts the two marks of a quotation mark
    for (const uint16_t pixel : comma.pixels) {
        if (pixel != kNone) {
            apart = color != kNone && pixel != color ? 0 : apart;
            color = pixel;
        }
    }
    switch (c) {
    case 0x8b: // ‹
    case 0x9b: // ›
    {
        const Picture one = Chevron(c == 0x9b);
        return Beside({{&one, 1}});
    }
    case 0xab: // «
    case 0xbb: // »
    {
        const Picture one = Chevron(c == 0xbb);
        return Beside({{&one, Edged() ? -1 : 1}, {&one, 1}});
    }
    case 0x82: return comma; // ‚
    case 0x84: return Beside({{&comma, apart}, {&comma, 0}}); // „
    case 0x92: return Rows(comma, top); // ’
    case 0x91: return Rows(Turned(comma, true), top); // ‘
    case 0x94: // ”
    case 0x93: // “
    {
        const Picture one = Rows(c == 0x94 ? comma : Turned(comma, true), top);
        return Beside({{&one, apart}, {&one, 0}});
    }
    case 0x85: return Beside({{&dot, gap}, {&dot, gap}, {&dot, 0}}); // …
    case 0xb7: // ·
    {
        const Box x = Ink(Image('x'));
        return Rows(dot, (x.top + x.bottom - Ink(dot).Height()) / 2);
    }
    case 0x96: return Longer(Image('-'), Image('n').width); // –
    case 0x97: return Longer(Image('-'), Image('M').width + 2); // —
    case 0xaa: // ª
    case 0xba: // º
    {
        if (Edged()) {
            return Smaller(c == 0xaa ? 'a' : 'o');
        }
        constexpr const char *kA[] = {".##.", "...#", ".###", "#..#", ".###"};
        constexpr const char *kO[] = {".##.", "#..#", "#..#", "#..#", ".##."};
        const char *const *shape = c == 0xaa ? kA : kO;
        std::vector<Point> points;
        for (int y = 0; y < 5; ++y) {
            for (int x = 0; x < 4; ++x) {
                if (shape[y][x] == '#') {
                    points.push_back(Point{x, y});
                }
            }
        }
        return Rows(Drawn(points, 4, 5), Ink(Image('A')).top);
    }
    default: return std::nullopt;
    }
}

std::optional<Made> Composer::Make(unsigned char c)
{
    for (const Accent &a : kAccents) {
        if (a.character == c) {
            // An edged font's small i has a dot itself: its two dots come from e.
            const bool fromE = c == 0xcf && Edged();
            return SetOn(a.plain, AccentOf(fromE ? 0xeb : a.source, fromE ? 'e' : a.under));
        }
    }
    for (const Accent &a : kCarons) {
        if (a.character == c) {
            Mark mark = AccentOf(a.source, a.under);
            mark.picture = Turned(mark.picture, false);
            return SetOn(a.plain, mark);
        }
    }
    switch (c) {
    case 0xc7: return Made{Cedilla(), 0};
    case 0xd0:
    case 0xf0: return Made{Eth(c == 0xd0), 0};
    case 0xde:
    case 0xfe: return Made{Thorn(c == 0xde), 0};
    default: break;
    }
    if (std::optional<Picture> p = Sign(c)) {
        return Made{std::move(*p), 0};
    }
    return std::nullopt;
}

int Composer::Up(unsigned char c)
{
    if (c == 0xdf) { // no letter is the same: its foot on b's
        return Ink(Image(c)).bottom - Ink(Image('b')).bottom;
    }
    return Lay(Image(c), Image(c == 0xe7 ? 'c' : c == 0xf8 ? 'o' : 'O'), true, 7).y;
}

} // namespace

bool Known(unsigned char c)
{
    const auto is = [c](const Accent &a) { return a.character == c; };
    return std::any_of(std::begin(kAccents), std::end(kAccents), is) ||
           std::any_of(std::begin(kCarons), std::end(kCarons), is) ||
           std::find(std::begin(kOthers), std::end(kOthers), c) != std::end(kOthers);
}

bool Make(unsigned char c, const Kind &kind, const Own &own, Made *out)
{
    if (!Known(c)) {
        return false;
    }
    Composer composer(kind, own);
    std::optional<Made> made = composer.Make(c);
    if (composer.Failed() || !made || Ink(made->picture).right == 0) {
        return false;
    }
    *out = std::move(*made);
    return true;
}

bool OwnUp(unsigned char c, const Kind &kind, const Own &own, int *up)
{
    if (c != 0xe7 && c != 0xf8 && c != 0xd8 && c != 0xdf) {
        return false;
    }
    Composer composer(kind, own);
    const int rows = composer.Up(c);
    if (composer.Failed()) {
        return false;
    }
    *up = rows;
    return true;
}

} // namespace core::lang::made_letters
