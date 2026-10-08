#include "engine/renderer/lighting.hpp"

#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

float dot(fps::core::Vec3 a, fps::core::Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

fps::core::Vec3 cross(fps::core::Vec3 a, fps::core::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

fps::core::Vec3 scale(fps::core::Vec3 value, float factor) {
    return {value.x * factor, value.y * factor, value.z * factor};
}

fps::core::Vec3 normalize(fps::core::Vec3 value) {
    return scale(value, 1.0f / std::sqrt(dot(value, value)));
}

} // namespace

int main() {
    try {
        using namespace fps;
        const core::Vec3 direction = normalize({0.5f, 0.70710678f, 0.5f});
        const renderer::Bounds bounds{{-8, -2, -5}, {6, 4, 9}};
        constexpr unsigned resolution = 2048;
        const auto matrix = renderer::lightViewProjection(direction, bounds, resolution);
        for (const float x : {bounds.minimum.x, bounds.maximum.x}) {
            for (const float y : {bounds.minimum.y, bounds.maximum.y}) {
                for (const float z : {bounds.minimum.z, bounds.maximum.z}) {
                    const auto clip = renderer::transformPoint(matrix, {x, y, z});
                    require(std::abs(clip.x) <= 1 && std::abs(clip.y) <= 1 && clip.z >= 0 &&
                                clip.z <= 1,
                            "sun matrix must enclose scene bounds in Vulkan clip space");
                }
            }
        }

        const core::Vec3 forward{-direction.x, -direction.y, -direction.z};
        const auto right = normalize(cross(forward, {0, 1, 0}));
        const float radius = std::sqrt(7.0f * 7.0f + 3.0f * 3.0f + 7.0f * 7.0f);
        const float texel = 2 * radius / static_cast<float>(resolution);
        const auto motion = scale(right, texel * 0.2f);
        const renderer::Bounds stableBounds{{-7, -3, -7}, {7, 3, 7}};
        const auto stableMatrix =
            renderer::lightViewProjection(direction, stableBounds, resolution);
        renderer::Bounds shifted{stableBounds.minimum, stableBounds.maximum};
        shifted.minimum = {stableBounds.minimum.x + motion.x, stableBounds.minimum.y + motion.y,
                           stableBounds.minimum.z + motion.z};
        shifted.maximum = {stableBounds.maximum.x + motion.x, stableBounds.maximum.y + motion.y,
                           stableBounds.maximum.z + motion.z};
        const auto snapped = renderer::lightViewProjection(direction, shifted, resolution);
        const core::Vec3 sample{1, 0.5f, 2};
        const auto originalPoint = renderer::transformPoint(stableMatrix, sample);
        const auto shiftedPoint = renderer::transformPoint(snapped, sample);
        require(std::abs(originalPoint.x - shiftedPoint.x) < 0.0001f &&
                    std::abs(originalPoint.y - shiftedPoint.y) < 0.0001f &&
                    std::abs(originalPoint.z - shiftedPoint.z) < 0.0001f,
                "sub-texel bounds movement must leave a fixed point's projection stable");

        std::optional<renderer::Bounds> accumulated;
        renderer::includeBox(accumulated, {1, 2, 3}, {2, 1, 4});
        renderer::includeBox(accumulated, {-4, 0, 1}, {1, 1, 1});
        require(accumulated && accumulated->minimum.x == -5 && accumulated->minimum.y == -1 &&
                    accumulated->minimum.z == -1 && accumulated->maximum.x == 3 &&
                    accumulated->maximum.y == 3 && accumulated->maximum.z == 7,
                "scene-bound accumulation must include every submitted box");

        bool rejected = false;
        try {
            (void)renderer::lightViewProjection(direction, bounds, 0);
        } catch (const std::invalid_argument &) {
            rejected = true;
        }
        require(rejected, "zero shadow resolution must be rejected");
        std::cout << "Sun shadow fitting, texel snapping and bounds passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
