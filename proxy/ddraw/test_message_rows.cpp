// Offline test of core/ui/message_rows (no game, no DLL): the games' wrapping of a message (6 px a letter here),
// whether a message fits above the box's bottom, and the message under a row.
#include "core/ui/message_rows.h"

#include <cstdio>

namespace {

namespace mr = core::ui::message_rows;

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("  %-74s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

int SixPixels(unsigned char, void *)
{
    return 6;
}

int g_widthCalls = 0;
int CountedWidth(unsigned char c, void *ctx)
{
    ++g_widthCalls;
    return c == 'w' ? *static_cast<int *>(ctx) : 6;
}

int Lines(const char *t, int limit)
{
    return mr::WrapLines(reinterpret_cast<const unsigned char *>(t), limit, &SixPixels, nullptr);
}

} // namespace

int main()
{
    // "aaaaa bbbbb" is 30 + 4 + 30 px.
    Check(Lines("", 148) == 1 && Lines("aaaaa", 148) == 1, "an empty text or one word: one line");
    Check(Lines("aaaaa bbbbb", 64) == 2 && Lines("aaaaa bbbbb", 65) == 1,
          "a line stays narrower than the limit (64 px at 64: two lines)");
    Check(Lines("aaaaa bbbbb ccccc", 64) == 3 && Lines("aaaaa bbbbb ccccc", 70) == 2,
          "a word that does not fit starts the next line (with its space)");
    Check(Lines("aaaaa$bbbbb", 31) == 2 && Lines("aaaaa$bbbbb", 61) == 1, "$: a break without width");
    Check(Lines("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", 100) == 99, "a word wider than the limit: 99 lines, as the games");
    Check(Lines("aa\x01\x02 bb", 29) == 1 && Lines("aa\x01\x02 bb", 28) == 2,
          "characters below 0x20 have no width (12 + 4 + 12 = 28 px)");
    int wide = 20;
    g_widthCalls = 0;
    const int n = mr::WrapLines(reinterpret_cast<const unsigned char *>("ww aa"), 50, &CountedWidth, &wide);
    Check(n == 2 && g_widthCalls > 0, "the character width comes from the game layer's function and its context");

    // An Emperor-like box: text from row 467, its bottom at 727, 16 rows a line (5 + 11).
    Check(mr::Fits(467, 1, 11, 727) && mr::Fits(711, 1, 11, 727) && !mr::Fits(712, 1, 11, 727),
          "a one-line message fits while its last row is at the bottom");
    Check(mr::Fits(467, 16, 11, 727) && !mr::Fits(467, 17, 11, 727), "16 lines of 16 rows fit in 260 rows, 17 do not");
    Check(mr::Fits(517, 1, 11, 726) && !mr::Fits(711, 1, 11, 726), "the bottom is the game layer's (another box)");

    mr::MessageList l;
    l.Begin();
    Check(l.Count() == 0 && l.At(500) == -1, "nothing drawn: no message under any row");
    l.Add(3, 517, 549);
    l.Add(7, 555, 571);
    Check(l.Count() == 2 && l.At(517) == 3 && l.At(548) == 3 && l.At(549) == -1 && l.At(552) == -1 &&
              l.At(555) == 7 && l.At(571) == -1,
          "the message under a row (none between two, the bottom row out)");
    for (int i = 0; i < mr::MessageList::kMax + 5; ++i) {
        l.Add(i, 1000 + i, 1001 + i);
    }
    Check(l.Count() == mr::MessageList::kMax, "at most kMax messages are kept");
    l.Begin();
    Check(l.Count() == 0 && l.At(517) == -1, "Begin forgets the last drawing");

    std::printf("RESULT: %s (%d failure(s))\n", g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
