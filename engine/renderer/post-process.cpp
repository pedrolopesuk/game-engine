#include "engine/renderer/post-process.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace fps::renderer {
namespace {

void requireRange(float value, float minimum, float maximum, const char *field) {
    if (!std::isfinite(value) || value < minimum || value > maximum)
        throw std::invalid_argument(std::string("post-process ") + field + " must be within [" +
                                    std::to_string(minimum) + ", " + std::to_string(maximum) + "]");
}

float clamp01(float value) noexcept {
    return std::clamp(value, 0.0f, 1.0f);
}

float acesFitted(float x) noexcept {
    constexpr float a = 2.51f;
    constexpr float b = 0.03f;
    constexpr float c = 2.43f;
    constexpr float d = 0.59f;
    constexpr float e = 0.14f;
    return clamp01((x * (a * x + b)) / (x * (c * x + d) + e));
}

} // namespace

std::string_view tonemapperName(Tonemapper tonemapper) noexcept {
    switch (tonemapper) {
    case Tonemapper::None:
        return "none";
    case Tonemapper::Reinhard:
        return "reinhard";
    case Tonemapper::AcesFitted:
        return "aces-fitted";
    }
    return "unknown";
}

void validatePostProcess(const PostProcessSettings &settings) {
    requireRange(settings.exposure, minExposure, maxExposure, "exposure");
    requireRange(settings.contrast, 0.0f, maxContrast, "contrast");
    requireRange(settings.saturation, 0.0f, maxSaturation, "saturation");
    requireRange(settings.vignette, 0.0f, 1.0f, "vignette");
    switch (settings.tonemapper) {
    case Tonemapper::None:
    case Tonemapper::Reinhard:
    case Tonemapper::AcesFitted:
        return;
    }
    throw std::invalid_argument("post-process tonemapper is unknown");
}

LinearColor applyPostProcess(const PostProcessSettings &settings, LinearColor color) noexcept {
    // Mirrors engine/renderer/shaders/composite.frag; identity steps are skipped so default
    // settings reproduce the input exactly.
    float channels[3] = {color.r, color.g, color.b};
    for (auto &channel : channels) {
        if (settings.exposure != 1.0f)
            channel *= settings.exposure;
        if (settings.tonemapper == Tonemapper::Reinhard)
            channel = channel / (1.0f + channel);
        else if (settings.tonemapper == Tonemapper::AcesFitted)
            channel = acesFitted(channel);
        channel = clamp01(channel);
    }
    if (settings.saturation != 1.0f) {
        const float luminance =
            0.2126f * channels[0] + 0.7152f * channels[1] + 0.0722f * channels[2];
        for (auto &channel : channels)
            channel = luminance + (channel - luminance) * settings.saturation;
    }
    if (settings.contrast != 1.0f) {
        for (auto &channel : channels)
            channel = (channel - 0.5f) * settings.contrast + 0.5f;
    }
    return {clamp01(channels[0]), clamp01(channels[1]), clamp01(channels[2])};
}

} // namespace fps::renderer
