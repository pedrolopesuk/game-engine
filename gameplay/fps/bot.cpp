#include "gameplay/fps/bot.hpp"

#include "engine/ai/behavior-tree-runtime.hpp"
#include "engine/ai/perception.hpp"
#include "engine/core/timing.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <functional>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace fps::gameplay {
namespace {

constexpr float tickSeconds = static_cast<float>(core::simulationStepSeconds);

bool finite(core::Vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

float distance(core::Vec3 a, core::Vec3 b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

core::Vec3 normalized(core::Vec3 value) {
    const float length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    if (length <= 1e-6f)
        return {};
    return {value.x / length, value.y / length, value.z / length};
}

std::string_view trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string_view::npos)
        return {};
    return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}

void validate(const BotConfig &config) {
    if (!std::isfinite(config.speed) || config.speed < .1f || config.speed > 10 ||
        !std::isfinite(config.perceptionRange) || config.perceptionRange < 1 ||
        config.perceptionRange > 100 || !std::isfinite(config.reactionSeconds) ||
        config.reactionSeconds < 0 || config.reactionSeconds > 10 ||
        !std::isfinite(config.aimErrorDegrees) || config.aimErrorDegrees < 0 ||
        config.aimErrorDegrees > 45 || !std::isfinite(config.engageDistance) ||
        config.engageDistance < 1 || config.engageDistance > config.perceptionRange)
        throw std::invalid_argument(
            "bot configuration values are outside supported ranges (speed=" +
            std::to_string(config.speed) +
            ", perception-range=" + std::to_string(config.perceptionRange) +
            ", reaction-seconds=" + std::to_string(config.reactionSeconds) +
            ", aim-error-degrees=" + std::to_string(config.aimErrorDegrees) +
            ", engage-distance=" + std::to_string(config.engageDistance) + ")");
}

std::vector<TargetState> targetStates(std::span<const scene::Entity> entities) {
    std::vector<TargetState> targets;
    for (const auto &entity : entities)
        if (entity.collider.target != 0)
            targets.push_back({entity.collider.target, 100, 100, true});
    return targets;
}

// The shipped bot tree is a template; the FPS host injects its authored tuning into the "Close in"
// MoveTo node so the tree's engage range matches the bot configuration.
void applyBotTuning(ai::BehaviorTreeNode &node, const BotConfig &config) {
    if (node.type == ai::NodeType::MoveTo && node.name == "Close in")
        node.numberA = config.engageDistance;
    for (auto &decorator : node.decorators)
        applyBotTuning(decorator, config);
    for (auto &service : node.services)
        applyBotTuning(service, config);
    for (auto &child : node.children)
        applyBotTuning(child, config);
}

ai::PerceptionSettings perceptionSettings(const BotConfig &config) {
    ai::PerceptionSettings settings;
    settings.sightRadius = config.perceptionRange;
    settings.loseSightRadius = config.perceptionRange;
    // The FPS starter bot sees in all directions, matching the M4.7 behavior.
    settings.peripheralHalfAngleDegrees = 180;
    return settings;
}

} // namespace

BotConfig loadBotConfig(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("bot configuration failed: cannot read " + path.string());
    std::string contents((std::istreambuf_iterator<char>(file)), {});
    if (contents.size() > 4096)
        throw std::runtime_error("bot configuration failed: file exceeds 4096 bytes");
    std::istringstream lines(contents);
    constexpr std::array keys{"version",           "speed",
                              "perception-range",  "reaction-seconds",
                              "aim-error-degrees", "engage-distance"};
    std::array<bool, keys.size()> seen{};
    BotConfig config;
    std::string line;
    while (std::getline(lines, line)) {
        const auto text = trim(line);
        if (text.empty() || text.front() == '#')
            continue;
        const auto equals = text.find('=');
        if (equals == std::string_view::npos)
            throw std::runtime_error("bot configuration failed: expected key=value");
        const auto key = trim(text.substr(0, equals));
        const auto value = trim(text.substr(equals + 1));
        std::size_t index = 0;
        while (index < keys.size() && key != keys[index])
            ++index;
        if (index == keys.size() || seen[index])
            throw std::runtime_error("bot configuration failed: unknown or duplicate field");
        seen[index] = true;
        if (index == 0) {
            if (value != "1")
                throw std::runtime_error("bot configuration failed: expected version=1");
            continue;
        }
        float number = 0;
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
            throw std::runtime_error("bot configuration failed: invalid numeric value");
        std::array<float *, 5> fields{&config.speed, &config.perceptionRange,
                                      &config.reactionSeconds, &config.aimErrorDegrees,
                                      &config.engageDistance};
        *fields[index - 1] = number;
    }
    if (!std::all_of(seen.begin(), seen.end(), [](bool value) { return value; }))
        throw std::runtime_error("bot configuration failed: a required field is missing");
    validate(config);
    return config;
}

