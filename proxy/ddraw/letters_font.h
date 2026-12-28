// A small font for the offline tests of the letters that are put together (core/lang/made_letters, core/lang/glyphs): simple
// shapes drawn here, with the images the games' fonts have, one font of each kind. Every letter is another shape.
#pragma once

#include "core/lang/made_letters.h"

#include <map>
#include <string>
#include <vector>

namespace letters_font {

using core::lang::made_letters::kNone;
using core::lang::made_letters::Picture;
using core::lang::made_letters::Stroke;

using Font = std::map<int, Picture>; // Windows-1252 character -> its image

// Rows of '#' (the letter's color) and '.'.
inline Picture Drawn(const std::vector<std::string> &rows, uint16_t color)
{
    Picture p(static_cast<int>(rows[0].size()), static_cast<int>(rows.size()));
    for (int y = 0; y < p.height; ++y) {
        for (int x = 0; x < p.width; ++x) {
            if (rows[static_cast<size_t>(y)][static_cast<size_t>(x)] == '#') {
                p.At(x, y) = color;
            }
        }
    }
    return p;
}

// The shadow (one to the right and down) or the edge (all around) under a letter, in a picture one or two larger.
inline Picture Finished(const Picture &p, Stroke stroke)
{
    const bool edged = stroke == Stroke::Edged;
    const uint16_t under = stroke == Stroke::Dark ? 0x9e7f : edged ? 0x40a0 : 0x0842;
    Picture out(p.width + (edged ? 2 : 1), p.height + (edged ? 2 : 1));
    const int at = edged ? 1 : 0;
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < p.height; ++y) {
            for (int x = 0; x < p.width; ++x) {
                if (p.At(x, y) == kNone) {
                    continue;
                }
                if (pass == 1) {
                    out.At(x + at, y + at) = p.At(x, y);
                }
                else if (edged) {
                    for (int d = 0; d < 9; ++d) {
                        out.At(x + d % 3, y + d / 3) = under;
                    }
                }
                else {
                    out.At(x + 1, y + 1) = under;
                }
            }
        }
    }
    return out;
}

