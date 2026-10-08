#pragma once

#include "engine/animation/animation-system.hpp"
#include "engine/core/camera.hpp"
#include "engine/resources/mesh.hpp"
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
// short-lived shot effects. Shared by editor Play and the sandbox so both look identical.

// Locomotion clip weights for a horizontal speed (m/s): idle, walk, jog, sprint, in that order.
// Adjacent clips cross-blend linearly; weights always sum to one.
struct LocomotionWeights {
    float idle = 1;
    float walk = 0;
    float jog = 0;
    float sprint = 0;
};
LocomotionWeights locomotionWeights(float horizontalSpeed);

// Upper-body action chosen from weapon state: reload wins over fire, fire over aim.
enum class UpperBodyAction : std::uint8_t { Aim, Fire, Reload };
UpperBodyAction upperBodyAction(const WeaponState &weapon, float fireRecentSeconds);

// Reload clip playback rate that makes the authored clip span the weapon's reload time.
float reloadPlaybackRate(float clipSeconds, float reloadSeconds);

// Euler angles (radians, applied X then Y then Z like core::modelMatrix) for a view that looks
// along yaw/pitch with an extra roll. Used to orient the rifle with the aim.
core::Vec3 aimEuler(float yaw, float pitch, float roll = 0);
// World-space unit forward for a yaw/pitch view (engine convention: yaw 0 looks down -Z).
core::Vec3 aimForward(float yaw, float pitch);

// "24 / 96" readout, "RELOADING" while reloading, "EMPTY" with no ammo left anywhere.
std::string ammoText(const WeaponState &weapon);

struct CharacterAssets {
    std::shared_ptr<const resources::Mesh> body; // skinned mannequin (third-party/quaternius-ual)
    std::string bodyAsset;                       // project-relative path of the body mesh
    std::string rifleAsset;                      // project-relative static rifle mesh
    std::string rifleTexture;                    // project-relative rifle texture (may be empty)
    core::Vec3 rifleSize{.155f, .334f, .46f};    // authored rifle extents (metres)
    bool rifleFacesPositiveZ = true;             // Kenney models point their barrel down +Z
    std::string bodyTexture;                     // plain material texture for the untextured body
    std::array<float, 4> bodyTint{.78f, .76f, .74f, 1}; // neutral mannequin grey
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
    std::vector<scene::Entity> effects;              // muzzle flash, tracers, impacts
    core::Camera camera;                             // camera with recoil/sway applied
    core::Vec3 muzzle;                               // world muzzle position
    UpperBodyAction action = UpperBodyAction::Aim;
};

// Stable entity ids reserved for presentation (far above authored scene ids).
inline constexpr std::uint64_t characterBodyId = 0xFFFF'FF00'0000'0001ull;
inline constexpr std::uint64_t characterRifleId = 0xFFFF'FF00'0000'0002ull;
inline constexpr std::uint64_t characterEffectBaseId = 0xFFFF'FF00'0000'0100ull;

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

// Bundled CC0 character: Quaternius mannequin + Kenney blaster (LICENSES.md). Returns nullopt and
// fills diagnostic when a project does not ship them, so callers fall back to the bodiless view.
std::optional<CharacterAssets> loadDefaultCharacter(resources::ResourceManager &resources,
                                                    std::string &diagnostic);

// Renderable entities for a frame (body, rifle, effects) appended after the scene's own.
void appendCharacterEntities(std::vector<scene::Entity> &entities, const CharacterFrame &frame);

} // namespace fps::gameplay