BotConfig botConfigFromTableRow(const resources::BotTuningRow &row) {
    BotConfig config{row.speed, row.perceptionRange, row.reactionSeconds, row.aimErrorDegrees,
                     row.engageDistance};
    validate(config);
    return config;
}

struct Bot::Impl {
    struct Candidate {
        std::uint32_t id;
        core::Vec3 position;
    };

    BotConfig config;
    bool sceneTargets = true;
    ai::BlackboardAsset blackboardAsset;
    ai::BehaviorTreeAsset treeAsset;
    std::string treeAssetPath;
    ai::PerceptionSettings perception;
    const navigation::NavigationSystem &navigation;
    physics::World world;
    Combat combat;
    std::vector<Candidate> candidates;
    std::unique_ptr<ai::Blackboard> blackboard;
    std::unique_ptr<ai::PerceptionComponent> perceptionComponent;
    std::unique_ptr<ai::BehaviorTreeRunner> runner;
    ai::BehaviorTreeDebugState emptyDebug;

    std::uint32_t currentTarget = 0;
    core::Vec3 lastSeen{};
    core::Vec3 facing{0, 0, -1};
    core::Vec3 velocity{};
    bool fireRequested = false;
    float reactionRemaining = 0;
    float accumulator = 0;
    std::uint32_t shotSequence = 0;
    CombatEvents events;
    // Reserved candidate id for the player target (never a scene collider target id).
    static constexpr std::uint32_t playerTargetId = 0xFFFFFFFEu;
    BotPlayerTarget playerTarget;
    float weaponDamage = 0;
    int frameHits = 0;
    float frameDamage = 0;

    Impl(std::span<const scene::Entity> entities, const navigation::NavigationSystem &navigation,
         core::Vec3 spawn, const BotConfig &config, const scene::WeaponComponent &weapon,
         ai::BehaviorTreeAsset tree, ai::BlackboardAsset blackboardAsset, std::string treeAssetPath,
         bool engageSceneTargets)
        : config(config), sceneTargets(engageSceneTargets),
          blackboardAsset(std::move(blackboardAsset)), treeAssetPath(std::move(treeAssetPath)),
          perception(perceptionSettings(config)), navigation(navigation),
          world(entities, {{spawn.x, spawn.y, spawn.z}, 9.81f, 5}),
          combat(weapon, targetStates(entities)) {
        validate(config);
        weaponDamage = weapon.damage;
        if (!finite(spawn))
            throw std::invalid_argument("bot spawn must be finite");
        // Match bots (ADR 0065) fight only the player: scene targets are never perceived or aimed
        // at, so a bot cannot spend the round shooting training dummies.
        for (const auto &entity : entities)
            if (sceneTargets && entity.collider.target != 0)
                candidates.push_back({entity.collider.target,
                                      {entity.transform.position.x, entity.transform.position.y,
                                       entity.transform.position.z}});
        if (sceneTargets && candidates.empty())
            throw std::invalid_argument("bot requires at least one damageable scene target");

        applyBotTuning(tree.root, config);
        treeAsset = tree;

        blackboard = std::make_unique<ai::Blackboard>(this->blackboardAsset);
        seedBlackboard();
        perceptionComponent = std::make_unique<ai::PerceptionComponent>(perception);
        perceptionComponent->setTeam(0);
        runner = std::make_unique<ai::BehaviorTreeRunner>(std::move(tree), *blackboard,
                                                          makeContext(), treeAssetPath);
    }

    void seedBlackboard() {
        // Authored tuning keys exist in the shipped bot.fpsbb; sets fail silently if absent.
        (void)blackboard->setFloat("MoveSpeed", config.speed);
        (void)blackboard->setFloat("EngageDistance", config.engageDistance);
        (void)blackboard->setFloat("ReactionSeconds", config.reactionSeconds);
    }

    void setPlayerTarget(BotPlayerTarget target) {
        if (!finite(target.feet) || !std::isfinite(target.radius) ||
            !std::isfinite(target.height) || target.radius <= 0 ||
            target.height < target.radius * 2)
            throw std::invalid_argument("bot player target capsule must be finite and valid");
        playerTarget = target;
    }

    core::Vec3 playerCenter() const {
        return {playerTarget.feet.x, playerTarget.feet.y + playerTarget.height * .5f,
                playerTarget.feet.z};
    }

