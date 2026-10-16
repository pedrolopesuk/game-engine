#pragma once

#include "engine/gameplay/gameplay-framework.hpp"
#include "gameplay/fps/bot.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace fps::gameplay {

// One AI opponent (ADR 0065). `playerId` is its GameState identity, `entity` the runtime body it
// drives and `target` that body's damageable collider id (the player's shots defeat it by it).
struct BotSquadMember {
    std::uint64_t playerId = 0;
    std::uint64_t entity = 0;
    std::uint32_t target = 0;
    core::Vec3 spawn{};
    int team = -1;
};

// Shared tuning for every member: the bot configuration row, weapon, behavior tree and blackboard.
struct BotSquadSettings {
    BotConfig config;
    scene::WeaponComponent weapon;
    ai::BehaviorTreeAsset tree;
    ai::BlackboardAsset blackboard;
    std::string treePath;
};

// The player as the squad sees it: identity, team, and the capsule its shots must enter.
struct BotSquadPlayer {
    std::uint64_t playerId = 0;
    int team = -1;
    core::Vec3 feet{};
    float radius = .3f;
    float height = 1.8f;
    bool alive = false;
};

struct BotSquadFrame {
    // Damage that bots landed on the player this advance, and the last bot that landed it.
    float playerDamage = 0;
    std::uint64_t lastAttacker = 0;
    // Bots the player defeated since the previous advance (their target became dead).
    std::vector<std::uint64_t> defeated;
    // Damage events on scene targets, for the game-mode graph's Hit events.
    std::vector<CombatEvents::Hit> hits;
    // Runtime body positions to render this advance, by entity id.
    std::vector<std::pair<std::uint64_t, core::Vec3>> positions;
};

// Several Bot hosts under one owner (ADR 0065). Each bot drives its own body with its own physics,
// perception and weapon. Other members' bodies stay as obstacles but are not targets for it, so
// bots fight the player and scene targets only. Damage to the player obeys the Game Mode's team
// friendly-fire rules.
class BotSquad {
  public:
    BotSquad(std::span<const scene::Entity> entities,
             const navigation::NavigationSystem &navigation, const BotSquadSettings &settings,
             std::vector<BotSquadMember> members);
    ~BotSquad();
    BotSquad(const BotSquad &) = delete;
    BotSquad &operator=(const BotSquad &) = delete;

    // `playerTargets` are the player's Combat targets; a member whose target is dead is defeated.
    // `mode` (nullable) decides friendly fire; without a mode every bot is hostile to the player.
    BotSquadFrame advance(float seconds, const BotSquadPlayer &player,
                          std::span<const TargetState> playerTargets, const GameMode *mode);
    // Restores every bot to its spawn and clears defeats (a new round).
    void reset();

    std::size_t size() const noexcept {
        return slots_.size();
    }
    const BotSquadMember &member(std::size_t index) const {
        return slots_.at(index).member;
    }
    bool down(std::size_t index) const {
        return slots_.at(index).down;
    }
    // AI debug views (the editor's panels) follow the first bot; empty squads show nothing.
    const ai::Blackboard *blackboard() const noexcept;
    const ai::BehaviorTreeDebugState &debug() const noexcept;

  private:
    struct Slot {
        BotSquadMember member;
        std::unique_ptr<Bot> bot;
        core::Vec3 position{};
        bool down = false;
    };
    std::vector<Slot> slots_;
};

} // namespace fps::gameplay
