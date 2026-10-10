#pragma once

// Imported glTF material -> engine `.fpsmat` (ADR 0054).

#include "engine/resources/mesh.hpp"
#include "engine/scene/material-asset.hpp"

#include <filesystem>
#include <string>

namespace fps::scene {

// The engine material for an imported model's glTF material (mesh UVs).
MaterialAsset materialFromImport(const resources::ImportedModel &model);
// Writes it content-addressed to `imports/material-<hash>.fpsmat` under projectAssets (reusing an
// identical existing file) and returns that project-relative path, or "" when the model has no
// glTF material.
std::string importModelMaterial(const resources::ImportedModel &model,
                                const std::filesystem::path &projectAssets);

} // namespace fps::scene
