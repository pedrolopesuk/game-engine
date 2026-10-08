#include "gameplay/fps/weapon-audio.hpp"

#include "engine/resources/resource-manager.hpp"

namespace fps::gameplay {
namespace {

constexpr const char *folder = "third-party/weapon-audio/";

std::vector<std::string> variations(const char *stem, int count) {
    std::vector<std::string> paths;
    for (int i = 1; i <= count; ++i)
        paths.push_back(std::string(folder) + stem + "-0" + std::to_string(i) + ".wav");
    return paths;
}

} // namespace

std::vector<std::string> WeaponAudio::clipPaths(SoundCue cue) {
    switch (cue) {
    case SoundCue::Shot:
        return variations("rifle-shot", 2);
    case SoundCue::DryFire:
        return {std::string(folder) + "dry-fire.wav"};
    case SoundCue::MagOut:
        return {std::string(folder) + "reload-mag-out.wav"};
    case SoundCue::MagIn:
        return {std::string(folder) + "reload-mag-in.wav"};
    case SoundCue::Bolt:
        return {std::string(folder) + "reload-bolt.wav"};
    case SoundCue::ImpactConcrete:
        return variations("impact-concrete", 3);
    case SoundCue::ImpactWood:
        return variations("impact-wood", 3);
    case SoundCue::ImpactMetal:
        return variations("impact-metal", 3);
    case SoundCue::ImpactTarget:
        return variations("impact-target", 3);
    case SoundCue::ShellCasing:
        return variations("shell-casing", 3);
    case SoundCue::GlassBreak:
        return variations("glass-break", 3);
    case SoundCue::WoodBreak:
        return variations("wood-break", 3);
    case SoundCue::ConcreteBreak:
        return variations("concrete-break", 3);
    case SoundCue::Count:
        break;
    }
    return {};
}

std::vector<std::string> WeaponAudio::load(resources::ResourceManager &resources) {
    std::vector<std::string> diagnostics;
    for (std::size_t cue = 0; cue < clips.size(); ++cue) {
        clips[cue].clear();
        next[cue] = 0;
        for (const auto &path : clipPaths(static_cast<SoundCue>(cue))) {
            const auto clip = resources.loadAudio(path);
            if (clip)
                clips[cue].push_back(clip.data);
            else
                diagnostics.push_back(path + ": " + clip.info.diagnostic.describe());
        }
    }
    return diagnostics;
}

bool WeaponAudio::loaded(SoundCue cue) const {
    const auto index = static_cast<std::size_t>(cue);
    return index < clips.size() && !clips[index].empty();
}

void WeaponAudio::play(audio::AudioSystem &audio, std::span<const SoundRequest> requests,
                       std::vector<audio::PlaybackHandle> &active) {
    for (const auto &request : requests) {
        const auto index = static_cast<std::size_t>(request.cue);
        if (index >= clips.size() || clips[index].empty())
            continue;
        const auto &clip = clips[index][next[index]++ % clips[index].size()];
        // The player's own gun is the loudest, most important voice; casings the least.
        const bool breaking = request.cue == SoundCue::GlassBreak ||
                              request.cue == SoundCue::WoodBreak ||
                              request.cue == SoundCue::ConcreteBreak;
        const int priority = request.cue == SoundCue::Shot          ? 20
                             : breaking                             ? 10
                             : request.cue == SoundCue::ShellCasing ? -10
                                                                    : 0;
        const auto played = audio.play(clip, {.position = request.position,
                                              .gain = request.gain,
                                              .minimumDistance = 1.5f,
                                              .maximumDistance = 60,
                                              .bus = audio::AudioBus::Sfx,
                                              .priority = priority,
                                              .spatial = request.spatial,
                                              .pitch = request.pitch});
        if (played)
            active.push_back(played.handle);
    }
}

} // namespace fps::gameplay
