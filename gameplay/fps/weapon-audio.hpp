#pragma once

#include "engine/audio/audio-system.hpp"
#include "gameplay/fps/weapon-feedback.hpp"

#include <array>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace fps::resources {
class ResourceManager;
}

namespace fps::gameplay {

// CC0 weapon sound set (third-party/weapon-audio, LICENSES.md) keyed by SoundCue, with up to three
// variations per cue picked round-robin. Missing files are reported, never fatal: the cue is
// simply silent. Shared by the sandbox and editor Play.
class WeaponAudio {
  public:
    // Project-relative clip paths for a cue (1..3 variations).
    static std::vector<std::string> clipPaths(SoundCue cue);

    // Loads every cue; returns a diagnostic line per missing/invalid clip.
    std::vector<std::string> load(resources::ResourceManager &resources);
    bool loaded(SoundCue cue) const;
    // Plays each request; handles of started voices are appended to `active`.
    void play(audio::AudioSystem &audio, std::span<const SoundRequest> requests,
              std::vector<audio::PlaybackHandle> &active);

  private:
    std::array<std::vector<std::shared_ptr<const resources::AudioClip>>,
               static_cast<std::size_t>(SoundCue::Count)>
        clips;
    std::array<std::size_t, static_cast<std::size_t>(SoundCue::Count)> next{};
};

} // namespace fps::gameplay
