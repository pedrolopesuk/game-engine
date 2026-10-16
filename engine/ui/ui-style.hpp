#pragma once

// UI style assets (`.fpsuistyle`, ADR 0063 part 8): reusable look for buttons, sliders, check
// boxes, text and borders. A style has four interaction states; each state field falls back to the
// state before it (pressed -> hovered -> normal, disabled -> normal), then to the style's base
// field, then to the caller's fallback. Pure data and text: no renderer types.
//
// Format (version 1):
//   fps-ui-style 1
//   name "Primary"              (optional)
//   font-size 16
//   padding 14 8 14 8           (left top right bottom)
//   corner-radius 6
//   border-width 1
//   state normal background #RRGGBBAA foreground #RRGGBBAA border #RRGGBBAA image "textures/a.png"
//   state hovered background #...
//   state pressed ...
//   state disabled ...
// Every key is optional. Colours use the Rich Text hex forms (#RGB, #RRGGBB, #RRGGBBAA).

#include "engine/scene/asset-schema.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace fps::ui {

enum class StyleState : int { Normal = 0, Hovered, Pressed, Disabled };
inline constexpr int styleStateCount = 4;

struct StyleStateFields {
    std::optional<scene::Color> background;
    std::optional<scene::Color> foreground;
    std::optional<scene::Color> border;
    std::string image; // project-relative texture, empty = none
};

struct UiStyle {
    std::string name;
    std::optional<float> fontSize;
    std::optional<std::array<float, 4>> padding; // left, top, right, bottom
    std::optional<float> cornerRadius;
    std::optional<float> borderWidth;
    std::array<StyleStateFields, styleStateCount> states{};
    // Which states were written, so a round trip keeps an empty state empty.
    std::array<bool, styleStateCount> stateWritten{};
};

// The values a widget draws with after the style is resolved.
struct ResolvedStyle {
    scene::Color background{0, 0, 0, 0};
    scene::Color foreground{1, 1, 1, 1};
    scene::Color border{0, 0, 0, 0};
    std::string image;
    float fontSize = 16;
    float cornerRadius = 0;
    float borderWidth = 0;
    std::array<float, 4> padding{0, 0, 0, 0};
};

// Throws std::runtime_error with the line number for an unknown version, key, state or value.
UiStyle parseUiStyle(std::string_view text);
// Canonical text: parseUiStyle(writeUiStyle(s)) yields the same style.
std::string writeUiStyle(const UiStyle &style);

// Resolves `state` against `style`, filling each missing field from `fallback`.
ResolvedStyle resolveUiStyle(const UiStyle &style, StyleState state,
                             const ResolvedStyle &fallback = {});

} // namespace fps::ui
