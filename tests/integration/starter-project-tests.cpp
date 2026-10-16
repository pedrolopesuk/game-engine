#include "engine/animation/animation-system.hpp"
#include "engine/audio/audio-system.hpp"
#include "engine/core/input.hpp"
#include "engine/gameplay/gameplay-framework.hpp"
#include "engine/navigation/navigation-system.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/scene.hpp"
#include "engine/script/script.hpp"
#include "gameplay/fps/bot-squad.hpp"
#include "gameplay/fps/bot.hpp"
#include "gameplay/fps/player.hpp"
#include "gameplay/graph-runtime.hpp"
#include "projects/fps-editor/project.hpp"

#include <algorithm>
#include <array>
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
    input.addMouseMotion(0, -42);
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
        const auto thirdPersonLevel =
            scene::Scene::load(std::filesystem::path(argv[1]) / "scenes" / "third-person-test.fps");
        require(thirdPersonLevel.world().gameModeOverride ==
                        "game-modes/third-person.fpsgamemode" &&
                    std::count_if(thirdPersonLevel.entities().begin(),
                                  thirdPersonLevel.entities().end(),
                                  [](const auto &entity) { return entity.playerStart; }) == 1,
                "third-person test level must select its GameMode and provide a PlayerStart");
        const auto thirdPersonMode =
            gameplay::loadGameMode(resources, "game-modes/third-person.fpsgamemode");
        require(thirdPersonMode.cameraMode == scene::CameraMode::ThirdPerson &&
                    thirdPersonMode.hudWidget == "ui/third-person-hud.fpsui",
                "third-person GameMode must select its data-authored camera and HUD");
        require(authored.entities().size() == 69,
                "starter scene must contain the showcase layout, "
                "targets, props, banner, emitter, lights, bot and migrated volume");
        const auto authoredSceneBytes = fileContents(project.sceneFile());
        require(authoredSceneBytes.starts_with("fps-scene 19\n"),
                "the existing starter scene must load through the v19-to-v21 migrations");
        require(std::all_of(authored.entities().begin(), authored.entities().end(),
                            [](const scene::Entity &entity) {
                                return entity.gameObject.has_value() ||
                                       entity.postProcessVolume.has_value();
                            }) &&
                    std::count_if(authored.entities().begin(), authored.entities().end(),
                                  [](const scene::Entity &entity) {
                                      return entity.postProcessVolume &&
                                             entity.postProcessVolume->mode ==
                                                 scene::PostProcessVolumeMode::Unbound;
                                  }) == 1,
                "starter GameObjectInstances must retain one migrated Unbound post-process volume");
        auto entities = resolve(resources, authored);
        require(std::all_of(entities.begin(), entities.end(),
                            [](const auto &entity) {
                                return !entity.mesh || !entity.textureAsset.empty() ||
                                       !entity.materialAsset.empty();
                            }),
                "every visible starter-scene mesh must use its authored material, not the fallback "
                "checker");
        for (const auto *texture :
             {"third-party/kenney-prototype-textures/Light/texture_02.png",
              "third-party/kenney-prototype-textures/Dark/texture_02.png",
              "third-party/kenney-prototype-textures/Orange/texture_02.png"}) {
            const auto loaded = resources.loadImage(texture);
            require(
                loaded && loaded.data->width == 1024 && loaded.data->height == 1024,
                "the selected Kenney grid textures must resolve as 1024-square image resources");
        }
        const auto targetCount =
            std::count_if(entities.begin(), entities.end(),
                          [](const auto &entity) { return entity.collider.target != 0; });
        require(targetCount == 3, "resolved starter scene must expose three damageable targets");
        for (std::uint32_t targetId = 1; targetId <= 3; ++targetId) {
            const auto target =
                std::find_if(entities.begin(), entities.end(), [&](const auto &entity) {
                    return entity.collider.target == targetId;
                });
            require(target != entities.end() && target->gameObject &&
                        target->gameObject->blueprintResource ==
                            "gameobjects/training-target.fpsobj",
                    "the authored shooting row must retain all three training-target identities");
        }
        const auto dynamicCubeCount =
            std::count_if(entities.begin(), entities.end(), [](const auto &entity) {
                return entity.collider.motion == scene::ColliderMotion::Dynamic;
            });
        require(dynamicCubeCount == 4 &&
                    std::all_of(entities.begin(), entities.end(),
                                [](const auto &entity) {
                                    return entity.collider.motion !=
                                               scene::ColliderMotion::Dynamic ||
                                           (entity.collider.massKg == 3 &&
                                            entity.collider.restitution == .35f);
                                }),
                "starter physics cubes must be Dynamic with authored mass and restitution");
        for (const auto *model : {"third-party/kenney-blaster-kit/models/crate-small.glb",
                                  "third-party/kenney-blaster-kit/models/crate-medium.glb",
                                  "third-party/kenney-blaster-kit/models/crate-wide.glb",
                                  "third-party/kenney-blaster-kit/models/target-small.glb"}) {
            const auto loaded = resources.loadMesh(model);
            require(loaded && !loaded.data->vertices.empty(),
                    "Kenney crate and target GLBs must load through ResourceManager");
        }
        gameplay::Player spawnCheck(entities);
        core::InputState spawnInput;
        spawnInput.setFocused(true);
        const auto spawnFrame = spawnCheck.advance(spawnInput, 1.0 / 60.0);
        require(spawnFrame.state.grounded && std::abs(spawnFrame.state.feet.y) < .05f &&
                    std::abs(spawnFrame.state.feet.z - 3) < .01f,
                "the default first-person spawn must start grounded on the expanded floor");
        gameplay::GameplayGraphRuntime graphRuntime;
        graphRuntime.start(resources, authored.worldEntities());
        const auto scriptedTarget =
            std::find_if(entities.begin(), entities.end(),
                         [](const auto &entity) { return entity.collider.target != 0; });
        require(scriptedTarget != entities.end(), "starter script target must resolve");
        graphRuntime.hit(scriptedTarget->id, 25);
        require(std::any_of(graphRuntime.logs().begin(), graphRuntime.logs().end(),
                            [](const auto &message) {
                                return message.find("training-target-hit") != std::string::npos;
                            }),
                "starter target ScriptComponent must dispatch its OnHit graph behavior");
        const auto botInstance = std::find_if(
            authored.entities().begin(), authored.entities().end(), [](const auto &entity) {
                return entity.gameObject &&
                       entity.gameObject->blueprintResource == "gameobjects/starter-bot.fpsobj";
            });
        require(botInstance != authored.entities().end(),
                "starter arena must include the Blueprint-backed bot instance");
        const auto botDefinition = scene::resolveGameObjectInstance(resources, *botInstance);
        const auto botWeaponComponent =
            std::find_if(botDefinition.composition.components.begin(),
                         botDefinition.composition.components.end(), [](const auto &component) {
                             return std::holds_alternative<scene::WeaponComponent>(component);
                         });
        require(botWeaponComponent != botDefinition.composition.components.end() &&
                    std::get<scene::WeaponComponent>(*botWeaponComponent).weaponId ==
                        "starter-bot-rifle",
                "bot weapon must resolve from its data-driven Blueprint");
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

        TemporaryRoot graphFixture;
        std::filesystem::copy_file(project.assetRoot() / "gameobjects/animated-flag.fpsmesh",
                                   graphFixture.path / "banner.fpsmesh");
        animation::AnimationGraph assignedGraph;
        assignedGraph.entryState = "idle";
        assignedGraph.parameters.push_back({"moving", animation::ParameterKind::Boolean, 0, false});
        assignedGraph.nodes = {{"idle-clip", animation::GraphNodeKind::Clip, "wave"},
                               {"moving-clip", animation::GraphNodeKind::Clip, "wave"}};
        assignedGraph.states = {{"idle", "idle-clip"}, {"moving", "moving-clip"}};
        assignedGraph.transitions = {
            {"idle", "moving", 0, {"moving", animation::ConditionOperator::Equal, 0, true}}};
        animation::saveGraph(graphFixture.path / "move.fpanim", assignedGraph);
        resources::ResourceManager graphResources(graphFixture.path);
        const scene::GameObjectBlueprint graphDrivenBlueprint{
            "Graph Driven Flag",
            {scene::MeshComponent{"banner.fpsmesh"},
             scene::AnimationComponent{"", 1, true, "move.fpanim"}}};
        scene::saveGameObjectBlueprint(graphFixture.path / "flag.fpsobj", graphDrivenBlueprint);
        const auto graphDriven = scene::resolveGameObjectInstance(graphResources, "flag.fpsobj");
        const auto graphMesh = graphResources.loadMesh("banner.fpsmesh");
        const auto graphSource =
            graphResources.loadGraph(resources::ResourceKind::AnimationGraph, "move.fpanim");
        require(graphDriven.components.size() == 2 && graphMesh && graphSource,
                "AnimationComponent graph assignment must resolve through ResourceManager");
        animation::AnimationSystem graphPlayback;
        graphPlayback.playGraph(99, graphMesh.data,
                                animation::loadGraph(graphFixture.path / "move.fpanim"));
        require(graphPlayback.graphState(99) == std::optional<std::string>("idle") &&
                    graphPlayback.setGraphBool(99, "moving", true),
                "assigned graph instance must begin at its state and accept typed parameters");
        graphPlayback.advance(.5);
        require(
            graphPlayback.graphState(99) == std::optional<std::string>("moving") &&
                graphPlayback.deform(99).size() == graphMesh.data->vertices.size(),
            ".fpanim-driven entity must transition from a parameter and produce a deformed pose");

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
        reloadInput.addMouseMotion(0, -42);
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
        targetInput.addMouseMotion(0, -42);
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

        gameplay::Player physicsPreview(entities);
        core::InputState physicsInput;
        physicsInput.setFocused(true);
        gameplay::PlayerFrame physicsFrame;
        for (int tick = 0; tick < 60; ++tick) {
            physicsInput.beginFrame();
            physicsFrame = physicsPreview.advance(physicsInput, 1.0 / 60.0);
        }
        require(physicsFrame.bodies.size() == 4 &&
                    std::all_of(physicsFrame.bodies.begin(), physicsFrame.bodies.end(),
                                [](const auto &body) { return body.position.y < 2.0f; }),
                "the four authored dynamic cubes must participate in scene physics");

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
        require(reloadedScene.sameContent(before) && reloadedScene.entities().size() == 69,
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

        auto botEntities = entities;
        const auto botSpawn = botInstance->transform.position;
        const auto botId = botInstance->id;
        std::erase_if(botEntities, [&](const auto &entity) { return entity.id == botId; });
        const auto botTable = resources.loadDataTable("bot-tuning.fpstable");
        require(static_cast<bool>(botTable),
                "starter bot tuning must load as a ResourceManager-backed typed data table");
        const auto *starterBotRow = botTable.data->findBotTuning("StarterBot");
        require(starterBotRow != nullptr,
                "starter bot tuning table must contain the StarterBot row");
        const auto botSettings = gameplay::botConfigFromTableRow(*starterBotRow);
        require(botSettings.reactionSeconds == .35f && botSettings.aimErrorDegrees == 3,
                "bot reaction and aim tuning must load from project data");
        const auto botBlackboardSource =
            resources.loadText(resources::ResourceKind::Blackboard, "ai/bot.fpsbb");
        const auto botTreeSource =
            resources.loadText(resources::ResourceKind::BehaviorTree, "ai/bot-combat.fpsbt");
        require(static_cast<bool>(botBlackboardSource) && static_cast<bool>(botTreeSource),
                "starter bot blackboard and behavior tree must load through ResourceManager");
        const auto botBlackboard = ai::parseBlackboard(botBlackboardSource.data->contents);
        const auto botTree = ai::parseBehaviorTree(botTreeSource.data->contents);
        gameplay::Bot starterBot(botEntities, starterNavigation, botSpawn, botSettings,
                                 std::get<scene::WeaponComponent>(*botWeaponComponent), botTree,
                                 botBlackboard);
        gameplay::BotFrame botState;
        for (int tick = 0; tick < 300; ++tick)
            botState = starterBot.advance(1.f / 60.f);
        require(botState.state != gameplay::BotState::Idle,
                "bot must leave idle after acquiring a visible target");
        require(std::abs(botState.position.x - botSpawn.x) > .05f ||
                    std::abs(botState.position.z - botSpawn.z) > .05f,
                "bot must move using the baked navigation path");
        require(std::any_of(botState.targets.begin(), botState.targets.end(),
                            [](const auto &target) { return target.health < target.maxHealth; }),
                "bot must use Combat to damage a target after reaction delay");
        starterBot.reset();
        const auto resetBot = starterBot.advance(0);
        require(resetBot.state == gameplay::BotState::Idle && resetBot.target == 0 &&
                    resetBot.weapon.magazine ==
                        std::get<scene::WeaponComponent>(*botWeaponComponent).magazine,
                "bot reset must restore idle state, target health and weapon state");

        // Player damage path (ADR 0065): a bot with no training-target line of fire can still
        // shoot a visible player capsule. Feet are placed in front of the bot at spawn height.
        gameplay::Bot duelBot(botEntities, starterNavigation, botSpawn, botSettings,
                              std::get<scene::WeaponComponent>(*botWeaponComponent), botTree,
                              botBlackboard);
        gameplay::BotPlayerTarget duelPlayer;
        duelPlayer.feet = {botSpawn.x, botSpawn.y, botSpawn.z - 6};
        duelPlayer.active = true;
        duelBot.setPlayerTarget(duelPlayer);
        float duelDamage = 0;
        int duelHits = 0;
        for (int tick = 0; tick < 900; ++tick) {
            const auto frame = duelBot.advance(1.f / 60.f);
            duelDamage += frame.playerDamage;
            duelHits += frame.playerHits;
        }
        require(duelHits > 0 && duelDamage > 0,
                "a bot facing a visible player capsule should land shots on it");
        require(duelDamage ==
                    duelHits * std::get<scene::WeaponComponent>(*botWeaponComponent).damage,
                "each player hit should deal the weapon damage once");
        duelBot.setPlayerTarget({});
        const auto unseen = duelBot.advance(1.f / 60.f);
        require(unseen.playerHits == 0 && unseen.playerDamage == 0,
                "an inactive player target should never be shot");
        bool rejectedCapsule = false;
        try {
            duelPlayer.height = 0.1f;
            duelBot.setPlayerTarget(duelPlayer);
        } catch (const std::invalid_argument &) {
            rejectedCapsule = true;
        }
        require(rejectedCapsule, "a player capsule shorter than its diameter should be rejected");

        // Player::applyDamage (ADR 0065): invulnerable players take none; lethal damage defeats.
        gameplay::Player duelPlayerBody(entities);
        require(!duelPlayerBody.applyDamage(500, true) && !duelPlayerBody.applyDamage(60) &&
                    duelPlayerBody.applyDamage(60),
                "invulnerable damage should be ignored and lethal damage should defeat the player");
        require(!duelPlayerBody.applyDamage(10), "a defeated player should take no further damage");

        // Bot squad (ADR 0065): hostile bots shoot the player, team-mates never do, a defeated bot
        // stops, and reset restores every bot.
        gameplay::BotSquadSettings squadSettings{
            botSettings, std::get<scene::WeaponComponent>(*botWeaponComponent), botTree,
            botBlackboard, "ai/bot-combat.fpsbt"};
        const auto teamMode = scene::parseGameMode(
            "fps-game-mode 6\nname \"Squad\"\ndefault-pawn \"gameobjects/fps-character.fpsobj\"\n"
            "team \"Red\" 1 0 0 1 0 0\nteam \"Blue\" 0 0 1 1 0 0\n");
        const gameplay::GameMode squadMode(teamMode);
        gameplay::BotSquadPlayer squadPlayer;
        squadPlayer.playerId = 1;
        squadPlayer.feet = {botSpawn.x, botSpawn.y, botSpawn.z - 6};
        squadPlayer.alive = true;
        const std::vector<gameplay::BotSquadMember> hostileMembers{{7, 0, 9001, botSpawn, 0}};
        gameplay::BotSquad hostile(botEntities, starterNavigation, squadSettings, hostileMembers);
        squadPlayer.team = 1;
        float squadDamage = 0;
        for (int tick = 0; tick < 900; ++tick)
            squadDamage += hostile.advance(1.f / 60.f, squadPlayer, {}, &squadMode).playerDamage;
        require(squadDamage > 0, "a hostile squad member should shoot the visible player");
        gameplay::BotSquad teammate(botEntities, starterNavigation, squadSettings, hostileMembers);
        squadPlayer.team = 0;
        float friendlyDamage = 0;
        for (int tick = 0; tick < 900; ++tick)
            friendlyDamage +=
                teammate.advance(1.f / 60.f, squadPlayer, {}, &squadMode).playerDamage;
        require(friendlyDamage == 0,
                "friendly fire is off, so a team-mate must not shoot the player");
        const std::vector<gameplay::TargetState> dropped{{9001, 0, 100, false}};
        const auto defeatFrame = hostile.advance(1.f / 60.f, squadPlayer, dropped, &squadMode);
        require(defeatFrame.defeated == std::vector<std::uint64_t>{7} && hostile.down(0),
                "a bot whose target the player dropped should be reported defeated");
        require(hostile.advance(1.f / 60.f, squadPlayer, dropped, &squadMode).playerDamage == 0 &&
                    hostile.advance(1.f / 60.f, squadPlayer, dropped, &squadMode).defeated.empty(),
                "a defeated bot should stop firing and not be reported twice");
        hostile.reset();
        require(!hostile.down(0) && hostile.member(0).playerId == 7,
                "reset should restore a defeated bot");

        auto occludedConfig = botSettings;
        occludedConfig.reactionSeconds = 0;
        occludedConfig.engageDistance = 20;
        auto centerTargetOnly = botEntities;
        std::erase_if(centerTargetOnly, [](const auto &entity) {
            return entity.collider.target != 0 && entity.collider.target != 2;
        });
        auto centerTarget =
            std::find_if(centerTargetOnly.begin(), centerTargetOnly.end(),
                         [](const auto &entity) { return entity.collider.target == 2; });
        centerTarget->transform.position = {-3, .6f, -9.2f};
        gameplay::Bot occludedBot(centerTargetOnly, starterNavigation, {0, 0, -1}, occludedConfig,
                                  std::get<scene::WeaponComponent>(*botWeaponComponent), botTree,
                                  botBlackboard);
        const auto occludedFrame = occludedBot.advance(1.f / 60.f);
        require(occludedFrame.state == gameplay::BotState::Idle && occludedFrame.target == 0,
                "bot must not acquire a target through center cover");

        auto controlledConfig = botSettings;
        controlledConfig.reactionSeconds = 1;
        controlledConfig.engageDistance = 20;
        controlledConfig.aimErrorDegrees = 0;
        auto westTargetOnly = botEntities;
        std::erase_if(westTargetOnly, [](const auto &entity) {
            return entity.collider.target != 0 && entity.collider.target != 1;
        });
        gameplay::Bot delayedBot(westTargetOnly, starterNavigation, {-4, 0, -5}, controlledConfig,
                                 std::get<scene::WeaponComponent>(*botWeaponComponent), botTree,
                                 botBlackboard);
        auto delayedFrame = delayedBot.advance(.25f);
        delayedFrame = delayedBot.advance(.25f);
        require(delayedFrame.target == 1 && delayedFrame.weapon.magazine == 12 &&
                    delayedFrame.reactionRemaining > .4f &&
                    delayedFrame.targets.front().health == 100,
                "configured reaction time must delay the first shot");
        for (int tick = 0; tick < 40; ++tick)
            delayedFrame = delayedBot.advance(1.f / 60.f);
        require(delayedFrame.targets.front().health < 100,
                "a zero-error bot must hit the visible target after its reaction delay");

        controlledConfig.reactionSeconds = 0;
        controlledConfig.aimErrorDegrees = 45;
        gameplay::Bot inaccurateBot(
            westTargetOnly, starterNavigation, {-4, 0, -5}, controlledConfig,
            std::get<scene::WeaponComponent>(*botWeaponComponent), botTree, botBlackboard);
        gameplay::BotFrame inaccurateFrame;
        for (int tick = 0; tick < 12; ++tick)
            inaccurateFrame = inaccurateBot.advance(1.f / 60.f);
        require(inaccurateFrame.targets.front().health == 100,
                "configured large aim error must produce observable misses");

        auto obstacleEntities = entities;
        std::erase_if(obstacleEntities,
                      [](const auto &entity) { return entity.collider.target != 0; });
        auto elevatedTarget =
            *std::find_if(entities.begin(), entities.end(),
                          [](const auto &entity) { return entity.collider.target == 1; });
        elevatedTarget.id = 100;
        elevatedTarget.name = "Elevated Bot Test Target";
        elevatedTarget.transform.position = {5, 4.5f, -4};
        elevatedTarget.collider.target = 4;
        elevatedTarget.target = 4;
        obstacleEntities.push_back(elevatedTarget);
        const auto obstacleNavData = navigation::NavigationSystem::bake(obstacleEntities);
        navigation::NavigationSystem obstacleNavigation(obstacleNavData);
        const auto obstacleRoute = obstacleNavigation.findPath({-5, 0, -4}, {5, 0, -4});
        require(obstacleRoute && obstacleRoute.points.size() > 2,
                "bot test fixture must have a navigable path around the cover obstacle");
        auto obstacleConfig = controlledConfig;
        obstacleConfig.reactionSeconds = 0;
        obstacleConfig.aimErrorDegrees = 0;
        obstacleConfig.engageDistance = 2;
        gameplay::Bot obstacleBot(obstacleEntities, obstacleNavigation, {-5, 0, -4}, obstacleConfig,
                                  std::get<scene::WeaponComponent>(*botWeaponComponent), botTree,
                                  botBlackboard);
        const auto obstacleMovement = obstacleBot.advance(2.f / 60.f);
        require(obstacleMovement.target == 4 &&
                    obstacleMovement.state == gameplay::BotState::Navigate,
                "bot must perceive the visible target above the cover before navigating");
        gameplay::BotFrame obstacleProgress = obstacleMovement;
        for (int tick = 0; tick < 120; ++tick)
            obstacleProgress = obstacleBot.advance(1.f / 60.f);
        require(std::abs(obstacleProgress.position.x + 5) > .25f ||
                    std::abs(obstacleProgress.position.z + 4) > .25f,
                "bot must move along its route around the authored obstacle");

        TemporaryRoot invalidBotConfig;
        const auto badConfigPath = invalidBotConfig.path / "bot.cfg";
        {
            std::ofstream output(badConfigPath);
            output << "version=1\nspeed=2\nperception-range=30\nreaction-seconds=-1\n"
                      "aim-error-degrees=3\nengage-distance=7\n";
        }
        bool invalidBotRejected = false;
        try {
            (void)gameplay::loadBotConfig(badConfigPath);
        } catch (const std::exception &) {
            invalidBotRejected = true;
        }
        require(invalidBotRejected, "invalid bot configuration must fail with a diagnostic");
        require(offlineAudio.stop(emitterPlayback.handle) &&
                    offlineAudio.stop(firingPlayback.handle) &&
                    fileContents(project.sceneFile()) == authoredSceneBytes,
                "runtime emitter/shot start-stop must leave the authored scene byte-for-byte "
                "unchanged");

        std::cout
            << "Starter project/scene, showcase assets, dynamic cubes, Blueprint bot, navigation, "
               "perception, reaction, aim tuning, movement, combat and player loop passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
