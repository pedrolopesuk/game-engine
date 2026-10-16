#pragma once

#include "engine/animation/animation-system.hpp"
#include "engine/core/camera.hpp"
#include "engine/resources/mesh.hpp"
#include "engine/scene/gameplay-assets.hpp"
#include "engine/scene/scene.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fps::resources {
class ResourceManager;
}

namespace fps::gameplay {

// A weapon held by a non-player body such as a bot (ADR 0067). The Character asset (.fpschar v2)
// names the skeleton joint ("socket") the weapon is attached to and the weapon presentation asset
// (.fpsweapon) it holds; the weapon's own grip socket sits on that joint, like an Unreal weapon
// socket. Everything is data: no joint name, offset or weapon path lives in C++.
struct HeldWeaponRig {
    std::shared_ptr<const resources::Mesh> body; // the character's skinned mesh
    scene::CharacterAsset character;
    scene::WeaponPresentationAsset weapon;
    std::size_t socketJoint = 0; // index of character.weaponSocket in body->skeleton
};

// Yaw (radians, a Pawn's convention: forward = -sin, -cos) to the rotation applied to the
// character mesh, whose rest forward is +Z.
inline constexpr float heldBodyYawOffset = 3.14159265f;

// Where the owner stands and aims this frame. `bodyYaw` is the mesh rotation about Y;
// `aimYaw`/`aimPitch` the direction the weapon points in Aim mode (Pawn convention, pitch up > 0).
struct HeldWeaponInput {
    core::Vec3 feet{};
    float bodyYaw = 0;
    float aimYaw = 0;
    float aimPitch = 0;
};

struct HeldWeaponFrame {
    scene::Entity entity;  // the weapon, ready to render
    core::Vec3 socket{};   // world position of the socket joint
    core::Vec3 muzzle{};   // world muzzle (tracers, flash)
    core::Vec3 ejection{}; // world ejection port
};

// Loads the Character asset a Blueprint names (`characterResource`) and the weapon it holds
// (`held-weapon`, else the project's default weapon, else the engine default). Missing assets,
// meshes or an unknown socket joint are reported in `diagnostics` and give nullopt (bots then
// play without a visible weapon).
std::optional<HeldWeaponRig> loadHeldWeaponRig(resources::ResourceManager &resources,
                                               const std::string &characterResource,
                                               const scene::ProjectSettingsAsset &settings,
                                               std::vector<std::string> &diagnostics);

// Pure placement: the weapon entity and its sockets for a body in `pose` (mesh joint order).
// `id` becomes the entity id; the entity name is "Held Weapon".
HeldWeaponFrame placeHeldWeapon(const HeldWeaponRig &rig, const animation::Pose &pose,
                                const HeldWeaponInput &input, std::uint64_t id);

// One body that may hold a weapon this frame (`owner` is its animated entity id).
struct HeldWeaponOwner {
    std::uint64_t owner = 0;
    HeldWeaponInput input;
    bool visible = true; // false while defeated: no weapon entity, no muzzle
};

// The weapons of every body that shares one rig (the match bots). Place after the animation system
// advanced so the weapon follows this frame's pose; read muzzle() for the next shots' origin.
class HeldWeaponSet {
  public:
    // An empty set (no rig) places nothing.
    void setRig(std::optional<HeldWeaponRig> rig, std::uint64_t firstEntityId);
    bool active() const noexcept {
        return rig_.has_value();
    }
    const HeldWeaponRig *rig() const noexcept {
        return rig_ ? &*rig_ : nullptr;
    }
    std::vector<scene::Entity> place(std::span<const HeldWeaponOwner> owners,
                                     const animation::AnimationSystem &animation);
    // World muzzle of an owner's weapon from the latest place(), if it holds one.
    std::optional<core::Vec3> muzzle(std::uint64_t owner) const;

  private:
    std::optional<HeldWeaponRig> rig_;
    std::uint64_t firstEntityId_ = 0;
    std::map<std::uint64_t, core::Vec3> muzzles_;
};

} // namespace fps::gameplay
