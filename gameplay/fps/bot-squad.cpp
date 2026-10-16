#include "gameplay/fps/bot-squad.hpp"

#include "engine/gameplay/match-hud.hpp"
#include "engine/scene/game-object-blueprint.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fps::gameplay {

namespace {

float yawToward(float dx, float dz) {
    return std::atan2(-dx, -dz);
}

bool ownedBy(const BotSquadMember &member, std::uint64_t entity) {
    return member.entity == entity || (member.body != 0 && member.body == entity);
}

} // namespace

BotSquad::BotSquad(std::span<const scene::Entity> entities,
                   const navigation::NavigationSystem &navigation, const BotSquadSettings &settings,
                   std::vector<BotSquadMember> members)
    : members_(members), entities_(entities.begin(), entities.end()), navigation_(&navigation),
      settings_(settings) {
    slots_.reserve(members.size());
    for (auto &member : members) {
        Slot slot;
        slot.position = member.spawn;
        slot.sampleStart = member.spawn;
        slot.spawn = member.spawn;
        slot.member = std::move(member);
        slots_.push_back(std::move(slot));
    }
    for (auto &slot : slots_)
        slot.bot = makeBot(slot, slot.spawn);
}

std::unique_ptr<Bot> BotSquad::makeBot(const Slot &slot, core::Vec3 spawn) const {
    // A bot's world holds every body except its own. Other members' bodies are obstacles only.
    std::vector<scene::Entity> world(entities_.begin(), entities_.end());
    for (auto &entity : world) {
        const bool otherMember =
            !ownedBy(slot.member, entity.id) &&
            std::any_of(members_.begin(), members_.end(),
                        [&](const BotSquadMember &other) { return ownedBy(other, entity.id); });
        if (otherMember)
            entity.collider.target = 0;
    }
    std::erase_if(world,
                  [&](const scene::Entity &entity) { return ownedBy(slot.member, entity.id); });
    auto bot = std::make_unique<Bot>(world, *navigation_, spawn, settings_.config, settings_.weapon,
                                     settings_.tree, settings_.blackboard, settings_.treePath,
                                     settings_.engageSceneTargets);
    // Deterministic per bot and per life: the same match replays the same roaming.
    bot->setSeed(slot.member.playerId * 7919ull +
                 static_cast<std::uint64_t>(slot.respawns) * 104729ull);
    return bot;
}

