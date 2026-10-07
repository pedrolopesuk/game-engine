#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace fps::resources {

// Immutable runtime-ready audio. Samples are signed PCM16 mono frames at sampleRate Hz.
struct AudioClip {
    static constexpr std::size_t maximumSourceBytes = 16 * 1024 * 1024;
    static constexpr double maximumDurationSeconds = 30.0;

    std::uint32_t sampleRate = 0;
    std::uint16_t channels = 1;
    std::uint64_t frameCount = 0;
    double durationSeconds = 0;
    std::vector<std::int16_t> pcm;
};

// Decode bounded, uncompressed PCM16 mono RIFF/WAVE data into owned immutable-ready samples.
AudioClip loadAudioClip(const std::filesystem::path &root,
                        const std::filesystem::path &relativePath);

} // namespace fps::resources
