#include "engine/navigation/navigation-system.hpp"

#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <DetourNavMeshQuery.h>
#include <Recast.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>

namespace fps::navigation {
namespace {

constexpr std::array<std::uint32_t, 36> boxTriangles{0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6,
                                                     0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5,
                                                     0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7};

bool finite(core::Vec3 point) {
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

void validateSettings(const BakeSettings &settings) {
    if (!std::isfinite(settings.agentHeight) || settings.agentHeight < .5f ||
        settings.agentHeight > 5.f || !std::isfinite(settings.agentRadius) ||
        settings.agentRadius < .1f || settings.agentRadius > 2.f ||
        !std::isfinite(settings.agentClimb) || settings.agentClimb < 0 ||
        settings.agentClimb > 2.f || !std::isfinite(settings.maximumSlopeDegrees) ||
        settings.maximumSlopeDegrees <= 0 || settings.maximumSlopeDegrees > 60.f ||
        !std::isfinite(settings.cellSize) || settings.cellSize < .05f || settings.cellSize > 1.f ||
        !std::isfinite(settings.cellHeight) || settings.cellHeight < .025f ||
        settings.cellHeight > 1.f)
        throw std::invalid_argument("navigation bake settings are outside supported bounds");
}

void hashByte(std::uint64_t &hash, std::uint8_t value) {
    hash ^= value;
    hash *= 1099511628211ull;
}

void hashU64(std::uint64_t &hash, std::uint64_t value) {
    for (unsigned shift = 0; shift < 64; shift += 8)
        hashByte(hash, static_cast<std::uint8_t>((value >> shift) & 0xff));
}

void hashFloat(std::uint64_t &hash, float value) {
    hashU64(hash, std::bit_cast<std::uint32_t>(value));
}

struct Geometry {
    std::vector<float> vertices;
    std::vector<int> triangles;
};

Geometry makeGeometry(std::span<const scene::Entity> entities) {
    Geometry geometry;
    std::vector<const scene::Entity *> sorted;
    sorted.reserve(entities.size());
    for (const auto &entity : entities)
        sorted.push_back(&entity);
    std::sort(sorted.begin(), sorted.end(),
              [](const auto *a, const auto *b) { return a->id < b->id; });

    constexpr std::size_t maximumBoxes = 8192;
    for (const auto *entity : sorted) {
        if (entity->collider.motion != scene::ColliderMotion::Static ||
            !entity->collider.collisionEnabled ||
            entity->collider.shape == scene::ColliderShape::None)
            continue;
        if (entity->collider.shape != scene::ColliderShape::Box)
            throw std::runtime_error("navigation baking currently supports static box colliders; " +
                                     entity->name + " uses another shape");
        if (!finite(entity->transform.position) || !finite(entity->transform.scale) ||
            !finite(entity->transform.rotation) || entity->transform.scale.x <= 0 ||
            entity->transform.scale.y <= 0 || entity->transform.scale.z <= 0)
            throw std::runtime_error("navigation input contains an invalid collider transform: " +
                                     entity->name);
        if (geometry.vertices.size() / 24 >= maximumBoxes)
            throw std::runtime_error("navigation input exceeds the 8192 static-collider limit");

        const auto matrix =
            core::modelMatrix({}, entity->transform.scale, entity->transform.rotation);
        const auto baseVertex = static_cast<int>(geometry.vertices.size() / 3);
        constexpr float halfSigns[8][3]{{-.5f, -.5f, -.5f}, {+.5f, -.5f, -.5f}, {-.5f, +.5f, -.5f},
                                        {+.5f, +.5f, -.5f}, {-.5f, -.5f, +.5f}, {+.5f, -.5f, +.5f},
                                        {-.5f, +.5f, +.5f}, {+.5f, +.5f, +.5f}};
        for (const auto &corner : halfSigns) {
            const auto local = core::Vec3{corner[0], corner[1], corner[2]};
            const core::Vec3 world{entity->transform.position.x + matrix.at(0, 0) * local.x +
                                       matrix.at(0, 1) * local.y + matrix.at(0, 2) * local.z,
                                   entity->transform.position.y + matrix.at(1, 0) * local.x +
                                       matrix.at(1, 1) * local.y + matrix.at(1, 2) * local.z,
                                   entity->transform.position.z + matrix.at(2, 0) * local.x +
                                       matrix.at(2, 1) * local.y + matrix.at(2, 2) * local.z};
            geometry.vertices.insert(geometry.vertices.end(), {world.x, world.y, world.z});
        }
        for (const auto index : boxTriangles)
            geometry.triangles.push_back(baseVertex + static_cast<int>(index));
    }
    if (geometry.vertices.empty())
        throw std::runtime_error("navigation bake needs at least one static box collider");
    return geometry;
}

struct HeightFieldDeleter {
    void operator()(rcHeightfield *value) const {
        rcFreeHeightField(value);
    }
};
struct CompactFieldDeleter {
    void operator()(rcCompactHeightfield *value) const {
        rcFreeCompactHeightfield(value);
    }
};
struct ContourSetDeleter {
    void operator()(rcContourSet *value) const {
        rcFreeContourSet(value);
    }
};
struct PolyMeshDeleter {
    void operator()(rcPolyMesh *value) const {
        rcFreePolyMesh(value);
    }
};
struct DetailMeshDeleter {
    void operator()(rcPolyMeshDetail *value) const {
        rcFreePolyMeshDetail(value);
    }
};
struct DetourDataDeleter {
    void operator()(unsigned char *value) const {
        dtFree(value);
    }
};

resources::NavigationData bake(std::span<const scene::Entity> entities,
                               const BakeSettings &settings) {
    validateSettings(settings);
    auto geometry = makeGeometry(entities);
    if (geometry.triangles.size() / 3 > 50000)
        throw std::runtime_error("navigation input exceeds the 50000-triangle limit");
    const auto signature = NavigationSystem::sourceSignature(entities, settings);

    rcContext context;
    rcConfig config{};
    config.cs = settings.cellSize;
    config.ch = settings.cellHeight;
    config.walkableSlopeAngle = settings.maximumSlopeDegrees;
    config.walkableHeight = static_cast<int>(std::ceil(settings.agentHeight / config.ch));
    config.walkableClimb = static_cast<int>(std::floor(settings.agentClimb / config.ch));
    config.walkableRadius = static_cast<int>(std::ceil(settings.agentRadius / config.cs));
    config.maxEdgeLen = static_cast<int>(12.f / config.cs);
    config.maxSimplificationError = 1.3f;
    config.minRegionArea = 0;
    config.mergeRegionArea = 0;
    config.maxVertsPerPoly = DT_VERTS_PER_POLYGON;
    config.detailSampleDist = config.cs * 6.f;
    config.detailSampleMaxError = config.ch;
    rcCalcBounds(geometry.vertices.data(), static_cast<int>(geometry.vertices.size() / 3),
                 config.bmin, config.bmax);
    for (int axis = 0; axis < 3; ++axis) {
        config.bmin[axis] -= 1.f;
        config.bmax[axis] += 1.f;
    }
    rcCalcGridSize(config.bmin, config.bmax, config.cs, &config.width, &config.height);
    if (config.width <= 0 || config.height <= 0 ||
        static_cast<std::uint64_t>(config.width) * static_cast<std::uint64_t>(config.height) >
            4'000'000)
        throw std::runtime_error("navigation raster grid exceeds the 4-million-cell build limit");

    std::unique_ptr<rcHeightfield, HeightFieldDeleter> solid(rcAllocHeightfield());
    if (!solid || !rcCreateHeightfield(&context, *solid, config.width, config.height, config.bmin,
                                       config.bmax, config.cs, config.ch))
        throw std::runtime_error("Recast could not create the navigation heightfield");
    std::vector<unsigned char> areas(geometry.triangles.size() / 3);
    rcMarkWalkableTriangles(&context, config.walkableSlopeAngle, geometry.vertices.data(),
                            static_cast<int>(geometry.vertices.size() / 3),
                            geometry.triangles.data(), static_cast<int>(areas.size()),
                            areas.data());
    if (!rcRasterizeTriangles(&context, geometry.vertices.data(),
                              static_cast<int>(geometry.vertices.size() / 3),
                              geometry.triangles.data(), areas.data(),
                              static_cast<int>(areas.size()), *solid, config.walkableClimb))
        throw std::runtime_error("Recast could not rasterize the static collider geometry");
    rcFilterLowHangingWalkableObstacles(&context, config.walkableClimb, *solid);
    rcFilterLedgeSpans(&context, config.walkableHeight, config.walkableClimb, *solid);
    rcFilterWalkableLowHeightSpans(&context, config.walkableHeight, *solid);

    std::unique_ptr<rcCompactHeightfield, CompactFieldDeleter> compact(rcAllocCompactHeightfield());
    if (!compact ||
        !rcBuildCompactHeightfield(&context, config.walkableHeight, config.walkableClimb, *solid,
                                   *compact) ||
        !rcErodeWalkableArea(&context, config.walkableRadius, *compact) ||
        !rcBuildDistanceField(&context, *compact) ||
        !rcBuildRegions(&context, *compact, 0, config.minRegionArea, config.mergeRegionArea))
        throw std::runtime_error("Recast could not build walkable regions from the colliders");

    std::unique_ptr<rcContourSet, ContourSetDeleter> contours(rcAllocContourSet());
    if (!contours || !rcBuildContours(&context, *compact, config.maxSimplificationError,
                                      config.maxEdgeLen, *contours))
        throw std::runtime_error("Recast could not build navigation contours");
    std::unique_ptr<rcPolyMesh, PolyMeshDeleter> polygons(rcAllocPolyMesh());
    if (!polygons || !rcBuildPolyMesh(&context, *contours, config.maxVertsPerPoly, *polygons) ||
        polygons->npolys == 0)
        throw std::runtime_error("Recast found no walkable polygons in the collider scene");
    std::unique_ptr<rcPolyMeshDetail, DetailMeshDeleter> detail(rcAllocPolyMeshDetail());
    if (!detail || !rcBuildPolyMeshDetail(&context, *polygons, *compact, config.detailSampleDist,
                                          config.detailSampleMaxError, *detail))
        throw std::runtime_error("Recast could not build navigation detail data");

    for (int polygon = 0; polygon < polygons->npolys; ++polygon) {
        polygons->areas[polygon] = RC_WALKABLE_AREA;
        polygons->flags[polygon] = 1;
    }
    dtNavMeshCreateParams params{};
    params.verts = polygons->verts;
    params.vertCount = polygons->nverts;
    params.polys = polygons->polys;
    params.polyAreas = polygons->areas;
    params.polyFlags = polygons->flags;
    params.polyCount = polygons->npolys;
    params.nvp = polygons->nvp;
    params.detailMeshes = detail->meshes;
    params.detailVerts = detail->verts;
    params.detailVertsCount = detail->nverts;
    params.detailTris = detail->tris;
    params.detailTriCount = detail->ntris;
    params.walkableHeight = settings.agentHeight;
    params.walkableRadius = settings.agentRadius;
    params.walkableClimb = settings.agentClimb;
    std::copy_n(polygons->bmin, 3, params.bmin);
    std::copy_n(polygons->bmax, 3, params.bmax);
    params.cs = config.cs;
    params.ch = config.ch;
    params.buildBvTree = true;

    unsigned char *detourData = nullptr;
    int detourSize = 0;
    const bool created = dtCreateNavMeshData(&params, &detourData, &detourSize);
    std::unique_ptr<unsigned char, DetourDataDeleter> ownedDetourData(detourData);
    if (!created || detourSize <= 0 ||
        static_cast<std::size_t>(detourSize) > resources::NavigationData::maximumFileBytes - 64)
        throw std::runtime_error("Detour could not create a bounded navigation tile");

    resources::NavigationData data;
    data.sourceSignature = signature;
    data.agentHeight = settings.agentHeight;
    data.agentRadius = settings.agentRadius;
    data.agentClimb = settings.agentClimb;
    data.maximumSlopeDegrees = settings.maximumSlopeDegrees;
    data.cellSize = settings.cellSize;
    data.cellHeight = settings.cellHeight;
    data.tileData.assign(ownedDetourData.get(), ownedDetourData.get() + detourSize);
    for (int polygon = 0; polygon < polygons->npolys; ++polygon) {
        const auto *indices = &polygons->polys[polygon * polygons->nvp * 2];
        int count = 0;
        while (count < polygons->nvp && indices[count] != RC_MESH_NULL_IDX)
            ++count;
        for (int corner = 1; corner + 1 < count; ++corner) {
            for (const auto index : {indices[0], indices[corner], indices[corner + 1]}) {
                const auto *vertex = &polygons->verts[index * 3];
                data.debugVertices.push_back(polygons->bmin[0] + vertex[0] * config.cs);
                data.debugVertices.push_back(polygons->bmin[1] + vertex[1] * config.ch);
                data.debugVertices.push_back(polygons->bmin[2] + vertex[2] * config.cs);
            }
        }
    }
    return data;
}

} // namespace

struct NavigationSystem::Impl {
    dtNavMesh *mesh = nullptr;
    dtNavMeshQuery *query = nullptr;
    std::vector<NavTriangle> debugTriangles;

