#include "engine/scene/material-import.hpp"

#include "engine/scene/gameplay-assets.hpp"

#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace fps::scene {

MaterialAsset materialFromImport(const resources::ImportedModel &model) {
    const auto &source = model.material;
    MaterialAsset material;
    material.name = "Imported Material";
    material.baseColor = model.baseColor;
    material.baseColorTexture = model.baseColorTexture;
    material.normalTexture = source.normalTexture;
    material.normalStrength = source.normalScale;
    material.ormTexture = source.ormTexture;
    material.roughness = source.roughness;
    material.metallic = source.metallic;
    material.occlusionStrength = source.occlusionStrength;
    material.emissive = source.emissive;
    material.emissiveTexture = source.emissiveTexture;
    material.blendMode = source.alphaMode == 1   ? MaterialBlendMode::Masked
                         : source.alphaMode == 2 ? MaterialBlendMode::Translucent
                                                 : MaterialBlendMode::Opaque;
    material.alphaCutoff = source.alphaCutoff;
    material.twoSided = source.doubleSided;
    material.uvMode = MaterialUvMode::Mesh;
    return material;
}

std::string importModelMaterial(const resources::ImportedModel &model,
                                const std::filesystem::path &projectAssets) {
    if (!model.hasBaseColorMaterial)
        return {};
    const auto text = serializeMaterial(materialFromImport(model));
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto byte : text) {
        hash ^= static_cast<unsigned char>(byte);
        hash *= 1099511628211ull;
    }
    std::ostringstream name;
    name << "imports/material-" << std::hex << std::setw(16) << std::setfill('0') << hash
         << ".fpsmat";
    const auto relative = name.str();
    const auto target = projectAssets / relative;
    std::error_code missing;
    if (std::filesystem::exists(target, missing)) {
        if (readTextAsset(target) != text)
            throw std::runtime_error("material import identity collision; existing asset was "
                                     "preserved");
        return relative;
    }
    std::filesystem::create_directories(target.parent_path());
    saveTextAsset(target, text);
    return relative;
}

} // namespace fps::scene
