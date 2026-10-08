#include "engine/audio/audio-system.hpp"

#include "engine/audio/audio-backend.hpp"
#include "engine/audio/spatial-audio.hpp"
#include "engine/resources/resource-manager.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace fps::audio {
namespace {

bool finite(core::Vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool validGain(float gain) {
    return std::isfinite(gain) && gain >= 0 && gain <= 4;
}

} // namespace

struct AudioSystem::Impl {
    struct Voice {
        std::shared_ptr<const resources::AudioClip> clip;
        PlaybackOptions options;
        double cursor = 0;
        std::uint64_t generation = 0;
        std::uint64_t playSequence = 0;
        PlaybackState state = PlaybackState::Stopped;
    };

    mutable std::mutex mutex;
    std::array<Voice, AudioSystem::maximumVoices> voices;
    std::unique_ptr<detail::AudioBackend> backend;
    Listener listener;
    std::array<float, 3> busGains{1, 1, 1};
    std::uint64_t nextPlaySequence = 0;
    bool isInitialized = false;
    bool deviceActive = false;
    AudioStatus currentStatus;

    static void mixThunk(void *userData, float *output, std::uint32_t frames) noexcept {
        static_cast<Impl *>(userData)->mix(output, frames);
    }

    void mix(float *output, std::uint32_t frames) noexcept {
        if (!output)
            return;
        std::fill_n(output, static_cast<std::size_t>(frames) * 2, 0.f);
        std::unique_lock lock(mutex, std::try_to_lock);
        if (!lock.owns_lock())
            return;
        mixLocked(output, frames);
    }

