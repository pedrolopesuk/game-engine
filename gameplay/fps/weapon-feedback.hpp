#pragma once

#include "engine/core/camera.hpp"
#include "engine/scene/scene.hpp"
#include "gameplay/fps/combat.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fps::gameplay {

// Hitscan weapon feedback (ADR 0046): tracers, muzzle flash, impact particles, bullet-hole decals,
// camera shake and sound cues, turned from CombatEvents into pooled render entities and audio
// requests. Pure presentation: it never touches simulation state, owns no GPU or audio resources,
// and allocates nothing per frame once its pools are warm. Shared by sandbox and editor Play.

enum class SurfaceKind : std::uint8_t { Concrete, Wood, Metal, Target };

// Physics-material surface ids understood by the feedback layer. 0 = unspecified, in which case
// the entity's name/mesh/texture hint decides (wood/crate, metal/steel/barrel, else concrete).
inline constexpr std::uint32_t surfaceConcrete = 1;
inline constexpr std::uint32_t surfaceWood = 2;
inline constexpr std::uint32_t surfaceMetal = 3;
inline constexpr std::uint32_t surfaceFlesh = 4;

// Damageable targets always read as Target; then an explicit surface id; then the text hint.
SurfaceKind classifySurface(std::uint32_t surfaceId, std::uint32_t target, std::string_view hint);

enum class SoundCue : std::uint8_t {
    Shot,
    DryFire,
    MagOut,
    MagIn,
    Bolt,
    ImpactConcrete,
    ImpactWood,
    ImpactMetal,
    ImpactTarget,
    ShellCasing,
    Count
};

struct SoundRequest {
    SoundCue cue = SoundCue::Shot;
    core::Vec3 position;
    float gain = 1;
    float pitch = 1;
    bool spatial = true;
};

struct FeedbackView {
    core::Camera camera;     // final camera (after recoil) for this frame
    core::Vec3 muzzle;       // world muzzle socket
    WeaponState weapon;      // weapon state after this frame's ticks
    CombatEvents combat;     // events produced by this frame's ticks
    float reloadSeconds = 2; // configured reload time
};

// Camera offsets (radians) and FOV scale to add on top of the presentation camera.
struct CameraShake {
    float pitch = 0;
    float yaw = 0;
    float fovScale = 1;
};

// Stable entity-id range for feedback entities (one id per pool slot, never authored).
inline constexpr std::uint64_t weaponFeedbackBaseId = 0xFFFF'FF00'0001'0000ull;

class WeaponFeedback {
  public:
    static constexpr std::size_t maxTracers = 12;
    static constexpr std::size_t maxFlashes = 2;
    static constexpr std::size_t maxParticles = 96;
    static constexpr std::size_t maxDecals = 64;
    static constexpr float tracerSpeed = 420;   // m/s, slow enough to read over a few frames
    static constexpr float tracerLength = 3.5f; // m
    static constexpr float flashSeconds = .05f;

    explicit WeaponFeedback(std::uint32_t seed = 0x5EED'F00Du);

    // Surface/motion lookup for shots that hit scene entities. Call at Play start.
    void setScene(std::span<const scene::Entity> entities);
    // Advances effects; collects this frame's sounds and camera shake. Non-finite or negative
    // seconds throw std::invalid_argument; zero seconds (paused) keeps everything frozen.
    void advance(const FeedbackView &view, float seconds);
    void reset();

    // Pooled renderable entities for this frame; storage is reused between frames.
    const std::vector<scene::Entity> &entities() const;
    std::span<const SoundRequest> sounds() const;
    CameraShake shake() const;
    // Seconds the crosshair hit marker should stay visible (0 when no recent target hit).
    float hitMarkerSeconds() const;

    std::size_t activeTracers() const;
    std::size_t activeFlashes() const;
    std::size_t activeParticles() const;
    std::size_t activeDecals() const;
    // Tracer head/tail (world) for tests: index into the active list in spawn order.
    core::Vec3 tracerHead(std::size_t index) const;

  private:
    struct Tracer {
        core::Vec3 start, end, direction;
        float distance = 0;
        float age = 0;
    };
    struct Flash {
        core::Vec3 position, forward;
        float roll = 0, scale = 1, age = 0;
    };
    struct Particle {
        core::Vec3 position, velocity, size;
        std::array<float, 4> tint{1, 1, 1, 1};
        float age = 0, lifetime = 0, gravity = 9.81f;
        bool grows = false;
    };
    struct Decal {
        core::Vec3 position, normal;
        float size = .05f, roll = 0;
    };
    struct SurfaceInfo {
        SurfaceKind kind = SurfaceKind::Concrete;
        bool movable = false;
    };
    struct Pending {
        SoundRequest request;
        float delay = 0;
    };

    float random01();
    float random(float low, float high);
    void spawnImpact(const CombatEvents::Shot &shot, SurfaceKind kind, bool movable);
    void emitParticle(const Particle &particle);
    void build();

    std::uint32_t state;
    std::unordered_map<std::uint64_t, SurfaceInfo> surfaces;
    std::vector<Tracer> tracers;
    std::vector<Flash> flashes;
    std::vector<Particle> particles;
    std::vector<Decal> decals; // ring buffer, capacity maxDecals
    std::size_t nextDecal = 0;
    std::size_t nextParticle = 0;
    std::vector<Pending> pending;
    std::vector<SoundRequest> frameSounds;
    std::vector<scene::Entity> output;
    float shakeEnergy = 0;
    float shakeTime = 0;
    float fovPunch = 0;
    float hitMarker = 0;
    float reloadProgress = -1;
    std::array<bool, 3> reloadCues{};
    std::uint32_t shotCounter = 0;
};

} // namespace fps::gameplay
