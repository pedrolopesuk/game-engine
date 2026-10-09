#include "engine/renderer/lighting.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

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

core::Vec3 subtract(core::Vec3 a, core::Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

core::Vec3 scale(core::Vec3 value, float factor) {
    return {value.x * factor, value.y * factor, value.z * factor};
}

core::Vec3 cross(core::Vec3 a, core::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

core::Vec3 normalized(core::Vec3 value) {
    const float length = std::sqrt(dot(value, value));
    return scale(value, 1.0f / length);
}

} // namespace

void includeBox(std::optional<Bounds> &bounds, core::Vec3 center, core::Vec3 halfExtents) {
    if (!finite(center) || !finite(halfExtents) || halfExtents.x < 0 || halfExtents.y < 0 ||
        halfExtents.z < 0)
        throw std::invalid_argument(
            "shadow bounds require finite centers and non-negative extents");
    const core::Vec3 low = subtract(center, halfExtents);
    const core::Vec3 high = add(center, halfExtents);
    if (!bounds) {
        bounds = Bounds{low, high};
        return;
    }
    bounds->minimum = {std::min(bounds->minimum.x, low.x), std::min(bounds->minimum.y, low.y),
                       std::min(bounds->minimum.z, low.z)};
    bounds->maximum = {std::max(bounds->maximum.x, high.x), std::max(bounds->maximum.y, high.y),
                       std::max(bounds->maximum.z, high.z)};
}

core::Mat4 lightViewProjection(core::Vec3 direction, const Bounds &bounds,
                               unsigned shadowMapResolution) {
    if (!finite(direction) || std::abs(dot(direction, direction) - 1.0f) > 1e-3f)
        throw std::invalid_argument("sun shadow direction must be a finite unit vector");
    if (shadowMapResolution == 0)
        throw std::invalid_argument("shadow map resolution must be non-zero");
    if (!finite(bounds.minimum) || !finite(bounds.maximum) || bounds.maximum.x < bounds.minimum.x ||
        bounds.maximum.y < bounds.minimum.y || bounds.maximum.z < bounds.minimum.z)
        throw std::invalid_argument("sun shadow bounds must be finite and non-empty");

    const core::Vec3 center{(bounds.minimum.x + bounds.maximum.x) * 0.5f,
                            (bounds.minimum.y + bounds.maximum.y) * 0.5f,
                            (bounds.minimum.z + bounds.maximum.z) * 0.5f};
    const core::Vec3 half{(bounds.maximum.x - bounds.minimum.x) * 0.5f,
                          (bounds.maximum.y - bounds.minimum.y) * 0.5f,
                          (bounds.maximum.z - bounds.minimum.z) * 0.5f};
    // A sphere gives a rotation-independent orthographic footprint for the scene bounds.
    const float radius = std::max(std::sqrt(dot(half, half)), 0.01f);
    const core::Vec3 forward = scale(direction, -1.0f);
    const core::Vec3 worldUp =
        std::abs(forward.y) > 0.99f ? core::Vec3{0, 0, 1} : core::Vec3{0, 1, 0};
    const core::Vec3 right = normalized(cross(forward, worldUp));
    const core::Vec3 up = cross(right, forward);

    const float texelWorldSize = (2.0f * radius) / static_cast<float>(shadowMapResolution);
    const float centerX = dot(right, center);
    const float centerY = dot(up, center);
    const float snappedX = std::round(centerX / texelWorldSize) * texelWorldSize;
    const float snappedY = std::round(centerY / texelWorldSize) * texelWorldSize;
    const core::Vec3 snappedCenter =
        add(center, add(scale(right, snappedX - centerX), scale(up, snappedY - centerY)));

    const float distance = radius * 2.0f;
    const core::Vec3 eye = add(snappedCenter, scale(direction, distance));
    auto view = core::identity();
    view.at(0, 0) = right.x;
    view.at(0, 1) = right.y;
    view.at(0, 2) = right.z;
    view.at(1, 0) = up.x;
    view.at(1, 1) = up.y;
    view.at(1, 2) = up.z;
    view.at(2, 0) = -forward.x;
    view.at(2, 1) = -forward.y;
    view.at(2, 2) = -forward.z;
    view.at(0, 3) = -dot(right, eye);
    view.at(1, 3) = -dot(up, eye);
    view.at(2, 3) = dot(forward, eye);

    const float nearPlane = distance - radius;
    const float farPlane = distance + radius;
    auto projection = core::identity();
    projection.at(0, 0) = 1.0f / radius;
    projection.at(1, 1) = 1.0f / radius;
    projection.at(2, 2) = -1.0f / (farPlane - nearPlane);
    projection.at(2, 3) = -nearPlane / (farPlane - nearPlane);
    return core::multiply(projection, view);
}

std::vector<LocalLight> selectLights(std::span<const LocalLight> lights, core::Vec3 viewer,
                                     core::Vec3 viewForward, std::size_t limit) {
    std::vector<std::pair<float, std::size_t>> ranked;
    ranked.reserve(lights.size());
    for (std::size_t index = 0; index < lights.size(); ++index) {
        const auto &light = lights[index];
        if (!finite(light.position) || !finite(light.color) || !std::isfinite(light.intensity) ||
            !std::isfinite(light.radius) || light.intensity <= 0 || light.radius <= 0 ||
            light.color.x + light.color.y + light.color.z <= 0)
            continue;
        const auto offset = subtract(light.position, viewer);
        if (dot(offset, viewForward) < -light.radius)
            continue; // the whole influence sphere is behind the viewer
        const float gap = std::max(std::sqrt(dot(offset, offset)) - light.radius, 0.0f);
        ranked.emplace_back(light.intensity * light.radius * light.radius / (1.0f + gap * gap),
                            index);
    }
    std::stable_sort(ranked.begin(), ranked.end(),
                     [](const auto &left, const auto &right) { return left.first > right.first; });
    if (ranked.size() > limit)
        ranked.resize(limit);
    std::vector<LocalLight> result;
    result.reserve(ranked.size());
    for (const auto &[importance, index] : ranked)
        result.push_back(lights[index]);
    return result;
}

float localLightAttenuation(float distance, float radius, float sourceRadius) {
    if (!(radius > 0) || !(distance >= 0) || distance >= radius)
        return 0;
    const float core = std::max(sourceRadius, 0.05f);
    const float ratio = distance / radius;
    const float ratio4 = ratio * ratio * ratio * ratio;
    const float window = std::clamp(1.0f - ratio4, 0.0f, 1.0f);
    return window * window / std::max(distance * distance, core * core);
}

float spotConeFactor(float cosAngle, float cosInner, float cosOuter) {
    if (cosInner <= cosOuter)
        return cosAngle >= cosOuter ? 1.0f : 0.0f;
    const float t = std::clamp((cosAngle - cosOuter) / (cosInner - cosOuter), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

core::Vec3 transformPoint(const core::Mat4 &matrix, core::Vec3 point) {
    const float x = matrix.at(0, 0) * point.x + matrix.at(0, 1) * point.y +
                    matrix.at(0, 2) * point.z + matrix.at(0, 3);
    const float y = matrix.at(1, 0) * point.x + matrix.at(1, 1) * point.y +
                    matrix.at(1, 2) * point.z + matrix.at(1, 3);
    const float z = matrix.at(2, 0) * point.x + matrix.at(2, 1) * point.y +
                    matrix.at(2, 2) * point.z + matrix.at(2, 3);
    const float w = matrix.at(3, 0) * point.x + matrix.at(3, 1) * point.y +
                    matrix.at(3, 2) * point.z + matrix.at(3, 3);
    if (!std::isfinite(w) || std::abs(w) < 1e-6f)
        throw std::invalid_argument("shadow matrix transformed a point to invalid w");
    return {x / w, y / w, z / w};
}

// ---- Local light shadows ---------------------------------------------------------------------

ShadowAllocation allocateLocalShadows(std::span<const LocalLight> ranked, unsigned maxLights,
                                      unsigned layers) {
    ShadowAllocation result;
    result.baseLayer.assign(ranked.size(), -1);
    for (std::size_t index = 0; index < ranked.size(); ++index) {
        if (!ranked[index].castShadows)
            continue;
        ++result.candidates;
        const unsigned needed = localShadowLayerCount(ranked[index]);
        if (result.shadowed >= maxLights || result.layersUsed + needed > layers) {
            ++result.fallbacks;
            continue;
        }
        result.baseLayer[index] = static_cast<int>(result.layersUsed);
        result.layersUsed += needed;
        ++result.shadowed;
    }
    return result;
}

ShadowFaceBasis pointShadowFace(unsigned face) {
    static constexpr std::array<std::array<core::Vec3, 2>, 6> faces{{
        {core::Vec3{1, 0, 0}, core::Vec3{0, 1, 0}},
        {core::Vec3{-1, 0, 0}, core::Vec3{0, 1, 0}},
        {core::Vec3{0, 1, 0}, core::Vec3{0, 0, 1}},
        {core::Vec3{0, -1, 0}, core::Vec3{0, 0, 1}},
        {core::Vec3{0, 0, 1}, core::Vec3{0, 1, 0}},
        {core::Vec3{0, 0, -1}, core::Vec3{0, 1, 0}},
    }};
    if (face >= pointShadowFaces)
        throw std::invalid_argument("point shadow face must be 0..5");
    const auto &entry = faces[face];
    return {entry[0], entry[1], cross(entry[0], entry[1])};
}

unsigned pointShadowFaceFor(core::Vec3 offset) {
    const float ax = std::abs(offset.x), ay = std::abs(offset.y), az = std::abs(offset.z);
    if (ax >= ay && ax >= az)
        return offset.x >= 0 ? 0u : 1u;
    if (ay >= az)
        return offset.y >= 0 ? 2u : 3u;
    return offset.z >= 0 ? 4u : 5u;
}

float pointShadowTanHalf(unsigned resolution) {
    const float size = static_cast<float>(std::max(resolution, 16u));
    return size / (size - 4.0f);
}

core::Mat4 perspectiveShadowMatrix(core::Vec3 eye, core::Vec3 forward, core::Vec3 up, float tanHalf,
                                   float nearPlane, float farPlane) {
    if (!finite(eye) || !finite(forward) || !finite(up) || !(tanHalf > 0) || !(nearPlane > 0) ||
        !(farPlane > nearPlane) || !std::isfinite(farPlane))
        throw std::invalid_argument("perspective shadow matrix needs finite, ordered parameters");
    const auto right = normalized(cross(forward, up));
    const float scaleFactor = 1.0f / tanHalf;
    const float depthScale = farPlane / (farPlane - nearPlane);
    const float depthOffset = -farPlane * nearPlane / (farPlane - nearPlane);
    core::Mat4 matrix;
    const auto row = [&](int index, core::Vec3 axis, float factor, float bias) {
        matrix.at(index, 0) = axis.x * factor;
        matrix.at(index, 1) = axis.y * factor;
        matrix.at(index, 2) = axis.z * factor;
        matrix.at(index, 3) = -dot(axis, eye) * factor + bias;
    };
    row(0, right, scaleFactor, 0);
    row(1, up, scaleFactor, 0);
    row(2, forward, depthScale, depthOffset);
    row(3, forward, 1.0f, 0);
    return matrix;
}

core::Mat4 pointShadowMatrix(const LocalLight &light, unsigned face, unsigned resolution) {
    const auto basis = pointShadowFace(face);
    return perspectiveShadowMatrix(light.position, basis.forward, basis.up,
                                   pointShadowTanHalf(resolution), localShadowNear,
                                   std::max(light.radius, localShadowNear * 2.0f));
}

core::Mat4 spotShadowMatrix(const LocalLight &light) {
    // Cover the outer cone plus a one degree margin so PCF taps near its edge stay inside.
    const float outer = std::acos(std::clamp(light.cosOuter, -1.0f, 1.0f));
    const float half = std::min(outer + 0.0175f, 1.553f);
    const auto direction = normalized(light.direction);
    const core::Vec3 up = std::abs(direction.y) > 0.99f ? core::Vec3{0, 0, 1} : core::Vec3{0, 1, 0};
    return perspectiveShadowMatrix(light.position, direction, up, std::tan(half), localShadowNear,
                                   std::max(light.radius, localShadowNear * 2.0f));
}

float shadowDepthForDistance(float distance, float nearPlane, float farPlane) {
    if (!(distance > 0))
        return 0.0f;
    return std::clamp(farPlane * (distance - nearPlane) / (distance * (farPlane - nearPlane)), 0.0f,
                      1.0f);
}

bool sphereInViewProjection(const core::Mat4 &matrix, core::Vec3 centre, float radius) {
    // Clip volume: -w <= x <= w, -w <= y <= w, 0 <= z <= w. Each plane is a row combination.
    const auto outside = [&](float sign, int row, bool useW) {
        // plane = (useW ? row3 : 0) + sign * row
        float a = sign * matrix.at(row, 0), b = sign * matrix.at(row, 1),
              c = sign * matrix.at(row, 2), d = sign * matrix.at(row, 3);
        if (useW) {
            a += matrix.at(3, 0);
            b += matrix.at(3, 1);
            c += matrix.at(3, 2);
            d += matrix.at(3, 3);
        }
        const float length = std::sqrt(a * a + b * b + c * c);
        if (!(length > 0))
            return false;
        return (a * centre.x + b * centre.y + c * centre.z + d) / length < -radius;
    };
    return !(outside(1, 0, true) || outside(-1, 0, true) || outside(1, 1, true) ||
             outside(-1, 1, true) || outside(1, 2, false) || outside(-1, 2, true));
}

// ---- Clustered forward lighting --------------------------------------------------------------

unsigned clusterSlice(float depth, float nearPlane, float farPlane) {
    if (!(depth > nearPlane))
        return 0;
    const float scaleFactor = static_cast<float>(clusterGridZ) / std::log(farPlane / nearPlane);
    const float slice = std::floor(std::log(depth / nearPlane) * scaleFactor);
    return static_cast<unsigned>(std::clamp(slice, 0.0f, static_cast<float>(clusterGridZ - 1)));
}

float clusterSliceNear(unsigned slice, float nearPlane, float farPlane) {
    return nearPlane * std::pow(farPlane / nearPlane,
                                static_cast<float>(slice) / static_cast<float>(clusterGridZ));
}

std::optional<unsigned> clusterIndexForPoint(const ClusterView &view, core::Vec3 point) {
    const auto offset = subtract(point, view.position);
    const float depth = dot(offset, view.forward);
    if (!(depth > 0))
        return std::nullopt;
    const float ndcX = dot(offset, view.right) / (depth * view.tanHalfY * view.aspect);
    const float ndcY = dot(offset, view.up) / (depth * view.tanHalfY);
    if (std::abs(ndcX) > 1.0f || std::abs(ndcY) > 1.0f)
        return std::nullopt;
    const auto tile = [](float ndc, unsigned count, bool flip) {
        const float unit = flip ? 0.5f - 0.5f * ndc : ndc * 0.5f + 0.5f;
        return static_cast<unsigned>(std::clamp(std::floor(unit * static_cast<float>(count)), 0.0f,
                                                static_cast<float>(count - 1)));
    };
    const unsigned x = tile(ndcX, clusterGridX, false);
    const unsigned y = tile(ndcY, clusterGridY, true);
    const unsigned z = clusterSlice(depth, view.nearPlane, view.farPlane);
    return (z * clusterGridY + y) * clusterGridX + x;
}

void assignLightsToClusters(std::span<const LocalLight> lights, const ClusterView &view,
                            ClusterGrid &grid) {
    if (!(view.nearPlane > 0) || !(view.farPlane > view.nearPlane) || !(view.tanHalfY > 0) ||
        !(view.aspect > 0))
        throw std::invalid_argument("cluster view needs positive, ordered near/far/fov/aspect");
    grid.ranges.assign(static_cast<std::size_t>(clusterCount) * 2, 0);
    grid.indices.clear();
    grid.boxes.assign(lights.size(), {});
    grid.maxCount = 0;
    grid.occupied = 0;
    grid.assignments = 0;
    grid.overflow = 0;
    // `ranges` holds the uncapped count per cluster (slot 1) until the offsets are known.
    constexpr float epsilon = 1e-3f;
    const float inverseX = 1.0f / (view.tanHalfY * view.aspect);
    const float inverseY = 1.0f / view.tanHalfY;
    for (std::size_t index = 0; index < lights.size(); ++index) {
        const auto &light = lights[index];
        const auto offset = subtract(light.position, view.position);
        const float cx = dot(offset, view.right);
        const float cy = dot(offset, view.up);
        const float cz = dot(offset, view.forward);
        const float radius = light.radius;
        if (!(radius > 0) || cz + radius < view.nearPlane || cz - radius > view.farPlane)
            continue;
        const float zMin = std::max(cz - radius, view.nearPlane);
        const float zMax = cz + radius; // unclamped: x/z shrinks again beyond the far plane
        const unsigned sliceLow = clusterSlice(std::max(zMin * (1.0f - epsilon), view.nearPlane),
                                               view.nearPlane, view.farPlane);
        const unsigned sliceHigh =
            clusterSlice(zMax * (1.0f + epsilon), view.nearPlane, view.farPlane);
        // a / z is monotonic in z for a fixed a, so the extremes sit at the depth endpoints.
        const auto extent = [&](float centre, float scaleFactor, float &low, float &high) {
            low = std::min((centre - radius) / zMin, (centre - radius) / zMax) * scaleFactor;
            high = std::max((centre + radius) / zMin, (centre + radius) / zMax) * scaleFactor;
        };
        float ndcXLow, ndcXHigh, ndcYLow, ndcYHigh;
        extent(cx, inverseX, ndcXLow, ndcXHigh);
        extent(cy, inverseY, ndcYLow, ndcYHigh);
        if (ndcXHigh < -1.0f - epsilon || ndcXLow > 1.0f + epsilon || ndcYHigh < -1.0f - epsilon ||
            ndcYLow > 1.0f + epsilon)
            continue; // entirely outside the view frustum laterally
        const auto tileRange = [](float low, float high, unsigned count, bool flip, unsigned &first,
                                  unsigned &last) {
            const float a = flip ? 0.5f - 0.5f * high : low * 0.5f + 0.5f;
            const float b = flip ? 0.5f - 0.5f * low : high * 0.5f + 0.5f;
            const float maxIndex = static_cast<float>(count - 1);
            first = static_cast<unsigned>(
                std::clamp(std::floor((a - epsilon) * static_cast<float>(count)), 0.0f, maxIndex));
            last = static_cast<unsigned>(
                std::clamp(std::floor((b + epsilon) * static_cast<float>(count)), 0.0f, maxIndex));
        };
        unsigned x0, x1, y0, y1;
        tileRange(ndcXLow, ndcXHigh, clusterGridX, false, x0, x1);
        tileRange(ndcYLow, ndcYHigh, clusterGridY, true, y0, y1);
        grid.boxes[index] = {1,
                             static_cast<std::uint8_t>(x0),
                             static_cast<std::uint8_t>(x1),
                             static_cast<std::uint8_t>(y0),
                             static_cast<std::uint8_t>(y1),
                             static_cast<std::uint8_t>(sliceLow),
                             static_cast<std::uint8_t>(sliceHigh)};
        for (unsigned z = sliceLow; z <= sliceHigh; ++z)
            for (unsigned y = y0; y <= y1; ++y)
                for (unsigned x = x0; x <= x1; ++x)
                    ++grid.ranges[((z * clusterGridY + y) * clusterGridX + x) * 2 + 1];
    }
    // Offsets from the capped counts, then the fill pass in importance order.
    std::uint32_t offset = 0;
    for (unsigned cluster = 0; cluster < clusterCount; ++cluster) {
        auto &first = grid.ranges[cluster * 2];
        auto &count = grid.ranges[cluster * 2 + 1];
        const std::uint32_t capped = std::min<std::uint32_t>(count, maxLightsPerCluster);
        grid.overflow += count - capped;
        first = offset;
        count = 0; // refilled below up to `capped`
        offset += capped;
        if (capped > 0) {
            ++grid.occupied;
            grid.maxCount = std::max(grid.maxCount, capped);
        }
    }
    grid.indices.resize(offset);
    for (std::size_t index = 0; index < lights.size(); ++index) {
        const auto &box = grid.boxes[index];
        if (!box[0])
            continue;
        for (unsigned z = box[5]; z <= box[6]; ++z)
            for (unsigned y = box[3]; y <= box[4]; ++y)
                for (unsigned x = box[1]; x <= box[2]; ++x) {
                    const unsigned cluster = (z * clusterGridY + y) * clusterGridX + x;
                    auto &count = grid.ranges[cluster * 2 + 1];
                    if (count >= maxLightsPerCluster)
                        continue;
                    grid.indices[grid.ranges[cluster * 2] + count] =
                        static_cast<std::uint32_t>(index);
                    ++count;
                    ++grid.assignments;
                }
    }
}

} // namespace fps::renderer
