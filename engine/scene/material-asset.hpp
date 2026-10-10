#pragma once

// Render material asset `.fpsmat` (ADR 0054): Unreal's Material / Material Instance as a
// versioned text document. A material with a `parent` is an instance: its file stores only the
// fields that differ from the resolved parent, and resolveMaterial applies the chain root first.

#include "engine/scene/asset-schema.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace fps::scene {

inline constexpr std::uint32_t materialFormatVersion = 1;
// Longest parent chain resolveMaterial accepts (the leaf counts as one level).
inline constexpr std::size_t maximumMaterialChainDepth = 8;

enum class MaterialBlendMode : std::uint8_t { Opaque = 0, Masked = 1, Translucent = 2 };
inline constexpr EnumName materialBlendModeNames[]{
    {"opaque", 0}, {"masked", 1}, {"translucent", 2}};
enum class MaterialUvMode : std::uint8_t { Mesh = 0, WorldTriplanar = 1 };
inline constexpr EnumName materialUvModeNames[]{{"mesh", 0}, {"world-triplanar", 1}};

struct MaterialAsset {
    std::string name = "Material";
    std::string parent; // .fpsmat; non-empty makes this a Material Instance
    Color baseColor{1, 1, 1, 1};
    std::string baseColorTexture;
    std::string normalTexture;
    float normalStrength = 1;
    std::string ormTexture; // R occlusion, G roughness, B metallic (glTF / Unreal ARM packing)
    float roughness = .72f;
    float metallic = 0;
    float occlusionStrength = 1;
    Float3 emissive{0, 0, 0};
    std::string emissiveTexture;
    float opacity = 1;
    std::string opacityTexture;
    float alphaCutoff = .5f;
    MaterialBlendMode blendMode = MaterialBlendMode::Opaque;
    bool twoSided = false;
    MaterialUvMode uvMode = MaterialUvMode::Mesh;
    float uvTiling = 1;

    template <typename V> void visit(V &v) {
        v.field("name", name, {.label = "Name"});
        v.field("parent", parent,
                {.label = "Parent",
                 .tooltip = "Material this instance overrides (empty = a base Material).",
                 .extension = ".fpsmat"});
        v.field("base-color", baseColor,
                {.label = "Base Color",
                 .tooltip = "Linear RGBA factor multiplied with the base colour texture.",
                 .minimum = 0,
                 .maximum = 64,
                 .category = "Surface"});
        v.field("base-color-texture", baseColorTexture,
                {.label = "Base Color Texture", .extension = "image", .category = "Surface"});
        v.field("normal-texture", normalTexture,
                {.label = "Normal Texture",
                 .tooltip = "Tangent-space normal map (linear data).",
                 .extension = "image",
                 .category = "Surface"});
        v.field("normal-strength", normalStrength,
                {.label = "Normal Strength", .minimum = 0, .maximum = 8, .category = "Surface"});
        v.field("orm-texture", ormTexture,
                {.label = "ORM Texture",
                 .tooltip = "R occlusion, G roughness, B metallic (linear data).",
                 .extension = "image",
                 .category = "Surface"});
        v.field("roughness", roughness,
                {.label = "Roughness", .minimum = 0, .maximum = 1, .category = "Surface"});
        v.field("metallic", metallic,
                {.label = "Metallic", .minimum = 0, .maximum = 1, .category = "Surface"});
        v.field("occlusion-strength", occlusionStrength,
                {.label = "Occlusion Strength", .minimum = 0, .maximum = 1, .category = "Surface"});
        v.field("emissive", emissive,
                {.label = "Emissive",
                 .tooltip = "Linear RGB emitted light added after lighting.",
                 .minimum = 0,
                 .maximum = 1000,
                 .category = "Emissive"});
        v.field("emissive-texture", emissiveTexture,
                {.label = "Emissive Texture", .extension = "image", .category = "Emissive"});
        v.field("opacity", opacity,
                {.label = "Opacity", .minimum = 0, .maximum = 1, .category = "Opacity"});
        v.field("opacity-texture", opacityTexture,
                {.label = "Opacity Texture", .extension = "image", .category = "Opacity"});
        v.field("alpha-cutoff", alphaCutoff,
                {.label = "Opacity Mask Clip",
                 .tooltip = "Masked blend mode discards pixels below this opacity.",
                 .minimum = 0,
                 .maximum = 1,
                 .category = "Opacity"});
        v.field(
            "blend-mode", blendMode,
            {.label = "Blend Mode", .enumNames = materialBlendModeNames, .category = "Opacity"});
        v.field("two-sided", twoSided, {.label = "Two Sided", .category = "Opacity"});
        v.field("uv-mode", uvMode,
                {.label = "UV Mode",
                 .tooltip = "Mesh UVs, or world-aligned triplanar mapping (ADR 0044).",
                 .enumNames = materialUvModeNames,
                 .category = "UV"});
        v.field("uv-tiling", uvTiling,
                {.label = "UV Tiling", .minimum = .01f, .maximum = 1000, .category = "UV"});
    }
    bool operator==(const MaterialAsset &) const = default;
};

// One parsed `.fpsmat` file: values over the defaults, plus the keys the file set (an
// instance's overrides).
struct MaterialDocument {
    MaterialAsset asset;
    std::vector<std::string> overrides;
};

MaterialDocument parseMaterialDocument(std::string_view text);
// Applies a document's fields on top of `base` (an instance over its resolved parent).
MaterialAsset applyMaterialDocument(const MaterialAsset &base, std::string_view text);
// Loads `path` and its parent chain through `readText` (project-relative path -> contents) and
// returns the fully resolved material. Throws on cycles, chains deeper than
// maximumMaterialChainDepth and invalid results.
MaterialAsset resolveMaterial(const std::string &path,
                              const std::function<std::string(const std::string &)> &readText);

// Writes every field (a base Material).
std::string serializeMaterial(const MaterialAsset &asset);
// Writes `name`, `parent` and only the fields that differ from `resolvedParent`.
std::string serializeMaterialInstance(const MaterialAsset &asset,
                                      const MaterialAsset &resolvedParent);

std::vector<std::string> validate(const MaterialAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const MaterialAsset &asset);

} // namespace fps::scene
