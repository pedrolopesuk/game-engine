#pragma once

#include "engine/resources/navigation-data.hpp"
#include "engine/scene/scene.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fps::navigation {

struct BakeSettings {
    float agentHeight = 1.8f;
    float agentRadius = .3f;
    float agentClimb = .4f;
    float maximumSlopeDegrees = 45;
    float cellSize = .2f;
    float cellHeight = .1f;
};

enum class QueryStatus : std::uint8_t { Success, InvalidStart, InvalidGoal, Unreachable, Failed };

struct PathResult {
    QueryStatus status = QueryStatus::Failed;
    std::vector<core::Vec3> points;
    std::string diagnostic;

    explicit operator bool() const noexcept {
        return status == QueryStatus::Success && !points.empty();
    }
};

struct PathFollowState {
    std::size_t nextPoint = 1;
    bool complete = false;
};

struct NavTriangle {
    std::array<core::Vec3, 3> vertices;
};

// Recast baking and Detour query types are private to navigation-system.cpp.
class NavigationSystem {
  public:
    explicit NavigationSystem(const resources::NavigationData &data);
    ~NavigationSystem();
    NavigationSystem(const NavigationSystem &) = delete;
    NavigationSystem &operator=(const NavigationSystem &) = delete;
    NavigationSystem(NavigationSystem &&) noexcept;
    NavigationSystem &operator=(NavigationSystem &&) noexcept;

    static resources::NavigationData bake(std::span<const scene::Entity> worldEntities,
                                          const BakeSettings &settings = {});
    static std::uint64_t sourceSignature(std::span<const scene::Entity> worldEntities,
                                         const BakeSettings &settings = {});

    PathResult findPath(core::Vec3 start, core::Vec3 goal) const;
    // The walkable surface point nearest to `point` within `horizontalExtent` metres (and 4 m
    // vertically); nothing when the point is not near the navigation mesh.
    std::optional<core::Vec3> nearestPoint(core::Vec3 point, float horizontalExtent = 2.f) const;
    // A uniformly random point on the walkable surface (area weighted). `uniform` returns values in
    // [0, 1); nothing when the mesh is empty.
    std::optional<core::Vec3> randomPoint(const std::function<float()> &uniform) const;
    // Total walkable area in square metres (ground projected), for coverage checks and tests.
    float walkableArea() const;
    std::span<const NavTriangle> debugTriangles() const;

    // Moves at most speed*delta toward the next straight-path corner; state can be retained
    // between fixed simulation ticks. It does not bypass the caller's collision/movement system.
    static core::Vec3 followPath(const PathResult &path, PathFollowState &state, core::Vec3 current,
                                 float speed, float deltaSeconds, float arrivalTolerance = .15f);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

bool isStale(const resources::NavigationData &data, std::span<const scene::Entity> worldEntities,
             const BakeSettings &settings = {});

const char *queryStatusName(QueryStatus status) noexcept;

} // namespace fps::navigation
