#include "engine/audio/spatial-audio.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fps::audio {
namespace {

core::Vec3 subtract(core::Vec3 left, core::Vec3 right) {
    return {left.x - right.x, left.y - right.y, left.z - right.z};
}
core::Vec3 cross(core::Vec3 left, core::Vec3 right) {
    return {left.y * right.z - left.z * right.y, left.z * right.x - left.x * right.z,
            left.x * right.y - left.y * right.x};
}
float dot(core::Vec3 left, core::Vec3 right) {
    return left.x * right.x + left.y * right.y + left.z * right.z;
}
float length(core::Vec3 value) {
    return std::sqrt(dot(value, value));
}
core::Vec3 normalized(core::Vec3 value) {
    const float size = length(value);
    if (!std::isfinite(size) || size < 1e-6f)
        throw std::invalid_argument("listener forward/up vectors must be finite and non-zero");
    return {value.x / size, value.y / size, value.z / size};
}

} // namespace

SpatialAttenuation spatialAttenuation(core::Vec3 listenerPosition, core::Vec3 listenerForward,
                                      core::Vec3 listenerUp, core::Vec3 sourcePosition,
                                      float minimumDistance, float maximumDistance,
                                      AttenuationCurve curve) {
    if (!std::isfinite(minimumDistance) || !std::isfinite(maximumDistance) ||
        minimumDistance <= 0 || maximumDistance <= minimumDistance)
        throw std::invalid_argument("spatial distance range requires 0 < min < max");
    if (curve != AttenuationCurve::InverseDistance && curve != AttenuationCurve::Linear)
        throw std::invalid_argument("unsupported spatial attenuation curve");
    const auto forward = normalized(listenerForward);
    const auto up = normalized(listenerUp);
    const auto right = normalized(cross(forward, up));
    const auto offset = subtract(sourcePosition, listenerPosition);
    const float distance = length(offset);
    if (!std::isfinite(distance))
        throw std::invalid_argument("listener and source positions must be finite");
    float attenuation = 0;
    if (distance < maximumDistance) {
        if (curve == AttenuationCurve::InverseDistance)
            attenuation = minimumDistance / std::max(distance, minimumDistance);
        else if (curve == AttenuationCurve::Linear)
            attenuation = 1.f - std::max(0.f, distance - minimumDistance) /
                                    (maximumDistance - minimumDistance);
    }
    const auto direction =
        distance > 1e-6f ? core::Vec3{offset.x / distance, offset.y / distance, offset.z / distance}
                         : right;
    return {attenuation, std::clamp(dot(direction, right), -1.f, 1.f)};
}

StereoGains stereoGains(float playbackGain, float masterGain,
                        const SpatialAttenuation &spatial) noexcept {
    const float gain = playbackGain * masterGain * spatial.gain;
    return {gain * std::sqrt((1.f - spatial.pan) * .5f),
            gain * std::sqrt((1.f + spatial.pan) * .5f)};
}

} // namespace fps::audio
