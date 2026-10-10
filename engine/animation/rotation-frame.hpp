#pragma once

#include "engine/core/camera.hpp"

#include <array>

namespace fps::animation {

// 3x3 rotation basis with column-major axes, independent of skeletal or weapon presentation.
struct RotationFrame {
    std::array<core::Vec3, 3> columns{core::Vec3{1, 0, 0}, core::Vec3{0, 1, 0},
                                      core::Vec3{0, 0, 1}};

    core::Vec3 apply(core::Vec3 value) const;
    RotationFrame transposed() const;
};

RotationFrame operator*(const RotationFrame &left, const RotationFrame &right);
RotationFrame rotationX(float radians);
RotationFrame rotationY(float radians);
RotationFrame rotationZ(float radians);
RotationFrame rotationFromQuaternion(const std::array<float, 4> &quaternion);
std::array<float, 4> quaternionFromRotation(const RotationFrame &rotation);

// Smallest rotation taking direction `from` onto `to`; inputs may be non-unit.
RotationFrame rotationFromTo(core::Vec3 from, core::Vec3 to);

// Rotation taking frame (fromX, fromY) onto (toX, toY): X maps exactly, Y is the closest roll.
RotationFrame alignFrames(core::Vec3 fromX, core::Vec3 fromY, core::Vec3 toX, core::Vec3 toY);

} // namespace fps::animation
