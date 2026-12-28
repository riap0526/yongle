// See text.h.
#include "core/lang/cjk/text.h"

#include "core/lang/cjk/utf8.h"

#include <algorithm>
#include <cstring>

namespace core::lang::cjk {
namespace {

constexpr char32_t kIdeographicSpace = 0x3000;
constexpr char32_t kNoBreakSpace = 0xA0;
constexpr char32_t kEllipsis = 0x2026;

template <size_t N> bool In(const char32_t (&list)[N], char32_t c)
{
    return std::find(std::begin(list), std::end(list), c) != std::end(list);
}

// Chinese, Japanese and Korean characters and their full-width signs: a line may break on either side.
bool Wide(char32_t c)
{
    return (c >= 0x1100 && c <= 0x11FF) || (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xA960 && c <= 0xA97F) ||
           (c >= 0xAC00 && c <= 0xD7FF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFE30 && c <= 0xFE4F) ||
           (c >= 0xFF00 && c <= 0xFFEF) || (c >= 0x20000 && c <= 0x3FFFF);
}

// Signs that do not start a line.
bool Closing(char32_t c)
{
    static constexpr char32_t kFull[] = {
        0xFF0C, 0x3002, 0x3001, 0xFF01, 0xFF1F, 0xFF1A, 0xFF1B, 0xFF0E, 0x30FB, // , . , ! ? : ; . middle dot
        0xFF09, 0x300D, 0x300F, 0x300B, 0x3009, 0x3011, 0x3015, 0xFF3D, 0xFF5D, // closing brackets
        0x201D, 0x2019, 0x2025, 0x2026, 0x22EF, 0x2014, 0x00B7, 0xFF05, 0xFF5E, 0x301C, // quotes, dots, dash, percent, ~
        0x3005, 0x30FC, 0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3063, 0x3083, 0x3085, 0x3087, 0x308E,
        0x30A1, 0x30A3, 0x30A5, 0x30A7, 0x30A9, 0x30C3, 0x30E3, 0x30E5, 0x30E7, 0x30EE, 0x30F5, 0x30F6, // small kana
    };
    static constexpr char32_t kHalf[] = {',', '.', '!', '?', ':', ';', ')', ']', '}', '%'};
    return c < 0x80 ? In(kHalf, c) : In(kFull, c);
}

// Signs that do not end a line.
bool Opening(char32_t c)
{
    static constexpr char32_t kSigns[] = {0xFF08, 0x300C, 0x300E, 0x300A, 0x3008, 0x3010, 0x3014,
                                          0xFF3B, 0xFF5B, 0x201C, 0x2018, '(',    '[',    '{'};
    return In(kSigns, c);
}

// A sentence's signs end a link: its text is up to a blank, the next code or one of these. Emperor's texts have the byte
// 0x0E where a link ends and the sentence goes on.
bool EndsLink(char32_t c)
{
    static constexpr char32_t kSigns[] = {' ', 0x0E, kIdeographicSpace, 0xFF0C, 0x3002, 0x3001, 0xFF1B, 0xFF1A, 0xFF01, 0xFF1F};
    return In(kSigns, c);
}

// Characters without a width or a picture (joiners, marks of the byte order, variation selectors).
bool Invisible(char32_t c)
{
    return (c >= 0x200B && c <= 0x200F) || c == 0x2060 || c == 0xFEFF || (c >= 0xFE00 && c <= 0xFE0F) ||
           (c >= 0xE0100 && c <= 0xE01EF);
}

bool Digit(char c)
{
    return c >= '0' && c <= '9';
}

// U+00C0 .. U+00FF without their accents; "": no letter.
constexpr const char *kPlain[64] = {
    "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I", "D", "N", "O", "O", "O", "O",
    "O", "",  "O", "U", "U", "U", "U", "Y", "TH", "ss", "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e",
    "i", "i", "i", "i", "d", "n", "o", "o", "o", "o", "o", "",  "o", "u", "u", "u", "u", "y", "th", "y",
};

const char *PlainOf(char32_t c)
{
    if (c >= 0xC0 && c <= 0xFF) {
        return kPlain[c - 0xC0];
    }
    switch (c) {
    case 0x0152: return "OE";
    case 0x0153: return "oe";
    case 0x0160: return "S";
    case 0x0161: return "s";
    case 0x0178: return "Y";
    case 0x017D: return "Z";
    case 0x017E: return "z";
    default: return "";
    }
}

int SpaceWidth(Face *face)
{
    return face->Has(' ') ? face->Advance(' ') : face->GetLook().px / 2;
}

} // namespace

std::string WithPlainLetters(std::string_view text, const Face &face)
{
    std::string out;
    out.reserve(text.size());
    for (size_t at = 0; at < text.size();) {
        const Decoded d = Decode(text, at);
        const char *plain = d.character >= 0xC0 && d.character <= 0x17E ? PlainOf(d.character) : "";
        if (*plain && !face.Has(d.character)) {
            out += plain;
        }
        else {
            out.append(text, at, static_cast<size_t>(d.bytes));
        }
        at += static_cast<size_t>(d.bytes);
    }
    return out;
}

bool MayBreak(char32_t before, char32_t after)
{
    if (before == ' ') {
        return !(after >= 0x80 && Closing(after));
    }
    if (after == ' ' || Closing(after) || Opening(before) || before == kNoBreakSpace || after == kNoBreakSpace) {
        return false;
    }
    // The curly quotes are not Wide (English has them too), but one sentence's end and the next one's start may part.
    const bool betweenSigns = before >= 0x80 && after >= 0x80 && Closing(before) && Opening(after);
    return Wide(before) || Wide(after) || betweenSigns;
}

bool Walk::Next(Item *item)
{
    if (at_ >= text_.size()) {
        return false;
    }
    const Decoded d = Decode(text_, at_);
    const char32_t c = d.character;
    Item i{Item::Ink, c, at_, d.bytes, x_, x_, kNoLink, 0};
    int width = 0;
    if (c == '@' && format_.codes == Codes::Rich) {
        const char next = at_ + 1 < text_.size() ? text_[at_ + 1] : '\0';
        const bool mark = next && std::strchr(format_.marks, next);
        size_t end = at_ + 1 + (next == 'P' || next == 'L' || next == 'G' || mark ? 1 : 0);
        if (mark) {
            i.character = static_cast<char32_t>(next);
        }
        const bool numbered = next == 'G' || Digit(next);
        while (numbered && end < text_.size() && Digit(text_[end])) {
            i.number = std::min(i.number * 10 + (text_[end++] - '0'), 99999999);
        }
        i.bytes = static_cast<int>(end - at_);
        i.type = next == 'P' ? Item::Paragraph : next == 'L' ? Item::NewLine : next == 'G' ? Item::Picture : Item::Code;
        const int link = Digit(next) ? i.number : kNoLink;
        // English has a blank before a link. Between two Chinese characters there is none, so leave a little room.
        if (link != kNoLink && link != link_ && afterInk_ && end < text_.size() && Wide(Decode(text_, end).character)) {
            width = format_.face->GetLook().px / 4;
        }
        link_ = link;
    }
    else {
        if (EndsLink(c)) {
            link_ = kNoLink;
        }
        i.link = link_;
        const bool plain = format_.codes == Codes::Plain;
        if (c == '\n') {
            i.type = Item::NewLine;
        }
        else if (c == ' ' || c == kNoBreakSpace || c == '\t' || (plain && (c == '_' || c == '#'))) {
            i.type = Item::Blank;
            width = SpaceWidth(format_.face);
        }
        else if (plain && c == '@') {
            i.type = Item::Blank;
            width = format_.atWidth;
        }
        else if (plain && c == '$') {
            i.type = Item::Break;
        }
        else if (c == kIdeographicSpace) {
            i.type = Item::Blank;
            width = format_.face->GetLook().px;
        }
        else if (c < 0x20 || c == 0x7F || c == kCutOff || Invisible(c)) {
            i.type = Item::Code;
        }
        else {
            width = format_.Advance(c);
        }
    }
    if (i.type == Item::Ink) {
        afterInk_ = true;
    }
    else if (i.type != Item::Code) {
        afterInk_ = false;
    }
    x_ += width;
    i.end = x_;
    at_ += i.bytes;
    *item = i;
    return true;
}

int Measure(std::string_view text, const Format &format, int link)
{
    Walk walk(text, format, 0, link);
    Item i;
    int width = 0;
    while (walk.Next(&i)) {
        width = i.end;
    }
    return width ? width + format.tail : 0;
}

namespace {

// NextLine; split: the line ends inside a piece that may not be broken, because it is wider than the line.
Line LineFrom(std::string_view text, size_t at, int room, int indent, const Format &format, int link, bool *split)
{
    *split = false;
    if (format.codes == Codes::Rich) { // the games take the blanks at a line's start away there
        while (at < text.size() && text[at] == ' ') {
            ++at;
            link = kNoLink;
        }
    }
    Line line{at, at, text.size(), 0, link, kNoLink, Stop::End, 0};
    Walk walk(text.substr(at), format, indent, link);
    const auto finish = [&](size_t end, int x, size_t next, int linkAtNext, Stop stop) {
        line.end = end;
        line.width = x > indent ? x - indent + format.tail : 0;
        line.next = next;
        line.linkAtNext = linkAtNext;
        line.stop = stop;
    };
    // The last place the line may break at: what is drawn up to it, and what the next line starts with.
    bool canBreak = false, atBlanks = false; // atBlanks: only after the blanks the line starts with
    size_t breakEnd = 0, breakNext = 0;
    int breakX = 0, breakLink = kNoLink;

    bool any = false;       // something but blanks is on the line
    size_t end = at;        // after the last of it
    int x = indent;
    char32_t before = 0;
    int linkBefore = kNoLink;
    size_t codes = 0;       // the codes right before the next character go with it to the next line
    bool haveCodes = false;
    Item i;
    while (walk.Next(&i)) {
        const size_t start = at + i.at;
        switch (i.type) {
        case Item::NewLine:
            finish(end, x, start + i.bytes, kNoLink, Stop::NewLine);
            return line;
        case Item::Paragraph:
            finish(end, x, start + i.bytes, kNoLink, Stop::Paragraph);
            return line;
        case Item::Picture:
            finish(end, x, start + i.bytes, kNoLink, Stop::Picture);
            line.picture = i.number;
            if (line.next < text.size() && text[line.next] == '\t') { // the game takes one character after the number away
                ++line.next;
            }
            return line;
        case Item::Break:
            if (any) {
                canBreak = true;
                breakEnd = end;
                breakX = x;
                breakNext = start + i.bytes;
                breakLink = i.link;
                atBlanks = false;
            }
            haveCodes = false;
            before = 0;
            continue;
        case Item::Code:
            if (!haveCodes) {
                haveCodes = true;
                codes = start;
            }
            continue;
        case Item::Blank:
            if (i.character == ' ' || i.character == '\t') {
                before = ' ';
                haveCodes = false;
                continue;
            }
            break;
        case Item::Ink:
            break;
        }
        const size_t from = haveCodes ? codes : start;
        const bool insideLink = i.link != kNoLink && i.link == linkBefore && before != ' ';
        if (any && !insideLink && before && MayBreak(before, i.character)) {
            canBreak = true;
            breakEnd = end;
            breakX = x;
            breakNext = from;
            breakLink = i.link; // codes before it that say so again change nothing
            atBlanks = false;
        }
        else if (!any && from > at) {
            canBreak = atBlanks = true;
            breakEnd = at;
            breakX = indent;
            breakNext = from;
            breakLink = i.link;
        }
        const bool full = i.end + format.tail > room;
        if (full && canBreak && atBlanks) { // only when that keeps the first word whole
            bool splitThere;
            LineFrom(text, breakNext, room, 0, format, breakLink, &splitThere);
            canBreak = atBlanks = !splitThere;
        }
        if (full && (any || canBreak)) {
            if (canBreak) {
                finish(breakEnd, breakX, breakNext, breakLink, Stop::Full);
            }
            else { // one piece wider than the line
                finish(end, x, from, i.link, Stop::Full);
                *split = true;
            }
            return line;
        }
        any = true;
        end = start + i.bytes;
        x = i.end;
        before = i.character;
        linkBefore = i.link;
        haveCodes = false;
    }
    finish(end, x, text.size(), kNoLink, Stop::End);
    return line;
}

} // namespace

Line NextLine(std::string_view text, size_t at, int room, int indent, const Format &format, int link)
{
    bool split;
    return LineFrom(text, at, room, indent, format, link, &split);
}

std::vector<LinkSpan> Links(std::string_view line, const Format &format, int link)
{
    std::vector<LinkSpan> out;
    Walk walk(line, format, 0, link);
    Item i;
    bool open = false;
    while (walk.Next(&i)) {
        if (i.type == Item::Code) {
            continue;
        }
        if (i.link == kNoLink) {
            open = false;
        }
        else if (open && out.back().number == i.link) {
            out.back().end = i.end;
        }
        else {
            out.push_back({i.link, i.x, i.end});
            open = true;
        }
    }
    return out;
}

std::string Shorten(std::string_view text, int room, const Format &format)
{
    if (Measure(text, format) <= room) {
        return std::string(text);
    }
    const bool one = format.face->Has(kEllipsis);
    const char *dots = one ? "\xE2\x80\xA6" : "...";
    const int dotsWidth = (one ? format.face->Advance(kEllipsis) : 3 * format.Advance('.')) + format.tail;
    if (dotsWidth > room) {
        return {};
    }
    Walk walk(text, format);
    Item i;
    size_t end = 0;
    while (walk.Next(&i) && i.end + dotsWidth <= room) {
        if (i.type == Item::Ink) {
            end = i.at + i.bytes;
        }
    }
    return std::string(text.substr(0, end)) + dots;
}

} // namespace core::lang::cjk
