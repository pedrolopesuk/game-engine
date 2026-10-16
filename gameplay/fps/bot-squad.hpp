#pragma once

#include "engine/gameplay/gameplay-framework.hpp"
#include "engine/gameplay/match-flow.hpp"
#include "gameplay/fps/bot.hpp"
#include "gameplay/fps/player.hpp"

#include <cstdint>
#include <functional>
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
    // Hit-volume entity (a query-only capsule tagged with `target`) that follows a match bot;
    // 0 for the legacy bot, whose `entity` carries the target itself.
    std::uint64_t body = 0;
};

// Match bot body size: the hit capsule stands on the bot's feet.
inline constexpr float botBodyRadius = .3f;
inline constexpr float botBodyHeight = 1.8f;

// Shared tuning for every member: the bot configuration row, weapon, behavior tree and blackboard.
struct BotSquadSettings {
    BotConfig config;
    scene::WeaponComponent weapon;
    ai::BehaviorTreeAsset tree;
    ai::BlackboardAsset blackboard;
    std::string treePath;
    // Match bots fight the player only (ADR 0065); false makes every member ignore scene targets.
    bool engageSceneTargets = true;
};

// The player as the squad sees it: identity, team, and the capsule its shots must enter.
struct BotSquadPlayer {
    std::uint64_t playerId = 0;
    int team = -1;
    core::Vec3 feet{};
    float radius = .3f;
    float height = 1.8f;
    bool alive = false;
    // The player fired a weapon this advance: bots in hearing range learn where it was (ADR 0067).
    bool firedShot = false;
};

// Where one member is this advance, for rendering and for the player's hit volume.
struct BotSquadPose {
    std::uint64_t playerId =
        0;                    // the bot's match identity (the killer id when it defeats the player)
    std::uint64_t entity = 0; // visual entity (feet position)
    std::uint64_t body = 0;   // hit-volume entity (0 = none); `bodyPosition` is its center
    core::Vec3 feet{};
    core::Vec3 bodyPosition{};
    float yaw = 0;       // radians, same convention as a Pawn (forward = -sin, -cos)
    bool moving = false; // walking this advance (pick the walk clip)
    // Engaging the player this advance (line of sight and weapon in range): play the aim clip
    // when standing and point the held weapon at `aimPitch` (radians, up > 0).
    bool aiming = false;
    float aimPitch = 0;
    bool visible = true; // false while defeated (hidden until it respawns)
    bool hittable =
        true; // false while defeated or spawn-protected (no body for the player's shots)
};

// One bot shot this advance, for tracers, muzzle flash and sound.
struct BotSquadShot {
    core::Vec3 origin{};
    core::Vec3 end{};
    core::Vec3 direction{0, 0, -1};
    std::uint64_t playerId = 0;
    std::uint64_t entity = 0; // the shooter's visual entity (its held weapon's muzzle)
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
    // Members that respawned this advance (ADR 0065). Revive each `target` in the player's Combat
    // and mark the player as spawned in the match flow.
    struct Respawn {
        std::uint64_t playerId = 0;
        std::uint32_t target = 0;
    };
    std::vector<Respawn> respawned;
    std::vector<BotSquadPose> poses;
    std::vector<BotSquadShot> shots;
    // Per-bot diagnostics for the bot logs, in member order.
    struct Status {
        std::uint64_t playerId = 0;
        bool down = false;
        BotState state = BotState::Idle;
        std::uint32_t target = 0;
        bool playerVisible = false;
        int shots = 0;
        int playerHits = 0;
        float playerDistance = 0;
        std::string reason;
        core::Vec3 position{};
        std::vector<std::string> activeBranch; // behavior tree path (root first)
    };
    std::vector<Status> status;
};

// Match bots (ADR 0065): the scene's starter bot is the template for every Game Mode bot slot. Each
// slot becomes a runtime entity "Bot_N" that uses the template's Blueprint and collider (with its
// own damageable target id), a player identity (100 + slot), a team and a spawn at a matching
// PlayerStart. The template entity is destroyed. The new entities are unresolved Blueprint
// instances: callers resolve them like every other instance (mesh, texture, animation) before
// rendering.
std::vector<BotSquadMember> spawnBotSquadMembers(scene::Scene &world, const GameMode &mode,
                                                 GameState &state, std::uint64_t templateBot);

