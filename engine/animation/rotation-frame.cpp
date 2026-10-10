#include "engine/animation/rotation-frame.hpp"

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
    return magnitude > 1e-8f ? scaled(value, 1 / magnitude) : fallback;
}

} // namespace

core::Vec3 RotationFrame::apply(core::Vec3 value) const {
    return add(add(scaled(columns[0], value.x), scaled(columns[1], value.y)),
               scaled(columns[2], value.z));
}

RotationFrame RotationFrame::transposed() const {
    RotationFrame result;
    result.columns[0] = {columns[0].x, columns[1].x, columns[2].x};
    result.columns[1] = {columns[0].y, columns[1].y, columns[2].y};
    result.columns[2] = {columns[0].z, columns[1].z, columns[2].z};
    return result;
}

RotationFrame operator*(const RotationFrame &left, const RotationFrame &right) {
    RotationFrame result;
    for (int column = 0; column < 3; ++column)
        result.columns[static_cast<std::size_t>(column)] =
            left.apply(right.columns[static_cast<std::size_t>(column)]);
    return result;
}

RotationFrame rotationX(float radians) {
    RotationFrame result;
    result.columns[1] = {0, std::cos(radians), std::sin(radians)};
    result.columns[2] = {0, -std::sin(radians), std::cos(radians)};
    return result;
}

RotationFrame rotationY(float radians) {
    RotationFrame result;
    result.columns[0] = {std::cos(radians), 0, -std::sin(radians)};
    result.columns[2] = {std::sin(radians), 0, std::cos(radians)};
    return result;
}

RotationFrame rotationZ(float radians) {
    RotationFrame result;
    result.columns[0] = {std::cos(radians), std::sin(radians), 0};
    result.columns[1] = {-std::sin(radians), std::cos(radians), 0};
    return result;
}

RotationFrame rotationFromQuaternion(const std::array<float, 4> &quaternion) {
    const float x = quaternion[0], y = quaternion[1], z = quaternion[2], w = quaternion[3];
    RotationFrame result;
    result.columns[0] = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)};
    result.columns[1] = {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)};
    result.columns[2] = {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
    return result;
}

std::array<float, 4> quaternionFromRotation(const RotationFrame &rotation) {
    const float m00 = rotation.columns[0].x, m11 = rotation.columns[1].y,
                m22 = rotation.columns[2].z;
    const float m01 = rotation.columns[1].x, m10 = rotation.columns[0].y,
                m02 = rotation.columns[2].x, m20 = rotation.columns[0].z;
    const float m12 = rotation.columns[2].y, m21 = rotation.columns[1].z;
    std::array<float, 4> quaternion{};
    const float trace = m00 + m11 + m22;
    if (trace > 0) {
        const float scale = std::sqrt(trace + 1) * 2;
        quaternion = {(m21 - m12) / scale, (m02 - m20) / scale, (m10 - m01) / scale, .25f * scale};
    } else if (m00 > m11 && m00 > m22) {
        const float scale = std::sqrt(1 + m00 - m11 - m22) * 2;
        quaternion = {.25f * scale, (m01 + m10) / scale, (m02 + m20) / scale, (m21 - m12) / scale};
    } else if (m11 > m22) {
        const float scale = std::sqrt(1 + m11 - m00 - m22) * 2;
        quaternion = {(m01 + m10) / scale, .25f * scale, (m12 + m21) / scale, (m02 - m20) / scale};
    } else {
        const float scale = std::sqrt(1 + m22 - m00 - m11) * 2;
        quaternion = {(m02 + m20) / scale, (m12 + m21) / scale, .25f * scale, (m10 - m01) / scale};
    }
    const float magnitude =
        std::sqrt(quaternion[0] * quaternion[0] + quaternion[1] * quaternion[1] +
                  quaternion[2] * quaternion[2] + quaternion[3] * quaternion[3]);
    for (auto &value : quaternion)
        value /= magnitude;
    return quaternion;
}

RotationFrame rotationFromTo(core::Vec3 from, core::Vec3 to) {
    from = normalized(from);
    to = normalized(to);
    const auto axis = cross(from, to);
    const float sine = length(axis);
    const float cosine = dot(from, to);
    if (sine < 1e-6f) {
        if (cosine > 0)
            return {};
        const auto perpendicular =
            normalized(std::abs(from.x) < .9f ? cross(from, {1, 0, 0}) : cross(from, {0, 1, 0}));
        RotationFrame result;
        result.columns[0] = sub(scaled(perpendicular, 2 * perpendicular.x), {1, 0, 0});
        result.columns[1] = sub(scaled(perpendicular, 2 * perpendicular.y), {0, 1, 0});
        result.columns[2] = sub(scaled(perpendicular, 2 * perpendicular.z), {0, 0, 1});
        return result;
    }
    const auto unitAxis = scaled(axis, 1 / sine);
    const float t = 1 - cosine;
    RotationFrame result;
    result.columns[0] = {t * unitAxis.x * unitAxis.x + cosine,
                         t * unitAxis.x * unitAxis.y + sine * unitAxis.z,
                         t * unitAxis.x * unitAxis.z - sine * unitAxis.y};
    result.columns[1] = {t * unitAxis.x * unitAxis.y - sine * unitAxis.z,
                         t * unitAxis.y * unitAxis.y + cosine,
                         t * unitAxis.y * unitAxis.z + sine * unitAxis.x};
    result.columns[2] = {t * unitAxis.x * unitAxis.z + sine * unitAxis.y,
                         t * unitAxis.y * unitAxis.z - sine * unitAxis.x,
                         t * unitAxis.z * unitAxis.z + cosine};
    return result;
}

RotationFrame alignFrames(core::Vec3 fromX, core::Vec3 fromY, core::Vec3 toX, core::Vec3 toY) {
    const auto frame = [](core::Vec3 x, core::Vec3 hint) {
        x = normalized(x);
        const auto z = normalized(cross(x, hint), normalized(cross(x, {0, 1, 0})));
        const auto y = cross(z, x);
        RotationFrame result;
        result.columns = {x, y, z};
        return result;
    };
    return frame(toX, toY) * frame(fromX, fromY).transposed();
}

} // namespace fps::animation
