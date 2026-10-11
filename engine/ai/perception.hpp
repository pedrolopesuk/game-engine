#pragma once

// AI Perception: sight (radius, lose-sight radius, peripheral cone, line-of-sight trace),
// hearing (noise events with loudness + range) and a damage sense. Stimuli age and are forgotten
// after a configured time; results are written to a Blackboard through configurable keys.

#include "engine/ai/blackboard.hpp"
#include "engine/core/camera.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace fps::ai {

struct PerceptionSettings {
    bool sightEnabled = true;
    float sightRadius = 30;
    float loseSightRadius = 40;            // once seen, a target stays known up to this distance
    float peripheralHalfAngleDegrees = 60; // half angle of the vision cone (0..180)
    bool hearingEnabled = true;
    float hearingRange = 40;
    bool damageSenseEnabled = true;
    float damageSenseRange = 60;
    float forgetTime = 5; // seconds a stimulus stays known without being re-perceived
};

// A perceivable actor. Targets are observables whose team differs from the observer's team.
struct Observable {
    std::uint64_t entity = 0;
    core::Vec3 position{};
    int team = 0;
};

struct NoiseEvent {
    core::Vec3 location{};
    float loudness = 1; // 0..1; 1 is a rifle shot, smaller values are quieter
    float range = 0;    // 0 = hearingRange * loudness, otherwise an explicit radius
    std::uint64_t instigator = 0;
};

struct Stimulus {
    std::uint64_t source = 0;
    core::Vec3 location{};
    float age = 0;
    float strength = 0;
};

class PerceptionComponent {
  public:
    explicit PerceptionComponent(PerceptionSettings settings = {});

    int team() const noexcept;
    void setTeam(int team) noexcept;

    // Advances the component one fixed step. `lineOfSight(from, to)` must report whether the path
    // is clear (no blocking geometry); `forward` is the observer's world-space facing direction.
    void tick(float deltaSeconds, std::span<const Observable> observables,
              const std::function<bool(core::Vec3, core::Vec3)> &lineOfSight, core::Vec3 position,
              core::Vec3 forward);

    void reportNoise(const NoiseEvent &event, core::Vec3 listenerPosition);
    void reportDamage(std::uint64_t source, core::Vec3 location, float amount);

    bool hasTarget() const;
    std::optional<Stimulus> bestTarget() const;

    void writeToBlackboard(Blackboard &blackboard, std::string_view targetKey,
                           std::string_view locationKey, std::string_view hasTargetKey) const;

    const std::vector<Stimulus> &stimuli() const noexcept;

  private:
    PerceptionSettings settings_;
    int team_ = 0;
    std::vector<Stimulus> stimuli_;
    Stimulus *find(std::uint64_t source) noexcept;
    void remember(std::uint64_t source, core::Vec3 location, float strength);
    void age(float deltaSeconds);
};

} // namespace fps::ai
