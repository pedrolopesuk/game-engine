#include "engine/resources/asset-registry.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}

struct TempRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-registry-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TempRoot() {
        std::filesystem::create_directories(path);
    }
    ~TempRoot() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

void write(const std::filesystem::path &path, const std::string &text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
}
} // namespace

int main() {
    try {
        TempRoot temp;
        const auto root = temp.path / "assets";
        std::filesystem::create_directories(root);
        // A missing referenced mesh makes the real Blueprint resolver fail validation.
        write(root / "gameobjects" / "broken.fpsobj",
              "fps-game-object 1\nname \"Broken\"\ncomponent mesh\nmesh \"missing.fpsmesh\"\n"
              "texture \"\"\ntint 1 1 1 1\ntiling 1\nendcomponent\n");
        fps::resources::ResourceManager manager(root);
        fps::resources::AssetRegistry registry(manager, root);
        registry.scan();
        require(registry.assets().size() == 1, "scan should index one supported asset");
        const auto blueprint =
            manager.identify(fps::resources::ResourceKind::GameObject, "gameobjects/broken.fpsobj");
        const auto missingMesh =
            manager.identify(fps::resources::ResourceKind::Mesh, "missing.fpsmesh");
        manager.registerDependency(blueprint, missingMesh);
        const auto issues = registry.validate();
        require(!issues.empty(), "broken Blueprint reference should fail validation");
        require(!registry.dependencies(blueprint).empty(),
                "registry should expose manager-built dependencies");
        require(!registry.referencers(missingMesh).empty(),
                "registry should expose manager-built referencers");

        write(root / "gameobjects" / "broken.fpsobj",
              "fps-game-object 1\nname \"Fixed\"\ncomponent mesh\nmesh \"triangle.fpsmesh\"\n"
              "texture \"\"\ntint 1 1 1 1\ntiling 1\nendcomponent\n");
        write(root / "triangle.fpsmesh", "invalid deliberately");
        registry.refresh("gameobjects/broken.fpsobj");
        registry.refresh("triangle.fpsmesh");
        require(registry.assets().size() == 2, "incremental refresh should add changed asset");
        const auto renamed = root / "gameobjects" / "renamed.fpsobj";
        std::filesystem::rename(root / "gameobjects" / "broken.fpsobj", renamed);
        registry.refresh("gameobjects/broken.fpsobj");
        registry.refresh("gameobjects/renamed.fpsobj");
        require(std::none_of(registry.assets().begin(), registry.assets().end(),
                             [](const auto &a) { return a.path == "gameobjects/broken.fpsobj"; }),
                "rename should remove prior path identity");
        require(std::any_of(registry.assets().begin(), registry.assets().end(),
                            [](const auto &a) { return a.path == "gameobjects/renamed.fpsobj"; }),
                "rename should register new path identity");
        const auto namingIssues =
            registry.validate([](const auto &) { return std::string("naming rule failure"); });
        require(namingIssues.size() >= 2, "naming hook should report its validation failures");
        std::cout << "Asset registry scan, query, refresh, rename, and validation checks passed.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Asset registry test failure: " << error.what() << '\n';
        return 1;
    }
}
