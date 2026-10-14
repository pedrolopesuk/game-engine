#pragma once

// Details panel with several actors selected (ADR 0042). The Inspector draws the primary actor's
// fields; this header decides which sections every selected actor shares, which field values differ
// (shown as mixed), and copies exactly the fields the user edited on the primary to the other
// actors, so untouched fields (and untouched vector axes) keep each actor's own value.

#include "engine/scene/scene.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>

namespace fps::editor {

struct SharedSections {
    bool rendering = false;         // every actor is a plain (non-Blueprint) actor
    bool collision = false;         // every actor owns an editable scene collider (plain actors)
    bool gameObject = false;        // every actor is an instance of the same Blueprint
    bool destructible = false;      // every actor can carry destruction settings (ADR 0047)
    bool explosive = false;         // every actor can carry explosion settings (ADR 0048)
    bool physicalMaterial = false;  // every actor can name a physical material (ADR 0048)
    bool light = false;             // every actor can carry a light (ADR 0050)
    bool audio = false;             // every actor can carry a sound emitter (ADR 0050)
    bool postProcessVolume = false; // every actor can carry a post-process volume (ADR 0058)
};

inline SharedSections sharedSections(std::span<const scene::Entity *const> entities) {
    SharedSections shared;
    if (entities.empty())
        return shared;
    const bool allPlain =
        std::all_of(entities.begin(), entities.end(),
                    [](const scene::Entity *entity) { return !entity->gameObject; });
    shared.rendering = allPlain;
    shared.collision = allPlain;
    shared.destructible = true;
    shared.explosive = true;
    shared.physicalMaterial = true;
    shared.light = true;
    shared.audio = true;
    shared.postProcessVolume = true;
    const auto &first = entities.front()->gameObject;
    shared.gameObject =
        first && std::all_of(entities.begin(), entities.end(), [&](const scene::Entity *entity) {
            return entity->gameObject &&
                   entity->gameObject->blueprintResource == first->blueprintResource;
        });
    return shared;
}

// True when `get` differs between any two entities.
template <typename Get>
bool mixedValue(std::span<const scene::Entity *const> entities, const Get &get) {
    if (entities.size() < 2)
        return false;
    const auto reference = get(*entities.front());
    return std::any_of(entities.begin() + 1, entities.end(),
                       [&](const scene::Entity *entity) { return !(get(*entity) == reference); });
}

struct ColliderMixed {
    bool shape = false;
    bool motion = false;
    bool enabled = false; // collisionEnabled or queryEnabled differs
    bool layer = false;
    std::uint32_t maskBits = 0; // response bits that differ
    bool friction = false;
    bool restitution = false;
    bool physicalMaterial = false;
    bool massKg = false;
    bool linearDamping = false;
    bool angularDamping = false;
    bool enableGravity = false;
    bool dragCoefficient = false;
    std::array<bool, 3> initialVelocity{};
};

struct WeaponMixed {
    bool damage = false;
    bool fireInterval = false;
    bool magazine = false;
    bool reserve = false;
    bool reloadSeconds = false;
    bool range = false;
};

// Destructible fields whose values differ (ADR 0047/0048). `present` differs when only some
// actors carry their own settings.
struct DestructibleMixed {
    bool present = false;
    bool enabled = false;
    bool preset = false;
    bool healthScale = false;
    bool anchor = false;
    bool cellSize = false;
};

// Explosive fields whose values differ (ADR 0048).
struct ExplosiveMixed {
    bool present = false;
    bool enabled = false;
    bool radius = false;
    bool damage = false;
    bool falloff = false;
    bool impulse = false;
    bool delay = false;
    bool effect = false;
    bool sound = false;
    bool shake = false;
};

// Light fields whose values differ (ADR 0050).
struct LightMixed {
    bool present = false;
    bool type = false;
    bool enabled = false;
    bool color = false;
    bool intensity = false;
    bool radius = false;
    bool sourceRadius = false;
    bool innerCone = false;
    bool outerCone = false;
    bool castShadows = false;
    bool shadowBias = false;
    bool shadowSlopeBias = false;
    bool atmosphereSun = false;
    bool skySource = false;
    bool lowerColor = false;
};

// Sound emitter fields whose values differ (ADR 0050).
struct AudioMixed {
    bool present = false;
    bool audioResource = false;
    bool gain = false;
    bool loop = false;
    bool minimumDistance = false;
    bool maximumDistance = false;
    bool bus = false;
    bool attenuationCurve = false;
    bool priority = false;
};

struct EntityMixed {
    std::array<bool, 3> position{};
    std::array<bool, 3> rotation{};
    std::array<bool, 3> scale{};
    bool meshAsset = false;
    bool materialAsset = false;
    bool tint = false;
    bool target = false;
    bool solidInEditor = false;
    ColliderMixed collider;
    WeaponMixed weapon;
    DestructibleMixed destructible;
    ExplosiveMixed explosive;
    LightMixed light;
    AudioMixed audio;
};

namespace detail {
inline std::optional<scene::WeaponComponentOverrides> weaponOf(const scene::Entity &entity) {
    if (!entity.gameObject)
        return std::nullopt;
    return entity.gameObject->overrides.weapon;
}
template <typename T>
std::optional<T> weaponField(const scene::Entity &entity,
                             std::optional<T> scene::WeaponComponentOverrides::*member) {
    const auto weapon = weaponOf(entity);
    return weapon ? (*weapon).*member : std::nullopt;
}
} // namespace detail

// Mixed flags for local transform components and every field the multi-edit Inspector shows.
inline EntityMixed mixedFields(std::span<const scene::Entity *const> entities) {
    EntityMixed mixed;
    for (int axis = 0; axis < 3; ++axis) {
        mixed.position[axis] = mixedValue(
            entities, [&](const scene::Entity &e) { return (&e.transform.position.x)[axis]; });
        mixed.rotation[axis] = mixedValue(
            entities, [&](const scene::Entity &e) { return (&e.transform.rotation.x)[axis]; });
        mixed.scale[axis] = mixedValue(
            entities, [&](const scene::Entity &e) { return (&e.transform.scale.x)[axis]; });
        mixed.collider.initialVelocity[axis] = mixedValue(entities, [&](const scene::Entity &e) {
            return (&e.collider.initialVelocity.x)[axis];
        });
    }
    mixed.meshAsset = mixedValue(entities, [](const scene::Entity &e) { return e.meshAsset; });
    mixed.materialAsset =
        mixedValue(entities, [](const scene::Entity &e) { return e.materialAsset; });
    mixed.tint = mixedValue(entities, [](const scene::Entity &e) { return e.tint; });
    mixed.target = mixedValue(entities, [](const scene::Entity &e) { return e.collider.target; });
    mixed.solidInEditor =
        mixedValue(entities, [](const scene::Entity &e) { return e.solidInEditor; });
    auto &collider = mixed.collider;
    collider.shape = mixedValue(entities, [](const scene::Entity &e) { return e.collider.shape; });
    collider.motion =
        mixedValue(entities, [](const scene::Entity &e) { return e.collider.motion; });
    collider.enabled = mixedValue(entities, [](const scene::Entity &e) {
        return std::pair{e.collider.collisionEnabled, e.collider.queryEnabled};
    });
    collider.layer = mixedValue(entities, [](const scene::Entity &e) { return e.collider.layer; });
    if (!entities.empty())
        for (const auto *entity : entities)
            collider.maskBits |= entity->collider.mask ^ entities.front()->collider.mask;
    collider.friction =
        mixedValue(entities, [](const scene::Entity &e) { return e.collider.friction; });
    collider.restitution =
        mixedValue(entities, [](const scene::Entity &e) { return e.collider.restitution; });
    collider.physicalMaterial =
        mixedValue(entities, [](const scene::Entity &e) { return e.collider.physicalMaterial; });
    collider.massKg =
        mixedValue(entities, [](const scene::Entity &e) { return e.collider.massKg; });
    collider.linearDamping =
        mixedValue(entities, [](const scene::Entity &e) { return e.collider.linearDamping; });
    collider.angularDamping =
        mixedValue(entities, [](const scene::Entity &e) { return e.collider.angularDamping; });
    collider.enableGravity =
        mixedValue(entities, [](const scene::Entity &e) { return e.collider.enableGravity; });
    collider.dragCoefficient =
        mixedValue(entities, [](const scene::Entity &e) { return e.collider.dragCoefficient; });
    using Weapon = scene::WeaponComponentOverrides;
    const auto weapon = [&](auto member) {
        return mixedValue(entities,
                          [&](const scene::Entity &e) { return detail::weaponField(e, member); });
    };
    mixed.weapon.damage = weapon(&Weapon::damage);
    mixed.weapon.fireInterval = weapon(&Weapon::fireInterval);
    mixed.weapon.magazine = weapon(&Weapon::magazine);
    mixed.weapon.reserve = weapon(&Weapon::reserve);
    mixed.weapon.reloadSeconds = weapon(&Weapon::reloadSeconds);
    mixed.weapon.range = weapon(&Weapon::range);
    auto &destructible = mixed.destructible;
    destructible.present =
        mixedValue(entities, [](const scene::Entity &e) { return e.destructible.has_value(); });
    const auto field = [&](auto member) {
        return mixedValue(entities, [&](const scene::Entity &e) {
            using Value = std::decay_t<decltype(scene::DestructibleComponent{}.*member)>;
            return e.destructible ? std::optional<Value>((*e.destructible).*member) : std::nullopt;
        });
    };
    using Destructible = scene::DestructibleComponent;
    destructible.enabled = field(&Destructible::enabled);
    destructible.preset = field(&Destructible::preset);
    destructible.healthScale = field(&Destructible::healthScale);
    destructible.anchor = field(&Destructible::anchor);
    destructible.cellSize = field(&Destructible::cellSize);
    auto &explosive = mixed.explosive;
    explosive.present =
        mixedValue(entities, [](const scene::Entity &e) { return e.explosive.has_value(); });
    const auto blast = [&](auto member) {
        return mixedValue(entities, [&](const scene::Entity &e) {
            using Value = std::decay_t<decltype(scene::ExplosiveComponent{}.*member)>;
            return e.explosive ? std::optional<Value>((*e.explosive).*member) : std::nullopt;
        });
    };
    using Explosive = scene::ExplosiveComponent;
    explosive.enabled = blast(&Explosive::enabled);
    explosive.radius = blast(&Explosive::radius);
    explosive.damage = blast(&Explosive::damage);
    explosive.falloff = blast(&Explosive::falloff);
    explosive.impulse = blast(&Explosive::impulse);
    explosive.delay = blast(&Explosive::delay);
    explosive.effect = blast(&Explosive::effect);
    explosive.sound = blast(&Explosive::sound);
    explosive.shake = blast(&Explosive::shake);
    auto &light = mixed.light;
    light.present =
        mixedValue(entities, [](const scene::Entity &e) { return e.light.has_value(); });
    const auto lamp = [&](auto member) {
        return mixedValue(entities, [&](const scene::Entity &e) {
            using Value = std::decay_t<decltype(scene::LightComponent{}.*member)>;
            return e.light ? std::optional<Value>((*e.light).*member) : std::nullopt;
        });
    };
    using Light = scene::LightComponent;
    light.type = lamp(&Light::type);
    light.enabled = lamp(&Light::enabled);
    light.color = lamp(&Light::color);
    light.intensity = lamp(&Light::intensity);
    light.radius = lamp(&Light::radius);
    light.sourceRadius = lamp(&Light::sourceRadius);
    light.innerCone = lamp(&Light::innerConeDegrees);
    light.outerCone = lamp(&Light::outerConeDegrees);
    light.castShadows = lamp(&Light::castShadows);
    light.shadowBias = lamp(&Light::shadowBias);
    light.shadowSlopeBias = lamp(&Light::shadowSlopeBias);
    light.atmosphereSun = lamp(&Light::atmosphereSun);
    light.skySource = lamp(&Light::skySource);
    light.lowerColor = lamp(&Light::lowerColor);
    auto &audio = mixed.audio;
    audio.present =
        mixedValue(entities, [](const scene::Entity &e) { return e.audio.has_value(); });
    const auto sound = [&](auto member) {
        return mixedValue(entities, [&](const scene::Entity &e) {
            using Value = std::decay_t<decltype(scene::AudioEmitterComponent{}.*member)>;
            return e.audio ? std::optional<Value>((*e.audio).*member) : std::nullopt;
        });
    };
    using Audio = scene::AudioEmitterComponent;
    audio.audioResource = sound(&Audio::audioResource);
    audio.gain = sound(&Audio::gain);
    audio.loop = sound(&Audio::loop);
    audio.minimumDistance = sound(&Audio::minimumDistance);
    audio.maximumDistance = sound(&Audio::maximumDistance);
    audio.bus = sound(&Audio::bus);
    audio.attenuationCurve = sound(&Audio::attenuationCurve);
    audio.priority = sound(&Audio::priority);
    return mixed;
}

// Mixed flags for the effective (Blueprint + instance override) colliders of several Blueprint
// instances (ADR 0049), in the same shape the plain-actor Collision section uses.
inline ColliderMixed colliderMixed(std::span<const scene::ColliderComponent> colliders) {
    ColliderMixed mixed;
    if (colliders.size() < 2)
        return mixed;
    const auto &first = colliders.front();
    for (const auto &value : colliders) {
        const auto differs = scene::differingColliderFields(first, value);
        mixed.shape |= (differs & scene::ColliderFieldShape) != 0;
        mixed.motion |= (differs & scene::ColliderFieldMotion) != 0;
        mixed.enabled |= (differs & scene::ColliderFieldCollisionEnabled) != 0;
        mixed.layer |= (differs & scene::ColliderFieldChannel) != 0;
        mixed.maskBits |= first.mask ^ value.mask;
        mixed.friction |= (differs & scene::ColliderFieldFriction) != 0;
        mixed.restitution |= (differs & scene::ColliderFieldRestitution) != 0;
        mixed.physicalMaterial |= (differs & scene::ColliderFieldPhysicalMaterial) != 0;
        mixed.massKg |= (differs & scene::ColliderFieldMass) != 0;
        mixed.linearDamping |= (differs & scene::ColliderFieldLinearDamping) != 0;
        mixed.angularDamping |= (differs & scene::ColliderFieldAngularDamping) != 0;
        mixed.enableGravity |= (differs & scene::ColliderFieldGravity) != 0;
        mixed.dragCoefficient |= (differs & scene::ColliderFieldDrag) != 0;
        mixed.initialVelocity[0] |= first.initialVelocityX != value.initialVelocityX;
        mixed.initialVelocity[1] |= first.initialVelocityY != value.initialVelocityY;
        mixed.initialVelocity[2] |= first.initialVelocityZ != value.initialVelocityZ;
    }
    return mixed;
}

// Copies each collider override field (presence and value) that differs between `before` and
// `after` into `target`, leaving the target's other overrides alone (ADR 0049).
inline void propagateColliderOverrides(const scene::ColliderComponentOverrides &before,
                                       const scene::ColliderComponentOverrides &after,
                                       scene::ColliderComponentOverrides &target) {
    if (before == after)
        return;
    for (std::uint32_t bit = 0; bit < scene::colliderFieldCount; ++bit) {
        const std::uint32_t field = 1u << bit;
        scene::ColliderComponent old, edited;
        scene::copyColliderFields(old, before.values, before.fields & field);
        scene::copyColliderFields(edited, after.values, after.fields & field);
        if ((before.fields & field) == (after.fields & field) && old == edited)
            continue;
        if (after.fields & field)
            target.set(field, after.values);
        else
            target.reset(field);
    }
    target.normalize();
}

// Transform axes the Inspector wrote this frame. A write can leave the primary unchanged (Alt+click
// reset or typing its current value on a mixed axis) yet must still reach the other actors.
struct TransformWrites {
    std::array<bool, 3> position{};
    std::array<bool, 3> rotation{};
    std::array<bool, 3> scale{};
};

namespace detail {
template <typename T> void copyIfEdited(const T &before, const T &after, T &target) {
    if (!(before == after))
        target = after;
}
} // namespace detail

// Copies to `target` each field (each axis of a vector) that differs between `before` and `after`
// (the primary before and after this frame's Inspector edit). Identity, name, parent, Blueprint
// reference and every unedited field keep the target's own values. The transform is local;
// `writes` additionally copies the transform axes written this frame.
inline void propagateEdit(const scene::Entity &before, const scene::Entity &after,
                          scene::Entity &target, const TransformWrites *writes = nullptr) {
    using detail::copyIfEdited;
    for (int axis = 0; axis < 3; ++axis) {
        if (writes) {
            if (writes->position[axis])
                (&target.transform.position.x)[axis] = (&after.transform.position.x)[axis];
            if (writes->rotation[axis])
                (&target.transform.rotation.x)[axis] = (&after.transform.rotation.x)[axis];
            if (writes->scale[axis])
                (&target.transform.scale.x)[axis] = (&after.transform.scale.x)[axis];
        }
        copyIfEdited((&before.transform.position.x)[axis], (&after.transform.position.x)[axis],
                     (&target.transform.position.x)[axis]);
        copyIfEdited((&before.transform.rotation.x)[axis], (&after.transform.rotation.x)[axis],
                     (&target.transform.rotation.x)[axis]);
        copyIfEdited((&before.transform.scale.x)[axis], (&after.transform.scale.x)[axis],
                     (&target.transform.scale.x)[axis]);
        copyIfEdited((&before.collider.initialVelocity.x)[axis],
                     (&after.collider.initialVelocity.x)[axis],
                     (&target.collider.initialVelocity.x)[axis]);
    }
    copyIfEdited(before.meshAsset, after.meshAsset, target.meshAsset);
    copyIfEdited(before.materialAsset, after.materialAsset, target.materialAsset);
    copyIfEdited(before.tint, after.tint, target.tint);
    copyIfEdited(before.tiling, after.tiling, target.tiling);
    copyIfEdited(before.target, after.target, target.target);
    copyIfEdited(before.solidInEditor, after.solidInEditor, target.solidInEditor);
    const auto &from = before.collider;
    const auto &to = after.collider;
    auto &collider = target.collider;
    copyIfEdited(from.shape, to.shape, collider.shape);
    copyIfEdited(from.motion, to.motion, collider.motion);
    copyIfEdited(from.collisionEnabled, to.collisionEnabled, collider.collisionEnabled);
    copyIfEdited(from.queryEnabled, to.queryEnabled, collider.queryEnabled);
    copyIfEdited(from.target, to.target, collider.target);
    copyIfEdited(from.friction, to.friction, collider.friction);
    copyIfEdited(from.restitution, to.restitution, collider.restitution);
    copyIfEdited(from.physicalMaterial, to.physicalMaterial, collider.physicalMaterial);
    copyIfEdited(from.layer, to.layer, collider.layer);
    // Response channels: only the toggled bits.
    const auto changedBits = from.mask ^ to.mask;
    collider.mask = (collider.mask & ~changedBits) | (to.mask & changedBits);
    copyIfEdited(from.massKg, to.massKg, collider.massKg);
    copyIfEdited(from.linearDamping, to.linearDamping, collider.linearDamping);
    copyIfEdited(from.angularDamping, to.angularDamping, collider.angularDamping);
    copyIfEdited(from.enableGravity, to.enableGravity, collider.enableGravity);
    copyIfEdited(from.dragCoefficient, to.dragCoefficient, collider.dragCoefficient);
    // Destruction settings (ADR 0047): adding/removing the actor's own settings copies as a
    // whole; otherwise only the edited fields are copied, seeding actors that had none.
    if (before.destructible.has_value() != after.destructible.has_value()) {
        target.destructible = after.destructible;
    } else if (before.destructible && after.destructible &&
               !(*before.destructible == *after.destructible)) {
        auto value = target.destructible.value_or(*before.destructible);
        const auto &old = *before.destructible;
        const auto &edited = *after.destructible;
        copyIfEdited(old.enabled, edited.enabled, value.enabled);
        copyIfEdited(old.preset, edited.preset, value.preset);
        copyIfEdited(old.healthScale, edited.healthScale, value.healthScale);
        copyIfEdited(old.anchor, edited.anchor, value.anchor);
        copyIfEdited(old.cellSize, edited.cellSize, value.cellSize);
        target.destructible = value;
    }
    // Explosion settings (ADR 0048) follow the same whole-or-edited-fields rule.
    if (before.explosive.has_value() != after.explosive.has_value()) {
        target.explosive = after.explosive;
    } else if (before.explosive && after.explosive && !(*before.explosive == *after.explosive)) {
        auto value = target.explosive.value_or(*before.explosive);
        const auto &old = *before.explosive;
        const auto &edited = *after.explosive;
        copyIfEdited(old.enabled, edited.enabled, value.enabled);
        copyIfEdited(old.radius, edited.radius, value.radius);
        copyIfEdited(old.damage, edited.damage, value.damage);
        copyIfEdited(old.falloff, edited.falloff, value.falloff);
        copyIfEdited(old.impulse, edited.impulse, value.impulse);
        copyIfEdited(old.delay, edited.delay, value.delay);
        copyIfEdited(old.effect, edited.effect, value.effect);
        copyIfEdited(old.sound, edited.sound, value.sound);
        copyIfEdited(old.shake, edited.shake, value.shake);
        target.explosive = value;
    }
    // Light and sound emitter settings (ADR 0050) follow the same rule.
    if (before.light.has_value() != after.light.has_value()) {
        target.light = after.light;
    } else if (before.light && after.light && !(*before.light == *after.light)) {
        auto value = target.light.value_or(*before.light);
        const auto &old = *before.light;
        const auto &edited = *after.light;
        copyIfEdited(old.type, edited.type, value.type);
        copyIfEdited(old.enabled, edited.enabled, value.enabled);
        copyIfEdited(old.color, edited.color, value.color);
        copyIfEdited(old.intensity, edited.intensity, value.intensity);
        copyIfEdited(old.radius, edited.radius, value.radius);
        copyIfEdited(old.sourceRadius, edited.sourceRadius, value.sourceRadius);
        copyIfEdited(old.innerConeDegrees, edited.innerConeDegrees, value.innerConeDegrees);
        copyIfEdited(old.outerConeDegrees, edited.outerConeDegrees, value.outerConeDegrees);
        copyIfEdited(old.castShadows, edited.castShadows, value.castShadows);
        copyIfEdited(old.shadowBias, edited.shadowBias, value.shadowBias);
        copyIfEdited(old.shadowSlopeBias, edited.shadowSlopeBias, value.shadowSlopeBias);
        copyIfEdited(old.atmosphereSun, edited.atmosphereSun, value.atmosphereSun);
        copyIfEdited(old.skySource, edited.skySource, value.skySource);
        copyIfEdited(old.lowerColor, edited.lowerColor, value.lowerColor);
        // Keep each target valid: a cone edit may cross another actor's other cone angle, and a
        // Directional or Sky light caps its intensity.
        value.outerConeDegrees = std::max(value.outerConeDegrees, value.innerConeDegrees);
        if (value.type == scene::LightType::Directional || value.type == scene::LightType::Sky)
            value.intensity = std::min(value.intensity, 16.f);
        target.light = value;
    }
    if (before.audio.has_value() != after.audio.has_value()) {
        target.audio = after.audio;
    } else if (before.audio && after.audio && !(*before.audio == *after.audio)) {
        auto value = target.audio.value_or(*before.audio);
        const auto &old = *before.audio;
        const auto &edited = *after.audio;
        copyIfEdited(old.audioResource, edited.audioResource, value.audioResource);
        copyIfEdited(old.gain, edited.gain, value.gain);
        copyIfEdited(old.loop, edited.loop, value.loop);
        copyIfEdited(old.minimumDistance, edited.minimumDistance, value.minimumDistance);
        copyIfEdited(old.maximumDistance, edited.maximumDistance, value.maximumDistance);
        copyIfEdited(old.bus, edited.bus, value.bus);
        copyIfEdited(old.attenuationCurve, edited.attenuationCurve, value.attenuationCurve);
        copyIfEdited(old.priority, edited.priority, value.priority);
        if (value.maximumDistance <= value.minimumDistance)
            value.maximumDistance = std::min(10000.f, value.minimumDistance + 1);
        target.audio = value;
    }
    // Blueprint instance overrides (only between instances of the same Blueprint).
    if (target.gameObject && before.gameObject && after.gameObject &&
        target.gameObject->blueprintResource == after.gameObject->blueprintResource) {
        const auto weaponBefore =
            before.gameObject->overrides.weapon.value_or(scene::WeaponComponentOverrides{});
        const auto weaponAfter =
            after.gameObject->overrides.weapon.value_or(scene::WeaponComponentOverrides{});
        if (!(weaponBefore == weaponAfter)) {
            auto weapon =
                target.gameObject->overrides.weapon.value_or(scene::WeaponComponentOverrides{});
            copyIfEdited(weaponBefore.damage, weaponAfter.damage, weapon.damage);
            copyIfEdited(weaponBefore.fireInterval, weaponAfter.fireInterval, weapon.fireInterval);
            copyIfEdited(weaponBefore.magazine, weaponAfter.magazine, weapon.magazine);
            copyIfEdited(weaponBefore.reserve, weaponAfter.reserve, weapon.reserve);
            copyIfEdited(weaponBefore.reloadSeconds, weaponAfter.reloadSeconds,
                         weapon.reloadSeconds);
            copyIfEdited(weaponBefore.range, weaponAfter.range, weapon.range);
            if (weapon == scene::WeaponComponentOverrides{})
                target.gameObject->overrides.weapon.reset();
            else
                target.gameObject->overrides.weapon = weapon;
        }
        propagateColliderOverrides(before.gameObject->overrides.collider,
                                   after.gameObject->overrides.collider,
                                   target.gameObject->overrides.collider);
    }
}

} // namespace fps::editor
