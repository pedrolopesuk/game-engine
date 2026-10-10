#include "engine/physics/world.hpp"
#include "engine/core/timing.hpp"
#include "engine/scene/arena.hpp"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/BodyLockMulti.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fps::physics {
namespace {

std::mutex registrationMutex;
unsigned registrationLeases = 0;
decltype(JPH::Trace) previousTrace = nullptr;

void trace(const char *format, ...) {
    std::fputs("subsystem=physics event=jolt-trace detail=", stderr);
    va_list arguments;
    va_start(arguments, format);
    std::vfprintf(stderr, format, arguments);
    va_end(arguments);
    std::fputc('\n', stderr);
}

struct Registration {
    Registration() {
        std::lock_guard lock(registrationMutex);
        if (registrationLeases == 0) {
            if (JPH::Factory::sInstance) {
                throw std::runtime_error("physics Jolt factory already has an external owner");
            }
            JPH::RegisterDefaultAllocator();
            auto factory = std::make_unique<JPH::Factory>();
            previousTrace = JPH::Trace;
            JPH::Trace = trace;
            JPH::Factory::sInstance = factory.get();
            try {
                JPH::RegisterTypes();
            } catch (...) {
                JPH::UnregisterTypes();
                JPH::Factory::sInstance = nullptr;
                JPH::Trace = previousTrace;
                throw;
            }
            factory.release();
        }
        ++registrationLeases;
    }
    ~Registration() {
        std::lock_guard lock(registrationMutex);
        if (--registrationLeases == 0) {
            JPH::UnregisterTypes();
            delete JPH::Factory::sInstance;
            JPH::Factory::sInstance = nullptr;
            JPH::Trace = previousTrace;
        }
    }
};

constexpr JPH::ObjectLayer staticLayer = 0;
constexpr JPH::ObjectLayer characterQueryLayer = 1;
constexpr JPH::ObjectLayer targetLayer = 2;
// Dynamic/kinematic scene bodies: collide with everything, including each other.
constexpr JPH::ObjectLayer movingLayer = 3;
// Non-blocking debris (ADR 0047): rests on static/target geometry only.
constexpr JPH::ObjectLayer debrisLayer = 4;

struct BodyMetadata {
    JPH::BodyID id;
    std::uint64_t entity = 0;
    std::uint32_t target = 0;
    std::uint32_t layer = 1;
    std::uint32_t mask = 0xffffffffu;
    std::uint32_t surfaceId = 0;
    float friction = .2f;
    float restitution = 0;
    bool queryEnabled = true;
};

const BodyMetadata *metadataFor(const std::vector<BodyMetadata> &metadata, const JPH::BodyID &id) {
    for (const auto &entry : metadata)
        if (entry.id == id)
            return &entry;
    return nullptr;
}

class QueryBodyFilter final : public JPH::BodyFilter {
  public:
    QueryBodyFilter(const std::vector<BodyMetadata> &metadata, QueryFilter filter)
        : metadata(metadata), filter(filter) {}
    bool ShouldCollide(const JPH::BodyID &id) const override {
        const auto *body = metadataFor(metadata, id);
        return body && body->queryEnabled &&
               (filter.ignoreEntity == 0 || body->entity != filter.ignoreEntity) &&
               (body->layer & filter.mask) != 0 && (filter.layer & body->mask) != 0;
    }

  private:
    const std::vector<BodyMetadata> &metadata;
    QueryFilter filter;
};

class BroadLayers final : public JPH::BroadPhaseLayerInterface {
  public:
    JPH::uint GetNumBroadPhaseLayers() const override {
        return 1;
    }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer) const override {
        return JPH::BroadPhaseLayer(0);
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char *GetBroadPhaseLayerName(JPH::BroadPhaseLayer) const override {
        return "static";
    }
#endif
};

class LayerPairs final : public JPH::ObjectLayerPairFilter {
  public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
        const auto solid = [](JPH::ObjectLayer layer) {
            return layer == staticLayer || layer == targetLayer || layer == movingLayer;
        };
        const auto ground = [](JPH::ObjectLayer layer) {
            return layer == staticLayer || layer == targetLayer;
        };
        return (a == characterQueryLayer && solid(b)) || (b == characterQueryLayer && solid(a)) ||
               (a == movingLayer && solid(b)) || (b == movingLayer && solid(a)) ||
               (a == debrisLayer && ground(b)) || (b == debrisLayer && ground(a));
    }
};

class BroadPairs final : public JPH::ObjectVsBroadPhaseLayerFilter {
  public:
    bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer) const override {
        return layer == characterQueryLayer || layer == movingLayer || layer == debrisLayer;
    }
};

core::Vec3 value(JPH::Vec3Arg vector) {
    return {vector.GetX(), vector.GetY(), vector.GetZ()};
}

bool finite(core::Vec3 vector) {
    return std::isfinite(vector.x) && std::isfinite(vector.y) && std::isfinite(vector.z);
}

} // namespace

