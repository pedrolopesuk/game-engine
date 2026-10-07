#pragma once

#include "engine/core/camera.hpp"
#include "engine/scene/game-object-components.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fps::scene {

struct Transform {
    core::Vec3 position;
    core::Vec3 scale{1, 1, 1};
    core::Vec3 rotation; // Euler radians; X then Y then Z.
};

// One engine-owned scene entity. Ids are stable within a scene; no pointers are serialized.
struct Entity {
    std::uint64_t id = 0;
    std::string name;
    Transform transform;
    bool mesh = true;
    std::array<float, 4> tint{1, 1, 1, 1};
    float tiling = 1;
    std::uint32_t target = 0; // Legacy v2 damageable-target shortcut; mirrored into the collider.
    Collider collider;
    std::uint64_t parent = 0; // 0 = root; transform is local to this stable-id parent.
    std::string meshAsset;    // Empty = built-in cube; otherwise project-assets-relative .fpsmesh.
    std::string textureAsset; // Empty = project checker; otherwise project-relative BMP/PNG/JPEG.
    std::optional<GameObjectInstance> gameObject;
    // Editor-only placement blocker (ADR 0041): gizmo moves stop at this entity's bounds. Never
    // read by Play, physics or the sandbox.
    bool solidInEditor = false;
};

// Level-wide final-image controls. Engine-level values only: the renderer maps them onto its own
// post-process settings (tonemapper 0 = none, 1 = Reinhard, 2 = ACES fitted). Defaults are the
// identity, so scenes without a world record look unchanged.
struct WorldPostProcess {
    float exposure = 1;
    std::uint32_t tonemapper = 0;
    float contrast = 1;
    float saturation = 1;
    float vignette = 0;
    bool operator==(const WorldPostProcess &) const = default;
};

// Level-wide physics (ADR 0039). gravity is vertical acceleration in m/s^2 (-100..100);
// airDensity in kg/m^3 (0..2000; 0 = vacuum, 1.225 = air, ~1000 = water). Air drag only acts on
// Dynamic bodies whose collider dragCoefficient > 0, so the defaults leave older scenes unchanged.
struct WorldPhysics {
    float gravity = -9.81f;
    float airDensity = 1.225f;
    bool operator==(const WorldPhysics &) const = default;
};

struct WorldSettings {
    WorldPostProcess postProcess;
    WorldPhysics physics;
    bool operator==(const WorldSettings &) const = default;
};

// Throws std::runtime_error naming the field for values outside the supported ranges.
void validateWorldSettings(const WorldSettings &settings);

// Versioned engine-owned scene document. Editing is explicit (create/destroy/find); save writes a
// temporary file then atomically replaces the target; load rejects unknown versions and bad data.
class Scene {
  public:
    // v8: collider records carry physics material (friction, restitution, surface) and
    // collision channels (object layer bit, response mask). v9: collider records append body
    // physics (mass override, linear/angular damping, gravity). v10: collider records append air
    // drag coefficient and initial velocity, an optional `world-physics` record holds gravity and
    // air density, and meshAsset may name a built-in shape ("builtin:sphere"). v11: each entity
    // block ends with an `editor <solid>` record (ADR 0041); v1-v10 migrate.
    static constexpr std::uint32_t formatVersion = 11;

    // Concrete startup arena (floor, objects, walls and targets) as editable entities.
    static Scene defaultArena();

    // The `collider` argument defaults to a static box that mirrors `target`, so existing callers
    // keep the historical behavior while the editor can author any collider.
    std::uint64_t create(std::string name, const Transform &transform, bool mesh,
                         std::array<float, 4> tint, float tiling, std::uint32_t target,
                         Collider collider = {});
    bool destroy(std::uint64_t id);
    Entity *find(std::uint64_t id);
    const Entity *find(std::uint64_t id) const;
    const std::vector<Entity> &entities() const;
    // Compare authored values, deliberately excluding the allocation cursor used for future IDs.
    bool sameContent(const Scene &other) const;
    // Exact TRS inheritance. Cycles, missing parents and shear (not representable by our
    // renderer/Jolt TRS boundary) fail explicitly. World copies have parent=0.
    Transform worldTransform(std::uint64_t id) const;
    std::vector<Entity> worldEntities() const;
    // Reparent preserves world pose by default. Invalid edits leave the document untouched.
    void setParent(std::uint64_t id, std::uint64_t parent, bool keepWorld = true);
    void setLocalTransform(std::uint64_t id, const Transform &transform);
    void setWorldTransform(std::uint64_t id, const Transform &transform);
    void setGameObjectInstance(std::uint64_t id, std::string resourcePath,
                               GameObjectOverrides overrides = {});
    WorldSettings &world() {
        return worldSettings;
    }
    const WorldSettings &world() const {
        return worldSettings;
    }

    void save(const std::filesystem::path &path) const;
    static Scene load(const std::filesystem::path &path);

  private:
    std::vector<Entity> items;
    std::uint64_t nextId = 1;
    WorldSettings worldSettings;
};

} // namespace fps::scene
