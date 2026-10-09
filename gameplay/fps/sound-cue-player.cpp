#include "gameplay/fps/sound-cue-player.hpp"

#include "engine/resources/resource-manager.hpp"

#include <algorithm>
#include <cmath>

namespace fps::gameplay {

SoundCuePlayer::SoundCuePlayer(std::uint32_t seed) : state(seed ? seed : 1u) {}

float SoundCuePlayer::random(float low, float high) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    const float unit = static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
    return high > low ? low + (high - low) * unit : low;
}

std::vector<std::string> SoundCuePlayer::load(resources::ResourceManager &resources,
                                              std::shared_ptr<const GameplayContent> library) {
    content = std::move(library);
    std::vector<std::string> diagnostics;
    clips.assign(content ? content->cueCount() : 0, {});
    next.assign(clips.size(), 0);
    for (std::size_t index = 0; index < clips.size(); ++index) {
        const auto handle = static_cast<std::uint32_t>(index + 1);
        const auto *cue = content->cue(handle);
        for (const auto &path : cue->clips) {
            const auto clip = resources.loadAudio(path);
            if (clip)
                clips[index].push_back(clip.data);
            else
                diagnostics.push_back(content->cuePath(handle) + ": " + path + ": " +
                                      clip.info.diagnostic.describe());
        }
    }
    return diagnostics;
}

bool SoundCuePlayer::loaded(std::uint32_t cue) const {
    return cue != 0 && cue <= clips.size() && !clips[cue - 1].empty();
}

std::optional<SoundCuePlayer::Resolved> SoundCuePlayer::resolve(const SoundRequest &request) {
    if (!loaded(request.cue))
        return std::nullopt;
    const auto *cue = content->cue(request.cue);
    auto &variations = clips[request.cue - 1];
    Resolved resolved;
    if (cue->selection == scene::CueSelection::Random)
        resolved.clip = std::min(variations.size() - 1,
                                 static_cast<std::size_t>(random(0, 1) * variations.size()));
    else
        resolved.clip = next[request.cue - 1]++ % variations.size();
    auto &options = resolved.options;
    options.position = request.position;
    options.gain = std::clamp(random(cue->volume.min, cue->volume.max) * request.gain, 0.f, 4.f);
    options.pitch = std::clamp(random(cue->pitch.min, cue->pitch.max) * request.pitch, .5f, 2.f);
    options.minimumDistance = cue->minimumDistance;
    options.maximumDistance = cue->maximumDistance;
    options.attenuationCurve = cue->attenuation == scene::CueAttenuation::Linear
                                   ? audio::AttenuationCurve::Linear
                                   : audio::AttenuationCurve::InverseDistance;
    options.bus =
        cue->bus == scene::CueBus::Ambient ? audio::AudioBus::Ambient : audio::AudioBus::Sfx;
    options.priority = cue->priority;
    options.spatial = cue->spatial;
    return resolved;
}

void SoundCuePlayer::play(audio::AudioSystem &audio, std::span<const SoundRequest> requests,
                          std::vector<audio::PlaybackHandle> &active) {
    for (const auto &request : requests) {
        const auto resolved = resolve(request);
        if (!resolved)
            continue;
        const auto played = audio.play(clips[request.cue - 1][resolved->clip], resolved->options);
        if (played)
            active.push_back(played.handle);
    }
}

} // namespace fps::gameplay
