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
    bool rendering = false;    // every actor is a plain (non-Blueprint) actor
    bool collision = false;    // every actor owns an editable scene collider (plain actors)
    bool gameObject = false;   // every actor is an instance of the same Blueprint
    bool destructible = false; // every actor can carry destruction settings (ADR 0047)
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
    bool surfaceId = false;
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

// Destructible fields whose values differ (ADR 0047). `present` differs when only some actors
// carry their own settings.
struct DestructibleMixed {
    bool present = false;
    bool enabled = false;
    bool material = false;
    bool health = false;
    bool fragmentCount = false;
    bool impulseThreshold = false;
    bool debrisLifetime = false;
    bool debrisFade = false;
    bool debrisCollision = false;
    bool massScale = false;
    bool breakImpulse = false;
    bool spread = false;
    bool splinter = false;
    bool fractures = false;
};

struct EntityMixed {
    std::array<bool, 3> position{};
    std::array<bool, 3> rotation{};
    std::array<bool, 3> scale{};
    bool meshAsset = false;
    bool tint = false;
    bool target = false;
    bool solidInEditor = false;
    ColliderMixed collider;
    WeaponMixed weapon;
    DestructibleMixed destructible;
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
    collider.surfaceId =
        mixedValue(entities, [](const scene::Entity &e) { return e.collider.surfaceId; });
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
    destructible.material = field(&Destructible::material);
    destructible.health = field(&Destructible::health);
    destructible.fragmentCount = field(&Destructible::fragmentCount);
    destructible.impulseThreshold = field(&Destructible::impulseThreshold);
    destructible.debrisLifetime = field(&Destructible::debrisLifetime);
    destructible.debrisFade = field(&Destructible::debrisFade);
    destructible.debrisCollision = field(&Destructible::debrisCollision);
    destructible.massScale = field(&Destructible::massScale);
    destructible.breakImpulse = field(&Destructible::breakImpulse);
    destructible.spread = field(&Destructible::spread);
    destructible.splinter = field(&Destructible::splinter);
    destructible.fractures = field(&Destructible::fractures);
    return mixed;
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
    copyIfEdited(from.surfaceId, to.surfaceId, collider.surfaceId);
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
        copyIfEdited(old.material, edited.material, value.material);
        copyIfEdited(old.health, edited.health, value.health);
        copyIfEdited(old.fragmentCount, edited.fragmentCount, value.fragmentCount);
        copyIfEdited(old.impulseThreshold, edited.impulseThreshold, value.impulseThreshold);
        copyIfEdited(old.debrisLifetime, edited.debrisLifetime, value.debrisLifetime);
        copyIfEdited(old.debrisFade, edited.debrisFade, value.debrisFade);
        copyIfEdited(old.debrisCollision, edited.debrisCollision, value.debrisCollision);
        copyIfEdited(old.massScale, edited.massScale, value.massScale);
        copyIfEdited(old.breakImpulse, edited.breakImpulse, value.breakImpulse);
        copyIfEdited(old.spread, edited.spread, value.spread);
        copyIfEdited(old.splinter, edited.splinter, value.splinter);
        copyIfEdited(old.fractures, edited.fractures, value.fractures);
        target.destructible = value;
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
    }
}

} // namespace fps::editor