// What one squad frame did to the match (applyBotSquadFrame).
struct BotSquadOutcome {
    float damage = 0;      // damage the bots landed on the player this frame (before scaling)
    bool shielded = false; // spawn protection absorbed it
    bool playerDefeated = false;
    std::uint64_t killer = 0; // the bot that landed the last damage
    int healthAfter = 0;
    std::vector<MatchEvent> events; // kills of bots, from the match flow
};

// The one place a BotSquadFrame touches the player and the match: bot damage on the real Player
// (honouring spawn protection), kills of bots the player defeated, and bot respawns (the target is
// revived in the player's Combat and the match flow is told). Editor Play and the sandbox both call
// it every frame. `flow` may be null (no match rules).
BotSquadOutcome applyBotSquadFrame(Player &player, const MatchFlow *flow, GameState &state,
                                   std::uint64_t playerId, const BotSquadFrame &frame);

// A PlayerStart for a bot respawn: the markers that fit `team` (untagged or tagged for it) in id
// order, rotated by `index`; `fallback` when the scene has none.
core::Vec3 pickBotSpawn(const scene::Scene &world, int team, int index, core::Vec3 fallback);

// Bot visuals: idle and walk clips from the Blueprint's Character asset (empty when it has none).
struct BotClips {
    std::string idle, walk, aim;
    std::string characterResource; // the Blueprint's .fpschar (held weapon and socket, ADR 0067)
};
BotClips loadBotClips(resources::ResourceManager &resources, const std::string &blueprint);
// The clip a bot plays: walk while moving, the aim clip while it engages standing still, else idle.
// An empty aim clip falls back to idle.
const std::string &botClipFor(const BotClips &clips, const BotSquadPose &pose);
// Rotation about Y for the character mesh of a pose (the mesh's rest forward is +Z, a pose's yaw is
// a Pawn yaw, so the mesh turns by yaw + pi).
inline float botMeshYaw(const BotSquadPose &pose) {
    return pose.yaw + 3.14159265f;
}

// The player's physics world holds each bot's collider where it was built. Moves the collider of
// `entity` to `position` so the player's shots hit the bot where it is drawn. No-op when it is
// already there. `entity` is the bot's hit-volume entity. With `present` false the body is removed
// (a defeated or spawn-protected bot neither blocks nor takes shots).
void moveSquadBody(physics::World &world, scene::Entity entity, core::Vec3 position,
                   bool present = true);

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
    // Picks where a member respawns (`respawnIndex` counts its earlier respawns). Without a picker
    // a bot respawns at its first spawn. The Game Mode's respawn rules (enabled, delay or wave
    // length, maximum respawns, spawn protection) are applied by advance().
    using SpawnPicker = std::function<core::Vec3(const BotSquadMember &, int respawnIndex)>;
    void setSpawnPicker(SpawnPicker picker) {
        picker_ = std::move(picker);
    }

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
        core::Vec3 spawn{};
        bool down = false;
        double downSeconds = 0;
        double protectionSeconds = 0;
        int respawns = 0;
        // Presentation state: a smoothed ground speed and heading (the bot moves in fixed ticks, so
        // single frames often show no movement), a walk flag with hysteresis and a turn-limited
        // yaw.
        float yaw = 0;
        bool moving = false;
        core::Vec3 sampleStart{};
        float sampleSeconds = 0;
        float speed = 0;
        float headingX = 0, headingZ = 0;
    };
    std::unique_ptr<Bot> makeBot(const Slot &slot, core::Vec3 spawn) const;
    std::vector<Slot> slots_;
    std::vector<BotSquadMember> members_;
    std::vector<scene::Entity> entities_;
    const navigation::NavigationSystem *navigation_ = nullptr;
    BotSquadSettings settings_;
    SpawnPicker picker_;
};

} // namespace fps::gameplay
