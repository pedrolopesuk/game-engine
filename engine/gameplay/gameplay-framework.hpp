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
#include <span>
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

// Per-controller match record (ADR 0065). `team` indexes GameModeAsset::teams; free-for-all uses 0.
struct PlayerState {
    std::uint64_t playerId = 0;
    int score = 0;
    int team = 0;
    int kills = 0;
    int deaths = 0;
    int assists = 0;
    int roundWins = 0;
    bool alive = true;
    double protectionRemaining = 0; // spawn protection seconds left (ADR 0065)
};

// Match phases (ADR 0065). Warmup and RoundEnd are timed; InProgress ends by time limit or win
// condition; MatchEnd is terminal.
enum class MatchPhase : std::uint8_t { WaitingToStart, Warmup, InProgress, RoundEnd, MatchEnd };

// Runtime-only match state. Team scores and round wins are indexed like GameModeAsset::teams and
// are empty in free-for-all. Nothing here is serialized into a level.
struct GameState {
    double elapsedSeconds = 0;
    bool paused = false;
    std::vector<PlayerState> players;
    std::vector<int> teamScores;
    std::vector<int> teamRoundWins;
    std::vector<double>
        waveRemaining; // wave respawn countdown per team (one entry in free-for-all)
    MatchPhase phase = MatchPhase::WaitingToStart;
    int round = 0;             // 1-based while a match is running
    double phaseRemaining = 0; // Warmup or RoundEnd countdown
    double roundRemaining = 0; // round time limit; 0 when the round is unlimited
    int roundWinnerTeam = -1;  // -1 = draw, or free-for-all
    std::uint64_t roundWinnerPlayer = 0;
    bool matchDecided = false;
    int matchWinnerTeam = -1; // -1 with matchDecided = draw, or free-for-all
    std::uint64_t matchWinnerPlayer = 0;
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
    // `team` selects PlayerStart markers tagged for it (or untagged ones); -1 uses every marker.
    SpawnedPawn spawnDefaultPawn(scene::Scene &world, resources::ResourceManager &resources,
                                 Controller &controller, int team = -1) const;
    // Team rules (ADR 0065). Free-for-all keeps every player on team 0.
    const std::vector<scene::GameTeamAsset> &teams() const noexcept {
        return definition.teams;
    }
    // Fills `state.teamScores` to the authored team count. Call once before players join.
    void initializeState(GameState &state) const;
    // Registers a player on the team with the fewest players that still has room (lowest index
    // breaks ties). Returns the team, or nullopt when every team is full. Re-adding is a no-op
    // that returns the existing team.
    std::optional<int> addPlayer(GameState &state, std::uint64_t playerId) const;
    // Friendly fire is off unless the team enables it; free-for-all always allows damage.
    bool allowsDamage(int attackerTeam, int victimTeam) const noexcept;
    // Records a kill. Killer and victim are added on demand. Returns false (no change) for a
    // blocked friendly kill; a self-kill only counts a death. Each assist counts once.
    bool recordKill(GameState &state, std::uint64_t killer, std::uint64_t victim,
                    std::span<const std::uint64_t> assists = {}) const;
    bool canRespawn(int respawnsUsed) const noexcept;
    // Individual mode waits respawn-delay; wave mode respawns on the team's wave, so the delay is
    // not checked there and `secondsSinceDefeat` only has to be finite.
    std::optional<SpawnedPawn> respawn(scene::Scene &world, resources::ResourceManager &resources,
                                       Controller &controller, std::uint64_t defeatedPawn,
                                       int respawnsUsed, double secondsSinceDefeat,
                                       int team = -1) const;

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

// Chooses the lowest-id PlayerStart for `team`: markers tagged for it or untagged, falling back to
// any marker when none fit. team -1 accepts every marker. Empty when the level has no marker.
std::optional<std::uint64_t> selectPlayerStart(const scene::Scene &world, int team);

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
