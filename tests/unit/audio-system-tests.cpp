#include "engine/audio/audio-system.hpp"
#include "engine/audio/spatial-audio.hpp"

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
        const auto full = system.play(longClip, {.loop = true});
        require(!full && full.diagnostic.find("32 active voices") != std::string::npos,
                "voice pool must reject playback beyond its hard bound with an actionable message");
        const auto stale = handles[0];
        require(system.stop(stale), "live handle must stop");
        const auto recycled = system.play(longClip, {.loop = true});
        require(recycled && recycled.handle.voice == stale.voice &&
                    recycled.handle.generation != stale.generation &&
                    system.state(stale) == PlaybackState::Invalid && !system.stop(stale),
                "a stale generation must not control a recycled voice");
        system.stopAll();

        const auto near = spatialAttenuation({0, 0, 0}, {0, 0, -1}, {0, 1, 0}, {0, 0, -1}, 2, 8);
        const auto mid = spatialAttenuation({0, 0, 0}, {0, 0, -1}, {0, 1, 0}, {0, 0, -4}, 2, 8);
        const auto far = spatialAttenuation({0, 0, 0}, {0, 0, -1}, {0, 1, 0}, {0, 0, -8}, 2, 8);
        const auto right = spatialAttenuation({0, 0, 0}, {0, 0, -1}, {0, 1, 0}, {3, 0, 0}, 1, 8);
        const auto turned = spatialAttenuation({0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 3}, 1, 8);
        require(near.gain == 1 && mid.gain == .5f && far.gain == 0,
                "inverse-distance attenuation must clamp at minimum and maximum distances");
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
