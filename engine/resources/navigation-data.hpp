#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace fps::resources {

// Engine-owned serialized Detour tile bytes. No Recast/Detour type crosses this resource boundary.
struct NavigationData {
    static constexpr std::uint32_t formatVersion = 1;
    static constexpr std::uint32_t generatorVersion = 0x00010600; // Recast/Detour 1.6.0.
    static constexpr std::size_t maximumFileBytes = 32 * 1024 * 1024;

    std::uint64_t sourceSignature = 0;
    float agentHeight = 1.8f;
    float agentRadius = .3f;
    float agentClimb = .4f;
    float maximumSlopeDegrees = 45;
    float cellSize = .2f;
    float cellHeight = .1f;
    std::vector<std::uint8_t> tileData;
    // World-space triangle soup used for editor overlays; 9 floats per triangle.
    std::vector<float> debugVertices;
};

NavigationData loadNavigationData(const std::filesystem::path &assetRoot,
                                  const std::filesystem::path &relativePath);
void saveNavigationData(const std::filesystem::path &path, const NavigationData &data);

} // namespace fps::resources
