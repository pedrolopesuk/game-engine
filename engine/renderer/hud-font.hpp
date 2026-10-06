#pragma once

#include <cstdint>

namespace fps::renderer {

// Original 3x5 bitmap glyphs for digits and '/'. Each glyph is 5 rows of 3 bits,
// row 0 (top) in bits 14..12 down to row 4 in bits 2..0; within a row the left pixel
// is the high bit. Deliberately tiny and project-authored (no font dependency).
inline constexpr std::uint16_t hudGlyph(char character) {
    constexpr std::uint16_t glyphs[11] = {31599, 11415, 29671, 29647, 23497, 31183,
                                          31215, 29266, 31727, 31695, 4772};
    if (character >= '0' && character <= '9') {
        return glyphs[character - '0'];
    }
    return character == '/' ? glyphs[10] : 0;
}

} // namespace fps::renderer
