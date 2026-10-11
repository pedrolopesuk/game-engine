#pragma once

// Image-based lighting data (ADR 0054), API-free so it is unit tested without a GPU. The sky is
// the ADR 0043 analytic horizon/zenith gradient, so its GGX-prefiltered reflection cubemap and
// the split-sum BRDF lookup table are computed on the CPU and uploaded when the sky or the
// Reflections quality changes.

#include <array>
#include <cstdint>
#include <vector>

namespace fps::renderer {

using Rgb = std::array<float, 3>;
using Direction = std::array<float, 3>;

struct SkyGradient {
    Rgb horizon{};
    Rgb zenith{};
    Rgb ground{}; // straight down; sky.frag uses horizon * 0.82
    bool operator==(const SkyGradient &) const = default;
};

// Radiance along a unit direction; mirrors shaders/sky.frag (ground = horizon * 0.82 there).
Rgb skyRadiance(const SkyGradient &sky, const Direction &direction) noexcept;

// Unit direction through the centre of texel (x, y) of cube face `face` (+X, -X, +Y, -Y, +Z, -Z,
// Vulkan cube-map conventions).
Direction cubeTexelDirection(std::uint32_t face, std::uint32_t x, std::uint32_t y,
                             std::uint32_t size) noexcept;

// Mip chain of a cube map: mip 0 is `size` texels wide, each further level halves down to 4, and
// mip m holds GGX roughness m / (levels - 1). Texels are linear RGBA floats, face-major per level.
struct PrefilteredCube {
    std::uint32_t size = 0;
    std::uint32_t levels = 0;
    std::vector<std::vector<float>> mips; // [level] = 6 * side * side * 4 floats
};
std::uint32_t prefilteredLevels(std::uint32_t size) noexcept;
PrefilteredCube prefilterSky(const SkyGradient &sky, std::uint32_t size,
                             std::uint32_t samples = 64);

// Split-sum environment BRDF (Karis): texel (x, y) holds the scale and bias applied to F0 for
// NoV = (x + 0.5) / size and roughness = (y + 0.5) / size. Two floats per texel.
std::vector<float> environmentBrdfLut(std::uint32_t size, std::uint32_t samples = 128);

// IEEE half-float bits for GPU upload (round to nearest, saturating to the half range).
std::uint16_t toHalf(float value) noexcept;

} // namespace fps::renderer
