#include "engine/renderer/cascades.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace fps::renderer {
namespace {

bool finite(core::Vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

float dot(core::Vec3 a, core::Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

core::Vec3 add(core::Vec3 a, core::Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

core::Vec3 scale(core::Vec3 value, float factor) {
    return {value.x * factor, value.y * factor, value.z * factor};
}

core::Vec3 cross(core::Vec3 a, core::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

} // namespace

const char *cascadeSettingsError(const CascadeSettings &settings) {
    const auto inRange = [](float value, float low, float high) {
        return std::isfinite(value) && value >= low && value <= high;
    };
    if (settings.count < 1 || settings.count > maxShadowCascades)
        return "count";
    if (!inRange(settings.distance, minCascadeDistance, maxCascadeDistance))
        return "distance";
    if (!inRange(settings.exponent, minCascadeExponent, maxCascadeExponent))
        return "exponent";
    if (!inRange(settings.transitionFraction, 0, maxCascadeTransition))
        return "transition-fraction";
    return nullptr;
}

std::array<float, maxShadowCascades + 1> cascadeSplits(float nearPlane, float shadowDistance,
                                                       unsigned count, float exponent) {
    if (!std::isfinite(nearPlane) || !std::isfinite(shadowDistance) || !(nearPlane > 0) ||
        !(shadowDistance > nearPlane))
        throw std::invalid_argument("cascade splits require 0 < near < shadow distance");
    if (count < 1 || count > maxShadowCascades)
        throw std::invalid_argument("cascade count must be 1..4");
    if (!std::isfinite(exponent) || exponent < minCascadeExponent || exponent > maxCascadeExponent)
        throw std::invalid_argument("cascade distribution exponent must be 1..4");
    const float lambda = (exponent - 1.0f) / (maxCascadeExponent - 1.0f);
    std::array<float, maxShadowCascades + 1> splits{};
    for (unsigned index = 0; index <= maxShadowCascades; ++index) {
        if (index >= count) {
            splits[index] = shadowDistance;
            continue;
        }
        const float fraction = static_cast<float>(index) / static_cast<float>(count);
        const float linear = nearPlane + (shadowDistance - nearPlane) * fraction;
        const float logarithmic = nearPlane * std::pow(shadowDistance / nearPlane, fraction);
        splits[index] = linear + (logarithmic - linear) * lambda;
    }
    splits[0] = nearPlane;
    return splits;
}

namespace {

// Bounding sphere of the camera frustum slice [splitNear, splitFar]: centred on the view axis at
// the depth that is equidistant from the near and far corners (clamped to the far plane for wide
// frusta); the radius is the largest corner distance, so it depends only on the split depths and
// the projection, never on the camera's position or orientation.
struct SliceSphere {
    core::Vec3 center;
    float radius;
};

SliceSphere orthoSliceSphere(const CascadeView &view, float splitNear, float splitFar) {
    // The slice is a box; its bounding sphere is centred at mid-depth on the view axis.
    const float centerDepth = 0.5f * (splitNear + splitFar);
    const core::Vec3 center = add(view.position, scale(view.forward, centerDepth));
    const float halfDepth = 0.5f * (splitFar - splitNear);
    const float radius =
        std::sqrt(view.orthoHalfWidth * view.orthoHalfWidth +
                  view.orthoHalfHeight * view.orthoHalfHeight + halfDepth * halfDepth);
    return {center, std::max(std::ceil(radius * 100.0f) * 0.01f, 0.01f)};
}

SliceSphere sliceSphere(const CascadeView &view, float splitNear, float splitFar) {
    if (view.orthographic)
        return orthoSliceSphere(view, splitNear, splitFar);
    const float tanX = view.tanHalfY * view.aspect;
    const float lateral = view.tanHalfY * view.tanHalfY + tanX * tanX;
    const float equidistant = 0.5f * (splitNear + splitFar) * (1.0f + lateral);
    const float centerDepth = std::min(equidistant, splitFar);
    const core::Vec3 center = add(view.position, scale(view.forward, centerDepth));
    float radius = 0;
    for (const float depth : {splitNear, splitFar})
        for (const float sx : {-1.0f, 1.0f})
            for (const float sy : {-1.0f, 1.0f}) {
                const core::Vec3 corner = add(add(view.position, scale(view.forward, depth)),
                                              add(scale(view.right, sx * tanX * depth),
                                                  scale(view.up, sy * view.tanHalfY * depth)));
                const core::Vec3 offset{corner.x - center.x, corner.y - center.y,
                                        corner.z - center.z};
                radius = std::max(radius, std::sqrt(dot(offset, offset)));
            }
    // Round up to a centimetre so float noise in the slice never changes the texel size.
    return {center, std::max(std::ceil(radius * 100.0f) * 0.01f, 0.01f)};
}

struct LightBasis {
    core::Vec3 forward, right, up;
};

LightBasis lightBasis(core::Vec3 towardLight) {
    const core::Vec3 forward = scale(towardLight, -1.0f);
    const core::Vec3 worldUp =
        std::abs(forward.y) > 0.99f ? core::Vec3{0, 0, 1} : core::Vec3{0, 1, 0};
    core::Vec3 right = cross(forward, worldUp);
    right = scale(right, 1.0f / std::sqrt(dot(right, right)));
    return {forward, right, cross(right, forward)};
}

void validateFit(const CascadeView &view, float splitNear, float splitFar, core::Vec3 towardLight,
                 unsigned resolution, float casterPadding, float slack) {
    if (!finite(towardLight) || std::abs(dot(towardLight, towardLight) - 1.0f) > 1e-3f)
        throw std::invalid_argument("cascade light direction must be a finite unit vector");
    if (resolution == 0)
        throw std::invalid_argument("cascade shadow map resolution must be non-zero");
    if (!(splitNear > 0) || !(splitFar > splitNear) || !std::isfinite(splitFar) ||
        !std::isfinite(casterPadding) || casterPadding < 0 ||
        (view.orthographic ? !(view.orthoHalfWidth > 0) || !(view.orthoHalfHeight > 0)
                           : !(view.tanHalfY > 0) || !(view.aspect > 0)) ||
        !std::isfinite(slack) || slack < 0 || slack > 1)
        throw std::invalid_argument(
            "cascade fit needs 0 < near < far, a valid view and 0..1 slack");
}

} // namespace

Cascade refitCascade(const Cascade &previous, const CascadeView &view, float splitNear,
                     float splitFar, core::Vec3 towardLight, unsigned resolution,
                     float casterPadding, float slack) {
    validateFit(view, splitNear, splitFar, towardLight, resolution, casterPadding, slack);
    const bool sameSetup = previous.resolution == resolution && previous.splitNear == splitNear &&
                           previous.splitFar == splitFar &&
                           previous.casterPadding == casterPadding &&
                           std::abs(previous.towardLight.x - towardLight.x) < 1e-6f &&
                           std::abs(previous.towardLight.y - towardLight.y) < 1e-6f &&
                           std::abs(previous.towardLight.z - towardLight.z) < 1e-6f;
    if (sameSetup && previous.radius > 0) {
        const auto sphere = sliceSphere(view, splitNear, splitFar);
        const auto basis = lightBasis(towardLight);
        const core::Vec3 offset{sphere.center.x - previous.center.x,
                                sphere.center.y - previous.center.y,
                                sphere.center.z - previous.center.z};
        // The sphere must stay inside the old map's x/y square and depth range, with a texel of
        // margin for the snapping of the old centre.
        const float limit = previous.radius - previous.texelWorldSize - sphere.radius;
        if (std::abs(dot(basis.right, offset)) <= limit &&
            std::abs(dot(basis.up, offset)) <= limit && std::abs(dot(towardLight, offset)) <= limit)
            return previous;
    }
    return fitCascade(view, splitNear, splitFar, towardLight, resolution, casterPadding, slack);
}

Cascade fitCascade(const CascadeView &view, float splitNear, float splitFar, core::Vec3 towardLight,
                   unsigned resolution, float casterPadding, float slack) {
    validateFit(view, splitNear, splitFar, towardLight, resolution, casterPadding, slack);
    const auto sphere = sliceSphere(view, splitNear, splitFar);
    const core::Vec3 sphereCenter = sphere.center;
    // The map is a little larger than the slice sphere (slack), so a later frame can keep it.
    const float radius = std::ceil(sphere.radius * (1.0f + slack) * 100.0f) * 0.01f;
    const auto basis = lightBasis(towardLight);
    const core::Vec3 forward = basis.forward;
    const core::Vec3 right = basis.right;
    const core::Vec3 up = basis.up;

    const float texel = 2.0f * radius / static_cast<float>(resolution);
    // Snap along the light axis as well, so the whole matrix (not just its x/y placement) is
    // bit-identical until the camera has moved far enough to change a snapped coordinate; that
    // is what lets a cascade be cached across frames.
    const float centerX = dot(right, sphereCenter);
    const float centerY = dot(up, sphereCenter);
    const float centerZ = dot(towardLight, sphereCenter);
    const float snappedX = std::round(centerX / texel) * texel;
    const float snappedY = std::round(centerY / texel) * texel;
    const float snappedZ = std::round(centerZ / texel) * texel;
    const core::Vec3 snappedCenter =
        add(sphereCenter, add(add(scale(right, snappedX - centerX), scale(up, snappedY - centerY)),
                              scale(towardLight, snappedZ - centerZ)));

    // One texel of slack on both sides keeps the slice inside after the depth snap.
    const float distance = radius + casterPadding + texel;
    const core::Vec3 eye = add(snappedCenter, scale(towardLight, distance));
    auto matrix = core::identity();
    matrix.at(0, 0) = right.x;
    matrix.at(0, 1) = right.y;
    matrix.at(0, 2) = right.z;
    matrix.at(1, 0) = up.x;
    matrix.at(1, 1) = up.y;
    matrix.at(1, 2) = up.z;
    matrix.at(2, 0) = -forward.x;
    matrix.at(2, 1) = -forward.y;
    matrix.at(2, 2) = -forward.z;
    matrix.at(0, 3) = -dot(right, eye);
    matrix.at(1, 3) = -dot(up, eye);
    matrix.at(2, 3) = dot(forward, eye);

    const float farPlane = distance + radius + texel;
    auto projection = core::identity();
    projection.at(0, 0) = 1.0f / radius;
    projection.at(1, 1) = 1.0f / radius;
    projection.at(2, 2) = -1.0f / farPlane;
    projection.at(2, 3) = 0.0f;

    Cascade result;
    result.viewProjection = core::multiply(projection, matrix);
    result.splitNear = splitNear;
    result.splitFar = splitFar;
    result.radius = radius;
    result.texelWorldSize = texel;
    result.depthRange = farPlane;
    result.center = snappedCenter;
    result.towardLight = towardLight;
    result.resolution = resolution;
    result.casterPadding = casterPadding;
    return result;
}

CascadeSet buildCascades(const CascadeView &view, float nearPlane, float farLimit,
                         const CascadeSettings &settings, core::Vec3 towardLight,
                         unsigned resolution, float casterPadding, const CascadeSet *previous,
                         float slack) {
    if (const char *field = cascadeSettingsError(settings))
        throw std::invalid_argument(std::string("cascade settings: ") + field + " is out of range");
    CascadeSet set;
    set.count = settings.count;
    set.transitionFraction = settings.transitionFraction;
    const float distance = std::min(settings.distance, farLimit);
    set.splits = cascadeSplits(nearPlane, std::max(distance, nearPlane * 1.01f), settings.count,
                               settings.exponent);
    for (unsigned index = 0; index < settings.count; ++index) {
        if (previous && index < previous->count)
            set.cascades[index] =
                refitCascade(previous->cascades[index], view, set.splits[index],
                             set.splits[index + 1], towardLight, resolution, casterPadding, slack);
        else
            set.cascades[index] = fitCascade(view, set.splits[index], set.splits[index + 1],
                                             towardLight, resolution, casterPadding, slack);
    }
    return set;
}

CascadeSelection selectCascade(const CascadeSet &set, float viewDepth) {
    for (unsigned index = 0; index < set.count; ++index) {
        const float end = set.splits[index + 1];
        if (viewDepth >= end)
            continue;
        const float length = end - set.splits[index];
        const float band = set.transitionFraction * length;
        if (band <= 0 || viewDepth <= end - band)
            return {index, 0.0f};
        return {index, std::clamp((viewDepth - (end - band)) / band, 0.0f, 1.0f)};
    }
    return {set.count, 1.0f};
}

} // namespace fps::renderer
