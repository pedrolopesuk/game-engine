#include "engine/resources/audio-clip.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace fps::resources {
namespace {

[[noreturn]] void fail(const std::string &reason) {
    throw std::runtime_error("audio load failed: " + reason +
                             "; use an uncompressed PCM16 mono WAV no longer than 30 seconds "
                             "inside the project asset root");
}

std::uint16_t read16(const std::vector<std::uint8_t> &bytes, std::size_t offset) {
    return static_cast<std::uint16_t>(bytes[offset]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[offset + 1]) << 8);
}

std::uint32_t read32(const std::vector<std::uint8_t> &bytes, std::size_t offset) {
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

bool fourcc(const std::vector<std::uint8_t> &bytes, std::size_t offset, const char *value) {
    return bytes[offset] == static_cast<std::uint8_t>(value[0]) &&
           bytes[offset + 1] == static_cast<std::uint8_t>(value[1]) &&
           bytes[offset + 2] == static_cast<std::uint8_t>(value[2]) &&
           bytes[offset + 3] == static_cast<std::uint8_t>(value[3]);
}

} // namespace

AudioClip loadAudioClip(const std::filesystem::path &root,
                        const std::filesystem::path &relativePath) {
    if (relativePath.empty() || relativePath.is_absolute() || relativePath.has_root_path())
        fail("expected a project-relative path");
    std::filesystem::path path;
    try {
        const auto canonicalRoot = std::filesystem::canonical(root);
        path = std::filesystem::weakly_canonical(canonicalRoot / relativePath);
        const auto matching =
            std::mismatch(canonicalRoot.begin(), canonicalRoot.end(), path.begin(), path.end());
        if (matching.first != canonicalRoot.end())
            fail("path resolves outside project root");
        if (!std::filesystem::is_regular_file(path))
            fail("missing or inaccessible source asset");
    } catch (const std::filesystem::filesystem_error &) {
        fail("project root or asset path is inaccessible");
    }

    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto end = input.tellg();
    if (!input || end < 12 || end > static_cast<std::streamoff>(AudioClip::maximumSourceBytes))
        fail("source size must be 12 bytes..16 MiB");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(end));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char *>(bytes.data()), end))
        fail("source read was incomplete");

    if (!fourcc(bytes, 0, "RIFF") || !fourcc(bytes, 8, "WAVE"))
        fail("unsupported container; expected RIFF/WAVE");
    const std::uint64_t riffEnd = static_cast<std::uint64_t>(read32(bytes, 4)) + 8;
    if (riffEnd != bytes.size() || riffEnd < 12)
        fail("RIFF size does not match the source file");

    bool foundFormat = false;
    bool foundData = false;
    std::uint32_t sampleRate = 0;
    std::uint16_t channels = 0;
    std::uint16_t bitsPerSample = 0;
    std::uint16_t blockAlign = 0;
    std::size_t dataOffset = 0;
    std::size_t dataSize = 0;
    std::size_t cursor = 12;
    while (cursor < bytes.size()) {
        if (bytes.size() - cursor < 8)
            fail("truncated WAV chunk header");
        const auto chunkSize = static_cast<std::size_t>(read32(bytes, cursor + 4));
        const auto chunkOffset = cursor + 8;
        if (chunkSize > bytes.size() - chunkOffset)
            fail("WAV chunk extends past the RIFF boundary");
        if (fourcc(bytes, cursor, "fmt ")) {
            if (foundFormat || chunkSize < 16)
                fail("WAV format chunk is duplicated or truncated");
            foundFormat = true;
            const auto format = read16(bytes, chunkOffset);
            channels = read16(bytes, chunkOffset + 2);
            sampleRate = read32(bytes, chunkOffset + 4);
            const auto byteRate = read32(bytes, chunkOffset + 8);
            blockAlign = read16(bytes, chunkOffset + 12);
            bitsPerSample = read16(bytes, chunkOffset + 14);
            if (format != 1)
                fail("compressed or extensible WAV is unsupported; expected PCM format tag 1");
            if (channels != 1)
                fail("only mono WAV audio is supported");
            if (bitsPerSample != 16)
                fail("only PCM16 WAV audio is supported");
            if (sampleRate < 8000 || sampleRate > 192000 || blockAlign != 2 ||
                byteRate != sampleRate * blockAlign)
                fail("invalid sample rate, block alignment or byte rate");
        } else if (fourcc(bytes, cursor, "data")) {
            if (foundData)
                fail("multiple WAV data chunks are unsupported");
            foundData = true;
            dataOffset = chunkOffset;
            dataSize = chunkSize;
        }
        const auto paddedSize = chunkSize + (chunkSize & 1u);
        if (paddedSize > bytes.size() - chunkOffset)
            fail("WAV chunk padding exceeds the RIFF boundary");
        cursor = chunkOffset + paddedSize;
    }
    if (cursor != bytes.size() || !foundFormat || !foundData)
        fail("WAV must contain one complete format chunk and one data chunk");
    if (dataSize == 0 || dataSize % 2 != 0 || dataSize % blockAlign != 0)
        fail("PCM data must contain complete non-empty mono frames");

    const auto frames = dataSize / blockAlign;
    const double duration = static_cast<double>(frames) / sampleRate;
    if (!std::isfinite(duration) || duration > AudioClip::maximumDurationSeconds)
        fail("duration exceeds the 30 second limit");

    AudioClip result;
    result.sampleRate = sampleRate;
    result.channels = channels;
    result.frameCount = frames;
    result.durationSeconds = duration;
    result.pcm.resize(frames);
    for (std::size_t frame = 0; frame < frames; ++frame) {
        const std::uint16_t bits = read16(bytes, dataOffset + frame * 2);
        result.pcm[frame] = std::bit_cast<std::int16_t>(bits);
    }
    return result;
}

} // namespace fps::resources
