// Deathmatch bot behavior (ADR 0067): the navmesh covers the starter level, bots roam it, engage
// with strafing, investigate the last known position and noises, take cover and reload, all through
// the data-driven behavior tree `ai/bot-deathmatch.fpsbt`.
#include "engine/gameplay/gameplay-framework.hpp"
#include "engine/navigation/navigation-system.hpp"
#include "engine/physics/world.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/scene.hpp"
#include "gameplay/fps/bot-squad.hpp"
#include "gameplay/fps/bot.hpp"
#include "projects/fps-editor/project.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace fps;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

float flat(core::Vec3 a, core::Vec3 b) {
    return std::hypot(a.x - b.x, a.z - b.z);
}

std::vector<scene::Entity> resolve(resources::ResourceManager &resources,
                                   const scene::Scene &world) {
    auto entities = world.worldEntities();
    for (auto &entity : entities)
        if (entity.gameObject)
            entity = scene::resolveGameObjectInstance(resources, entity).entity;
    return entities;
}

struct Fixture {
    std::unique_ptr<resources::ResourceManager> resources;
    scene::Scene level;
    std::vector<scene::Entity> entities; // the level without the template bot
    std::unique_ptr<navigation::NavigationSystem> navigation;
    gameplay::BotConfig config;
    scene::WeaponComponent weapon;
    ai::BehaviorTreeAsset tree;
    ai::BlackboardAsset blackboard;
    core::Vec3 spawn{};
};

Fixture makeFixture(const std::filesystem::path &projectRoot) {
    Fixture fixture;
    const auto project = editor::ProjectDocument::load(projectRoot / "starter.fpsproj");
    fixture.resources = std::make_unique<resources::ResourceManager>(project.assetRoot());
    fixture.level = scene::Scene::load(project.sceneFile());
    auto entities = resolve(*fixture.resources, fixture.level);
    const auto bot = std::find_if(
        fixture.level.entities().begin(), fixture.level.entities().end(), [](const auto &entity) {
            return entity.gameObject &&
                   entity.gameObject->blueprintResource == "gameobjects/starter-bot.fpsobj";
        });
    require(bot != fixture.level.entities().end(), "the starter level has its template bot");
    fixture.spawn = bot->transform.position;
    const auto botId = bot->id;
    const auto definition = scene::resolveGameObjectInstance(*fixture.resources, *bot);
    for (const auto &component : definition.composition.components)
        if (const auto *weapon = std::get_if<scene::WeaponComponent>(&component))
            fixture.weapon = *weapon;
    std::erase_if(entities, [&](const auto &entity) { return entity.id == botId; });
    fixture.entities = entities;
    // Same bake the editor does when Play starts: from the level's own geometry.
    const auto baked = navigation::NavigationSystem::bake(fixture.level.worldEntities());
    fixture.navigation = std::make_unique<navigation::NavigationSystem>(baked);
    const auto table = fixture.resources->loadDataTable("bot-tuning.fpstable");
    require(static_cast<bool>(table), "bot tuning loads");
    fixture.config = gameplay::botConfigFromTableRow(*table.data->findBotTuning("StarterBot"));
    const auto mode =
        gameplay::loadGameMode(*fixture.resources, "game-modes/deathmatch.fpsgamemode");
    require(mode.defaultBehaviorTree == "ai/bot-deathmatch.fpsbt" &&
                mode.defaultBlackboard == "ai/bot-deathmatch.fpsbb",
            "Deathmatch names its bot tree and blackboard");
    const auto treeSource = fixture.resources->loadText(resources::ResourceKind::BehaviorTree,
                                                        mode.defaultBehaviorTree);
    const auto blackboardSource =
        fixture.resources->loadText(resources::ResourceKind::Blackboard, mode.defaultBlackboard);
    require(static_cast<bool>(treeSource) && static_cast<bool>(blackboardSource),
            "the Deathmatch bot assets load");
    fixture.tree = ai::parseBehaviorTree(treeSource.data->contents);
    fixture.blackboard = ai::parseBlackboard(blackboardSource.data->contents);
    return fixture;
}

