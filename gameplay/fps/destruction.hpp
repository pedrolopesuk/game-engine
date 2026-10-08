#pragma once

#include "engine/core/camera.hpp"
#include "engine/physics/world.hpp"
#include "engine/scene/scene.hpp"
#include "gameplay/fps/combat.hpp"
#include "gameplay/fps/sound-cues.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace fps::gameplay {

// Chaos-style runtime destruction (ADR 0047). Entities with an enabled DestructibleComponent take
// hitscan/radial damage and contact impulses; when health reaches zero (or one impact exceeds the
// impulse threshold) the body is removed from the physics world and replaced by pooled Dynamic
// fragment bodies that fill the original box, fly apart, fade and expire. Purely a runtime layer:
// the authored scene is never touched, so Stop/Return restores every object.

// One piece of a fractured box, in the source entity's local (unrotated) frame: `center` is the
// offset from the source centre in metres, `size` the full extents. The pieces tile the box.
struct FragmentBox {
    core::Vec3 center;
    core::Vec3 size;
};

// Deterministic plane slicing: repeatedly cuts the largest piece across an axis chosen by size, so
// the result is `count` (clamped to 2..64) convex boxes whose volumes sum to the source volume.
// `splinter` 0..1 discourages cuts along the longest axis, producing long splinters/planks.
std::vector<FragmentBox> fractureBox(core::Vec3 size, int count, float splinter,
                                     std::uint32_t seed);

// Piece density (kg/m^3) for a material before the component's mass scale.
float destructibleDensity(scene::DestructibleMaterial material);

struct BreakEvent {
    std::uint64_t entity = 0;
    scene::DestructibleMaterial material = scene::DestructibleMaterial::Wood;
    core::Vec3 position;
    int fragments = 0;
    bool fractured = true; // false: a non-fracturing (Metal) object took a dent/spark burst
};

// Stable render/physics id ranges for runtime debris (never authored).
inline constexpr std::uint64_t destructionFragmentBaseId = 0xFFFF'FF00'0002'0000ull;
inline constexpr std::uint64_t destructionParticleBaseId = 0xFFFF'FF00'0003'0000ull;

class Destruction {
  public:
    static constexpr std::size_t maxFragments = 256;
    static constexpr std::size_t maxParticles = 192;
    // Impacts during the first moments of play are props settling, not hits.
    static constexpr float impactGraceSeconds = .5f;

    // Snapshots every world-space entity with an enabled DestructibleComponent.
    explicit Destruction(std::span<const scene::Entity> entities,
                         std::uint32_t seed = 0xD357'0001u);

    // Opts each destructible body into contact impact reporting. Call once after building `world`.
    void attach(physics::World &world);
    bool empty() const;

    // Damage is ignored for unknown or already broken entities; returns true when it landed.
    bool applyDamage(std::uint64_t entity, float damage, core::Vec3 point, core::Vec3 direction);
    // Every hit shot of `events` deals `damagePerHit` to the destructible it hit.
    int applyShots(const CombatEvents &combat, float damagePerHit);
    // Linear falloff from full damage at `center` to zero at `radius` (explosions).
    int applyRadialDamage(core::Vec3 center, float radius, float damage);

    // One fixed simulation tick: impulse breaks, pending fractures, debris aging/expiry and
    // particles. Non-finite or negative seconds throw std::invalid_argument.
    void step(physics::World &world, float seconds);

    // Entities replaced by fragments so far, in break order (hide these from the render scene).
    const std::vector<std::uint64_t> &broken() const;
    // Break/dent events and sound requests since the last take.
    std::vector<BreakEvent> takeBreaks();
    std::vector<SoundRequest> takeSounds();
    // Render entities for live fragments (posed from physics, shrinking while they fade) and
    // particles; storage is reused between calls.
    const std::vector<scene::Entity> &entities(const physics::World &world);

    // Remaining health, or a negative value for unknown entities. Broken entities report 0.
    float health(std::uint64_t entity) const;
    std::size_t liveFragments() const;
    std::size_t activeParticles() const;
    // Fragment ids alive now, oldest first (tests).
    std::vector<std::uint64_t> fragmentIds() const;

  private:
    struct Source {
        scene::Entity entity;
        scene::DestructibleComponent settings;
        float health = 0;
        bool broken = false;
        bool pending = false;
        core::Vec3 hitPoint;
        core::Vec3 hitDirection;
        bool hasHit = false;
    };
    struct Fragment {
        scene::Entity entity;
        float age = 0;
        float lifetime = 1;
        float fade = 0;
    };
    struct Particle {
        core::Vec3 position, velocity, size;
        std::array<float, 4> tint{1, 1, 1, 1};
        float age = 0, lifetime = 0, gravity = 9.81f;
        bool grows = false;
    };

    float random01();
    float random(float low, float high);
    void fracture(physics::World &world, Source &source);
    void dent(Source &source);
    void burst(const Source &source, core::Vec3 center, core::Vec3 size);
    void emit(const Particle &particle);
    void expireOldest(physics::World &world);

    std::uint32_t state;
    float elapsed = 0;
    std::vector<Source> sources;
    std::unordered_map<std::uint64_t, std::size_t> index;
    std::vector<Fragment> fragments; // oldest first
    std::vector<Particle> particles;
    std::size_t nextParticle = 0;
    std::uint64_t nextFragment = 0;
    std::vector<std::uint64_t> brokenIds;
    std::vector<BreakEvent> events;
    std::vector<SoundRequest> sounds;
    std::vector<scene::Entity> output;
};

} // namespace fps::gameplay
