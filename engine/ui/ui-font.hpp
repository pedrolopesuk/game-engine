#pragma once

// UI text and image atlas (ADR 0055). A TrueType font (stb_truetype) is rasterised on demand into
// one RGBA atlas per pixel size; project images share the atlas, and a 2x2 white block lets flat
// shapes use the same texture. When no font file can be loaded the 3x5 HUD bitmap font is
// rasterised instead, so text always draws. No Vulkan: the renderer bridge uploads `pixels()`.

#include <array>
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
    // A style face of a family: its glyphs pack into `atlasHost`'s atlas, so one atlas upload
    // covers every face. The host must outlive the face (a family owns its faces).
    UiFont(const std::filesystem::path &file, UiFont &atlasHost);
    ~UiFont();
    UiFont(const UiFont &) = delete;
    UiFont &operator=(const UiFont &) = delete;

    // The face for a bold/italic run. Falls back to this font when that face is missing or failed.
    UiFont &face(bool bold, bool italic) noexcept;
    void attachFace(bool bold, bool italic, std::shared_ptr<UiFont> font);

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
        return atlasHost ? atlasHost->atlas() : sharedAtlas;
    }
    const UiAtlas &atlas() const noexcept {
        return atlasHost ? atlasHost->atlas() : sharedAtlas;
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
    UiFont *atlasHost = nullptr;
    // Index 0 regular, 1 bold, 2 italic, 3 bold italic (only the regular font owns faces).
    std::array<std::shared_ptr<UiFont>, 4> faces{};
    bool loaded = false;
    std::string message;
};

// A `.fpsfont` family file (ADR 0063, part 3):
//   fps-font 1
//   regular "Inter.ttf"
//   bold "Inter-Bold.ttf"          (optional)
//   italic "Inter-Italic.ttf"      (optional)
//   bold-italic "Inter-BoldItalic.ttf"  (optional)
// Paths are relative to the family file. `#` starts a comment; blank lines are ignored.
struct FontFamilyFile {
    std::string regular, bold, italic, boldItalic;
};
// Throws std::runtime_error with the line number for an unknown version, key or malformed line.
FontFamilyFile parseFontFamily(std::string_view text);
// Loads a `.fpsfont` family (its faces attached to the regular face) or a plain TTF/OTF file.
// A family whose regular face fails to load falls back to the bitmap font; `diagnostic` (optional)
// receives the reason.
std::shared_ptr<UiFont> loadUiFont(const std::filesystem::path &file,
                                   std::string *diagnostic = nullptr);

// Decodes the next UTF-8 code point at `index` (advancing it); invalid bytes yield U+FFFD.
char32_t nextCodepoint(std::string_view text, std::size_t &index) noexcept;

} // namespace fps::ui
