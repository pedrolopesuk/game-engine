#include "engine/resources/image.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>

namespace fps::resources {
namespace {

[[noreturn]] void fail(const std::string &reason) {
    throw std::runtime_error("asset BMP load failed: " + reason +
                             "; check the asset path/data or rebuild fps_assets and keep assets "
                             "beside the executable");
}

std::uint32_t little(const std::vector<std::uint8_t> &bytes, std::size_t offset) {
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

} // namespace

Image loadBitmap(const std::filesystem::path &root, const std::filesystem::path &relativePath) {
    if (relativePath.empty() || relativePath.is_absolute() || relativePath.has_root_path()) {
        fail("expected a relative path inside the project root");
    }
    std::filesystem::path path;
    try {
        const auto canonicalRoot = std::filesystem::canonical(root);
        path = std::filesystem::weakly_canonical(canonicalRoot / relativePath);
        const auto matching =
            std::mismatch(canonicalRoot.begin(), canonicalRoot.end(), path.begin(), path.end());
        if (matching.first != canonicalRoot.end()) {
            fail("path outside project root");
        }
        if (!std::filesystem::is_regular_file(path)) {
            fail("missing asset " + relativePath.filename().string());
        }
    } catch (const std::filesystem::filesystem_error &) {
        fail("project root or asset path is inaccessible");
    }
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (!file || size < 54 || size > 16 * 1024 * 1024) {
        fail("invalid file size (limit 16 MiB)");
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(size))) {
        fail("asset read was incomplete");
    }
    // Inspect dimensions before the decoder allocates. SDL remains the pixel decoder.
    const auto width = little(bytes, 18);
    const auto signedHeight = little(bytes, 22);
    const auto height = (signedHeight & 0x80000000u) ? (~signedHeight + 1u) : signedHeight;
    const auto bits = static_cast<unsigned>(bytes[28]) | (static_cast<unsigned>(bytes[29]) << 8);
    if (bytes[0] != 'B' || bytes[1] != 'M' || little(bytes, 14) < 40 ||
        little(bytes, 14) > bytes.size() - 14 || (bits != 24 && bits != 32) ||
        little(bytes, 30) != 0) {
        fail("unsupported BMP; use uncompressed 24/32-bit RGB with a Windows DIB header");
    }
    if (width == 0 || width > 2048 || height == 0 || height > 2048) {
        fail("dimensions must be 1..2048 on each axis");
    }
    auto *io = SDL_IOFromConstMem(bytes.data(), bytes.size());
    if (!io) {
        fail("decoder input creation failed");
    }
    using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
    Surface decoded(SDL_LoadBMP_IO(io, true), SDL_DestroySurface);
    if (!decoded) {
        fail("invalid or truncated BMP data");
    }
    Surface rgba(SDL_ConvertSurface(decoded.get(), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
    if (!rgba || rgba->w != static_cast<int>(width) || rgba->h != static_cast<int>(height)) {
        fail("RGBA conversion or dimensions failed");
    }
    Image image{width, height,
                std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height * 4)};
    if (!SDL_LockSurface(rgba.get())) {
        fail("decoded pixels could not be locked");
    }
    const auto rowBytes = static_cast<std::size_t>(width) * 4;
    for (std::size_t y = 0; y < height; ++y) {
        std::memcpy(image.pixels.data() + y * rowBytes,
                    static_cast<const char *>(rgba->pixels) +
                        y * static_cast<std::size_t>(rgba->pitch),
                    rowBytes);
    }
    SDL_UnlockSurface(rgba.get());
    return image;
}

} // namespace fps::resources
