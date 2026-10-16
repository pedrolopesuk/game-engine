#include "engine/scene/property-reflection.hpp"

#include <cmath>
#include <limits>
#include <type_traits>

namespace fps::scene {
namespace {

template <typename T> const T *getComponent(const GameObjectComponent &component) {
    return std::get_if<T>(&component);
}

template <typename T> T *getComponent(GameObjectComponent &component) {
    return std::get_if<T>(&component);
}

template <typename T, auto Member> PropertyValue getMember(const GameObjectComponent &component) {
    const auto *value = getComponent<T>(component);
    if (!value)
        return false;
    const auto &member = value->*Member;
    if constexpr (std::is_same_v<std::decay_t<decltype(member)>, bool>)
        return member;
    else if constexpr (std::is_enum_v<std::decay_t<decltype(member)>>)
        return static_cast<std::int64_t>(member);
    else if constexpr (std::is_integral_v<std::decay_t<decltype(member)>>)
        return static_cast<std::int64_t>(member);
    else if constexpr (std::is_floating_point_v<std::decay_t<decltype(member)>>)
        return static_cast<double>(member);
    else
        return member;
}

template <typename T, auto Member>
bool setMember(GameObjectComponent &component, const PropertyValue &input) {
    auto *value = getComponent<T>(component);
    if (!value)
        return false;
    auto &member = value->*Member;
    if constexpr (std::is_same_v<std::decay_t<decltype(member)>, bool>) {
        if (const auto *typed = std::get_if<bool>(&input)) {
            member = *typed;
            return true;
        }
    } else if constexpr (std::is_enum_v<std::decay_t<decltype(member)>>) {
        if (const auto *typed = std::get_if<std::int64_t>(&input)) {
            member = static_cast<std::decay_t<decltype(member)>>(*typed);
            return true;
        }
    } else if constexpr (std::is_integral_v<std::decay_t<decltype(member)>>) {
        if (const auto *typed = std::get_if<std::int64_t>(&input)) {
            if (*typed < std::numeric_limits<std::decay_t<decltype(member)>>::min() ||
                *typed > std::numeric_limits<std::decay_t<decltype(member)>>::max())
                return false;
            member = static_cast<std::decay_t<decltype(member)>>(*typed);
            return true;
        }
    } else if constexpr (std::is_floating_point_v<std::decay_t<decltype(member)>>) {
        if (const auto *typed = std::get_if<double>(&input)) {
            member = static_cast<std::decay_t<decltype(member)>>(*typed);
            return true;
        }
    } else if constexpr (std::is_same_v<std::decay_t<decltype(member)>, std::string>) {
        if (const auto *typed = std::get_if<std::string>(&input)) {
            member = *typed;
            return true;
        }
    } else if constexpr (std::is_same_v<std::decay_t<decltype(member)>, std::array<float, 4>>) {
        if (const auto *typed = std::get_if<std::array<float, 4>>(&input)) {
            member = *typed;
            return true;
        }
    }
    return false;
}

constexpr EnumValueDescriptor shapeValues[]{{"none", 0}, {"box", 1}, {"sphere", 2}, {"capsule", 3}};
constexpr EnumValueDescriptor motionValues[]{{"static", 0}, {"kinematic", 1}, {"dynamic", 2}};
constexpr EnumValueDescriptor fireModeValues[]{{"hitscan", 0}, {"projectile", 1}};
constexpr EnumValueDescriptor triggerModeValues[]{{"semi", 0}, {"burst", 1}, {"auto", 2}};
constexpr EnumValueDescriptor damageTypeValues[]{
    {"bullet", 0}, {"high-calibre", 1}, {"explosive", 2}, {"melee", 3}, {"impact", 4}};
constexpr EnumValueDescriptor audioBusValues[]{{"sfx", 0}, {"ambient", 1}};
constexpr EnumValueDescriptor attenuationCurveValues[]{{"inverse-distance", 0}, {"linear", 1}};

#define FIELD(T, member, serialized, kind, cat, min, max)                                          \
    {serialized,                                                                                   \
     ComponentPropertyType::kind,                                                                  \
     cat,                                                                                          \
     min,                                                                                          \
     max,                                                                                          \
     nullptr,                                                                                      \
     0,                                                                                            \
     &getMember<T, &T::member>,                                                                    \
     &setMember<T, &T::member>}
#define ENUM_FIELD(T, member, serialized, cat, values)                                             \
    {serialized,                                                                                   \
     ComponentPropertyType::Enum,                                                                  \
     cat,                                                                                          \
     std::nullopt,                                                                                 \
     std::nullopt,                                                                                 \
     values,                                                                                       \
     std::size(values),                                                                            \
     &getMember<T, &T::member>,                                                                    \
     &setMember<T, &T::member>}

constexpr PropertyFieldDescriptor meshFields[]{
    FIELD(MeshComponent, meshResource, "mesh", Resource, "Rendering", std::nullopt, std::nullopt),
    FIELD(MeshComponent, textureResource, "texture", Resource, "Rendering", std::nullopt,
          std::nullopt),
    FIELD(MeshComponent, materialResource, "material", Resource, "Rendering", std::nullopt,
          std::nullopt),
    FIELD(MeshComponent, tint, "tint", Number, "Rendering", 0.0, 1.0),
    FIELD(MeshComponent, tiling, "tiling", Number, "Rendering", 0.000001, 64.0)};
constexpr PropertyFieldDescriptor colliderFields[]{
    ENUM_FIELD(ColliderComponent, shape, "shape", "Collision", shapeValues),
    ENUM_FIELD(ColliderComponent, motion, "motion", "Collision", motionValues),
    FIELD(ColliderComponent, collisionEnabled, "collision", Boolean, "Collision", std::nullopt,
          std::nullopt),
    FIELD(ColliderComponent, queryEnabled, "query", Boolean, "Collision", std::nullopt,
          std::nullopt),
    FIELD(ColliderComponent, friction, "friction", Number, "Physics Material", 0.0, 4.0),
    FIELD(ColliderComponent, restitution, "restitution", Number, "Physics Material", 0.0, 1.0),
    FIELD(ColliderComponent, physicalMaterial, "physical-material", Resource, "Physics Material",
          std::nullopt, std::nullopt),
    FIELD(ColliderComponent, layer, "layer", Integer, "Collision", 1.0, 2147483648.0),
    FIELD(ColliderComponent, mask, "mask", Integer, "Collision", 0.0, 4294967295.0),
    FIELD(ColliderComponent, massKg, "mass", Number, "Physics", 0.0, 100000.0),
    FIELD(ColliderComponent, linearDamping, "linear-damping", Number, "Physics", 0.0, 10.0),
    FIELD(ColliderComponent, angularDamping, "angular-damping", Number, "Physics", 0.0, 10.0),
    FIELD(ColliderComponent, enableGravity, "gravity", Boolean, "Physics", std::nullopt,
          std::nullopt),
    FIELD(ColliderComponent, dragCoefficient, "drag", Number, "Physics", 0.0, 5.0),
    FIELD(ColliderComponent, initialVelocityX, "initial-velocity-x", Number, "Physics", -1000.0,
          1000.0),
    FIELD(ColliderComponent, initialVelocityY, "initial-velocity-y", Number, "Physics", -1000.0,
          1000.0),
    FIELD(ColliderComponent, initialVelocityZ, "initial-velocity-z", Number, "Physics", -1000.0,
          1000.0)};
constexpr PropertyFieldDescriptor weaponFields[]{
    FIELD(WeaponComponent, weaponId, "id", String, "Weapon", std::nullopt, std::nullopt),
    FIELD(WeaponComponent, displayName, "name", String, "Weapon", std::nullopt, std::nullopt),
    ENUM_FIELD(WeaponComponent, fireMode, "fire-mode", "Weapon", fireModeValues),
    FIELD(WeaponComponent, damage, "damage", Number, "Weapon", 0.000001, 1000.0),
    FIELD(WeaponComponent, fireInterval, "fire-interval", Number, "Weapon", 0.000001, 10.0),
    FIELD(WeaponComponent, magazine, "magazine", Integer, "Weapon", 1.0, 100000.0),
    FIELD(WeaponComponent, reserve, "reserve", Integer, "Weapon", 0.0, 100000.0),
    FIELD(WeaponComponent, reloadSeconds, "reload-seconds", Number, "Weapon", 0.000001, 60.0),
    FIELD(WeaponComponent, range, "range", Number, "Weapon", 0.000001, 1000.0),
    ENUM_FIELD(WeaponComponent, damageType, "damage-type", "Weapon", damageTypeValues),
    FIELD(WeaponComponent, muzzleEffect, "muzzle-effect", Resource, "Effects", std::nullopt,
          std::nullopt),
    FIELD(WeaponComponent, tracerEffect, "tracer-effect", Resource, "Effects", std::nullopt,
          std::nullopt),
    FIELD(WeaponComponent, tracerEvery, "tracer-every", Integer, "Effects", 0.0, 100.0),
    FIELD(WeaponComponent, casingEffect, "casing-effect", Resource, "Effects", std::nullopt,
          std::nullopt),
    FIELD(WeaponComponent, fireSound, "fire-sound", Resource, "Sounds", std::nullopt, std::nullopt),
    FIELD(WeaponComponent, dryFireSound, "dry-fire-sound", Resource, "Sounds", std::nullopt,
          std::nullopt),
    FIELD(WeaponComponent, reloadOutSound, "reload-out-sound", Resource, "Sounds", std::nullopt,
          std::nullopt),
    FIELD(WeaponComponent, reloadInSound, "reload-in-sound", Resource, "Sounds", std::nullopt,
          std::nullopt),
    FIELD(WeaponComponent, reloadBoltSound, "reload-bolt-sound", Resource, "Sounds", std::nullopt,
          std::nullopt),
    FIELD(WeaponComponent, equipSound, "equip-sound", Resource, "Sounds", std::nullopt,
          std::nullopt),
    FIELD(WeaponComponent, holsterSound, "holster-sound", Resource, "Sounds", std::nullopt,
          std::nullopt),
    FIELD(WeaponComponent, throwSound, "throw-sound", Resource, "Sounds", std::nullopt,
          std::nullopt),
    FIELD(WeaponComponent, shake, "shake", Number, "Effects", 0.0, 1.0),
    FIELD(WeaponComponent, fovKick, "fov-kick", Number, "Effects", 0.0, 0.05),
    ENUM_FIELD(WeaponComponent, triggerMode, "trigger-mode", "Weapon", triggerModeValues),
    FIELD(WeaponComponent, burstCount, "burst-count", Integer, "Weapon", 1.0, 100.0),
    FIELD(WeaponComponent, roundsPerMinute, "rounds-per-minute", Number, "Weapon", 0.0, 100000.0),
    FIELD(WeaponComponent, ammoType, "ammo-type", Resource, "Weapon", std::nullopt, std::nullopt),
    FIELD(WeaponComponent, projectile, "projectile", Resource, "Weapon", std::nullopt,
          std::nullopt),
    FIELD(WeaponComponent, reloadCancelAllowed, "reload-cancel", Boolean, "Reload", std::nullopt,
          std::nullopt),
    FIELD(WeaponComponent, tacticalReloadSeconds, "tactical-reload-seconds", Number, "Reload", 0.0,
          60.0),
    FIELD(WeaponComponent, emptyReloadSeconds, "empty-reload-seconds", Number, "Reload", 0.0, 60.0),
    FIELD(WeaponComponent, spreadBase, "spread-base", Number, "Spread", 0.0, 1.0),
    FIELD(WeaponComponent, spreadBloomPerShot, "spread-bloom-per-shot", Number, "Spread", 0.0, 1.0),
    FIELD(WeaponComponent, spreadRecovery, "spread-recovery", Number, "Spread", 0.0, 100.0),
    FIELD(WeaponComponent, recoilPitch, "recoil-pitch", Number, "Recoil", -3.2, 3.2),
    FIELD(WeaponComponent, recoilYaw, "recoil-yaw", Number, "Recoil", -3.2, 3.2)};
constexpr PropertyFieldDescriptor animationFields[]{
    FIELD(AnimationComponent, clip, "clip", String, "Animation", std::nullopt, std::nullopt),
    FIELD(AnimationComponent, playbackSpeed, "playback-speed", Number, "Animation", 0.0, 16.0),
    FIELD(AnimationComponent, loop, "loop", Boolean, "Animation", std::nullopt, std::nullopt),
    FIELD(AnimationComponent, graphResource, "graph", Resource, "Animation", std::nullopt,
          std::nullopt)};
constexpr PropertyFieldDescriptor audioFields[]{
    FIELD(AudioEmitterComponent, audioResource, "audio", Resource, "Audio", std::nullopt,
          std::nullopt),
    FIELD(AudioEmitterComponent, gain, "gain", Number, "Audio", 0.0, 4.0),
    FIELD(AudioEmitterComponent, loop, "loop", Boolean, "Audio", std::nullopt, std::nullopt),
    FIELD(AudioEmitterComponent, minimumDistance, "minimum-distance", Number, "Audio", 0.01,
          10000.0),
    FIELD(AudioEmitterComponent, maximumDistance, "maximum-distance", Number, "Audio", 0.01,
          10000.0),
    ENUM_FIELD(AudioEmitterComponent, bus, "bus", "Audio", audioBusValues),
    ENUM_FIELD(AudioEmitterComponent, attenuationCurve, "rolloff", "Audio", attenuationCurveValues),
    FIELD(AudioEmitterComponent, priority, "priority", Integer, "Audio", -100.0, 100.0)};
constexpr PropertyFieldDescriptor scriptFields[]{FIELD(
    ScriptComponent, graphResource, "graph", Resource, "Scripting", std::nullopt, std::nullopt)};
constexpr EnumValueDescriptor anchorValues[]{{"preset", 0}, {"anchored", 1}, {"free", 2}};
constexpr PropertyFieldDescriptor destructibleFields[]{
    FIELD(DestructibleComponent, enabled, "enabled", Boolean, "Destruction", std::nullopt,
          std::nullopt),
    FIELD(DestructibleComponent, preset, "preset", Resource, "Destruction", std::nullopt,
          std::nullopt),
    FIELD(DestructibleComponent, healthScale, "health-scale", Number, "Destruction", 0.01, 100.0),
    ENUM_FIELD(DestructibleComponent, anchor, "anchor", "Destruction", anchorValues),
    FIELD(DestructibleComponent, cellSize, "cell-size", Number, "Destruction", 0.0, 10.0)};
constexpr PropertyFieldDescriptor explosiveFields[]{
    FIELD(ExplosiveComponent, enabled, "enabled", Boolean, "Explosive", std::nullopt, std::nullopt),
    FIELD(ExplosiveComponent, radius, "radius", Number, "Explosive", 0.1, 100.0),
    FIELD(ExplosiveComponent, damage, "damage", Number, "Explosive", 0.0, 100000.0),
    FIELD(ExplosiveComponent, falloff, "falloff", Number, "Explosive", 0.0, 8.0),
    FIELD(ExplosiveComponent, impulse, "impulse", Number, "Explosive", 0.0, 1000000.0),
    FIELD(ExplosiveComponent, delay, "delay", Number, "Explosive", 0.0, 10.0),
    FIELD(ExplosiveComponent, effect, "effect", Resource, "Explosive", std::nullopt, std::nullopt),
    FIELD(ExplosiveComponent, sound, "sound", Resource, "Explosive", std::nullopt, std::nullopt),
    FIELD(ExplosiveComponent, shake, "shake", Number, "Explosive", 0.0, 4.0)};
constexpr EnumValueDescriptor lightTypeValues[]{
    {"directional", 0}, {"point", 1}, {"spot", 2}, {"sky", 3}};
constexpr EnumValueDescriptor skySourceValues[]{{"captured-scene", 0}, {"specified-color", 1}};
constexpr PropertyFieldDescriptor lightFields[]{
    ENUM_FIELD(LightComponent, type, "type", "Light", lightTypeValues),
    FIELD(LightComponent, enabled, "enabled", Boolean, "Light", std::nullopt, std::nullopt),
    FIELD(LightComponent, color, "color", Number, "Light", 0.0, 1.0),
    FIELD(LightComponent, intensity, "intensity", Number, "Light", 0.0, 100000.0),
    FIELD(LightComponent, radius, "radius", Number, "Light", 0.1, 1000.0),
    FIELD(LightComponent, sourceRadius, "source-radius", Number, "Light", 0.0, 10.0),
    FIELD(LightComponent, innerConeDegrees, "inner-cone", Number, "Light", 0.0, 89.0),
    FIELD(LightComponent, outerConeDegrees, "outer-cone", Number, "Light", 1.0, 89.0),
    FIELD(LightComponent, castShadows, "cast-shadows", Boolean, "Light", std::nullopt,
          std::nullopt),
    FIELD(LightComponent, shadowBias, "shadow-bias", Number, "Light", 0.0, 1.0),
    FIELD(LightComponent, shadowSlopeBias, "shadow-slope-bias", Number, "Light", 0.0, 1.0),
    FIELD(LightComponent, atmosphereSun, "atmosphere-sun", Boolean, "Light", std::nullopt,
          std::nullopt),
    FIELD(LightComponent, dynamicShadowDistance, "dynamic-shadow-distance", Number,
          "Cascaded Shadow Maps", 1.0, 2000.0),
    FIELD(LightComponent, numCascades, "num-cascades", Integer, "Cascaded Shadow Maps", 1.0, 4.0),
    FIELD(LightComponent, cascadeDistributionExponent, "cascade-distribution-exponent", Number,
          "Cascaded Shadow Maps", 1.0, 4.0),
    FIELD(LightComponent, cascadeTransitionFraction, "cascade-transition-fraction", Number,
          "Cascaded Shadow Maps", 0.0, 0.5),
    ENUM_FIELD(LightComponent, skySource, "sky-source", "Light", skySourceValues),
    FIELD(LightComponent, lowerColor, "lower-color", Number, "Light", 0.0, 1.0)};
constexpr EnumValueDescriptor cameraModeValues[]{
    {"first-person", 0}, {"third-person", 1}, {"top-down", 2}, {"orbit", 3}};
constexpr EnumValueDescriptor movementModeValues[]{
    {"walk", 0}, {"fall", 1}, {"fly", 2}, {"swim", 3}};
constexpr PropertyFieldDescriptor characterFields[]{
    FIELD(CharacterComponent, characterResource, "character", Resource, "Character", std::nullopt,
          std::nullopt),
    FIELD(CharacterComponent, capsuleRadius, "capsule-radius", Number, "Collision", 0.1, 2.0),
    FIELD(CharacterComponent, capsuleHeight, "capsule-height", Number, "Collision", 0.5, 5.0)};
constexpr PropertyFieldDescriptor cameraFields[]{
    ENUM_FIELD(CameraComponent, mode, "mode", "Camera", cameraModeValues),
    FIELD(CameraComponent, fieldOfView, "field-of-view", Number, "Camera", 60.0, 120.0),
    FIELD(CameraComponent, springArmLength, "spring-arm-length", Number, "Camera", 0.0, 50.0),
    FIELD(CameraComponent, targetHeight, "target-height", Number, "Camera", -5.0, 10.0),
    FIELD(CameraComponent, topDownHeight, "top-down-height", Number, "Camera", 1.0, 100.0),
    FIELD(CameraComponent, orbitSpeed, "orbit-speed", Number, "Camera", -10.0, 10.0)};
constexpr PropertyFieldDescriptor movementFields[]{
    FIELD(MovementComponent, tuningResource, "tuning", Resource, "Movement", std::nullopt,
          std::nullopt),
    ENUM_FIELD(MovementComponent, mode, "mode", "Movement", movementModeValues)};
constexpr EnumValueDescriptor postProcessModeValues[]{{"box", 0}, {"unbound", 1}};
constexpr EnumValueDescriptor tonemapperValues[]{{"none", 0}, {"reinhard", 1}, {"aces-fitted", 2}};
constexpr PropertyFieldDescriptor postProcessVolumeFields[]{
    ENUM_FIELD(PostProcessVolumeComponent, mode, "mode", "Volume", postProcessModeValues),
    FIELD(PostProcessVolumeComponent, enabled, "enabled", Boolean, "Volume", std::nullopt,
          std::nullopt),
    FIELD(PostProcessVolumeComponent, priority, "priority", Integer, "Volume", -100000.0, 100000.0),
    FIELD(PostProcessVolumeComponent, blendRadius, "blend-radius", Number, "Volume", 0.0, 100000.0),
    FIELD(PostProcessVolumeComponent, blendWeight, "blend-weight", Number, "Volume", 0.0, 1.0),
    FIELD(PostProcessVolumeComponent, overrides, "overrides", Integer, "Overrides", 0.0, 31.0),
    FIELD(PostProcessVolumeComponent, exposure, "exposure", Number, "Post Process", 1.0 / 64.0,
          64.0),
    ENUM_FIELD(PostProcessVolumeComponent, tonemapper, "tonemapper", "Post Process",
               tonemapperValues),
    FIELD(PostProcessVolumeComponent, contrast, "contrast", Number, "Post Process", 0.0, 4.0),
    FIELD(PostProcessVolumeComponent, saturation, "saturation", Number, "Post Process", 0.0, 4.0),
    FIELD(PostProcessVolumeComponent, vignette, "vignette", Number, "Post Process", 0.0, 1.0)};

constexpr PropertyFieldDescriptor pickupFields[]{
    FIELD(PickupComponent, item, "item", Resource, "Pickup", std::nullopt, std::nullopt),
    FIELD(PickupComponent, count, "count", Integer, "Pickup", 1.0, 1000.0),
    FIELD(PickupComponent, radius, "radius", Number, "Pickup", 0.1, 10.0)};

constexpr PropertyTypeDescriptor types[]{
    {"mesh", "Rendering", meshFields, std::size(meshFields)},
    {"collider", "Collision", colliderFields, std::size(colliderFields)},
    {"weapon", "Weapon", weaponFields, std::size(weaponFields)},
    {"animation", "Animation", animationFields, std::size(animationFields)},
    {"audio-emitter", "Audio", audioFields, std::size(audioFields)},
    {"script", "Scripting", scriptFields, std::size(scriptFields)},
    {"destructible", "Destruction", destructibleFields, std::size(destructibleFields)},
    {"explosive", "Explosive", explosiveFields, std::size(explosiveFields)},
    {"light", "Light", lightFields, std::size(lightFields)},
    {"character", "Character", characterFields, std::size(characterFields)},
    {"camera", "Camera", cameraFields, std::size(cameraFields)},
    {"movement", "Movement", movementFields, std::size(movementFields)},
    {"post-process-volume", "Post Process Volume", postProcessVolumeFields,
     std::size(postProcessVolumeFields)},
    {"pickup", "Pickup", pickupFields, std::size(pickupFields)}};

} // namespace

const PropertyTypeDescriptor *propertyType(const GameObjectComponent &component) {
    return std::visit(
        [](const auto &value) -> const PropertyTypeDescriptor * {
            using T = std::decay_t<decltype(value)>;
            const char *name = nullptr;
            if constexpr (std::is_same_v<T, MeshComponent>)
                name = "mesh";
            else if constexpr (std::is_same_v<T, ColliderComponent>)
                name = "collider";
            else if constexpr (std::is_same_v<T, WeaponComponent>)
                name = "weapon";
            else if constexpr (std::is_same_v<T, AnimationComponent>)
                name = "animation";
            else if constexpr (std::is_same_v<T, AudioEmitterComponent>)
                name = "audio-emitter";
            else if constexpr (std::is_same_v<T, DestructibleComponent>)
                name = "destructible";
            else if constexpr (std::is_same_v<T, ExplosiveComponent>)
                name = "explosive";
            else if constexpr (std::is_same_v<T, LightComponent>)
                name = "light";
            else if constexpr (std::is_same_v<T, CharacterComponent>)
                name = "character";
            else if constexpr (std::is_same_v<T, CameraComponent>)
                name = "camera";
            else if constexpr (std::is_same_v<T, MovementComponent>)
                name = "movement";
            else if constexpr (std::is_same_v<T, PostProcessVolumeComponent>)
                name = "post-process-volume";
            else if constexpr (std::is_same_v<T, PickupComponent>)
                name = "pickup";
            else
                name = "script";
            return propertyType(name);
        },
        component);
}

const PropertyTypeDescriptor *propertyType(std::string_view name) {
    for (const auto &type : types)
        if (name == type.name)
            return &type;
    return nullptr;
}

const PropertyFieldDescriptor *propertyField(const PropertyTypeDescriptor &type,
                                             std::string_view name) {
    for (std::size_t index = 0; index < type.fieldCount; ++index)
        if (name == type.fields[index].name)
            return &type.fields[index];
    return nullptr;
}

bool validatePropertyRange(const PropertyFieldDescriptor &field, const PropertyValue &value) {
    if (!field.minimum && !field.maximum && field.type != ComponentPropertyType::Enum)
        return true;
    if (field.type == ComponentPropertyType::Enum) {
        const auto *number = std::get_if<std::int64_t>(&value);
        if (!number)
            return false;
        for (std::size_t index = 0; index < field.enumValueCount; ++index)
            if (field.enumValues[index].value == *number)
                return true;
        return false;
    }
    if (std::string_view(field.name) == "layer") {
        const auto *integer = std::get_if<std::int64_t>(&value);
        return integer && *integer > 0 && (*integer & (*integer - 1)) == 0;
    }
    double number = 0;
    if (const auto *floating = std::get_if<double>(&value))
        number = *floating;
    else if (const auto *integer = std::get_if<std::int64_t>(&value))
        number = static_cast<double>(*integer);
    else if (field.type == ComponentPropertyType::Number &&
             std::holds_alternative<std::array<float, 4>>(value)) {
        for (const auto channel : std::get<std::array<float, 4>>(value))
            if (!std::isfinite(channel) || (field.minimum && channel < *field.minimum) ||
                (field.maximum && channel > *field.maximum))
                return false;
        return true;
    } else
        return false;
    return std::isfinite(number) && (!field.minimum || number >= *field.minimum) &&
           (!field.maximum || number <= *field.maximum);
}

bool setProperty(GameObjectComponent &component, std::string_view name,
                 const PropertyValue &value) {
    const auto *type = propertyType(component);
    const auto *field = type ? propertyField(*type, name) : nullptr;
    return field && validatePropertyRange(*field, value) && field->set(component, value);
}

} // namespace fps::scene
