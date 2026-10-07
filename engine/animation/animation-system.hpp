#pragma once

#include "engine/resources/mesh.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fps::animation {

struct PlaybackSettings {
    std::string clip;
    float speed = 1;
    bool loop = true;
};

struct PlaybackState {
    float time = 0;
    float speed = 1;
    bool loop = true;
    bool paused = false;
    bool stopped = false;
};

// Runtime playback is transient and keyed by stable scene entity ID. Mesh snapshots are retained
// while active; no renderer or graphics API type crosses this boundary.
class AnimationSystem {
  public:
    void play(std::uint64_t entity, std::shared_ptr<const resources::Mesh> mesh,
              const PlaybackSettings &settings);
    bool pause(std::uint64_t entity, bool paused);
    bool stop(std::uint64_t entity);
    void remove(std::uint64_t entity);
    void advance(double deltaSeconds);
    std::optional<PlaybackState> state(std::uint64_t entity) const;
    std::vector<resources::MeshVertex> deform(std::uint64_t entity) const;

  private:
    struct ActivePlayback {
        std::shared_ptr<const resources::Mesh> mesh;
        std::size_t clip = 0;
        PlaybackState state;
    };
    std::unordered_map<std::uint64_t, ActivePlayback> active;
};

std::vector<core::Mat4> skinMatrices(const resources::Mesh &mesh,
                                     const resources::AnimationClip &clip, float time);
std::vector<resources::MeshVertex> deformMesh(const resources::Mesh &mesh,
                                              const resources::AnimationClip &clip, float time);

} // namespace fps::animation
