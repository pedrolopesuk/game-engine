#pragma once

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

struct BotFrame {
    core::Vec3 position{};
    BotState state = BotState::Idle;
    std::uint32_t target = 0;
    float reactionRemaining = 0;
    WeaponState weapon;
    std::vector<TargetState> targets;
    CombatEvents combat;
};

// Single-agent deterministic controller. Candidate targets are selected only after a world ray
// confirms unobstructed perception; navigation follows a last-seen target position.
class Bot {
  public:
    Bot(std::span<const scene::Entity> entities, const navigation::NavigationSystem &navigation,
        core::Vec3 spawn, const BotConfig &config, const scene::WeaponComponent &weapon);
    ~Bot();
    Bot(const Bot &) = delete;
    Bot &operator=(const Bot &) = delete;

    BotFrame advance(float seconds);
    void reset();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fps::gameplay