// --- Navigation coverage ------------------------------------------------------------------------

void navigationCoverage(const Fixture &fixture) {
    const auto &nav = *fixture.navigation;
    // The arena floor is 24 x 26 m; props and cover take some of it, but the walkable area must be
    // the bulk of the level and reach every corner.
    const float area = nav.walkableArea();
    require(area > 24.f * 26.f * .55f, "the baked navmesh covers most of the starter arena (area " +
                                           std::to_string(area) + " m2)");
    float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
    for (const auto &triangle : nav.debugTriangles())
        for (const auto &vertex : triangle.vertices) {
            minX = std::min(minX, vertex.x);
            maxX = std::max(maxX, vertex.x);
            minZ = std::min(minZ, vertex.z);
            maxZ = std::max(maxZ, vertex.z);
        }
    require(maxX - minX > 21.f && maxZ - minZ > 23.f, "the navmesh spans the arena (" +
                                                          std::to_string(maxX - minX) + " x " +
                                                          std::to_string(maxZ - minZ) + " m)");
    // Every corner region is walkable and connected to the opposite corner.
    const float margin = 2.f;
    const core::Vec3 corners[]{{minX + margin, 0, minZ + margin},
                               {maxX - margin, 0, minZ + margin},
                               {minX + margin, 0, maxZ - margin},
                               {maxX - margin, 0, maxZ - margin}};
    for (const auto &corner : corners)
        require(nav.nearestPoint(corner, 3.f).has_value(), "an arena corner is walkable");
    require(static_cast<bool>(nav.findPath(corners[0], corners[3])) &&
                static_cast<bool>(nav.findPath(corners[1], corners[2])),
            "opposite corners are connected by a walkable path");
    // Random points are walkable and spread over the arena.
    std::uint64_t seed = 12345;
    const std::function<float()> uniform = [&] {
        seed = seed * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<float>((seed >> 40) & 0xFFFFFF) / 16777216.f;
    };
    std::set<std::pair<int, int>> cells;
    for (int sample = 0; sample < 200; ++sample) {
        const auto point = nav.randomPoint(uniform);
        require(point.has_value(), "the navmesh yields random points");
        require(nav.nearestPoint(*point, .5f).has_value(), "a random point is on the navmesh");
        cells.insert({static_cast<int>(std::floor(point->x / 6)),
                      static_cast<int>(std::floor(point->z / 6))});
    }
    require(cells.size() >= 12, "random navmesh points spread across the arena (" +
                                    std::to_string(cells.size()) + " cells)");
}

// --- Squad behavior
// --------------------------------------------------------------------------------

struct Squad {
    std::unique_ptr<gameplay::BotSquad> squad;
    std::vector<gameplay::BotSquadMember> members;
};

Squad makeSquad(const Fixture &fixture, std::size_t count, core::Vec3 first) {
    Squad result;
    for (std::size_t index = 0; index < count; ++index) {
        gameplay::BotSquadMember member;
        member.playerId = 100 + index;
        member.entity = 0;
        member.target = 7000 + static_cast<std::uint32_t>(index);
        member.spawn = {first.x + static_cast<float>(index) * 2.5f, first.y, first.z};
        member.team = -1;
        result.members.push_back(member);
    }
    gameplay::BotSquadSettings settings{
        fixture.config, fixture.weapon, fixture.tree, fixture.blackboard, "ai/bot-deathmatch.fpsbt",
        false};
    result.squad = std::make_unique<gameplay::BotSquad>(fixture.entities, *fixture.navigation,
                                                        settings, result.members);
    return result;
}

std::vector<gameplay::TargetState> healthy(const Squad &squad, float ratio = 1) {
    std::vector<gameplay::TargetState> targets;
    for (const auto &member : squad.members)
        targets.push_back({member.target, 100 * ratio, 100, true, {}});
    return targets;
}

