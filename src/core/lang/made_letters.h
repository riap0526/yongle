// The letters and signs of Western European languages (Windows-1252) that a game's font has no image of, put together from
// the images it has: an accent from another letter that has it, the cedilla from c-cedilla, a quotation mark from the
// comma, a dash from the hyphen. Nothing is shipped and nothing is written out: the pictures are made on the player's
// computer from the player's own font, in memory.
//
// Two games share most of their fonts, and the fonts are of three kinds (Stroke): what is letter and what is shadow or
// edge decides what may cover what when two images are laid on each other.
//
// Nothing here knows a game or a file: the caller gives the font's own images by character.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

namespace core::lang::made_letters {

// RGB565 pixels, row by row; kNone where nothing is.
constexpr uint16_t kNone = 0xf81f;
struct Picture {
    int width = 0, height = 0;
    std::vector<uint16_t> pixels;
    Picture() = default;
    Picture(int width, int height)
        : width(width), height(height), pixels(static_cast<size_t>(width) * static_cast<size_t>(height), kNone)
    {
    }
    uint16_t At(int x, int y) const { return pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)]; }
    uint16_t &At(int x, int y) { return pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)]; }
    bool Inside(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height; }
};

enum class Stroke {
    Light, // light letters with a dark shadow
    Dark,  // dark letters with a light shadow
    Edged, // light letters with a dark edge all around
};
struct Kind {
    Stroke stroke;
    // The font's own accented capitals are drawn two rows shorter than its plain ones, so their accents reach 2 rows above
    // a plain capital; one put on a plain capital needs 4.
    bool shortCapitals;
    Kind(Stroke stroke, bool shortCapitals) : stroke(stroke), shortCapitals(shortCapitals) {}
};

// The font's own image of a Windows-1252 character; nullptr: it has none (or a wrong one).
using Own = std::function<const Picture *(unsigned char character)>;

// The characters Make knows (E with grave too, which some of the fonts have).
bool Known(unsigned char character);

// up: how many rows the picture starts above the image of a plain letter (0: on the same row).
struct Made {
    Picture picture;
    int up = 0;
};
// False: not one of the known characters, or an image it needs is not there.
bool Make(unsigned char character, const Kind &kind, const Own &own, Made *out);

// Where the font's own images of c-cedilla, o and O with stroke and sharp s have to start so that the letter stands on
// the line: how many rows above a plain letter's image. False: another character, or an image is not there.
bool OwnUp(unsigned char character, const Kind &kind, const Own &own, int *up);

} // namespace core::lang::made_letters
