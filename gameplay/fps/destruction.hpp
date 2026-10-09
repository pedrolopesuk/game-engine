#pragma once

#include "engine/core/camera.hpp"
#include "engine/physics/world.hpp"
#include "engine/scene/scene.hpp"
#include "gameplay/fps/combat.hpp"
#include "gameplay/fps/effect-spawn.hpp"
#include "gameplay/fps/gameplay-content.hpp"
#include "gameplay/fps/sound-cues.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace fps::gameplay {

// Data-driven, Battlefield-style runtime destruction (ADR 0047, reworked by ADR 0048).
//
// Every entity with an enabled DestructibleComponent references a Destruction Preset asset; its
// collider's Physical Material scales incoming damage per DamageType. Presets choose a mode:
//  - Fracture: Intact -> Damaged (tint/mesh swap + effect at a health threshold) -> Destroyed,
//    where the body is replaced by pooled Dynamic fragments.
//  - Dent: never breaks; reaching zero health plays the dent effect and restores health.
//  - Cells: the box is a grid of cells. Hits and explosions remove cells locally (holes). A
//    connectivity flood fill from anchored (ground) cells finds unsupported islands, which
//    collapse into falling pieces after the preset's delay (structural integrity).
// Static destructibles resting on a destroyed one lose their support and fall. Entities with an
// enabled ExplosiveComponent detonate when destroyed: radial Explosive damage with falloff (chain
// reactions), impulses on Dynamic bodies, an effect, a sound and camera shake. Live debris is
// capped by the project's debris budget. Purely a runtime layer: authored data never changes.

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

enum class DestructionStage : std::uint8_t { Intact, Damaged, Destroyed };

struct DestructionEvent {
    enum class Kind : std::uint8_t {
        Damaged,      // entered the Damaged stage
        Destroyed,    // fractured (or every cell removed)
        Dented,       // Dent mode reached zero health
        CellsRemoved, // local destruction removed `cells` cells
        Collapsed,    // structural collapse (`cells` cells, or a whole unsupported object)
        Exploded      // an explosive detonated
    };
    std::uint64_t entity = 0;
    Kind kind = Kind::Destroyed;
    core::Vec3 position;
    int fragments = 0;
    int cells = 0;
};

constexpr const char *destructionEventName(DestructionEvent::Kind kind) {
    switch (kind) {
    case DestructionEvent::Kind::Damaged:
        return "damaged";
    case DestructionEvent::Kind::Destroyed:
        return "destroyed";
    case DestructionEvent::Kind::Dented:
        return "dented";
    case DestructionEvent::Kind::CellsRemoved:
        return "cells-removed";
    case DestructionEvent::Kind::Collapsed:
        return "collapsed";
    case DestructionEvent::Kind::Exploded:
        return "exploded";
    }
    return "unknown";
}

struct ExplosionEvent {
    std::uint64_t entity = 0;
    core::Vec3 position;
    float radius = 0;
    float shake = 0;
};

// Stable render/physics id ranges for runtime bodies and copies (never authored).
inline constexpr std::uint64_t destructionFragmentBaseId = 0xFFFF'FF00'0002'0000ull;
inline constexpr std::uint64_t destructionCellBaseId = 0xFFFF'FF00'0003'0000ull;
inline constexpr std::uint64_t destructionIdEnd = 0xFFFF'FF00'0004'0000ull;
// True for runtime destruction bodies (fragments and cell runs): never decal targets.
constexpr bool isDestructionBody(std::uint64_t id) {
    return id >= destructionFragmentBaseId && id < destructionIdEnd;
}

class Destruction {
  public:
    // Impacts during the first moments of play are props settling, not hits.
    static constexpr float impactGraceSeconds = .5f;

