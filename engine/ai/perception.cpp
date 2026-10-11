#include "engine/ai/perception.hpp"

#include <algorithm>
#include <cmath>

namespace fps::ai {
namespace {

float distance(core::Vec3 a, core::Vec3 b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

float dot(core::Vec3 a, core::Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

core::Vec3 normalized(core::Vec3 value) {
    const float length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    if (length <= 1e-6f)
        return {};
    return {value.x / length, value.y / length, value.z / length};
}

} // namespace

PerceptionComponent::PerceptionComponent(PerceptionSettings settings) : settings_(settings) {}

int PerceptionComponent::team() const noexcept {
    return team_;
}
void PerceptionComponent::setTeam(int team) noexcept {
    team_ = team;
}

Stimulus *PerceptionComponent::find(std::uint64_t source) noexcept {
    for (auto &stimulus : stimuli_)
        if (stimulus.source == source)
            return &stimulus;
    return nullptr;
}

void PerceptionComponent::remember(std::uint64_t source, core::Vec3 location, float strength) {
    if (auto *existing = find(source)) {
        existing->location = location;
        existing->age = 0;
        existing->strength = std::max(existing->strength, strength);
        return;
    }
    stimuli_.push_back({source, location, 0, strength});
}

void PerceptionComponent::age(float deltaSeconds) {
    for (auto &stimulus : stimuli_)
        stimulus.age += deltaSeconds;
    stimuli_.erase(std::remove_if(stimuli_.begin(), stimuli_.end(),
                                  [&](const Stimulus &stimulus) {
                                      return stimulus.age > settings_.forgetTime;
                                  }),
                   stimuli_.end());
}

void PerceptionComponent::tick(float deltaSeconds, std::span<const Observable> observables,
                               const std::function<bool(core::Vec3, core::Vec3)> &lineOfSight,
                               core::Vec3 position, core::Vec3 forward) {
    age(deltaSeconds);
    if (!settings_.sightEnabled)
        return;

    const float forwardLength = dot(forward, forward);
    const auto forwardNormal = forwardLength > 1e-12f ? normalized(forward) : core::Vec3{};
    const float halfAngleRadians = settings_.peripheralHalfAngleDegrees * 0.0174532925f;
    const float coneCosine = std::cos(halfAngleRadians);

    for (const auto &observable : observables) {
        if (observable.team == team_)
            continue;
        const float range = distance(position, observable.position);
        const bool alreadyKnown = find(observable.entity) != nullptr;
        const float effectiveRadius =
            alreadyKnown ? settings_.loseSightRadius : settings_.sightRadius;
        if (range > effectiveRadius)
            continue;
        // Peripheral cone test; a zero forward vector means "looks in all directions".
        if (forwardLength > 1e-12f) {
            const auto direction =
                normalized({observable.position.x - position.x, observable.position.y - position.y,
                            observable.position.z - position.z});
            if (dot(forwardNormal, direction) < coneCosine)
                continue;
        }
        if (lineOfSight && !lineOfSight(position, observable.position))
            continue;
        remember(observable.entity, observable.position, 1);
    }
}

void PerceptionComponent::reportNoise(const NoiseEvent &event, core::Vec3 listenerPosition) {
    if (!settings_.hearingEnabled)
        return;
    const float loudness = std::clamp(event.loudness, 0.f, 1.f);
    const float radius = event.range > 0 ? event.range : settings_.hearingRange * loudness;
    if (distance(listenerPosition, event.location) > radius)
        return;
    // Noise reveals the instigator's position; a cue without an instigator is not a target.
    if (event.instigator != 0)
        remember(event.instigator, event.location, loudness);
}

void PerceptionComponent::reportDamage(std::uint64_t source, core::Vec3 location, float amount) {
    (void)amount;
    if (!settings_.damageSenseEnabled || source == 0)
        return;
    remember(source, location, 1);
}

bool PerceptionComponent::hasTarget() const {
    return bestTarget().has_value();
}

std::optional<Stimulus> PerceptionComponent::bestTarget() const {
    const auto candidate = std::max_element(
        stimuli_.begin(), stimuli_.end(),
        [](const Stimulus &a, const Stimulus &b) { return a.strength < b.strength; });
    if (candidate == stimuli_.end())
        return std::nullopt;
    return *candidate;
}

void PerceptionComponent::writeToBlackboard(Blackboard &blackboard, std::string_view targetKey,
                                            std::string_view locationKey,
                                            std::string_view hasTargetKey) const {
    const auto target = bestTarget();
    blackboard.setEntity(targetKey, target ? target->source : 0);
    blackboard.setVector(locationKey, target ? target->location : core::Vec3{});
    blackboard.setBool(hasTargetKey, target.has_value());
}

const std::vector<Stimulus> &PerceptionComponent::stimuli() const noexcept {
    return stimuli_;
}

} // namespace fps::ai
