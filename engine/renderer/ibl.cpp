#include "engine/renderer/ibl.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace fps::renderer {
namespace {

constexpr float pi = 3.14159265358979f;

float smoothstep(float edge0, float edge1, float value) noexcept {
    const float t = std::clamp((value - edge0) / (edge1 - edge0), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

Rgb mix(const Rgb &a, const Rgb &b, float t) noexcept {
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

Direction normalize(const Direction &v) noexcept {
    const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    return {v[0] / length, v[1] / length, v[2] / length};
}

Direction cross(const Direction &a, const Direction &b) noexcept {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

float dot(const Direction &a, const Direction &b) noexcept {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// Low-discrepancy sample i of n (Hammersley).
std::array<float, 2> hammersley(std::uint32_t i, std::uint32_t n) noexcept {
    auto bits = i;
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return {static_cast<float>(i) / static_cast<float>(n),
            static_cast<float>(bits) * 2.3283064365386963e-10f};
}

// GGX-distributed half vector around `normal` for alpha = roughness^2.
Direction importanceSampleGgx(const std::array<float, 2> &xi, float roughness,
                              const Direction &normal) noexcept {
    const float alpha = roughness * roughness;
    const float phi = 2.f * pi * xi[0];
    const float cosTheta = std::sqrt((1.f - xi[1]) / (1.f + (alpha * alpha - 1.f) * xi[1]));
    const float sinTheta = std::sqrt(std::max(0.f, 1.f - cosTheta * cosTheta));
    const Direction local{sinTheta * std::cos(phi), sinTheta * std::sin(phi), cosTheta};
    const Direction up = std::abs(normal[2]) < .999f ? Direction{0, 0, 1} : Direction{1, 0, 0};
    const auto tangent = normalize(cross(up, normal));
    const auto bitangent = cross(normal, tangent);
    return normalize({tangent[0] * local[0] + bitangent[0] * local[1] + normal[0] * local[2],
                      tangent[1] * local[0] + bitangent[1] * local[1] + normal[1] * local[2],
                      tangent[2] * local[0] + bitangent[2] * local[1] + normal[2] * local[2]});
}

} // namespace

Rgb skyRadiance(const SkyGradient &sky, const Direction &direction) noexcept {
    const float elevation = direction[1];
    if (elevation < 0)
        return mix(sky.ground, sky.horizon, smoothstep(-.28f, 0.f, elevation));
    return mix(sky.horizon, sky.zenith, smoothstep(.02f, .78f, elevation));
}

Direction cubeTexelDirection(std::uint32_t face, std::uint32_t x, std::uint32_t y,
                             std::uint32_t size) noexcept {
    const float u = 2.f * (static_cast<float>(x) + .5f) / static_cast<float>(size) - 1.f;
    const float v = 2.f * (static_cast<float>(y) + .5f) / static_cast<float>(size) - 1.f;
    switch (face) {
    case 0:
        return normalize({1, -v, -u});
    case 1:
        return normalize({-1, -v, u});
    case 2:
        return normalize({u, 1, v});
    case 3:
        return normalize({u, -1, -v});
    case 4:
        return normalize({u, -v, 1});
    default:
        return normalize({-u, -v, -1});
    }
}

std::uint32_t prefilteredLevels(std::uint32_t size) noexcept {
    std::uint32_t levels = 1;
    for (auto side = size; side > 4; side /= 2)
        ++levels;
    return levels;
}

PrefilteredCube prefilterSky(const SkyGradient &sky, std::uint32_t size, std::uint32_t samples) {
    if (size < 4 || size > 1024 || (size & (size - 1)) != 0 || samples == 0)
        throw std::invalid_argument("reflection capture size must be a power of two in 4..1024");
    PrefilteredCube cube;
    cube.size = size;
    cube.levels = prefilteredLevels(size);
    cube.mips.resize(cube.levels);
    for (std::uint32_t level = 0; level < cube.levels; ++level) {
        const auto side = size >> level;
        const float roughness =
            cube.levels > 1 ? static_cast<float>(level) / static_cast<float>(cube.levels - 1) : 0;
        auto &texels = cube.mips[level];
        texels.resize(static_cast<std::size_t>(6) * side * side * 4);
        for (std::uint32_t face = 0; face < 6; ++face)
            for (std::uint32_t y = 0; y < side; ++y)
                for (std::uint32_t x = 0; x < side; ++x) {
                    const auto normal = cubeTexelDirection(face, x, y, side);
                    Rgb sum{0, 0, 0};
                    float weight = 0;
                    if (level == 0) {
                        sum = skyRadiance(sky, normal);
                        weight = 1;
                    } else {
                        // N = V = R (Karis); samples weighted by NoL.
                        for (std::uint32_t i = 0; i < samples; ++i) {
                            const auto h =
                                importanceSampleGgx(hammersley(i, samples), roughness, normal);
                            const float voh = dot(normal, h);
                            const Direction l{2 * voh * h[0] - normal[0],
                                              2 * voh * h[1] - normal[1],
                                              2 * voh * h[2] - normal[2]};
                            const float nol = dot(normal, l);
                            if (nol <= 0)
                                continue;
                            const auto radiance = skyRadiance(sky, l);
                            for (int c = 0; c < 3; ++c)
                                sum[c] += radiance[c] * nol;
                            weight += nol;
                        }
                    }
                    auto *texel =
                        &texels[((static_cast<std::size_t>(face) * side + y) * side + x) * 4];
                    for (int c = 0; c < 3; ++c)
                        texel[c] = weight > 0 ? sum[c] / weight : 0;
                    texel[3] = 1;
                }
    }
    return cube;
}

std::vector<float> environmentBrdfLut(std::uint32_t size, std::uint32_t samples) {
    if (size == 0 || size > 1024 || samples == 0)
        throw std::invalid_argument("BRDF lookup table size must be 1..1024");
    std::vector<float> table(static_cast<std::size_t>(size) * size * 2);
    const Direction normal{0, 0, 1};
    for (std::uint32_t y = 0; y < size; ++y) {
        const float roughness = (static_cast<float>(y) + .5f) / static_cast<float>(size);
        const float alpha = roughness * roughness;
        for (std::uint32_t x = 0; x < size; ++x) {
            const float nov = (static_cast<float>(x) + .5f) / static_cast<float>(size);
            const Direction view{std::sqrt(1.f - nov * nov), 0, nov};
            float scale = 0, bias = 0;
            for (std::uint32_t i = 0; i < samples; ++i) {
                const auto h = importanceSampleGgx(hammersley(i, samples), roughness, normal);
                const float voh = dot(view, h);
                const Direction l{2 * voh * h[0] - view[0], 2 * voh * h[1] - view[1],
                                  2 * voh * h[2] - view[2]};
                const float nol = std::max(l[2], 0.f);
                const float noh = std::max(h[2], 0.f);
                if (nol <= 0)
                    continue;
                // Height-correlated Smith, matching scene.frag's visibility term.
                const float a2 = alpha * alpha;
                const float lambdaV = nol * std::sqrt(nov * nov * (1 - a2) + a2);
                const float lambdaL = nov * std::sqrt(nol * nol * (1 - a2) + a2);
                const float visibility = .5f / std::max(lambdaV + lambdaL, 1e-5f);
                const float g = visibility * 4.f * nol * std::max(voh, 0.f) / std::max(noh, 1e-5f);
                const float fresnel = std::pow(1.f - std::max(voh, 0.f), 5.f);
                scale += (1 - fresnel) * g;
                bias += fresnel * g;
            }
            auto *texel = &table[(static_cast<std::size_t>(y) * size + x) * 2];
            texel[0] = scale / static_cast<float>(samples);
            texel[1] = bias / static_cast<float>(samples);
        }
    }
    return table;
}

std::uint16_t toHalf(float value) noexcept {
    if (std::isnan(value))
        return 0x7e00;
    const auto bits = std::bit_cast<std::uint32_t>(value);
    const std::uint16_t sign = static_cast<std::uint16_t>((bits >> 16) & 0x8000u);
    const float magnitude = std::min(std::abs(value), 65504.f);
    if (magnitude < 6.103515625e-05f) { // subnormal half
        const auto mantissa =
            static_cast<std::uint16_t>(std::lround(magnitude / 5.960464477539063e-08f));
        return static_cast<std::uint16_t>(sign | mantissa);
    }
    int exponent = 0;
    const float fraction = std::frexp(magnitude, &exponent); // magnitude = fraction * 2^exponent
    auto mantissa = static_cast<std::uint32_t>(std::lround((fraction * 2.f - 1.f) * 1024.f));
    auto biased = exponent - 1 + 15;
    if (mantissa == 1024) {
        mantissa = 0;
        ++biased;
    }
    if (biased >= 31)
        return static_cast<std::uint16_t>(sign | 0x7bff);
    return static_cast<std::uint16_t>(sign | (biased << 10) | mantissa);
}

} // namespace fps::renderer