    std::optional<Candidate> findCandidate(std::uint32_t id) const {
        if (id == playerTargetId) {
            if (!playerTarget.active)
                return std::nullopt;
            return Candidate{id, playerCenter()};
        }
        const auto found = std::find_if(candidates.begin(), candidates.end(),
                                        [id](const auto &item) { return item.id == id; });
        if (found == candidates.end())
            return std::nullopt;
        return *found;
    }

    bool isAliveTarget(std::uint32_t id) const {
        if (id == playerTargetId)
            return playerTarget.active;
        const auto found = std::find_if(combat.targets().begin(), combat.targets().end(),
                                        [id](const auto &target) { return target.id == id; });
        return found != combat.targets().end() && found->alive;
    }

    bool canSee(core::Vec3 eye, const Candidate &candidate) const {
        if (candidate.id == playerTargetId) {
            // The player has no physics body here, so only blocking geometry prevents sight.
            const float range = distance(eye, candidate.position);
            return range <= config.perceptionRange && range > .001f &&
                   lineOfSight(eye, candidate.position);
        }
        const auto offset = core::Vec3{candidate.position.x - eye.x, candidate.position.y - eye.y,
                                       candidate.position.z - eye.z};
        const float range = distance(eye, candidate.position);
        if (range > config.perceptionRange || range <= .001f)
            return false;
        const core::Vec3 direction{offset.x / range, offset.y / range, offset.z / range};
        const auto hit = world.raycast(eye, direction, range + .05f, physics::QueryFilter{});
        return hit && hit->target == candidate.id;
    }

    bool lineOfSight(core::Vec3 from, core::Vec3 to) const {
        const float range = distance(from, to);
        if (range <= .001f)
            return true;
        const core::Vec3 direction{(to.x - from.x) / range, (to.y - from.y) / range,
                                   (to.z - from.z) / range};
        const auto hit = world.raycast(from, direction, range + .05f, physics::QueryFilter{});
        // A clear path has no hit, or hits a damageable target rather than blocking geometry.
        return !hit || hit->target != 0;
    }

    bool visibleStillTarget(core::Vec3 eye) const {
        const auto candidate = findCandidate(currentTarget);
        if (!candidate || !isAliveTarget(currentTarget))
            return false;
        return canSee(eye, *candidate);
    }

    ai::AcquiredTarget acquire() {
        // Prefer the nearest still-alive stimulus; perception keeps stale (now-dead) stimuli for
        // its forget window, so a dead target must not keep the bot engaged.
        const auto position = world.state().feet;
        const ai::Stimulus *best = nullptr;
        float bestDistance = std::numeric_limits<float>::max();
        for (const auto &stimulus : perceptionComponent->stimuli()) {
            if (!isAliveTarget(static_cast<std::uint32_t>(stimulus.source)))
                continue;
            const float candidateDistance = distance(position, stimulus.location);
            if (!best || candidateDistance < bestDistance) {
                best = &stimulus;
                bestDistance = candidateDistance;
            }
        }
        if (best) {
            const auto id = static_cast<std::uint32_t>(best->source);
            if (id != currentTarget) {
                currentTarget = id;
                reactionRemaining = config.reactionSeconds;
            }
            lastSeen = best->location;
            return {true, best->source, best->location};
        }
        // Keep reporting the last seen location so the "Seek" branch still navigates toward it.
        if (currentTarget != 0)
            return {true, currentTarget, lastSeen};
        return {false, 0, {}};
    }

