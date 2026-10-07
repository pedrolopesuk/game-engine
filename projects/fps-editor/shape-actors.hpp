#pragma once

#include "engine/scene/builtin-shapes.hpp"
#include "engine/scene/scene.hpp"

#include <string>

namespace fps::editor {

// What Create > Shape spawns for each built-in shape (ADR 0040): a static actor whose collider
// matches the rendered mesh. Cylinder uses a Box collider (the scene collider set has no
// cylinder; a box keeps the flat ends standable). Plane is a 10 x 10 m slab whose mesh is the unit
// box, so Scale Y is its visible thickness and the Box collider matches it exactly.
struct ShapeActor {
    std::string name;
    scene::Transform transform;
    scene::Collider collider;
    std::string meshAsset;
};

inline ShapeActor shapeActor(scene::BuiltinShape shape, core::Vec3 position) {
    ShapeActor actor;
    actor.name = std::string(scene::builtinShapeName(shape));
    actor.transform.position = position;
    actor.collider = {}; // Static box, collision and queries enabled.
    actor.meshAsset = std::string(scene::builtinShapeReference(shape));
    switch (shape) {
    case scene::BuiltinShape::Cube:
    case scene::BuiltinShape::Cylinder:
        break;
    case scene::BuiltinShape::Sphere:
        actor.collider.shape = scene::ColliderShape::Sphere;
        break;
    case scene::BuiltinShape::Capsule:
        // The capsule mesh is authored for 1:2:1, where it matches the Capsule collider exactly.
        actor.transform.scale = {1, 2, 1};
        actor.collider.shape = scene::ColliderShape::Capsule;
        break;
    case scene::BuiltinShape::Plane:
        actor.transform.scale = {10, .02f, 10};
        break;
    }
    return actor;
}

// Creates the shape actor in `scene` and returns its id.
inline std::uint64_t createShapeActor(scene::Scene &scene, scene::BuiltinShape shape,
                                      core::Vec3 position) {
    const auto actor = shapeActor(shape, position);
    const auto id =
        scene.create(actor.name, actor.transform, true, {.8f, .8f, .8f, 1}, 1, 0, actor.collider);
    scene.find(id)->meshAsset = actor.meshAsset;
    return id;
}

} // namespace fps::editor
