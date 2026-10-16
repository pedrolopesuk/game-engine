#include "engine/ui/ui-font.hpp"

#include "engine/renderer/hud-font.hpp"

#include <stb_truetype.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace fps::ui {

// ---- Atlas ----------------------------------------------------------------------------------

UiAtlas::UiAtlas() : data(static_cast<std::size_t>(size) * size * 4, 0) {
    std::uint32_t x = 0, y = 0;
    reserve(4, 4, x, y); // lands at 0,0
    for (std::uint32_t row = 0; row < 4; ++row)
        std::memset(&data[(static_cast<std::size_t>(y + row) * size + x) * 4], 255, 4 * 4);
}

TexelRect UiAtlas::white() const noexcept {
    return {1, 1, 3, 3};
}

UvRect UiAtlas::uv(const TexelRect &rect) const noexcept {
    const float inverse = 1.0f / static_cast<float>(size);
    return {static_cast<float>(rect.x0) * inverse, static_cast<float>(rect.y0) * inverse,
            static_cast<float>(rect.x1) * inverse, static_cast<float>(rect.y1) * inverse};
}

void UiAtlas::grow() {
    const std::uint32_t next = size * 2;
    std::vector<std::uint8_t> bigger(static_cast<std::size_t>(next) * next * 4, 0);
    for (std::uint32_t row = 0; row < size; ++row)
        std::memcpy(&bigger[static_cast<std::size_t>(row) * next * 4],
                    &data[static_cast<std::size_t>(row) * size * 4],
                    static_cast<std::size_t>(size) * 4);
    data = std::move(bigger);
    size = next;
    ++changes;
}

bool UiAtlas::reserve(std::uint32_t w, std::uint32_t h, std::uint32_t &x, std::uint32_t &y) {
    constexpr std::uint32_t maximum = 4096;
    if (w > maximum || h > maximum)
        return false;
    for (;;) {
        if (cursorX + w > size) { // next shelf
            shelfY += shelfHeight;
            shelfHeight = 0;
            cursorX = 0;
        }
        if (w <= size && shelfY + h <= size) {
            x = cursorX;
            y = shelfY;
            cursorX += w;
            shelfHeight = std::max(shelfHeight, h);
            return true;
        }
        if (size >= maximum)
            return false;
        grow();
    }
}

bool UiAtlas::pack(std::uint32_t w, std::uint32_t h, std::span<const std::uint8_t> rgba,
                   TexelRect &out) {
    if (w == 0 || h == 0 || rgba.size() != static_cast<std::size_t>(w) * h * 4)
        return false;
    std::uint32_t x = 0, y = 0;
    if (!reserve(w + 2, h + 2, x, y))
        return false;
    // One-texel border replicating the edge so bilinear sampling never bleeds a neighbour in.
    for (std::uint32_t row = 0; row < h + 2; ++row) {
        const auto sourceRow =
            std::clamp<std::int64_t>(static_cast<std::int64_t>(row) - 1, 0, h - 1);
        for (std::uint32_t column = 0; column < w + 2; ++column) {
            const auto sourceColumn =
                std::clamp<std::int64_t>(static_cast<std::int64_t>(column) - 1, 0, w - 1);
            std::memcpy(&data[(static_cast<std::size_t>(y + row) * size + x + column) * 4],
                        &rgba[(static_cast<std::size_t>(sourceRow) * w + sourceColumn) * 4], 4);
        }
    }
    out = {x + 1, y + 1, x + 1 + w, y + 1 + h};
    ++changes;
    return true;
}

bool UiAtlas::packCoverage(std::uint32_t w, std::uint32_t h, std::span<const std::uint8_t> alpha,
                           TexelRect &out) {
    if (w == 0 || h == 0 || alpha.size() != static_cast<std::size_t>(w) * h)
        return false;
    std::uint32_t x = 0, y = 0;
    if (!reserve(w + 2, h + 2, x, y))
        return false;
    for (std::uint32_t row = 0; row < h; ++row)
        for (std::uint32_t column = 0; column < w; ++column) {
            auto *texel =
                &data[(static_cast<std::size_t>(y + 1 + row) * size + x + 1 + column) * 4];
            texel[0] = texel[1] = texel[2] = 255;
            texel[3] = alpha[static_cast<std::size_t>(row) * w + column];
        }
    out = {x + 1, y + 1, x + 1 + w, y + 1 + h};
    ++changes;
    return true;
}

