#include "engine/resources/image.hpp"

#include <SDL3/SDL.h>
#include <stb_image.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <memory>
#include <stdexcept>
#include <string>

namespace fps::resources {
namespace {

[[noreturn]] void fail(const std::string &reason) {
    throw std::runtime_error("asset image load failed: " + reason +
                             "; check the asset path/data and supported image format, or rebuild "
                             "fps_assets and keep assets beside the executable");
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

Image loadImage(const std::filesystem::path &root, const std::filesystem::path &relativePath) {
    auto extension = relativePath.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
    if (extension == ".bmp")
        return loadBitmap(root, relativePath);
    if (extension != ".png" && extension != ".jpg" && extension != ".jpeg")
        fail("unsupported image extension; supported formats are BMP, PNG and JPEG");

    std::filesystem::path path;
    try {
        const auto canonicalRoot = std::filesystem::canonical(root);
        path = std::filesystem::weakly_canonical(canonicalRoot / relativePath);
        const auto matching =
            std::mismatch(canonicalRoot.begin(), canonicalRoot.end(), path.begin(), path.end());
        if (matching.first != canonicalRoot.end())
            fail("path outside project root");
        if (!std::filesystem::is_regular_file(path))
            fail("missing asset " + relativePath.filename().string());
    } catch (const std::filesystem::filesystem_error &) {
        fail("project root or asset path is inaccessible");
    }
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (!file || size <= 0 || size > 16 * 1024 * 1024)
        fail("invalid image file size (limit 16 MiB)");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(size)))
        fail("asset read was incomplete");
    int width = 0, height = 0, channels = 0;
    if (!stbi_info_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height,
                               &channels) ||
        width < 1 || width > 2048 || height < 1 || height > 2048)
        fail("invalid or oversized image; dimensions must be 1..2048");
    int decodedWidth = 0, decodedHeight = 0, decodedChannels = 0;
    stbi_uc *decoded = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()),
                                             &decodedWidth, &decodedHeight, &decodedChannels, 4);
    if (!decoded || decodedWidth != width || decodedHeight != height) {
        const std::string reason = stbi_failure_reason() ? stbi_failure_reason() : "decode failed";
        stbi_image_free(decoded);
        fail("invalid PNG/JPEG data: " + reason);
    }
    Image image{static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
                std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height * 4)};
    std::memcpy(image.pixels.data(), decoded, image.pixels.size());
    stbi_image_free(decoded);
    return image;
}

std::string importBitmap(const std::filesystem::path &sourceRoot,
                         const std::filesystem::path &relativePath,
                         const std::filesystem::path &projectAssets) {
    auto extension = relativePath.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
    if (extension != ".bmp")
        fail("BMP import requires a .bmp source file");
    return importImage(sourceRoot, relativePath, projectAssets);
}

std::string importImage(const std::filesystem::path &sourceRoot,
                        const std::filesystem::path &relativePath,
                        const std::filesystem::path &projectAssets) {
    (void)loadImage(sourceRoot, relativePath);
    const auto source = std::filesystem::canonical(sourceRoot);
    const auto path = std::filesystem::weakly_canonical(source / relativePath);
    const auto match = std::mismatch(source.begin(), source.end(), path.begin(), path.end());
    if (match.first != source.end())
        fail("path outside project root");
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (!file || size <= 0 || size > 16 * 1024 * 1024)
        fail("source image exceeds import size bounds");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(size)))
        fail("source BMP read was incomplete");
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto byte : bytes) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    std::ostringstream name;
    auto extension = relativePath.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
    if (extension != ".bmp" && extension != ".png" && extension != ".jpg" && extension != ".jpeg")
        fail("unsupported image extension; supported formats are BMP, PNG and JPEG");
    name << "imports/texture-" << std::hex << std::setw(16) << std::setfill('0') << hash
         << extension;
    const auto relative = name.str();
    const auto base = std::filesystem::canonical(projectAssets);
    const auto target = std::filesystem::weakly_canonical(base / relative);
    const auto targetMatch = std::mismatch(base.begin(), base.end(), target.begin(), target.end());
    if (targetMatch.first != base.end())
        fail("project import path outside asset root");
    std::filesystem::create_directories(target.parent_path());
    if (std::filesystem::exists(target)) {
        std::ifstream existing(target, std::ios::binary | std::ios::ate);
        if (!existing || existing.tellg() != size)
            fail("content-addressed texture collision");
        existing.seekg(0);
        std::vector<std::uint8_t> contents(bytes.size());
        if (!existing.read(reinterpret_cast<char *>(contents.data()),
                           static_cast<std::streamsize>(contents.size())) ||
            contents != bytes)
            fail("content-addressed texture collision");
        return relative;
    }
    auto temporary = target.parent_path() / (target.stem().string() + ".tmp" + extension);
    if (std::filesystem::exists(temporary))
        fail("texture import temporary already exists; retry after the other import completes");
    const auto temporaryCanonical = std::filesystem::weakly_canonical(temporary);
    const auto temporaryMatch = std::mismatch(base.begin(), base.end(), temporaryCanonical.begin(),
                                              temporaryCanonical.end());
    if (temporaryMatch.first != base.end())
        fail("texture import temporary outside asset root");
    try {
        {
            std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
            if (!output || !output.write(reinterpret_cast<const char *>(bytes.data()),
                                         static_cast<std::streamsize>(bytes.size())))
                fail("could not write project texture import");
        }
        const auto temporaryRelative = std::filesystem::path("imports") / temporary.filename();
        (void)loadImage(base, temporaryRelative);
        std::filesystem::rename(temporary, target);
    } catch (...) {
        std::error_code error;
        std::filesystem::remove(temporary, error);
        throw;
    }
    return relative;
}

} // namespace fps::resources
