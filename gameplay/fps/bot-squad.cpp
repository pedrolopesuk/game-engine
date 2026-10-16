#include "gameplay/fps/bot-squad.hpp"

#include <algorithm>
#include <stdexcept>

namespace fps::gameplay {

BotSquad::BotSquad(std::span<const scene::Entity> entities,
                   const navigation::NavigationSystem &navigation, const BotSquadSettings &settings,
                   std::vector<BotSquadMember> members) {
    slots_.reserve(members.size());
    for (auto &member : members) {
        // A bot's world holds every body except its own. Other members' bodies are obstacles only.
        std::vector<scene::Entity> world(entities.begin(), entities.end());
        for (auto &entity : world) {
            const bool otherMember =
                entity.id != member.entity &&
                std::any_of(members.begin(), members.end(),
                            [&](const BotSquadMember &other) { return other.entity == entity.id; });
            if (otherMember)
                entity.collider.target = 0;
        }
        std::erase_if(world,
                      [&](const scene::Entity &entity) { return entity.id == member.entity; });
        Slot slot;
        slot.position = member.spawn;
        slot.bot =
            std::make_unique<Bot>(world, navigation, member.spawn, settings.config, settings.weapon,
                                  settings.tree, settings.blackboard, settings.treePath);
        slot.member = std::move(member);
        slots_.push_back(std::move(slot));
    }
}

BotSquad::~BotSquad() = default;

BotSquadFrame BotSquad::advance(float seconds, const BotSquadPlayer &player,
                                std::span<const TargetState> playerTargets, const GameMode *mode) {
    BotSquadFrame frame;
    for (auto &slot : slots_) {
        if (!slot.down) {
            const auto target = std::find_if(
                playerTargets.begin(), playerTargets.end(),
                [&](const TargetState &state) { return state.id == slot.member.target; });
            if (target != playerTargets.end() && !target->alive) {
                slot.down = true;
                frame.defeated.push_back(slot.member.playerId);
            }
        }
        if (!slot.down) {
            // Friendly fire is decided by the Game Mode; free-for-all and legacy modes are hostile.
            const bool hostile = !mode || mode->allowsDamage(slot.member.team, player.team);
            slot.bot->setPlayerTarget(
                {player.feet, player.radius, player.height, player.alive && hostile});
            const auto result = slot.bot->advance(seconds);
            slot.position = result.position;
            if (result.playerDamage > 0) {
                frame.playerDamage += result.playerDamage;
                frame.lastAttacker = slot.member.playerId;
            }
            frame.hits.insert(frame.hits.end(), result.combat.damageEvents.begin(),
                              result.combat.damageEvents.end());
        }
        frame.positions.emplace_back(slot.member.entity, slot.position);
    }
    return frame;
}

const ai::Blackboard *BotSquad::blackboard() const noexcept {
    return slots_.empty() ? nullptr : slots_.front().bot->blackboard();
}

const ai::BehaviorTreeDebugState &BotSquad::debug() const noexcept {
    static const ai::BehaviorTreeDebugState none{};
    return slots_.empty() ? none : slots_.front().bot->debug();
}

void BotSquad::reset() {
    for (auto &slot : slots_) {
        slot.bot->reset();
        slot.down = false;
        slot.position = slot.member.spawn;
    }
}

} // namespace fps::gameplay