// ---- Font -----------------------------------------------------------------------------------

struct UiFont::Impl {
    std::vector<unsigned char> bytes;
    stbtt_fontinfo info{};
    std::unordered_map<std::uint64_t, Glyph> glyphs;
    std::map<std::string, ImageEntry> images;
};

namespace {
std::uint64_t glyphKey(char32_t codepoint, int pixelSize) {
    return (static_cast<std::uint64_t>(pixelSize) << 32) | codepoint;
}
// Scale of the 3x5 fallback font for a pixel size.
int bitmapScale(int pixelSize) {
    return std::max(1, static_cast<int>(std::lround(pixelSize / 8.0)));
}
} // namespace

char32_t nextCodepoint(std::string_view text, std::size_t &index) noexcept {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    const unsigned char first = byte(index++);
    if (first < 0x80)
        return first;
    int extra = 0;
    char32_t value = 0;
    if ((first & 0xE0) == 0xC0) {
        extra = 1;
        value = first & 0x1F;
    } else if ((first & 0xF0) == 0xE0) {
        extra = 2;
        value = first & 0x0F;
    } else if ((first & 0xF8) == 0xF0) {
        extra = 3;
        value = first & 0x07;
    } else
        return 0xFFFD;
    for (int i = 0; i < extra; ++i) {
        if (index >= text.size() || (byte(index) & 0xC0) != 0x80)
            return 0xFFFD;
        value = (value << 6) | (byte(index++) & 0x3F);
    }
    return value;
}

UiFont::UiFont(const std::filesystem::path &file) : impl(std::make_unique<Impl>()) {
    if (file.empty()) {
        message = "no font file configured; using the built-in bitmap font";
        return;
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        message = "cannot open font " + file.string() + "; using the built-in bitmap font";
        return;
    }
    impl->bytes.assign(std::istreambuf_iterator<char>(in), {});
    if (impl->bytes.size() < 12 || impl->bytes.size() > 32u * 1024 * 1024) {
        message = "font " + file.string() + " has an unsupported size";
        return;
    }
    const int offset = stbtt_GetFontOffsetForIndex(impl->bytes.data(), 0);
    if (offset < 0 || !stbtt_InitFont(&impl->info, impl->bytes.data(), offset)) {
        message = "font " + file.string() + " is not a usable TrueType file";
        return;
    }
    loaded = true;
}

UiFont::~UiFont() = default;

int UiFont::clampPixelSize(float pixelSize) noexcept {
    if (!std::isfinite(pixelSize))
        return 16;
    return std::clamp(static_cast<int>(std::lround(pixelSize)), 6, 512);
}

float UiFont::ascent(int pixelSize) {
    if (!loaded)
        return static_cast<float>(6 * bitmapScale(pixelSize));
    int ascender = 0, descender = 0, gap = 0;
    stbtt_GetFontVMetrics(&impl->info, &ascender, &descender, &gap);
    return static_cast<float>(ascender) *
           stbtt_ScaleForMappingEmToPixels(&impl->info, static_cast<float>(pixelSize));
}

float UiFont::lineHeight(int pixelSize) {
    if (!loaded)
        return static_cast<float>(8 * bitmapScale(pixelSize));
    int ascender = 0, descender = 0, gap = 0;
    stbtt_GetFontVMetrics(&impl->info, &ascender, &descender, &gap);
    return static_cast<float>(ascender - descender + gap) *
           stbtt_ScaleForMappingEmToPixels(&impl->info, static_cast<float>(pixelSize));
}

