#pragma once

#include "engine/audio/audio-system.hpp"
#include "gameplay/fps/gameplay-content.hpp"
#include "gameplay/fps/sound-cues.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fps::resources {
class ResourceManager;
}

namespace fps::gameplay {

// Plays Sound Cue assets (ADR 0048): each cue's .wav variations (round-robin or random), its
// volume/pitch ranges, attenuation distances/curve, bus, priority and spatialisation. Missing
// clips are reported, never fatal: the cue is simply silent. Shared by the sandbox and Play.
class SoundCuePlayer {
  public:
    explicit SoundCuePlayer(std::uint32_t seed = 0xA0D1'0001u);

    // Loads every clip of every cue in `content`; returns a diagnostic line per missing clip.
    std::vector<std::string> load(resources::ResourceManager &resources,
                                  std::shared_ptr<const GameplayContent> content);
    // True when the cue handle has at least one playable clip.
    bool loaded(std::uint32_t cue) const;
    // Plays each request; handles of started voices are appended to `active`.
    void play(audio::AudioSystem &audio, std::span<const SoundRequest> requests,
              std::vector<audio::PlaybackHandle> &active);
    // Voice settings a request resolves to (exposed for tests); nullopt for silent cues.
    struct Resolved {
        std::size_t clip = 0;
        audio::PlaybackOptions options;
    };
    std::optional<Resolved> resolve(const SoundRequest &request);

  private:
    float random(float low, float high);

    std::shared_ptr<const GameplayContent> content;
    std::vector<std::vector<std::shared_ptr<const resources::AudioClip>>> clips; // by handle-1
    std::vector<std::size_t> next;
    std::uint32_t state;
};

} // namespace fps::gameplay