// lacking: also the letters with an accent that the games' fonts do not have, drawn the way this font has the others: what
// the ones put together have to look like.
inline Font Make(Stroke stroke, bool lacking = false)
{
    const uint16_t color = stroke == Stroke::Dark ? 0x0010 : 0xffff;
    using Rows = std::vector<std::string>;
    // Nine rows: capitals and tall letters in all of them, small ones in the last six; what hangs below adds rows.
    std::map<int, Rows> plain;
    const auto small = [](Rows rows) {
        Rows out(3, std::string(rows[0].size(), '.'));
        out.insert(out.end(), rows.begin(), rows.end());
        return out;
    };
    const Rows box = {"#######", "#.....#", "#.....#", "#.....#", "#.....#", "#.....#", "#.....#", "#.....#", "#######"};
    const Rows ring = {"######", "#....#", "#....#", "#....#", "#....#", "######"};
    for (int c = 'A'; c <= 'Z'; ++c) { // the letter's number in dots inside a box
        plain[c] = box;
        for (int bit = 0; bit < 5; ++bit) {
            plain[c][static_cast<size_t>(2 + bit)][static_cast<size_t>(3)] = (c - 'A') >> bit & 1 ? '#' : '.';
        }
        plain[c + 0x20] = small(ring);
        for (int bit = 0; bit < 5; ++bit) {
            plain[c + 0x20][static_cast<size_t>(4 + bit % 4)][static_cast<size_t>(2 + bit / 4)] = (c - 'A') >> bit & 1 ? '#' : '.';
        }
    }
    plain['M'] = Rows(9, "#..................#"); // so wide that the long dash is more than 16
    plain['M'][0] = std::string(20, '#');
    plain['C'] = {"#######", "#......", "#......", "#......", "#......", "#......", "#......", "#......", "#######"};
    plain['c'] = small({"######", "#.....", "#.....", "#.....", "#.....", "######"});
    plain['I'] = Rows(9, "##");
    plain['i'] = {"##", "##", "..", "##", "##", "##", "##", "##", "##"};
    plain['P'] = {"######.", "#....#.", "#....#.", "#....#.", "######.", "#......", "#......", "#......", "#......"};
    plain['d'] = {".....#", ".....#", ".....#", "######", "#....#", "#....#", "#....#", "#....#", "######"};
    plain['b'] = {"#.....", "#.....", "#.....", "######", "#....#", "#....#", "#....#", "#....#", "######"};
    plain['p'] = small({"######", "#....#", "#....#", "#....#", "#....#", "######", "#.....", "#....."});
    plain[','] = {"..", "..", "..", "..", "..", "..", "..", "##", "##", ".#"};
    plain['.'] = {"..", "..", "..", "..", "..", "..", "..", "##", "##"};
    plain['\''] = {"#", "#", "#", ".", ".", ".", ".", ".", "."};
    plain['-'] = {".....", ".....", ".....", ".....", "#####", ".....", ".....", ".....", "....."};
    plain[0xb0] = {"###", "#.#", "###", "...", "...", "...", "...", "...", "..."};
    plain[0xa1] = plain['I'];
    plain[0xbf] = small(ring);

    std::map<int, Rows> all = plain;
    // An accent: three rows of its own and a free one above the letter; the plain i's dot is not under one.
    const std::map<char, Rows> marks = {{'`', {"#...", ".#..", "..#."}}, {'/', {"..#.", ".#..", "#..."}},
                                        {'^', {".##.", "#..#", "#..#"}}, {'~', {".#.#", "#.#.", "...."}},
                                        {'"', {"#..#", "#..#", "...."}}, {'o', {".##.", "#..#", ".##."}}, {'v', {"#..#", "#..#", ".##."}}};
    const auto accented = [&](const std::vector<int> &characters, int letter, const std::string &order) {
        for (size_t k = 0; k < characters.size(); ++k) {
            Rows body = plain[letter];
            if (letter == 'i') {
                body[0] = body[1] = "..";
            }
            const size_t wide = body[0].size() < 4 ? 4 : body[0].size(), top = letter >= 'a' ? 3 : 0;
            Rows out(4 - top, std::string(wide, '.'));
            for (std::string &row : body) {
                out.push_back(std::string((wide - row.size()) / 2, '.') + row + std::string(wide - row.size() - (wide - row.size()) / 2, '.'));
            }
            for (size_t y = 0; y < 3; ++y) {
                for (size_t x = 0; x < 4; ++x) {
                    out[y][(wide - 4) / 2 + x] = marks.at(order[k])[y][x];
                }
            }
            all[characters[k]] = out;
        }
    };
    accented({0xe0, 0xe1, 0xe2, 0xe4, 0xe5}, 'a', "`/^\"o");
    accented({0xe8, 0xe9, 0xea, 0xeb}, 'e', "`/^\"");
    accented({0xec, 0xed, 0xee, 0xef}, 'i', "`/^\"");
    accented({0xf2, 0xf3, 0xf4, 0xf6}, 'o', "`/^\"");
    accented({0xf9, 0xfa, 0xfb, 0xfc}, 'u', "`/^\"");
    accented({0xf1}, 'n', "~");
    accented({0xc0, 0xc1, 0xc2, 0xc4, 0xc5}, 'A', "`/^\"o");
    accented({0xc8, 0xc9, 0xca}, 'E', "`/^");
    accented({0xcc, 0xcd, 0xce}, 'I', "`/^");
    accented({0xd2, 0xd3, 0xd4, 0xd6}, 'O', "`/^\"");
    accented({0xd9, 0xda, 0xdb, 0xdc}, 'U', "`/^\"");
    accented({0xd1}, 'N', "~");
    if (lacking) {
        accented({0xe3}, 'a', "~");
        accented({0xf5}, 'o', "~");
        accented({0xfd, 0xff}, 'y', "/\"");
        accented({0x9a}, 's', "v");
        accented({0x9e}, 'z', "v");
        accented({0xc3}, 'A', "~");
        accented({0xd5}, 'O', "~");
        accented({0xcb}, 'E', "\"");
        accented({0xcf}, 'I', "\"");
        accented({0xdd, 0x9f}, 'Y', "/\"");
        accented({0x8a}, 'S', "v");
        accented({0x8e}, 'Z', "v");
    }
    // Marks below or through the letter, and two letters in one. These images start on the letter's own first row, as the
    // games' do: small letters without the three free rows.
    all[0xe7] = {"######", "#.....", "#.....", "#.....", "#.....", "######", "..##..", "...#..", "..##.."};
    all[0xf8] = {".....#", "######", "#...##", "#..#.#", "#.#..#", "##...#", "######", "#....."};
    all[0xd8] = box;
    for (size_t k = 1; k < 7; ++k) {
        all[0xd8][8 - k][k] = '#';
    }
    all[0xdf] = {"......", "####..", "#..#..", "#..#..", "#.##..", "#..##.", "#...#.", "#...#.", "#..##.", "#.#..."};
    all[0xe6] = all[0x9c] = small({"##########", "#...#....#", "#...######", "#...#.....", "#...#.....", "##########"});
    all[0xc6] = all[0x8c] = box;

    Font font;
    for (const auto &[c, rows] : all) {
        font[c] = Finished(Drawn(rows, color), stroke);
    }
    // As in some of the games' fonts: C has no shadow or edge below it where c has one, and the first pixel of O's edge is of
    // its shadow's color.
    Picture &big = font['C'];
    big.height -= 1;
    big.pixels.resize(static_cast<size_t>(big.width) * static_cast<size_t>(big.height));
    if (stroke == Stroke::Edged) {
        font['O'].At(0, 0) = 0x2040;
    }
    return font;
}

} // namespace letters_font
