#include "engine/resources/navigation-data.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>

namespace fps::resources {
namespace {

constexpr std::array<std::uint8_t, 8> magic{'F', 'P', 'S', 'N', 'A', 'V', 0, 1};
constexpr std::size_t headerBytes = 8 + 4 + 4 + 8 + 6 * 4 + 4 + 4;

void writeU32(std::ostream &output, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        output.put(static_cast<char>((value >> shift) & 0xff));
}

void writeU64(std::ostream &output, std::uint64_t value) {
    for (unsigned shift = 0; shift < 64; shift += 8)
        output.put(static_cast<char>((value >> shift) & 0xff));
}

std::uint32_t readU32(std::istream &input) {
    std::uint32_t value = 0;
    for (unsigned shift = 0; shift < 32; shift += 8) {
        const auto byte = input.get();
        if (byte == std::char_traits<char>::eof())
            throw std::runtime_error("navigation asset header is truncated");
        value |= static_cast<std::uint32_t>(static_cast<unsigned char>(byte)) << shift;
    }
    return value;
}

std::uint64_t readU64(std::istream &input) {
    std::uint64_t value = 0;
    for (unsigned shift = 0; shift < 64; shift += 8) {
        const auto byte = input.get();
        if (byte == std::char_traits<char>::eof())
            throw std::runtime_error("navigation asset header is truncated");
        value |= static_cast<std::uint64_t>(static_cast<unsigned char>(byte)) << shift;
    }
    return value;
}

void writeFloat(std::ostream &output, float value) {
    writeU32(output, std::bit_cast<std::uint32_t>(value));
}

float readFloat(std::istream &input) {
    return std::bit_cast<float>(readU32(input));
}

void validate(const NavigationData &data) {
    if (data.sourceSignature == 0 || data.tileData.empty() ||
        data.tileData.size() > NavigationData::maximumFileBytes - headerBytes ||
        data.debugVertices.empty() || data.debugVertices.size() % 9 != 0 ||
        data.debugVertices.size() > (NavigationData::maximumFileBytes - headerBytes) / 4 ||
        data.tileData.size() + data.debugVertices.size() * sizeof(float) >
            NavigationData::maximumFileBytes - headerBytes ||
        !std::isfinite(data.agentHeight) || data.agentHeight < .5f || data.agentHeight > 5.f ||
        !std::isfinite(data.agentRadius) || data.agentRadius < .1f || data.agentRadius > 2.f ||
        !std::isfinite(data.agentClimb) || data.agentClimb < 0 || data.agentClimb > 2.f ||
        !std::isfinite(data.maximumSlopeDegrees) || data.maximumSlopeDegrees <= 0 ||
        data.maximumSlopeDegrees > 60.f || !std::isfinite(data.cellSize) || data.cellSize < .05f ||
        data.cellSize > 1.f || !std::isfinite(data.cellHeight) || data.cellHeight < .025f ||
        data.cellHeight > 1.f)
        throw std::runtime_error("navigation asset metadata or tile size is invalid");
    if (!std::all_of(data.debugVertices.begin(), data.debugVertices.end(),
                     [](float value) { return std::isfinite(value); }))
        throw std::runtime_error("navigation asset contains non-finite debug geometry");
}

} // namespace

NavigationData loadNavigationData(const std::filesystem::path &assetRoot,
                                  const std::filesystem::path &relativePath) {
    if (relativePath.empty() || relativePath.is_absolute() || relativePath.has_root_path())
        throw std::runtime_error("navigation asset path must be project-relative");
    const auto root = std::filesystem::canonical(assetRoot);
    const auto path = std::filesystem::weakly_canonical(root / relativePath);
    const auto mismatch = std::mismatch(root.begin(), root.end(), path.begin(), path.end());
    if (mismatch.first != root.end())
        throw std::runtime_error("navigation asset resolves outside the project root");
    if (std::filesystem::file_size(path) > NavigationData::maximumFileBytes)
        throw std::runtime_error("navigation asset exceeds the 32 MiB limit");

    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("navigation asset could not be opened");
    std::array<std::uint8_t, magic.size()> header{};
    input.read(reinterpret_cast<char *>(header.data()),
               static_cast<std::streamsize>(header.size()));
    if (!input || header != magic)
        throw std::runtime_error("navigation asset has an invalid signature");
    const auto version = readU32(input);
    if (version != NavigationData::formatVersion)
        throw std::runtime_error("navigation asset version is unsupported");
    const auto generatorVersion = readU32(input);
    if (generatorVersion != NavigationData::generatorVersion)
        throw std::runtime_error("navigation asset was baked by an unsupported Recast version");

    NavigationData data;
    data.sourceSignature = readU64(input);
    data.agentHeight = readFloat(input);
    data.agentRadius = readFloat(input);
    data.agentClimb = readFloat(input);
    data.maximumSlopeDegrees = readFloat(input);
    data.cellSize = readFloat(input);
    data.cellHeight = readFloat(input);
    const auto tileSize = readU32(input);
    if (tileSize == 0 || tileSize > NavigationData::maximumFileBytes - headerBytes)
        throw std::runtime_error("navigation asset tile size is outside the supported bounds");
    data.tileData.resize(tileSize);
    input.read(reinterpret_cast<char *>(data.tileData.data()),
               static_cast<std::streamsize>(data.tileData.size()));
    const auto debugFloatCount = readU32(input);
    if (debugFloatCount == 0 || debugFloatCount % 9 != 0 ||
        debugFloatCount > (NavigationData::maximumFileBytes - headerBytes) / sizeof(float) ||
        data.tileData.size() + static_cast<std::size_t>(debugFloatCount) * sizeof(float) >
            NavigationData::maximumFileBytes - headerBytes)
        throw std::runtime_error("navigation asset debug geometry is outside supported bounds");
    data.debugVertices.resize(debugFloatCount);
    for (auto &value : data.debugVertices)
        value = readFloat(input);
    if (!input || input.peek() != std::char_traits<char>::eof())
        throw std::runtime_error("navigation asset payload is truncated or has trailing bytes");
    validate(data);
    return data;
}

void saveNavigationData(const std::filesystem::path &path, const NavigationData &data) {
    validate(data);
    if (path.empty())
        throw std::runtime_error("navigation asset output path is empty");
    if (!path.parent_path().empty())
        std::filesystem::create_directories(path.parent_path());
    auto temporary = path;
    temporary += ".tmp";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output)
        throw std::runtime_error("navigation asset temporary file could not be created");
    output.write(reinterpret_cast<const char *>(magic.data()),
                 static_cast<std::streamsize>(magic.size()));
    writeU32(output, NavigationData::formatVersion);
    writeU32(output, NavigationData::generatorVersion);
    writeU64(output, data.sourceSignature);
    writeFloat(output, data.agentHeight);
    writeFloat(output, data.agentRadius);
    writeFloat(output, data.agentClimb);
    writeFloat(output, data.maximumSlopeDegrees);
    writeFloat(output, data.cellSize);
    writeFloat(output, data.cellHeight);
    writeU32(output, static_cast<std::uint32_t>(data.tileData.size()));
    output.write(reinterpret_cast<const char *>(data.tileData.data()),
                 static_cast<std::streamsize>(data.tileData.size()));
    writeU32(output, static_cast<std::uint32_t>(data.debugVertices.size()));
    for (const auto value : data.debugVertices)
        writeFloat(output, value);
    output.close();
    if (!output) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw std::runtime_error("navigation asset could not be written completely");
    }
    std::error_code error;
    auto backup = path;
    backup += ".bak";
    const bool existed = std::filesystem::exists(path);
    if (existed) {
        std::filesystem::remove(backup, error);
        error.clear();
        std::filesystem::rename(path, backup, error);
        if (error) {
            std::filesystem::remove(temporary, error);
            throw std::runtime_error("navigation asset could not preserve its previous version");
        }
    }
    std::filesystem::rename(temporary, path, error);
    if (error) {
        const auto renameError = error;
        if (existed) {
            std::error_code restoreError;
            std::filesystem::rename(backup, path, restoreError);
        }
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw std::runtime_error("navigation asset could not replace its previous version: " +
                                 renameError.message());
    }
    if (existed) {
        std::filesystem::remove(backup, error);
    }
    if (error) {
        // The new asset is installed; a stale backup can be safely removed on the next bake.
        error.clear();
    }
}

} // namespace fps::resources
