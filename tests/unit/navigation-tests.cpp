#include "engine/navigation/navigation-system.hpp"
#include "engine/resources/resource-manager.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

fps::scene::Entity box(std::uint64_t id, const char *name, fps::core::Vec3 position,
                       fps::core::Vec3 scale) {
    fps::scene::Entity entity;
    entity.id = id;
    entity.name = name;
    entity.transform.position = position;
    entity.transform.scale = scale;
    entity.collider = {fps::scene::ColliderShape::Box, fps::scene::ColliderMotion::Static, true,
                       true, 0};
    return entity;
}

std::vector<fps::scene::Entity> arena() {
    return {box(1, "Floor", {0, -.1f, 0}, {20, .2f, 20}),
            box(2, "CenterCover", {0, 1, 0}, {1.5f, 2, 1.5f})};
}

struct TemporaryRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-navigation-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryRoot() {
        if (!std::filesystem::create_directories(path))
            throw std::runtime_error("navigation test root could not be created");
    }
    ~TemporaryRoot() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

} // namespace

int main() {
    try {
        using namespace fps;
        const auto entities = arena();
        const auto data = navigation::NavigationSystem::bake(entities);
        require(!data.tileData.empty() && data.sourceSignature != 0,
                "Recast must bake bounded Detour tile data from static box colliders");
        navigation::NavigationSystem mesh(data);
        const auto route = mesh.findPath({-5, 0, 0}, {5, 0, 0});
        require(route && route.points.size() > 2,
                "Detour must route around the authored center obstacle");
        require(std::any_of(route.points.begin(), route.points.end(),
                            [](core::Vec3 point) {
                                return std::abs(point.x) < 1.1f && std::abs(point.z) > 1.f;
                            }),
                "route around the center obstacle must take a real detour");
        auto queryDisabledObstacle = entities;
        queryDisabledObstacle[1].collider.queryEnabled = false;
        const auto queryDisabledData = navigation::NavigationSystem::bake(queryDisabledObstacle);
        navigation::NavigationSystem queryDisabledMesh(queryDisabledData);
        const auto queryDisabledRoute = queryDisabledMesh.findPath({-5, 0, 0}, {5, 0, 0});
        require(queryDisabledRoute &&
                    std::any_of(queryDisabledRoute.points.begin(), queryDisabledRoute.points.end(),
                                [](core::Vec3 point) {
                                    return std::abs(point.x) < 1.1f && std::abs(point.z) > 1.f;
                                }),
                "navigation must respect movement collision even when physics query is disabled");
        const auto triangles = mesh.debugTriangles();
        require(!triangles.empty(), "loaded navigation mesh must expose debug triangles");

        navigation::PathFollowState state;
        core::Vec3 position = route.points.front();
        for (int tick = 0; tick < 1200 && !state.complete; ++tick)
            position =
                navigation::NavigationSystem::followPath(route, state, position, 3.f, 1.f / 60.f);
        require(state.complete && std::hypot(position.x - route.points.back().x,
                                             position.z - route.points.back().z) <= .16f,
                "fixed-step path following must reach the requested destination tolerance");

        const auto unreachableEntities =
            std::vector<scene::Entity>{box(1, "WestPlatform", {-5, -.1f, 0}, {6, .2f, 8}),
                                       box(2, "EastPlatform", {5, -.1f, 0}, {6, .2f, 8})};
        const auto disconnected = navigation::NavigationSystem::bake(unreachableEntities);
        navigation::NavigationSystem disconnectedMesh(disconnected);
        const auto unreachable = disconnectedMesh.findPath({-5, 0, 0}, {5, 0, 0});
        require(unreachable.status == navigation::QueryStatus::Unreachable &&
                    !unreachable.diagnostic.empty(),
                "Detour must reject a goal on a disconnected walkable island");
        const auto outside = mesh.findPath({100, 0, 100}, {5, 0, 0});
        require(outside.status == navigation::QueryStatus::InvalidStart &&
                    !outside.diagnostic.empty(),
                "invalid query starts must report a specific failure");
        require(!navigation::isStale(data, entities),
                "matching collider/settings signature must remain current");
        auto changed = entities;
        changed[1].transform.position.x += 1;
        require(navigation::isStale(data, changed),
                "editing an input collider must invalidate baked data");

        TemporaryRoot temporary;
        const auto file = temporary.path / "navigation" / "test.fpsnav";
        resources::saveNavigationData(file, data);
        resources::ResourceManager manager(temporary.path);
        const auto loaded = manager.loadNavigation("navigation/test.fpsnav");
        require(loaded && loaded.data->tileData == data.tileData &&
                    loaded.data->sourceSignature == data.sourceSignature &&
                    loaded.data->debugVertices == data.debugVertices,
                "ResourceManager must round-trip the versioned navigation resource");
        require(
            manager.identify(resources::ResourceKind::Navigation, "navigation/test.fpsnav").value ==
                "nav://navigation/test.fpsnav",
            "navigation resources must have stable nav:// identity");
        const auto outsidePath = manager.loadNavigation("../outside.fpsnav");
        require(outsidePath.info.state == resources::ResourceState::Failed &&
                    outsidePath.info.diagnostic.code ==
                        resources::ResourceError::PathOutsideProject,
                "navigation resource paths must remain confined to the project asset root");
        const auto wrongExtension = manager.loadNavigation("navigation/test.wav");
        require(wrongExtension.info.state == resources::ResourceState::Failed &&
                    wrongExtension.info.diagnostic.code ==
                        resources::ResourceError::UnsupportedFormat,
                "navigation resources must reject unsupported file extensions");
        {
            std::ofstream corrupt(file, std::ios::binary | std::ios::trunc);
            corrupt << "invalid navigation";
        }
        const auto invalid = manager.reloadNavigation("navigation/test.fpsnav");
        require(invalid.info.state == resources::ResourceState::Failed &&
                    !invalid.info.diagnostic.describe().empty(),
                "corrupt versioned navigation data must fail with a diagnostic");

        auto invalidShape = entities;
        invalidShape[1].collider.shape = scene::ColliderShape::Capsule;
        bool rejectedUnsupportedShape = false;
        try {
            (void)navigation::NavigationSystem::bake(invalidShape);
        } catch (const std::runtime_error &) {
            rejectedUnsupportedShape = true;
        }
        require(rejectedUnsupportedShape,
                "unsupported collision geometry must fail explicitly instead of being omitted");

        bool rejectedSettings = false;
        try {
            (void)navigation::NavigationSystem::bake(entities, {.agentRadius = 0});
        } catch (const std::invalid_argument &) {
            rejectedSettings = true;
        }
        require(rejectedSettings, "invalid agent settings must be rejected before baking");
        auto invalidTile = data;
        std::fill(invalidTile.tileData.begin(), invalidTile.tileData.end(), std::uint8_t{0});
        bool rejectedTile = false;
        try {
            navigation::NavigationSystem invalidRuntime(invalidTile);
        } catch (const std::runtime_error &) {
            rejectedTile = true;
        }
        require(rejectedTile, "malformed Detour payload must fail before runtime queries");
        std::cout << "navigation bake, Detour queries, failure paths, path following, and resource "
                     "round-trip passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
