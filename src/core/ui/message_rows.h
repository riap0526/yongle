// The messages a side panel's message box draws one under another, as many as fit: how many lines the games' own
// wrapped text drawing makes of a text, whether the next message fits above the box's bottom, and which message is
// under a row (a click opens that one).
//
// Both games draw a message with the same function (Emperor's text_draw_wrapped and Zeus's are the same code; only
// the addresses and the character width function differ), so nothing here knows a game: the game layer gives the
// character width function and the box's bottom.
#pragma once

namespace core::ui::message_rows {

// The lines that the games' wrapped text drawing makes of a text in `limit` px. Its rules: a word is measured by
// the games' word function (leading spaces 4 px each, '$' a break without width, characters below 0x20 none) and
// added while the line stays narrower than limit; a word that does not fit starts the next line; at most 99 lines.
// width: the game's character width for a character of 0x20 or above (ctx passed through, e.g. the font).
int WrapLines(const unsigned char *text, int limit, int (*width)(unsigned char c, void *ctx), void *ctx);

// Whether a message of `lines` lines fits from row y down to row `bottom` (each line 5 + lineHeight rows, as the
// wrapped drawing advances).
bool Fits(int y, int lines, int lineHeight, int bottom);

// The messages drawn in the box: an id of the game layer's choice for each (its index in the game's list, or the
// order drawn) and its rows, for a click on one of them.
class MessageList {
public:
    static constexpr int kMax = 64;
    void Begin()
    {
        n_ = 0;
    }
    void Add(int id, int top, int bottom)
    {
        if (n_ < kMax) {
            s_[n_++] = Shown{id, top, bottom};
        }
    }
    // The message under row y (its top row in, its bottom row out), -1 for none.
    int At(int y) const;
    int Count() const
    {
        return n_;
    }

private:
    struct Shown {
        int id, top, bottom;
    };
    Shown s_[kMax];
    int n_ = 0;
};

} // namespace core::ui::message_rows
