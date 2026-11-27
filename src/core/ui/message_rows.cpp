#include "core/ui/message_rows.h"

namespace core::ui::message_rows {

namespace {

// A word as the games' word function measures it from p: its width, and in *count the characters it takes (not the
// one it stops at).
int Word(const unsigned char *p, int *count, int (*width)(unsigned char, void *), void *ctx)
{
    bool seen = false;
    int w = 0;
    *count = 0;
    for (int k = 1; k < 2000; ++k) {
        const unsigned char c = *p++;
        if (c == 0) {
            return w;
        }
        if (c == 0x20) {
            if (seen) {
                return w;
            }
            w += 4;
        }
        else if (c == 0x24) {
            if (seen) {
                return w;
            }
        }
        else if (c >= 0x20) {
            w += width(c, ctx);
            seen = true;
        }
        ++*count;
    }
    return w;
}

} // namespace

int WrapLines(const unsigned char *text, int limit, int (*width)(unsigned char c, void *ctx), void *ctx)
{
    const unsigned char *p = text;
    bool more = true;
    int lines = 0;
    for (int n = 1; n < 100; ++n) {
        int lineW = 0;
        if (more) {
            for (;;) {
                if (lineW >= limit) {
                    break;
                }
                int count = 0;
                lineW += Word(p, &count, width, ctx);
                if (lineW >= limit) {
                    if (lineW != 0) {
                        continue; // the line ends before this word
                    }
                    more = false;
                    break;
                }
                p += count;
                if (*p == 0) {
                    more = false;
                    break;
                }
            }
        }
        ++lines;
        if (!more) {
            break;
        }
    }
    return lines;
}

bool Fits(int y, int lines, int lineHeight, int bottom)
{
    return y + lines * (5 + lineHeight) <= bottom;
}

int MessageList::At(int y) const
{
    for (int i = 0; i < n_; ++i) {
        if (y >= s_[i].top && y < s_[i].bottom) {
            return s_[i].id;
        }
    }
    return -1;
}

} // namespace core::ui::message_rows
