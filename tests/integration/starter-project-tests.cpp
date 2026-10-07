#include "engine/animation/animation-system.hpp"
#include "engine/audio/audio-system.hpp"
#include "engine/core/input.hpp"
#include "engine/navigation/navigation-system.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/scene.hpp"
#include "gameplay/fps/player.hpp"
#include "projects/fps-editor/project.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

struct TemporaryRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-starter-project-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryRoot() {
        require(std::filesystem::create_directory(path), "starter fixture root must be new");
    }
    ~TemporaryRoot() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<fps::scene::Entity> resolve(fps::resources::ResourceManager &resources,
                                        const fps::scene::Scene &scene) {
    auto entities = scene.worldEntities();
    for (auto &entity : entities)
        if (entity.gameObject)
            entity = fps::scene::resolveGameObjectInstance(resources, entity).entity;
    return entities;
}

std::string fileContents(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

fps::gameplay::PlayerFrame fireOnce(const std::vector<fps::scene::Entity> &entities,
                                    const fps::scene::WeaponComponent &weapon) {
    fps::gameplay::Player player(entities, {}, weapon);
    fps::core::InputState input;
    input.setFocused(true);
    input.addMouseMotion(0, -101);
    player.advance(input, 0);
    input.beginFrame();
    input.setButton(fps::core::InputButton::MouseLeft, true);
    return player.advance(input, 1.0 / 60);
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_starter_project_tests <starter-project-root>");
        using namespace fps;
        const auto project =
            editor::ProjectDocument::load(std::filesystem::path(argv[1]) / "starter.fpsproj");
        resources::ResourceManager resources(project.assetRoot());
        auto authored = scene::Scene::load(project.sceneFile());
        require(authored.entities().size() == 14,
                "starter scene must contain arena geometry, targets, banner and audio emitter");
        const auto authoredSceneBytes = fileContents(project.sceneFile());
        require(
            std::all_of(authored.entities().begin(), authored.entities().end(),
                        [](const scene::Entity &entity) { return entity.gameObject.has_value(); }),
            "every starter arena object must be a GameObjectInstance");
        auto entities = resolve(resources, authored);
        const auto targetCount =
            std::count_if(entities.begin(), entities.end(),
                          [](const auto &entity) { return entity.collider.target != 0; });
        require(targetCount == 3, "resolved starter scene must expose three damageable targets");
        const auto *signal = authored.find(14);
        require(signal && signal->gameObject,
                "starter arena must author a stable-identity positional emitter");
        const auto resolvedSignal = scene::resolveGameObjectInstance(resources, *signal);
        const auto emitterComponent =
            std::find_if(resolvedSignal.composition.components.begin(),
                         resolvedSignal.composition.components.end(), [](const auto &component) {
                             return std::holds_alternative<scene::AudioEmitterComponent>(component);
                         });
        require(emitterComponent != resolvedSignal.composition.components.end(),
                "starter signal Blueprint must resolve its typed AudioEmitterComponent");
        const auto emitterSettings = std::get<scene::AudioEmitterComponent>(*emitterComponent);
        const auto emitterClip = resources.loadAudio(emitterSettings.audioResource);
        const auto firingClip = resources.loadAudio("audio/rifle-shot.wav");
        require(emitterClip && emitterClip.data->channels == 1 &&
                    emitterClip.data->durationSeconds <=
                        fps::resources::AudioClip::maximumDurationSeconds &&
                    firingClip && firingClip.data->sampleRate == 48000,
                "starter looping and firing WAVs must load as real bounded audio resources");
        audio::AudioSystem offlineAudio(false);
        const auto emitterPlayback =
            offlineAudio.play(emitterClip, {.position = signal->transform.position,
                                            .gain = emitterSettings.gain,
                                            .minimumDistance = emitterSettings.minimumDistance,
                                            .maximumDistance = emitterSettings.maximumDistance,
                                            .spatial = true,
                                            .loop = emitterSettings.loop});
        require(emitterPlayback && emitterSettings.loop &&
                    offlineAudio.state(emitterPlayback.handle) == audio::PlaybackState::Playing,
                "authored positional loop must start without requiring a physical audio device");
        const auto *banner = authored.find(13);
        require(banner && banner->gameObject,
                "starter arena must author a reusable banner instance");
        const auto resolvedBanner = scene::resolveGameObjectInstance(resources, *banner);
        const auto meshComponent =
            std::find_if(resolvedBanner.composition.components.begin(),
                         resolvedBanner.composition.components.end(), [](const auto &component) {
                             return std::holds_alternative<scene::MeshComponent>(component);
                         });
        const auto animationComponent =
            std::find_if(resolvedBanner.composition.components.begin(),
                         resolvedBanner.composition.components.end(), [](const auto &component) {
                             return std::holds_alternative<scene::AnimationComponent>(component);
                         });
        require(meshComponent != resolvedBanner.composition.components.end() &&
                    animationComponent != resolvedBanner.composition.components.end(),
                "banner Blueprint must resolve its typed mesh and animation components");
        const auto bannerMesh =
            resources.loadMesh(std::get<scene::MeshComponent>(*meshComponent).meshResource);
        require(bannerMesh && bannerMesh.data->skeleton.size() == 3 &&
                    bannerMesh.data->animations.size() == 1 &&
                    bannerMesh.data->animations.front().name == "wave",
                "starter banner resource must contain its original three-joint waving clip");
        animation::AnimationSystem bannerPlayback;
        const auto &bannerAnimation = std::get<scene::AnimationComponent>(*animationComponent);
        bannerPlayback.play(
            banner->id, bannerMesh.data,
            {bannerAnimation.clip, bannerAnimation.playbackSpeed, bannerAnimation.loop});
        bannerPlayback.advance(.5);
        const auto deformedBanner = bannerPlayback.deform(banner->id);
        require(
            deformedBanner.size() == bannerMesh.data->vertices.size() &&
                std::any_of(deformedBanner.begin(), deformedBanner.end(),
                            [&](const auto &vertex) {
                                const auto index =
                                    static_cast<std::size_t>(&vertex - deformedBanner.data());
                                const auto &original = bannerMesh.data->vertices[index];
                                return std::abs(vertex.position.x - original.position.x) > .001f ||
                                       std::abs(vertex.position.y - original.position.y) > .001f;
                            }),
            "starter banner playback must produce visible CPU-skinned geometry");

        const auto rifleA = scene::loadWeaponComponent(resources, "gameobjects/rifle-a.fpsobj");
        const auto rifleB = scene::loadWeaponComponent(resources, "gameobjects/rifle-b.fpsobj");
        require(rifleA.weaponId != rifleB.weaponId && rifleA.damage == 25 && rifleB.damage == 50 &&
                    rifleA.magazine == 30 && rifleB.magazine == 12 &&
                    rifleA.fireInterval != rifleB.fireInterval,
                "both Blueprint assets must supply distinct validated Combat configuration");
        const auto hitA = fireOnce(entities, rifleA);
        const auto hitB = fireOnce(entities, rifleB);
        const auto centerA = std::find_if(hitA.targets.begin(), hitA.targets.end(),
                                          [](const auto &target) { return target.id == 2; });
        const auto centerB = std::find_if(hitB.targets.begin(), hitB.targets.end(),
                                          [](const auto &target) { return target.id == 2; });
        require(hitA.combat.hits == 1 && centerA != hitA.targets.end() && centerA->health == 75 &&
                    hitA.weapon.magazine == 29,
                "Rifle A must shoot the authored target and apply its configured damage/ammo");
        const auto firingPlayback =
            hitA.combat.shots > 0
                ? offlineAudio.playOneShot(firingClip.data, hitA.camera.position, .9f)
                : audio::PlayResult{};
        require(
            hitA.combat.shots > 0 && static_cast<bool>(firingPlayback),
            "actual CombatEvents shots must produce an application-level audio playback request");
        require(hitB.combat.hits == 1 && centerB != hitB.targets.end() && centerB->health == 50 &&
                    hitB.weapon.magazine == 11,
                "Rifle B must use the same Combat path with its different data");

        gameplay::Player reloadPlayer(entities, {}, rifleB);
        core::InputState reloadInput;
        reloadInput.setFocused(true);
        reloadInput.addMouseMotion(0, -101);
        reloadPlayer.advance(reloadInput, 0);
        reloadInput.beginFrame();
        reloadInput.setButton(core::InputButton::MouseLeft, true);
        reloadPlayer.advance(reloadInput, 1.0 / 60);
        reloadInput.beginFrame();
        reloadInput.setButton(core::InputButton::MouseLeft, false);
        reloadInput.setButton(core::InputButton::R, true);
        auto reloadState = reloadPlayer.advance(reloadInput, 1.0 / 60);
        require(reloadState.weapon.reloading, "Blueprint weapon must start a manual reload");
        for (int tick = 0; tick < 100; ++tick) {
            reloadInput.beginFrame();
            reloadState = reloadPlayer.advance(reloadInput, 1.0 / 60);
        }
        require(!reloadState.weapon.reloading && reloadState.weapon.magazine == rifleB.magazine,
                "Blueprint reload duration/capacity must affect runtime ammunition");

        gameplay::Player targetPlayer(entities, {}, rifleB);
        core::InputState targetInput;
        targetInput.setFocused(true);
        targetInput.addMouseMotion(0, -101);
        targetPlayer.advance(targetInput, 0);
        targetInput.beginFrame();
        targetInput.setButton(core::InputButton::MouseLeft, true);
        gameplay::PlayerFrame targetState;
        for (int tick = 0; tick < 20; ++tick) {
            targetInput.beginFrame();
            targetInput.setButton(core::InputButton::MouseLeft, true);
            targetState = targetPlayer.advance(targetInput, 1.0 / 60);
        }
        const auto defeated = std::find_if(targetState.targets.begin(), targetState.targets.end(),
                                           [](const auto &target) { return target.id == 2; });
        require(defeated != targetState.targets.end() && !defeated->alive && defeated->health == 0,
                "Rifle B must defeat a target using Blueprint-configured damage");
        targetInput.beginFrame();
        targetInput.setButton(core::InputButton::MouseLeft, false);
        targetInput.setButton(core::InputButton::F, true);
        targetState = targetPlayer.advance(targetInput, 1.0 / 60);
        const auto restored = std::find_if(targetState.targets.begin(), targetState.targets.end(),
                                           [](const auto &target) { return target.id == 2; });
        require(restored != targetState.targets.end() && restored->alive &&
                    restored->health == restored->maxHealth &&
                    targetState.weapon.magazine == rifleB.magazine,
                "restart must restore target health and weapon state");

        gameplay::Player mover(entities);
        core::InputState movement;
        movement.setFocused(true);
        movement.setButton(core::InputButton::A, true);
        gameplay::PlayerFrame moved;
        for (int tick = 0; tick < 30; ++tick) {
            movement.beginFrame();
            moved = mover.advance(movement, 1.0 / 60);
        }
        require(std::abs(moved.state.feet.x + 2) < .03f && moved.state.grounded,
                "starter scene colliders must support the existing FPS player movement");

        gameplay::Player emptyWorldPlayer(std::span<const scene::Entity>{});
        core::InputState fallInput;
        fallInput.setFocused(true);
        gameplay::PlayerFrame fallen;
        for (int tick = 0; tick < 300 && fallen.alive; ++tick) {
            fallInput.beginFrame();
            fallen = emptyWorldPlayer.advance(fallInput, 1.0 / 60);
        }
        require(!fallen.alive && fallen.health == 0,
                "falling outside the arena must reach the bounded player death state");
        fallInput.beginFrame();
        fallInput.setButton(core::InputButton::F, true);
        const auto restarted = emptyWorldPlayer.advance(fallInput, 1.0 / 60);
        require(restarted.alive && restarted.health == 100 &&
                    std::abs(restarted.state.feet.z - 3) < .01f,
                "the existing reset control must restore player health and spawn state");

        TemporaryRoot copy;
        std::filesystem::copy(project.root(), copy.path / "project",
                              std::filesystem::copy_options::recursive);
        const auto copiedProject =
            editor::ProjectDocument::load(copy.path / "project/starter.fpsproj");
        auto reloadedScene = scene::Scene::load(copiedProject.sceneFile());
        const auto before = reloadedScene;
        reloadedScene.save(copiedProject.sceneFile());
        reloadedScene = scene::Scene::load(copiedProject.sceneFile());
        require(reloadedScene.sameContent(before) && reloadedScene.entities().size() == 14,
                "starter project scene must survive project-backed save/reload unchanged");
        const auto copiedSceneBytesBeforeNavigation = fileContents(copiedProject.sceneFile());
        resources::ResourceManager copiedResources(copiedProject.assetRoot());
        for (const auto *weaponPath : {"gameobjects/rifle-a.fpsobj", "gameobjects/rifle-b.fpsobj"})
            require(scene::loadWeaponComponent(copiedResources, weaponPath).magazine > 0,
                    "copied project weapon Blueprints must reload through ResourceManager");
        const auto navigationData = navigation::NavigationSystem::bake(entities);
        const auto navPath = std::filesystem::path("navigation/scenes/starter_arena.fpsnav");
        resources::saveNavigationData(copiedProject.assetRoot() / navPath, navigationData);
        const auto loadedNavigation = copiedResources.loadNavigation(navPath);
        require(static_cast<bool>(loadedNavigation),
                "starter arena bake must reload through the project's ResourceManager");
        navigation::NavigationSystem starterNavigation(*loadedNavigation.data);
        const auto starterRoute = starterNavigation.findPath({-5, 0, -4}, {5, 0, -4});
        require(starterRoute && starterRoute.points.size() > 2,
                "starter arena navigation must route around the authored center cover");
        require(std::any_of(starterRoute.points.begin(), starterRoute.points.end(),
                            [](core::Vec3 point) {
                                return std::abs(point.x) < 1.1f && std::abs(point.z + 4) > 1.f;
                            }),
                "starter route must turn around the center cover instead of crossing it");
        require(fileContents(copiedProject.sceneFile()) == copiedSceneBytesBeforeNavigation,
                "baking navigation must not modify the authored starter scene");
        require(offlineAudio.stop(emitterPlayback.handle) &&
                    offlineAudio.stop(firingPlayback.handle) &&
                    fileContents(project.sceneFile()) == authoredSceneBytes,
                "runtime emitter/shot start-stop must leave the authored scene byte-for-byte "
                "unchanged");

        std::cout
            << "Starter project/scene, Blueprint arena resolution, two Combat weapon variants, "
               "navigation bake/query, movement, reload, fall-death/reset and save/reload passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
