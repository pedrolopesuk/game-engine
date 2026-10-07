#include "engine/resources/resource-manager.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

class TemporaryRoot {
  public:
    TemporaryRoot() {
        path = std::filesystem::temp_directory_path() /
               ("fps-audio-resource-" +
                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(path);
    }
    ~TemporaryRoot() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    std::filesystem::path path;
};

void put16(std::vector<std::uint8_t> &bytes, std::size_t offset, std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value);
    bytes[offset + 1] = static_cast<std::uint8_t>(value >> 8);
}
void put32(std::vector<std::uint8_t> &bytes, std::size_t offset, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes[offset + shift / 8] = static_cast<std::uint8_t>(value >> shift);
}

std::vector<std::uint8_t> wave(std::uint16_t format, std::uint16_t channels,
                               std::uint32_t sampleRate, std::uint16_t bits,
                               std::size_t frameCount) {
    const std::size_t dataBytes = frameCount * channels * (bits / 8);
    std::vector<std::uint8_t> bytes(44 + dataBytes, 0);
    const auto text = [&](std::size_t offset, const char *value) {
        for (std::size_t i = 0; i < 4; ++i)
            bytes[offset + i] = static_cast<std::uint8_t>(value[i]);
    };
    text(0, "RIFF");
    put32(bytes, 4, static_cast<std::uint32_t>(bytes.size() - 8));
    text(8, "WAVE");
    text(12, "fmt ");
    put32(bytes, 16, 16);
    put16(bytes, 20, format);
    put16(bytes, 22, channels);
    put32(bytes, 24, sampleRate);
    put32(bytes, 28, sampleRate * channels * (bits / 8));
    put16(bytes, 32, static_cast<std::uint16_t>(channels * (bits / 8)));
    put16(bytes, 34, bits);
    text(36, "data");
    put32(bytes, 40, static_cast<std::uint32_t>(dataBytes));
    if (bits == 16)
        for (std::size_t frame = 0; frame < frameCount; ++frame)
            put16(bytes, 44 + frame * channels * 2,
                  static_cast<std::uint16_t>(frame % 2 == 0 ? 0x2000 : 0xe000));
    return bytes;
}

void write(const std::filesystem::path &path, const std::vector<std::uint8_t> &bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output.write(reinterpret_cast<const char *>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("could not write WAV test fixture");
}
} // namespace

int main() {
    try {
        using namespace fps::resources;
        TemporaryRoot root;
        write(root.path / "tone.wav", wave(1, 1, 8000, 16, 400));
        write(root.path / "stereo.wav", wave(1, 2, 8000, 16, 20));
        write(root.path / "compressed.wav", wave(3, 1, 8000, 16, 20));
        write(root.path / "eight-bit.wav", wave(1, 1, 8000, 8, 20));
        write(root.path / "long.wav", wave(1, 1, 8000, 16, 8000 * 31));
        write(root.path / "bad.wav", {'N', 'O', 'P', 'E'});
        write(root.path / "oversized.wav", {});
        std::filesystem::resize_file(root.path / "oversized.wav",
                                     AudioClip::maximumSourceBytes + 1);

        ResourceManager manager(root.path);
        auto clip = manager.loadAudio("tone.wav");
        require(clip && clip.info.id.value == "audio://tone.wav" && clip.data->sampleRate == 8000 &&
                    clip.data->channels == 1 && clip.data->frameCount == 400 &&
                    clip.data->durationSeconds == .05 && clip.data->pcm.size() == 400 &&
                    clip.data->pcm.front() == 8192 && clip.data->pcm.back() == -8192,
                "PCM16 mono WAV must load with data-derived metadata and samples");
        const auto reused = manager.loadAudio("tone.wav");
        require(reused.data == clip.data && manager.cachedBytes() == 800,
                "audio requests must reuse immutable data and count decoded bytes");
        const auto stale = clip.data;
        write(root.path / "tone.wav", wave(1, 1, 8000, 16, 800));
        const auto reloaded = manager.reloadAudio("tone.wav");
        require(reloaded && reloaded.info.revision > clip.info.revision &&
                    reloaded.data->frameCount == 800 && stale->frameCount == 400,
                "reload must replace cache data while retaining existing immutable snapshots");
        require(manager.unload(reloaded.info.id).state == ResourceState::Missing &&
                    manager.loadAudio("tone.wav"),
                "audio unload and reload lifecycle must preserve the stable id");

        for (const auto *name : {"stereo.wav", "compressed.wav", "eight-bit.wav", "long.wav",
                                 "bad.wav", "oversized.wav"}) {
            const auto failed = manager.loadAudio(name);
            require(failed.info.state == ResourceState::Failed &&
                        !failed.info.diagnostic.describe().empty(),
                    "unsupported, malformed and over-bound WAV files must fail with diagnostics");
        }
        const auto outside = manager.loadAudio("../escape.wav");
        require(outside.info.state == ResourceState::Failed &&
                    outside.info.diagnostic.code == ResourceError::PathOutsideProject,
                "audio resource references must remain inside the project root");
        require(manager.loadAudio("unsupported.ogg").info.diagnostic.code ==
                    ResourceError::UnsupportedFormat,
                "unsupported source extensions must fail as unsupported audio resources");
        std::cout << "Audio WAV decoding, bounds, lifecycle, cache and root validation passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