struct World::Impl {
    // Registration is first, so every Jolt object dies before the last lease releases types.
    Registration registration;
    BroadLayers broadLayers;
    LayerPairs layerPairs;
    BroadPairs broadPairs;
    JPH::TempAllocatorImpl allocator{4 * 1024 * 1024};
    JPH::JobSystemSingleThreaded jobs{1024};
    JPH::PhysicsSystem system;
    JPH::Ref<JPH::CharacterVirtual> character;
    std::vector<JPH::BodyID> bodies;
    // Scene-built bodies remember their entity id so raycasts can report the source entity.
    std::vector<BodyMetadata> bodyMetadata;
    std::vector<JPH::Ref<JPH::TwoBodyConstraint>> constraints;
    std::vector<DebugShape> debugShapes;
    // Dynamic bodies with air drag: 0.5 * rho * Cd * A, multiplied by |v| * v every step.
    struct DragBody {
        JPH::BodyID id;
        float factor = 0;
    };
    std::vector<DragBody> dragBodies;
    CharacterSettings tuning;
    static constexpr JPH::uint maxBodies = 1024;

    // Strongest new-contact impulse per reporting body since the last take (ADR 0047).
    struct Impact {
        JPH::BodyID id;
        float impulse = 0;
        core::Vec3 point;
    };
    class ImpactListener final : public JPH::ContactListener {
      public:
        explicit ImpactListener(Impl &owner) : owner(owner) {}
        void OnContactAdded(const JPH::Body &first, const JPH::Body &second,
                            const JPH::ContactManifold &manifold, JPH::ContactSettings &) override {
            const bool firstReports = owner.reporting.contains(first.GetID().GetIndex());
            const bool secondReports = owner.reporting.contains(second.GetID().GetIndex());
            if (!firstReports && !secondReports)
                return;
            const auto inverseMass = [](const JPH::Body &body) {
                return body.IsDynamic() ? body.GetMotionProperties()->GetInverseMass() : 0.f;
            };
            const float inverse = inverseMass(first) + inverseMass(second);
            if (inverse <= 0)
                return;
            const float closing = std::abs((second.GetLinearVelocity() - first.GetLinearVelocity())
                                               .Dot(manifold.mWorldSpaceNormal));
            const float impulse = closing / inverse;
            const auto point = manifold.mRelativeContactPointsOn1.empty()
                                   ? manifold.mBaseOffset
                                   : manifold.GetWorldSpaceContactPointOn1(0);
            if (firstReports)
                owner.recordImpact(first.GetID(), impulse, value(JPH::Vec3(point)));
            if (secondReports)
                owner.recordImpact(second.GetID(), impulse, value(JPH::Vec3(point)));
        }

      private:
        Impl &owner;
    };
    std::unordered_set<JPH::uint32> reporting;
    std::vector<Impact> impacts;
    ImpactListener impactListener{*this};

    void recordImpact(JPH::BodyID id, float impulse, core::Vec3 point) {
        if (!std::isfinite(impulse) || !finite(point))
            return;
        for (auto &impact : impacts)
            if (impact.id == id) {
                if (impulse > impact.impulse)
                    impact = {id, impulse, point};
                return;
            }
        impacts.push_back({id, impulse, point});
    }

    static JPH::Quat quaternion(core::Vec3 radians) {
        const JPH::Quat x = JPH::Quat::sRotation(JPH::Vec3::sAxisX(), radians.x);
        const JPH::Quat y = JPH::Quat::sRotation(JPH::Vec3::sAxisY(), radians.y);
        const JPH::Quat z = JPH::Quat::sRotation(JPH::Vec3::sAxisZ(), radians.z);
        return z * y * x; // Matches core::modelMatrix order (X then Y then Z).
    }

    static JPH::RefConst<JPH::Shape> shapeFor(const scene::Entity &entity) {
        // Editors produce thin (planes), zero and negative scales; Jolt asserts on degenerate
        // extents and on a convex radius larger than the thinnest box half extent.
        static constexpr float minimumHalfExtent = .001f;
        const auto half = [](float scale) {
            return std::max(std::abs(scale) * .5f, minimumHalfExtent);
        };
        const auto &s = entity.transform.scale;
        switch (entity.collider.shape) {
        case scene::ColliderShape::Box: {
            const JPH::Vec3 extents(half(s.x), half(s.y), half(s.z));
            const float convexRadius =
                std::min(JPH::cDefaultConvexRadius, extents.ReduceMin() * .5f);
            return new JPH::BoxShape(extents, convexRadius);
        }
        case scene::ColliderShape::Sphere:
            return new JPH::SphereShape(half(s.x));
        case scene::ColliderShape::Capsule: {
            const float radius = std::min(half(s.x), half(s.z));
            const float halfHeight = half(s.y) - radius;
            if (halfHeight <= minimumHalfExtent)
                return new JPH::SphereShape(radius);
            return new JPH::CapsuleShape(halfHeight, radius);
        }
        case scene::ColliderShape::None:
            return nullptr;
        }
        return nullptr;
    }

