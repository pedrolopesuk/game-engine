#pragma once

#include <cstdint>

namespace fps::renderer {

namespace detail {
// Five rows of three pixels, top row first, the left pixel is the high bit of each row.
constexpr std::uint16_t glyphRows(unsigned top, unsigned second, unsigned middle, unsigned fourth,
                                  unsigned bottom) {
    return static_cast<std::uint16_t>((top << 12) | (second << 9) | (middle << 6) | (fourth << 3) |
                                      bottom);
}
} // namespace detail

// Original 3x5 bitmap glyphs for digits, '/', the capital letters and a few symbols used by the
// HUD and the in-game settings menu (": > < % - ." and space). Each glyph is 5 rows of 3 bits,
// row 0 (top) in bits 14..12 down to row 4 in bits 2..0; within a row the left pixel is the high
// bit. Lower case maps to upper case; anything else has no glyph (0). Deliberately tiny and
// project-authored (no font dependency).
inline constexpr std::uint16_t hudGlyph(char character) {
    constexpr std::uint16_t glyphs[11] = {31599, 11415, 29671, 29647, 23497, 31183,
                                          31215, 29266, 31727, 31695, 4772};
    if (character >= '0' && character <= '9') {
        return glyphs[character - '0'];
    }
    if (character >= 'a' && character <= 'z') {
        character = static_cast<char>(character - 'a' + 'A');
    }
    using detail::glyphRows;
    switch (character) {
    case '/':
        return glyphs[10];
    case 'A':
        return glyphRows(0b010, 0b101, 0b111, 0b101, 0b101);
    case 'B':
        return glyphRows(0b110, 0b101, 0b110, 0b101, 0b110);
    case 'C':
        return glyphRows(0b011, 0b100, 0b100, 0b100, 0b011);
    case 'D':
        return glyphRows(0b110, 0b101, 0b101, 0b101, 0b110);
    case 'E':
        return glyphRows(0b111, 0b100, 0b110, 0b100, 0b111);
    case 'F':
        return glyphRows(0b111, 0b100, 0b110, 0b100, 0b100);
    case 'G':
        return glyphRows(0b011, 0b100, 0b101, 0b101, 0b011);
    case 'H':
        return glyphRows(0b101, 0b101, 0b111, 0b101, 0b101);
    case 'I':
        return glyphRows(0b111, 0b010, 0b010, 0b010, 0b111);
    case 'J':
        return glyphRows(0b001, 0b001, 0b001, 0b101, 0b010);
    case 'K':
        return glyphRows(0b101, 0b101, 0b110, 0b101, 0b101);
    case 'L':
        return glyphRows(0b100, 0b100, 0b100, 0b100, 0b111);
    case 'M':
        return glyphRows(0b101, 0b111, 0b111, 0b101, 0b101);
    case 'N':
        return glyphRows(0b110, 0b101, 0b101, 0b101, 0b101);
    case 'O':
        return glyphRows(0b010, 0b101, 0b101, 0b101, 0b010);
    case 'P':
        return glyphRows(0b110, 0b101, 0b110, 0b100, 0b100);
    case 'Q':
        return glyphRows(0b010, 0b101, 0b101, 0b111, 0b011);
    case 'R':
        return glyphRows(0b110, 0b101, 0b110, 0b101, 0b101);
    case 'S':
        return glyphRows(0b011, 0b100, 0b010, 0b001, 0b110);
    case 'T':
        return glyphRows(0b111, 0b010, 0b010, 0b010, 0b010);
    case 'U':
        return glyphRows(0b101, 0b101, 0b101, 0b101, 0b111);
    case 'V':
        return glyphRows(0b101, 0b101, 0b101, 0b101, 0b010);
    case 'W':
        return glyphRows(0b101, 0b101, 0b111, 0b111, 0b101);
    case 'X':
        return glyphRows(0b101, 0b101, 0b010, 0b101, 0b101);
    case 'Y':
        return glyphRows(0b101, 0b101, 0b010, 0b010, 0b010);
    case 'Z':
        return glyphRows(0b111, 0b001, 0b010, 0b100, 0b111);
    case ':':
        return glyphRows(0b000, 0b010, 0b000, 0b010, 0b000);
    case '>':
        return glyphRows(0b100, 0b010, 0b001, 0b010, 0b100);
    case '<':
        return glyphRows(0b001, 0b010, 0b100, 0b010, 0b001);
    case '%':
        return glyphRows(0b101, 0b001, 0b010, 0b100, 0b101);
    case '-':
        return glyphRows(0b000, 0b000, 0b111, 0b000, 0b000);
    case '.':
        return glyphRows(0b000, 0b000, 0b000, 0b000, 0b010);
    default:
        return 0;
    }
}

} // namespace fps::renderer
