// Imports the bundled CC0 showcase assets through the real engine importers so a pack update or
// importer change that breaks them fails in CI instead of in the editor.
#include "engine/resources/image.hpp"
#include "engine/resources/mesh.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool hasClip(const fps::resources::Mesh &mesh, const std::string &name) {
    return std::any_of(mesh.animations.begin(), mesh.animations.end(),
                       [&](const auto &clip) { return clip.name == name; });
}

std::string quotedField(const std::string &line, const std::string &key) {
    if (line.rfind(key + " \"", 0) != 0 || line.size() < key.size() + 3 || line.back() != '"')
        return {};
    return line.substr(key.size() + 2, line.size() - key.size() - 3);
}

float linear(std::uint8_t srgb) {
    const float c = static_cast<float>(srgb) / 255.f;
    return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f);
}

// Regression for black arena props: imported meshes draw with their authored UVs, so a Blueprint
// that pairs a palette-mapped model (Kenney colormap UVs) with an unrelated dark grid texture
// samples a near-black patch. Average the albedo each Blueprint actually samples at its mesh UVs.
void requireBlueprintAlbedoVisible(const std::filesystem::path &root) {
    std::size_t checked = 0;
    for (const auto &entry : std::filesystem::directory_iterator(root / "gameobjects")) {
        if (entry.path().extension() != ".fpsobj")
            continue;
        std::ifstream file(entry.path());
        std::string line, meshPath, texturePath, materialPath;
        while (std::getline(file, line)) {
            if (auto value = quotedField(line, "mesh"); !value.empty())
                meshPath = value;
            if (auto value = quotedField(line, "texture"); !value.empty())
                texturePath = value;
            if (auto value = quotedField(line, "material"); !value.empty())
                materialPath = value;
        }
        // ADR 0054: a Blueprint material (.fpsmat) carries the base colour texture.
        if (texturePath.empty() && !materialPath.empty()) {
            std::ifstream material(root / materialPath);
            while (std::getline(material, line))
                if (auto value = quotedField(line, "base-color-texture"); !value.empty())
                    texturePath = value;
        }
        const auto extension = std::filesystem::path(meshPath).extension();
        if (texturePath.empty() || (extension != ".glb" && extension != ".gltf"))
            continue;
        const auto mesh = fps::resources::loadMesh(root, meshPath);
        const auto image = fps::resources::loadImage(root, texturePath);
        double sum = 0;
        for (const auto &vertex : mesh.vertices) {
            const auto wrap = [](float value, std::uint32_t size) {
                const float fraction = value - std::floor(value);
                return std::min(static_cast<std::uint32_t>(fraction * static_cast<float>(size)),
                                size - 1);
            };
            const auto x = wrap(vertex.uv[0], image.width);
            const auto y = wrap(vertex.uv[1], image.height);
            const auto *texel = &image.pixels[(static_cast<std::size_t>(y) * image.width + x) * 4];
            sum +=
                .2126f * linear(texel[0]) + .7152f * linear(texel[1]) + .0722f * linear(texel[2]);
        }
        const auto average = sum / static_cast<double>(mesh.vertices.size());
        std::cout << entry.path().filename().string() << " sampled albedo luminance=" << average
                  << '\n';
        require(average > .06, "Blueprint samples a near-black albedo at its mesh UVs (pair the "
                               "model with its own base-colour texture): " +
                                   entry.path().filename().string());
        ++checked;
    }
    require(checked >= 4, "expected the starter Blueprints that use imported models");
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_third_party_asset_tests <source-assets-root>");
        const std::filesystem::path root = argv[1];
        const std::filesystem::path pack = "third-party";

        const auto mannequin =
            fps::resources::loadMesh(root, pack / "quaternius-ual" / "mannequin.glb");
        std::cout << "mannequin vertices=" << mannequin.vertices.size()
                  << " joints=" << mannequin.skeleton.size()
                  << " clips=" << mannequin.animations.size() << '\n';
        // 53 skin joints plus the retained armature root.
        require(mannequin.skeleton.size() >= 53, "mannequin must import its 53-joint skeleton");
        require(mannequin.skin.size() == mannequin.vertices.size(),
                "every mannequin vertex must carry skin influences");
        // Authored glTF normals must survive import: on a smooth body the corners of a triangle
        // carry different normals, which flat face normals never do.
        std::size_t smoothTriangles = 0;
        for (std::size_t i = 0; i + 2 < mannequin.indices.size(); i += 3) {
            const auto &a = mannequin.vertices[mannequin.indices[i]].normal;
            const auto &b = mannequin.vertices[mannequin.indices[i + 1]].normal;
            if (std::abs(a.x - b.x) + std::abs(a.y - b.y) + std::abs(a.z - b.z) > 1e-3f)
                ++smoothTriangles;
        }
        require(smoothTriangles > mannequin.indices.size() / 3 / 2,
                "mannequin must import smooth authored normals");
        for (const auto *clip : {"Idle_Loop", "Walk_Loop", "Jog_Fwd_Loop", "Sprint_Loop",
                                 "Jump_Start", "Jump_Loop", "Jump_Land", "Pistol_Idle_Loop",
                                 "Pistol_Shoot", "Pistol_Reload", "Pistol_Aim_Neutral"})
            require(hasClip(mannequin, clip), std::string("mannequin missing clip ") + clip);

        for (const auto *model : {"blaster-k.glb", "blaster-a.glb", "crate-medium.glb",
                                  "target-large.glb", "clip-large.glb"}) {
            const auto mesh =
                fps::resources::loadMesh(root, pack / "kenney-blaster-kit" / "models" / model);
            std::cout << model << " vertices=" << mesh.vertices.size() << '\n';
            require(!mesh.vertices.empty() && !mesh.indices.empty(),
                    std::string("blaster kit model must import geometry: ") + model);
        }
        const auto rifle =
            fps::resources::loadMesh(root, pack / "quaternius-guns" / "AssaultRifle2_1.glb");
        require(!rifle.vertices.empty() && rifle.authoredSize.z > .8f && rifle.authoredSize.z < .9f,
                "converted Quaternius rifle must import as a 0.85 m +Z-forward mesh");
        // Poly Haven arena props ship only their base-colour JPEG (the engine draws one albedo
        // texture per entity), so the geometry must import without the omitted PBR maps.
        for (const auto *model :
             {"barrel_01/Barrel_01.gltf", "barrel_03/barrel_03.gltf",
              "wooden_crate_01/wooden_crate_01.gltf", "wooden_crate_02/wooden_crate_02.gltf",
              "wooden_military_crate/wooden_military_crate.gltf",
              "concrete_road_barrier/concrete_road_barrier.gltf",
              "concrete_road_barrier_02/concrete_road_barrier_02.gltf"}) {
            const auto mesh = fps::resources::loadMesh(root, pack / "polyhaven" / model);
            std::cout << model << " vertices=" << mesh.vertices.size()
                      << " size=" << mesh.authoredSize.x << 'x' << mesh.authoredSize.y << 'x'
                      << mesh.authoredSize.z << '\n';
            require(!mesh.vertices.empty() && !mesh.indices.empty(),
                    std::string("Poly Haven prop must import geometry: ") + model);
            // Real-world metre scale: every prop is between 20 cm and 3 m on each axis.
            for (const auto extent :
                 {mesh.authoredSize.x, mesh.authoredSize.y, mesh.authoredSize.z})
                require(extent > .2f && extent < 3.f,
                        std::string("Poly Haven prop must be authored in metres: ") + model);
            const bool textured = std::any_of(mesh.vertices.begin(), mesh.vertices.end(),
                                              [](const auto &v) { return v.uv[0] != 0.f; });
            require(textured, std::string("Poly Haven prop must carry TEXCOORD_0: ") + model);
        }
        requireBlueprintAlbedoVisible(root);
        std::cout << "third-party assets imported\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