    // Builds one entity's collider body; false (nothing created) for shape None.
    bool createBody(const scene::Entity &entity, const BodyOptions &options) {
        auto &interface = system.GetBodyInterface();
        const auto shape = shapeFor(entity);
        if (!shape)
            return false;
        // A dynamic collider with physics collision disabled would be a sensor falling
        // forever; it is held kinematic so query-only entities never move by themselves.
        const auto motion = entity.collider.motion == scene::ColliderMotion::Dynamic
                                ? (entity.collider.collisionEnabled ? JPH::EMotionType::Dynamic
                                                                    : JPH::EMotionType::Kinematic)
                            : entity.collider.motion == scene::ColliderMotion::Kinematic
                                ? JPH::EMotionType::Kinematic
                                : JPH::EMotionType::Static;
        const JPH::ObjectLayer layer = motion != JPH::EMotionType::Static
                                           ? (options.debris ? debrisLayer : movingLayer)
                                       : entity.collider.target != 0 ? targetLayer
                                                                     : staticLayer;
        JPH::BodyCreationSettings body(shape,
                                       JPH::RVec3(entity.transform.position.x,
                                                  entity.transform.position.y,
                                                  entity.transform.position.z),
                                       quaternion(entity.transform.rotation), motion, layer);
        body.mUserData = entity.collider.target;
        body.mIsSensor = !entity.collider.collisionEnabled;
        body.mFriction = entity.collider.friction;
        body.mRestitution = entity.collider.restitution;
        if (motion == JPH::EMotionType::Dynamic) {
            // ADR 0038: explicit mass keeps the shape's inertia distribution; 0 = automatic
            // from shape volume at Jolt's default density (1000 kg/m^3).
            if (entity.collider.massKg > 0) {
                body.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
                body.mMassPropertiesOverride.mMass = entity.collider.massKg;
            }
            body.mLinearDamping = entity.collider.linearDamping;
            body.mAngularDamping = entity.collider.angularDamping;
            body.mGravityFactor = entity.collider.enableGravity ? 1.f : 0.f;
            // ADR 0039: the authored launch velocity applies once, when Play builds the body.
            const auto &v = entity.collider.initialVelocity;
            body.mLinearVelocity = JPH::Vec3(v.x, v.y, v.z);
            const auto &w = options.angularVelocity;
            body.mAngularVelocity = JPH::Vec3(w.x, w.y, w.z);
        }
        const auto id = interface.CreateAndAddBody(body, motion == JPH::EMotionType::Dynamic
                                                             ? JPH::EActivation::Activate
                                                             : JPH::EActivation::DontActivate);
        if (id.IsInvalid()) {
            throw std::runtime_error("physics failed to create scene collision body");
        }
        if (motion == JPH::EMotionType::Dynamic && entity.collider.dragCoefficient > 0 &&
            tuning.world.airDensity > 0) {
            // F = 0.5 * rho * Cd * A * |v|^2; the constant part is cached per body.
            const float factor = .5f * tuning.world.airDensity * entity.collider.dragCoefficient *
                                 dragReferenceArea(entity);
            if (factor > 0)
                dragBodies.push_back({id, factor});
        }
        bodies.push_back(id);
        bodyMetadata.push_back({id, entity.id, entity.collider.target, entity.collider.layer,
                                entity.collider.mask, entity.collider.surfaceId,
                                entity.collider.friction, entity.collider.restitution,
                                entity.collider.queryEnabled && !options.debris});
        debugShapes.push_back({entity.collider.shape, entity.transform.position,
                               entity.transform.scale, entity.transform.rotation,
                               entity.collider.layer, entity.id});
        return true;
    }

    void destroyBody(JPH::BodyID id) {
        for (auto constraint = constraints.begin(); constraint != constraints.end();) {
            if ((*constraint)->GetBody1()->GetID() == id ||
                (*constraint)->GetBody2()->GetID() == id) {
                system.RemoveConstraint(constraint->GetPtr());
                constraint = constraints.erase(constraint);
            } else
                ++constraint;
        }
        auto &interface = system.GetBodyInterface();
        interface.RemoveBody(id);
        interface.DestroyBody(id);
        std::erase(bodies, id);
        std::erase_if(dragBodies, [&](const DragBody &drag) { return drag.id == id; });
        std::erase_if(impacts, [&](const Impact &impact) { return impact.id == id; });
        reporting.erase(id.GetIndex());
    }

    explicit Impl(std::span<const scene::Entity> entities, const CharacterSettings &settings)
        : tuning(settings) {
        // Room for the scene plus pooled runtime debris (ADR 0047).
        system.Init(maxBodies, 0, 4096, 4096, broadLayers, broadPairs, layerPairs);
        system.SetContactListener(&impactListener);
        // ADR 0039: scene bodies fall with the World Settings gravity; the character integrates
        // its own tuned gravity in step().
        system.SetGravity({0, settings.world.gravity, 0});
        // ADR 0036: friction combines as the geometric mean (Jolt default), restitution as the
        // max of both bodies so a bouncy body bounces on a default 0-restitution floor.
        system.SetCombineFriction(
            [](const JPH::Body &a, const JPH::SubShapeID &, const JPH::Body &b,
               const JPH::SubShapeID &) { return std::sqrt(a.GetFriction() * b.GetFriction()); });
        system.SetCombineRestitution([](const JPH::Body &a, const JPH::SubShapeID &,
                                        const JPH::Body &b, const JPH::SubShapeID &) {
            return std::max(a.GetRestitution(), b.GetRestitution());
        });
        bodies.reserve(entities.size());
        for (const auto &entity : entities)
            (void)createBody(entity, {});
        system.OptimizeBroadPhase();
        initializeCharacter(tuning);
    }
    explicit Impl(const CharacterSettings &settings) : tuning(settings) {
        system.Init(maxBodies, 0, 4096, 4096, broadLayers, broadPairs, layerPairs);
        system.SetGravity({0, -settings.gravity, 0});
        auto &interface = system.GetBodyInterface();
        bodies.reserve(scene::arenaBoxes.size() + scene::arenaTargets.size());
        const auto create = [&](const scene::ArenaBox &box) {
            JPH::RefConst<JPH::Shape> shape = new JPH::BoxShape(
                JPH::Vec3(box.scale.x * .5f, box.scale.y * .5f, box.scale.z * .5f));
            JPH::BodyCreationSettings body(
                shape, JPH::RVec3(box.position.x, box.position.y, box.position.z),
                JPH::Quat::sIdentity(), JPH::EMotionType::Static,
                box.target != 0 ? targetLayer : staticLayer);
            body.mUserData = box.target;
            body.mFriction = .2f;
            body.mRestitution = 0;
            const auto id = interface.CreateAndAddBody(body, JPH::EActivation::DontActivate);
            if (id.IsInvalid()) {
                throw std::runtime_error("physics failed to create arena collision body");
            }
            bodies.push_back(id);
            bodyMetadata.push_back({id, 0, box.target});
            debugShapes.push_back({scene::ColliderShape::Box, box.position, box.scale, {}, 1, 0});
        };
        for (const auto &box : scene::arenaBoxes) {
            create(box);
        }
        for (const auto &target : scene::arenaTargets) {
            create(target);
        }
        system.OptimizeBroadPhase();
        initializeCharacter(tuning);
    }

