#include "projects/fps-editor/blueprint-document.hpp"
#include "projects/fps-editor/editor-transactions.hpp"
#include "projects/fps-editor/resolved-instance-cache.hpp"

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

        // A deterministic mixed-document sequence exercises the global ordering and saved
        // baselines, rather than two independent per-document stacks.
        scene::Scene editedScene;
        const auto actor = editedScene.create("Before", {}, false, {1, 1, 1, 1}, 1, 0);
        const auto savedScene = editedScene;
        const auto savedBlueprint = document.blueprint;
        document.savedBlueprint = document.blueprint;
        editor::EditorTransactions transactions;
        transactions.recordScene(editedScene);
        editedScene.find(actor)->name = "After";
        transactions.recordBlueprint(document.blueprint);
        document.blueprint.displayName = "Changed";
        require(!editedScene.sameContent(savedScene) && document.dirty(),
                "scene and Blueprint edits must independently become dirty");
        require(transactions.undo(editedScene, document) && !document.dirty() &&
                    editedScene.find(actor)->name == "After",
                "shared undo must first restore the latest Blueprint to its saved baseline");
        require(transactions.undo(editedScene, document) && editedScene.sameContent(savedScene),
                "shared undo must then restore the earlier scene transaction");
        require(transactions.redo(editedScene, document) && !editedScene.sameContent(savedScene) &&
                    !document.dirty(),
                "shared redo must replay scene edits in chronological order");
        require(transactions.redo(editedScene, document) && document.dirty(),
                "shared redo must replay Blueprint edits after scene edits");

        // One explicit scope groups changes across both documents into one atomic history step.
        const auto beforeGroupedScene = editedScene;
        const auto beforeGroupedBlueprint = document.blueprint;
        {
            auto transaction = transactions.begin();
            transaction.capture(editedScene);
            transaction.capture(document);
            editedScene.find(actor)->transform.position.x = 4;
            document.blueprint.displayName = "Grouped";
            transaction.commit();
        }
        require(transactions.undo(editedScene, document) &&
                    editedScene.sameContent(beforeGroupedScene) &&
                    document.blueprint == beforeGroupedBlueprint,
                "one scoped transaction must undo grouped scene and Blueprint changes atomically");
        require(transactions.redo(editedScene, document) &&
                    editedScene.find(actor)->transform.position.x == 4 &&
                    document.blueprint.displayName == "Grouped",
                "one scoped transaction must redo grouped scene and Blueprint changes atomically");
        require(transactions.undo(editedScene, document),
                "grouped edit must undo before branching");
        transactions.recordScene(editedScene);
        editedScene.find(actor)->name = "New branch";
        require(!transactions.canRedo(), "a new edit after undo must discard the redo branch");
        {
            auto cancelled = transactions.begin();
            cancelled.capture(editedScene);
            editedScene.find(actor)->name = "Cancelled";
        }
        require(editedScene.find(actor)->name == "New branch",
                "an abandoned transaction scope must roll back its captured scene");

        // Fuzz-style deterministic interleaving: every edit is undoable/redoable across both types.
        scene::Scene fuzzScene;
        const auto fuzzActor = fuzzScene.create("seed", {}, false, {1, 1, 1, 1}, 1, 0);
        const auto initialFuzzScene = fuzzScene;
        editor::BlueprintDocument fuzzBlueprint;
        fuzzBlueprint.load({"seed", {}}, "fuzz.fpsobj");
        const auto initialFuzzBlueprint = fuzzBlueprint.blueprint;
        auto fuzzHistory = editor::EditorTransactions{};
        std::uint32_t random = 0xC001D00Du;
        constexpr int edits = 96;
        auto expectedSceneName = std::string{"seed"};
        auto expectedBlueprintName = std::string{"seed"};
        for (int index = 0; index < edits; ++index) {
            random = random * 1664525u + 1013904223u;
            if (((random >> 16) & 1u) == 0) {
                fuzzHistory.recordScene(fuzzScene);
                expectedSceneName = "actor-" + std::to_string(index);
                fuzzScene.find(fuzzActor)->name = expectedSceneName;
            } else {
                fuzzHistory.recordBlueprint(fuzzBlueprint.blueprint);
                expectedBlueprintName = "blueprint-" + std::to_string(index);
                fuzzBlueprint.blueprint.displayName = expectedBlueprintName;
            }
        }
        for (int index = edits - 1; index >= 0; --index)
            require(fuzzHistory.undo(fuzzScene, fuzzBlueprint),
                    "mixed deterministic edit sequence must fully undo");
        require(fuzzScene.sameContent(initialFuzzScene) &&
                    fuzzBlueprint.blueprint == initialFuzzBlueprint && !fuzzBlueprint.dirty(),
                "fully undoing mixed edits must restore both original values and saved baseline");
        for (int index = 0; index < edits; ++index)
            require(fuzzHistory.redo(fuzzScene, fuzzBlueprint),
                    "mixed deterministic edit sequence must fully redo");
        require(fuzzScene.find(fuzzActor)->name == expectedSceneName &&
                    fuzzBlueprint.blueprint.displayName == expectedBlueprintName,
                "full mixed redo must reproduce the last edit to each document");

        editor::EditorTransactions bounded(3);
        scene::Scene boundedScene;
        const auto boundedActor = boundedScene.create("0", {}, false, {1, 1, 1, 1}, 1, 0);
        for (int index = 1; index <= 5; ++index) {
            bounded.recordScene(boundedScene);
            boundedScene.find(boundedActor)->name = std::to_string(index);
        }
        require(bounded.undo(boundedScene, fuzzBlueprint) &&
                    boundedScene.find(boundedActor)->name == "4" &&
                    bounded.undo(boundedScene, fuzzBlueprint) &&
                    boundedScene.find(boundedActor)->name == "3" &&
                    bounded.undo(boundedScene, fuzzBlueprint) &&
                    boundedScene.find(boundedActor)->name == "2" && !bounded.canUndo(),
                "bounded history must retain only the three newest transactions");

        scene::WeaponComponent defaults;
        defaults.weaponId = "rifle";
        defaults.displayName = "Rifle";
        defaults.damage = 30;
        defaults.magazine = 24;
        editor::EditorTransactions blueprintHistory;
        scene::Scene unusedScene;
        document.blueprint.components.emplace_back(defaults);
        blueprintHistory.recordBlueprint(scene::GameObjectBlueprint{"Rifle", {}});
        auto beforeEdit = document.blueprint;
        std::get<scene::WeaponComponent>(document.blueprint.components.front()).damage = 31;
        require(scene::validate(document.blueprint).empty(), "typed Blueprint edit must validate");
        blueprintHistory.recordBlueprint(beforeEdit);
        require(blueprintHistory.undo(unusedScene, document) && document.blueprint == beforeEdit,
                "Blueprint property edit must participate in undo");
        require(
            blueprintHistory.redo(unusedScene, document) &&
                std::get<scene::WeaponComponent>(document.blueprint.components.front()).damage ==
                    31,
            "Blueprint property edit must participate in redo");

        beforeEdit = document.blueprint;
        document.blueprint.components.emplace_back(scene::MeshComponent{});
        require(scene::validate(document.blueprint).empty(),
                "supported component addition must preserve a valid typed composition");
        blueprintHistory.recordBlueprint(beforeEdit);
        require(blueprintHistory.undo(unusedScene, document) &&
                    document.blueprint.components.size() == 1 &&
                    blueprintHistory.redo(unusedScene, document) &&
                    document.blueprint.components.size() == 2,
                "supported component addition must participate in undo and redo");
        beforeEdit = document.blueprint;
        document.blueprint.components.erase(document.blueprint.components.begin() + 1);
        blueprintHistory.recordBlueprint(beforeEdit);
        require(blueprintHistory.undo(unusedScene, document) &&
                    document.blueprint.components.size() == 2,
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

        // ADR 0049: the viewport's resolved-instance cache re-resolves when the instance's
        // overrides change or a Blueprint save invalidates it.
        {
            editor::ResolvedInstanceCache cache;
            scene::Entity instance;
            instance.id = 5;
            instance.gameObject = scene::GameObjectInstance{"crate.fpsobj", {}};
            const auto stamp = std::filesystem::file_time_type::clock::now();
            const auto resolve = [](const scene::Entity &value) {
                auto resolved = value;
                resolved.collider.friction =
                    value.gameObject->overrides.collider.empty() ? .2f : 3.f;
                return resolved;
            };
            (void)cache.get(instance, stamp, resolve);
            (void)cache.get(instance, stamp, resolve);
            require(cache.resolveCount() == 1, "an unchanged instance is served from the cache");
            cache.invalidate();
            (void)cache.get(instance, stamp, resolve);
            require(cache.resolveCount() == 2, "a Blueprint save invalidates cached instances");
            scene::ColliderComponent values;
            values.friction = 3;
            instance.gameObject->overrides.collider.set(scene::ColliderFieldFriction, values);
            const auto &entry = cache.get(instance, stamp, resolve);
            require(cache.resolveCount() == 3 && entry.resolved.collider.friction == 3.f,
                    "an override edit re-resolves the instance");
            (void)cache.get(instance, stamp + std::chrono::seconds(1), resolve);
            require(cache.resolveCount() == 4, "a newer Blueprint file re-resolves");
            const auto &failed =
                cache.get(instance, std::nullopt, [](const scene::Entity &) -> scene::Entity {
                    throw std::runtime_error("missing Blueprint");
                });
            require(failed.failed && !failed.valid, "a failed resolve is reported, not cached");
        }

        std::cout << "Editor Blueprint document, validation, save/reload, undo/redo, instance "
                     "propagation and override preservation passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
