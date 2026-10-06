#include "engine/physics/world.hpp"
#include "engine/core/timing.hpp"
#include "engine/scene/arena.hpp"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <stdexcept>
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
        return (a == characterQueryLayer && (b == staticLayer || b == targetLayer)) ||
               (b == characterQueryLayer && (a == staticLayer || a == targetLayer));
    }
};

class BroadPairs final : public JPH::ObjectVsBroadPhaseLayerFilter {
  public:
    bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer) const override {
        return layer == characterQueryLayer;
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
    std::vector<std::pair<JPH::BodyID, std::uint64_t>> bodyEntities;
    CharacterSettings tuning;

    explicit Impl(std::span<const scene::Entity> entities, const CharacterSettings &settings)
        : tuning(settings) {
        system.Init(64, 0, 128, 128, broadLayers, broadPairs, layerPairs);
        system.SetGravity({0, -settings.gravity, 0});
        auto &interface = system.GetBodyInterface();
        bodies.reserve(entities.size());
        const auto quaternion = [](core::Vec3 radians) {
            const JPH::Quat x = JPH::Quat::sRotation(JPH::Vec3::sAxisX(), radians.x);
            const JPH::Quat y = JPH::Quat::sRotation(JPH::Vec3::sAxisY(), radians.y);
            const JPH::Quat z = JPH::Quat::sRotation(JPH::Vec3::sAxisZ(), radians.z);
            return z * y * x; // Matches core::modelMatrix order (X then Y then Z).
        };
        const auto shapeFor = [](const scene::Entity &entity) -> JPH::RefConst<JPH::Shape> {
            const auto &s = entity.transform.scale;
            switch (entity.collider.shape) {
            case scene::ColliderShape::Box:
                return new JPH::BoxShape(JPH::Vec3(s.x * .5f, s.y * .5f, s.z * .5f));
            case scene::ColliderShape::Sphere:
                return new JPH::SphereShape(s.x * .5f);
            case scene::ColliderShape::Capsule: {
                const float radius = std::min(s.x, s.z) * .5f;
                const float height = std::max(0.f, s.y - 2 * radius);
                return new JPH::CapsuleShape(height * .5f, radius);
            }
            case scene::ColliderShape::None:
                return nullptr;
            }
            return nullptr;
        };
        for (const auto &entity : entities) {
            const auto shape = shapeFor(entity);
            if (!shape) {
                continue;
            }
            const auto motion = entity.collider.motion == scene::ColliderMotion::Dynamic
                                    ? JPH::EMotionType::Dynamic
                                : entity.collider.motion == scene::ColliderMotion::Kinematic
                                    ? JPH::EMotionType::Kinematic
                                    : JPH::EMotionType::Static;
            const JPH::ObjectLayer layer = entity.collider.target != 0 ? targetLayer : staticLayer;
            JPH::BodyCreationSettings body(shape,
                                           JPH::RVec3(entity.transform.position.x,
                                                      entity.transform.position.y,
                                                      entity.transform.position.z),
                                           quaternion(entity.transform.rotation), motion, layer);
            body.mUserData = entity.collider.target;
            body.mIsSensor = !entity.collider.collisionEnabled;
            const auto id = interface.CreateAndAddBody(body, motion == JPH::EMotionType::Dynamic
                                                                 ? JPH::EActivation::Activate
                                                                 : JPH::EActivation::DontActivate);
            if (id.IsInvalid()) {
                throw std::runtime_error("physics failed to create scene collision body");
            }
            bodies.push_back(id);
            bodyEntities.emplace_back(id, entity.id);
        }
        system.OptimizeBroadPhase();
        initializeCharacter(tuning);
    }

    explicit Impl(const CharacterSettings &settings) : tuning(settings) {
        system.Init(64, 0, 128, 128, broadLayers, broadPairs, layerPairs);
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
            const auto id = interface.CreateAndAddBody(body, JPH::EActivation::DontActivate);
            if (id.IsInvalid()) {
                throw std::runtime_error("physics failed to create arena collision body");
            }
            bodies.push_back(id);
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
        JPH::RotatedTranslatedShapeSettings shape(JPH::Vec3(0, .9f, 0), JPH::Quat::sIdentity(),
                                                  new JPH::CapsuleShape(.6f, .3f));
        const auto result = shape.Create();
        if (result.HasError()) {
            throw std::runtime_error("physics standing capsule creation failed");
        }
        JPH::CharacterVirtualSettings config;
        config.mShape = result.Get();
        config.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -.3f);
        config.mMaxSlopeAngle = JPH::DegreesToRadians(45.0f);
        character = new JPH::CharacterVirtual(
            &config, JPH::RVec3(spawn.spawn.x, spawn.spawn.y, spawn.spawn.z),
            JPH::Quat::sIdentity(), &system);
        reset();
    }

    ~Impl() {
        character = nullptr;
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

    void step(core::Vec3 horizontal, bool jump) {
        constexpr auto seconds = static_cast<float>(core::simulationStepSeconds);
        const auto updated = system.Update(seconds, 1, &allocator, &jobs);
        if (updated != JPH::EPhysicsUpdateError::None) {
            throw std::runtime_error("physics fixed update exceeded body/contact capacity");
        }
        float vertical = character->GetLinearVelocity().GetY();
        if (character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround &&
            vertical <= 0) {
            vertical = jump ? tuning.jumpSpeed : 0;
        }
        vertical -= tuning.gravity * seconds;
        character->SetLinearVelocity({horizontal.x, vertical, horizontal.z});
        JPH::CharacterVirtual::ExtendedUpdateSettings update;
        update.mWalkStairsStepUp = JPH::Vec3::sZero();
        update.mStickToFloorStepDown = JPH::Vec3(0, -.15f, 0);
        character->ExtendedUpdate(seconds, system.GetGravity(), update,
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
        !std::isfinite(settings.jumpSpeed) || settings.jumpSpeed < 1 || settings.jumpSpeed > 10) {
        throw std::runtime_error("physics character spawn/gravity/jump settings are invalid");
    }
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
    impl->step(horizontalVelocity, jump);
}

void World::reset() {
    impl->reset();
}

std::optional<RayHit> World::raycast(core::Vec3 origin, core::Vec3 direction,
                                     float maxDistance) const {
    if (!finite(origin) || !finite(direction) || !std::isfinite(maxDistance) || maxDistance <= 0 ||
        maxDistance > 1000) {
        throw std::runtime_error(
            "physics raycast requires finite origin/direction and distance within 1000 m");
    }
    const float length = std::sqrt(direction.x * direction.x + direction.y * direction.y +
                                   direction.z * direction.z);
    if (length < 1e-6f) {
        throw std::runtime_error("physics raycast direction must not be zero");
    }
    const core::Vec3 unit{direction.x / length, direction.y / length, direction.z / length};
    const JPH::RRayCast ray(JPH::RVec3(origin.x, origin.y, origin.z),
                            JPH::Vec3(unit.x, unit.y, unit.z) * maxDistance);
    JPH::RayCastResult result;
    const auto &system = impl->system;
    if (!system.GetNarrowPhaseQuery().CastRay(
            ray, result, system.GetDefaultBroadPhaseLayerFilter(characterQueryLayer),
            system.GetDefaultLayerFilter(characterQueryLayer))) {
        return std::nullopt;
    }
    std::uint32_t target = 0;
    {
        JPH::BodyLockRead lock(system.GetBodyLockInterface(), result.mBodyID);
        if (lock.Succeeded()) {
            target = static_cast<std::uint32_t>(lock.GetBody().GetUserData());
        }
    }
    std::uint64_t entity = 0;
    for (const auto &[id, sceneEntity] : impl->bodyEntities) {
        if (id == result.mBodyID) {
            entity = sceneEntity;
            break;
        }
    }
    const float distance = result.mFraction * maxDistance;
    return RayHit{
        {origin.x + unit.x * distance, origin.y + unit.y * distance, origin.z + unit.z * distance},
        distance,
        target,
        entity};
}

CharacterState World::state() const {
    const auto velocity = impl->character->GetLinearVelocity();
    return {value(impl->character->GetPosition()), value(velocity),
            impl->character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround &&
                velocity.GetY() <= .1f};
}

} // namespace fps::physics