    void initializeCharacter(const CharacterSettings &spawn) {
        const float radius = tuning.capsuleRadius;
        const float halfHeight = (tuning.capsuleHeight - radius * 2) * .5f;
        JPH::RotatedTranslatedShapeSettings shape(JPH::Vec3(0, tuning.capsuleHeight * .5f, 0),
                                                  JPH::Quat::sIdentity(),
                                                  new JPH::CapsuleShape(halfHeight, radius));
        const auto result = shape.Create();
        if (result.HasError()) {
            throw std::runtime_error("physics standing capsule creation failed");
        }
        JPH::CharacterVirtualSettings config;
        config.mShape = result.Get();
        config.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -radius);
        config.mMaxSlopeAngle = JPH::DegreesToRadians(tuning.maxSlopeDegrees);
        character = new JPH::CharacterVirtual(
            &config, JPH::RVec3(spawn.spawn.x, spawn.spawn.y, spawn.spawn.z),
            JPH::Quat::sIdentity(), &system);
        reset();
    }

    ~Impl() {
        character = nullptr;
        for (const auto &constraint : constraints)
            system.RemoveConstraint(constraint.GetPtr());
        constraints.clear();
        auto &interface = system.GetBodyInterface();
        for (const auto id : bodies) {
            interface.RemoveBody(id);
            interface.DestroyBody(id);
        }
    }

    void reset() {
        character->SetPosition(JPH::RVec3(tuning.spawn.x, tuning.spawn.y, tuning.spawn.z));
        character->SetLinearVelocity(JPH::Vec3::sZero());
        character->RefreshContacts(system.GetDefaultBroadPhaseLayerFilter(characterQueryLayer),
                                   system.GetDefaultLayerFilter(characterQueryLayer), {}, {},
                                   allocator);
    }

    void step(const CharacterMove &move) {
        constexpr auto seconds = static_cast<float>(core::simulationStepSeconds);
        if (!dragBodies.empty()) {
            // Quadratic air drag as a force (ADR 0039): equal-size bodies feel the same force,
            // so the heavier one decelerates less. Jolt clears accumulated forces after Update.
            auto &interface = system.GetBodyInterfaceNoLock();
            for (const auto &drag : dragBodies) {
                if (!interface.IsActive(drag.id))
                    continue;
                const JPH::Vec3 velocity = interface.GetLinearVelocity(drag.id);
                const float speed = velocity.Length();
                if (speed > 1e-6f)
                    interface.AddForce(drag.id, -drag.factor * speed * velocity);
            }
        }
        const auto updated = system.Update(seconds, 1, &allocator, &jobs);
        if (updated != JPH::EPhysicsUpdateError::None) {
            throw std::runtime_error("physics fixed update exceeded body/contact capacity");
        }
        float vertical = character->GetLinearVelocity().GetY();
        if (character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround &&
            vertical <= 0) {
            vertical = move.jump ? tuning.jumpSpeed : 0;
        }
        if (move.overrideVerticalVelocity)
            vertical = move.verticalInput;
        else
            vertical -= tuning.gravity * move.gravityScale * seconds;
        character->SetLinearVelocity(
            {move.horizontalVelocity.x, vertical, move.horizontalVelocity.z});
        JPH::CharacterVirtual::ExtendedUpdateSettings update;
        update.mWalkStairsStepUp = JPH::Vec3(0, tuning.stepHeight, 0);
        update.mStickToFloorStepDown = JPH::Vec3(0, -.15f, 0);
        character->ExtendedUpdate(seconds, JPH::Vec3(0, -tuning.gravity, 0), update,
                                  system.GetDefaultBroadPhaseLayerFilter(characterQueryLayer),
                                  system.GetDefaultLayerFilter(characterQueryLayer), {}, {},
                                  allocator);
    }
};

