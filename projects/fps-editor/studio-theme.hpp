#pragma once

// Studio editor design system, token layer (ADR 0061). Pure data with no ImGui dependency so the
// palette, metrics and contrast rules are unit-testable. editor-style.hpp maps these tokens onto
// ImGui; nothing else defines editor colors or metrics.

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace fps::editor::studio {

struct Rgba {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    std::uint8_t a = 255;
};

// Same byte layout as IM_COL32 (ABGR in a 32-bit word).
constexpr std::uint32_t pack(Rgba c) {
    return (std::uint32_t(c.a) << 24) | (std::uint32_t(c.b) << 16) | (std::uint32_t(c.g) << 8) |
           std::uint32_t(c.r);
}

constexpr Rgba hex(std::uint32_t rgb) {
    return {std::uint8_t(rgb >> 16), std::uint8_t(rgb >> 8), std::uint8_t(rgb), 255};
}

struct Palette {
    Rgba windowGap;   // visible between areas
    Rgba area;        // area / panel body
    Rgba header;      // area header row
    Rgba toolRow;     // slightly lighter tool rows
    Rgba fieldNumber; // number / slider fields
    Rgba fieldText;   // text fields and dropdowns
    Rgba outline;     // 1 px widget outlines
    Rgba separator;   // panel seams
    Rgba text;
    Rgba textSecondary;
    Rgba textDisabled;
    Rgba hover;
    Rgba pressed;
    Rgba selection;      // selected row
    Rgba accent;         // active / checked blue
    Rgba activeObject;   // active object orange
    Rgba selectedObject; // selected (not active) object outline
};

constexpr Palette dark() {
    return {
        .windowGap = hex(0x1d1d1d),
        .area = hex(0x303030),
        .header = hex(0x303030),
        .toolRow = hex(0x383838),
        .fieldNumber = hex(0x545454),
        .fieldText = hex(0x3d3d3d),
        .outline = hex(0x3a3a3a),
        .separator = hex(0x232323),
        .text = hex(0xe6e6e6),
        .textSecondary = hex(0xb3b3b3),
        .textDisabled = hex(0x8c8c8c),
        .hover = hex(0x4b4b4b),
        .pressed = hex(0x5d5d5d),
        .selection = hex(0x334d80),
        .accent = hex(0x4772b3),
        .activeObject = hex(0xffaf29),
        .selectedObject = hex(0xed9e24),
    };
}

constexpr Palette light() {
    return {
        .windowGap = hex(0xa3a3a3),
        .area = hex(0xbababa),
        .header = hex(0xc8c8c8),
        .toolRow = hex(0xc2c2c2),
        .fieldNumber = hex(0xd6d6d6),
        .fieldText = hex(0xe4e4e4),
        .outline = hex(0x8f8f8f),
        .separator = hex(0x9a9a9a),
        .text = hex(0x1a1a1a),
        .textSecondary = hex(0x3d3d3d),
        .textDisabled = hex(0x555555),
        .hover = hex(0xd0d0d0),
        .pressed = hex(0xe0e0e0),
        .selection = hex(0x99b3e0),
        .accent = hex(0x4772b3),
        .activeObject = hex(0xd98a00),
        .selectedObject = hex(0xc47c00),
    };
}

enum class Theme { Dark, Light };

constexpr Palette palette(Theme theme) {
    return theme == Theme::Light ? light() : dark();
}

constexpr const char *themeName(Theme theme) {
    return theme == Theme::Light ? "light" : "dark";
}

// Preference text: "studio-theme light". Unknown or missing values fall back to Dark.
inline Theme parseTheme(std::string_view text) {
    return text.find("light") != std::string_view::npos ? Theme::Light : Theme::Dark;
}

inline std::string serializeTheme(Theme theme) {
    return std::string("studio-theme ") + themeName(theme) + "\n";
}

// Compact metrics at 1x; rows stay about 20 px, fields 4 px round, panels 6 px round.
namespace metrics {
constexpr float rowHeight = 20;
constexpr float areaHeaderHeight = 24;
constexpr float areaGap = 1;
constexpr float fieldRounding = 4;
constexpr float panelRounding = 6;
constexpr float outlineWidth = 1;
constexpr float tabStripWidth = 28;
constexpr float fontPixels = 13;
constexpr float smallFontPixels = 11;
} // namespace metrics

inline float srgbToLinear(float c) {
    return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f);
}

inline float luminance(Rgba c) {
    return .2126f * srgbToLinear(c.r / 255.f) + .7152f * srgbToLinear(c.g / 255.f) +
           .0722f * srgbToLinear(c.b / 255.f);
}

inline float contrastRatio(Rgba a, Rgba b) {
    const float la = luminance(a);
    const float lb = luminance(b);
    const float hi = la > lb ? la : lb;
    const float lo = la > lb ? lb : la;
    return (hi + .05f) / (lo + .05f);
}

} // namespace fps::editor::studio
