#include "gameplay/fps/held-weapon.hpp"

#include "engine/animation/pose-math.hpp"
#include "engine/animation/rotation-frame.hpp"
#include "engine/resources/resource-manager.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fps::gameplay {
namespace {

using Rot = animation::RotationFrame;
constexpr float pi = 3.14159265f;

core::Vec3 vec(const scene::Float3 &value) {
    return {value[0], value[1], value[2]};
}
core::Vec3 add(core::Vec3 a, core::Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
core::Vec3 scaled(core::Vec3 v, float s) {
    return {v.x * s, v.y * s, v.z * s};
}
core::Vec3 normalized(core::Vec3 v) {
    const float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return length > 1e-8f ? scaled(v, 1 / length) : core::Vec3{0, 0, 1};
}

// Rotation part of a joint matrix with any scale removed.
Rot jointRotation(const core::Mat4 &matrix) {
    Rot rotation;
    for (int column = 0; column < 3; ++column)
        rotation.columns[static_cast<std::size_t>(column)] =
            normalized({matrix.at(0, column), matrix.at(1, column), matrix.at(2, column)});
    return rotation;
}

core::Mat4 rotationMatrix(const Rot &rotation) {
    core::Mat4 matrix = core::identity();
    for (int column = 0; column < 3; ++column) {
        matrix.at(0, column) = rotation.columns[static_cast<std::size_t>(column)].x;
        matrix.at(1, column) = rotation.columns[static_cast<std::size_t>(column)].y;
        matrix.at(2, column) = rotation.columns[static_cast<std::size_t>(column)].z;
    }
    return matrix;
}

} // namespace

std::optional<HeldWeaponRig> loadHeldWeaponRig(resources::ResourceManager &resources,
                                               const std::string &characterResource,
                                               const scene::ProjectSettingsAsset &settings,
                                               std::vector<std::string> &diagnostics) {
    HeldWeaponRig rig;
    try {
        if (!characterResource.empty()) {
            const auto text =
                resources.loadText(resources::ResourceKind::Character, characterResource);
            if (!text)
                throw std::runtime_error(text.info.diagnostic.describe());
            rig.character = scene::parseCharacter(text.data->contents);
        }
        const auto weaponPath =
            rig.character.heldWeapon.empty() ? settings.defaultWeapon : rig.character.heldWeapon;
        if (!weaponPath.empty()) {
            const auto text = resources.loadText(resources::ResourceKind::Weapon, weaponPath);
            if (!text)
                throw std::runtime_error(text.info.diagnostic.describe());
            rig.weapon = scene::parseWeaponPresentation(text.data->contents);
        }
    } catch (const std::exception &error) {
        diagnostics.push_back("held weapon assets unavailable: " + std::string(error.what()));
        return std::nullopt;
    }
    const auto body = resources.loadMesh(rig.character.bodyMesh);
    if (!body || body.data->skeleton.empty()) {
        diagnostics.push_back("held weapon body unavailable: " + rig.character.bodyMesh);
        return std::nullopt;
    }
    const auto weapon = resources.loadMesh(rig.weapon.mesh);
    if (!weapon) {
        diagnostics.push_back("held weapon mesh unavailable: " + weapon.info.diagnostic.describe());
        return std::nullopt;
    }
    for (std::size_t axis = 0; axis < 3; ++axis)
        if (!(rig.weapon.size[axis] > 0))
            rig.weapon.size[axis] = axis == 0   ? weapon.data->authoredSize.x
                                    : axis == 1 ? weapon.data->authoredSize.y
                                                : weapon.data->authoredSize.z;
    rig.body = body.data;
    const auto &skeleton = rig.body->skeleton;
    const auto joint =
        std::find_if(skeleton.begin(), skeleton.end(), [&](const resources::SkeletonJoint &item) {
            return item.name == rig.character.weaponSocket;
        });
    if (joint == skeleton.end()) {
        diagnostics.push_back("weapon socket joint '" + rig.character.weaponSocket +
                              "' is not in " + rig.character.bodyMesh);
        return std::nullopt;
    }
    rig.socketJoint = static_cast<std::size_t>(joint - skeleton.begin());
    return rig;
}

HeldWeaponFrame placeHeldWeapon(const HeldWeaponRig &rig, const animation::Pose &pose,
                                const HeldWeaponInput &input, std::uint64_t id) {
    const auto joints = animation::poseJointMatrices(*rig.body, pose);
    const auto &joint = joints.at(rig.socketJoint);
    const Rot bodyRotation = animation::rotationY(input.bodyYaw);
    const core::Vec3 jointMesh{joint.at(0, 3), joint.at(1, 3), joint.at(2, 3)};
    HeldWeaponFrame frame;
    frame.socket = add(input.feet, bodyRotation.apply(jointMesh));

    const auto &character = rig.character;
    const float toRadians = pi / 180;
    // Weapon model +Z is the muzzle. Aim mode points it along the owner's aim like the player's
    // rifle (Ry(yaw + pi) * Rx(-pitch)); Joint mode takes the joint's own orientation.
    Rot orientation =
        character.weaponSocketMode == scene::WeaponSocketMode::Joint
            ? bodyRotation * jointRotation(joint)
            : animation::rotationY(input.aimYaw + pi) * animation::rotationX(-input.aimPitch);
    orientation = orientation *
                  animation::rotationX(character.weaponSocketRotation[0] * toRadians) *
                  animation::rotationY(character.weaponSocketRotation[1] * toRadians) *
                  animation::rotationZ(character.weaponSocketRotation[2] * toRadians);

    // The weapon's grip socket (plus the authored offset) sits on the joint.
    const auto &weapon = rig.weapon;
    const auto offset = vec(character.weaponSocketOffset);
    const core::Vec3 shift = {offset.x - weapon.gripSocket[0], offset.y - weapon.gripSocket[1],
                              offset.z - weapon.gripSocket[2]};
    const auto origin = add(frame.socket, orientation.apply(shift));
    const auto socket = [&](const scene::Float3 &local) {
        return add(origin, orientation.apply(vec(local)));
    };
    frame.muzzle = socket(weapon.muzzleSocket);
    frame.ejection = socket(weapon.ejectionSocket);

    scene::Entity entity;
    entity.id = id;
    entity.name = "Held Weapon";
    entity.meshAsset = weapon.mesh;
    entity.textureAsset = weapon.texture;
    entity.transform = {origin, vec(weapon.size),
                        animation::eulerFromRotation(rotationMatrix(orientation))};
    entity.tint = {1, 1, 1, 1};
    entity.collider.shape = scene::ColliderShape::None;
    entity.collider.collisionEnabled = false;
    entity.collider.queryEnabled = false;
    frame.entity = std::move(entity);
    return frame;
}

void HeldWeaponSet::setRig(std::optional<HeldWeaponRig> rig, std::uint64_t firstEntityId) {
    rig_ = std::move(rig);
    firstEntityId_ = firstEntityId;
    muzzles_.clear();
}

std::vector<scene::Entity> HeldWeaponSet::place(std::span<const HeldWeaponOwner> owners,
                                                const animation::AnimationSystem &animation) {
    std::vector<scene::Entity> entities;
    muzzles_.clear();
    if (!rig_)
        return entities;
    std::uint64_t index = 0;
    for (const auto &owner : owners) {
        const auto id = firstEntityId_ + index++;
        if (!owner.visible)
            continue;
        const auto pose = animation.pose(owner.owner);
        if (!pose || pose->size() != rig_->body->skeleton.size())
            continue;
        auto placed = placeHeldWeapon(*rig_, *pose, owner.input, id);
        muzzles_[owner.owner] = placed.muzzle;
        entities.push_back(std::move(placed.entity));
    }
    return entities;
}

std::optional<core::Vec3> HeldWeaponSet::muzzle(std::uint64_t owner) const {
    const auto found = muzzles_.find(owner);
    if (found == muzzles_.end())
        return std::nullopt;
    return found->second;
}

} // namespace fps::gameplay