namespace {

void validateCharacter(const CharacterSettings &settings) {
    if (!finite(settings.spawn) || std::abs(settings.spawn.x) > 100 ||
        std::abs(settings.spawn.y) > 100 || std::abs(settings.spawn.z) > 100 ||
        !std::isfinite(settings.gravity) || settings.gravity < 1 || settings.gravity > 50 ||
        !std::isfinite(settings.jumpSpeed) || settings.jumpSpeed < 1 || settings.jumpSpeed > 10 ||
        !std::isfinite(settings.stepHeight) || settings.stepHeight < 0 || settings.stepHeight > 1 ||
        !std::isfinite(settings.maxSlopeDegrees) || settings.maxSlopeDegrees < 0 ||
        settings.maxSlopeDegrees > 89 || !std::isfinite(settings.capsuleRadius) ||
        settings.capsuleRadius < .1f || settings.capsuleRadius > 2 ||
        !std::isfinite(settings.capsuleHeight) ||
        settings.capsuleHeight < settings.capsuleRadius * 2 || settings.capsuleHeight > 5) {
        throw std::runtime_error("physics character spawn/gravity/jump settings are invalid");
    }
    if (!std::isfinite(settings.world.gravity) || std::abs(settings.world.gravity) > 100 ||
        !std::isfinite(settings.world.airDensity) || settings.world.airDensity < 0 ||
        settings.world.airDensity > 2000)
        throw std::runtime_error(
            "physics world gravity must be within -100..100 and air density within 0..2000");
}

void validateQueryFilter(const QueryFilter &filter) {
    if (filter.layer == 0 || (filter.layer & (filter.layer - 1)) != 0)
        throw std::runtime_error("physics query layer must contain exactly one nonzero bit");
}

core::Vec3 normalizedDirection(core::Vec3 direction, float maxDistance, const char *operation) {
    if (!finite(direction) || !std::isfinite(maxDistance) || maxDistance <= 0 || maxDistance > 1000)
        throw std::runtime_error(std::string("physics ") + operation +
                                 " requires a finite direction and distance within 1000 m");
    const float length = std::sqrt(direction.x * direction.x + direction.y * direction.y +
                                   direction.z * direction.z);
    if (length < 1e-6f)
        throw std::runtime_error(std::string("physics ") + operation +
                                 " direction must not be zero");
    return {direction.x / length, direction.y / length, direction.z / length};
}

} // namespace

World::World(const CharacterSettings &settings) {
    validateCharacter(settings);
    impl = std::make_unique<Impl>(settings);
}

World::World(std::span<const scene::Entity> entities, const CharacterSettings &settings) {
    validateCharacter(settings);
    impl = std::make_unique<Impl>(entities, settings);
}

World::~World() = default;

void World::step(core::Vec3 horizontalVelocity, bool jump) {
    if (!finite(horizontalVelocity) || horizontalVelocity.y != 0 ||
        std::abs(horizontalVelocity.x) > 20 || std::abs(horizontalVelocity.z) > 20) {
        throw std::runtime_error(
            "physics horizontal velocity must be finite, planar and within 20 m/s per axis");
    }
    impl->step({horizontalVelocity, jump});
}

void World::step(const CharacterMove &move) {
    if (!finite(move.horizontalVelocity) || std::abs(move.horizontalVelocity.x) > 100 ||
        std::abs(move.horizontalVelocity.z) > 100 || move.horizontalVelocity.y != 0 ||
        !std::isfinite(move.gravityScale) || move.gravityScale < 0 || move.gravityScale > 4 ||
        !std::isfinite(move.verticalInput) || std::abs(move.verticalInput) > 100)
        throw std::invalid_argument("physics character move command is outside supported ranges");
    impl->step(move);
}

void World::reset() {
    impl->reset();
}

std::optional<RayHit> World::raycast(core::Vec3 origin, core::Vec3 direction,
                                     float maxDistance) const {
    return raycast(origin, direction, maxDistance, {});
}

std::optional<RayHit> World::raycast(core::Vec3 origin, core::Vec3 direction, float maxDistance,
                                     const QueryFilter &filter) const {
    validateQueryFilter(filter);
    if (!finite(origin))
        throw std::runtime_error("physics raycast origin must be finite");
    const auto unit = normalizedDirection(direction, maxDistance, "raycast");
    const JPH::RRayCast ray(JPH::RVec3(origin.x, origin.y, origin.z),
                            JPH::Vec3(unit.x, unit.y, unit.z) * maxDistance);
    JPH::RayCastResult result;
    const auto &system = impl->system;
    const QueryBodyFilter bodyFilter(impl->bodyMetadata, filter);
    if (!system.GetNarrowPhaseQuery().CastRay(
            ray, result, system.GetDefaultBroadPhaseLayerFilter(characterQueryLayer),
            system.GetDefaultLayerFilter(characterQueryLayer), bodyFilter)) {
        return std::nullopt;
    }
    const auto *metadata = metadataFor(impl->bodyMetadata, result.mBodyID);
    const float distance = result.mFraction * maxDistance;
    const core::Vec3 point{origin.x + unit.x * distance, origin.y + unit.y * distance,
                           origin.z + unit.z * distance};
    // Surface normal at the hit, facing the ray origin; falls back to the reversed ray.
    core::Vec3 normal{-unit.x, -unit.y, -unit.z};
    {
        JPH::BodyLockRead lock(system.GetBodyLockInterface(), result.mBodyID);
        if (lock.Succeeded()) {
            const auto n = lock.GetBody().GetWorldSpaceSurfaceNormal(
                result.mSubShapeID2, JPH::RVec3(point.x, point.y, point.z));
            if (n.Dot(JPH::Vec3(unit.x, unit.y, unit.z)) < 0 && finite(value(n)))
                normal = value(n);
        }
    }
    return RayHit{point,
                  distance,
                  metadata ? metadata->target : 0,
                  metadata ? metadata->entity : 0,
                  metadata ? metadata->surfaceId : 0,
                  metadata ? metadata->friction : .2f,
                  metadata ? metadata->restitution : 0,
                  normal};
}

