#pragma once

#include "engine/animation/animation-system.hpp"
#include "engine/core/camera.hpp"
#include "engine/resources/mesh.hpp"
#include "engine/scene/gameplay-assets.hpp"
#include "engine/scene/scene.hpp"
#include "gameplay/fps/combat.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace fps::resources {
class ResourceManager;
}

namespace fps::gameplay {

// Presentation of the player's body and rifle (ADR 0044). Pure simulation consumers stay in
// Player/Combat; this layer only turns their state into a posed mannequin, an attached rifle and
// the camera kick; shot effects live in WeaponFeedback (ADR 0046). Shared by editor Play and the
// sandbox so both look identical.

// Locomotion clip weights for a horizontal speed (m/s): idle, walk, jog, sprint, in that order.
// Adjacent clips cross-blend linearly; weights always sum to one. The reference speeds come from
// the Character asset (defaults = the shipped mannequin).
struct LocomotionWeights {
    float idle = 1;
    float walk = 0;
    float jog = 0;
    float sprint = 0;
};
LocomotionWeights locomotionWeights(float horizontalSpeed, float walkSpeed = 1.6f,
                                    float jogSpeed = 4, float sprintSpeed = 7.5f);

// Upper-body action chosen from weapon state: reload wins over fire, fire over aim.
enum class UpperBodyAction : std::uint8_t { Aim, Fire, Reload };
UpperBodyAction upperBodyAction(const WeaponState &weapon, float fireRecentSeconds,
                                float fireHoldSeconds = .18f);

// Reload clip playback rate that makes the authored clip span the weapon's reload time.
float reloadPlaybackRate(float clipSeconds, float reloadSeconds);

// Euler angles (radians, applied X then Y then Z like core::modelMatrix) for a view that looks
// along yaw/pitch with an extra roll. Used to orient the rifle with the aim.
core::Vec3 aimEuler(float yaw, float pitch, float roll = 0);
// World-space unit forward for a yaw/pitch view (engine convention: yaw 0 looks down -Z).
core::Vec3 aimForward(float yaw, float pitch);

// Euler angles (X then Y then Z, matching core::modelMatrix) of a column-major rotation matrix.
core::Vec3 eulerFromRotation(const core::Mat4 &rotation);

// Analytic two-bone IK: elbow position for a chain rooted at `shoulder` with segment lengths
// `upper` and `lower` reaching toward `target`, bending toward `pole`. The reach is clamped to
// the chain's range; `reached` receives the wrist position actually attainable.
core::Vec3 solveTwoBoneElbow(core::Vec3 shoulder, core::Vec3 target, core::Vec3 pole, float upper,
                             float lower, core::Vec3 &reached);

// "24 / 96" readout, "RELOADING" while reloading, "EMPTY" with no ammo left anywhere.
std::string ammoText(const WeaponState &weapon);

// Everything the presentation needs, from the project's Character (.fpschar) and Weapon
// (.fpsweapon) assets (ADR 0052). Default-constructed assets equal the shipped
// mannequin.fpschar / m4.fpsweapon values.
struct CharacterAssets {
    std::shared_ptr<const resources::Mesh> body; // skinned body mesh named by `character`
    scene::CharacterAsset character;
    scene::WeaponPresentationAsset weapon;
};

struct CharacterView {
    core::Camera camera; // player camera (eye) from Player::advance
    core::Vec3 feet;     // character feet
    core::Vec3 velocity; // character velocity
    bool grounded = true;
    WeaponState weapon;      // after this frame's ticks
    CombatEvents combat;     // events produced by this frame's ticks
    float reloadSeconds = 2; // configured reload time
    bool firstPerson = true; // owner view: head hidden, camera inside the head
};

struct CharacterFrame {
    std::vector<resources::MeshVertex> bodyVertices; // deformed body (mesh space)
    scene::Entity body;                              // posed body entity (scale 1, skinned)
    scene::Entity rifle;                             // rifle entity attached to the right hand
    core::Camera camera;                             // camera with recoil/sway applied
    core::Vec3 muzzle;                               // world muzzle position
    core::Vec3 ejection;                             // world ejection port (shell casings)
    core::Vec3 rightGrip;                            // world pistol-grip socket (right palm)
    core::Vec3 leftGrip;                             // world left-hand target this frame
    UpperBodyAction action = UpperBodyAction::Aim;
};

// Stable entity ids reserved for presentation (far above authored scene ids).
inline constexpr std::uint64_t characterBodyId = 0xFFFF'FF00'0000'0001ull;
inline constexpr std::uint64_t characterRifleId = 0xFFFF'FF00'0000'0002ull;

class CharacterPresentation {
  public:
    explicit CharacterPresentation(CharacterAssets assets);
    ~CharacterPresentation();
    CharacterPresentation(const CharacterPresentation &) = delete;
    CharacterPresentation &operator=(const CharacterPresentation &) = delete;
    CharacterFrame advance(const CharacterView &view, float deltaSeconds);
    void reset();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// Loads the Character and Weapon assets the project settings name (empty = the engine defaults,
// equal to the shipped assets) and their meshes. A named asset that fails to parse is reported in
// `diagnostics` and replaced by the defaults; missing meshes return nullopt so callers fall back
// to the bodiless view.
std::optional<CharacterAssets> loadPlayerCharacter(resources::ResourceManager &resources,
                                                   const scene::ProjectSettingsAsset &settings,
                                                   std::vector<std::string> &diagnostics);

// Renderable entities for a frame (body, rifle) appended after the scene's own.
void appendCharacterEntities(std::vector<scene::Entity> &entities, const CharacterFrame &frame);

} // namespace fps::gameplay
