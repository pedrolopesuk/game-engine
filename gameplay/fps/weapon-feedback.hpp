#pragma once

#include "engine/audio/sound-cues.hpp"
#include "engine/core/camera.hpp"
#include "engine/gameplay/gameplay-content.hpp"
#include "engine/scene/scene.hpp"
#include "engine/vfx/effects.hpp"
#include "gameplay/fps/combat.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace fps::gameplay {

// Hitscan weapon feedback (ADR 0046, data-driven since ADR 0048). Turns CombatEvents into Effect
// asset spawns (muzzle flash, tracer every N shots, casing), surface responses resolved purely
// from each hit's Physical Material (impact effect, bullet-hole decal effect, impact cue), weapon
// sound cues, camera shake and the hit marker. Every look and sound comes from the weapon's
// component and the project's assets; nothing is guessed from entity names. Shared by the
// sandbox and editor Play.

struct FeedbackView {
    core::Camera camera; // final camera (after recoil) for this frame
    core::Vec3 muzzle;   // world muzzle socket
    // World ejection port (Weapon asset socket); casings spawn here, at the muzzle when unset.
    std::optional<core::Vec3> ejection;
    WeaponState weapon;              // weapon state after this frame's ticks
    CombatEvents combat;             // events produced by this frame's ticks
    float reloadSeconds = 2;         // configured reload time
    std::span<const WeaponCue> cues; // equip/holster/throw/impact audio requested this advance
};

// Camera offsets (radians) and FOV scale to add on top of the presentation camera.
struct CameraShake {
    float pitch = 0;
    float yaw = 0;
    float fovScale = 1;
};

class WeaponFeedback {
  public:
    // Reload sound marks as fractions of the reload; they follow the left-hand path of the
    // procedural reload in CharacterPresentation (mag out, mag in, bolt).
    static constexpr std::array<float, 3> reloadMarks{.18f, .62f, .86f};

    explicit WeaponFeedback(std::shared_ptr<const GameplayContent> content = nullptr,
                            std::uint32_t seed = 0x5EED'F00Du);

    // Binds the weapon's effect and sound references to content handles.
    void setWeapon(const scene::WeaponComponent &weapon);
    // Motion lookup (decals only on static, unbreakable surfaces). Call at Play start.
    void setScene(std::span<const scene::Entity> entities);
    // Advances effects; collects this frame's sounds and camera shake. Non-finite or negative
    // seconds throw std::invalid_argument; zero seconds (paused) keeps everything frozen.
    void advance(const FeedbackView &view, float seconds);
    // Shots fired by someone else (match bots; ADR 0065): the weapon's tracer, muzzle flash and
    // fire sound at the shooter, without touching the local weapon state, shake or hit marker.
    struct RemoteShot {
        core::Vec3 origin;
        core::Vec3 end;
        core::Vec3 direction{0, 0, -1};
    };
    // Returns how many effects and sounds were started.
    int playRemoteShots(const scene::WeaponComponent &weapon, std::span<const RemoteShot> shots);
    // Plays another system's effect (destruction dust, explosions) through the same pools.
    void spawn(const vfx::EffectSpawn &request);
    // Adds explosion shake for a viewer at the last camera position (linear falloff).
    void addShake(core::Vec3 center, float energy, float radius);
    void reset();

    // Pooled renderable entities for this frame; storage is reused between frames.
    const std::vector<scene::Entity> &entities();
    std::span<const audio::SoundRequest> sounds() const;
    CameraShake shake() const;
    // Seconds the crosshair hit marker should stay visible (0 when no recent target hit).
    float hitMarkerSeconds() const;

    vfx::EffectSystem &effects() {
        return system;
    }
    const vfx::EffectSystem &effects() const {
        return system;
    }
    std::size_t activeTracers() const {
        return system.activeTracers();
    }
    std::size_t activeFlashes() const {
        return system.activeFlashes();
    }
    std::size_t activeParticles() const {
        return system.activeParticles();
    }
    std::size_t activeDecals() const {
        return system.activeDecals();
    }
    core::Vec3 tracerHead(std::size_t index) const {
        return system.tracerHead(index);
    }

  private:
    struct Binding {
        std::uint32_t muzzle = 0, tracer = 0, casing = 0;
        std::uint32_t fire = 0, dryFire = 0;
        std::array<std::uint32_t, 3> reload{};
        int tracerEvery = 1;
        float shake = .55f, fovKick = .008f;
    };

    std::shared_ptr<const GameplayContent> content;
    vfx::EffectSystem system;
    Binding binding;
    std::unordered_map<std::uint64_t, bool> movable;
    core::Vec3 listener;
    float shakeEnergy = 0;
    float shakeTime = 0;
    float fovPunch = 0;
    float hitMarker = 0;
    float reloadProgress = -1;
    std::array<bool, 3> reloadCues{};
    std::uint32_t shotCounter = 0;
};

} // namespace fps::gameplay