    // Snapshots every world-space entity with an enabled DestructibleComponent whose preset is
    // present in `content`, plus static colliders for object support checks.
    Destruction(std::span<const scene::Entity> entities,
                std::shared_ptr<const GameplayContent> content, std::uint32_t seed = 0xD357'0001u);

    // Opts bodies into contact impact reporting. Call once after building `world`.
    void attach(physics::World &world);
    bool empty() const;

    // Damage after the target's Physical Material multiplier for `type`. Ignored for unknown,
    // destroyed or immune targets; returns true when it landed. `entity` may also be a cell body.
    bool applyDamage(std::uint64_t entity, float amount, scene::DamageType type, core::Vec3 point,
                     core::Vec3 direction);
    // Every hit shot of `combat` deals `damagePerHit` of `type` to the destructible it hit.
    int applyShots(const CombatEvents &combat, float damagePerHit, scene::DamageType type);
    // (1 - distance/radius)^falloff of `damage`, measured to each box's (or cell's) surface.
    int applyRadialDamage(core::Vec3 center, float radius, float damage,
                          scene::DamageType type = scene::DamageType::Explosive, float falloff = 1);

    // One fixed simulation tick: impulse breaks, explosions, fractures, cell bodies, structural
    // collapse and debris expiry. Non-finite or negative seconds throw std::invalid_argument.
    void step(physics::World &world, float seconds);

    // Entities whose authored render/body the runtime replaced (damaged copies, cell grids,
    // destroyed and collapsed objects); hide these from the presentation scene.
    const std::vector<std::uint64_t> &hidden() const;
    // Entities fully destroyed so far, in order.
    const std::vector<std::uint64_t> &broken() const;
    std::vector<DestructionEvent> takeEvents();
    std::vector<SoundRequest> takeSounds();
    std::vector<EffectSpawn> takeEffects();
    std::vector<ExplosionEvent> takeExplosions();
    // Render entities for damaged copies, cell runs and fragments (posed from physics, shrinking
    // while they fade); storage is reused between calls.
    const std::vector<scene::Entity> &entities(const physics::World &world);

    // Remaining health (cells: sum of live cell health), or a negative value for unknown ids.
    float health(std::uint64_t entity) const;
    std::optional<DestructionStage> stage(std::uint64_t entity) const;
    std::size_t liveFragments() const;
    std::vector<std::uint64_t> fragmentIds() const;
    // Cell grid queries (0 for non-cell destructibles).
    std::size_t cellCount(std::uint64_t entity) const;
    std::size_t aliveCells(std::uint64_t entity) const;
    std::size_t pendingCollapse(std::uint64_t entity) const;
    std::optional<bool> cellAlive(std::uint64_t entity, int x, int y, int z) const;
    std::array<int, 3> cellGrid(std::uint64_t entity) const;

  private:
    struct Source {
        scene::Entity entity;
        const scene::DestructionPresetAsset *preset = nullptr;
        GameplayContent::PresetLinks links;
        const scene::PhysicalMaterialAsset *material = nullptr;
        std::uint32_t breakSound = 0;
        float maxHealth = 0;
        float health = 0;
        DestructionStage stage = DestructionStage::Intact;
        bool pending = false;   // fracture on the next step
        bool collapsed = false; // fell as one piece after losing support
        bool hidden = false;
        core::Vec3 hitPoint;
        core::Vec3 hitDirection;
        bool hasHit = false;
        // Cells mode
        bool cells = false;
        bool anchored = true;
        std::array<int, 3> grid{1, 1, 1};
        core::Vec3 cellSize;
        float cellMaxHealth = 0;
        std::vector<float> cellHealth;
        std::vector<std::uint8_t> cellAlive;
        std::vector<float> collapseTimer; // < 0 = supported
        std::vector<std::uint64_t> cellBodies;
        bool cellsActive = false;
        bool cellsDirty = false;
        // Explosive
        std::optional<scene::ExplosiveComponent> explosive;
        float explodeTimer = -1;
        bool exploded = false;
    };
    struct Fragment {
        scene::Entity entity;
        float age = 0;
        float lifetime = 1;
        float fade = 0;
        scene::DebrisPersistence persistence = scene::DebrisPersistence::Fade;
    };
    struct StaticBox {
        std::uint64_t entity = 0;
        core::Vec3 min, max;
    };

    float random01();
    float random(float low, float high);
    Source *find(std::uint64_t entity);
    const Source *find(std::uint64_t entity) const;
    float multiplier(const Source &source, scene::DamageType type) const;
    void enterDamaged(Source &source, core::Vec3 point);
    void destroy(Source &source);
    void dent(Source &source);
    void fracture(physics::World &world, Source &source);
    void collapseObject(physics::World &world, Source &source);
    void checkObjectSupport(physics::World &world, const Source &removed);
    int damageCells(Source &source, core::Vec3 localPoint, float radius, float amount, bool radial,
                    float falloff);
    void removeCell(Source &source, std::size_t cell, bool collapse);
    void updateStructure(Source &source);
    void rebuildCells(physics::World &world, Source &source);
    void spawnCellPiece(physics::World &world, Source &source, std::size_t cell);
    void detonate(physics::World &world, Source &source);
    void addFragment(physics::World &world, scene::Entity entity, const Source &source,
                     core::Vec3 velocity, core::Vec3 spin);
    void expireOldest(physics::World &world);
    core::Vec3 cellCenter(const Source &source, std::size_t cell) const;
    core::Vec3 toLocal(const Source &source, core::Vec3 world) const;
    core::Vec3 toWorld(const Source &source, core::Vec3 local) const;
    void playBreak(const Source &source, core::Vec3 position);

    std::shared_ptr<const GameplayContent> content;
    std::uint32_t state;
    float elapsed = 0;
    std::size_t budget = 256;
    std::vector<Source> sources;
    std::unordered_map<std::uint64_t, std::size_t> index;
    std::unordered_map<std::uint64_t, std::size_t> cellOwner; // cell body id -> source
    std::vector<StaticBox> statics;
    std::vector<Fragment> fragments; // oldest first
    std::uint64_t nextFragment = 0;
    std::uint64_t nextCellBody = 0;
    std::vector<std::uint64_t> hiddenIds;
    std::vector<std::uint64_t> brokenIds;
    std::vector<std::size_t> pendingSupport; // sources whose removal may unsupport others
    struct PieceRequest {
        std::size_t source = 0;
        std::size_t cell = 0;
        bool collapse = false; // whole cell falls (structural) instead of shattering
    };
    std::vector<PieceRequest> pieceQueue; // removed cells awaiting physics pieces next step
    std::vector<DestructionEvent> events;
    std::vector<SoundRequest> sounds;
    std::vector<EffectSpawn> effects;
    std::vector<ExplosionEvent> explosions;
    std::vector<scene::Entity> output;
};

} // namespace fps::gameplay