bool World::applyImpulse(std::uint64_t entity, core::Vec3 point, core::Vec3 impulse) {
    if (entity == 0 || !finite(point) || !finite(impulse))
        return false;
    for (const auto &metadata : impl->bodyMetadata) {
        if (metadata.entity != entity)
            continue;
        auto &interface = impl->system.GetBodyInterface();
        if (interface.GetMotionType(metadata.id) != JPH::EMotionType::Dynamic)
            return false;
        interface.AddImpulse(metadata.id, JPH::Vec3(impulse.x, impulse.y, impulse.z),
                             JPH::RVec3(point.x, point.y, point.z));
        return true;
    }
    return false;
}

namespace {

template <typename ImplType, typename ShapeType>
std::optional<SweepHit> sweep(const ImplType &impl, const ShapeType &shape, core::Vec3 origin,
                              core::Vec3 direction, float maxDistance, const QueryFilter &filter) {
    validateQueryFilter(filter);
    if (!finite(origin))
        throw std::runtime_error("physics sweep origin must be finite");
    const auto unit = normalizedDirection(direction, maxDistance, "sweep");
    const JPH::RVec3 start(origin.x, origin.y, origin.z);
    const JPH::RMat44 transform = JPH::RMat44::sTranslation(start);
    const JPH::RShapeCast cast(&shape, JPH::Vec3::sOne(), transform,
                               JPH::Vec3(unit.x, unit.y, unit.z) * maxDistance);
    JPH::ShapeCastSettings settings;
    JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;
    const QueryBodyFilter bodyFilter(impl.bodyMetadata, filter);
    const auto &system = impl.system;
    system.GetNarrowPhaseQuery().CastShape(
        cast, settings, JPH::RVec3::sZero(), collector,
        system.GetDefaultBroadPhaseLayerFilter(characterQueryLayer),
        system.GetDefaultLayerFilter(characterQueryLayer), bodyFilter);
    if (!collector.HadHit())
        return std::nullopt;
    const auto &hit = collector.mHit;
    const auto *metadata = metadataFor(impl.bodyMetadata, hit.mBodyID2);
    return SweepHit{value(hit.mContactPointOn2),         hit.mFraction * maxDistance,
                    metadata ? metadata->target : 0,     metadata ? metadata->entity : 0,
                    metadata ? metadata->surfaceId : 0,  metadata ? metadata->friction : .2f,
                    metadata ? metadata->restitution : 0};
}

} // namespace

std::optional<SweepHit> World::sweepSphere(core::Vec3 origin, float radius, core::Vec3 direction,
                                           float maxDistance, const QueryFilter &filter) const {
    if (!std::isfinite(radius) || radius <= 0 || radius > 100)
        throw std::runtime_error("physics sphere sweep radius must be finite and within (0, 100]");
    const JPH::SphereShape shape(radius);
    return sweep(*impl, shape, origin, direction, maxDistance, filter);
}

std::optional<SweepHit> World::sweepCapsule(core::Vec3 origin, float radius, float height,
                                            core::Vec3 direction, float maxDistance,
                                            const QueryFilter &filter) const {
    if (!std::isfinite(radius) || !std::isfinite(height) || radius <= 0 || height < radius * 2 ||
        height > 200)
        throw std::runtime_error("physics capsule sweep dimensions are invalid");
    const JPH::CapsuleShape shape(height * .5f - radius, radius);
    return sweep(*impl, shape, origin, direction, maxDistance, filter);
}

std::vector<OverlapHit> World::overlapSphere(core::Vec3 center, float radius,
                                             const QueryFilter &filter) const {
    validateQueryFilter(filter);
    if (!finite(center) || !std::isfinite(radius) || radius <= 0 || radius > 100)
        throw std::runtime_error("physics sphere overlap center/radius is invalid");
    const JPH::SphereShape shape(radius);
    const JPH::RMat44 transform =
        JPH::RMat44::sTranslation(JPH::RVec3(center.x, center.y, center.z));
    JPH::CollideShapeSettings settings;
    JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
    const QueryBodyFilter bodyFilter(impl->bodyMetadata, filter);
    const auto &system = impl->system;
    system.GetNarrowPhaseQuery().CollideShape(
        &shape, JPH::Vec3::sOne(), transform, settings, JPH::RVec3(center.x, center.y, center.z),
        collector, system.GetDefaultBroadPhaseLayerFilter(characterQueryLayer),
        system.GetDefaultLayerFilter(characterQueryLayer), bodyFilter);
    std::vector<OverlapHit> hits;
    hits.reserve(collector.mHits.size());
    for (const auto &hit : collector.mHits) {
        const auto *metadata = metadataFor(impl->bodyMetadata, hit.mBodyID2);
        if (metadata)
            hits.push_back({metadata->target, metadata->entity, metadata->surfaceId,
                            metadata->friction, metadata->restitution});
    }
    std::sort(hits.begin(), hits.end(), [](const OverlapHit &left, const OverlapHit &right) {
        return left.entity != right.entity ? left.entity < right.entity
                                           : left.target < right.target;
    });
    return hits;
}