std::vector<BotSquadMember> spawnBotSquadMembers(scene::Scene &world, const GameMode &mode,
                                                 GameState &state, std::uint64_t templateBot) {
    std::vector<BotSquadMember> members;
    std::vector<core::Vec3> bases; // spawns before fanning out
    const auto *found = world.find(templateBot);
    if (!found || !found->gameObject)
        return members;
    const auto templateEntity = *found;
    const auto blueprint = templateEntity.gameObject->blueprintResource;
    std::uint32_t nextTarget = 0;
    for (const auto &entity : world.entities())
        nextTarget = std::max(nextTarget, entity.collider.target);
    world.destroy(templateBot);
    for (int slot = 0; slot < mode.asset().botSlots; ++slot) {
        const auto botPlayer = 100 + static_cast<std::uint64_t>(slot);
        (void)mode.addPlayer(state, botPlayer);
        const int team = spawnTeamOf(state, botPlayer);
        core::Vec3 spawnAt = templateEntity.transform.position;
        if (const auto marker = selectPlayerStart(world, team))
            spawnAt = world.worldTransform(*marker).position;
        // Slots that share a spawn (no team markers, or fewer markers than bots) fan out around it
        // so the bots do not stand inside each other.
        const auto sharing = std::count_if(bases.begin(), bases.end(), [&](const auto &other) {
            return std::abs(other.x - spawnAt.x) < 1.f && std::abs(other.z - spawnAt.z) < 1.f;
        });
        bases.push_back(spawnAt);
        if (sharing > 0) {
            const float angle = static_cast<float>(sharing) * 2.1f;
            spawnAt.x += std::cos(angle) * 1.5f;
            spawnAt.z += std::sin(angle) * 1.5f;
        }
        ++nextTarget;
        // Entity names allow no spaces (scene validation): "Bot_1", never "Bot 1".
        const auto name = "Bot_" + std::to_string(slot + 1);
        // Visual: the Blueprint instance (character mesh and animation) at the bot's feet. It has
        // no collision of its own; the Blueprint's collider is overridden away.
        scene::Transform visual = templateEntity.transform;
        visual.position = spawnAt;
        visual.scale = {1, 1, 1};
        const auto id =
            world.create(name, visual, false, {1, 1, 1, 1}, 1, 0, scene::disabledCollider());
        scene::GameObjectOverrides overrides = templateEntity.gameObject->overrides;
        scene::ColliderComponent none;
        none.shape = scene::ColliderShape::None;
        none.collisionEnabled = false;
        none.queryEnabled = false;
        overrides.collider.set(scene::ColliderFieldShape, none);
        overrides.collider.set(scene::ColliderFieldCollisionEnabled, none);
        world.setGameObjectInstance(id, blueprint, overrides);
        // Hit volume: a query-only capsule tagged with the bot's damageable target id. The starter
        // bot Blueprint has no collision shape (the legacy bot is never shot), so the match bot
        // brings its own; the apps move it with the bot every frame (moveSquadBody).
        scene::Transform bodyTransform;
        bodyTransform.position = {spawnAt.x, spawnAt.y + botBodyHeight * .5f, spawnAt.z};
        bodyTransform.scale = {botBodyRadius * 2, botBodyHeight, botBodyRadius * 2};
        scene::Collider hit;
        hit.shape = scene::ColliderShape::Capsule;
        hit.motion = scene::ColliderMotion::Static;
        hit.collisionEnabled = false;
        hit.queryEnabled = true;
        hit.target = nextTarget;
        const auto bodyId =
            world.create(name + "_Hit", bodyTransform, false, {1, 1, 1, 1}, 1, nextTarget, hit);
        members.push_back({botPlayer, id, nextTarget, spawnAt, team, bodyId});
    }
    return members;
}

BotSquadOutcome applyBotSquadFrame(Player &player, const MatchFlow *flow, GameState &state,
                                   std::uint64_t playerId, const BotSquadFrame &frame) {
    BotSquadOutcome outcome;
    outcome.damage = frame.playerDamage;
    if (frame.playerDamage > 0) {
        outcome.shielded = flow && MatchFlow::isProtected(state, playerId);
        outcome.killer = frame.lastAttacker;
        outcome.playerDefeated = player.applyDamage(frame.playerDamage, outcome.shielded);
    }
    outcome.healthAfter = player.health();
    if (flow)
        for (const auto defeated : frame.defeated) {
            const auto killed = flow->kill(state, playerId, defeated);
            outcome.events.insert(outcome.events.end(), killed.begin(), killed.end());
        }
    for (const auto &respawn : frame.respawned) {
        (void)player.reviveTarget(respawn.target);
        if (flow)
            flow->playerSpawned(state, respawn.playerId);
    }
    return outcome;
}

core::Vec3 pickBotSpawn(const scene::Scene &world, int team, int index, core::Vec3 fallback) {
    std::vector<std::uint64_t> fitting;
    for (const auto &entity : world.entities())
        if (entity.playerStart &&
            (team < 0 || entity.playerStartTeam == -1 || entity.playerStartTeam == team))
            fitting.push_back(entity.id);
    if (fitting.empty())
        return fallback;
    std::sort(fitting.begin(), fitting.end());
    const auto chosen = fitting[static_cast<std::size_t>(std::max(0, index)) % fitting.size()];
    return world.worldTransform(chosen).position;
}

BotClips loadBotClips(resources::ResourceManager &resources, const std::string &blueprint) {
    BotClips clips;
    const auto definition = scene::loadGameObjectBlueprint(resources, blueprint);
    for (const auto &part : definition.components)
        if (const auto *character = std::get_if<scene::CharacterComponent>(&part)) {
            const auto text = resources.loadText(resources::ResourceKind::Character,
                                                 character->characterResource);
            if (text) {
                const auto asset = scene::parseCharacter(text.data->contents);
                clips.idle = asset.idleClip;
                clips.walk = asset.walkClip;
                clips.aim = asset.aimClip;
                clips.characterResource = character->characterResource;
            }
        }
    return clips;
}

