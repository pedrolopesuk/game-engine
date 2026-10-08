#pragma once

#include "engine/core/camera.hpp"
#include "engine/resources/audio-clip.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace fps::resources {
template <typename T> struct ResourceSnapshot;
}

namespace fps::audio {

struct PlaybackHandle {
    std::uint32_t voice = UINT32_MAX;
    std::uint64_t generation = 0;
    explicit operator bool() const noexcept {
        return voice != UINT32_MAX && generation != 0;
    }
    bool operator==(const PlaybackHandle &) const = default;
};

enum class PlaybackState : std::uint8_t { Invalid, Playing, Paused, Completed, Stopped };
enum class AudioBus : std::uint8_t { Master, Sfx, Ambient };
enum class AttenuationCurve : std::uint8_t { InverseDistance, Linear };

struct AudioStatus {
    bool available = false;
    std::string diagnostic;
};

struct Listener {
    core::Vec3 position{};
    core::Vec3 forward{0, 0, -1};
    core::Vec3 up{0, 1, 0};
};

struct PlaybackOptions {
    core::Vec3 position{};
    float gain = 1;
    float minimumDistance = 1;
    float maximumDistance = 50;
    AttenuationCurve attenuationCurve = AttenuationCurve::InverseDistance;
    AudioBus bus = AudioBus::Sfx;
    int priority = 0;
    bool spatial = false;
    bool loop = false;
    // Playback-rate multiplier (0.5..2): 1.05 plays 5% faster and higher. Used for per-shot
    // variation so repeated one-shots do not sound machine-identical.
    float pitch = 1;
};

struct PlayResult {
    PlaybackHandle handle;
    std::string diagnostic;
    explicit operator bool() const noexcept {
        return static_cast<bool>(handle);
    }
};

// Engine-owned bounded audio service. Device/backend types remain private; control calls are
// single-main-thread, while the backend callback only performs bounded mixing under try-lock.
class AudioSystem {
  public:
    static constexpr std::size_t maximumVoices = 32;
    static constexpr int minimumPriority = -100;
    static constexpr int maximumPriority = 100;

    explicit AudioSystem(bool requestDevice = true);
    ~AudioSystem();
    AudioSystem(const AudioSystem &) = delete;
    AudioSystem &operator=(const AudioSystem &) = delete;

    AudioStatus initialize(bool requestDevice = true);
    void shutdown() noexcept;
    bool initialized() const noexcept;
    const AudioStatus &status() const noexcept;

    PlayResult play(std::shared_ptr<const resources::AudioClip> clip,
                    const PlaybackOptions &options = {});
    PlayResult play(const resources::ResourceSnapshot<resources::AudioClip> &clip,
                    const PlaybackOptions &options = {});
    PlayResult playOneShot(std::shared_ptr<const resources::AudioClip> clip, core::Vec3 position,
                           float gain = 1);
    bool stop(PlaybackHandle handle);
    bool pause(PlaybackHandle handle);
    bool resume(PlaybackHandle handle);
    PlaybackState state(PlaybackHandle handle) const;
    void stopAll() noexcept;
    void setListener(const Listener &listener);
    void setMasterGain(float gain);
    float masterGain() const noexcept;
    void setBusGain(AudioBus bus, float gain);
    float busGain(AudioBus bus) const noexcept;

    // Mixes interleaved stereo float frames at 48 kHz into caller-owned storage and advances
    // voices. This is synchronous and device-independent; the output span must contain whole stereo
    // frames.
    void renderOffline(std::span<float> stereoOutput);

    // Advances logical completion only when the device is unavailable; never retries device init.
    void update(float elapsedSeconds);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fps::audio
