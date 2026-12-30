// Offline test of games/emperor/text_layout on your own Emperor.exe 1.0.1.0 (--exe <path>; nothing of it is started): its
// image lies at its own address in this program. No game, no DLL.
//
// What is checked: every row is the known instruction; for a language with fonts of its own the numbers are ours, in any
// other the image is the game's byte for byte but for the titles of messages, which the game's own code puts in the middle
// of their window; a changed instruction takes only its window out; no row lies in a place
// that the larger tables change; every call of the side panel's functions goes through ours, with the panel's letters
// as long as the function runs; every date is one text in the language's order where its month was to be, and in the
// game's order without the language's font or after an error.
#include "games/emperor/text_layout.h"

#include "core/lang/convert.h"
#include "core/options/save_host.h"
#include "core/diag/guard.h"
#include "core/lang/font_text.h"
#include "core/log.h"
#include "games/emperor/larger_tables.h"
#include "games/emperor/relocation.h"
#include "games/emperor/test_exe_image.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

// Linked for the list of the fields that move (games/emperor/relocation), never called.
namespace core::output {
void SetNoticeFromFirstFrame(const char *, unsigned) {}
} // namespace core::output
namespace core::relocate {
Mode Requested(Mode unset) { return unset; }
bool Larger(Mode) { return false; }
bool Run(const Plan &, Mode, bool, bool) { return false; }
void LogLimits(const Limits &, const Limits &, bool, const char *) {}
} // namespace core::relocate
namespace emperor::larger_tables {
bool SitesMatch() { return false; }
bool Attach(bool, bool) { return false; }
Lengths Most(bool)
{
    return {};
}
} // namespace emperor::larger_tables
namespace emperor::save_svx {
bool SitesMatch() { return false; }
bool Wanted() { return false; }
bool Attach(bool, bool) { return false; }
} // namespace emperor::save_svx
namespace core::lang::font_text {
const char *WhyNot() { return nullptr; }
int g_side = 0;
OnSide::OnSide() { ++g_side; }
OnSide::~OnSide() { --g_side; }
bool g_works = true;
bool Works() { return g_works; }
bool g_ours = false;
bool Ours(const char *) { return g_ours; }
} // namespace core::lang::font_text
namespace core::lang {
std::string FromGameFile(std::string_view text) { return std::string(text); }
} // namespace core::lang
namespace core::options::save_host {
// As a translation may have it: the era, the year, the month; after the era the month in the middle.
std::string DateText(const std::string &month, int year, const std::string &before, const std::string &after)
{
    return year < 0 ? before + " " + std::to_string(-year) + " Y " + month : after + " " + month + " " + std::to_string(year) + " Y";
}
} // namespace core::options::save_host
namespace core::lang::cjk {
bool g_fonts = false;
bool LanguageHasFonts() { return g_fonts; }
} // namespace core::lang::cjk

