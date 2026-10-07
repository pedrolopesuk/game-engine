#include "projects/fps-editor/placement.hpp"

#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b, float tolerance = 1e-4f) {
    return std::abs(a - b) <= tolerance;
}

bool near(fps::core::Vec3 a, fps::core::Vec3 b, float tolerance = 1e-4f) {
    return near(a.x, b.x, tolerance) && near(a.y, b.y, tolerance) && near(a.z, b.z, tolerance);
}

fps::editor::Aabb box(fps::core::Vec3 centre, fps::core::Vec3 half) {
    return {fps::editor::subtract(centre, half), fps::editor::add(centre, half)};
}

} // namespace

int main() {
    try {
        using namespace fps;
        using editor::Aabb;
        // Bounds: unit box with scale, rotated box encloses its OBB, scaled sphere is exact.
        scene::Entity cube;
        cube.transform = {{1, 2, 3}, {2, 4, 6}, {}};
        auto bounds = editor::placementBounds(cube);
        require(near(bounds.min, {0, 0, 0}) && near(bounds.max, {2, 4, 6}),
                "box bounds must be position +/- half scale");
        cube.transform = {{}, {2, 2, 2}, {0, 0.7853982f, 0}};
        bounds = editor::placementBounds(cube);
        require(near(bounds.max.x, std::sqrt(2.f)) && near(bounds.max.y, 1),
                "rotated box bounds must enclose the oriented box");
        scene::Entity ball;
        ball.collider.shape = scene::ColliderShape::Sphere;
        ball.transform = {{}, {2, 2, 2}, {0, 0.7853982f, 0}};
        bounds = editor::placementBounds(ball);
        require(near(bounds.max.x, 1) && near(bounds.max.z, 1),
                "sphere bounds must not grow with rotation");

        // Sweep: a unit box moving +X hits a wall whose face is 2 units away.
        const Aabb mover = box({0, 0, 0}, {.5f, .5f, .5f});
        const Aabb wall = box({3, 0, 0}, {.5f, 2, 2});
        const auto hit = editor::sweepAabb(mover, {4, 0, 0}, wall);
        require(hit && near(hit->time, .5f) && near(hit->normal, {-1, 0, 0}),
                "sweep must report time of impact and face normal");
        require(!editor::sweepAabb(mover, {1, 0, 0}, wall), "short move must not hit");
        require(!editor::sweepAabb(mover, {0, 4, 0}, wall), "parallel move must not hit");
        require(!editor::sweepAabb(mover, {-4, 0, 0}, wall), "moving away must not hit");

        // Clamp: stop at contact.
        const std::vector<Aabb> walls{wall};
        auto allowed = editor::clampMove(mover, {4, 0, 0}, walls);
        require(near(allowed, {2, 0, 0}), "clamp must stop the box at the wall face");
        // Slide: diagonal move keeps the tangential component.
        allowed = editor::clampMove(mover, {4, 0, 1}, walls);
        require(near(allowed, {2, 0, 1}), "clamp must slide along the wall with the remainder");
        // Already touching: pushing into the face does nothing, sliding still works.
        const auto touching = editor::translated(mover, {2, 0, 0});
        allowed = editor::clampMove(touching, {1, 0, .5f}, walls);
        require(near(allowed, {0, 0, .5f}), "touching boxes must slide but not enter");
        // Two walls (a corner) block both axes.
        const std::vector<Aabb> corner{wall, box({0, 0, 3}, {4, 2, .5f})};
        allowed = editor::clampMove(mover, {4, 0, 4}, corner);
        require(near(allowed, {2, 0, 2}), "corner must stop both axes at contact");
        // Already overlapping: not pushed out, cannot go deeper, can back out and slide.
        const auto inside = editor::translated(mover, {2.25f, 0, 0});
        allowed = editor::clampMove(inside, {1, 0, 0}, walls);
        require(near(allowed, {0, 0, 0}), "overlapping box must not move deeper");
        allowed = editor::clampMove(inside, {-1, 0, .5f}, walls);
        require(near(allowed, {-1, 0, .5f}), "overlapping box must be free to back out");
        allowed = editor::clampMove(inside, {0, 0, 0}, walls);
        require(near(allowed, {0, 0, 0}), "overlap must never push the box out");
        // No obstacles: free.
        allowed = editor::clampMove(mover, {5, 6, 7}, {});
        require(near(allowed, {5, 6, 7}), "unobstructed moves must be unchanged");

        // Alt bypass and rotation/scale are never clamped.
        using editor::TransformTool;
        require(editor::placementCollisionActive(TransformTool::Move, false, true),
                "move with solids must collide");
        require(!editor::placementCollisionActive(TransformTool::Move, true, true),
                "Alt must bypass collision");
        require(!editor::placementCollisionActive(TransformTool::Rotate, false, true) &&
                    !editor::placementCollisionActive(TransformTool::Scale, false, true),
                "rotation and scale are not clamped");
        require(!editor::placementCollisionActive(TransformTool::Move, false, false),
                "no Solid in Editor objects means no clamping");

        // Drop to surface: a 1 m cube above a table (top at y = 0.75) rests on the table top.
        const Aabb table = box({0, .375f, 0}, {1, .375f, .5f});
        const Aabb floor = box({0, -.05f, 0}, {50, .05f, 50});
        const std::vector<Aabb> surfaces{floor, table};
        const Aabb crate = box({.2f, 3, 0}, {.5f, .5f, .5f});
        const auto drop = editor::dropDistance(crate, surfaces);
        require(drop && near(*drop, 2.5f - .75f), "drop must rest the crate on the table top");
        require(near(editor::translated(crate, {0, -*drop, 0}).min.y, .75f),
                "dropped bottom must equal the table top");
        const Aabb besideTable = box({5, 3, 0}, {.5f, .5f, .5f});
        require(near(*editor::dropDistance(besideTable, surfaces), 2.5f),
                "crate off the table must land on the floor");
        require(!editor::dropDistance(crate, std::vector<Aabb>{box({0, 10, 0}, {1, 1, 1})}),
                "nothing below must report no surface");
        const Aabb resting = box({0, 1.25f, 0}, {.5f, .5f, .5f});
        require(near(*editor::dropDistance(resting, surfaces), 0),
                "an object already resting must not move");

        // Surface ray + placement on the table top.
        scene::Entity tableEntity;
        tableEntity.id = 7;
        tableEntity.transform = {{0, .375f, 0}, {2, .75f, 1}, {}};
        const std::vector<scene::Entity> entities{tableEntity};
        const editor::Ray down{{.3f, 5, .1f}, {0, -1, 0}};
        const auto surface = editor::raycastSurfaces(down, entities, {});
        require(surface && surface->entity == 7 && near(surface->point, {.3f, .75f, .1f}) &&
                    near(surface->normal, {0, 1, 0}),
                "surface ray must hit the table top");
        const std::uint64_t excluded[]{7};
        require(!editor::raycastSurfaces(down, entities, excluded),
                "the selection must be excluded from surface picking");
        scene::Transform moving{{9, 9, 9}, {1, 2, 1}, {}};
        scene::Entity movingEntity;
        movingEntity.transform = moving;
        const auto placed = editor::placeOnSurface(moving, editor::placementBounds(movingEntity),
                                                   surface->point, surface->normal);
        require(near(placed.position, {.3f, 1.75f, .1f}) && near(placed.rotation, {0, 0, 0}),
                "placement must rest the bounds bottom on the hit point without rotating");
        // Wall face (+X normal) places the object against the wall.
        const auto onWall = editor::placeOnSurface(moving, editor::placementBounds(movingEntity),
                                                   {1, 1, 0}, {1, 0, 0});
        require(near(onWall.position, {1.5f, 1, 0}), "axis faces must rest along the normal");
        // Sloped face aligns local +Y to the normal.
        const float s = std::sqrt(.5f);
        const core::Vec3 slope{s, s, 0};
        const auto aligned =
            editor::placeOnSurface(moving, editor::placementBounds(movingEntity), {0, 0, 0}, slope);
        const auto up = editor::transformDirection(
            core::modelMatrix({}, {1, 1, 1}, aligned.rotation), {0, 1, 0});
        require(near(up, slope) && near(aligned.position, editor::scale(slope, 1)),
                "sloped faces must align up to the normal and rest on the point");
        const core::Vec3 tilted{0, s, s};
        require(
            near(editor::transformDirection(
                     core::modelMatrix({}, {1, 1, 1}, editor::alignUpToNormal(tilted)), {0, 1, 0}),
                 tilted),
            "alignment must work for Z tilts");
    } catch (const std::exception &error) {
        std::cerr << "editor placement test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "editor placement tests passed\n";
    return 0;
}
