#pragma once

#include "engine/ai/behavior-tree-runtime.hpp"
#include "engine/ai/blackboard.hpp"
#include "engine/ai/perception.hpp"
#include "engine/core/camera.hpp"
#include "engine/physics/world.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/script/script.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace fps::gameplay {

struct MovementCommand {
    core::Vec3 horizontalVelocity{};
    float verticalInput = 0;
    float gravityScale = 1;
    bool jump = false;
    bool overrideVerticalVelocity = false;
};

// Reusable movement policy. Physics remains the collision/solver owner; this component converts
// input intent and authored tuning into a fixed-step world-space movement command.
class CharacterMovement {
  public:
    explicit CharacterMovement(scene::MovementTuningAsset tuning = {});
    MovementCommand command(float right, float forward, float vertical, bool sprint, bool jump,
                            bool grounded, scene::MovementMode mode, float yaw, float deltaSeconds);
    void reset() noexcept {
        planarVelocity = {};
    }
    const scene::MovementTuningAsset &tuning() const noexcept {
        return settings;
    }

  private:
    scene::MovementTuningAsset settings;
    core::Vec3 planarVelocity{};
};

class Controller {
  public:
    virtual ~Controller() = default;
    bool possess(std::uint64_t pawn) noexcept;
    void unpossess() noexcept {
        possessedPawn = 0;
    }
    std::uint64_t pawn() const noexcept {
        return possessedPawn;
    }
    virtual std::uint64_t controllerId() const noexcept = 0;
    virtual scene::ControllerClass controllerClass() const noexcept = 0;

  private:
    std::uint64_t possessedPawn = 0;
};

class PlayerController final : public Controller {
  public:
    std::uint64_t controllerId() const noexcept override {
        return 1;
    }
    scene::ControllerClass controllerClass() const noexcept override {
        return scene::ControllerClass::Player;
    }
};

class AIController final : public Controller {
  public:
    std::uint64_t controllerId() const noexcept override {
        return 2;
    }
    scene::ControllerClass controllerClass() const noexcept override {
        return scene::ControllerClass::AI;
    }

    // Starts the authored tree over a fresh blackboard. Returns false when construction fails.
    bool startBehaviorTree(const ai::BehaviorTreeAsset &tree, const ai::BlackboardAsset &blackboard,
                           ai::BehaviorTreeContext context);
    ai::TaskStatus tickAi(float deltaSeconds);
    void resetAi() noexcept;
    bool hasBehaviorTree() const noexcept {
        return runner_ != nullptr;
    }
    ai::Blackboard *blackboard() noexcept {
        return blackboard_.get();
    }
    const ai::Blackboard *blackboard() const noexcept {
        return blackboard_.get();
    }
    const ai::BehaviorTreeDebugState &aiDebug() const noexcept;

  private:
    std::unique_ptr<ai::Blackboard> blackboard_;
    std::unique_ptr<ai::BehaviorTreeRunner> runner_;
    ai::BehaviorTreeDebugState emptyDebug_;
};

struct Pawn {
    std::uint64_t entity = 0;
    scene::CharacterComponent character;
    scene::CameraComponent camera;
    scene::MovementComponent movement;
};
struct Character : Pawn {};

struct PlayerState {
    std::uint64_t playerId = 0;
    int score = 0;
    int team = 0;
};

struct GameState {
    double elapsedSeconds = 0;
    bool paused = false;
    std::vector<PlayerState> players;
};

struct SpawnedPawn {
    std::uint64_t entity = 0;
    core::Vec3 position{};
    core::Vec3 rotation{};
    scene::ResolvedGameObject composition;
};

class GameMode {
  public:
    explicit GameMode(scene::GameModeAsset asset);
    const scene::GameModeAsset &asset() const noexcept {
        return definition;
    }
    scene::ControllerClass defaultController() const noexcept {
        return definition.defaultController;
    }
    // Spawn at the lowest-id PlayerStart (or the engine origin when no marker exists), then
    // establish controller possession. Failure leaves both the scene and controller unchanged.
    SpawnedPawn spawnDefaultPawn(scene::Scene &world, resources::ResourceManager &resources,
                                 Controller &controller) const;
    bool canRespawn(int respawnsUsed) const noexcept;
    std::optional<SpawnedPawn> respawn(scene::Scene &world, resources::ResourceManager &resources,
                                       Controller &controller, std::uint64_t defeatedPawn,
                                       int respawnsUsed, double secondsSinceDefeat) const;

  private:
    scene::GameModeAsset definition;
};

// Four shared camera policies. Third person uses an engine physics sweep for spring-arm collision.
class CameraManager {
  public:
    core::Camera update(core::Vec3 target, float yaw, float pitch,
                        const scene::CameraComponent &settings, const physics::World *world,
                        double deltaSeconds);
    void reset() noexcept {
        orbitAngle = 0;
    }

  private:
    float orbitAngle = 0;
};

scene::GameModeAsset loadGameMode(resources::ResourceManager &resources,
                                  const std::filesystem::path &relativePath);
scene::MovementTuningAsset loadMovementTuning(resources::ResourceManager &resources,
                                              const std::filesystem::path &relativePath);

struct GameplayScriptContext {
    scene::Scene *world = nullptr;
    resources::ResourceManager *resources = nullptr;
    Controller *controller = nullptr;
    GameState *state = nullptr;
    scene::CameraMode *cameraMode = nullptr;
    std::uint64_t viewTarget = 0;
    std::function<void()> worldChanged;
    std::function<void(std::uint64_t)> actorSpawned;
    std::function<bool()> respawn;
    // AI (issue #78): the blackboard the owning controller is running, plus report-noise and
    // run-behavior-tree hooks so script graphs can drive AI.
    ai::Blackboard *aiBlackboard = nullptr;
    std::function<void(const ai::NoiseEvent &)> reportNoise;
    std::function<bool(std::string_view)> runBehaviorTree;
};

script::Bindings makeGameplayBindings(const std::shared_ptr<GameplayScriptContext> &context);

} // namespace fps::gameplay