void roaming(const Fixture &fixture) {
    // No player: three bots must walk the map on their own, to many distinct areas, not one corner.
    auto squad = makeSquad(fixture, 3, fixture.spawn);
    gameplay::BotSquadPlayer nobody;
    nobody.alive = false;
    const auto targets = healthy(squad);
    std::set<std::pair<int, int>> cells;
    std::vector<std::set<std::pair<int, int>>> perBot(3);
    std::vector<core::Vec3> last(3);
    float travelled = 0;
    for (int tick = 0; tick < 60 * 90; ++tick) { // 90 s
        const auto frame = squad.squad->advance(1.f / 60.f, nobody, targets, nullptr);
        if (tick % 30 != 0)
            continue;
        for (std::size_t bot = 0; bot < frame.poses.size(); ++bot) {
            const auto &pose = frame.poses[bot];
            const std::pair<int, int> cell{static_cast<int>(std::floor(pose.feet.x / 5)),
                                           static_cast<int>(std::floor(pose.feet.z / 5))};
            cells.insert(cell);
            perBot[bot].insert(cell);
            if (tick > 0)
                travelled += flat(pose.feet, last[bot]);
            last[bot] = pose.feet;
        }
    }
    std::cout << "roaming: " << cells.size() << " areas, " << travelled << " m walked\n";
    require(cells.size() >= 10, "roaming bots visit many distinct areas of the map (" +
                                    std::to_string(cells.size()) + " 5 m cells)");
    for (std::size_t bot = 0; bot < 3; ++bot)
        require(perBot[bot].size() >= 4, "each roaming bot covers several areas (bot " +
                                             std::to_string(bot) + ": " +
                                             std::to_string(perBot[bot].size()) + ")");
    require(travelled > 3 * 40.f,
            "roaming bots keep walking (" + std::to_string(travelled) + " m)");
    // Deterministic: the same match roams the same way.
    auto again = makeSquad(fixture, 3, fixture.spawn);
    auto replay = makeSquad(fixture, 3, fixture.spawn);
    core::Vec3 a{}, b{};
    for (int tick = 0; tick < 60 * 20; ++tick) {
        a = again.squad->advance(1.f / 60.f, nobody, targets, nullptr).poses[1].feet;
        b = replay.squad->advance(1.f / 60.f, nobody, targets, nullptr).poses[1].feet;
    }
    require(a == b, "roaming is deterministic for a given seed");
}

// A player standing in the open at `feet`, as the squad sees it.
gameplay::BotSquadPlayer playerAt(core::Vec3 feet) {
    gameplay::BotSquadPlayer player;
    player.playerId = 1;
    player.feet = feet;
    player.alive = true;
    return player;
}

void engagement(const Fixture &fixture) {
    // One bot, the player in clear sight at 7 m: the bot stops roaming, fires, and strafes while
    // keeping its distance.
    const core::Vec3 botSpawn = fixture.spawn;
    auto squad = makeSquad(fixture, 1, botSpawn);
    const auto player = playerAt({botSpawn.x, botSpawn.y, botSpawn.z - 7});
    const auto targets = healthy(squad);
    int shots = 0;
    float firstShotSeconds = -1;
    float minLateral = 1e9f, maxLateral = -1e9f;
    float minRange = 1e9f, maxRange = -1e9f;
    int sampled = 0, aimingTicks = 0;
    for (int tick = 0; tick < 60 * 12; ++tick) {
        const auto frame = squad.squad->advance(1.f / 60.f, player, targets, nullptr);
        shots += static_cast<int>(frame.shots.size());
        if (!frame.shots.empty() && firstShotSeconds < 0)
            firstShotSeconds = static_cast<float>(tick) / 60.f;
        if (tick > 60 * 4) {
            const auto &pose = frame.poses[0];
            minLateral = std::min(minLateral, pose.feet.x - player.feet.x);
            maxLateral = std::max(maxLateral, pose.feet.x - player.feet.x);
            const float range = flat(pose.feet, player.feet);
            minRange = std::min(minRange, range);
            maxRange = std::max(maxRange, range);
            ++sampled;
            aimingTicks += pose.aiming ? 1 : 0;
        }
    }
    std::cout << "engage: " << shots << " shots, first at " << firstShotSeconds << " s, lateral "
              << (maxLateral - minLateral) << " m, range " << minRange << ".." << maxRange
              << " m, aiming " << aimingTicks << "/" << sampled
              << "\n ";
        require(aimingTicks * 100 >= sampled * 50, "an engaging bot keeps aiming at the player (" +
                                                       std::to_string(aimingTicks) + " of " +
                                                       std::to_string(sampled) + " frames)");
    require(shots > 10 && firstShotSeconds >= 0 && firstShotSeconds < 3,
            "a bot that sees the player opens fire within a few seconds (" + std::to_string(shots) +
                " shots)");
    require(maxLateral - minLateral > 1.5f,
            "an engaging bot strafes sideways (" + std::to_string(maxLateral - minLateral) + " m)");
    require(minRange > 3.5f && maxRange < 11.f, "an engaging bot keeps its distance (" +
                                                    std::to_string(minRange) + " to " +
                                                    std::to_string(maxRange) + " m)");
}

