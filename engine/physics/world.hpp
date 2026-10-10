#pragma once

#include "engine/core/camera.hpp"
#include "engine/scene/scene.hpp"
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace fps::physics {

struct CharacterSettings {
    core::Vec3 spawn{0, 0, 3};
    float gravity = 9.81f;
    float jumpSpeed = 5;
    // Scene World Settings physics (ADR 0039): body gravity (vertical m/s^2, applied with
    // Jolt's system gravity to Dynamic bodies) and air density for collider quadratic drag. The
    // character keeps its own `gravity` tuning above.
    scene::WorldPhysics world;
    float stepHeight = 0;
    float maxSlopeDegrees = 45;
    float capsuleRadius = .3f;
    float capsuleHeight = 1.8f;
};

struct CharacterMove {
    core::Vec3 horizontalVelocity{};
    bool jump = false;
    float gravityScale = 1;
    float verticalInput = 0;
    bool overrideVerticalVelocity = false;
};

struct CharacterState {
    core::Vec3 feet;
    core::Vec3 velocity;
    bool grounded = false;
};

struct RayHit {
    core::Vec3 point;
    float distance = 0;
    // 0 = world geometry blocked the shot; nonzero = damageable target id.
    std::uint32_t target = 0;
    // Stable scene entity id that produced the hit, when the world was built from a scene.
    std::uint64_t entity = 0;
    std::uint32_t surfaceId = 0;
    float friction = .2f;
    float restitution = 0;
    // Unit world-space surface normal at `point`, facing back toward the ray origin.
    core::Vec3 normal{0, 1, 0};
};

struct QueryFilter {
    std::uint32_t layer = 1;
    std::uint32_t mask = 0xffffffffu;
    std::uint64_t ignoreEntity = 0;
};

struct SweepHit {
    core::Vec3 point;
    float distance = 0;
    std::uint32_t target = 0;
    std::uint64_t entity = 0;
    std::uint32_t surfaceId = 0;
    float friction = .2f;
    float restitution = 0;
};

struct OverlapHit {
    std::uint32_t target = 0;
    std::uint64_t entity = 0;
    std::uint32_t surfaceId = 0;
    float friction = .2f;
    float restitution = 0;
};

struct DebugShape {
    scene::ColliderShape shape = scene::ColliderShape::None;
    core::Vec3 position;
    core::Vec3 scale{1, 1, 1};
    core::Vec3 rotation;
    std::uint32_t layer = 1;
    std::uint64_t entity = 0;
};

// World-space pose of one simulated (dynamic or kinematic) scene body. Rotation uses the scene
// Euler convention (radians, X then Y then Z) so it can be written straight into a Transform.
struct BodyTransform {
    std::uint64_t entity = 0;
    core::Vec3 position;
    core::Vec3 rotation;
};

// Runtime body creation options (ADR 0047). `debris` bodies collide with static/target geometry
// only: they rest on the floor but never block the player, other moving bodies or queries.
struct BodyOptions {
    core::Vec3 angularVelocity{};
    bool debris = false;
};

// Strongest contact a body took since the last takeContactImpacts(): the estimated normal impulse
// (N s) of a newly started contact, from relative normal speed times the pair's reduced mass.
struct ContactImpact {
    std::uint64_t entity = 0;
    float impulse = 0;
    core::Vec3 point;
};

struct DebugLine {
    core::Vec3 from;
    core::Vec3 to;
};

struct DebugDrawData {
    std::vector<DebugShape> shapes;
    std::vector<DebugLine> lines;
};

// Main-thread world with a 1.8 m tall/0.3 m radius standing capsule. Bodies come either from the
// built-in arena (sandbox) or from a scene document (editor), where each collider-enabled entity
// becomes one box/sphere/capsule body. Explicit RAII lease owns process-global Jolt registration;
// no library types escape.
class World {
  public:
    explicit World(const CharacterSettings &settings = {});
    // Builds static/kinematic/dynamic bodies plus query/target bodies from scene entities. The
    // collider is placed at the entity transform; shapes are authored in the entity's local scale.
    explicit World(std::span<const scene::Entity> entities, const CharacterSettings &settings = {});
    ~World();
    World(const World &) = delete;
    World &operator=(const World &) = delete;
    // Exactly one 60 Hz tick. Horizontal velocity is world-space m/s; jump is one command,
    // consumed even when rejected in air. Gravity/collision are always simulated.
    void step(core::Vec3 horizontalVelocity, bool jump);
    void step(const CharacterMove &move);
    void reset();
    CharacterState state() const;
    // Nearest hit along normalized direction up to maxDistance; world targets report their id.
    std::optional<RayHit> raycast(core::Vec3 origin, core::Vec3 direction, float maxDistance) const;
    std::optional<RayHit> raycast(core::Vec3 origin, core::Vec3 direction, float maxDistance,
                                  const QueryFilter &filter) const;
    std::optional<SweepHit> sweepSphere(core::Vec3 origin, float radius, core::Vec3 direction,
                                        float maxDistance, const QueryFilter &filter = {}) const;
    std::optional<SweepHit> sweepCapsule(core::Vec3 origin, float radius, float height,
                                         core::Vec3 direction, float maxDistance,
                                         const QueryFilter &filter = {}) const;
    std::vector<OverlapHit> overlapSphere(core::Vec3 center, float radius,
                                          const QueryFilter &filter = {}) const;
    // Creates a runtime fixed joint between two scene-built bodies. Body positions remain
    // observable through this engine-owned value API for deterministic integration tests.
    bool createFixedJoint(std::uint64_t firstEntity, std::uint64_t secondEntity);
    std::optional<core::Vec3> bodyPosition(std::uint64_t entity) const;
    // Effective mass (kg) of a Dynamic scene body; nullopt for static/kinematic or unknown ids.
    std::optional<float> bodyMass(std::uint64_t entity) const;
    // Linear velocity (m/s) of a scene-built body; nullopt for unknown ids.
    std::optional<core::Vec3> bodyVelocity(std::uint64_t entity) const;
    // Adds a linear impulse (kg m/s) at a world point to a Dynamic scene body and wakes it.
    // Returns false, changing nothing, for static/kinematic/unknown bodies or non-finite input.
    bool applyImpulse(std::uint64_t entity, core::Vec3 point, core::Vec3 impulse);
    // Current poses of every dynamic/kinematic scene-built body, in scene entity order. Static
    // bodies are never reported, so callers can write the result back without moving them.
    std::vector<BodyTransform> dynamicBodyTransforms() const;
    // Pose of one scene-built or runtime body (any motion type); nullopt for unknown ids.
    std::optional<BodyTransform> bodyTransform(std::uint64_t entity) const;
    // Runtime body lifetime (ADR 0047): adds a body built exactly like a scene entity's collider
    // (shape None, id 0 or an id already present are rejected and return false); removeBody
    // destroys it, its joints and its drag/impact bookkeeping. Both are main-thread only.
    bool addBody(const scene::Entity &entity, const BodyOptions &options = {});
    bool removeBody(std::uint64_t entity);
    std::size_t bodyCount() const;
    // Opt a body into contact impact reporting; impacts accumulate (strongest per body) until
    // takeContactImpacts() returns and clears them.
    bool setImpactReporting(std::uint64_t entity, bool enabled);
    std::vector<ContactImpact> takeContactImpacts();
    DebugDrawData exportDebugDraw() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// Mass Jolt computes for a Dynamic collider with automatic mass (massKg 0): shape volume from the
// entity scale at the default 1000 kg/m^3 density. nullopt for shape None. Pure, no world needed.
std::optional<float> automaticBodyMass(const scene::Entity &entity);

// Cross-sectional reference area (m^2) used for air drag (ADR 0039): box = mean face area,
// sphere = pi r^2, capsule = mean of end-on and broadside projections. 0 for shape None.
float dragReferenceArea(const scene::Entity &entity);

} // namespace fps::physics