    // Shots end at the first blocking surface or at weapon range (`hit` false). A shot damages the
    // player when the ray enters the player capsule before that end point (ADR 0065).
    void resolvePlayerShots(const CombatEvents &result, core::Vec3 origin, core::Vec3 direction) {
        // Closest approach between the shot ray and the capsule axis, then the entry distance on
        // a cylinder of the capsule radius.
        const core::Vec3 a{playerTarget.feet.x, playerTarget.feet.y + playerTarget.radius,
                           playerTarget.feet.z};
        const core::Vec3 b{playerTarget.feet.x,
                           playerTarget.feet.y + playerTarget.height - playerTarget.radius,
                           playerTarget.feet.z};
        const core::Vec3 axis{b.x - a.x, b.y - a.y, b.z - a.z};
        const core::Vec3 offset{origin.x - a.x, origin.y - a.y, origin.z - a.z};
        const float c = axis.x * axis.x + axis.y * axis.y + axis.z * axis.z;
        const float bb = direction.x * axis.x + direction.y * axis.y + direction.z * axis.z;
        const float d = direction.x * offset.x + direction.y * offset.y + direction.z * offset.z;
        const float e = axis.x * offset.x + axis.y * offset.y + axis.z * offset.z;
        const float denominator = c - bb * bb;
        if (c <= 0 || std::abs(denominator) < 1e-6f)
            return;
        const float s = std::clamp((e - bb * d) / denominator, 0.f, 1.f);
        const core::Vec3 segmentPoint{a.x + axis.x * s, a.y + axis.y * s, a.z + axis.z * s};
        const core::Vec3 toSegment{segmentPoint.x - origin.x, segmentPoint.y - origin.y,
                                   segmentPoint.z - origin.z};
        for (const auto &shot : result.shotEnds) {
            if (shot.continued)
                continue;
            const float reach = distance(origin, shot.end);
            const float t = std::clamp(direction.x * toSegment.x + direction.y * toSegment.y +
                                           direction.z * toSegment.z,
                                       0.f, reach);
            const core::Vec3 rayPoint{origin.x + direction.x * t, origin.y + direction.y * t,
                                      origin.z + direction.z * t};
            const float miss = distance(rayPoint, segmentPoint);
            if (miss > playerTarget.radius)
                continue;
            const float entry =
                t -
                std::sqrt(std::max(0.f, playerTarget.radius * playerTarget.radius - miss * miss));
            if (entry <= reach + .05f) {
                frameHits += 1;
                frameDamage += weaponDamage;
            }
        }
    }

    CombatEvents fireAt(core::Vec3 origin) {
        const auto candidate = findCandidate(currentTarget);
        if (!candidate)
            return combat.tick(world, origin, {0, 0, -1}, false, false, tickSeconds);
        const auto delta =
            core::Vec3{candidate->position.x - origin.x, candidate->position.y - origin.y,
                       candidate->position.z - origin.z};
        const float length = distance(origin, candidate->position);
        const float radians = config.aimErrorDegrees * 0.017453292519943295f;
        // A reproducible, bounded angular offset makes authored difficulty deterministic.
        const float phase =
            static_cast<float>((shotSequence++ * 37u + currentTarget * 13u) % 360u) *
            0.017453292519943295f;
        const core::Vec3 aim{delta.x / length + std::sin(phase) * std::sin(radians),
                             delta.y / length + std::cos(phase) * std::sin(radians),
                             delta.z / length};
        const float aimLength = std::sqrt(aim.x * aim.x + aim.y * aim.y + aim.z * aim.z);
        const core::Vec3 direction{aim.x / aimLength, aim.y / aimLength, aim.z / aimLength};
        auto result = combat.tick(world, origin, direction, true, false, tickSeconds);
        if (currentTarget == playerTargetId)
            resolvePlayerShots(result, origin, direction);
        return result;
    }

    ai::BehaviorTreeContext makeContext() {
        ai::BehaviorTreeContext context;
        context.position = [this] { return world.state().feet; };
        context.forward = [this] { return facing; };
        context.move = [this](core::Vec3 direction) {
            if (currentTarget == 0) {
                velocity = {};
                return;
            }
            const float horizontal =
                std::sqrt(direction.x * direction.x + direction.z * direction.z);
            if (horizontal > .001f)
                velocity = {direction.x / horizontal * config.speed, 0,
                            direction.z / horizontal * config.speed};
            else
                velocity = {};
        };
        context.look = [this](core::Vec3 direction) { facing = normalized(direction); };
        context.findPath = [this](core::Vec3 from,
                                  core::Vec3 to) -> std::optional<std::vector<core::Vec3>> {
            // Navigation is ground-projected; an elevated target still routes on the floor.
            const auto route = navigation.findPath(from, {to.x, from.y, to.z});
            if (!route)
                return std::nullopt;
            return route.points;
        };
        context.acquireTarget = [this] { return acquire(); };
        context.fire = [this] {
            if (currentTarget == 0 || reactionRemaining > 0) {
                fireRequested = false;
                return false;
            }
            fireRequested = true;
            return true;
        };
        return context;
    }

    void tick() {
        const auto feet = world.state().feet;
        const core::Vec3 eye{feet.x, feet.y + 1.6f, feet.z};

        if (currentTarget != 0 && !isAliveTarget(currentTarget))
            currentTarget = 0;

        std::vector<ai::Observable> observables;
        for (const auto &candidate : candidates)
            if (isAliveTarget(candidate.id))
                observables.push_back({candidate.id, candidate.position, 1});
        if (playerTarget.active)
            observables.push_back({playerTargetId, playerCenter(), 1});
        perceptionComponent->tick(
            tickSeconds, observables,
            [this](core::Vec3 from, core::Vec3 to) { return lineOfSight(from, to); }, eye, facing);

        reactionRemaining = std::max(0.f, reactionRemaining - tickSeconds);
        velocity = {};
        fireRequested = false;

        (void)runner->tick(tickSeconds);

        world.step(velocity, false);

        const auto movedFeet = world.state().feet;
        const core::Vec3 movedEye{movedFeet.x, movedFeet.y + 1.6f, movedFeet.z};
        if (fireRequested && currentTarget != 0 && isAliveTarget(currentTarget))
            events = fireAt(movedEye);
        else
            events = combat.tick(world, movedEye, {0, 0, -1}, false, false, tickSeconds);
    }