    explicit Impl(const resources::NavigationData &data) {
        validateSettings({data.agentHeight, data.agentRadius, data.agentClimb,
                          data.maximumSlopeDegrees, data.cellSize, data.cellHeight});
        if (data.tileData.empty() ||
            data.tileData.size() > resources::NavigationData::maximumFileBytes)
            throw std::runtime_error("navigation tile is empty or exceeds its size limit");
        if (data.debugVertices.empty() || data.debugVertices.size() % 9 != 0)
            throw std::runtime_error("navigation debug geometry is malformed");
        debugTriangles.reserve(data.debugVertices.size() / 9);
        for (std::size_t vertex = 0; vertex < data.debugVertices.size(); vertex += 9) {
            NavTriangle triangle;
            triangle.vertices = {{{data.debugVertices[vertex], data.debugVertices[vertex + 1],
                                   data.debugVertices[vertex + 2]},
                                  {data.debugVertices[vertex + 3], data.debugVertices[vertex + 4],
                                   data.debugVertices[vertex + 5]},
                                  {data.debugVertices[vertex + 6], data.debugVertices[vertex + 7],
                                   data.debugVertices[vertex + 8]}}};
            debugTriangles.push_back(triangle);
        }
        auto *tile = static_cast<unsigned char *>(dtAlloc(data.tileData.size(), DT_ALLOC_PERM));
        if (!tile)
            throw std::runtime_error("Detour could not allocate navigation tile memory");
        std::memcpy(tile, data.tileData.data(), data.tileData.size());
        mesh = dtAllocNavMesh();
        if (!mesh) {
            dtFree(tile);
            throw std::runtime_error("Detour could not allocate a navigation mesh");
        }
        const auto init =
            mesh->init(tile, static_cast<int>(data.tileData.size()), DT_TILE_FREE_DATA);
        if (dtStatusFailed(init)) {
            dtFree(tile);
            dtFreeNavMesh(mesh);
            mesh = nullptr;
            throw std::runtime_error("Detour rejected the serialized navigation tile");
        }
        query = dtAllocNavMeshQuery();
        if (!query || dtStatusFailed(query->init(mesh, 2048))) {
            dtFreeNavMeshQuery(query);
            dtFreeNavMesh(mesh);
            query = nullptr;
            mesh = nullptr;
            throw std::runtime_error("Detour could not initialize navigation path queries");
        }
    }

