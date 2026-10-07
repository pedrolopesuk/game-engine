#include "gameplay/fps/body-sync.hpp"

#include <exception>

namespace fps::gameplay {
namespace {

scene::Transform posed(scene::Transform transform, const physics::BodyTransform &body) {
    transform.position = body.position;
    transform.rotation = body.rotation;
    return transform;
}

} // namespace

std::size_t applyBodyTransforms(std::span<scene::Entity> worldEntities,
                                std::span<const physics::BodyTransform> bodies) {
    std::size_t applied = 0;
    for (const auto &body : bodies)
        for (auto &entity : worldEntities)
            if (entity.id == body.entity) {
                entity.transform = posed(entity.transform, body);
                ++applied;
                break;
            }
    return applied;
}

std::size_t applyBodyTransforms(scene::Scene &runtime,
                                std::span<const physics::BodyTransform> bodies) {
    std::size_t applied = 0;
    for (const auto &body : bodies) {
        if (!runtime.find(body.entity))
            continue;
        try {
            runtime.setWorldTransform(body.entity,
                                      posed(runtime.worldTransform(body.entity), body));
            ++applied;
        } catch (const std::exception &) {
            // Sheared parent chains cannot hold this pose; keep the last valid runtime pose.
        }
    }
    return applied;
}

} // namespace fps::gameplay