// The three Deathmatch bots against a player standing at the default spawn: the way the editor's
// Play starts. No bot may freeze: each keeps moving while it fights.
void squadFight(const Fixture &fixture) {
    std::vector<core::Vec3> spawns{
        fixture.spawn,
        {fixture.spawn.x - .757f, fixture.spawn.y, fixture.spawn.z + 1.295f},
        {fixture.spawn.x - .735f, fixture.spawn.y, fixture.spawn.z - 1.307f}};
    gameplay::BotSquadSettings settings{
        fixture.config, fixture.weapon, fixture.tree, fixture.blackboard, "ai/bot-deathmatch.fpsbt",
        false};
    std::vector<gameplay::BotSquadMember> members;
    for (std::size_t index = 0; index < spawns.size(); ++index)
        members.push_back(
            {100 + index, 0, static_cast<std::uint32_t>(7000 + index), spawns[index], -1});
    gameplay::BotSquad squad(fixture.entities, *fixture.navigation, settings, members);
    std::vector<gameplay::TargetState> targets;
    for (const auto &member : members)
        targets.push_back({member.target, 100, 100, true, {}});
    const auto player = playerAt({0, 0, 3});
    std::vector<core::Vec3> windowStart(3);
    float worstWindow = 1e9f;
    for (int tick = 0; tick < 60 * 40; ++tick) {
        const auto frame = squad.advance(1.f / 60.f, player, targets, nullptr);
        if (tick % (60 * 6) == 0)
            for (std::size_t bot = 0; bot < 3; ++bot)
                windowStart[bot] = frame.poses[bot].feet;
        if (tick > 0 && tick % (60 * 6) == 60 * 6 - 1)
            for (std::size_t bot = 0; bot < 3; ++bot) {
                const float travelled = flat(frame.poses[bot].feet, windowStart[bot]);
                worstWindow = std::min(worstWindow, travelled);
            }
    }
    std::cout << "squad fight: least movement in a 6 s window " << worstWindow << " m" << std::endl;
    require(worstWindow > .4f, "no bot freezes while it fights the player");
}

// True when nothing blocks a straight line between two standing points (player and bot heights).
bool clearLine(const Fixture &fixture, core::Vec3 from, core::Vec3 to) {
    static std::unique_ptr<physics::World> world;
    static const Fixture *owner = nullptr;
    if (owner != &fixture) {
        world = std::make_unique<physics::World>(fixture.entities,
                                                 physics::CharacterSettings{{0, 0, 0}, 9.81f, 5});
        owner = &fixture;
    }
    const core::Vec3 eye{from.x, from.y + 1.4f, from.z};
    const core::Vec3 target{to.x, to.y + 1.0f, to.z};
    const float range = std::sqrt((target.x - eye.x) * (target.x - eye.x) +
                                  (target.y - eye.y) * (target.y - eye.y) +
                                  (target.z - eye.z) * (target.z - eye.z));
    const core::Vec3 direction{(target.x - eye.x) / range, (target.y - eye.y) / range,
                               (target.z - eye.z) / range};
    const auto hit = world->raycast(eye, direction, range, physics::QueryFilter{});
    return !hit || hit->target != 0;
}

