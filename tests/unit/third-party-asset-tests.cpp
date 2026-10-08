// Imports the bundled CC0 showcase assets through the real engine importers so a pack update or
// importer change that breaks them fails in CI instead of in the editor.
#include "engine/resources/mesh.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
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
        std::cout << "third-party assets imported\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
