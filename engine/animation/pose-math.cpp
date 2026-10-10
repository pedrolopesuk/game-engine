#include "engine/animation/pose-math.hpp"

#include <algorithm>
#include <cmath>

namespace fps::animation {
namespace {

core::Vec3 add(core::Vec3 a, core::Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

core::Vec3 sub(core::Vec3 a, core::Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

core::Vec3 scaled(core::Vec3 value, float scale) {
    return {value.x * scale, value.y * scale, value.z * scale};
}

float dot(core::Vec3 a, core::Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

core::Vec3 cross(core::Vec3 a, core::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float length(core::Vec3 value) {
    return std::sqrt(dot(value, value));
}

core::Vec3 normalized(core::Vec3 value, core::Vec3 fallback = {0, 0, 1}) {
    const float magnitude = length(value);
    return magnitude > 1e-6f && std::isfinite(magnitude) ? scaled(value, 1 / magnitude) : fallback;
}

} // namespace

core::Vec3 eulerFromRotation(const core::Mat4 &matrix) {
    // core::modelMatrix composes Rz * Ry * Rx.
    const float sinY = std::clamp(-matrix.at(2, 0), -1.f, 1.f);
    const float y = std::asin(sinY);
    if (std::abs(sinY) > .9999f) {
        // Gimbal lock: fold Z into X.
        return {std::atan2(-matrix.at(1, 2), matrix.at(1, 1)), y, 0};
    }
    return {std::atan2(matrix.at(2, 1), matrix.at(2, 2)), y,
            std::atan2(matrix.at(1, 0), matrix.at(0, 0))};
}

core::Vec3 solveTwoBoneElbow(core::Vec3 shoulder, core::Vec3 target, core::Vec3 pole, float upper,
                             float lower, core::Vec3 &reached) {
    const auto toTarget = sub(target, shoulder);
    const auto direction = normalized(toTarget);
    const float minimum = std::abs(upper - lower) + 1e-4f;
    const float maximum = upper + lower - 1e-4f;
    const float distance = std::clamp(length(toTarget), minimum, maximum);
    reached = add(shoulder, scaled(direction, distance));
    auto bend = sub(pole, shoulder);
    bend = sub(bend, scaled(direction, dot(bend, direction)));
    bend = normalized(bend, normalized(cross(direction, {1, 0, 0}), {0, 1, 0}));
    const float along = (upper * upper - lower * lower + distance * distance) / (2 * distance);
    const float height = std::sqrt(std::max(0.f, upper * upper - along * along));
    return add(add(shoulder, scaled(direction, along)), scaled(bend, height));
}

} // namespace fps::animation