const std::string &botClipFor(const BotClips &clips, const BotSquadPose &pose) {
    if (pose.moving)
        return clips.walk;
    return pose.aiming && !clips.aim.empty() ? clips.aim : clips.idle;
}

void moveSquadBody(physics::World &world, scene::Entity entity, core::Vec3 position, bool present) {
    if (!present) {
        if (world.bodyPosition(entity.id))
            world.removeBody(entity.id);
        return;
    }
    if (const auto current = world.bodyPosition(entity.id)) {
        const float dx = current->x - position.x, dy = current->y - position.y,
                    dz = current->z - position.z;
        if (dx * dx + dy * dy + dz * dz < 1e-6f)
            return;
        world.removeBody(entity.id);
    }
    entity.transform.position = position;
    (void)world.addBody(entity);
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
                slot.downSeconds = 0;
                frame.defeated.push_back(slot.member.playerId);
            }
        }
        if (slot.down) {
            // Respawn per the Game Mode (ADR 0065): an individual respawn waits respawn-delay, a
            // wave respawn waits one wave; bots only come back while respawns are allowed.
            slot.downSeconds += seconds;
            if (mode && mode->canRespawn(slot.respawns)) {
                const auto &rules = mode->asset();
                const double wait = rules.respawnMode == scene::RespawnMode::Wave
                                        ? rules.respawnWaveSeconds
                                        : rules.respawnDelay;
                if (slot.downSeconds >= wait) {
                    const auto where =
                        picker_ ? picker_(slot.member, slot.respawns) : slot.member.spawn;
                    slot.spawn = where;
                    slot.bot = makeBot(slot, where);
                    slot.position = where;
                    slot.sampleStart = where;
                    slot.speed = 0;
                    slot.down = false;
                    slot.downSeconds = 0;
                    slot.protectionSeconds = rules.spawnProtectionSeconds;
                    ++slot.respawns;
                    frame.respawned.push_back({slot.member.playerId, slot.member.target});
                }
            }
        }
        BotFrame result;
        bool ran = false;
        if (!slot.down) {
            // Friendly fire is decided by the Game Mode; free-for-all and legacy modes are hostile.
            const bool hostile = !mode || mode->allowsDamage(slot.member.team, player.team);
            slot.bot->setPlayerTarget(
                {player.feet, player.radius, player.height, player.alive && hostile});
            // Own health (damage taken teaches the bot where the player is) and the player's shots
            // (noise) feed the behavior tree through the bot's blackboard and perception.
            const auto self = std::find_if(
                playerTargets.begin(), playerTargets.end(),
                [&](const TargetState &state) { return state.id == slot.member.target; });
            if (self != playerTargets.end())
                slot.bot->setSelfStatus(self->health, self->maxHealth);
            if (player.firedShot && player.alive && hostile)
                slot.bot->hearNoise(player.feet);
            result = slot.bot->advance(seconds);
            ran = true;
            slot.position = result.position;
            slot.protectionSeconds = std::max(0., slot.protectionSeconds - seconds);
            frame.status.push_back({slot.member.playerId, false, result.state, result.target,
                                    result.playerVisible, result.shots, result.playerHits,
                                    result.playerDistance, result.notFiring, result.position,
                                    slot.bot->debug().activePath});
            if (result.playerDamage > 0) {
                frame.playerDamage += result.playerDamage;
                frame.lastAttacker = slot.member.playerId;
            }
            frame.hits.insert(frame.hits.end(), result.combat.damageEvents.begin(),
                              result.combat.damageEvents.end());
            const core::Vec3 muzzle{result.position.x, result.position.y + 1.6f, result.position.z};
            for (const auto &shot : result.combat.shotEnds)
                if (!shot.continued)
                    frame.shots.push_back({muzzle, shot.end, shot.direction, slot.member.playerId,
                                           slot.member.entity});
        } else {
            frame.status.push_back({slot.member.playerId,
                                    true,
                                    BotState::Defeated,
                                    0,
                                    false,
                                    0,
                                    0,
                                    0,
                                    "defeated",
                                    slot.position,
                                    {}});
        }
        // Presentation (no flicker): speed and heading come from displacement over time, because
        // the bot moves in fixed ticks and many frames see none. Walking has hysteresis, and the
        // yaw turns at a limited rate toward the player while engaging, else along the heading.
        if (ran) {
            slot.sampleSeconds += seconds;
            const float mx = slot.position.x - slot.sampleStart.x;
            const float mz = slot.position.z - slot.sampleStart.z;
            const float moved = std::sqrt(mx * mx + mz * mz);
            if (moved > 1e-4f || slot.sampleSeconds > .15f) {
                const float instant = slot.sampleSeconds > 0 ? moved / slot.sampleSeconds : 0;
                slot.speed += (instant - slot.speed) * std::min(1.f, slot.sampleSeconds / .2f);
                if (moved > 1e-3f) {
                    const float blend = std::min(1.f, slot.sampleSeconds / .25f);
                    float hx = slot.headingX + (mx / moved - slot.headingX) * blend;
                    float hz = slot.headingZ + (mz / moved - slot.headingZ) * blend;
                    const float length = std::sqrt(hx * hx + hz * hz);
                    if (length > 1e-3f) {
                        slot.headingX = hx / length;
                        slot.headingZ = hz / length;
                    }
                }
                slot.sampleStart = slot.position;
                slot.sampleSeconds = 0;
            }
            if (!slot.moving && slot.speed > .6f)
                slot.moving = true;
            else if (slot.moving && slot.speed < .25f)
                slot.moving = false;
            bool haveYaw = false;
            float wanted = slot.yaw;
            const float px = player.feet.x - slot.position.x;
            const float pz = player.feet.z - slot.position.z;
            if (result.playerVisible && result.target != 0 && px * px + pz * pz > .25f) {
                wanted = yawToward(px, pz);
                haveYaw = true;
            } else if (slot.moving && (slot.headingX != 0 || slot.headingZ != 0)) {
                wanted = yawToward(slot.headingX, slot.headingZ);
                haveYaw = true;
            }
            if (haveYaw) {
                constexpr float pi = 3.14159265358979f;
                float delta = std::fmod(wanted - slot.yaw + pi, 2 * pi);
                if (delta < 0)
                    delta += 2 * pi;
                delta -= pi;
                const float limit = 3 * pi * seconds; // 540 degrees per second
                slot.yaw += std::clamp(delta, -limit, limit);
            }
        } else {
            slot.moving = false;
            slot.speed = 0;
            slot.sampleSeconds = 0;
            slot.sampleStart = slot.position;
        }
        BotSquadPose pose;
        pose.playerId = slot.member.playerId;
        pose.entity = slot.member.entity;
        pose.body = slot.member.body;
        pose.feet = slot.position;
        pose.bodyPosition = {slot.position.x, slot.position.y + botBodyHeight * .5f,
                             slot.position.z};
        pose.yaw = slot.yaw;
        pose.moving = slot.moving;
        if (ran && result.playerVisible && result.target != 0) {
            // Aim at the middle of the player's capsule from the shoulder.
            const float dx = player.feet.x - slot.position.x;
            const float dz = player.feet.z - slot.position.z;
            const float dy = player.feet.y + player.height * .6f - (slot.position.y + 1.4f);
            const float flat = std::sqrt(dx * dx + dz * dz);
            pose.aiming = true;
            pose.aimPitch = std::clamp(std::atan2(dy, std::max(flat, .5f)), -.6f, .6f);
        }
        pose.visible = !slot.down;
        pose.hittable = !slot.down && slot.protectionSeconds <= 0;
        frame.poses.push_back(pose);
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
        slot.bot = makeBot(slot, slot.member.spawn);
        slot.down = false;
        slot.downSeconds = 0;
        slot.protectionSeconds = 0;
        slot.respawns = 0;
        slot.position = slot.member.spawn;
        slot.spawn = slot.member.spawn;
        slot.sampleStart = slot.position;
        slot.speed = 0;
        slot.moving = false;
    }
}

} // namespace fps::gameplay
