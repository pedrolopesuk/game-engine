#pragma once

#include "engine/ai/behavior-tree-runtime.hpp"
#include "engine/ai/behavior-tree.hpp"
#include "engine/ai/blackboard.hpp"
#include "engine/navigation/navigation-system.hpp"
#include "engine/physics/world.hpp"
#include "engine/resources/data-table.hpp"
#include "gameplay/fps/combat.hpp"

#include <filesystem>
#include <memory>
#include <span>

namespace fps::gameplay {

struct BotConfig {
    float speed = 2.5f;
    float perceptionRange = 30;
    float reactionSeconds = .35f;
    float aimErrorDegrees = 3;
    float engageDistance = 7;
};

BotConfig loadBotConfig(const std::filesystem::path &path);
BotConfig botConfigFromTableRow(const resources::BotTuningRow &row);

enum class BotState : std::uint8_t { Idle, Navigate, Engage, Defeated };

// The player as a shot target (ADR 0065). While `active`, the bot perceives the capsule at `feet`
// and fires at it. Shots that enter the capsule before any blocking surface are reported.
struct BotPlayerTarget {
    core::Vec3 feet{};
    float radius = .4f;
    float height = 1.8f;
    bool active = false;
};

struct BotFrame {
    core::Vec3 position{};
    BotState state = BotState::Idle;
    std::uint32_t target = 0;
    float reactionRemaining = 0;
    WeaponState weapon;
    std::vector<TargetState> targets;
    CombatEvents combat;
    // Shots from this advance that reached the player target, and their total damage.
    int playerHits = 0;
    float playerDamage = 0;
    // Diagnostics (subsystem=bot logs): the player capsule is active and in clear line of sight,
    // shots fired this advance, the distance to the player and why the bot is not firing.
    bool playerVisible = false;
    int shots = 0;
    float playerDistance = 0;
    std::string notFiring;
};

// Data-driven single-agent host. The decision logic lives in the supplied behavior tree and
// blackboard (issue #78); this class keeps only the FPS-specific mechanics: physics movement,
// navigation path following, Combat/hitscan fire, and the perception scan that feeds the tree.
class Bot {
  public:
    Bot(std::span<const scene::Entity> entities, const navigation::NavigationSystem &navigation,
        core::Vec3 spawn, const BotConfig &config, const scene::WeaponComponent &weapon,
        ai::BehaviorTreeAsset tree, ai::BlackboardAsset blackboard,
        std::string behaviorTreeAssetPath = {}, bool engageSceneTargets = true);
    ~Bot();
    Bot(const Bot &) = delete;
    Bot &operator=(const Bot &) = delete;

    void setPlayerTarget(BotPlayerTarget target);
    // The bot's own health this frame (ADR 0067). A drop is damage: the bot learns where the player
    // is (damage sense) and `SecondsSinceDamage` restarts. `max` <= 0 means unknown.
    void setSelfStatus(float health, float max);
    // A noise at `location` (the player's shot). Bots in hearing range remember the position.
    void hearNoise(core::Vec3 location, float loudness = 1);
    // Seeds the bot's deterministic random choices (roaming destinations).
    void setSeed(std::uint64_t seed);
    BotFrame advance(float seconds);
    void reset();

    // Live editor debugging (issue #78): the active blackboard and the runner's active path.
    const ai::Blackboard *blackboard() const noexcept;
    const ai::BehaviorTreeDebugState &debug() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fps::gameplay