    BotState deriveState(core::Vec3 eye) const {
        if (sceneTargets && std::none_of(combat.targets().begin(), combat.targets().end(),
                                         [](const auto &target) { return target.alive; }))
            return BotState::Defeated;
        if (currentTarget == 0)
            return BotState::Idle;
        const float targetDistance = distance(world.state().feet, lastSeen);
        if (!visibleStillTarget(eye))
            return BotState::Navigate;
        if (targetDistance > config.engageDistance)
            return BotState::Navigate;
        return BotState::Engage;
    }

    BotFrame advance(float seconds) {
        if (!std::isfinite(seconds) || seconds < 0 || seconds > .25f)
            throw std::invalid_argument("bot advance requires finite delta in [0, .25]");
        accumulator += seconds;
        if (accumulator > .25f)
            accumulator = .25f;
        events = {};
        frameHits = 0;
        frameDamage = 0;
        while (accumulator >= tickSeconds) {
            tick();
            accumulator -= tickSeconds;
        }
        const auto feet = world.state().feet;
        const core::Vec3 eye{feet.x, feet.y + 1.6f, feet.z};
        BotFrame frame{feet,
                       deriveState(eye),
                       currentTarget,
                       reactionRemaining,
                       combat.weapon(),
                       combat.targets(),
                       events,
                       frameHits,
                       frameDamage};
        frame.shots = events.shots;
        if (playerTarget.active) {
            const auto center = playerCenter();
            frame.playerDistance = distance(eye, center);
            frame.playerVisible = canSee(eye, Candidate{playerTargetId, center});
        }
        if (frame.shots == 0) {
            if (!playerTarget.active)
                frame.notFiring = "player-inactive";
            else if (currentTarget == 0)
                frame.notFiring = "no-target";
            else if (currentTarget != playerTargetId)
                frame.notFiring = "targeting-scene-target";
            else if (reactionRemaining > 0)
                frame.notFiring = "reaction-delay";
            else if (!frame.playerVisible)
                frame.notFiring = "no-line-of-sight";
            else if (frame.playerDistance > config.engageDistance)
                frame.notFiring = "closing-in";
            else
                frame.notFiring = "tree-not-firing";
        }
        return frame;
    }

    void reset() {
        world.reset();
        combat.reset();
        blackboard = std::make_unique<ai::Blackboard>(blackboardAsset);
        seedBlackboard();
        perceptionComponent = std::make_unique<ai::PerceptionComponent>(perception);
        perceptionComponent->setTeam(0);
        runner = std::make_unique<ai::BehaviorTreeRunner>(treeAsset, *blackboard, makeContext(),
                                                          treeAssetPath);
        currentTarget = 0;
        lastSeen = {};
        facing = {0, 0, -1};
        velocity = {};
        fireRequested = false;
        reactionRemaining = 0;
        accumulator = 0;
        shotSequence = 0;
        events = {};
    }
};

Bot::Bot(std::span<const scene::Entity> entities, const navigation::NavigationSystem &navigation,
         core::Vec3 spawn, const BotConfig &config, const scene::WeaponComponent &weapon,
         ai::BehaviorTreeAsset tree, ai::BlackboardAsset blackboard,
         std::string behaviorTreeAssetPath, bool engageSceneTargets) {
    impl = std::make_unique<Impl>(entities, navigation, spawn, config, weapon, std::move(tree),
                                  std::move(blackboard), std::move(behaviorTreeAssetPath),
                                  engageSceneTargets);
}
Bot::~Bot() = default;
void Bot::setPlayerTarget(BotPlayerTarget target) {
    impl->setPlayerTarget(target);
}

BotFrame Bot::advance(float seconds) {
    return impl->advance(seconds);
}
void Bot::reset() {
    impl->reset();
}
const ai::Blackboard *Bot::blackboard() const noexcept {
    return impl->blackboard.get();
}
const ai::BehaviorTreeDebugState &Bot::debug() const noexcept {
    return impl->runner ? impl->runner->debug() : impl->emptyDebug;
}

} // namespace fps::gameplay
