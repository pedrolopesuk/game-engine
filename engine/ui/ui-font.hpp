#pragma once

// UI text and image atlas (ADR 0055). A TrueType font (stb_truetype) is rasterised on demand into
// one RGBA atlas per pixel size; project images share the atlas, and a 2x2 white block lets flat
// shapes use the same texture. When no font file can be loaded the 3x5 HUD bitmap font is
// rasterised instead, so text always draws. No Vulkan: the renderer bridge uploads `pixels()`.

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fps::ui {

// Texel rectangle inside the atlas. Texel (not UV) coordinates stay valid when the atlas grows.
struct TexelRect {
    std::uint32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
struct UvRect {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
};

struct Glyph {
    TexelRect texels;
    float xOffset = 0; // pen to bitmap left, pixels
    float yOffset = 0; // baseline to bitmap top (negative above the baseline), pixels
    float width = 0;
    float height = 0;
    float advance = 0;
};

// Shelf-packed RGBA atlas that grows (up to 4096 square) when it fills.
class UiAtlas {
  public:
    UiAtlas();
    std::uint32_t width() const noexcept {
        return size;
    }
    std::uint32_t height() const noexcept {
        return size;
    }
    std::span<const std::uint8_t> pixels() const noexcept {
        return data;
    }
    // Increments whenever pixels changed (growth included); the renderer re-uploads on change.
    std::uint64_t revision() const noexcept {
        return changes;
    }
    // A solid white texel block (sampled at its centre for flat shapes).
    TexelRect white() const noexcept;
    UvRect uv(const TexelRect &rect) const noexcept;
    // Packs a `w` x `h` RGBA image; false when it cannot fit even after growing.
    bool pack(std::uint32_t w, std::uint32_t h, std::span<const std::uint8_t> rgba, TexelRect &out);
    // Packing hook for glyph bitmaps: single channel coverage becomes white with alpha.
    bool packCoverage(std::uint32_t w, std::uint32_t h, std::span<const std::uint8_t> alpha,
                      TexelRect &out);

  private:
    bool reserve(std::uint32_t w, std::uint32_t h, std::uint32_t &x, std::uint32_t &y);
    void grow();
    std::uint32_t size = 1024;
    std::vector<std::uint8_t> data;
    std::uint32_t shelfY = 0, shelfHeight = 0, cursorX = 0;
    std::uint64_t changes = 1;
};

struct ImageEntry {
    TexelRect texels;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    bool valid = false;
};

class UiFont {
  public:
    // Loads a TTF/OTF file. On failure (missing file, bad data) `ok()` is false, the reason is in
    // `diagnostic()` and the bitmap fallback is used.
    explicit UiFont(const std::filesystem::path &file = {});
    ~UiFont();
    UiFont(const UiFont &) = delete;
    UiFont &operator=(const UiFont &) = delete;

    bool ok() const noexcept {
        return loaded;
    }
    const std::string &diagnostic() const noexcept {
        return message;
    }
    bool usingFallback() const noexcept {
        return !loaded;
    }

    UiAtlas &atlas() noexcept {
        return sharedAtlas;
    }
    const UiAtlas &atlas() const noexcept {
        return sharedAtlas;
    }

    // Pixel size is rounded to a whole number >= 6 (cache key).
    static int clampPixelSize(float pixelSize) noexcept;
    // Distance from the top of a line to the baseline, and the line height, in pixels.
    float ascent(int pixelSize);
    float lineHeight(int pixelSize);
    const Glyph &glyph(char32_t codepoint, int pixelSize);
    float advance(char32_t codepoint, int pixelSize);
    // Width of one line of text (no wrapping).
    float measure(std::string_view utf8, int pixelSize);
    // Breaks `utf8` into lines no wider than `maxWidth` (0 = only explicit '\n').
    std::vector<std::string> wrap(std::string_view utf8, int pixelSize, float maxWidth);

    // Image entries share the atlas; the entry is cached by key (the project-relative path).
    const ImageEntry &image(const std::string &key, std::uint32_t width, std::uint32_t height,
                            std::span<const std::uint8_t> rgba);
    const ImageEntry *findImage(const std::string &key) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    UiAtlas sharedAtlas;
    bool loaded = false;
    std::string message;
};

// Decodes the next UTF-8 code point at `index` (advancing it); invalid bytes yield U+FFFD.
char32_t nextCodepoint(std::string_view text, std::size_t &index) noexcept;

} // namespace fps::ui