    void mixLocked(float *output, std::uint32_t frames) noexcept {
        constexpr double outputRate = 48000;
        for (auto &voice : voices) {
            if (voice.state != PlaybackState::Playing || !voice.clip)
                continue;
            const auto &clip = *voice.clip;
            const double step =
                static_cast<double>(clip.sampleRate) / outputRate * voice.options.pitch;
            const auto spatial =
                voice.options.spatial
                    ? spatialAttenuation(listener.position, listener.forward, listener.up,
                                         voice.options.position, voice.options.minimumDistance,
                                         voice.options.maximumDistance,
                                         voice.options.attenuationCurve)
                    : SpatialAttenuation{};
            const auto bus = static_cast<std::size_t>(voice.options.bus);
            const float routeGain = bus == 0 ? busGains[0] : busGains[0] * busGains[bus];
            const auto gains = stereoGains(voice.options.gain, routeGain, spatial);
            for (std::uint32_t frame = 0; frame < frames; ++frame) {
                if (voice.cursor >= static_cast<double>(clip.frameCount)) {
                    if (voice.options.loop)
                        voice.cursor =
                            std::fmod(voice.cursor, static_cast<double>(clip.frameCount));
                    else {
                        voice.cursor = static_cast<double>(clip.frameCount);
                        voice.state = PlaybackState::Completed;
                        break;
                    }
                }
                // Linear interpolation between neighbouring frames: nearest-sample resampling of
                // 44.1 kHz clips to the 48 kHz device audibly aliases sharp transients.
                const auto sampleIndex = static_cast<std::size_t>(voice.cursor);
                const auto nextIndex = sampleIndex + 1 < clip.frameCount
                                           ? sampleIndex + 1
                                           : (voice.options.loop ? 0 : sampleIndex);
                const float fraction =
                    static_cast<float>(voice.cursor - static_cast<double>(sampleIndex));
                const float sample = (static_cast<float>(clip.pcm[sampleIndex]) * (1 - fraction) +
                                      static_cast<float>(clip.pcm[nextIndex]) * fraction) /
                                     32768.f;
                output[static_cast<std::size_t>(frame) * 2] += sample * gains.left;
                output[static_cast<std::size_t>(frame) * 2 + 1] += sample * gains.right;
                voice.cursor += step;
            }
        }
        const auto sampleCount = static_cast<std::size_t>(frames) * 2;
        for (std::size_t i = 0; i < sampleCount; ++i)
            output[i] = std::clamp(output[i], -1.f, 1.f);
    }
};

AudioSystem::AudioSystem(bool requestDevice) : impl(std::make_unique<Impl>()) {
    (void)initialize(requestDevice);
}

AudioSystem::~AudioSystem() {
    shutdown();
}

AudioStatus AudioSystem::initialize(bool requestDevice) {
    shutdown();
    impl->isInitialized = true;
    if (!requestDevice) {
        impl->currentStatus = {false, "audio output is disabled by configuration"};
        return impl->currentStatus;
    }
    impl->backend = detail::createAudioBackend();
    std::string diagnostic;
    impl->deviceActive = impl->backend->start(impl.get(), &Impl::mixThunk, diagnostic);
    impl->currentStatus = impl->deviceActive ? AudioStatus{true, "audio device initialized"}
                                             : AudioStatus{false, std::move(diagnostic)};
    if (!impl->deviceActive)
        impl->backend.reset();
    return impl->currentStatus;
}

void AudioSystem::shutdown() noexcept {
    if (!impl)
        return;
    if (impl->backend)
        impl->backend->stop();
    impl->backend.reset();
    std::lock_guard lock(impl->mutex);
    for (auto &voice : impl->voices) {
        voice.clip.reset();
        voice.cursor = 0;
        voice.state = PlaybackState::Stopped;
    }
    impl->deviceActive = false;
    impl->isInitialized = false;
    impl->currentStatus = {false, "audio system is shut down"};
}

bool AudioSystem::initialized() const noexcept {
    return impl->isInitialized;
}

const AudioStatus &AudioSystem::status() const noexcept {
    return impl->currentStatus;
}

PlayResult AudioSystem::play(std::shared_ptr<const resources::AudioClip> clip,
                             const PlaybackOptions &options) {
    if (!impl->isInitialized)
        return {{}, "audio system is not initialized; initialize it before playback"};
    if (!clip || clip->channels != 1 || clip->sampleRate < 8000 || clip->sampleRate > 192000 ||
        clip->frameCount == 0 || clip->frameCount != clip->pcm.size() ||
        !std::isfinite(clip->durationSeconds) || clip->durationSeconds <= 0 ||
        clip->durationSeconds > resources::AudioClip::maximumDurationSeconds)
        return {{}, "audio playback requires a valid, loaded AudioClip snapshot"};
    if (!validGain(options.gain) || !finite(options.position) || !std::isfinite(options.pitch) ||
        options.pitch < .5f || options.pitch > 2 || options.priority < minimumPriority ||
        options.priority > maximumPriority ||
        (options.bus != AudioBus::Master && options.bus != AudioBus::Sfx &&
         options.bus != AudioBus::Ambient) ||
        (options.attenuationCurve != AttenuationCurve::InverseDistance &&
         options.attenuationCurve != AttenuationCurve::Linear) ||
        (options.spatial &&
         (!std::isfinite(options.minimumDistance) || !std::isfinite(options.maximumDistance) ||
          options.minimumDistance <= 0 || options.maximumDistance <= options.minimumDistance)))
        return {{},
                "playback gain, position, priority, bus, attenuation curve or spatial distance "
                "range is invalid"};
    std::lock_guard lock(impl->mutex);
    for (std::size_t index = 0; index < impl->voices.size(); ++index) {
        auto &voice = impl->voices[index];
        if (voice.state == PlaybackState::Playing || voice.state == PlaybackState::Paused)
            continue;
        voice.clip = std::move(clip);
        voice.options = options;
        voice.cursor = 0;
        voice.generation = voice.generation == UINT64_MAX ? 1 : voice.generation + 1;
        voice.state = PlaybackState::Playing;
        voice.playSequence = ++impl->nextPlaySequence;
        return {{static_cast<std::uint32_t>(index), voice.generation}, {}};
    }
    auto victim = impl->voices.end();
    for (auto it = impl->voices.begin(); it != impl->voices.end(); ++it) {
        if (it->state != PlaybackState::Playing || it->options.priority > options.priority)
            continue;
        if (victim == impl->voices.end() || it->options.priority < victim->options.priority ||
            (it->options.priority == victim->options.priority &&
             it->playSequence < victim->playSequence))
            victim = it;
    }
    if (victim == impl->voices.end())
        return {{}, "audio voice pool is full; no playing voice has an eligible priority"};
    const auto index = static_cast<std::size_t>(victim - impl->voices.begin());
    victim->clip = std::move(clip);
    victim->options = options;
    victim->cursor = 0;
    victim->generation = victim->generation == UINT64_MAX ? 1 : victim->generation + 1;
    victim->state = PlaybackState::Playing;
    victim->playSequence = ++impl->nextPlaySequence;
    return {{static_cast<std::uint32_t>(index), victim->generation}, {}};
}

PlayResult AudioSystem::play(const resources::ResourceSnapshot<resources::AudioClip> &clip,
                             const PlaybackOptions &options) {
    if (!clip)
        return {{}, "audio resource is not ready: " + clip.info.diagnostic.describe()};
    return play(clip.data, options);
}

PlayResult AudioSystem::playOneShot(std::shared_ptr<const resources::AudioClip> clip,
                                    core::Vec3 position, float gain) {
    return play(std::move(clip), {.position = position, .gain = gain, .spatial = true});
}

bool AudioSystem::stop(PlaybackHandle handle) {
    std::lock_guard lock(impl->mutex);
    if (handle.voice >= impl->voices.size())
        return false;
    auto &voice = impl->voices[handle.voice];
    if (voice.generation != handle.generation || voice.state == PlaybackState::Stopped ||
        voice.state == PlaybackState::Completed)
        return false;
    voice.state = PlaybackState::Stopped;
    return true;
}

bool AudioSystem::pause(PlaybackHandle handle) {
    std::lock_guard lock(impl->mutex);
    if (handle.voice >= impl->voices.size())
        return false;
    auto &voice = impl->voices[handle.voice];
    if (voice.generation != handle.generation || voice.state != PlaybackState::Playing)
        return false;
    voice.state = PlaybackState::Paused;
    return true;
}

bool AudioSystem::resume(PlaybackHandle handle) {
    std::lock_guard lock(impl->mutex);
    if (handle.voice >= impl->voices.size())
        return false;
    auto &voice = impl->voices[handle.voice];
    if (voice.generation != handle.generation || voice.state != PlaybackState::Paused)
        return false;
    voice.state = PlaybackState::Playing;
    return true;
}

PlaybackState AudioSystem::state(PlaybackHandle handle) const {
    std::lock_guard lock(impl->mutex);
    if (handle.voice >= impl->voices.size())
        return PlaybackState::Invalid;
    const auto &voice = impl->voices[handle.voice];
    return voice.generation == handle.generation ? voice.state : PlaybackState::Invalid;
}

void AudioSystem::stopAll() noexcept {
    std::lock_guard lock(impl->mutex);
    for (auto &voice : impl->voices)
        if (voice.state == PlaybackState::Playing || voice.state == PlaybackState::Paused)
            voice.state = PlaybackState::Stopped;
}

void AudioSystem::setListener(const Listener &listener) {
    if (!finite(listener.position) || !finite(listener.forward) || !finite(listener.up))
        throw std::invalid_argument("audio listener vectors must contain finite values");
    (void)spatialAttenuation(listener.position, listener.forward, listener.up, listener.position, 1,
                             2);
    std::lock_guard lock(impl->mutex);
    impl->listener = listener;
}

void AudioSystem::setMasterGain(float gain) {
    if (!validGain(gain))
        throw std::invalid_argument("audio master gain must be finite and within [0, 4]");
    std::lock_guard lock(impl->mutex);
    impl->busGains[0] = gain;
}

float AudioSystem::masterGain() const noexcept {
    std::lock_guard lock(impl->mutex);
    return impl->busGains[0];
}

void AudioSystem::setBusGain(AudioBus bus, float gain) {
    if (!validGain(gain))
        throw std::invalid_argument("audio bus gain must be finite and within [0, 4]");
    if (bus != AudioBus::Master && bus != AudioBus::Sfx && bus != AudioBus::Ambient)
        throw std::invalid_argument("audio bus is unsupported");
    std::lock_guard lock(impl->mutex);
    impl->busGains[static_cast<std::size_t>(bus)] = gain;
}

float AudioSystem::busGain(AudioBus bus) const noexcept {
    std::lock_guard lock(impl->mutex);
    const auto index = static_cast<std::size_t>(bus);
    return index < impl->busGains.size() ? impl->busGains[index] : 0;
}

void AudioSystem::renderOffline(std::span<float> stereoOutput) {
    if (stereoOutput.size() % 2 != 0)
        throw std::invalid_argument("offline audio output must contain complete stereo frames");
    if (stereoOutput.size() / 2 > std::numeric_limits<std::uint32_t>::max())
        throw std::invalid_argument("offline audio render exceeds the supported frame count");
    std::lock_guard lock(impl->mutex);
    if (impl->deviceActive)
        throw std::logic_error(
            "offline rendering requires an unavailable or disabled audio device");
    std::fill(stereoOutput.begin(), stereoOutput.end(), 0.f);
    impl->mixLocked(stereoOutput.data(), static_cast<std::uint32_t>(stereoOutput.size() / 2));
}

void AudioSystem::update(float elapsedSeconds) {
    if (!std::isfinite(elapsedSeconds) || elapsedSeconds < 0)
        throw std::invalid_argument("audio elapsed time must be finite and non-negative");
    if (impl->deviceActive)
        return;
    std::lock_guard lock(impl->mutex);
    for (auto &voice : impl->voices) {
        if (voice.state != PlaybackState::Playing || !voice.clip)
            continue;
        voice.cursor += elapsedSeconds * voice.clip->sampleRate * voice.options.pitch;
        if (voice.cursor >= static_cast<double>(voice.clip->frameCount)) {
            if (voice.options.loop)
                voice.cursor = std::fmod(voice.cursor, static_cast<double>(voice.clip->frameCount));
            else {
                voice.cursor = static_cast<double>(voice.clip->frameCount);
                voice.state = PlaybackState::Completed;
            }
        }
    }
}

} // namespace fps::audio
