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

struct SkinInfluence {
    std::array<std::uint16_t, 4> joints{};
    std::array<float, 4> weights{};
};

struct SkeletonJoint {
    std::string name;
    std::int32_t parent = -1;
    core::Vec3 translation{};
    std::array<float, 4> rotation{0, 0, 0, 1};
    core::Vec3 scale{1, 1, 1};
    // Column-major inverse bind matrix in engine coordinates.
    std::array<float, 16> inverseBind{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
};

enum class AnimationInterpolation : std::uint8_t { Linear, Step };
enum class AnimationPath : std::uint8_t { Translation, Rotation, Scale };

struct AnimationKeyframe {
    float time = 0;
    // Translation/scale use xyz; rotation uses xyzw.
    std::array<float, 4> value{};
};

struct AnimationChannel {
    std::uint16_t joint = 0;
    AnimationPath path = AnimationPath::Translation;
    AnimationInterpolation interpolation = AnimationInterpolation::Linear;
    std::vector<AnimationKeyframe> keys;
};

struct AnimationClip {
    std::string name;
    float duration = 0;
    std::vector<AnimationChannel> channels;
};

struct Mesh {
    // Geometry is centered and normalized to its bounds; apply authoredSize as initial actor scale.
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    // Empty skin data means a static mesh. Otherwise each vertex has exactly four validated
    // influences and joints preserve the imported skin order and parent hierarchy.
    std::vector<SkinInfluence> skin;
    std::vector<SkeletonJoint> skeleton;
    std::vector<AnimationClip> animations;
    // Inverse world transform of the skinned mesh node at bind pose.
    std::array<float, 16> meshBindInverse{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    core::Vec3 authoredSize{1, 1, 1};
    // Project/source-relative files consumed by the importer (for example a glTF .bin buffer).
    // Cooked .fpsmesh resources have no external source dependencies.
    std::vector<std::filesystem::path> sourceDependencies;
};
// The rest of a glTF metallic-roughness material (ADR 0054). Texture paths are project-relative
// imports; glTF factor defaults apply when the source omits them.
struct ImportedMaterial {
    std::string normalTexture;
    std::string ormTexture; // glTF metallic-roughness image: G roughness, B metallic (R occlusion)
    std::string emissiveTexture;
    float normalScale = 1;
    float roughness = 1;
    float metallic = 1;
    float occlusionStrength = 0; // > 0 only when occlusion is packed into the ORM image
    std::array<float, 3> emissive{0, 0, 0};
    int alphaMode = 0; // 0 opaque, 1 mask, 2 blend
    float alphaCutoff = .5f;
    bool doubleSided = false;
};
struct ImportedModel {
    std::string meshAsset;
    std::string baseColorTexture;
    std::filesystem::path baseColorSource;
    std::array<float, 4> baseColor{.85f, .85f, .9f, 1};
    bool hasBaseColorMaterial = false;
    ImportedMaterial material;
};
// Bounded, root-confined triangle geometry: static (node transforms baked) or one skinned mesh
// with its skeleton and clips. Authored NORMALs are kept (smooth shading; face normals otherwise),
// zero-area triangles are dropped, and skinless node animations are ignored (rest pose). Sparse/
// compressed data and non-triangle primitives fail explicitly. .fpsmesh is the versioned
// engine-owned cooked format.
Mesh loadMesh(const std::filesystem::path &root, const std::filesystem::path &relativePath);
// Cook validated geometry to project assets/imports. Content-addressed relative paths reuse imports
// and never overwrite an unrelated asset. Returned references contain no absolute source paths.
std::string importMesh(const std::filesystem::path &sourceRoot,
                       const std::filesystem::path &relativePath,
                       const std::filesystem::path &projectAssets);
// Imports one shared glTF metallic-roughness material (factors plus optional external BMP/PNG/JPEG
// base colour, normal, metallic-roughness and emissive images) alongside geometry. Multi-material,
// embedded images, texture transforms and advanced extensions fail clearly.
ImportedModel importModel(const std::filesystem::path &sourceRoot,
                          const std::filesystem::path &relativePath,
                          const std::filesystem::path &projectAssets);
} // namespace fps::resources
