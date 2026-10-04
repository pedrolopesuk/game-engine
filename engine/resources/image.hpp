#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace fps::resources {

// Owned, tightly packed top-down RGBA8 pixels; RGB is sRGB, alpha is linear.
// No SDL surface or borrowed decoder memory crosses this boundary.
struct Image {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> pixels;
};

// Synchronous startup import of uncompressed 24/32-bit BMP. Bounds file/decode size,
// resolves symlinks and rejects paths outside the supplied existing project root.
// Throws an actionable runtime_error; no placeholder pixels or silent fallback.
Image loadBitmap(const std::filesystem::path &root, const std::filesystem::path &relativePath);

} // namespace fps::resources