const Glyph &UiFont::glyph(char32_t codepoint, int pixelSize) {
    const auto key = glyphKey(codepoint, pixelSize);
    if (const auto found = impl->glyphs.find(key); found != impl->glyphs.end())
        return found->second;
    Glyph result;
    if (loaded) {
        // Em-based scale: the font size is the em height, as in CSS and Unreal's font size.
        const float scale =
            stbtt_ScaleForMappingEmToPixels(&impl->info, static_cast<float>(pixelSize));
        int advanceUnits = 0, bearing = 0;
        stbtt_GetCodepointHMetrics(&impl->info, static_cast<int>(codepoint), &advanceUnits,
                                   &bearing);
        result.advance = static_cast<float>(advanceUnits) * scale;
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetCodepointBitmapBox(&impl->info, static_cast<int>(codepoint), scale, scale, &x0,
                                    &y0, &x1, &y1);
        const int w = x1 - x0, h = y1 - y0;
        if (w > 0 && h > 0 && w < 1024 && h < 1024) {
            std::vector<std::uint8_t> coverage(static_cast<std::size_t>(w) * h);
            stbtt_MakeCodepointBitmap(&impl->info, coverage.data(), w, h, w, scale, scale,
                                      static_cast<int>(codepoint));
            if (atlas().packCoverage(static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h),
                                     coverage, result.texels)) {
                result.xOffset = static_cast<float>(x0);
                result.yOffset = static_cast<float>(y0);
                result.width = static_cast<float>(w);
                result.height = static_cast<float>(h);
            }
        }
    } else {
        const int scale = bitmapScale(pixelSize);
        const auto bits = renderer::hudGlyph(codepoint < 128 ? static_cast<char>(codepoint) : '?');
        result.advance = static_cast<float>(4 * scale);
        if (bits != 0) {
            const int w = 3 * scale, h = 5 * scale;
            std::vector<std::uint8_t> coverage(static_cast<std::size_t>(w) * h, 0);
            for (int row = 0; row < 5; ++row)
                for (int col = 0; col < 3; ++col)
                    if ((bits & (1u << ((4 - row) * 3 + (2 - col)))) != 0)
                        for (int dy = 0; dy < scale; ++dy)
                            for (int dx = 0; dx < scale; ++dx)
                                coverage[static_cast<std::size_t>(row * scale + dy) * w +
                                         col * scale + dx] = 255;
            if (atlas().packCoverage(static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h),
                                     coverage, result.texels)) {
                result.xOffset = 0;
                result.yOffset = static_cast<float>(-5 * scale);
                result.width = static_cast<float>(w);
                result.height = static_cast<float>(h);
            }
        }
    }
    return impl->glyphs.emplace(key, result).first->second;
}

float UiFont::advance(char32_t codepoint, int pixelSize) {
    return glyph(codepoint, pixelSize).advance;
}

float UiFont::measure(std::string_view utf8, int pixelSize) {
    float width = 0;
    for (std::size_t i = 0; i < utf8.size();) {
        const auto codepoint = nextCodepoint(utf8, i);
        if (codepoint == '\n')
            continue;
        width += advance(codepoint, pixelSize);
    }
    return width;
}

std::vector<std::string> UiFont::wrap(std::string_view utf8, int pixelSize, float maxWidth) {
    std::vector<std::string> lines;
    std::string current;
    float currentWidth = 0;
    std::string word;
    float wordWidth = 0;
    const auto flushWord = [&]() {
        if (word.empty())
            return;
        if (maxWidth > 0 && currentWidth > 0 && currentWidth + wordWidth > maxWidth) {
            while (!current.empty() && current.back() == ' ')
                current.pop_back();
            lines.push_back(current);
            current.clear();
            currentWidth = 0;
        }
        current += word;
        currentWidth += wordWidth;
        word.clear();
        wordWidth = 0;
    };
    for (std::size_t i = 0; i < utf8.size();) {
        const auto start = i;
        const auto codepoint = nextCodepoint(utf8, i);
        if (codepoint == '\n') {
            flushWord();
            lines.push_back(current);
            current.clear();
            currentWidth = 0;
            continue;
        }
        word.append(utf8.substr(start, i - start));
        wordWidth += advance(codepoint, pixelSize);
        if (codepoint == ' ')
            flushWord();
    }
    flushWord();
    lines.push_back(current);
    return lines;
}

const ImageEntry &UiFont::image(const std::string &key, std::uint32_t width, std::uint32_t height,
                                std::span<const std::uint8_t> rgba) {
    if (const auto found = impl->images.find(key); found != impl->images.end())
        return found->second;
    ImageEntry entry;
    entry.width = width;
    entry.height = height;
    entry.valid = atlas().pack(width, height, rgba, entry.texels);
    return impl->images.emplace(key, entry).first->second;
}