bool World::createFixedJoint(std::uint64_t firstEntity, std::uint64_t secondEntity) {
    if (firstEntity == 0 || secondEntity == 0 || firstEntity == secondEntity)
        return false;
    const auto findBody = [&](std::uint64_t entity) -> JPH::BodyID {
        for (const auto &metadata : impl->bodyMetadata)
            if (metadata.entity == entity)
                return metadata.id;
        return JPH::BodyID();
    };
    const auto firstId = findBody(firstEntity);
    const auto secondId = findBody(secondEntity);
    if (firstId.IsInvalid() || secondId.IsInvalid())
        return false;
    const JPH::BodyID ids[]{firstId, secondId};
    JPH::BodyLockMultiWrite locks(impl->system.GetBodyLockInterface(), ids, 2);
    auto *firstBody = locks.GetBody(0);
    auto *secondBody = locks.GetBody(1);
    if (!firstBody || !secondBody)
        return false;
    JPH::FixedConstraintSettings settings;
    settings.mAutoDetectPoint = true;
    JPH::Ref<JPH::TwoBodyConstraint> constraint(settings.Create(*firstBody, *secondBody));
    if (!constraint)
        return false;
    impl->system.AddConstraint(constraint.GetPtr());
    impl->constraints.push_back(constraint);
    return true;
}

std::optional<core::Vec3> World::bodyPosition(std::uint64_t entity) const {
    for (const auto &metadata : impl->bodyMetadata)
        if (metadata.entity == entity) {
            JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(), metadata.id);
            if (lock.Succeeded())
                return value(lock.GetBody().GetPosition());
        }
    return std::nullopt;
}

std::optional<float> World::bodyMass(std::uint64_t entity) const {
    for (const auto &metadata : impl->bodyMetadata)
        if (metadata.entity == entity) {
            JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(), metadata.id);
            if (!lock.Succeeded() || !lock.GetBody().IsDynamic())
                return std::nullopt;
            const float inverseMass = lock.GetBody().GetMotionProperties()->GetInverseMass();
            return inverseMass > 0 ? std::optional<float>(1.f / inverseMass) : std::nullopt;
        }
    return std::nullopt;
}

std::optional<float> automaticBodyMass(const scene::Entity &entity) {
    const auto s = entity.transform.scale;
    constexpr float density = 1000;
    constexpr float pi = 3.14159265f;
    switch (entity.collider.shape) {
    case scene::ColliderShape::Box:
        return std::abs(s.x * s.y * s.z) * density;
    case scene::ColliderShape::Sphere: {
        const float r = std::abs(s.x) * .5f;
        return 4.f / 3.f * pi * r * r * r * density;
    }
    case scene::ColliderShape::Capsule: {
        const float r = std::min(std::abs(s.x), std::abs(s.z)) * .5f;
        const float h = std::max(0.f, std::abs(s.y) - 2 * r);
        return (pi * r * r * h + 4.f / 3.f * pi * r * r * r) * density;
    }
    case scene::ColliderShape::None:
        return std::nullopt;
    }
    return std::nullopt;
}

float dragReferenceArea(const scene::Entity &entity) {
    const auto s = entity.transform.scale;
    constexpr float pi = 3.14159265f;
    switch (entity.collider.shape) {
    case scene::ColliderShape::Box:
        // Orientation-independent approximation: the mean of the three face areas.
        return (std::abs(s.x * s.y) + std::abs(s.y * s.z) + std::abs(s.x * s.z)) / 3;
    case scene::ColliderShape::Sphere: {
        const float r = std::abs(s.x) * .5f;
        return pi * r * r;
    }
    case scene::ColliderShape::Capsule: {
        // Mean of the end-on disc and the broadside silhouette (rectangle plus two half discs).
        const float r = std::min(std::abs(s.x), std::abs(s.z)) * .5f;
        const float h = std::max(0.f, std::abs(s.y) - 2 * r);
        return (pi * r * r + (2 * r * h + pi * r * r)) * .5f;
    }
    case scene::ColliderShape::None:
        return 0;
    }
    return 0;
}

std::optional<core::Vec3> World::bodyVelocity(std::uint64_t entity) const {
    for (const auto &metadata : impl->bodyMetadata)
        if (metadata.entity == entity) {
            JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(), metadata.id);
            if (!lock.Succeeded())
                return std::nullopt;
            return value(lock.GetBody().GetLinearVelocity());
        }
    return std::nullopt;
}

std::vector<BodyTransform> World::dynamicBodyTransforms() const {
    std::vector<BodyTransform> transforms;
    for (const auto &metadata : impl->bodyMetadata) {
        if (metadata.entity == 0)
            continue;
        JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(), metadata.id);
        if (!lock.Succeeded() || lock.GetBody().IsStatic())
            continue;
        const auto &body = lock.GetBody();
        transforms.push_back({metadata.entity, value(body.GetPosition()),
                              value(body.GetRotation().GetEulerAngles())});
    }
    return transforms;
}

