#include "projects/fps-editor/blueprint-document.hpp"

#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

struct TemporaryRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-editor-blueprint-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryRoot() {
        std::filesystem::create_directories(path / "assets");
    }
    ~TemporaryRoot() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

} // namespace

int main() {
    try {
        using namespace fps;
        TemporaryRoot project;
        resources::ResourceManager resources(project.path / "assets");
        editor::BlueprintDocument document;
        document.create("weapons/rifle.fpsobj", "Rifle");
        require(document.dirty(), "new Blueprint document must start dirty");

        scene::WeaponComponent defaults;
        defaults.weaponId = "rifle";
        defaults.displayName = "Rifle";
        defaults.damage = 30;
        defaults.magazine = 24;
        document.blueprint.components.emplace_back(defaults);
        document.commit(scene::GameObjectBlueprint{"Rifle", {}});
        auto beforeEdit = document.blueprint;
        std::get<scene::WeaponComponent>(document.blueprint.components.front()).damage = 31;
        require(scene::validate(document.blueprint).empty(), "typed Blueprint edit must validate");
        document.commit(beforeEdit);
        require(document.undoEdit() && document.blueprint == beforeEdit,
                "Blueprint property edit must participate in undo");
        require(
            document.redoEdit() &&
                std::get<scene::WeaponComponent>(document.blueprint.components.front()).damage ==
                    31,
            "Blueprint property edit must participate in redo");

        beforeEdit = document.blueprint;
        document.blueprint.components.emplace_back(scene::MeshComponent{});
        require(scene::validate(document.blueprint).empty(),
                "supported component addition must preserve a valid typed composition");
        document.commit(beforeEdit);
        require(document.undoEdit() && document.blueprint.components.size() == 1 &&
                    document.redoEdit() && document.blueprint.components.size() == 2,
                "supported component addition must participate in undo and redo");
        beforeEdit = document.blueprint;
        document.blueprint.components.erase(document.blueprint.components.begin() + 1);
        document.commit(beforeEdit);
        require(document.undoEdit() && document.blueprint.components.size() == 2,
                "supported component removal must participate in undo");
        require(
            !scene::validate({"Rifle", {scene::MeshComponent{}, scene::MeshComponent{}}}).empty(),
            "duplicate typed components must be rejected immediately");

        document.save(resources);
        require(!document.dirty() &&
                    resources
                            .inspect(resources.identify(resources::ResourceKind::GameObject,
                                                        "weapons/rifle.fpsobj"))
                            .state == resources::ResourceState::Ready,
                "save must persist and reload the real ResourceManager-backed Blueprint");
        editor::BlueprintDocument reopened;
        reopened.load(scene::loadGameObjectBlueprint(resources, "weapons/rifle.fpsobj"),
                      "weapons/rifle.fpsobj");
        require(!reopened.dirty() && reopened.blueprint == document.blueprint,
                "opening the resource must restore the exact typed Blueprint document");

        scene::Scene scene;
        const auto inherited = scene.create("Rifle_A", {{1, 2, 3}, {1, 1, 1}}, false, {1, 1, 1, 1},
                                            1, 0, scene::disabledCollider());
        const auto overridden = scene.create("Rifle_B", {{4, 2, 3}, {1, 1, 1}}, false, {1, 1, 1, 1},
                                             1, 0, scene::disabledCollider());
        scene.setGameObjectInstance(inherited, "weapons/rifle.fpsobj");
        scene::GameObjectOverrides overrideValues;
        overrideValues.weapon = scene::WeaponComponentOverrides{.damage = 35.f};
        scene.setGameObjectInstance(overridden, "weapons/rifle.fpsobj", overrideValues);
        const auto sceneFile = project.path / "scene.fps";
        scene.save(sceneFile);
        auto loadedScene = scene::Scene::load(sceneFile);
        auto a = scene::resolveGameObjectInstance(resources, *loadedScene.find(inherited));
        auto b = scene::resolveGameObjectInstance(resources, *loadedScene.find(overridden));
        require(std::get<scene::WeaponComponent>(a.composition.components.front()).damage == 31 &&
                    std::get<scene::WeaponComponent>(b.composition.components.front()).damage == 35,
                "instances must resolve inherited defaults and explicit typed overrides");

        auto changedDefaults = reopened.blueprint;
        std::get<scene::WeaponComponent>(changedDefaults.components.front()).damage = 32;
        reopened.blueprint = changedDefaults;
        reopened.save(resources);
        a = scene::resolveGameObjectInstance(resources, *loadedScene.find(inherited));
        b = scene::resolveGameObjectInstance(resources, *loadedScene.find(overridden));
        require(
            std::get<scene::WeaponComponent>(a.composition.components.front()).damage == 32 &&
                std::get<scene::WeaponComponent>(b.composition.components.front()).damage == 35,
            "Blueprint reload must propagate new defaults without overwriting explicit overrides");
        loadedScene.save(sceneFile);
        loadedScene = scene::Scene::load(sceneFile);
        a = scene::resolveGameObjectInstance(resources, *loadedScene.find(inherited));
        b = scene::resolveGameObjectInstance(resources, *loadedScene.find(overridden));
        require(std::get<scene::WeaponComponent>(a.composition.components.front()).damage == 32 &&
                    std::get<scene::WeaponComponent>(b.composition.components.front()).damage == 35,
                "Scene reload must preserve the Blueprint reference and sparse override behavior");

        auto invalid = reopened.blueprint;
        std::get<scene::WeaponComponent>(invalid.components.front()).damage = -1;
        require(!scene::validate(invalid).empty(),
                "invalid typed edits must be rejected before save");
        reopened.blueprint = invalid;
        bool rejected = false;
        try {
            reopened.save(resources);
        } catch (const std::invalid_argument &) {
            rejected = true;
        }
        require(rejected && reopened.dirty(),
                "invalid Blueprint save must preserve the dirty authored document");

        bool missingReferenceRejected = false;
        auto missing = reopened.blueprint;
        std::get<scene::WeaponComponent>(missing.components.front()).damage = 30;
        missing.components.emplace_back(scene::MeshComponent{"missing.fpsmesh"});
        reopened.blueprint = missing;
        try {
            reopened.save(resources);
        } catch (const std::exception &) {
            missingReferenceRejected = true;
        }
        require(missingReferenceRejected,
                "missing component resources must fail Blueprint save with manager diagnostics");

        std::cout << "Editor Blueprint document, validation, save/reload, undo/redo, instance "
                     "propagation and override preservation passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
