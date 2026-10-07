#include "gameplay/fps/bot.hpp"

#include "engine/core/timing.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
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
    const navigation::NavigationSystem &navigation;
    physics::World world;
    Combat combat;
    std::vector<Candidate> candidates;
    navigation::PathResult path;
    navigation::PathFollowState follow;
    BotState state = BotState::Idle;
    std::uint32_t target = 0;
    core::Vec3 lastSeen{};
    float reactionRemaining = 0;
    float accumulator = 0;
    std::uint32_t shotSequence = 0;
    CombatEvents events;

    Impl(std::span<const scene::Entity> entities, const navigation::NavigationSystem &navigation,
         core::Vec3 spawn, const BotConfig &config, const scene::WeaponComponent &weapon)
        : config(config), navigation(navigation),
          world(entities, {{spawn.x, spawn.y, spawn.z}, 9.81f, 5}),
          combat(weapon, targetStates(entities)) {
        validate(config);
        if (!finite(spawn))
            throw std::invalid_argument("bot spawn must be finite");
        for (const auto &entity : entities)
            if (entity.collider.target != 0)
                candidates.push_back({entity.collider.target,
                                      {entity.transform.position.x, entity.transform.position.y,
                                       entity.transform.position.z}});
        if (candidates.empty())
            throw std::invalid_argument("bot requires at least one damageable scene target");
    }

    bool canSee(core::Vec3 eye, const Candidate &candidate) const {
        const auto offset = core::Vec3{candidate.position.x - eye.x, candidate.position.y - eye.y,
                                       candidate.position.z - eye.z};
        const float range = distance(eye, candidate.position);
        if (range > config.perceptionRange || range <= .001f)
            return false;
        const core::Vec3 direction{offset.x / range, offset.y / range, offset.z / range};
        const auto hit = world.raycast(eye, direction, range + .05f, physics::QueryFilter{});
        return hit && hit->target == candidate.id;
    }

    void tick() {
        if (state == BotState::Defeated)
            return;
        const auto feet = world.state().feet;
        const core::Vec3 eye{feet.x, feet.y + 1.6f, feet.z};
        auto visible = candidates.end();
        float nearestVisible = std::numeric_limits<float>::max();
        for (auto candidate = candidates.begin(); candidate != candidates.end(); ++candidate) {
            const auto found =
                std::find_if(combat.targets().begin(), combat.targets().end(),
                             [&](const auto &item) { return item.id == candidate->id; });
            const float candidateDistance = distance(eye, candidate->position);
            if (found != combat.targets().end() && found->alive &&
                candidateDistance < nearestVisible && canSee(eye, *candidate)) {
                visible = candidate;
                nearestVisible = candidateDistance;
            }
        }
        if (visible != candidates.end()) {
            if (target != visible->id) {
                target = visible->id;
                reactionRemaining = config.reactionSeconds;
                path = {};
                follow = {};
            }
            lastSeen = visible->position;
        }

        if (target == 0) {
            state = BotState::Idle;
            world.step({}, false);
            return;
        }
        const float targetDistance = distance(feet, lastSeen);
        if (!visibleStillTarget(eye)) {
            state = BotState::Navigate;
        } else if (targetDistance > config.engageDistance) {
            state = BotState::Navigate;
        } else {
            state = BotState::Engage;
        }

        core::Vec3 velocity{};
        if (state == BotState::Navigate) {
            if (!path || path.points.empty() || follow.complete) {
                path = navigation.findPath(feet, {lastSeen.x, feet.y, lastSeen.z});
                follow = {};
            }
            // Path following supplies a desired position; Jolt remains the movement authority.
            if (path) {
                auto destination = navigation::NavigationSystem::followPath(
                    path, follow, feet, config.speed, tickSeconds);
                const float dx = destination.x - feet.x, dz = destination.z - feet.z;
                const float length = std::sqrt(dx * dx + dz * dz);
                if (length > .001f)
                    velocity = {dx / length * config.speed, 0, dz / length * config.speed};
            }
        } else if (state == BotState::Engage) {
            reactionRemaining = std::max(0.f, reactionRemaining - tickSeconds);
        }
        world.step(velocity, false);

        if (state == BotState::Engage && reactionRemaining <= 0 && visibleStillTarget(eye)) {
            const auto targetCandidate =
                std::find_if(candidates.begin(), candidates.end(),
                             [&](const auto &item) { return item.id == target; });
            const auto now = world.state().feet;
            const core::Vec3 origin{now.x, now.y + 1.6f, now.z};
            const auto delta = core::Vec3{targetCandidate->position.x - origin.x,
                                          targetCandidate->position.y - origin.y,
                                          targetCandidate->position.z - origin.z};
            const float length = distance(origin, targetCandidate->position);
            const float radians = config.aimErrorDegrees * 0.017453292519943295f;
            // A reproducible, bounded angular offset makes authored difficulty deterministic.
            const float phase = static_cast<float>((shotSequence++ * 37u + target * 13u) % 360u) *
                                0.017453292519943295f;
            const core::Vec3 aim{delta.x / length + std::sin(phase) * std::sin(radians),
                                 delta.y / length + std::cos(phase) * std::sin(radians),
                                 delta.z / length};
            const float aimLength = std::sqrt(aim.x * aim.x + aim.y * aim.y + aim.z * aim.z);
            events = combat.tick(world, origin,
                                 {aim.x / aimLength, aim.y / aimLength, aim.z / aimLength}, true,
                                 false, tickSeconds);
        } else {
            events = combat.tick(world, {feet.x, feet.y + 1.6f, feet.z}, {0, 0, -1}, false, false,
                                 tickSeconds);
        }
        if (std::none_of(combat.targets().begin(), combat.targets().end(),
                         [](const auto &item) { return item.alive; }))
            state = BotState::Defeated;
    }

    bool visibleStillTarget(core::Vec3 eye) const {
        const auto candidate = std::find_if(candidates.begin(), candidates.end(),
                                            [&](const auto &item) { return item.id == target; });
        if (candidate == candidates.end())
            return false;
        const auto targetState = std::find_if(combat.targets().begin(), combat.targets().end(),
                                              [&](const auto &item) { return item.id == target; });
        return targetState != combat.targets().end() && targetState->alive &&
               canSee(eye, *candidate);
    }

    BotFrame advance(float seconds) {
        if (!std::isfinite(seconds) || seconds < 0 || seconds > .25f)
            throw std::invalid_argument("bot advance requires finite delta in [0, .25]");
        accumulator += seconds;
        if (accumulator > .25f)
            accumulator = .25f;
        events = {};
        while (accumulator >= tickSeconds) {
            tick();
            accumulator -= tickSeconds;
        }
        return {world.state().feet, state, target, reactionRemaining, combat.weapon(),
                combat.targets(),   events};
    }

    void reset() {
        world.reset();
        combat.reset();
        path = {};
        follow = {};
        state = BotState::Idle;
        target = 0;
        lastSeen = {};
        reactionRemaining = 0;
        accumulator = 0;
        shotSequence = 0;
        events = {};
    }
};

Bot::Bot(std::span<const scene::Entity> entities, const navigation::NavigationSystem &navigation,
         core::Vec3 spawn, const BotConfig &config, const scene::WeaponComponent &weapon) {
    impl = std::make_unique<Impl>(entities, navigation, spawn, config, weapon);
}
Bot::~Bot() = default;
BotFrame Bot::advance(float seconds) {
    return impl->advance(seconds);
}
void Bot::reset() {
    impl->reset();
}

} // namespace fps::gameplay
