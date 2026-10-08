#pragma once

#include <cstdint>
#include <string_view>

namespace fps::renderer {

enum class Tonemapper : std::uint8_t {
    // Clamp to [0, 1]; identical to the previous 8-bit scene target.
    None,
    Reinhard,
    // Krzysztof Narkowicz's published ACES filmic curve fit (public formula).
    AcesFitted,
};

std::string_view tonemapperName(Tonemapper tonemapper) noexcept;

// Final-image controls applied by the composite pass to the HDR scene color. Color grading fields
// default to identity; FXAA is an independent image-level filter enabled by default.
struct PostProcessSettings {
    float exposure = 1.0f;
    Tonemapper tonemapper = Tonemapper::None;
    float contrast = 1.0f;
    float saturation = 1.0f;
    // 0 disables; 1 darkens the corners fully.
    float vignette = 0.0f;
    bool fxaa = true;
    friend bool operator==(const PostProcessSettings &, const PostProcessSettings &) = default;
};

inline constexpr float minExposure = 1.0f / 64.0f;
inline constexpr float maxExposure = 64.0f;
inline constexpr float maxContrast = 4.0f;
inline constexpr float maxSaturation = 4.0f;

// Throws std::invalid_argument naming the offending field and its valid range for non-finite or
// out-of-range values and unknown tonemappers.
void validatePostProcess(const PostProcessSettings &settings);

// CPU reference of the composite shader's per-pixel transform for one linear RGB value before
// vignette. Used by tests to pin the shader's identity and tonemapper behavior.
struct LinearColor {
    float r = 0;
    float g = 0;
    float b = 0;
};
LinearColor applyPostProcess(const PostProcessSettings &settings, LinearColor color) noexcept;

} // namespace fps::renderer
