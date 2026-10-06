#pragma once

#include "engine/core/camera.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fps::resources {
struct MeshVertex {
    core::Vec3 position;
    core::Vec3 normal;
    std::array<float, 2> uv{};
};
struct Mesh {
    // Geometry is centered and normalized to its bounds; apply authoredSize as initial actor scale.
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    core::Vec3 authoredSize{1, 1, 1};
    // Project/source-relative files consumed by the importer (for example a glTF .bin buffer).
    // Cooked .fpsmesh resources have no external source dependencies.
    std::vector<std::filesystem::path> sourceDependencies;
};
struct ImportedModel {
    std::string meshAsset;
    std::string baseColorTexture;
    std::filesystem::path baseColorSource;
    std::array<float, 4> baseColor{.85f, .85f, .9f, 1};
    bool hasBaseColorMaterial = false;
};
// Bounded, root-confined static triangle geometry. GLB/glTF node transforms are baked; skins,
// animation, sparse/compressed data and non-triangle primitives fail explicitly. Materials/images
// are not imported by this geometry slice. .fpsmesh is the versioned engine-owned cooked format.
Mesh loadMesh(const std::filesystem::path &root, const std::filesystem::path &relativePath);
// Cook validated geometry to project assets/imports. Content-addressed relative paths reuse imports
// and never overwrite an unrelated asset. Returned references contain no absolute source paths.
std::string importMesh(const std::filesystem::path &sourceRoot,
                       const std::filesystem::path &relativePath,
                       const std::filesystem::path &projectAssets);
// Imports one shared glTF base-color material (factor plus optional external BMP/PNG/JPEG texture)
// alongside geometry. Multi-material, embedded and extension-provided image variants fail clearly.
ImportedModel importModel(const std::filesystem::path &sourceRoot,
                          const std::filesystem::path &relativePath,
                          const std::filesystem::path &projectAssets);
} // namespace fps::resources
