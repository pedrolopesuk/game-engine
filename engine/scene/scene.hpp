#pragma once

#include "engine/core/camera.hpp"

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

// Collider motion affinity. Static bodies never move; kinematic are moved by their owner; dynamic
// bodies are simulated by gravity/impulses. The editor authoring surface exposes all three, though
// the first-person sandbox only exercises static geometry and damageable targets.
enum class ColliderMotion : std::uint8_t { Static = 0, Kinematic = 1, Dynamic = 2 };
// Collider volume. Automatic follows the entity's render scale as a box.
enum class ColliderShape : std::uint8_t { None = 0, Box = 1, Sphere = 2, Capsule = 3 };

struct Collider {
    ColliderShape shape = ColliderShape::Box;
    ColliderMotion motion = ColliderMotion::Static;
    bool collisionEnabled = true;
    bool queryEnabled = true;
    // 0 = plain geometry; nonzero = damageable target id shared with hitscan results.
    std::uint32_t target = 0;
};
inline Collider disabledCollider() {
    return {ColliderShape::None, ColliderMotion::Static, false, false, 0};
}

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
};

// Versioned engine-owned scene document. Editing is explicit (create/destroy/find); save writes a
// temporary file then atomically replaces the target; load rejects unknown versions and bad data.
class Scene {
  public:
    static constexpr std::uint32_t formatVersion = 6;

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

    void save(const std::filesystem::path &path) const;
    static Scene load(const std::filesystem::path &path);

  private:
    std::vector<Entity> items;
    std::uint64_t nextId = 1;
};

} // namespace fps::scene
