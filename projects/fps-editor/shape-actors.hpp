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

// Create > Light (ADR 0050): a mesh-less, collision-free actor carrying a LightComponent. Lights
// point down their local -Y axis; the Directional light (the sun) starts tilted like the default
// World Settings sun and uses its colour/intensity, with shadows on. The spot starts pointing
// straight down.
inline scene::LightComponent defaultLight(scene::LightType type) {
    scene::LightComponent light;
    light.type = type;
    if (type == scene::LightType::Directional) {
        const scene::WorldLighting world;
        light.color = {world.sunColor.x, world.sunColor.y, world.sunColor.z, 1};
        light.intensity = world.sunIntensity;
        light.castShadows = true;
    } else if (type == scene::LightType::Spot) {
        light.intensity = 30;
        light.radius = 10;
        light.castShadows = true; // Unreal's default for new local lights (ADR 0051)
    } else if (type == scene::LightType::Point) {
        light.castShadows = true;
    } else {
        // Sky Light (ADR 0051): the World Settings sky gradient as ambient, scale 1. It replaces
        // the World Settings hemispheric ambient while it exists.
        light.intensity = 1;
        light.skySource = scene::SkyLightSource::CapturedScene;
        light.color = {1, 1, 1, 1};
        const scene::WorldLighting world;
        light.lowerColor = {world.groundAmbient.x, world.groundAmbient.y, world.groundAmbient.z, 1};
    }
    return light;
}

inline const char *lightActorName(scene::LightType type) {
    switch (type) {
    case scene::LightType::Directional:
        return "DirectionalLight";
    case scene::LightType::Spot:
        return "SpotLight";
    case scene::LightType::Sky:
        return "SkyLight";
    case scene::LightType::Point:
        break;
    }
    return "PointLight";
}

inline std::uint64_t createLightActor(scene::Scene &scene, scene::LightType type,
                                      core::Vec3 position) {
    scene::Transform transform;
    transform.position = position;
    if (type == scene::LightType::Directional)
        transform.rotation = {-.6f, .5f, 0}; // tilted sun; rotate the actor to aim it
    const auto id = scene.create(lightActorName(type), transform, false, {1, 1, 1, 1}, 1, 0,
                                 scene::disabledCollider());
    scene.find(id)->light = defaultLight(type);
    return id;
}

// Create > Audio > Sound Emitter (ADR 0050, Unreal's Ambient Sound): a mesh-less actor with a
// looping spatial emitter. The clip starts empty (silent) until one is picked in Details.
inline std::uint64_t createSoundEmitterActor(scene::Scene &scene, core::Vec3 position) {
    scene::Transform transform;
    transform.position = position;
    const auto id = scene.create("SoundEmitter", transform, false, {1, 1, 1, 1}, 1, 0,
                                 scene::disabledCollider());
    scene::AudioEmitterComponent emitter;
    emitter.loop = true;
    emitter.minimumDistance = 1;
    emitter.maximumDistance = 20;
    scene.find(id)->audio = emitter;
    return id;
}

// Create > Volume > Post Process Volume (ADR 0058). The actor's scale defines its box bounds.
inline std::uint64_t createPostProcessVolumeActor(scene::Scene &scene, core::Vec3 position) {
    scene::Transform transform;
    transform.position = position;
    transform.scale = {4, 4, 4};
    const auto id = scene.create("PostProcessVolume", transform, false, {1, 1, 1, 1}, 1, 0,
                                 scene::disabledCollider());
    scene.find(id)->postProcessVolume = scene::PostProcessVolumeComponent{};
    return id;
}

} // namespace fps::editor
