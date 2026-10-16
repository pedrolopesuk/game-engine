#pragma once

#include "engine/core/camera.hpp"
#include "engine/scene/gameplay-assets.hpp"

#include <array>
#include <cmath>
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
    // Runtime physical-material slot (ADR 0048): assigned by gameplay content when Play builds
    // the world from `physicalMaterial`, reported back by physics queries. Never authored.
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
    // Project-relative .fpsphysmat (ADR 0048). Empty = the project's default physical material.
    std::string physicalMaterial;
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
    std::string materialResource; // .fpsmat (ADR 0054); empty = the engine default material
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

// Composition data for a generic controllable pawn. Runtime state remains in engine/gameplay.
struct CharacterComponent {
    std::string characterResource; // .fpschar presentation data
    float capsuleRadius = .3f;
    float capsuleHeight = 1.8f;
    bool operator==(const CharacterComponent &) const = default;
};

struct CameraComponent {
    CameraMode mode = CameraMode::FirstPerson;
    float fieldOfView = 90;
    float springArmLength = 4;
    float targetHeight = 1.5f;
    float topDownHeight = 12;
    float orbitSpeed = .5f;
    bool operator==(const CameraComponent &) const = default;
};

struct MovementComponent {
    std::string tuningResource; // .fpsmove
    MovementMode mode = MovementMode::Walk;
    bool operator==(const MovementComponent &) const = default;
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

// Null when a scene-level emitter (ADR 0050 Sound Emitter actor or instance override) is inside
// its supported ranges, otherwise the first offending field. Unlike the Blueprint component, an
// empty clip is allowed and means "silent" so a freshly created emitter is valid.
inline const char *audioEmitterError(const AudioEmitterComponent &value) {
    const auto inRange = [](float number, float low, float high) {
        return std::isfinite(number) && number >= low && number <= high;
    };
    if (!validAssetReference(value.audioResource, ".wav"))
        return "audio";
    if (!inRange(value.gain, 0, 4))
        return "gain";
    if (!inRange(value.minimumDistance, .01f, 10000) ||
        !inRange(value.maximumDistance, .01f, 10000) ||
        value.maximumDistance <= value.minimumDistance)
        return "distance";
    if (static_cast<unsigned>(value.bus) > static_cast<unsigned>(AudioEmitterBus::Ambient))
        return "bus";
    if (static_cast<unsigned>(value.attenuationCurve) >
        static_cast<unsigned>(AudioAttenuationCurve::Linear))
        return "attenuation-curve";
    if (value.priority < -1000 || value.priority > 1000)
        return "priority";
    return nullptr;
}

struct ColliderComponent {
    ColliderShape shape = ColliderShape::Box;
    ColliderMotion motion = ColliderMotion::Static;
    bool collisionEnabled = true;
    bool queryEnabled = true;
    float friction = 0.2f;
    float restitution = 0;
    std::string physicalMaterial; // .fpsphysmat; empty = project default (ADR 0048)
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

enum class WeaponFireMode : std::uint8_t { Hitscan = 0, Projectile = 1 };

// Trigger behavior (ADR 0064): Semi = one shot per press, Burst = a fixed burst per press,
// Auto = fires while the trigger is held. Independent of the hitscan/projectile delivery mode.
enum class WeaponTriggerMode : std::uint8_t { Semi = 0, Burst = 1, Auto = 2 };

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
    // Presentation and damage data (ADR 0048). Effects are .fpsfx, sounds .fpscue; empty = none.
    DamageType damageType = DamageType::Bullet;
    std::string muzzleEffect;
    std::string tracerEffect;
    int tracerEvery = 1; // one tracer every N shots (0 = never)
    std::string casingEffect;
    std::string fireSound;
    std::string dryFireSound;
    std::string reloadOutSound;
    std::string reloadInSound;
    std::string reloadBoltSound;
    // ADR 0064 per-weapon feedback audio: raised / lowered by the inventory and thrown grenades.
    std::string equipSound;
    std::string holsterSound;
    std::string throwSound;
    float shake = .55f;    // camera shake energy added per shot (0..1)
    float fovKick = .008f; // FOV punch per shot (0..0.05)
    // ADR 0064 generic weapon tuning. Every new field defaults to the previous hitscan/auto
    // behavior so existing `.fpsobj` v9 documents and authored weapons load unchanged.
    WeaponTriggerMode triggerMode = WeaponTriggerMode::Auto;
    int burstCount = 3;        // rounds per burst when triggerMode is Burst (1..100)
    float roundsPerMinute = 0; // 0 = use `fireInterval`; otherwise the fire cadence in rounds/min
    std::string ammoType;      // .fpsammo; empty = the weapon owns a plain round reserve
    std::string projectile;    // .fpsprojectile; required when fireMode is Projectile
    bool reloadCancelAllowed = false; // a fresh trigger press aborts a tactical reload
    float tacticalReloadSeconds = 0;  // 0 = use `reloadSeconds` for a non-empty reload
    float emptyReloadSeconds = 0;     // 0 = use `reloadSeconds` for an empty reload
    float spreadBase = 0;             // radians; resting spread at full recovery
    float spreadBloomPerShot = 0;     // radians added per shot
    float spreadRecovery = 4;         // radians/second the bloom decays toward `spreadBase`
    float recoilPitch = 0;            // radians up added to the aim per shot (deterministic)
    float recoilYaw = 0;              // radians sideways added per shot (deterministic)
    bool operator==(const WeaponComponent &) const = default;
};

// Destruction (ADR 0048): a reference to a Destruction Preset asset plus per-object overrides.
// Authored data only: gameplay::Destruction owns runtime health, cells, fracture and debris.
enum class DestructibleAnchor : std::uint8_t { Preset = 0, Anchored = 1, Free = 2 };

struct DestructibleComponent {
    bool enabled = true;
    std::string preset;    // .fpsdestruct
    float healthScale = 1; // multiplies the preset's object and cell health (0.01..100)
    DestructibleAnchor anchor = DestructibleAnchor::Preset; // overrides the preset's anchoring
    float cellSize = 0; // 0 = preset; otherwise cell size in metres (0.1..10)
    bool operator==(const DestructibleComponent &) const = default;
};

// Null when every field is inside its supported range, otherwise the first offending field.
inline const char *destructibleError(const DestructibleComponent &value) {
    const auto inRange = [](float number, float low, float high) {
        return number >= low && number <= high; // false for NaN
    };
    if (value.preset.empty() || !validAssetReference(value.preset, ".fpsdestruct"))
        return "preset";
    if (!inRange(value.healthScale, .01f, 100))
        return "health-scale";
    if (static_cast<unsigned>(value.anchor) > static_cast<unsigned>(DestructibleAnchor::Free))
        return "anchor";
    if (value.cellSize != 0 && !inRange(value.cellSize, .1f, 10))
        return "cell-size";
    return nullptr;
}

// Radial explosion (ADR 0048), triggered when the owning destructible is destroyed. Damage uses
// DamageType::Explosive and falls off as (1 - d/radius)^falloff; impulse pushes Dynamic bodies.
struct ExplosiveComponent {
    bool enabled = true;
    float radius = 5;    // metres (0.1..100)
    float damage = 300;  // at the centre (0..100000)
    float falloff = 1;   // exponent (0..8); 0 = full damage everywhere in the radius
    float impulse = 600; // N s at the centre (0..1e6)
    float delay = .12f;  // seconds between destruction and detonation (0..10); staggers chains
    std::string effect;  // .fpsfx
    std::string sound;   // .fpscue
    float shake = 1;     // camera shake energy for a viewer at the centre (0..4)
    bool operator==(const ExplosiveComponent &) const = default;
};

inline const char *explosiveError(const ExplosiveComponent &value) {
    const auto inRange = [](float number, float low, float high) {
        return number >= low && number <= high;
    };
    if (!inRange(value.radius, .1f, 100))
        return "radius";
    if (!inRange(value.damage, 0, 100000))
        return "damage";
    if (!inRange(value.falloff, 0, 8))
        return "falloff";
    if (!inRange(value.impulse, 0, 1000000))
        return "impulse";
    if (!inRange(value.delay, 0, 10))
        return "delay";
    if (!validAssetReference(value.effect, ".fpsfx"))
        return "effect";
    if (!validAssetReference(value.sound, ".fpscue"))
        return "sound";
    if (!inRange(value.shake, 0, 4))
        return "shake";
    return nullptr;
}

// Light source (ADR 0050, ADR 0051). Authored data only: the renderer gathers enabled lights from
// the scenario each frame. Lights shine along the actor's local -Y axis, so an unrotated Spot or
// Directional light points straight down; rotate the actor to aim it.
// Directional: lights the scene like the World Settings sun. Up to four per level contribute; one
// is the primary sun (`atmosphereSun`, else the first) which owns the sun shadow map, the others
// light without shadows. The primary replaces the World Settings sun values.
// Point/Spot: clustered forward local lights, inverse-square falloff (clamped inside sourceRadius)
// smoothly windowed to zero at `radius`; with `castShadows` the most important ones get a shadow
// map (Spot: one perspective map, Point: six cube faces) within the project shadow budget.
// Sky: Unreal's Sky Light. Not positional: it replaces the World Settings hemispheric ambient
// (colour/lowerColor times intensity) for the whole level; World Settings stays the fallback.
enum class LightType : std::uint8_t { Directional = 0, Point = 1, Spot = 2, Sky = 3 };

// Where a Sky Light takes its upper hemisphere colour from.
enum class SkyLightSource : std::uint8_t {
    CapturedScene = 0, // the World Settings sky gradient (horizon/zenith), tinted by `color`
    SpecifiedColor = 1 // `color` itself
};

struct LightComponent {
    LightType type = LightType::Point;
    bool enabled = true;
    std::array<float, 4> color{1, 1, 1, 1}; // linear RGB 0..1 (Sky: tint or specified colour)
    float intensity = 8;                    // Directional/Sky 0..16; Point/Spot 0..100000
    float radius = 8;                       // attenuation radius in metres (0.1..1000)
    float sourceRadius = 0;                 // emitter size in metres (0..10)
    float innerConeDegrees = 20;            // Spot: full-intensity half angle (0..89)
    float outerConeDegrees = 35;            // Spot: zero-intensity half angle (1..89, >= inner)
    bool castShadows = false;               // Directional: sun shadow map; Point/Spot: local map
    // Unreal's Shadow Bias / Shadow Slope Bias (0..1, 0.5 neutral). Local lights scale a depth
    // offset and a normal offset by the shadow texel size at the receiving surface.
    float shadowBias = 0.5f;
    float shadowSlopeBias = 0.5f;
    // Directional: this light is the primary / Atmosphere Sun (sun shadow caster). When none or
    // several are marked the first marked (else the first enabled) directional light wins.
    bool atmosphereSun = false;
    // Directional: cascaded shadow maps of the sun (ADR 0053), Unreal's Dynamic Shadow Distance
    // (metres from the camera), Num Dynamic Shadow Cascades, Cascade Distribution Exponent (1 =
    // linear splits, higher packs cascades towards the camera) and Cascade Transition Fraction
    // (share of each cascade blended into the next). Ignored by other light types.
    float dynamicShadowDistance = 80;
    int numCascades = 3;
    float cascadeDistributionExponent = 3;
    float cascadeTransitionFraction = 0.1f;
    // Sky Light only.
    SkyLightSource skySource = SkyLightSource::CapturedScene;
    std::array<float, 4> lowerColor{0.07f, 0.065f, 0.055f, 1}; // lower hemisphere colour
    bool operator==(const LightComponent &) const = default;
};

enum class PostProcessVolumeMode : std::uint8_t { Box = 0, Unbound = 1 };

// Override bits are stable on disk. Bits 5..8 are reserved for the later bloom, depth-of-field,
// motion-blur and color-grading-LUT slots; this version only accepts and evaluates bits 0..4.
enum PostProcessVolumeField : std::uint32_t {
    PostProcessFieldExposure = 1u << 0,
    PostProcessFieldTonemapper = 1u << 1,
    PostProcessFieldContrast = 1u << 2,
    PostProcessFieldSaturation = 1u << 3,
    PostProcessFieldVignette = 1u << 4,
    PostProcessFieldBloomReserved = 1u << 5,
    PostProcessFieldDepthOfFieldReserved = 1u << 6,
    PostProcessFieldMotionBlurReserved = 1u << 7,
    PostProcessFieldColorGradingLutReserved = 1u << 8,
};
inline constexpr std::uint32_t postProcessVolumeImplementedFields =
    PostProcessFieldExposure | PostProcessFieldTonemapper | PostProcessFieldContrast |
    PostProcessFieldSaturation | PostProcessFieldVignette;

// A generic engine volume. Box bounds are the actor's transformed unit box; Unbound ignores its
// transform. Values participate only when the corresponding override bit is enabled.
struct PostProcessVolumeComponent {
    PostProcessVolumeMode mode = PostProcessVolumeMode::Box;
    bool enabled = true;
    int priority = 0;
    float blendRadius = 0;
    float blendWeight = 1;
    std::uint32_t overrides = 0;
    float exposure = 1;
    std::uint32_t tonemapper = 0; // none, Reinhard, ACES-fitted
    float contrast = 1;
    float saturation = 1;
    float vignette = 0;
    bool operator==(const PostProcessVolumeComponent &) const = default;
};

inline const char *postProcessVolumeError(const PostProcessVolumeComponent &value) {
    const auto inRange = [](float number, float low, float high) {
        return std::isfinite(number) && number >= low && number <= high;
    };
    if (static_cast<unsigned>(value.mode) > static_cast<unsigned>(PostProcessVolumeMode::Unbound))
        return "mode";
    if (value.priority < -100000 || value.priority > 100000)
        return "priority";
    if (!inRange(value.blendRadius, 0, 100000))
        return "blend-radius";
    if (!inRange(value.blendWeight, 0, 1))
        return "blend-weight";
    if ((value.overrides & ~postProcessVolumeImplementedFields) != 0)
        return "override-mask";
    if (!inRange(value.exposure, 1.0f / 64.0f, 64))
        return "exposure";
    if (value.tonemapper > 2)
        return "tonemapper";
    if (!inRange(value.contrast, 0, 4))
        return "contrast";
    if (!inRange(value.saturation, 0, 4))
        return "saturation";
    if (!inRange(value.vignette, 0, 1))
        return "vignette";
    return nullptr;
}

// Null when every field is inside its supported range, otherwise the first offending field.
inline const char *lightError(const LightComponent &value) {
    const auto inRange = [](float number, float low, float high) {
        return std::isfinite(number) && number >= low && number <= high;
    };
    if (static_cast<unsigned>(value.type) > static_cast<unsigned>(LightType::Sky))
        return "type";
    for (const float channel : value.color)
        if (!inRange(channel, 0, 1))
            return "color";
    const bool ambientScale = value.type == LightType::Directional || value.type == LightType::Sky;
    if (!inRange(value.intensity, 0, ambientScale ? 16.f : 100000.f))
        return "intensity";
    if (!inRange(value.shadowBias, 0, 1))
        return "shadow-bias";
    if (!inRange(value.shadowSlopeBias, 0, 1))
        return "shadow-slope-bias";
    if (!inRange(value.dynamicShadowDistance, 1, 2000))
        return "dynamic-shadow-distance";
    if (value.numCascades < 1 || value.numCascades > 4)
        return "num-cascades";
    if (!inRange(value.cascadeDistributionExponent, 1, 4))
        return "cascade-distribution-exponent";
    if (!inRange(value.cascadeTransitionFraction, 0, 0.5f))
        return "cascade-transition-fraction";
    if (static_cast<unsigned>(value.skySource) >
        static_cast<unsigned>(SkyLightSource::SpecifiedColor))
        return "sky-source";
    for (const float channel : value.lowerColor)
        if (!inRange(channel, 0, 1))
            return "lower-color";
    if (!inRange(value.radius, .1f, 1000))
        return "radius";
    if (!inRange(value.sourceRadius, 0, 10))
        return "source-radius";
    if (!inRange(value.innerConeDegrees, 0, 89))
        return "inner-cone";
    if (!inRange(value.outerConeDegrees, 1, 89) || value.outerConeDegrees < value.innerConeDegrees)
        return "outer-cone";
    return nullptr;
}

struct WeaponComponentOverrides {
    std::optional<float> damage;
    std::optional<float> fireInterval;
    std::optional<int> magazine;
    std::optional<int> reserve;
    std::optional<float> reloadSeconds;
    std::optional<float> range;
    bool operator==(const WeaponComponentOverrides &) const = default;
};

// Per-instance overrides of an inherited ColliderComponent (ADR 0049). Each bit names one
// Details field; `values` holds the instance's value for every set bit and is ignored (kept at
// the default-constructed value by normalize) for clear bits. Fields not set inherit the
// Blueprint, so later Blueprint edits still reach them.
enum ColliderField : std::uint32_t {
    ColliderFieldShape = 1u << 0,
    ColliderFieldMotion = 1u << 1,
    ColliderFieldCollisionEnabled = 1u << 2, // collisionEnabled + queryEnabled
    ColliderFieldChannel = 1u << 3,          // object layer
    ColliderFieldResponses = 1u << 4,        // response mask
    ColliderFieldFriction = 1u << 5,
    ColliderFieldRestitution = 1u << 6,
    ColliderFieldPhysicalMaterial = 1u << 7,
    ColliderFieldMass = 1u << 8,
    ColliderFieldLinearDamping = 1u << 9,
    ColliderFieldAngularDamping = 1u << 10,
    ColliderFieldGravity = 1u << 11,
    ColliderFieldDrag = 1u << 12,
    ColliderFieldInitialVelocity = 1u << 13,
};
inline constexpr std::uint32_t colliderFieldCount = 14;
inline constexpr std::uint32_t allColliderFields = (1u << colliderFieldCount) - 1;

// Copies the fields named by `fields` from `source` into `target`.
inline void copyColliderFields(ColliderComponent &target, const ColliderComponent &source,
                               std::uint32_t fields) {
    if (fields & ColliderFieldShape)
        target.shape = source.shape;
    if (fields & ColliderFieldMotion)
        target.motion = source.motion;
    if (fields & ColliderFieldCollisionEnabled) {
        target.collisionEnabled = source.collisionEnabled;
        target.queryEnabled = source.queryEnabled;
    }
    if (fields & ColliderFieldChannel)
        target.layer = source.layer;
    if (fields & ColliderFieldResponses)
        target.mask = source.mask;
    if (fields & ColliderFieldFriction)
        target.friction = source.friction;
    if (fields & ColliderFieldRestitution)
        target.restitution = source.restitution;
    if (fields & ColliderFieldPhysicalMaterial)
        target.physicalMaterial = source.physicalMaterial;
    if (fields & ColliderFieldMass)
        target.massKg = source.massKg;
    if (fields & ColliderFieldLinearDamping)
        target.linearDamping = source.linearDamping;
    if (fields & ColliderFieldAngularDamping)
        target.angularDamping = source.angularDamping;
    if (fields & ColliderFieldGravity)
        target.enableGravity = source.enableGravity;
    if (fields & ColliderFieldDrag)
        target.dragCoefficient = source.dragCoefficient;
    if (fields & ColliderFieldInitialVelocity) {
        target.initialVelocityX = source.initialVelocityX;
        target.initialVelocityY = source.initialVelocityY;
        target.initialVelocityZ = source.initialVelocityZ;
    }
}

// Bits of the fields whose values differ between `left` and `right`.
inline std::uint32_t differingColliderFields(const ColliderComponent &left,
                                             const ColliderComponent &right) {
    std::uint32_t fields = 0;
    for (std::uint32_t bit = 0; bit < colliderFieldCount; ++bit) {
        auto copy = left;
        copyColliderFields(copy, right, 1u << bit);
        if (!(copy == left))
            fields |= 1u << bit;
    }
    return fields;
}

struct ColliderComponentOverrides {
    std::uint32_t fields = 0;
    ColliderComponent values;
    bool empty() const {
        return fields == 0;
    }
    // Resets the values of clear bits so equality and serialization see only real overrides.
    void normalize() {
        fields &= allColliderFields;
        ColliderComponent kept;
        copyColliderFields(kept, values, fields);
        values = kept;
    }
    void set(std::uint32_t field, const ColliderComponent &source) {
        copyColliderFields(values, source, field);
        fields |= field;
    }
    void reset(std::uint32_t field) {
        fields &= ~field;
        normalize();
    }
    void applyTo(ColliderComponent &collider) const {
        copyColliderFields(collider, values, fields);
    }
    // Name of the first override value outside the ColliderComponent ranges, or nullptr.
    const char *error() const {
        ColliderComponent value;
        copyColliderFields(value, values, fields);
        const auto inRange = [](float number, float low, float high) {
            return std::isfinite(number) && number >= low && number <= high;
        };
        if ((fields & ~allColliderFields) != 0)
            return "field set";
        if (static_cast<unsigned>(value.shape) > static_cast<unsigned>(ColliderShape::Capsule) ||
            static_cast<unsigned>(value.motion) > static_cast<unsigned>(ColliderMotion::Dynamic))
            return "shape/motion";
        if (value.layer == 0 || (value.layer & (value.layer - 1)) != 0)
            return "channel";
        if (!inRange(value.friction, 0, 4))
            return "friction";
        if (!inRange(value.restitution, 0, 1))
            return "restitution";
        if (!validAssetReference(value.physicalMaterial, ".fpsphysmat"))
            return "physical material";
        if (!std::isfinite(value.massKg) ||
            (value.massKg != 0 && !inRange(value.massKg, .01f, 100000)))
            return "mass";
        if (!inRange(value.linearDamping, 0, 10) || !inRange(value.angularDamping, 0, 10))
            return "damping";
        if (!inRange(value.dragCoefficient, 0, 5))
            return "drag";
        for (const float axis :
             {value.initialVelocityX, value.initialVelocityY, value.initialVelocityZ})
            if (!inRange(axis, -1000, 1000))
                return "initial velocity";
        return nullptr;
    }
    bool operator==(const ColliderComponentOverrides &other) const {
        if (fields != other.fields)
            return false;
        ColliderComponent left, right;
        copyColliderFields(left, values, fields);
        copyColliderFields(right, other.values, fields);
        return left == right;
    }
};

struct GameObjectOverrides {
    std::optional<WeaponComponentOverrides> weapon;
    // Empty (fields == 0) = the instance inherits every Blueprint collider field.
    ColliderComponentOverrides collider;
    bool operator==(const GameObjectOverrides &) const = default;
};

// Scene-owned reference and sparse values for one instance of a reusable game object.
struct GameObjectInstance {
    std::string blueprintResource;
    GameObjectOverrides overrides;
    bool operator==(const GameObjectInstance &) const = default;
};

// ADR 0064 pickup: a world weapon/item a collector takes within `radius` metres (Play spawns it at
// the entity's position). `item` is a project-relative .fpsitem.
struct PickupComponent {
    std::string item;
    int count = 1;        // items per pickup (1..1000)
    float radius = 1.25f; // collection radius in metres (0.1..10)
    bool operator==(const PickupComponent &) const = default;
};

using GameObjectComponent =
    std::variant<MeshComponent, ColliderComponent, WeaponComponent, AnimationComponent,
                 AudioEmitterComponent, ScriptComponent, DestructibleComponent, ExplosiveComponent,
                 LightComponent, CharacterComponent, CameraComponent, MovementComponent,
                 PostProcessVolumeComponent, PickupComponent>;

enum class ComponentPropertyType : std::uint8_t {
    Boolean,
    Integer,
    Number,
    String,
    Enum,
    Resource
};

} // namespace fps::scene