std::optional<BodyTransform> World::bodyTransform(std::uint64_t entity) const {
    for (const auto &metadata : impl->bodyMetadata)
        if (metadata.entity == entity && entity != 0) {
            JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(), metadata.id);
            if (!lock.Succeeded())
                return std::nullopt;
            return BodyTransform{entity, value(lock.GetBody().GetPosition()),
                                 value(lock.GetBody().GetRotation().GetEulerAngles())};
        }
    return std::nullopt;
}

bool World::addBody(const scene::Entity &entity, const BodyOptions &options) {
    if (entity.id == 0 || !finite(entity.transform.position) || !finite(entity.transform.scale) ||
        !finite(entity.transform.rotation) || !finite(options.angularVelocity) ||
        !finite(entity.collider.initialVelocity))
        return false;
    if (std::any_of(impl->bodyMetadata.begin(), impl->bodyMetadata.end(),
                    [&](const BodyMetadata &body) { return body.entity == entity.id; }))
        return false;
    if (impl->bodies.size() >= Impl::maxBodies)
        return false;
    return impl->createBody(entity, options);
}

bool World::removeBody(std::uint64_t entity) {
    if (entity == 0)
        return false;
    const auto found =
        std::find_if(impl->bodyMetadata.begin(), impl->bodyMetadata.end(),
                     [&](const BodyMetadata &body) { return body.entity == entity; });
    if (found == impl->bodyMetadata.end())
        return false;
    const auto id = found->id;
    impl->bodyMetadata.erase(found);
    std::erase_if(impl->debugShapes,
                  [&](const DebugShape &shape) { return shape.entity == entity; });
    impl->destroyBody(id);
    return true;
}

std::size_t World::bodyCount() const {
    return impl->bodies.size();
}

bool World::setImpactReporting(std::uint64_t entity, bool enabled) {
    for (const auto &metadata : impl->bodyMetadata)
        if (metadata.entity == entity && entity != 0) {
            if (enabled)
                impl->reporting.insert(metadata.id.GetIndex());
            else
                impl->reporting.erase(metadata.id.GetIndex());
            return true;
        }
    return false;
}

std::vector<ContactImpact> World::takeContactImpacts() {
    std::vector<ContactImpact> result;
    result.reserve(impl->impacts.size());
    for (const auto &impact : impl->impacts) {
        const auto *metadata = metadataFor(impl->bodyMetadata, impact.id);
        if (metadata && metadata->entity != 0)
            result.push_back({metadata->entity, impact.impulse, impact.point});
    }
    impl->impacts.clear();
    std::sort(result.begin(), result.end(),
              [](const ContactImpact &left, const ContactImpact &right) {
                  return left.entity < right.entity;
              });
    return result;
}

DebugDrawData World::exportDebugDraw() const {
    DebugDrawData data;
    data.shapes = impl->debugShapes;
    for (auto &shape : data.shapes) {
        if (shape.entity != 0) {
            const auto found =
                std::find_if(impl->bodyMetadata.begin(), impl->bodyMetadata.end(),
                             [&](const BodyMetadata &body) { return body.entity == shape.entity; });
            if (found != impl->bodyMetadata.end()) {
                JPH::BodyLockRead lock(impl->system.GetBodyLockInterface(), found->id);
                if (lock.Succeeded()) {
                    shape.position = value(lock.GetBody().GetPosition());
                    shape.rotation = value(lock.GetBody().GetRotation().GetEulerAngles());
                }
            }
        }
        if (shape.shape != scene::ColliderShape::Box)
            continue;
        const core::Vec3 half{shape.scale.x * .5f, shape.scale.y * .5f, shape.scale.z * .5f};
        const core::Vec3 points[]{{-half.x, -half.y, -half.z}, {half.x, -half.y, -half.z},
                                  {half.x, half.y, -half.z},   {-half.x, half.y, -half.z},
                                  {-half.x, -half.y, half.z},  {half.x, -half.y, half.z},
                                  {half.x, half.y, half.z},    {-half.x, half.y, half.z}};
        constexpr unsigned edges[][2]{{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
                                      {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
        const auto rotate = [&](core::Vec3 p) {
            const float cx = std::cos(shape.rotation.x), sx = std::sin(shape.rotation.x);
            const float cy = std::cos(shape.rotation.y), sy = std::sin(shape.rotation.y);
            const float cz = std::cos(shape.rotation.z), sz = std::sin(shape.rotation.z);
            const core::Vec3 x{p.x, cx * p.y - sx * p.z, sx * p.y + cx * p.z};
            const core::Vec3 y{cy * x.x + sy * x.z, x.y, -sy * x.x + cy * x.z};
            return core::Vec3{cz * y.x - sz * y.y, sz * y.x + cz * y.y, y.z};
        };
        for (const auto &edge : edges) {
            const auto a = rotate(points[edge[0]]);
            const auto b = rotate(points[edge[1]]);
            data.lines.push_back(
                {{a.x + shape.position.x, a.y + shape.position.y, a.z + shape.position.z},
                 {b.x + shape.position.x, b.y + shape.position.y, b.z + shape.position.z}});
        }
    }
    return data;
}

CharacterState World::state() const {
    const auto velocity = impl->character->GetLinearVelocity();
    return {value(impl->character->GetPosition()), value(velocity),
            impl->character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround &&
                velocity.GetY() <= .1f};
}

} // namespace fps::physics
