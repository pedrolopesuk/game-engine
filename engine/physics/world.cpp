#include "engine/physics/world.hpp"
#include "engine/core/timing.hpp"
#include "engine/scene/arena.hpp"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <stdexcept>
#include <vector>

namespace fps::physics {
namespace {

std::mutex registrationMutex;
unsigned registrationLeases = 0;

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
            JPH::Trace = trace;
            JPH::Factory::sInstance = new JPH::Factory();
            JPH::RegisterTypes();
        }
        ++registrationLeases;
    }
    ~Registration() {
        std::lock_guard lock(registrationMutex);
        if (--registrationLeases == 0) {
            JPH::UnregisterTypes();
            delete JPH::Factory::sInstance;
            JPH::Factory::sInstance = nullptr;
        }
    }
};

constexpr JPH::ObjectLayer staticLayer = 0;
constexpr JPH::ObjectLayer characterQueryLayer = 1;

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
        return (a == characterQueryLayer && b == staticLayer) ||
               (b == characterQueryLayer && a == staticLayer);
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
    CharacterSettings settings;

    explicit Impl(const CharacterSettings &settings) : settings(settings) {
        system.Init(64, 0, 128, 128, broadLayers, broadPairs, layerPairs);
        system.SetGravity({0, -settings.gravity, 0});
        auto &interface = system.GetBodyInterface();
        bodies.reserve(scene::arenaBoxes.size());
        for (const auto &box : scene::arenaBoxes) {
            JPH::RefConst<JPH::Shape> shape = new JPH::BoxShape(
                JPH::Vec3(box.scale.x * .5f, box.scale.y * .5f, box.scale.z * .5f));
            const JPH::BodyCreationSettings body(
                shape, JPH::RVec3(box.position.x, box.position.y, box.position.z),
                JPH::Quat::sIdentity(), JPH::EMotionType::Static, staticLayer);
            const auto id = interface.CreateAndAddBody(body, JPH::EActivation::DontActivate);
            if (id.IsInvalid()) {
                throw std::runtime_error("physics failed to create arena collision body");
            }
            bodies.push_back(id);
        }
        system.OptimizeBroadPhase();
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
            &config, JPH::RVec3(settings.spawn.x, settings.spawn.y, settings.spawn.z),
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
        character->SetPosition(JPH::RVec3(settings.spawn.x, settings.spawn.y, settings.spawn.z));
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
            vertical = jump ? settings.jumpSpeed : 0;
        }
        vertical -= settings.gravity * seconds;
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

World::World(const CharacterSettings &settings) {
    if (!finite(settings.spawn) || std::abs(settings.spawn.x) > 100 ||
        std::abs(settings.spawn.y) > 100 || std::abs(settings.spawn.z) > 100 ||
        !std::isfinite(settings.gravity) || settings.gravity < 1 || settings.gravity > 50 ||
        !std::isfinite(settings.jumpSpeed) || settings.jumpSpeed < 1 || settings.jumpSpeed > 10) {
        throw std::runtime_error("physics character spawn/gravity/jump settings are invalid");
    }
    impl = std::make_unique<Impl>(settings);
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

CharacterState World::state() const {
    const auto velocity = impl->character->GetLinearVelocity();
    return {value(impl->character->GetPosition()), value(velocity),
            impl->character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround &&
                velocity.GetY() <= .1f};
}

} // namespace fps::physics