namespace {

namespace tl = emperor::text_layout;
using core::layout::Row;
using core::layout::Window;

using namespace exe_image;

int g_failures = 0;
void Check(bool ok, const char *what)
{
    if (!ok) {
        ++g_failures;
    }
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

std::vector<BYTE> Image()
{
    return std::vector<BYTE>(reinterpret_cast<BYTE *>(kText), reinterpret_cast<BYTE *>(kFileEnd));
}

// ---- the rows ----

int g_windowCount = 0;
const Window *g_windows = nullptr;
int g_ofAllCount = 0;
const Window *g_ofAll = nullptr; // what every language gets
std::vector<Window> g_every;     // both

// The image as it is now, but with the game's own numbers in the rows that every language gets.
std::vector<BYTE> WithoutOfAll(const std::vector<BYTE> &game)
{
    std::vector<BYTE> image = Image();
    for (int v = 0; v < g_ofAllCount; ++v) {
        for (int k = 0; k < g_ofAll[v].count; ++k) {
            const Row &o = g_ofAll[v].rows[k];
            for (DWORD a = o.address + o.size - o.width; a < o.address + o.size; ++a) {
                image[a - kText] = game[a - kText];
            }
        }
    }
    return image;
}

void AllRows()
{
    const std::vector<BYTE> game = Image();
    const auto &t = tl::TheTable();
    const Row *wrong = t.Wrong();
    if (wrong) {
        std::printf("  0x%lx\n", static_cast<unsigned long>(wrong->address));
    }
    bool apart = !wrong && !tl::TableOfAll().Wrong();
    for (int w = 0; w < g_windowCount; ++w) {
        for (int i = 0; i < g_windows[w].count; ++i) {
            for (int v = 0; v < g_ofAllCount; ++v) {
                for (int k = 0; k < g_ofAll[v].count; ++k) {
                    const Row &r = g_windows[w].rows[i], &o = g_ofAll[v].rows[k];
                    apart = apart && (r.address >= o.address + o.size || o.address >= r.address + r.size);
                }
            }
        }
    }
    Check(apart, "no two rows share a byte");
    tl::Apply();
    const std::vector<BYTE> plain = Image();
    Check(WithoutOfAll(game) == game && plain != game && t.RowsChanged() == 0 && tl::TableOfAll().RowsChanged() == 3,
          "a language without fonts of its own: the game's bytes but for the titles of messages");

    core::lang::cjk::g_fonts = true;
    tl::Apply();
    bool all = true;
    int rows = 0;
    for (int w = 0; w < g_windowCount; ++w) {
        rows += g_windows[w].count;
        if (!t.Written(w)) {
            std::printf("  not written: %s\n", g_windows[w].name);
            all = false;
        }
    }
    Check(all, "every window's instructions are the known ones: all written");
    Check(t.RowsChanged() == rows, "every row changes something");
    const std::vector<BYTE> ours = Image();
    tl::Apply();
    Check(Image() == ours, "again: the same");
    int outside = 0;
    for (size_t i = 0; i < game.size(); ++i) {
        if (ours[i] == game[i]) {
            continue;
        }
        const DWORD a = kText + static_cast<DWORD>(i);
        bool named = false;
        for (const Window &w : g_every) {
            for (int k = 0; k < w.count && !named; ++k) {
                const Row &r = w.rows[k];
                named = a >= r.address + r.size - r.width && a < r.address + r.size;
            }
        }
        outside += !named;
    }
    Check(outside == 0, "only the rows' numbers changed");
    core::lang::cjk::g_fonts = false;
    tl::Apply();
    Check(Image() == plain && t.RowsChanged() == 0, "back in English: as before, byte for byte");
}

void EachWindowAlone()
{
    bool only = true;
    int rows = 0;
    for (int w = 0; w < g_windowCount; ++w) {
        for (int i = 0; i < g_windows[w].count; ++i, ++rows) {
            for (int k = 0; k < g_windows[w].rows[i].size; ++k) {
                BYTE &b = G<BYTE>(g_windows[w].rows[i].address + k);
                b ^= 1;
                tl::ApplyForTest(true);
                for (int v = 0; v < g_windowCount; ++v) {
                    only = only && tl::TheTable().Written(v) == (v != w);
                }
                tl::ApplyForTest(false);
                b ^= 1;
            }
        }
    }
    std::printf("  %d rows in %d windows\n", rows, g_windowCount);
    Check(only, "an instruction that is not the known one: only its window stays the game's");
    // What every language gets is written already: only the byte before its number can be another here.
    bool all = tl::TableOfAll().Written(0);
    for (int i = 0; i < g_ofAll[0].count; ++i) {
        BYTE &b = G<BYTE>(g_ofAll[0].rows[i].address);
        b ^= 1;
        for (const bool on : {true, false}) {
            tl::ApplyForTest(on);
            all = all && !tl::TableOfAll().Written(0) && tl::TableOfAll().RowsChanged() == 0 && tl::TheTable().Written(0) == on;
        }
        b ^= 1;
        tl::ApplyForTest(false);
        all = all && tl::TableOfAll().Written(0) && tl::TableOfAll().RowsChanged() == g_ofAll[0].count;
    }
    Check(all, "the same for the titles, which every language gets");
}

void Elsewhere()
{
    const auto &p = emperor::relocation::Plan();
    int shared = 0;
    for (const Window &w : g_every) {
        for (int i = 0; i < w.count; ++i) {
            const Row &r = w.rows[i];
            for (int f = 0; f < p.fieldCount; ++f) {
                shared += p.fields[f].address < r.address + r.size && r.address < p.fields[f].address + 4;
            }
        }
    }
    Check(p.fieldCount > 0 && shared == 0, "no row lies on a field of the tables that move");
}

// The administration panel's sentences (push width, then add edx, x): twelve letters of 12 px, inside the panel's frame.
void Administration()
{
    constexpr DWORD kPush[] = {0x409a0f, 0x409a79, 0x409aee};
    constexpr int kX = 0x46, kInside = 217;
    const auto inside = [&] {
        int n = 0;
        for (const DWORD a : kPush) {
            const int width = *reinterpret_cast<const int *>(a + 1);
            n += width >= 12 * 12 && kX + width <= kInside;
        }
        return n;
    };
    Check(inside() == 0, "the administration panel: the game's sentences may be wider than its frame");
    core::lang::cjk::g_fonts = true;
    tl::Apply();
    Check(inside() == 3, "... in a language with fonts of its own: inside it");
    // The two sums: the width and x of each (add edx or ecx, x).
    constexpr DWORD kSums[][2] = {{0x409b75, 0x409b7a}, {0x409be7, 0x409bf0}};
    int sums = 0;
    for (const auto &s : kSums) {
        const int width = *reinterpret_cast<const int *>(s[0] + 1), x = *reinterpret_cast<const signed char *>(s[1] + 2);
        sums += width >= 12 * 12 && x == kX && x + width <= kInside;
    }
    Check(sums == 2, "... the two sums below them too, at the same place");
    core::lang::cjk::g_fonts = false;
    tl::Apply();
}

// The box of a question, and the button of the list of messages with its text.
void Buttons()
{
    const auto box = [] { return static_cast<int>(*reinterpret_cast<const signed char *>(0x5bfa92)); };
    const auto off = [] { // how far the text's middle is from the button's
        const auto *rect = reinterpret_cast<const short *>(0x857ed8);
        const int base = *reinterpret_cast<const int *>(0x549840), width = *reinterpret_cast<const int *>(0x54964e);
        return *reinterpret_cast<const int *>(0x549670) + width / 2 - (base + (rect[0] + rect[2]) / 2);
    };
    Check(box() == 20 && off() == -10, "the game's: a question 20 wider than its text, a text 10 left of its button's middle");
    core::lang::cjk::g_fonts = true;
    tl::Apply();
    Check(box() == 36, "in a language with fonts of its own: a question has room for its buttons");
    Check(off() == 0, "... the text is in the middle of its button");
    core::lang::cjk::g_fonts = false;
    tl::Apply();
    Check(box() == 20 && off() == -10, "... and in English again: the game's");
}

// ---- the titles of the messages ----
//
// The game's own functions measure, place and draw here; ours are only what reads an image and what draws one.

constexpr int kTitleFont = 0x1e1c;
constexpr DWORD kPen = 0x10c73d8, kMeasure = 0x527a80, kCenter = 0x5282a0, kDraw = 0x528430;
struct Letter {
    int image, x, y;
};
std::vector<Letter> g_letters;
int g_titleFaults = 0;
BYTE g_entry[0x40];

int __fastcall ImageOf(void *, int, int group)
{
    return group;
}
BYTE *__fastcall EntryOf(void *, int, int image)
{
    if (g_titleFaults > 0) {
        --g_titleFaults;
        *reinterpret_cast<volatile int *>(4) = 0;
    }
    const int letter = image + 1 - kTitleFont;
    *reinterpret_cast<short *>(g_entry + 0x14) = static_cast<short>(6 + letter * 5 % 13);
    *reinterpret_cast<short *>(g_entry + 0x16) = 20;
    return g_entry;
}
int __cdecl DrawLetter(int image, int x, int y, int, int, int)
{
    g_letters.push_back({image, x, y + 3}); // text_draw takes 3 off (0x5287f0)
    return 0;
}
int __fastcall NoLinks(void *)
{
    return 0;
}

struct DrawnTitle {
    int first, wide; // where the first letter is, how far the letters go: the pen without the blank after them (0x5287a0)
    size_t letters;
    int y; // of the first letter
};
template <typename F> DrawnTitle Draw(F draw)
{
    g_letters.clear();
    G<int>(kPen) = 0;
    draw();
    return {g_letters.empty() ? 0 : g_letters.front().x, G<int>(kPen) - 8, g_letters.size(),
            g_letters.empty() ? 0 : g_letters.front().y};
}

// Runs the game's own code from where the message is found to have a title to where the title is drawn.
struct Window5 {
    int left, top, width;
    short kind, ownX, ownY;
};
void GamesTitle(const char *text, const Window5 &w)
{
    static BYTE *const code =
        static_cast<BYTE *>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    G<int>(0x10bf504) = 1; // the message
    G<int>(0x10bf54c) = w.left;
    G<int>(0x10bf548) = w.top;
    G<int>(0x10bf540) = w.width;
    G<short>(0x10c761a + 0x50) = w.kind;
    G<short>(0x10c7632 + 0x50) = w.ownX;
    G<short>(0x10c7634 + 0x50) = w.ownY;
    // push ebp, esi, edi, ebx; mov ebp, the text; mov ecx, 1; mov eax, 0x50; jmp 0x50c452
    BYTE enter[] = {0x55, 0x56, 0x57, 0x53, 0x8b, 0x6c, 0x24, 0x14, 0xb9, 1, 0, 0, 0, 0xb8, 0x50, 0, 0, 0, 0xe9, 0, 0, 0, 0};
    const BYTE leave[] = {0x5b, 0x5f, 0x5e, 0x5d, 0xc3}; // pop them; ret
    const DWORD to = 0x50c452 - (reinterpret_cast<DWORD>(code) + sizeof(enter));
    std::memcpy(enter + sizeof(enter) - 4, &to, 4);
    std::memcpy(code, enter, sizeof(enter));
    BYTE *const end = reinterpret_cast<BYTE *>(0x50c528);
    BYTE was[sizeof(leave)];
    std::memcpy(was, end, sizeof(was));
    std::memcpy(end, leave, sizeof(leave));
    reinterpret_cast<void(__cdecl *)(const char *)>(code)(text);
    std::memcpy(end, was, sizeof(was));
}

// The title of a help page or a message: in the middle of its window, however long; one that is wider than the window where
// the game has it.
void Titles()
{
    using Title_fn = int(__cdecl *)(const char *, int, int, int, int, int, int);
    using Text_fn = int(__cdecl *)(const char *, int, int, int, int, int);
    constexpr DWORD kReplaced[] = {0x408170, 0x408100, 0x413960, 0x4df630};
    std::vector<std::array<BYTE, 5>> was;
    for (const DWORD a : kReplaced) {
        std::memcpy(was.emplace_back().data(), reinterpret_cast<const void *>(a), 5);
    }
    Fake(0x408170, &ImageOf);
    Fake(0x408100, &EntryOf);
    Fake(0x413960, &DrawLetter);
    Fake(0x4df630, &NoLinks);
    std::vector<std::string> texts = {"R", "Road", "Confucian Academy", "Table of Contents", "a_b#c", "Sign ~ sign", "a\2b\x0e" "c",
                                      "\xa0" "a\xa0" "b", "Tax  Office", "End ", "\xc7" "a va, \xdf"};
    for (int n = 5; n < 60; ++n) { // some are wider than the frame as they are measured, not as they are drawn
        texts.push_back(std::string(static_cast<size_t>(n), 'n'));
        texts.push_back(std::string(static_cast<size_t>(n), 'n').replace(static_cast<size_t>(n) / 2, 1, " "));
    }
    bool middle = true, wide = true, own = true, same = true, off = true, down = true;
    int fits = 0, tooWide = 0;
    for (const bool ownFonts : {false, true}) {
        tl::ApplyForTest(ownFonts);
        for (const short kind : {short{3}, short{4}}) {
            for (const int left : {0, 80, 641}) {
                for (const int window : {480, 481, 640, 2288}) {
                    for (const std::string &text : texts) {
                        const char *const s = text.c_str();
                        const Window5 w{left, 90, window, kind, 0, 17};
                        const DrawnTitle ours = Draw([&] { GamesTitle(s, w); });
                        const DrawnTitle games = Draw([&] {
                            reinterpret_cast<Title_fn>(kCenter)(s, left + 8, 90, window + 20, kTitleFont, 0, 0);
                        });
                        same = same && ours.wide == games.wide && ours.letters == games.letters && ours.letters > 0;
                        down = down && ours.y == 90 + (kind == 4 ? 17 : 20); // of kind 4: the message's own
                        if (ours.wide > window) {
                            wide = wide && ours.first == games.first;
                            ++tooWide;
                            continue;
                        }
                        const int before = ours.first - left, after = left + window - ours.first - ours.wide;
                        middle = middle && before >= 0 && (after == before || after == before + 1);
                        off = off && (text.size() > 1 || games.first - left > (window - games.wide) / 2 + 15);
                        ++fits;
                    }
                }
            }
            // A title with its own x.
            const DrawnTitle there = Draw([&] { GamesTitle("Road", {200, 90, 480, kind, 50, 17}); });
            const DrawnTitle straight = Draw([] { reinterpret_cast<Text_fn>(kDraw)("Road", 250, 107, kTitleFont, 0, 0); });
            own = own && there.first == 250 && straight.first == 250 && there.wide == straight.wide && there.y == straight.y;
        }
    }
    std::printf("  %d titles that fit, %d wider than the window\n", fits, tooWide);
    Check(off, "the game's: a short title is more than 15 right of the middle");
    Check(middle && fits > 500, "a message's title, by the game's own code: as much free at its left as at its right");
    Check(wide && tooWide > 20, "a title wider than the window: where the game has it");
    Check(same, "... drawn once, its letters the game's");
    Check(down, "... 20 below the window's upper edge, or where the message has it");
    Check(own, "a title that has its own x: there");
    // A text in the language's own font is as wide as it is measured.
    core::lang::font_text::g_ours = true;
    const int measured = reinterpret_cast<int(__cdecl *)(const char *, int)>(kMeasure)("Road", kTitleFont);
    const DrawnTitle language = Draw([] { GamesTitle("Road", {200, 90, 480, 3, 0, 17}); });
    core::lang::font_text::g_ours = false;
    Check(language.first == 200 + (480 - measured) / 2, "a title in the language's own font: in the middle by its measured width");
    // An error: the game's place, now and for the rest of the run, in every language.
    const Window5 w{200, 90, 480, 3, 0, 17};
    const DrawnTitle games = Draw([] { reinterpret_cast<Title_fn>(kCenter)("Road", 208, 90, 500, kTitleFont, 0, 0); });
    g_titleFaults = 1;
    const DrawnTitle then = Draw([&] { GamesTitle("Road", w); });
    bool back = then.first == games.first && then.wide == games.wide && then.y == 90 + 20;
    for (const bool ownFonts : {true, false}) {
        tl::ApplyForTest(ownFonts);
        const DrawnTitle next = Draw([&] { GamesTitle("Road", w); });
        back = back && next.first == games.first && next.y == 90 + 14 && !tl::TableOfAll().Written(0) && tl::TableOfAll().RowsChanged() == 0 &&
               G<DWORD>(0x50c4af) == 0x1bded && G<DWORD>(0x50c4dd) == 0x1bdbf && tl::TheTable().Written(0) == ownFonts;
    }
    Check(back && g_titleFaults == 0, "an error while a title is placed: the titles are the game's from then on, nothing else is");
    for (size_t i = 0; i < was.size(); ++i) {
        std::memcpy(reinterpret_cast<void *>(kReplaced[i]), was[i].data(), 5);
    }
}

// ---- the side panel's letters ----

struct SideFunction {
    DWORD address;
    bool object; // in ecx
};
constexpr SideFunction kSide[] = {{0x53b460, false}, {0x54b530, true}, {0x54af50, true}, {0x515c30, true}, {0x5b8660, false}};
constexpr DWORD kChinaFrame = 0x5b81d0; // the sixth: games/emperor/china_map has its first bytes

int g_called = 0, g_sideThen = 0;
DWORD g_which = 0, g_object = 0;
template <DWORD address> int __fastcall Drawn(DWORD object, int)
{
    ++g_called;
    g_which = address;
    g_object = object;
    g_sideThen = core::lang::font_text::g_side;
    return 0;
}

DWORD Target(DWORD address) // of a call or jump of five bytes
{
    return address + 5 + G<DWORD>(address + 1);
}

const Row *RowAt(DWORD address)
{
    for (int w = 0; w < g_windowCount; ++w) {
        for (int i = 0; i < g_windows[w].count; ++i) {
            if (g_windows[w].rows[i].address == address) {
                return &g_windows[w].rows[i];
            }
        }
    }
    return nullptr;
}

void SidePanel()
{
    tl::ApplyForTest(false);
    // Whoever calls or jumps to them, by the bytes of the whole code; and every pointer to them in the data.
    std::vector<std::pair<DWORD, SideFunction>> sites;
    int missing = 0, jumps = 0;
    for (int i = 0; i < g_windows[0].count; ++i) {
        jumps += g_windows[0].rows[i].is == Row::Is::Jump;
    }
    for (DWORD a = kText; a + 5 <= kTextEnd; ++a) {
        if (G<BYTE>(a) != 0xe8 && G<BYTE>(a) != 0xe9) {
            continue;
        }
        for (const SideFunction &f : kSide) {
            if (Target(a) != f.address) {
                continue;
            }
            sites.push_back({a, f});
            const Row *r = RowAt(a);
            if (!r || r->is != Row::Is::Jump) {
                std::printf("  0x%lx goes to 0x%lx, not through ours\n", static_cast<unsigned long>(a),
                            static_cast<unsigned long>(f.address));
                ++missing;
            }
        }
    }
    Check(missing == 0 && static_cast<int>(sites.size()) == jumps && jumps == 12,
          "the side panel: every call and jump to its functions is a row, and no other");
    int pointers = 0;
    for (DWORD a = kTextEnd; a + 4 <= kFileEnd; ++a) {
        for (const SideFunction &f : kSide) {
            pointers += G<DWORD>(a) == f.address;
        }
        pointers += G<DWORD>(a) == kChinaFrame;
    }
    Check(pointers == 0, "... and nothing points to them");

    Fake(0x53b460, &Drawn<0x53b460>);
    Fake(0x54b530, &Drawn<0x54b530>);
    Fake(0x54af50, &Drawn<0x54af50>);
    Fake(0x515c30, &Drawn<0x515c30>);
    Fake(0x5b8660, &Drawn<0x5b8660>);
    using Call_fn = int(__fastcall *)(DWORD, int);
    for (const bool on : {true, false}) {
        tl::ApplyForTest(on);
        bool good = true;
        for (const auto &[at, f] : sites) {
            g_called = 0;
            reinterpret_cast<Call_fn>(Target(at))(0x12345678, 0);
            const bool one = g_called == 1 && g_which == f.address && (!f.object || g_object == 0x12345678) &&
                             g_sideThen == (on ? 1 : 0) && core::lang::font_text::g_side == 0;
            if (!one) {
                std::printf("  0x%lx\n", static_cast<unsigned long>(at));
            }
            good = good && one;
        }
        Check(good, on ? "... each draws its own part, its object given, in the side panel's letters, and only it"
                       : "... in English straight, with no letters asked for");
    }
}

// ---- dates ----

int __cdecl WidthCall(const char *text, int)
{
    return 7 * static_cast<int>(std::strlen(text));
}
constexpr DWORD kSidebarX = 0x13f8e0c;

struct Call {
    std::string what;
    int x, y, font, color;
    bool operator==(const Call &) const = default;
};
std::vector<Call> g_calls;
int __cdecl DrawCall(const char *text, int x, int y, int font, int color, int)
{
    g_calls.push_back({text, x, y, font, color});
    G<int>(0x10c73d8) += 7 * static_cast<int>(std::strlen(text));
    return 0;
}
bool g_faultOnce = false; // the next word asked for
const char *__cdecl Words(int group, int text)
{
    static char number[8][16];
    static int next = 0;
    if (std::exchange(g_faultOnce, false)) {
        *reinterpret_cast<volatile int *>(8) = 1;
    }
    if (group == 20) {
        return text == 0 ? "Before" : "After";
    }
    char *out = number[next++ % 8];
    std::snprintf(out, sizeof(number[0]), "%d/%d", group, text);
    return out;
}

using Month_fn = int(__cdecl *)(int, int, int, int, int, int);
using Placed_fn = int(__cdecl *)(int, int, int, int, int, int, int, int);
using Subject_fn = int(__cdecl *)(char *, const char *, const char *, int, const char *, const char *);
template <typename F> F At(DWORD address)
{
    return reinterpret_cast<F>(Target(address));
}

struct DatePlace {
    DWORD month, year;
    bool placed;
};
constexpr DatePlace kDates[] = {{0x4842cf, 0x4842f5, false}, {0x50c9dd, 0x50ca18, false}, {0x50d475, 0x50d4b2, false},
                                {0x54999f, 0x5499c9, false}, {0x5b6a88, 0x5b6ab6, true},  {0x5b7a6e, 0x5b7a9c, true},
                                {0x5b7b6a, 0x5b7b9b, true}};
constexpr DWORD kYearAlone = 0x44681c, kSideMessage = 0x449091;

void DrawDate(const DatePlace &d, int month, int year)
{
    if (d.placed) {
        At<Placed_fn>(d.month)(25, month, 11, 12, 13, 14, 15, 16);
    }
    else {
        At<Month_fn>(d.month)(25, month, 11, 12, 13, 14);
    }
    At<Month_fn>(d.year)(0, year, 91, 92, 13, 14);
}

void Dates()
{
    // Whoever calls the function that draws a year.
    tl::ApplyForTest(false);
    int years = 0, missing = 0;
    for (DWORD a = kText; a + 5 <= kTextEnd; ++a) {
        if ((G<BYTE>(a) == 0xe8 || G<BYTE>(a) == 0xe9) && Target(a) == 0x5289a0) {
            ++years;
            const Row *r = RowAt(a);
            missing += !r || r->is != Row::Is::Jump;
        }
    }
    Check(years == 8 && missing == 0, "dates: every call of the game's function for a year is a row");

    Fake(0x528430, &DrawCall);
    Fake(0x5278b0, &Words);
    Fake(0x527a80, &WidthCall);
    G<int>(0x115f51c) = 1; // the list of moved texts: read, and empty
    G<int>(kSidebarX) = 1000;
    constexpr DWORD kReportX = 0x13f8db4;
    G<int>(kReportX) = 1000;
    core::lang::cjk::g_fonts = true;
    tl::ApplyForTest(true);
    bool ok = true, pen = true;
    for (const DatePlace &d : kDates) {
        g_calls.clear();
        G<int>(0x10c73d8) = 5;
        DrawDate(d, 10, -1046);
        ok = ok && g_calls == std::vector<Call>{{"Before 1046 Y 25/10", 11, 12, 13, 14}};
        pen = pen && G<int>(0x10c73d8) == 7 * (19 - 5);
        g_calls.clear();
        DrawDate(d, 0, 33);
        ok = ok && g_calls == std::vector<Call>{{"After 25/0 33 Y", 11, 12, 13, 14}};
    }
    Check(ok, "... every one: one text in the language's order, where the month was to be");
    Check(pen, "... and the pen as far from the month as after a year alone");
    bool end = true;
    for (const DatePlace &d : kDates) { // 7 * 19 wide: to the side panel in the top bar, to the frame in the population's history
        G<int>(kSidebarX) = 100;
        G<int>(kReportX) = -448;
        g_calls.clear();
        DrawDate(d, 10, -1046);
        const int x = d.year == 0x5b6ab6 ? 100 - 4 - 7 * 19 : d.year == 0x5b7b9b ? 560 - 12 - 448 - 7 * 19 : 11;
        end = end && g_calls.size() == 1 && g_calls[0].x == x;
        G<int>(kSidebarX) = 1000;
        G<int>(kReportX) = 1000;
    }
    Check(end, "... the one in the top bar ends before the side panel, the right one of the population's history before the frame");
    g_calls.clear();
    At<Month_fn>(kYearAlone)(1, -1200, 21, 22, 23, 24);
    Check(g_calls == std::vector<Call>{{"Before 1200 Y", 21, 22, 23, 24}}, "... a year alone, without a blank behind it");
    g_calls.clear();
    At<Month_fn>(kYearAlone)(1, 200, 21, 22, 23, 24);
    Check(g_calls == std::vector<Call>{{"After 200 Y", 21, 22, 23, 24}}, "... nor two in its middle");

    // What stands right of the dates in the two lists begins 125 right of the edge the dates begin 25 from, and 170 of 42.
    constexpr int kWidestDate = 142, kBlank = 6;
    g_calls.clear();
    At<int(__cdecl *)(const char *, int, int, int, int, int)>(0x48431f)("sent", 125, 22, 23, 24, 0);
    Check(g_calls.size() == 1 && g_calls[0].what == "sent" && g_calls[0].x - 25 >= kWidestDate + kBlank && g_calls[0].x <= 25 + 160 &&
              g_calls[0].y == 22 && g_calls[0].font == 23 && g_calls[0].color == 24,
          "... a city's events: the widest date and a blank before the sentence");
    Check(G<int>(0x549a39) - 42 >= kWidestDate + kBlank && G<int>(0x549a39) <= 42 + 160 && G<int>(0x5495d6) == G<int>(0x549a39),
          "... the list of messages: before the subject, and its heading above it");

    char out[600];
    const auto subject = [&](int year, const char *era, const char *text) {
        std::memset(out, 1, sizeof(out));
        At<Subject_fn>(kSideMessage)(out, "%s %d %s %s", "Oct", year, era, text);
        return std::string(out);
    };
    Check(subject(1046, Words(20, 0), "Flood") == "Before 1046 Y Oct Flood" && subject(7, Words(20, 1), "Flood") == "After Oct 7 Y Flood",
          "... the messages on the side panel: the date and the subject");
    subject(7, Words(20, 1), std::string(2000, 'x').c_str());
    Check(std::memchr(out, 0, 512) != nullptr && out[512] == 1, "... cut where the game's buffer ends");
    core::lang::font_text::g_works = false;
    Check(subject(1046, Words(20, 0), "Flood") == "Oct 1046 Before Flood", "... without the language's font as the game has it");
    core::lang::font_text::g_works = true;

    tl::ApplyForTest(false);
    g_calls.clear();
    DrawDate(kDates[0], 10, -1046);
    Check(g_calls.size() == 3 && g_calls[0].what == "25/10" && g_calls[2].what == "Before", "... another language: the game's own");
}

// Without the language's font, or after an error: the month and the year as the game draws them, none left out.
void DatesInTheGamesOrder()
{
    tl::ApplyForTest(true);
    const auto drawn = [](const DatePlace &d) {
        g_calls.clear();
        DrawDate(d, 10, -1046);
        return g_calls.size() == 3 && g_calls[0].what == "25/10" && g_calls[0].x == 11 && g_calls[2].what == "Before";
    };
    core::lang::font_text::g_works = false;
    bool off = true;
    for (const DatePlace &d : kDates) {
        off = off && drawn(d);
    }
    core::lang::font_text::g_works = true;
    core::lang::cjk::g_fonts = false;
    for (const DatePlace &d : kDates) {
        off = off && drawn(d);
    }
    core::lang::cjk::g_fonts = true;
    Check(off, "dates, the language's font switched off, or a language without one: the month, the number, the era");
    const DWORD month = kDates[1].month, year = kDates[1].year;
    At<Month_fn>(month)(25, 10, 11, 12, 13, 14);
    core::lang::font_text::g_works = false;
    g_calls.clear();
    At<Month_fn>(year)(0, -1046, 91, 92, 13, 14);
    Check(g_calls.size() == 3 && g_calls[0].what == "25/10" && g_calls[0].x == 11 && g_calls[0].y == 12 && g_calls[1].x == 11 + 7 * 5,
          "... switched off between the two: the month that was kept, and the year right of it");
    core::lang::font_text::g_works = true;
    At<Month_fn>(month)(25, 10, 11, 12, 13, 14);
    g_faultOnce = true;
    g_calls.clear();
    At<Month_fn>(year)(0, -1046, 91, 92, 13, 14);
    const bool first = g_calls.size() == 3 && g_calls[0].what == "25/10" && g_calls[2].what == "Before";
    Check(first && drawn(kDates[0]), "... a fault: this date and the next ones in the game's order");
}

} // namespace

int main(int argc, char **argv)
{
    const char *exe = nullptr;
    bool child = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--exe") == 0 && i + 1 < argc) {
            exe = argv[++i];
        }
        else if (std::strcmp(argv[i], "--child") == 0) {
            child = true;
        }
    }
    if (!exe) {
        std::printf("test_text_layout --exe <Emperor.exe>\n");
        return 2;
    }
    if (!child) {
        return StartAgain();
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    DeleteFileW(L"test_text_layout.log");
    core_log_open(GetModuleHandleW(nullptr), "test_text_layout.log");
    core::diag::InstallExceptionLog();
    if (!Load(exe)) {
        Check(false, "Emperor.exe 1.0.1.0 read");
        return 1;
    }
    g_windows = tl::Windows(&g_windowCount);
    g_ofAll = tl::WindowsOfAll(&g_ofAllCount);
    g_every.assign(g_windows, g_windows + g_windowCount);
    g_every.insert(g_every.end(), g_ofAll, g_ofAll + g_ofAllCount);
    AllRows();
    EachWindowAlone();
    Elsewhere();
    Administration();
    Buttons();
    Titles(); // after its last check the titles stay the game's
    SidePanel();
    Dates();
    DatesInTheGamesOrder();
    core_log_close();
    std::printf("%s (%d failure(s))\n", g_failures ? "FAILED" : "PASSED", g_failures);
    return g_failures ? 1 : 0;
}
