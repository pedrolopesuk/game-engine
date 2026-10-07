#include "engine/audio/audio-system.hpp"
#include "engine/audio/spatial-audio.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

std::shared_ptr<const fps::resources::AudioClip> clip(double duration = .01) {
    auto value = std::make_shared<fps::resources::AudioClip>();
    value->sampleRate = 48000;
    value->channels = 1;
    value->frameCount = static_cast<std::uint64_t>(value->sampleRate * duration);
    value->durationSeconds = duration;
    value->pcm.assign(static_cast<std::size_t>(value->frameCount), 8192);
    return value;
}
} // namespace

int main() {
    try {
        using namespace fps::audio;
        AudioSystem system(false);
        require(system.initialized() && !system.status().available &&
                    system.status().diagnostic.find("disabled") != std::string::npos,
                "disabled/headless initialization must be a safe initialized state");
        auto invalidClip = std::make_shared<fps::resources::AudioClip>(*clip());
        invalidClip->channels = 2;
        require(
            !system.play(invalidClip),
            "runtime must reject an AudioClip whose metadata violates the mono playback contract");

        const auto longClip = clip(1);
        auto playing = system.play(longClip, {.gain = .5f, .loop = true});
        require(playing && system.state(playing.handle) == PlaybackState::Playing,
                "looping playback must allocate a bounded generation-checked handle");
        require(system.pause(playing.handle) &&
                    system.state(playing.handle) == PlaybackState::Paused &&
                    system.resume(playing.handle) &&
                    system.state(playing.handle) == PlaybackState::Playing,
                "pause and resume must control the same live playback");
        system.setMasterGain(.25f);
        require(system.masterGain() == .25f, "master gain must retain its validated value");
        system.setListener({.position = {0, 0, 0}, .forward = {0, 0, -1}, .up = {0, 1, 0}});
        system.update(.25f);
        require(system.state(playing.handle) == PlaybackState::Playing,
                "looping playback must remain active after crossing its duration");
        require(system.stop(playing.handle) &&
                    system.state(playing.handle) == PlaybackState::Stopped,
                "stop must end playback and preserve queryable terminal state");

        auto completed = system.playOneShot(clip(), {0, 0, -2}, .75f);
        require(completed && system.state(completed.handle) == PlaybackState::Playing,
                "one-shot positional playback must start with its requested per-playback gain");
        system.update(.011f);
        require(system.state(completed.handle) == PlaybackState::Completed,
                "finite one-shot playback must report completion without an audio device");
        require(!system.stop(completed.handle), "completed playback must not be stoppable");

        std::array<PlaybackHandle, AudioSystem::maximumVoices> handles{};
        for (auto &handle : handles) {
            auto result = system.play(longClip, {.loop = true});
            require(static_cast<bool>(result),
                    "voice pool must allocate each configured voice exactly once");
            handle = result.handle;
        }
        const auto stale = handles[0];
        const auto stolen = system.play(longClip, {.loop = true});
        require(
            stolen && stolen.handle.voice == stale.voice &&
                stolen.handle.generation != stale.generation &&
                system.state(stale) == PlaybackState::Invalid && !system.stop(stale),
            "equal-priority voice stealing must select the oldest voice and invalidate its handle");
        require(system.pause(stolen.handle), "a live voice can be paused");
        const auto protectedVoice = system.play(longClip, {.priority = 100, .loop = true});
        require(protectedVoice && system.state(stolen.handle) == PlaybackState::Paused,
                "paused voices must not be stolen, even by higher-priority requests");
        system.stopAll();

        const auto near = spatialAttenuation({0, 0, 0}, {0, 0, -1}, {0, 1, 0}, {0, 0, -1}, 2, 8);
        const auto mid = spatialAttenuation({0, 0, 0}, {0, 0, -1}, {0, 1, 0}, {0, 0, -4}, 2, 8);
        const auto far = spatialAttenuation({0, 0, 0}, {0, 0, -1}, {0, 1, 0}, {0, 0, -8}, 2, 8);
        const auto right = spatialAttenuation({0, 0, 0}, {0, 0, -1}, {0, 1, 0}, {3, 0, 0}, 1, 8);
        const auto turned = spatialAttenuation({0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 3}, 1, 8);
        require(near.gain == 1 && mid.gain == .5f && far.gain == 0,
                "inverse-distance attenuation must clamp at minimum and maximum distances");
        const auto linear = spatialAttenuation({0, 0, 0}, {0, 0, -1}, {0, 1, 0}, {0, 0, -5}, 2, 8,
                                               AttenuationCurve::Linear);
        require(std::abs(linear.gain - .5f) < 1e-6f,
                "linear attenuation must reach half gain halfway through its configured range");
        require(std::abs(right.pan - 1) < 1e-6f && std::abs(turned.pan - 1) < 1e-6f &&
                    std::abs(mid.pan) < 1e-6f,
                "panning must follow listener orientation and center sources ahead");
        const auto centeredGain = stereoGains(.5f, .25f, {.gain = .5f, .pan = 0});
        const auto rightGain = stereoGains(.5f, .25f, {.gain = 1, .pan = 1});
        require(std::abs(centeredGain.left - .04419417f) < 1e-6f &&
                    std::abs(centeredGain.right - centeredGain.left) < 1e-6f &&
                    rightGain.left == 0 && rightGain.right == .125f,
                "per-voice/master gains and equal-power stereo pan must combine deterministically");

        bool invalidGainRejected = false;
        try {
            system.setMasterGain(5);
        } catch (const std::invalid_argument &) {
            invalidGainRejected = true;
        }
        require(invalidGainRejected, "invalid master gain must be rejected explicitly");
        const auto invalid = system.play(longClip, {.gain = -1});
        require(!invalid && !invalid.diagnostic.empty(),
                "invalid per-playback gain must be rejected with a diagnostic");
        const auto invalidPriority = system.play(longClip, {.priority = 101});
        require(!invalidPriority && !invalidPriority.diagnostic.empty(),
                "out-of-range voice priority must fail with a diagnostic");

        AudioSystem priorityMixer(false);
        std::array<PlaybackHandle, AudioSystem::maximumVoices> prioritized{};
        for (std::size_t index = 0; index < prioritized.size(); ++index) {
            auto result =
                priorityMixer.play(longClip, {.priority = index == 0 ? -10 : 50, .loop = true});
            require(static_cast<bool>(result), "priority fixture voices must allocate");
            prioritized[index] = result.handle;
        }
        const auto prioritySteal = priorityMixer.play(longClip, {.priority = 0, .loop = true});
        require(prioritySteal && prioritySteal.handle.voice == prioritized[0].voice &&
                    priorityMixer.state(prioritized[0]) == PlaybackState::Invalid,
                "voice stealing must choose the lowest eligible priority before age");
        const auto rejectedPriority = priorityMixer.play(longClip, {.priority = -1, .loop = true});
        require(!rejectedPriority && !rejectedPriority.diagnostic.empty(),
                "a low-priority request must not steal higher-priority active voices");

        AudioSystem mixer(false);
        bool invalidBusGainRejected = false;
        try {
            mixer.setBusGain(AudioBus::Ambient, 5);
        } catch (const std::invalid_argument &) {
            invalidBusGainRejected = true;
        }
        require(invalidBusGainRejected, "invalid per-bus gain must be rejected explicitly");
        mixer.setBusGain(AudioBus::Master, .5f);
        mixer.setBusGain(AudioBus::Sfx, .5f);
        mixer.setBusGain(AudioBus::Ambient, 0);
        auto sfx = mixer.play(clip(1), {.bus = AudioBus::Sfx, .loop = true});
        auto ambient = mixer.play(clip(1), {.bus = AudioBus::Ambient, .loop = true});
        require(sfx && ambient, "headless mixer must allocate voices on both routed buses");
        std::array<float, 8> rendered{};
        mixer.renderOffline(rendered);
        const float expectedRoutedSample = .25f * .5f * .5f / std::sqrt(2.f);
        require(std::abs(rendered[0] - expectedRoutedSample) < 1e-6f &&
                    std::abs(rendered[1] - expectedRoutedSample) < 1e-6f,
                "offline mixer must apply leaf and master gains with equal-power center pan");
        mixer.setBusGain(AudioBus::Sfx, 0);
        mixer.setBusGain(AudioBus::Ambient, .5f);
        mixer.renderOffline(rendered);
        const float expectedAmbientSample = .25f * .5f * .5f / std::sqrt(2.f);
        require(std::abs(rendered[0] - expectedAmbientSample) < 1e-6f,
                "changing bus gains must affect only voices routed through that bus");
        require(mixer.state(sfx.handle) == PlaybackState::Playing &&
                    mixer.state(ambient.handle) == PlaybackState::Playing,
                "offline rendering must advance the same active voice state");
        require(std::all_of(rendered.begin(), rendered.end(),
                            [](float sample) { return std::abs(sample) <= 1.f; }),
                "offline mixer output must never clip beyond [-1, 1]");
        require(rendered[0] == rendered[2], "fixed-input offline rendering must be deterministic");
        bool oddOutputRejected = false;
        try {
            std::array<float, 3> malformed{};
            mixer.renderOffline(malformed);
        } catch (const std::invalid_argument &) {
            oddOutputRejected = true;
        }
        require(oddOutputRejected, "offline rendering must reject incomplete stereo frames");
        mixer.stopAll();
        mixer.setBusGain(AudioBus::Master, 1);
        mixer.setBusGain(AudioBus::Sfx, 1);
        for (std::size_t index = 0; index < AudioSystem::maximumVoices; ++index)
            require(static_cast<bool>(mixer.play(clip(1), {.gain = 4, .loop = true})),
                    "mixer should fill its bounded voice pool for clipping coverage");
        std::array<float, 2> clipped{};
        mixer.renderOffline(clipped);
        require(clipped[0] == 1.f && clipped[1] == 1.f,
                "summed mixer output must clamp over-range samples to prevent clipping");
        system.shutdown();
        require(!system.initialized() && !system.play(longClip),
                "shutdown must release playback and reject future play requests safely");
        std::cout << "Headless audio playback state, voice bounds and spatial math passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
