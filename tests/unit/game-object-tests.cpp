#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/scene.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <typename Function> void rejects(Function function, const char *message) {
    try {
        function();
    } catch (const std::exception &error) {
        if (std::string(error.what()).find(message) != std::string::npos)
            return;
        throw std::runtime_error("wrong rejection diagnostic");
    }
    throw std::runtime_error("invalid game-object data was accepted");
}

struct TemporaryRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-game-object-tests-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryRoot() {
        if (!std::filesystem::create_directory(path))
            throw std::runtime_error("could not create game-object fixture root");
    }
    ~TemporaryRoot() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

fps::scene::GameObjectBlueprint rifleBlueprint(float damage, int magazine) {
    using namespace fps::scene;
    WeaponComponent weapon;
    weapon.weaponId = "rifle-variant";
    weapon.displayName = "Rifle Variant";
    weapon.damage = damage;
    weapon.magazine = magazine;
    return {"Rifle Variant", {weapon}};
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_game_object_tests <built-assets-root>");
        using namespace fps;
        TemporaryRoot fixture;
        std::filesystem::copy_file(std::filesystem::path(argv[1]) / "checker.bmp",
                                   fixture.path / "surface.bmp");

        scene::GameObjectBlueprint authored{
            "Rifle Pickup",
            {scene::MeshComponent{"", "surface.bmp", {1, .8f, .7f, 1}, 2},
             scene::ColliderComponent{scene::ColliderShape::Box, scene::ColliderMotion::Static,
                                      true, true},
             scene::WeaponComponent{"rifle-pickup", "Rifle Pickup", scene::WeaponFireMode::Hitscan,
                                    35, .15f, 12, 36, 1.25f, 90}}};
        require(scene::validate(authored).empty(), "valid typed composition must validate");
        const auto assetPath = fixture.path / "rifle.fpsobj";
        scene::saveGameObjectBlueprint(assetPath, authored);

        resources::ResourceManager manager(fixture.path);
        scene::GameObjectBlueprint animatedBlueprint{
            "Animated Flag",
            {scene::MeshComponent{"imports/flag.fpsmesh"},
             scene::AnimationComponent{"wave", 1.25f, true}}};
        require(scene::validate(animatedBlueprint).empty(),
                "typed AnimationComponent values must validate in a Blueprint");
        scene::saveGameObjectBlueprint(fixture.path / "animated.fpsobj", animatedBlueprint);
        const auto reloadedAnimation = scene::loadGameObjectBlueprint(manager, "animated.fpsobj");
        require(reloadedAnimation == animatedBlueprint &&
                    scene::gameObjectComponentSchemas().size() == 4,
                "AnimationComponent schema and values must survive Blueprint serialization");
        auto invalidAnimation = animatedBlueprint;
        std::get<scene::AnimationComponent>(invalidAnimation.components[1]).playbackSpeed = 20;
        require(!scene::validate(invalidAnimation).empty(),
                "AnimationComponent must reject unsafe playback speeds");
        const auto composed = scene::resolveGameObjectInstance(manager, "rifle.fpsobj");
        const auto blueprintId =
            manager.identify(resources::ResourceKind::GameObject, "rifle.fpsobj");
        const auto textureId = manager.identify(resources::ResourceKind::Image, "surface.bmp");
        const auto info = manager.inspect(blueprintId);
        require(
            info.state == resources::ResourceState::Ready && info.revision == 1 &&
                std::find(info.dependencies.begin(), info.dependencies.end(), textureId) !=
                    info.dependencies.end(),
            "Blueprint identity, Ready lifecycle and mesh-resource dependency must use manager");
        resources::ResourceManager reopenedManager(fixture.path);
        const auto reopened = scene::resolveGameObjectInstance(reopenedManager, "rifle.fpsobj");
        const auto reopenedInfo = reopenedManager.inspect(blueprintId);
        require(reopened.displayName == "Rifle Pickup" &&
                    std::find(reopenedInfo.dependencies.begin(), reopenedInfo.dependencies.end(),
                              textureId) != reopenedInfo.dependencies.end(),
                "Blueprint identity and resource dependencies must persist across manager restart");
        require(composed.components.size() == 3 &&
                    std::get<scene::WeaponComponent>(composed.components[2]).damage == 35,
                "runtime resolution must reproduce the serialized typed component composition");

        scene::Scene instances;
        const auto entity = instances.create("Rifle", {{2, 3, 4}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1,
                                             0, scene::disabledCollider());
        scene::GameObjectOverrides overrides;
        overrides.weapon = scene::WeaponComponentOverrides{.damage = 55.0f, .magazine = 8};
        instances.setGameObjectInstance(entity, "rifle.fpsobj", overrides);
        const auto scenePath = fixture.path / "instance.fps";
        instances.save(scenePath);
        const auto loadedScene = scene::Scene::load(scenePath);
        require(loadedScene.sameContent(instances) &&
                    loadedScene.find(entity)->transform.position.x == 2 &&
                    loadedScene.find(entity)->gameObject &&
                    loadedScene.find(entity)->gameObject->blueprintResource == "rifle.fpsobj",
                "scene must preserve stable instance identity, Blueprint reference and transform");
        const auto resolvedOverride =
            scene::resolveGameObjectInstance(manager, *loadedScene.find(entity));
        require(
            resolvedOverride.entity.transform.position.x == 2 && resolvedOverride.entity.mesh &&
                resolvedOverride.entity.textureAsset == "surface.bmp" &&
                resolvedOverride.entity.collider.shape == scene::ColliderShape::Box &&
                std::get<scene::WeaponComponent>(resolvedOverride.composition.components[2])
                        .damage == 55 &&
                std::get<scene::WeaponComponent>(resolvedOverride.composition.components[2])
                        .magazine == 8,
            "scene instance identity/Transform and sparse typed overrides must resolve together");

        auto second = rifleBlueprint(70, 5);
        const auto secondPath = fixture.path / "second.fpsobj";
        scene::saveGameObjectBlueprint(secondPath, second);
        const auto secondWeapon = scene::loadWeaponComponent(manager, "second.fpsobj");
        require(secondWeapon.damage == 70 && secondWeapon.magazine == 5,
                "multiple Blueprint variants must resolve into the shared WeaponComponent type");

        auto invalid = authored;
        std::get<scene::WeaponComponent>(invalid.components.back()).damage = -1;
        require(!scene::validate(invalid).empty(),
                "negative damage must produce validation errors");
        rejects([&] { scene::saveGameObjectBlueprint(fixture.path / "invalid.fpsobj", invalid); },
                "weapon.damage");
        auto invalidReference = authored;
        std::get<scene::MeshComponent>(invalidReference.components.front()).meshResource =
            "../escape.fpsmesh";
        require(!scene::validate(invalidReference).empty(),
                "out-of-project resource references must be rejected during validation");
        rejects([&] { instances.setGameObjectInstance(entity, "../outside.fpsobj"); },
                "outside project root");
        scene::GameObjectOverrides badOverrides;
        badOverrides.weapon = scene::WeaponComponentOverrides{.damage = -5.0f};
        rejects([&] { instances.setGameObjectInstance(entity, "rifle.fpsobj", badOverrides); },
                "supported finite ranges");

        {
            std::ofstream malformed(fixture.path / "future.fpsobj", std::ios::binary);
            malformed << "fps-game-object 8\nname \"Future\"\n";
        }
        rejects([&] { scene::loadGameObjectBlueprint(manager, "future.fpsobj"); },
                "unsupported or malformed header");
        const auto futureId =
            manager.identify(resources::ResourceKind::GameObject, "future.fpsobj");
        require(manager.inspect(futureId).state == resources::ResourceState::Failed,
                "unknown serialized versions must fail the Blueprint resource lifecycle");
        {
            std::ofstream unknown(fixture.path / "unknown.fpsobj", std::ios::binary);
            unknown << "fps-game-object 1\nname \"Unknown\"\ncomponent door\n";
        }
        rejects([&] { scene::loadGameObjectBlueprint(manager, "unknown.fpsobj"); },
                "unknown component type");

        const auto missing = manager.loadGameObject("missing.fpsobj");
        require(missing.info.state == resources::ResourceState::Missing &&
                    !missing.info.diagnostic.describe().empty(),
                "missing Blueprint resources must be distinguishable and actionable");

        scene::GameObjectBlueprint dependent{"Textured Prop",
                                             {scene::MeshComponent{"", "late-texture.bmp"}}};
        scene::saveGameObjectBlueprint(fixture.path / "dependent.fpsobj", dependent);
        rejects([&] { scene::resolveGameObjectInstance(manager, "dependent.fpsobj"); },
                "texture dependency unavailable");
        const auto dependentId =
            manager.identify(resources::ResourceKind::GameObject, "dependent.fpsobj");
        require(manager.inspect(dependentId).state == resources::ResourceState::Failed,
                "unavailable component resources must fail the owning Blueprint lifecycle");
        require(manager.inspect(dependentId).diagnostic.code ==
                    resources::ResourceError::DependencyMissing,
                "missing component resources must produce a dependency diagnostic code");
        std::filesystem::copy_file(std::filesystem::path(argv[1]) / "checker.bmp",
                                   fixture.path / "late-texture.bmp");
        const auto recovered = scene::resolveGameObjectInstance(manager, "dependent.fpsobj");
        require(recovered.displayName == "Textured Prop" &&
                    manager.inspect(dependentId).state == resources::ResourceState::Ready,
                "restoring a referenced asset must recover Blueprint resolution");

        auto reloadedDefinition = authored;
        std::get<scene::WeaponComponent>(reloadedDefinition.components.back()).damage = 37;
        scene::saveGameObjectBlueprint(assetPath, reloadedDefinition);
        const auto revisionBefore = manager.inspect(blueprintId).revision;
        require(manager.reloadGameObject("rifle.fpsobj") &&
                    scene::loadWeaponComponent(manager, "rifle.fpsobj").damage == 37 &&
                    manager.inspect(blueprintId).revision > revisionBefore,
                "explicit ResourceManager reload must provide the changed typed definition");
        std::cout << "Game-object Blueprint serialization, typed validation, resource lifecycle, "
                     "dependencies, scene instances, overrides and composition passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
