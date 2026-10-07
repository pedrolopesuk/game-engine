#pragma once

#include "engine/core/camera.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace fps::scene {

enum class ColliderMotion : std::uint8_t { Static = 0, Kinematic = 1, Dynamic = 2 };
enum class ColliderShape : std::uint8_t { None = 0, Box = 1, Sphere = 2, Capsule = 3 };

struct Collider {
    ColliderShape shape = ColliderShape::Box;
    ColliderMotion motion = ColliderMotion::Static;
    bool collisionEnabled = true;
    bool queryEnabled = true;
    std::uint32_t target = 0;
    float friction = 0.2f;
    float restitution = 0;
    std::uint32_t surfaceId = 0;
    std::uint32_t layer = 1;
    std::uint32_t mask = 0xffffffffu;
    // Body physics (Dynamic only). massKg 0 = automatic from shape volume (1000 kg/m^3);
    // otherwise 0.01..100000 kg. Damping 0..10; gravity off sets the gravity factor to 0.
    float massKg = 0;
    float linearDamping = 0.05f;
    float angularDamping = 0.05f;
    bool enableGravity = true;
    // Air drag (ADR 0039, Dynamic only): quadratic drag coefficient 0..5 (0 = no drag) and the
    // linear velocity (m/s, each axis -1000..1000) the body starts with when Play builds it.
    float dragCoefficient = 0;
    core::Vec3 initialVelocity{};
};

inline Collider disabledCollider() {
    return {ColliderShape::None, ColliderMotion::Static, false, false, 0};
}

// Reusable render data. Empty resource paths select the engine's existing built-in fallback.
struct MeshComponent {
    std::string meshResource;
    std::string textureResource;
    std::array<float, 4> tint{1, 1, 1, 1};
    float tiling = 1;
    bool operator==(const MeshComponent &) const = default;
};

// Clip selection/configuration only. AnimationSystem owns transient playback time per entity.
struct AnimationComponent {
    std::string clip;
    float playbackSpeed = 1;
    bool loop = true;
    std::string graphResource;
    bool operator==(const AnimationComponent &) const = default;
};

// Graph selection is authored; execution state belongs to the runtime graph instance.
struct ScriptComponent {
    std::string graphResource;
    bool operator==(const ScriptComponent &) const = default;
};

enum class AudioEmitterBus : std::uint8_t { Sfx = 0, Ambient = 1 };
enum class AudioAttenuationCurve : std::uint8_t { InverseDistance = 0, Linear = 1 };

// Authored emitter configuration only. AudioSystem owns playback handles and cursor state.
struct AudioEmitterComponent {
    std::string audioResource;
    float gain = 1;
    bool loop = false;
    float minimumDistance = 1;
    float maximumDistance = 50;
    AudioEmitterBus bus = AudioEmitterBus::Ambient;
    AudioAttenuationCurve attenuationCurve = AudioAttenuationCurve::InverseDistance;
    int priority = 0;
    bool operator==(const AudioEmitterComponent &) const = default;
};

struct ColliderComponent {
    ColliderShape shape = ColliderShape::Box;
    ColliderMotion motion = ColliderMotion::Static;
    bool collisionEnabled = true;
    bool queryEnabled = true;
    float friction = 0.2f;
    float restitution = 0;
    std::uint32_t surfaceId = 0;
    std::uint32_t layer = 1;
    std::uint32_t mask = 0xffffffffu;
    // Body physics (Dynamic only). massKg 0 = automatic from shape volume (1000 kg/m^3);
    // otherwise 0.01..100000 kg. Damping 0..10; gravity off sets the gravity factor to 0.
    float massKg = 0;
    float linearDamping = 0.05f;
    float angularDamping = 0.05f;
    bool enableGravity = true;
    // Air drag (ADR 0039). Velocity axes are separate scalars so reflection can address them.
    float dragCoefficient = 0;
    float initialVelocityX = 0;
    float initialVelocityY = 0;
    float initialVelocityZ = 0;
    bool operator==(const ColliderComponent &) const = default;
};

enum class WeaponFireMode : std::uint8_t { Hitscan = 0 };

// Weapon configuration only. Combat owns firing, ammunition, reload and damage behavior.
struct WeaponComponent {
    std::string weaponId = "test-rifle";
    std::string displayName = "Test Rifle";
    WeaponFireMode fireMode = WeaponFireMode::Hitscan;
    float damage = 25;
    float fireInterval = .1f;
    int magazine = 30;
    int reserve = 90;
    float reloadSeconds = 2;
    float range = 100;
    bool operator==(const WeaponComponent &) const = default;
};

struct WeaponComponentOverrides {
    std::optional<float> damage;
    std::optional<float> fireInterval;
    std::optional<int> magazine;
    std::optional<int> reserve;
    std::optional<float> reloadSeconds;
    std::optional<float> range;
    bool operator==(const WeaponComponentOverrides &) const = default;
};

struct GameObjectOverrides {
    std::optional<WeaponComponentOverrides> weapon;
    bool operator==(const GameObjectOverrides &) const = default;
};

// Scene-owned reference and sparse values for one instance of a reusable game object.
struct GameObjectInstance {
    std::string blueprintResource;
    GameObjectOverrides overrides;
    bool operator==(const GameObjectInstance &) const = default;
};

using GameObjectComponent =
    std::variant<MeshComponent, ColliderComponent, WeaponComponent, AnimationComponent,
                 AudioEmitterComponent, ScriptComponent>;

enum class ComponentPropertyType : std::uint8_t {
    Boolean,
    Integer,
    Number,
    String,
    Enum,
    Resource
};

} // namespace fps::scene
