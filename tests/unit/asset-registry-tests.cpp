#include "engine/resources/asset-registry.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/scene.hpp"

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

std::string readText(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("expected starter project fixture path");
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
        fps::resources::AssetQuery query;
        query.text = "BROKEN";
        query.tagsByAsset[blueprint.value] = {"Gameplay/Weapon"};
        require(registry.search(query).size() == 1,
                "search should be case-insensitive across asset names and tags");
        query.text = "weapon";
        require(registry.search(query).size() == 1, "search should match registry-known tags");
        query.kind = fps::resources::ResourceKind::Mesh;
        require(registry.search(query).empty(), "kind filter should narrow search results");
        query.kind.reset();
        query.state = fps::resources::ResourceState::Missing;
        require(registry.search(query).size() == 1,
                "validation state filter should narrow results");
        query.state = fps::resources::ResourceState::Ready;
        require(registry.search(query).empty(),
                "validation state filter should exclude other states");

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

        const auto fixture = temp.path / "fixture";
        const auto fixtureAssets = fixture / "assets";
        std::filesystem::create_directories(fixtureAssets / "gameobjects");
        std::filesystem::copy_file(std::filesystem::path(argv[1]) /
                                       "assets/gameobjects/animated-flag.fpsmesh",
                                   fixtureAssets / "gameobjects" / "original.fpsmesh");
        write(fixtureAssets / "gameobjects" / "fixture.fpsobj",
              "fps-game-object 1\nname \"Fixture Object\"\ncomponent mesh\nmesh "
              "\"gameobjects/original.fpsmesh\"\ntexture \"\"\ntint 1 1 1 1\ntiling "
              "1\nendcomponent\n");
        fps::resources::ResourceManager fixtureManager(fixtureAssets);
        fps::scene::Scene fixtureScene;
        const auto actor = fixtureScene.create("Fixture", {}, false, {1, 1, 1, 1}, 1, 0);
        fixtureScene.setGameObjectInstance(actor, "gameobjects/fixture.fpsobj");
        const auto scenePath = fixture / "scenes" / "fixture.fps";
        std::filesystem::create_directories(scenePath.parent_path());
        fixtureScene.save(scenePath);
        fps::resources::AssetRegistry fixtureRegistry(fixtureManager, fixtureAssets);
        fixtureRegistry.scan();
        fixtureRegistry.renameMove("gameobjects/original.fpsmesh", "nested/moved.fpsmesh");
        const auto reloaded = fps::scene::Scene::load(scenePath);
        require(reloaded.find(actor)->gameObject->blueprintResource == "gameobjects/fixture.fpsobj",
                "scene's Blueprint reference should remain intact");
        const auto resolved =
            fps::scene::resolveGameObjectInstance(fixtureManager, *reloaded.find(actor));
        require(resolved.composition.displayName == "Fixture Object",
                "Blueprint and its moved mesh should still resolve through the scene");
        const auto reloadedBlueprint =
            fps::scene::loadGameObjectBlueprint(fixtureManager, "gameobjects/fixture.fpsobj");
        const auto &meshComponent =
            std::get<fps::scene::MeshComponent>(reloadedBlueprint.components.front());
        require(meshComponent.meshResource == "nested/moved.fpsmesh",
                "move should rewrite the referring Blueprint path");
        const auto beforeFailure = readText(scenePath);
        write(fixtureAssets / "nested" / "blocked.fpsmesh", "occupied");
        bool moveFailed = false;
        try {
            fixtureRegistry.renameMove("nested/moved.fpsmesh", "nested/blocked.fpsmesh");
        } catch (const std::exception &) {
            moveFailed = true;
        }
        require(moveFailed && std::filesystem::exists(fixtureAssets / "nested" / "moved.fpsmesh") &&
                    readText(scenePath) == beforeFailure,
                "failed move must preserve source and every reference document");
        const auto beforeBlueprintFailure =
            readText(fixtureAssets / "gameobjects" / "fixture.fpsobj");
        write(fixture / "invalid.fps", "fps-scene 999\nasset \"nested/moved.fpsmesh\"\n");
        bool validationFailed = false;
        try {
            fixtureRegistry.renameMove("nested/moved.fpsmesh", "nested/another.fpsmesh");
        } catch (const std::exception &) {
            validationFailed = true;
        }
        require(validationFailed &&
                    std::filesystem::exists(fixtureAssets / "nested" / "moved.fpsmesh") &&
                    readText(scenePath) == beforeFailure &&
                    readText(fixtureAssets / "gameobjects" / "fixture.fpsobj") ==
                        beforeBlueprintFailure,
                "invalid staged scene must reject move before mutating any project file");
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