    ~Impl() {
        dtFreeNavMeshQuery(query);
        dtFreeNavMesh(mesh);
    }
};

NavigationSystem::NavigationSystem(const resources::NavigationData &data)
    : impl(std::make_unique<Impl>(data)) {}
NavigationSystem::~NavigationSystem() = default;
NavigationSystem::NavigationSystem(NavigationSystem &&) noexcept = default;
NavigationSystem &NavigationSystem::operator=(NavigationSystem &&) noexcept = default;

resources::NavigationData NavigationSystem::bake(std::span<const scene::Entity> worldEntities,
                                                 const BakeSettings &settings) {
    return navigation::bake(worldEntities, settings);
}

std::uint64_t NavigationSystem::sourceSignature(std::span<const scene::Entity> worldEntities,
                                                const BakeSettings &settings) {
    validateSettings(settings);
    std::uint64_t hash = 14695981039346656037ull;
    hashU64(hash, 1); // Engine bake-input signature version.
    hashU64(hash, resources::NavigationData::generatorVersion);
    hashFloat(hash, settings.agentHeight);
    hashFloat(hash, settings.agentRadius);
    hashFloat(hash, settings.agentClimb);
    hashFloat(hash, settings.maximumSlopeDegrees);
    hashFloat(hash, settings.cellSize);
    hashFloat(hash, settings.cellHeight);
    std::vector<const scene::Entity *> sorted;
    sorted.reserve(worldEntities.size());
    for (const auto &entity : worldEntities)
        if (entity.collider.motion == scene::ColliderMotion::Static &&
            entity.collider.collisionEnabled && entity.collider.shape != scene::ColliderShape::None)
            sorted.push_back(&entity);
    std::sort(sorted.begin(), sorted.end(),
              [](const auto *a, const auto *b) { return a->id < b->id; });
    for (const auto *entity : sorted) {
        hashU64(hash, entity->id);
        hashU64(hash, static_cast<std::uint64_t>(entity->collider.shape));
        for (const float value :
             {entity->transform.position.x, entity->transform.position.y,
              entity->transform.position.z, entity->transform.scale.x, entity->transform.scale.y,
              entity->transform.scale.z, entity->transform.rotation.x, entity->transform.rotation.y,
              entity->transform.rotation.z})
            hashFloat(hash, value);
    }
    return hash == 0 ? 1 : hash;
}

PathResult NavigationSystem::findPath(core::Vec3 start, core::Vec3 goal) const {
    PathResult result;
    if (!finite(start) || !finite(goal)) {
        result.status = QueryStatus::Failed;
        result.diagnostic = "navigation query points must be finite";
        return result;
    }
    const float startPoint[]{start.x, start.y, start.z};
    const float goalPoint[]{goal.x, goal.y, goal.z};
    constexpr float extents[]{2.f, 4.f, 2.f};
    dtQueryFilter filter;
    filter.setIncludeFlags(1);
    filter.setExcludeFlags(0);
    dtPolyRef startRef = 0;
    dtPolyRef goalRef = 0;
    float nearestStart[3]{};
    float nearestGoal[3]{};
    auto status =
        impl->query->findNearestPoly(startPoint, extents, &filter, &startRef, nearestStart);
    if (dtStatusFailed(status) || startRef == 0) {
        result.status = QueryStatus::InvalidStart;
        result.diagnostic = "start point is outside the walkable navigation surface";
        return result;
    }
    status = impl->query->findNearestPoly(goalPoint, extents, &filter, &goalRef, nearestGoal);
    if (dtStatusFailed(status) || goalRef == 0) {
        result.status = QueryStatus::InvalidGoal;
        result.diagnostic = "goal point is outside the walkable navigation surface";
        return result;
    }
    std::array<dtPolyRef, 256> corridor{};
    int corridorCount = 0;
    status =
        impl->query->findPath(startRef, goalRef, nearestStart, nearestGoal, &filter,
                              corridor.data(), &corridorCount, static_cast<int>(corridor.size()));
    if (dtStatusFailed(status) || corridorCount == 0) {
        result.status = QueryStatus::Failed;
        result.diagnostic = "Detour path query failed";
        return result;
    }
    if (corridor[corridorCount - 1] != goalRef) {
        result.status = QueryStatus::Unreachable;
        result.diagnostic = "goal is not reachable from the start on this navigation mesh";
        return result;
    }
    std::array<float, 3 * 256> straightPoints{};
    std::array<unsigned char, 256> straightFlags{};
    std::array<dtPolyRef, 256> straightRefs{};
    int straightCount = 0;
    status = impl->query->findStraightPath(nearestStart, nearestGoal, corridor.data(),
                                           corridorCount, straightPoints.data(),
                                           straightFlags.data(), straightRefs.data(),
                                           &straightCount, 256, DT_STRAIGHTPATH_ALL_CROSSINGS);
    if (dtStatusFailed(status) || straightCount <= 0) {
        result.status = QueryStatus::Failed;
        result.diagnostic = "Detour could not extract straight path points";
        return result;
    }
    result.points.reserve(static_cast<std::size_t>(straightCount));
    for (int point = 0; point < straightCount; ++point)
        result.points.push_back({straightPoints[point * 3], straightPoints[point * 3 + 1],
                                 straightPoints[point * 3 + 2]});
    result.status = QueryStatus::Success;
    return result;
}

std::optional<core::Vec3> NavigationSystem::nearestPoint(core::Vec3 point,
                                                         float horizontalExtent) const {
    if (!finite(point) || !std::isfinite(horizontalExtent) || horizontalExtent <= 0)
        return std::nullopt;
    const float position[]{point.x, point.y, point.z};
    const float extents[]{horizontalExtent, 4.f, horizontalExtent};
    dtQueryFilter filter;
    filter.setIncludeFlags(1);
    filter.setExcludeFlags(0);
    dtPolyRef reference = 0;
    float nearest[3]{};
    const auto status =
        impl->query->findNearestPoly(position, extents, &filter, &reference, nearest);
    if (dtStatusFailed(status) || reference == 0)
        return std::nullopt;
    return core::Vec3{nearest[0], nearest[1], nearest[2]};
}

namespace {
// Detour takes a plain function pointer for its random source, so the caller's generator is parked
// in a thread-local while the query runs.
thread_local const std::function<float()> *activeUniform = nullptr;
float detourRandom() {
    return activeUniform ? std::clamp((*activeUniform)(), 0.f, .99999994f) : 0.f;
}
} // namespace

std::optional<core::Vec3>
NavigationSystem::randomPoint(const std::function<float()> &uniform) const {
    if (!uniform)
        return std::nullopt;
    dtQueryFilter filter;
    filter.setIncludeFlags(1);
    filter.setExcludeFlags(0);
    dtPolyRef reference = 0;
    float point[3]{};
    activeUniform = &uniform;
    const auto status = impl->query->findRandomPoint(&filter, detourRandom, &reference, point);
    activeUniform = nullptr;
    if (dtStatusFailed(status) || reference == 0)
        return std::nullopt;
    return core::Vec3{point[0], point[1], point[2]};
}

float NavigationSystem::walkableArea() const {
    double area = 0;
    for (const auto &triangle : impl->debugTriangles) {
        const auto &a = triangle.vertices[0];
        const auto &b = triangle.vertices[1];
        const auto &c = triangle.vertices[2];
        area += std::abs((b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z)) * .5;
    }
    return static_cast<float>(area);
}

std::span<const NavTriangle> NavigationSystem::debugTriangles() const {
    return impl->debugTriangles;
}

core::Vec3 NavigationSystem::followPath(const PathResult &path, PathFollowState &state,
                                        core::Vec3 current, float speed, float deltaSeconds,
                                        float arrivalTolerance) {
    if (!path || !finite(current) || !std::isfinite(speed) || speed <= 0 || speed > 20 ||
        !std::isfinite(deltaSeconds) || deltaSeconds < 0 || deltaSeconds > .25f ||
        !std::isfinite(arrivalTolerance) || arrivalTolerance < .01f || arrivalTolerance > 1.f)
        throw std::invalid_argument("navigation path-follow inputs are invalid");
    if (state.complete)
        return current;
    state.nextPoint = std::clamp(state.nextPoint, std::size_t{1}, path.points.size());
    float remaining = speed * deltaSeconds;
    while (state.nextPoint < path.points.size()) {
        const auto target = path.points[state.nextPoint];
        const core::Vec3 offset{target.x - current.x, target.y - current.y, target.z - current.z};
        const float distance =
            std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
        if (distance <= arrivalTolerance) {
            current = target;
            ++state.nextPoint;
            continue;
        }
        if (remaining <= 0)
            return current;
        const float travel = std::min(remaining, distance);
        current.x += offset.x * travel / distance;
        current.y += offset.y * travel / distance;
        current.z += offset.z * travel / distance;
        remaining -= travel;
        if (travel + arrivalTolerance >= distance)
            ++state.nextPoint;
        else
            break;
    }
    if (state.nextPoint >= path.points.size()) {
        const auto goal = path.points.back();
        const float distance = std::sqrt((goal.x - current.x) * (goal.x - current.x) +
                                         (goal.y - current.y) * (goal.y - current.y) +
                                         (goal.z - current.z) * (goal.z - current.z));
        state.complete = distance <= arrivalTolerance;
    }
    return current;
}

bool isStale(const resources::NavigationData &data, std::span<const scene::Entity> worldEntities,
             const BakeSettings &settings) {
    return data.generatorVersion != resources::NavigationData::generatorVersion ||
           data.sourceSignature != NavigationSystem::sourceSignature(worldEntities, settings) ||
           data.agentHeight != settings.agentHeight || data.agentRadius != settings.agentRadius ||
           data.agentClimb != settings.agentClimb ||
           data.maximumSlopeDegrees != settings.maximumSlopeDegrees ||
           data.cellSize != settings.cellSize || data.cellHeight != settings.cellHeight;
}

const char *queryStatusName(QueryStatus status) noexcept {
    switch (status) {
    case QueryStatus::Success:
        return "Success";
    case QueryStatus::InvalidStart:
        return "Invalid Start";
    case QueryStatus::InvalidGoal:
        return "Invalid Goal";
    case QueryStatus::Unreachable:
        return "Unreachable";
    case QueryStatus::Failed:
        return "Failed";
    }
    return "Unknown";
}

} // namespace fps::navigation