// A walkable point at least `minimumDistance` from every one of `watchers` that none of them can
// see.
core::Vec3 hiddenFrom(const Fixture &fixture, const std::vector<core::Vec3> &watchers,
                      float minimumDistance) {
    for (float z = -12; z <= 12; z += 1)
        for (float x = -11; x <= 11; x += 1) {
            const auto point = fixture.navigation->nearestPoint({x, 0, z}, .4f);
            if (!point)
                continue;
            const bool candidate = std::all_of(watchers.begin(), watchers.end(), [&](auto watcher) {
                return flat(*point, watcher) >= minimumDistance &&
                       !clearLine(fixture, watcher, *point);
            });
            if (candidate)
                return *point;
        }
    throw std::runtime_error("the starter level has no spot hidden from the bot's positions");
}

void lastKnownPosition(const Fixture &fixture) {
    // The bot sees the player at A, then the player is somewhere it cannot see: the bot walks to
    // the last known position A (not to the player), looks around and goes back to roaming.
    const core::Vec3 botSpawn = fixture.spawn;
    const core::Vec3 seenAt{botSpawn.x, botSpawn.y, botSpawn.z - 9};
    auto squad = makeSquad(fixture, 1, botSpawn);
    const auto targets = healthy(squad);
    // Watch positions: where the bot stands while it engages, and the way from there to `seenAt`.
    std::vector<core::Vec3> watchers{seenAt};
    for (int tick = 0; tick < 60 * 3; ++tick) {
        const auto frame = squad.squad->advance(1.f / 60.f, playerAt(seenAt), targets, nullptr);
        if (tick % 20 == 0) {
            const auto from = frame.poses[0].feet;
            for (int step = 0; step <= 6; ++step) {
                const float t = static_cast<float>(step) / 6;
                watchers.push_back(
                    {from.x + (seenAt.x - from.x) * t, from.y, from.z + (seenAt.z - from.z) * t});
            }
        }
    }
    watchers.push_back(botSpawn);
    const auto hidden = hiddenFrom(fixture, watchers, 9.f);
    float closestToSeen = 1e9f, closestToHidden = 1e9f, farthestAfter = 0;
    int phase = 0;
    for (int tick = 0; tick < 60 * 40; ++tick) {
        const auto frame = squad.squad->advance(1.f / 60.f, playerAt(hidden), targets, nullptr);
        (void)tick;
        const auto position = frame.poses[0].feet;
        closestToSeen = std::min(closestToSeen, flat(position, seenAt));
        closestToHidden = std::min(closestToHidden, flat(position, hidden));
        if (closestToSeen < 3.5f)
            phase = 1;
        if (phase == 1)
            farthestAfter = std::max(farthestAfter, flat(position, seenAt));
    }
    std::cout << "last known: closest to last seen " << closestToSeen << " m, to the hidden player "
              << closestToHidden << " m, then walked " << farthestAfter << " m away" << std::endl;
    require(closestToSeen < 3.5f, "a bot that loses sight of the player walks to the last known "
                                  "position");
    require(farthestAfter > 5.f, "after looking around the bot resumes roaming");

    // How far a bot closes in on the hidden spot during its first two seconds. A bot that heard
    // the shot (or was hit) walks straight there at full speed; one that heard nothing just roams.
    const auto closedIn = [&](Squad &bot, bool shot, bool wounded) {
        gameplay::BotSquadPlayer silent;
        silent.alive = false;
        for (int tick = 0; tick < 60; ++tick)
            (void)bot.squad->advance(1.f / 60.f, silent, targets, nullptr);
        float start = 0, now = 0;
        for (int tick = 0; tick < 120; ++tick) {
            auto player = playerAt(hidden);
            player.firedShot = shot && tick == 0;
            const auto hurt = healthy(bot, wounded ? .9f : 1.f);
            const auto frame =
                bot.squad->advance(1.f / 60.f, player, tick == 0 ? targets : hurt, nullptr);
            now = flat(frame.poses[0].feet, hidden);
            if (tick == 0)
                start = now;
        }
        return start - now;
    };
    auto control = makeSquad(fixture, 1, botSpawn);
    auto listener = makeSquad(fixture, 1, botSpawn);
    auto victim = makeSquad(fixture, 1, botSpawn);
    const float controlClosed = closedIn(control, false, false);
    const float heardClosed = closedIn(listener, true, false);
    const float hitClosed = closedIn(victim, false, true);
    std::cout << "closing in on the hidden player in 2 s: silent " << controlClosed
              << " m, heard a shot " << heardClosed << " m, was hit " << hitClosed << " m"
              << std::endl;
    const float expected = fixture.config.speed * 2.f * .6f;
    require(heardClosed > expected && heardClosed > controlClosed + 1.f,
            "a bot that hears a shot walks straight toward it");
    require(hitClosed > expected && hitClosed > controlClosed + 1.f,
            "a bot hit by a hidden player heads for where it came from");
}

