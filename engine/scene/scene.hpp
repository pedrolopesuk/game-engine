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
    // Render material (ADR 0054). Empty = the engine default material; otherwise a
    // project-relative .fpsmat. A non-empty textureAsset overrides its Base Color texture.
    std::string materialAsset;
    std::optional<GameObjectInstance> gameObject;
    // Editor-only placement blocker (ADR 0041): gizmo moves stop at this entity's bounds. Never
    // read by Play, physics or the sandbox.
    bool solidInEditor = false;
    // Destruction settings (ADR 0047). Empty = inherit the Blueprint's DestructibleComponent, or
    // not destructible for plain actors; a value overrides the Blueprint for this instance.
    std::optional<DestructibleComponent> destructible;
    // Explosion settings (ADR 0048), with the same inherit/override rule as `destructible`.
    std::optional<ExplosiveComponent> explosive;
    // Resolved from the Blueprint's pickup component on load (not stored per entity in scenes).
    std::optional<PickupComponent> pickup;
    // Light source (ADR 0050), with the same inherit/override rule as `destructible`. Plain
    // actors created from Create > Light carry their light here.
    std::optional<LightComponent> light;
    // Sound emitter (ADR 0050), same inherit/override rule. Create > Audio > Sound Emitter makes
    // a plain actor carrying one; an empty clip is silent.
    std::optional<AudioEmitterComponent> audio;
    std::optional<PostProcessVolumeComponent> postProcessVolume;
    bool playerStart = false; // spawn marker created by the level editor
    // Team tag for a PlayerStart (ADR 0065): -1 = any team, otherwise a GameMode team index.
    int playerStartTeam = -1;
};

// Level-wide physics (ADR 0039). gravity is vertical acceleration in m/s^2 (-100..100);
// airDensity in kg/m^3 (0..2000; 0 = vacuum, 1.225 = air, ~1000 = water). Air drag only acts on
// Dynamic bodies whose collider dragCoefficient > 0, so the defaults leave older scenes unchanged.
struct WorldPhysics {
    float gravity = -9.81f;
    float airDensity = 1.225f;
    bool operator==(const WorldPhysics &) const = default;
};

// Scene-owned linear-light settings. sunDirection points from a surface toward the sun;
// ambient/sky colors are linear RGB, while the renderer handles display transfer encoding.
struct WorldLighting {
    core::Vec3 sunDirection{0.5f, 0.70710678f, 0.5f};
    core::Vec3 sunColor{1.0f, 0.88f, 0.72f};
    float sunIntensity = 1.35f;
    core::Vec3 skyAmbient{0.18f, 0.24f, 0.34f};
    core::Vec3 groundAmbient{0.07f, 0.065f, 0.055f};
    core::Vec3 horizonColor{0.60f, 0.74f, 0.90f};
    core::Vec3 zenithColor{0.08f, 0.22f, 0.43f};
    bool castShadows = true;
    bool operator==(const WorldLighting &other) const {
        const auto same = [](core::Vec3 left, core::Vec3 right) {
            return left.x == right.x && left.y == right.y && left.z == right.z;
        };
        return same(sunDirection, other.sunDirection) && same(sunColor, other.sunColor) &&
               sunIntensity == other.sunIntensity && same(skyAmbient, other.skyAmbient) &&
               same(groundAmbient, other.groundAmbient) && same(horizonColor, other.horizonColor) &&
               same(zenithColor, other.zenithColor) && castShadows == other.castShadows;
    }
};

struct WorldSettings {
    WorldPhysics physics;
    WorldLighting lighting;
    std::string gameModeOverride; // project-relative .fpsgamemode; empty uses project default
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
    // block ends with an `editor <solid>` record (ADR 0041). v12 adds optional `world-light` and
    // FXAA's trailing world-post field; v1-v11 migrate with modern lighting defaults. v13 ends
    // each entity block with a `destructible` record (ADR 0047); v12 migrates to `destructible 0`.
    // v14 (ADR 0048) drops the collider's numeric surface id for a `physical-material "<path>"`
    // record, stores destructible overrides as a preset reference, and adds an `explosive`
    // record; v13 surfaces and destructible materials migrate to the legacy asset paths.
    // v15 (ADR 0049) ends each entity block with a `collider-overrides` record holding the
    // per-field Collider overrides of a Blueprint instance; v14 migrates to `collider-overrides 0`.
    // v16 (ADR 0050) ends each entity block with `light` and `audio` records (`light 0` /
    // `audio 0` = none, inherit the Blueprint's component); v15 migrates to both `0` records.
    // v17 (ADR 0051) appends `<shadow-bias> <shadow-slope-bias> <atmosphere-sun> <sky-source>
    // <lower-r> <lower-g> <lower-b>` to a present `light` record; v16 migrates with the defaults.
    // v18 (ADR 0053) appends `<dynamic-shadow-distance> <num-cascades>
    // <cascade-distribution-exponent> <cascade-transition-fraction>` to a present `light` record;
    // v17 migrates with the defaults `80 3 3 0.1`.
    // v20 (ADR 0057) adds optional `world-game-mode` and one `player-start` record per entity.
    // v21 (ADR 0058) adds a per-entity post-process-volume record and migrates legacy world-post
    // settings into an Unbound volume. Anti-aliasing migrates to project settings.
    static constexpr std::uint32_t formatVersion = 22;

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
    // Set only by loading a pre-v21 scene. Kept in memory as migration context so an old per-level
    // FXAA flag can initialize the migrated Project Settings value; never serialized per-level.
    std::optional<bool> legacyAntiAliasing() const {
        return legacyAntiAliasingValue;
    }
    // Called after Project Settings v3 has been explicitly saved with the migrated method.
    void clearLegacyAntiAliasingMigration() {
        legacyAntiAliasingValue.reset();
    }

    void save(const std::filesystem::path &path) const;
    static Scene load(const std::filesystem::path &path);

  private:
    std::vector<Entity> items;
    std::uint64_t nextId = 1;
    WorldSettings worldSettings;
    std::optional<bool> legacyAntiAliasingValue;
};

} // namespace fps::scene