const ImageEntry *UiFont::findImage(const std::string &key) const {
    const auto found = impl->images.find(key);
    return found == impl->images.end() ? nullptr : &found->second;
}

UiFont::UiFont(const std::filesystem::path &file, UiFont &host) : UiFont(file) {
    atlasHost = &host;
}

void UiFont::attachFace(bool bold, bool italic, std::shared_ptr<UiFont> font) {
    faces[(bold ? 1 : 0) + (italic ? 2 : 0)] = std::move(font);
}

UiFont &UiFont::face(bool bold, bool italic) noexcept {
    const auto &found = faces[(bold ? 1 : 0) + (italic ? 2 : 0)];
    return found && found->ok() ? *found : *this;
}

FontFamilyFile parseFontFamily(std::string_view text) {
    FontFamilyFile family;
    bool sawVersion = false;
    std::istringstream in{std::string(text)};
    std::string line;
    int number = 0;
    while (std::getline(in, line)) {
        ++number;
        const auto hash = line.find('#');
        if (hash != std::string::npos)
            line.erase(hash);
        std::istringstream words(line);
        std::string key, value, extra;
        if (!(words >> key))
            continue;
        const auto fail = [&](const std::string &reason) {
            throw std::runtime_error("font family line " + std::to_string(number) + ": " + reason);
        };
        if (!sawVersion) {
            if (key != "fps-font" || !(words >> value) || value != "1" || (words >> extra))
                fail("expected 'fps-font 1' (unsupported version or missing header)");
            sawVersion = true;
            continue;
        }
        if (!(words >> std::ws) || !(std::getline(words, value))) {
            fail("missing value for '" + key + "'");
        }
        const auto first = value.find_first_not_of(" \t");
        const auto last = value.find_last_not_of(" \t\r");
        if (first == std::string::npos || value[first] != '"' || value[last] != '"' ||
            last == first)
            fail("value for '" + key + "' must be a quoted path");
        const std::string path = value.substr(first + 1, last - first - 1);
        if (path.empty())
            fail("empty path for '" + key + "'");
        if (key == "regular")
            family.regular = path;
        else if (key == "bold")
            family.bold = path;
        else if (key == "italic")
            family.italic = path;
        else if (key == "bold-italic")
            family.boldItalic = path;
        else
            fail("unknown key '" + key + "'");
    }
    if (!sawVersion)
        throw std::runtime_error("font family: missing 'fps-font 1' header");
    if (family.regular.empty())
        throw std::runtime_error("font family: 'regular' face is required");
    return family;
}

std::shared_ptr<UiFont> loadUiFont(const std::filesystem::path &file, std::string *diagnostic) {
    if (file.extension() != ".fpsfont") {
        auto font = std::make_shared<UiFont>(file);
        if (diagnostic)
            *diagnostic = font->diagnostic();
        return font;
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        if (diagnostic)
            *diagnostic = "cannot open font family " + file.string();
        return std::make_shared<UiFont>();
    }
    const std::string text((std::istreambuf_iterator<char>(in)), {});
    FontFamilyFile family;
    try {
        family = parseFontFamily(text);
    } catch (const std::exception &error) {
        if (diagnostic)
            *diagnostic = file.string() + ": " + error.what();
        return std::make_shared<UiFont>();
    }
    if (diagnostic)
        diagnostic->clear();
    const auto folder = file.parent_path();
    auto regular = std::make_shared<UiFont>(folder / family.regular);
    if (!regular->ok()) {
        if (diagnostic)
            *diagnostic = regular->diagnostic();
        return std::make_shared<UiFont>();
    }
    const auto attach = [&](const std::string &path, bool bold, bool italic) {
        if (path.empty())
            return;
        auto face = std::make_shared<UiFont>(folder / path, *regular);
        if (!face->ok() && diagnostic && diagnostic->empty())
            *diagnostic = face->diagnostic() + " (using the regular face)";
        regular->attachFace(bold, italic, std::move(face));
    };
    attach(family.bold, true, false);
    attach(family.italic, false, true);
    attach(family.boldItalic, true, true);
    return regular;
}

} // namespace fps::ui