void takesCoverWhenHurt(const Fixture &fixture) {
    // Low health and recently hit: the bot retreats to a point the player cannot see.
    const core::Vec3 botSpawn = fixture.spawn;
    auto squad = makeSquad(fixture, 1, botSpawn);
    const auto player = playerAt({botSpawn.x, botSpawn.y, botSpawn.z - 7});
    auto targets = healthy(squad);
    for (int tick = 0; tick < 60 * 2; ++tick)
        (void)squad.squad->advance(1.f / 60.f, player, targets, nullptr);
    // Bring the bot's health down in steps while the player keeps shooting at it.
    float hiddenSeconds = 0;
    for (int tick = 0; tick < 60 * 14; ++tick) {
        if (tick < 40) {
            targets = healthy(squad, tick < 20 ? .5f : .2f);
        }
        const auto frame = squad.squad->advance(1.f / 60.f, player, targets, nullptr);
        if (tick > 60 && !frame.status[0].playerVisible)
            hiddenSeconds += 1.f / 60.f;
    }
    std::cout << "cover: hidden " << hiddenSeconds << " s\n";
    require(hiddenSeconds > 1.5f, "a hurt bot gets out of the player's line of sight (" +
                                      std::to_string(hiddenSeconds) + " s hidden)");
}

// --- Single bot: reload behind cover
// ----------------------------------------------------------------

void reloading(const Fixture &fixture) {
    gameplay::Bot bot(fixture.entities, *fixture.navigation, fixture.spawn, fixture.config,
                      fixture.weapon, fixture.tree, fixture.blackboard, "ai/bot-deathmatch.fpsbt",
                      false);
    bot.setSeed(5);
    gameplay::BotPlayerTarget player;
    player.feet = {fixture.spawn.x, fixture.spawn.y, fixture.spawn.z - 7};
    player.active = true;
    bot.setPlayerTarget(player);
    int lowestMagazine = fixture.weapon.magazine;
    bool reloaded = false, sawReloading = false;
    int previous = fixture.weapon.magazine;
    for (int tick = 0; tick < 60 * 40; ++tick) {
        const auto frame = bot.advance(1.f / 60.f);
        lowestMagazine = std::min(lowestMagazine, frame.weapon.magazine);
        sawReloading |= frame.weapon.reloading;
        if (frame.weapon.magazine > previous && sawReloading)
            reloaded = true;
        previous = frame.weapon.magazine;
    }
    std::cout << "reload: lowest magazine " << lowestMagazine << " of " << fixture.weapon.magazine
              << "\n ";
        require(sawReloading && reloaded, "a bot low on ammo reloads and refills its magazine");
    require(lowestMagazine <= fixture.weapon.magazine / 4 + 1,
            "the bot fired its magazine down before reloading");
}

} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("usage: fps_bot_behavior_tests <starter-project-root>");
        const auto fixture = makeFixture(argv[1]);
        navigationCoverage(fixture);
        roaming(fixture);
        engagement(fixture);
        squadFight(fixture);
        lastKnownPosition(fixture);
        takesCoverWhenHurt(fixture);
        reloading(fixture);
        std::cout << "bot behavior tests passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
