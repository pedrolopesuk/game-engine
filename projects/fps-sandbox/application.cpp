#include "engine/core/application.hpp"
#include "engine/animation/animation-system.hpp"
#include "engine/audio/audio-module.hpp"
#include "engine/audio/audio-system.hpp"
#include "engine/audio/sound-cue-player.hpp"
#include "engine/core/camera.hpp"
#include "engine/core/command-line.hpp"
#include "engine/core/log.hpp"
#include "engine/core/timing.hpp"
#include "engine/gameplay/death-flow.hpp"
#include "engine/gameplay/gameplay-content.hpp"
#include "engine/gameplay/gameplay-framework.hpp"
#include "engine/gameplay/gameplay-tags.hpp"
#include "engine/gameplay/match-flow.hpp"
#include "engine/gameplay/match-hud.hpp"
#include "engine/input/input-manager.hpp"
#include "engine/modules/module-registry.hpp"
#include "engine/navigation/navigation-system.hpp"
#include "engine/physics/body-sync.hpp"
#include "engine/platform/window.hpp"
#include "engine/renderer/post-process-volumes.hpp"
#include "engine/renderer/renderer.hpp"
#include "engine/renderer/video-settings.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/scene.hpp"
#include "engine/script/script.hpp"
#include "engine/ui/game-ui.hpp"
#include "gameplay/fps/bot-squad.hpp"
#include "gameplay/fps/character-presentation.hpp"
#include "gameplay/fps/held-weapon.hpp"
#include "gameplay/fps/player.hpp"
#include "gameplay/fps/weapon-feedback.hpp"
#include "gameplay/fps/weapon-loadout.hpp"
#include "gameplay/fps/world-markers.hpp"
#include "gameplay/graph-runtime.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fps::core {
namespace {

struct StarterProject {
    std::filesystem::path assets;
    std::filesystem::path scene;
};

StarterProject loadStarterProject(const std::filesystem::path &manifest) {
    if (!std::filesystem::is_regular_file(manifest))
        throw std::runtime_error("starter project manifest is missing: " + manifest.string());
    std::ifstream input(manifest, std::ios::binary);
    std::string magic;
    unsigned version = 0;
    std::string key;
    std::string value;
    std::filesystem::path assets;
    std::filesystem::path scene;
    bool hasAssets = false;
    bool hasScene = false;
    if (!input || !(input >> magic >> version) || magic != "fps-project" || version != 1)
        throw std::runtime_error("starter project is missing or has an unsupported project format");
    while (input >> key >> std::quoted(value)) {
        auto &present = key == "assets" ? hasAssets : hasScene;
        auto &path = key == "assets" ? assets : scene;
        if ((key != "assets" && key != "scene") || present)
            throw std::runtime_error("starter project contains an unknown or duplicate field");
        present = true;
        path = std::filesystem::path(value);
        if (path.empty() || path.is_absolute() || path.has_root_path())
            throw std::runtime_error("starter project paths must be relative");
        for (const auto &part : path)
            if (part == ".." || part == ".")
                throw std::runtime_error("starter project path escapes its project root");
    }
    if (!input.eof() || !hasAssets || !hasScene || scene.extension() != ".fps")
        throw std::runtime_error("starter project manifest is malformed or incomplete");
    const auto root = std::filesystem::canonical(manifest).parent_path();
    const auto assetPath = root / assets;
    const auto scenePath = root / scene;
    if (!std::filesystem::is_directory(assetPath))
        throw std::runtime_error("starter project asset directory is missing: " +
                                 assetPath.string());
    if (!std::filesystem::is_regular_file(scenePath))
        throw std::runtime_error("starter project startup scene is missing: " + scenePath.string());
    const auto assetRoot = std::filesystem::canonical(assetPath);
    const auto sceneFile = std::filesystem::canonical(scenePath);
    const auto insideRoot = [&](const std::filesystem::path &path) {
        return std::mismatch(root.begin(), root.end(), path.begin(), path.end()).first ==
               root.end();
    };
    if (!insideRoot(assetRoot) || !std::filesystem::is_directory(assetRoot) ||
        !insideRoot(sceneFile) || !std::filesystem::is_regular_file(sceneFile))
        throw std::runtime_error(
            "starter project asset root or startup scene is missing/outside project");
    return {assetRoot, sceneFile};
}

std::vector<scene::Entity> resolveScene(resources::ResourceManager &resources,
                                        const scene::Scene &scene) {
    auto entities = scene.worldEntities();
    for (auto &entity : entities)
        if (entity.gameObject)
            entity = scene::resolveGameObjectInstance(resources, entity).entity;
    return entities;
}

std::pair<std::vector<renderer::UiVertex>, std::vector<std::uint32_t>>
navigationOverlay(const navigation::NavigationSystem &navigation, const Camera &camera,
                  float aspect) {
    std::vector<renderer::UiVertex> vertices;
    std::vector<std::uint32_t> indices;
    const auto triangles = navigation.debugTriangles();
    vertices.reserve(triangles.size() * 3);
    indices.reserve(triangles.size() * 3);
    const auto matrix = core::cameraMatrix(camera, aspect);
    for (const auto &triangle : triangles) {
        std::array<renderer::UiVertex, 3> projected{};
        bool visible = true;
        for (std::size_t corner = 0; corner < 3; ++corner) {
            const auto point = triangle.vertices[corner];
            float clip[4]{};
            const float values[]{point.x, point.y, point.z, 1};
            for (int row = 0; row < 4; ++row)
                for (int column = 0; column < 4; ++column)
                    clip[row] += matrix.at(row, column) * values[column];
            if (clip[3] <= 0 || clip[2] < 0 || clip[2] > clip[3]) {
                visible = false;
                break;
            }
            // The projected nav triangles overdraw; keep their accumulated tint subtle in gameplay.
            projected[corner] = {
                clip[0] / clip[3], clip[1] / clip[3], 0, 0, .04f, .86f, .14f, .01f};
        }
        if (!visible)
            continue;
        const auto base = static_cast<std::uint32_t>(vertices.size());
        vertices.insert(vertices.end(), projected.begin(), projected.end());
        indices.insert(indices.end(), {base, base + 1, base + 2});
    }
    return {std::move(vertices), std::move(indices)};
}

} // namespace

// Match events and HUD values come from the shared MatchPresenter (ADR 0065); the editor uses it
// too.
void publishMatchEvents(ui::GameUi *gameUi, gameplay::MatchPresenter &presenter,
                        std::uint64_t localPlayer,
                        const std::vector<gameplay::MatchEvent> &events) {
    if (!gameUi)
        return;
    for (const auto &event : presenter.consume(events, localPlayer))
        gameUi->sendGameModeEvent(event.name, event.arguments);
}

void publishMatchHud(ui::GameUi &gameUi, const gameplay::GameMode &mode,
                     const gameplay::GameState &state, std::uint64_t localPlayer,
                     const gameplay::MatchPresenter &presenter) {
    for (const auto &[name, value] : presenter.hud(mode, state, localPlayer))
        gameUi.manager().setGlobal(name, value);
}

void runApplication(const ApplicationOptions &options) {
    modules::ModuleRegistry moduleRegistry;
    moduleRegistry.registerModule({.id = "resources", .domain = modules::ModuleDomain::Runtime});
    moduleRegistry.registerModule(audio::moduleDescriptor());
    moduleRegistry.validate();
    if (!moduleRegistry.hasAssetType("audio/wav") ||
        !moduleRegistry.hasRuntimeFeature("audio.playback"))
        throw std::runtime_error("audio module registration is incomplete");

    Log log(options.logFile);
    log.info("subsystem=application event=startup milestone=M4-VS1-starter-fps");
    log.info("subsystem=core event=initialized");
    {
        platform::WindowConfig config;
        config.vulkan = options.render;
        config.title =
            options.render ? "FPS Starter - Space: Start | X: Quit" : "FPS Starter - SDL3 shell";
        platform::Window window(config, options.bindings);
        log.info("subsystem=platform event=window-created width=1280 height=720");
        const auto project =
            loadStarterProject(platform::executableDirectory() / "starter-project/starter.fpsproj");
        gameplay::GameplayTagRegistry gameplayTags;
        gameplayTags.load(project.assets / "gameplay-tags.fptags");
        const auto starterBotTag = gameplayTags.find("Gameplay.Bot.Starter");
        if (!starterBotTag ||
            !gameplayTags.matches(starterBotTag, gameplayTags.find("Gameplay.Bot")))
            throw std::runtime_error(
                "starter project gameplay tag registry is missing its bot hierarchy");
        auto authoredScene = scene::Scene::load(project.scene);
        // --- Input framework ---
        input::InputManager inputManager(&log);
        // Load the default data-driven action map.
        auto actionsPath = project.assets / "input-actions.fpsinput";
        std::vector<input::ActionMapError> amapErrors;
        // Gameplay action names; the game UI routes their presses to the game-mode graph.
        std::vector<std::string> gameplayActionNames;
        if (std::filesystem::exists(actionsPath)) {
            const auto actionMap = input::loadActionMap(actionsPath, amapErrors);
            inputManager.registerContext("gameplay", 100, actionMap);
            // Menu navigation actions (ui-up, ui-accept, ...) are read only while a widget owns
            // input.
            inputManager.registerContext("ui", 200, actionMap);
            if (const auto *gameplayContext = actionMap.findContext("gameplay"))
                for (const auto &action : gameplayContext->actions)
                    gameplayActionNames.push_back(action.name);
        } else {
            log.warning("subsystem=input event=action-map-missing path=" + actionsPath.string());
        }
        for (const auto &err : amapErrors)
            log.warning("subsystem=input event=action-map-error detail=" + err.message);
        inputManager.pushContext("gameplay");
        // Mirror initial window focus into the input manager.
        inputManager.pushEvent(input::FocusEvent{window.input().focused()});
        // Wire the Window's engine InputEvent sink to the manager; the game UI also needs the
        // primary mouse button state, which actions do not expose.
        struct InputRouter {
            input::InputManager *manager = nullptr;
            bool primaryDown = false;
        } inputRouter{&inputManager, false};
        window.setInputEventSink(
            [](void *ctx, const input::InputEvent &e) {
                auto &router = *static_cast<InputRouter *>(ctx);
                if (const auto *button = std::get_if<input::MouseButtonEvent>(&e);
                    button && button->button == 1)
                    router.primaryDown = button->down;
                router.manager->pushEvent(e);
            },
            &inputRouter);
        // Load user rebinding overrides from outside project assets.
        const auto userSettingsPath = platform::executableDirectory().parent_path() /
                                      "user-settings" / "input-rebinding.fpsinput";
        if (std::filesystem::exists(userSettingsPath)) {
            inputManager.loadUserBindings(userSettingsPath);
            log.info("subsystem=input event=user-bindings-loaded path=" +
                     userSettingsPath.string());
        }
        // Apply CLI --bind overrides (compared against defaults to detect changes).
        const auto defaults = core::defaultInputBindings();
        for (std::size_t i = 0; i < core::inputActionCount; ++i) {
            if (options.bindings[i] == defaults[i])
                continue;
            const auto name = [&]() -> std::string {
                switch (static_cast<core::InputAction>(i)) {
                case core::InputAction::MoveForward:
                    return "move-forward";
                case core::InputAction::MoveBack:
                    return "move-back";
                case core::InputAction::MoveLeft:
                    return "move-left";
                case core::InputAction::MoveRight:
                    return "move-right";
                case core::InputAction::Jump:
                    return "jump";
                case core::InputAction::Sprint:
                    return "sprint";
                case core::InputAction::Fire:
                    return "fire";
                case core::InputAction::Reload:
                    return "reload";
                case core::InputAction::Reset:
                    return "reset";
                case core::InputAction::Pause:
                    return "pause";
                case core::InputAction::ReturnToMenu:
                    return "return-to-menu";
                case core::InputAction::WeaponNext:
                    return "weapon-next";
                case core::InputAction::WeaponPrevious:
                    return "weapon-previous";
                case core::InputAction::WeaponSlot1:
                    return "weapon-slot-1";
                case core::InputAction::WeaponSlot2:
                    return "weapon-slot-2";
                case core::InputAction::WeaponSlot3:
                    return "weapon-slot-3";
                case core::InputAction::WeaponSlot4:
                    return "weapon-slot-4";
                case core::InputAction::WeaponSlot5:
                    return "weapon-slot-5";
                case core::InputAction::WeaponSlot6:
                    return "weapon-slot-6";
                case core::InputAction::WeaponSlot7:
                    return "weapon-slot-7";
                case core::InputAction::WeaponSlot8:
                    return "weapon-slot-8";
                case core::InputAction::WeaponSlot9:
                    return "weapon-slot-9";
                case core::InputAction::Drop:
                    return "drop";
                case core::InputAction::Respawn:
                    return "respawn";

                default:
                    return "";
                }
            }();
            if (name.empty())
                continue;
            const int v = static_cast<int>(options.bindings[i]);
            input::Binding binding;
            // core::InputButton order: A..Z, Space, LeftShift, LeftControl, MouseLeft,
            // MouseRight, MouseMiddle. Key codes are SDL scancodes; mouse codes SDL buttons.
            if (v >= 0 && v <= 25) {
                binding.target.kind = input::BindingTarget::Kind::KeyboardKey;
                binding.target.keyCode = 4 + v;
            } else if (v == 26) {
                binding.target.kind = input::BindingTarget::Kind::KeyboardKey;
                binding.target.keyCode = 44;
            } else if (v == 27) {
                binding.target.kind = input::BindingTarget::Kind::KeyboardKey;
                binding.target.keyCode = 225;
            } else if (v == 28) {
                binding.target.kind = input::BindingTarget::Kind::KeyboardKey;
                binding.target.keyCode = 224;
            } else if (v == 29) {
                binding.target.kind = input::BindingTarget::Kind::MouseButton;
                binding.target.mouseButton = 1;
            } else if (v == 30) {
                binding.target.kind = input::BindingTarget::Kind::MouseButton;
                binding.target.mouseButton = 3;
            } else if (v == 31) {
                binding.target.kind = input::BindingTarget::Kind::MouseButton;
                binding.target.mouseButton = 2;
            } else {
                continue;
            }
            inputManager.rebind("gameplay", name, {binding});
        }
        log.info("subsystem=project event=loaded scene=" + project.scene.generic_string() +
                 " entities=" + std::to_string(authoredScene.entities().size()));
        fps::audio::AudioSystem audio(options.render &&
                                      moduleRegistry.hasRuntimeFeature("audio.playback"));
        log.info(audio.status().available
                     ? "subsystem=audio event=initialized backend=miniaudio"
                     : "subsystem=audio event=unavailable detail=" + audio.status().diagnostic);
        std::unique_ptr<renderer::Renderer> renderer;
        std::unique_ptr<navigation::NavigationSystem> navigationDebug;
        std::unique_ptr<gameplay::BotSquad> squad; // every AI opponent in Play (ADR 0065)
        std::vector<gameplay::BotSquadMember> squadMembers;
        gameplay::BotClips squadClips;        // idle/walk clips of the match bots (ADR 0065)
        scene::WeaponComponent squadWeapon;   // their weapon, for tracers and fire sound
        gameplay::HeldWeaponSet squadWeapons; // the weapon each bot holds (ADR 0067)
        std::vector<gameplay::HeldWeaponOwner> squadOwners;
        std::uint64_t botEntityId = 0;
        core::Vec3 botSpawn{};
        bool navigationOverlayReported = false;
        std::unique_ptr<gameplay::Player> player;
        // Player body + rifle presentation (ADR 0044); absent when the project lacks the assets.
        std::unique_ptr<gameplay::CharacterPresentation> character;
        std::vector<scene::Entity> characterScene;
        std::vector<scene::Entity> runtimeEntities;
        std::vector<scene::Entity> playStartEntities;
        std::unique_ptr<scene::Scene> runtimeWorld;
        std::unique_ptr<gameplay::GameMode> activeGameMode;
        std::unique_ptr<gameplay::MatchFlow> matchFlow; // lives only while Play runs (ADR 0065)
        gameplay::MatchPresenter presenter; // match events, kill feed and HUD (ADR 0065)
        std::string activeGameModePath;
        std::unique_ptr<gameplay::Controller> activeController;
        // The player's controller id (ADR 0065); 0 before any controller exists.
        auto localId = [&]() -> std::uint64_t {
            return activeController ? activeController->controllerId() : 0;
        };
        gameplay::GameState gameState;
        std::shared_ptr<gameplay::GameplayScriptContext> gameplayScriptContext;
        scene::CameraComponent activePawnCamera;
        scene::CharacterComponent activePawnCharacter;
        scene::CharacterAsset activePawnCharacterAsset;
        std::optional<scene::WeaponComponent> activePawnWeapon;
        scene::MovementMode activePawnMovementMode = scene::MovementMode::Walk;
        gameplay::CameraManager cameraManager;
        std::optional<scene::MovementTuningAsset> activeMovementTuning;
        std::uint64_t pawnEntityId = 0;
        int respawnsUsed = 0;
        double defeatedSeconds = 0;
        bool playerAliveLastFrame = true; // match death detection (ADR 0065)
        std::uint64_t playerKiller = 0;   // who defeated the player last (bot damage; ADR 0065)
        // Death flow (ADR 0067): the defeated player's screen, camera and respawn input.
        gameplay::DeathFlow deathFlow;
        core::Camera fallenCamera;
        std::uint64_t deathKiller = 0;
        std::map<std::uint64_t, core::Vec3> squadFeet; // bot id -> feet, for the orbit camera
        struct AnimatedActor {
            std::uint64_t id = 0;
            std::string mesh;
            animation::PlaybackSettings settings;
            std::shared_ptr<const resources::Mesh> resource;
            std::optional<animation::AnimationGraph> graph;
        };
        std::vector<AnimatedActor> animatedActors;
        // Registers the Animation of one resolved Blueprint instance (scene actors at load and
        // match bots when a round starts; ADR 0065).
        const auto registerAnimatedActor = [&](const scene::Entity &entity) {
            const auto composition =
                scene::resolveGameObjectInstance(renderer->resourceManager(), entity);
            const scene::MeshComponent *meshComponent = nullptr;
            const scene::AnimationComponent *animationComponent = nullptr;
            for (const auto &component : composition.composition.components) {
                if (const auto *mesh = std::get_if<scene::MeshComponent>(&component))
                    meshComponent = mesh;
                if (const auto *animation = std::get_if<scene::AnimationComponent>(&component))
                    animationComponent = animation;
            }
            if (animationComponent && meshComponent) {
                const auto mesh = renderer->resourceManager().loadMesh(meshComponent->meshResource);
                std::optional<animation::AnimationGraph> graph;
                if (!animationComponent->graphResource.empty()) {
                    const auto graphSource = renderer->resourceManager().loadGraph(
                        resources::ResourceKind::AnimationGraph, animationComponent->graphResource);
                    if (!graphSource)
                        throw std::runtime_error("Animation graph failed to load: " +
                                                 graphSource.info.diagnostic.describe());
                    graph =
                        animation::loadGraph(project.assets / animationComponent->graphResource);
                }
                animatedActors.push_back(
                    {entity.id,
                     meshComponent->meshResource,
                     {animationComponent->clip, animationComponent->playbackSpeed,
                      animationComponent->loop},
                     mesh.data,
                     std::move(graph)});
            }
        };
        struct AudioEmitter {
            std::uint64_t id = 0;
            core::Vec3 position{};
            scene::AudioEmitterComponent settings;
            std::shared_ptr<const resources::AudioClip> clip;
        };
        std::vector<AudioEmitter> audioEmitters;
        std::vector<fps::audio::PlaybackHandle> activeAudio;
        std::unordered_map<std::uint64_t, fps::audio::PlaybackHandle> emitterPlayback;
        std::shared_ptr<const resources::AudioClip> firingClip;
        gameplay::WeaponFeedback weaponFeedback;
        audio::SoundCuePlayer cuePlayer;
        std::shared_ptr<const gameplay::GameplayContent> gameplayContent;
        std::shared_ptr<gameplay::GameplayContent> mutableContent; // Effects level (ADR 0053)
        animation::AnimationSystem animationSystem;
        gameplay::GameplayGraphRuntime graphRuntime;
        std::size_t scriptLogCursor = 0;
        std::size_t scriptDiagnosticCursor = 0;
        gameplay::PlayerConfig playerTuning;
        scene::WeaponComponent starterWeapon;
        float weaponReloadSeconds = 1;
        bool started = false;
        bool paused = false;
        // Video / user settings (ADR 0053): `user.fpsvideo` beside the input rebinding file, or
        // the file named by FPS_ENGINE_VIDEO_SETTINGS. FPS_ENGINE_VIDEO_CVARS ("sg.ShadowQuality 0;
        // r.ScreenPercentage 50") applies console variables for this run only (profiling).
        const auto videoSettingsPath =
            platform::environmentVariable("FPS_ENGINE_VIDEO_SETTINGS")
                ? std::filesystem::path(*platform::environmentVariable("FPS_ENGINE_VIDEO_SETTINGS"))
                : platform::executableDirectory().parent_path() / "user-settings" /
                      renderer::videoSettingsFileName;
        std::string videoDiagnostic;
        renderer::VideoSettings videoSettings =
            renderer::loadVideoSettings(videoSettingsPath, videoDiagnostic);
        if (!videoDiagnostic.empty())
            log.warning("subsystem=video event=settings-invalid detail=" + videoDiagnostic);
        if (const auto cvars = platform::environmentVariable("FPS_ENGINE_VIDEO_CVARS")) {
            std::istringstream commands(*cvars);
            std::string command;
            while (std::getline(commands, command, ';')) {
                const auto result = renderer::applyVideoConsoleCommand(videoSettings, command);
                log.info("subsystem=video event=cvar command=\"" + command + "\" result=\"" +
                         (result.handled ? result.message : "not a video console variable") + "\"");
            }
        }
        const auto applyVideoSettings = [&]() {
            if (!renderer)
                return;
            renderer->setQuality(renderer::resolveQuality(videoSettings.scalability));
            renderer->setResolutionScale(videoSettings.resolutionScale);
            renderer->setMaxFps(videoSettings.maxFps);
            renderer->setVSync(videoSettings.vsync);
            const auto mode = static_cast<platform::DisplayMode>(videoSettings.windowMode);
            if (!window.setDisplayMode(mode))
                log.warning("subsystem=video event=window-mode-refused mode=" +
                            std::string(renderer::windowModeName(videoSettings.windowMode)));
            if (mutableContent)
                mutableContent->setEffectPoolScale(
                    renderer::resolveQuality(videoSettings.scalability).effectPoolScale);
            log.info("subsystem=video event=applied preset=" +
                     std::string(renderer::matchingPreset(videoSettings.scalability)
                                     ? renderer::qualityLevelName(
                                           *renderer::matchingPreset(videoSettings.scalability))
                                     : "Custom") +
                     " resolution-scale=" + std::to_string(videoSettings.resolutionScale) +
                     " max-fps=" + std::to_string(videoSettings.maxFps) +
                     " vsync=" + (videoSettings.vsync ? "1" : "0") + " window-mode=" +
                     std::string(renderer::windowModeName(videoSettings.windowMode)) +
                     " fov=" + std::to_string(videoSettings.fieldOfView));
        };
        if (options.render) {
            renderer = std::make_unique<renderer::Renderer>(window, log, options.requireValidation);
            renderer->setAssetRoot(project.assets);
            applyVideoSettings();
            {
                // ADR 0051: the local light shadow budget comes from project.fpssettings.
                std::vector<std::string> settingsDiagnostics;
                const auto settings =
                    gameplay::loadProjectSettings(renderer->resourceManager(), settingsDiagnostics);
                for (const auto &diagnostic : settingsDiagnostics)
                    log.info("subsystem=content event=asset-unavailable detail=" + diagnostic);
                renderer->setShadowSettings({static_cast<std::uint32_t>(settings.maxShadowedLights),
                                             static_cast<std::uint32_t>(settings.shadowResolution),
                                             static_cast<std::uint32_t>(settings.shadowLayers)});
                const auto antiAliasing = scene::effectiveProjectAntiAliasingMethod(
                    settings, authoredScene.legacyAntiAliasing());
                renderer->setAntiAliasingMethod(antiAliasing ==
                                                        scene::ProjectAntiAliasingMethod::None
                                                    ? renderer::AntiAliasingMethod::Off
                                                    : renderer::AntiAliasingMethod::Fxaa);
                const auto modePath = authoredScene.world().gameModeOverride.empty()
                                          ? settings.defaultGameMode
                                          : authoredScene.world().gameModeOverride;
                if (!modePath.empty()) {
                    activeGameModePath = modePath;
                    matchFlow.reset();
                    activeGameMode = std::make_unique<gameplay::GameMode>(
                        gameplay::loadGameMode(renderer->resourceManager(), modePath));
                    const auto pawn = scene::loadGameObjectBlueprint(
                        renderer->resourceManager(), activeGameMode->asset().defaultPawn);
                    for (const auto &component : pawn.components) {
                        if (const auto *pawnCharacter =
                                std::get_if<scene::CharacterComponent>(&component))
                            activePawnCharacter = *pawnCharacter;
                        if (const auto *camera = std::get_if<scene::CameraComponent>(&component))
                            activePawnCamera = *camera;
                        if (const auto *movement =
                                std::get_if<scene::MovementComponent>(&component)) {
                            activePawnMovementMode = movement->mode;
                            activeMovementTuning = gameplay::loadMovementTuning(
                                renderer->resourceManager(), movement->tuningResource);
                        }
                        if (const auto *weapon = std::get_if<scene::WeaponComponent>(&component))
                            activePawnWeapon = *weapon;
                    }
                    if (!activePawnCharacter.characterResource.empty()) {
                        const auto characterText = renderer->resourceManager().loadText(
                            resources::ResourceKind::Character,
                            activePawnCharacter.characterResource);
                        if (!characterText)
                            throw std::runtime_error("Pawn Character asset failed to load: " +
                                                     characterText.info.diagnostic.describe());
                        activePawnCharacterAsset =
                            scene::parseCharacter(characterText.data->contents);
                    }
                    if (!activeMovementTuning)
                        throw std::runtime_error(
                            "Game Mode default pawn has no MovementComponent with tuning data");
                    activePawnCamera.mode = activeGameMode->asset().cameraMode;
                    activeController =
                        activeGameMode->defaultController() == scene::ControllerClass::AI
                            ? std::unique_ptr<gameplay::Controller>(
                                  std::make_unique<gameplay::AIController>())
                            : std::unique_ptr<gameplay::Controller>(
                                  std::make_unique<gameplay::PlayerController>());
                    log.info("subsystem=gameplay event=game-mode-loaded path=" + modePath +
                             " pawn=" + activeGameMode->asset().defaultPawn);
                }
            }
            runtimeEntities = resolveScene(renderer->resourceManager(), authoredScene);
            auto sceneRelative = project.scene.lexically_relative(project.assets.parent_path());
            sceneRelative.replace_extension(".fpsnav");
            const auto navigationPath = std::filesystem::path("navigation") / sceneRelative;
            if (std::filesystem::is_regular_file(project.assets / navigationPath)) {
                const auto navResource = renderer->resourceManager().loadNavigation(navigationPath);
                if (!navResource)
                    throw std::runtime_error("starter navigation data could not be loaded: " +
                                             navResource.info.diagnostic.describe());
                if (navigation::isStale(*navResource.data, runtimeEntities)) {
                    log.info("subsystem=navigation event=runtime-resource-stale resource=" +
                             navResource.info.id.value +
                             " action=rebake_in_editor_before_runtime_use");
                } else {
                    navigationDebug =
                        std::make_unique<navigation::NavigationSystem>(*navResource.data);
                    constexpr std::array<std::uint8_t, 4> whitePixel{255, 255, 255, 255};
                    renderer->setUiTexture(1, 1, whitePixel);
                    log.info("subsystem=navigation event=runtime-debug-overlay-enabled resource=" +
                             navResource.info.id.value);
                }
            }
            if (!navigationDebug) {
                const auto baked = navigation::NavigationSystem::bake(runtimeEntities);
                navigationDebug = std::make_unique<navigation::NavigationSystem>(baked);
                log.info("subsystem=navigation event=runtime-baked-for-bot");
            }
            for (const auto &entity : runtimeEntities) {
                // Resolved emitters: Blueprint components or Sound Emitter actors (ADR 0050).
                if (entity.audio && !entity.audio->audioResource.empty()) {
                    const auto clip =
                        renderer->resourceManager().loadAudio(entity.audio->audioResource);
                    if (!clip)
                        throw std::runtime_error("AudioEmitterComponent failed to load: " +
                                                 clip.info.diagnostic.describe());
                    audioEmitters.push_back(
                        {entity.id, entity.transform.position, *entity.audio, clip.data});
                }
                if (!entity.gameObject)
                    continue;
                if (entity.gameObject->blueprintResource == "gameobjects/starter-bot.fpsobj")
                    botEntityId = entity.id;
                registerAnimatedActor(entity);
            }
            playerTuning = gameplay::loadPlayerConfig(project.assets);
            if (activeMovementTuning) {
                playerTuning.speed = activeMovementTuning->walkSpeed;
                playerTuning.sprintSpeed = activeMovementTuning->sprintSpeed;
                playerTuning.jumpSpeed = activeMovementTuning->jumpSpeed;
                playerTuning.gravity = activeMovementTuning->gravity;
                playerTuning.acceleration = activeMovementTuning->acceleration;
                playerTuning.deceleration = activeMovementTuning->deceleration;
                playerTuning.airControl = activeMovementTuning->airControl;
                playerTuning.stepHeight = activeMovementTuning->stepHeight;
                playerTuning.maxSlopeDegrees = activeMovementTuning->maxSlopeDegrees;
                playerTuning.capsuleRadius = activePawnCharacter.capsuleRadius;
                playerTuning.capsuleHeight = activePawnCharacter.capsuleHeight;
                playerTuning.movementMode = activePawnMovementMode;
            }
            starterWeapon =
                activePawnWeapon
                    ? *activePawnWeapon
                    : scene::loadWeaponComponent(renderer->resourceManager(), options.weapon);
            if (botEntityId == 0)
                throw std::runtime_error("starter scene is missing its Starter Bot instance");
            const auto botSpawnEntity =
                std::find_if(runtimeEntities.begin(), runtimeEntities.end(),
                             [&](const auto &entity) { return entity.id == botEntityId; });
            botSpawn = botSpawnEntity->transform.position;
            const auto firing = renderer->resourceManager().loadAudio("audio/rifle-shot.wav");
            if (firing)
                firingClip = firing.data;
            else
                log.info("subsystem=audio event=firing-resource-unavailable detail=" +
                         firing.info.diagnostic.describe());
            // ADR 0048: physical materials, effects, sound cues and destruction presets.
            {
                std::vector<std::string> contentDiagnostics;
                const std::array<scene::WeaponComponent, 1> weapons{starterWeapon};
                mutableContent = gameplay::loadGameplayContent(
                    renderer->resourceManager(), runtimeEntities, weapons, contentDiagnostics);
                mutableContent->setEffectPoolScale(
                    renderer::resolveQuality(videoSettings.scalability).effectPoolScale);
                gameplayContent = mutableContent;
                for (const auto &diagnostic : contentDiagnostics)
                    log.info("subsystem=content event=asset-unavailable detail=" + diagnostic);
                for (const auto &missing :
                     cuePlayer.load(renderer->resourceManager(), gameplayContent))
                    log.info("subsystem=audio event=cue-clip-unavailable detail=" + missing);
            }
            weaponReloadSeconds = starterWeapon.reloadSeconds;
            renderer->setScenario(runtimeEntities);
            // Volume resolution is repeated against the active player camera each frame below.
            renderer->setPostProcess(renderer::defaultScenePostProcess());
            renderer->setWorldLighting(authoredScene.world().lighting);
        } else {
            log.info("subsystem=renderer event=disabled reason=explicit-no-render");
        }
        log.flush();
        bool running = true;
        std::uint32_t frames = 0;
        FrameClock clock;
        FrameTiming timing;
        double titleElapsed = 0;
        std::string gameTitle = "Start | Space: Start | X: Quit";
        float viewportAspect = static_cast<float>(config.width) / config.height;
        Camera camera{.position = {0, 1.6f, 3}, .pitch = .1f};
        const Camera startCamera = camera;
        gameplay::PlayerFrame playerFrame;
        std::array<std::array<float, 4>, 3> targetTints{};
        float hitMarker = 0;
        std::uint64_t lastKills = 0;
        // Game UI (ADR 0055): the pause menu, HUD and every setting screen are `.fpsui` widgets
        // created by the game-mode graph; the hardcoded Esc menu is gone.
        std::unique_ptr<ui::GameUi> gameUi;
        bool uiBlocksInput = false;
        bool uiCursorShown = true;
        bool uiCaptured = false;
        bool requestReturn = false;
        std::uint64_t profileFrames = 0;
        double profileSeconds = 0;
        const bool profile = platform::environmentVariable("FPS_ENGINE_PROFILE").has_value();
        const auto setPaused = [&](bool value) {
            paused = value;
            gameState.paused = value;
            for (const auto &actor : animatedActors)
                animationSystem.pause(actor.id, paused);
            for (const auto handle : activeAudio)
                (void)(paused ? audio.pause(handle) : audio.resume(handle));
            log.info(paused ? "subsystem=game event=paused" : "subsystem=game event=resumed");
            gameTitle = paused ? "Paused | Esc: Menu | F: Restart | Q: Return"
                               : "Playing | Esc: Menu | F: Restart | Q: Return";
        };
        if (renderer) {
            ui::GameUiConfig uiConfig;
            uiConfig.renderer = renderer.get();
            uiConfig.assetRoot = project.assets;
            uiConfig.gameModeAsset = activeGameModePath;
            uiConfig.video = &videoSettings;
            uiConfig.applyVideo = applyVideoSettings;
            uiConfig.saveVideo = [&]() {
                const auto failure = renderer::saveVideoSettings(videoSettingsPath, videoSettings);
                if (!failure.empty())
                    log.warning("subsystem=video event=settings-save-failed detail=" + failure);
            };
            uiConfig.quitGame = [&]() { running = false; };
            uiConfig.openLevel = [&](const std::string &level) {
                // The sandbox runs one level: opening it again restarts Play.
                const auto current =
                    project.scene.lexically_relative(project.assets.parent_path()).generic_string();
                if (level != current) {
                    log.warning("subsystem=ui event=open-level-unsupported level=" + level);
                    return false;
                }
                requestReturn = true;
                return true;
            };
            uiConfig.setGamePaused = [&](bool value) {
                if (started || !value)
                    setPaused(value && started);
            };
            uiConfig.gamePaused = [&]() { return paused; };
            uiConfig.log = [&](const std::string &message) {
                log.info(message);
                log.flush();
            };
            gameUi = std::make_unique<ui::GameUi>(std::move(uiConfig));
            gameUi->begin();
        }
        while (running) {
            const auto frame = timing.record(clock.tick());
            titleElapsed += frame.realSeconds;
            if (frame.realSeconds > frame.clampedSeconds) {
                log.info("subsystem=timing event=delta-clamped real-seconds=" +
                         std::to_string(frame.realSeconds));
            }
            window.beginFrame();
            inputManager.beginFrame();
            float uiWheel = 0; // mouse-wheel notches this frame, for the game UI (Scroll Box)
            ui::GameUiInput textEvents; // typed characters and editing keys this frame
            while (const auto event = window.pollEvent()) {
                switch (event->type) {
                case platform::WindowEventType::MouseWheel:
                    uiWheel += event->wheelY;
                    break;
                case platform::WindowEventType::TextInput:
                    textEvents.typed += event->text;
                    break;
                case platform::WindowEventType::TextKeyDown:
                    textEvents.textShift = event->shift;
                    switch (event->textKey) {
                    case platform::TextKey::Backspace:
                        textEvents.textBackspace = true;
                        break;
                    case platform::TextKey::Delete:
                        textEvents.textDelete = true;
                        break;
                    case platform::TextKey::Home:
                        textEvents.textHome = true;
                        break;
                    case platform::TextKey::End:
                        textEvents.textEnd = true;
                        break;
                    case platform::TextKey::SelectAll:
                        textEvents.textSelectAll = true;
                        break;
                    case platform::TextKey::Copy:
                        textEvents.textCopy = true;
                        break;
                    case platform::TextKey::Cut:
                        textEvents.textCut = true;
                        break;
                    case platform::TextKey::Paste:
                        textEvents.textPaste = true;
                        break;
                    default:
                        break; // Left/Right/Enter reach the UI through the navigation actions
                    }
                    break;
                case platform::WindowEventType::Quit:
                    log.info("subsystem=platform event=quit-requested");
                    running = false;
                    break;
                case platform::WindowEventType::Resized:
                    if (renderer) {
                        renderer->requestResize();
                    }
                    if (event->height > 0)
                        viewportAspect = static_cast<float>(event->width) / event->height;
                    log.info("subsystem=platform event=window-resized width=" +
                             std::to_string(event->width) +
                             " height=" + std::to_string(event->height));
                    break;
                case platform::WindowEventType::FocusGained:
                    log.info("subsystem=platform event=focus-gained");
                    break;
                case platform::WindowEventType::FocusLost:
                    log.info("subsystem=platform event=focus-lost input=reset capture=off");
                    break;
                case platform::WindowEventType::Minimized:
                    if (renderer) {
                        renderer->requestResize();
                    }
                    log.info("subsystem=platform event=window-minimized input=reset capture=off");
                    break;
                case platform::WindowEventType::Restored:
                    if (renderer) {
                        renderer->requestResize();
                    }
                    log.info("subsystem=platform event=window-restored");
                    break;
                case platform::WindowEventType::CaptureChanged:
                    log.info(window.mouseCaptured() ? "subsystem=input event=capture-enabled"
                                                    : "subsystem=input event=capture-disabled");
                    break;
                case platform::WindowEventType::CaptureUnavailable:
                    log.info("subsystem=input event=capture-unavailable action=check-video-driver");
                    break;
                }
            }
            // Use the data-driven input manager for Play mode controls.
            auto gameInput = inputManager.buildInputState("gameplay");
            if (renderer) {
                const auto &startAction = gameInput.action(InputAction::Jump);
                if (!started && !uiBlocksInput && startAction.pressed) {
                    playStartEntities = runtimeEntities;
                    if (!runtimeWorld)
                        runtimeWorld = std::make_unique<scene::Scene>(authoredScene);
                    gameState = {};
                    presenter.clearFeed();
                    playerAliveLastFrame = true;
                    playerKiller = 0;
                    deathKiller = 0;
                    squadFeet.clear();
                    if (activeGameMode) {
                        if (!activeController)
                            throw std::runtime_error(
                                "Game Mode has no default controller instance");
                        activeGameMode->initializeState(gameState);
                        (void)activeGameMode->addPlayer(gameState,
                                                        activeController->controllerId());
                        const auto spawned = activeGameMode->spawnDefaultPawn(
                            *runtimeWorld, renderer->resourceManager(), *activeController,
                            gameplay::spawnTeamOf(gameState, activeController->controllerId()));
                        pawnEntityId = spawned.entity;
                        deathFlow.configure(gameplay::deathFlowRules(activeGameMode->asset()));
                        matchFlow = std::make_unique<gameplay::MatchFlow>(*activeGameMode);
                        publishMatchEvents(gameUi.get(), presenter, localId(),
                                           matchFlow->start(gameState));
                        respawnsUsed = 0;
                        squadMembers.clear();
                        if (activeGameMode->asset().botSlots > 0 &&
                            runtimeWorld->find(botEntityId)) {
                            // Match bots (ADR 0065): the scene bot is the template for every slot.
                            // Each bot gets a player identity, a team and a team-tagged spawn.
                            squadClips = gameplay::loadBotClips(
                                renderer->resourceManager(),
                                runtimeWorld->find(botEntityId)->gameObject->blueprintResource);
                            squadMembers = gameplay::spawnBotSquadMembers(
                                *runtimeWorld, *activeGameMode, gameState, botEntityId);
                            for (const auto &member : squadMembers)
                                registerAnimatedActor(*runtimeWorld->find(member.entity));
                            std::vector<std::string> rigDiagnostics;
                            squadWeapons.setRig(gameplay::loadHeldWeaponRig(
                                                    renderer->resourceManager(),
                                                    squadClips.characterResource,
                                                    gameplayContent->settings(), rigDiagnostics),
                                                0xFFFF'FF00'0000'1000ull);
                            for (const auto &diagnostic : rigDiagnostics)
                                log.info("subsystem=bot event=weapon-unavailable detail=" +
                                         diagnostic);
                        } else if (botEntityId != 0) {
                            // Legacy starter bot: one member on the scene's own bot entity.
                            squadMembers.push_back(
                                {gameplay::AIController().controllerId(), botEntityId,
                                 runtimeWorld->find(botEntityId)->collider.target, botSpawn, -1});
                            squadClips = {};
                            squadWeapons.setRig(std::nullopt, 0);
                        }
                        playerTuning.spawn = spawned.position;
                        playerTuning.enableCombat =
                            activeGameMode->asset().cameraMode == scene::CameraMode::FirstPerson;
                        runtimeEntities = resolveScene(renderer->resourceManager(), *runtimeWorld);
                        renderer->setScenario(runtimeEntities);
                        cameraManager.reset();
                    }
                    player = std::make_unique<gameplay::Player>(
                        runtimeEntities, playerTuning, starterWeapon, authoredScene.world().physics,
                        gameplayContent);
                    {
                        std::vector<std::string> loadoutDiagnostics;
                        auto loadout = gameplay::loadWeaponLoadout(
                            renderer->resourceManager(), gameplayContent->settings().defaultLoadout,
                            loadoutDiagnostics);
                        for (const auto &diagnostic : loadoutDiagnostics)
                            log.info("subsystem=gameplay event=weapon-item-unavailable detail=" +
                                     diagnostic);
                        if (!loadout.empty())
                            player->setWeaponLoadout(std::move(loadout));
                        std::vector<std::string> pickupDiagnostics;
                        fps::gameplay::spawnScenePickups(*player, runtimeEntities,
                                                         renderer->resourceManager(),
                                                         pickupDiagnostics);
                        for (const auto &diagnostic : pickupDiagnostics)
                            log.info("subsystem=gameplay event=pickup-unavailable detail=" +
                                     diagnostic);
                    }
                    std::vector<std::string> characterDiagnostics;
                    if (!activeGameMode ||
                        activePawnCamera.mode == scene::CameraMode::FirstPerson) {
                        auto presentationSettings = gameplayContent->settings();
                        if (!activePawnCharacter.characterResource.empty())
                            presentationSettings.defaultCharacter =
                                activePawnCharacter.characterResource;
                        if (auto assets = gameplay::loadPlayerCharacter(renderer->resourceManager(),
                                                                        presentationSettings,
                                                                        characterDiagnostics)) {
                            character = std::make_unique<gameplay::CharacterPresentation>(
                                std::move(*assets));
                            log.info("subsystem=character event=ready");
                        } else {
                            log.info("subsystem=character event=unavailable");
                        }
                    } else if (runtimeWorld && pawnEntityId != 0) {
                        const auto resolved = scene::resolveGameObjectInstance(
                            renderer->resourceManager(), *runtimeWorld->find(pawnEntityId));
                        const scene::MeshComponent *mesh = nullptr;
                        const scene::AnimationComponent *animation = nullptr;
                        for (const auto &component : resolved.composition.components) {
                            if (const auto *value = std::get_if<scene::MeshComponent>(&component))
                                mesh = value;
                            if (const auto *value =
                                    std::get_if<scene::AnimationComponent>(&component))
                                animation = value;
                        }
                        if (!mesh || !animation)
                            throw std::runtime_error("third-person pawn requires a skeletal Mesh "
                                                     "and Animation component");
                        const auto meshResource =
                            renderer->resourceManager().loadMesh(mesh->meshResource);
                        if (!meshResource)
                            throw std::runtime_error("third-person pawn mesh failed to load: " +
                                                     meshResource.info.diagnostic.describe());
                        animatedActors.push_back(
                            {pawnEntityId,
                             mesh->meshResource,
                             {animation->clip, animation->playbackSpeed, animation->loop},
                             meshResource.data,
                             std::nullopt});
                        log.info("subsystem=gameplay event=third-person-pawn-ready");
                    }
                    for (const auto &diagnostic : characterDiagnostics)
                        log.info("subsystem=character event=asset-diagnostic detail=" + diagnostic);
                    const auto botWeapon = scene::loadWeaponComponent(
                        renderer->resourceManager(), "gameobjects/starter-bot.fpsobj");
                    const auto table =
                        renderer->resourceManager().loadDataTable("bot-tuning.fpstable");
                    if (!table)
                        throw std::runtime_error("starter bot tuning table failed to load: " +
                                                 table.info.diagnostic.describe());
                    const auto *botRow = table.data->findBotTuning("StarterBot");
                    if (!botRow)
                        throw std::runtime_error(
                            "starter bot tuning table is missing row StarterBot");
                    const auto botConfig = gameplay::botConfigFromTableRow(*botRow);
                    const auto blackboardSource = renderer->resourceManager().loadText(
                        resources::ResourceKind::Blackboard,
                        activeGameMode && activeGameMode->asset().botSlots > 0 &&
                                !activeGameMode->asset().defaultBlackboard.empty()
                            ? activeGameMode->asset().defaultBlackboard
                            : std::string("ai/bot.fpsbb"));
                    if (!blackboardSource)
                        throw std::runtime_error("starter bot blackboard failed to load: " +
                                                 blackboardSource.info.diagnostic.describe());
                    // The Game Mode names the bots' tree and blackboard (ADR 0059); the starter
                    // bot's own assets are the fallback for modes that do not.
                    const std::string botBehaviorTreePath =
                        activeGameMode && activeGameMode->asset().botSlots > 0 &&
                                !activeGameMode->asset().defaultBehaviorTree.empty()
                            ? activeGameMode->asset().defaultBehaviorTree
                            : "ai/bot-combat.fpsbt";
                    const auto treeSource = renderer->resourceManager().loadText(
                        resources::ResourceKind::BehaviorTree, botBehaviorTreePath);
                    if (!treeSource)
                        throw std::runtime_error("starter bot behavior tree failed to load: " +
                                                 treeSource.info.diagnostic.describe());
                    auto botBlackboard = ai::parseBlackboard(blackboardSource.data->contents);
                    auto botTree = ai::parseBehaviorTree(treeSource.data->contents);
                    gameplay::BotSquadSettings squadSettings{
                        botConfig, botWeapon, std::move(botTree), std::move(botBlackboard),
                        botBehaviorTreePath,
                        // Match bots fight the player only (ADR 0065).
                        !(activeGameMode && activeGameMode->asset().botSlots > 0)};
                    squad = std::make_unique<gameplay::BotSquad>(runtimeEntities, *navigationDebug,
                                                                 squadSettings, squadMembers);
                    squadWeapon = botWeapon;
                    // A defeated bot respawns at a PlayerStart that fits its team (ADR 0065).
                    squad->setSpawnPicker(
                        [&](const gameplay::BotSquadMember &member, int respawnIndex) {
                            return runtimeWorld
                                       ? gameplay::pickBotSpawn(
                                             *runtimeWorld, member.team,
                                             respawnIndex + static_cast<int>(member.playerId % 100),
                                             member.spawn)
                                       : member.spawn;
                        });
                    gameplayScriptContext = std::make_shared<gameplay::GameplayScriptContext>();
                    gameplayScriptContext->world = runtimeWorld.get();
                    gameplayScriptContext->resources = &renderer->resourceManager();
                    gameplayScriptContext->controller = activeController.get();
                    gameplayScriptContext->state = &gameState;
                    gameplayScriptContext->cameraMode = &activePawnCamera.mode;
                    gameplayScriptContext->worldChanged = [&] {
                        if (!runtimeWorld)
                            return;
                        runtimeEntities = resolveScene(renderer->resourceManager(), *runtimeWorld);
                        renderer->setScenario(runtimeEntities);
                    };
                    gameplayScriptContext->actorSpawned = [&](std::uint64_t entityId) {
                        if (!player)
                            return;
                        const auto entity =
                            std::find_if(runtimeEntities.begin(), runtimeEntities.end(),
                                         [&](const auto &value) { return value.id == entityId; });
                        if (entity != runtimeEntities.end() && entity->collider.collisionEnabled &&
                            entity->collider.shape != scene::ColliderShape::None)
                            (void)player->physicsWorld().addBody(*entity);
                    };
                    gameplayScriptContext->respawn = [&]() {
                        if (!activeGameMode || !activeController || !runtimeWorld ||
                            !activeGameMode->canRespawn(respawnsUsed) || playerFrame.alive)
                            return false;
                        const auto defeated = pawnEntityId;
                        const auto spawned = activeGameMode->respawn(
                            *runtimeWorld, renderer->resourceManager(), *activeController, defeated,
                            respawnsUsed, defeatedSeconds,
                            gameplay::spawnTeamOf(gameState, activeController->controllerId()));
                        if (!spawned)
                            return false;
                        ++respawnsUsed;
                        if (matchFlow)
                            matchFlow->playerSpawned(gameState, activeController->controllerId());
                        defeatedSeconds = 0;
                        if (defeated != 0) {
                            animationSystem.remove(defeated);
                            std::erase_if(animatedActors, [&](const AnimatedActor &actor) {
                                return actor.id == defeated;
                            });
                        }
                        pawnEntityId = spawned->entity;
                        playerTuning.spawn = spawned->position;
                        runtimeEntities = resolveScene(renderer->resourceManager(), *runtimeWorld);
                        if (activePawnCamera.mode != scene::CameraMode::FirstPerson) {
                            const auto resolved = scene::resolveGameObjectInstance(
                                renderer->resourceManager(), *runtimeWorld->find(pawnEntityId));
                            const scene::MeshComponent *mesh = nullptr;
                            const scene::AnimationComponent *animation = nullptr;
                            for (const auto &part : resolved.composition.components) {
                                if (const auto *value = std::get_if<scene::MeshComponent>(&part))
                                    mesh = value;
                                if (const auto *value =
                                        std::get_if<scene::AnimationComponent>(&part))
                                    animation = value;
                            }
                            if (mesh && animation) {
                                const auto resource =
                                    renderer->resourceManager().loadMesh(mesh->meshResource);
                                if (!resource)
                                    return false;
                                animationSystem.play(
                                    pawnEntityId, resource.data,
                                    {animation->clip, animation->playbackSpeed, animation->loop});
                                animatedActors.push_back(
                                    {pawnEntityId,
                                     mesh->meshResource,
                                     {animation->clip, animation->playbackSpeed, animation->loop},
                                     resource.data,
                                     std::nullopt});
                            }
                        }
                        player = std::make_unique<gameplay::Player>(
                            runtimeEntities, playerTuning, starterWeapon,
                            authoredScene.world().physics, gameplayContent);
                        {
                            std::vector<std::string> loadoutDiagnostics;
                            auto loadout = gameplay::loadWeaponLoadout(
                                renderer->resourceManager(),
                                gameplayContent->settings().defaultLoadout, loadoutDiagnostics);
                            for (const auto &diagnostic : loadoutDiagnostics)
                                log.info(
                                    "subsystem=gameplay event=weapon-item-unavailable detail=" +
                                    diagnostic);
                            if (!loadout.empty())
                                player->setWeaponLoadout(std::move(loadout));
                            std::vector<std::string> pickupDiagnostics;
                            fps::gameplay::spawnScenePickups(*player, runtimeEntities,
                                                             renderer->resourceManager(),
                                                             pickupDiagnostics);
                            for (const auto &diagnostic : pickupDiagnostics)
                                log.info("subsystem=gameplay event=pickup-unavailable detail=" +
                                         diagnostic);
                        }
                        renderer->setScenario(runtimeEntities);
                        cameraManager.reset();
                        return true;
                    };
                    graphRuntime.start(renderer->resourceManager(), runtimeEntities,
                                       gameplay::makeGameplayBindings(gameplayScriptContext));
                    weaponFeedback = gameplay::WeaponFeedback(gameplayContent);
                    weaponFeedback.setWeapon(starterWeapon);
                    weaponFeedback.setScene(runtimeEntities);
                    scriptLogCursor = 0;
                    scriptDiagnosticCursor = 0;
                    started = true;
                    for (const auto &actor : animatedActors)
                        if (actor.graph)
                            animationSystem.playGraph(actor.id, actor.resource, *actor.graph);
                        else
                            animationSystem.play(actor.id, actor.resource, actor.settings);
                    for (const auto &emitter : audioEmitters) {
                        const auto emitterVoice = audio.play(
                            emitter.clip,
                            {.position = emitter.position,
                             .gain = emitter.settings.gain,
                             .minimumDistance = emitter.settings.minimumDistance,
                             .maximumDistance = emitter.settings.maximumDistance,
                             .attenuationCurve = static_cast<audio::AttenuationCurve>(
                                 emitter.settings.attenuationCurve),
                             .bus = emitter.settings.bus == scene::AudioEmitterBus::Ambient
                                        ? audio::AudioBus::Ambient
                                        : audio::AudioBus::Sfx,
                             .priority = emitter.settings.priority,
                             .spatial = true,
                             .loop = emitter.settings.loop});
                        if (emitterVoice) {
                            activeAudio.push_back(emitterVoice.handle);
                            emitterPlayback.emplace(emitter.id, emitterVoice.handle);
                        } else
                            log.info("subsystem=audio event=emitter-start-failed detail=" +
                                     emitterVoice.diagnostic);
                    }
                    paused = false;
                    lastKills = 0;
                    hitMarker = 0;
                    log.info("subsystem=game event=started weapon=" + starterWeapon.weaponId);
                    gameTitle = "Playing " + starterWeapon.displayName +
                                " | Esc: Menu | F: Restart | Q: Return";
                }
                if (started &&
                    ((!uiBlocksInput && gameInput.action(InputAction::ReturnToMenu).pressed) ||
                     requestReturn)) {
                    requestReturn = false;
                    graphRuntime.stop();
                    gameplayScriptContext.reset();
                    audio.stopAll();
                    activeAudio.clear();
                    emitterPlayback.clear();
                    player.reset();
                    if (character) {
                        renderer->setAnimatedMesh(gameplay::characterBodyId,
                                                  "third-party/quaternius-ual/mannequin.glb", {});
                        character.reset();
                    }
                    squad.reset();
                    std::vector<std::uint64_t> squadBodyIds;
                    if (activeGameMode && activeGameMode->asset().botSlots > 0)
                        for (const auto &member : squadMembers)
                            squadBodyIds.push_back(member.entity);
                    squadMembers.clear();
                    // Simulated bodies return to their authored start pose.
                    runtimeEntities = playStartEntities;
                    renderer->setScenario(runtimeEntities);
                    for (auto &entity : runtimeEntities)
                        if (entity.id == botEntityId)
                            entity.transform.position = botSpawn;
                    for (const auto &actor : animatedActors) {
                        animationSystem.remove(actor.id);
                        renderer->setAnimatedMesh(actor.id, actor.mesh, {});
                    }
                    // Match bots exist only for the round that created them.
                    std::erase_if(animatedActors, [&](const AnimatedActor &actor) {
                        return std::find(squadBodyIds.begin(), squadBodyIds.end(), actor.id) !=
                               squadBodyIds.end();
                    });
                    if (pawnEntityId != 0) {
                        std::erase_if(animatedActors, [&](const AnimatedActor &actor) {
                            return actor.id == pawnEntityId;
                        });
                        if (activeController)
                            activeController->unpossess();
                        pawnEntityId = 0;
                        respawnsUsed = 0;
                        defeatedSeconds = 0;
                        runtimeWorld.reset();
                        playerTuning.spawn = {0, 0, 3};
                    }
                    started = false;
                    deathFlow.reset();
                    deathKiller = 0;
                    matchFlow.reset();
                    if (gameUi && activeGameMode)
                        publishMatchHud(*gameUi, *activeGameMode, gameplay::GameState{}, 0,
                                        presenter);
                    paused = false;
                    camera = startCamera;
                    window.setMouseCaptured(false);
                    targetTints.fill({.85f, .2f, .2f, 1});
                    renderer->setTargetTints(targetTints);
                    gameTitle = "Start | Space: Start | X: Quit";
                    log.info("subsystem=game event=returned-to-start");
                }
                if (started && !paused && player) {
                    gameState.elapsedSeconds += frame.clampedSeconds;
                    // While a defeat is on screen the death flow owns F: the respawn action
                    // respawns (or the delay does), and the legacy Reset restart must not skip it.
                    const bool deathFlowOwnsRespawn =
                        activeGameMode && (activeGameMode->asset().respawnEnabled ||
                                           !activeGameMode->asset().deathScreenWidget.empty());
                    if (deathFlowOwnsRespawn && deathFlow.state().active)
                        gameInput.setAction(InputAction::Reset, {});
                    playerFrame = player->advance(gameInput, frame.clampedSeconds);
                    if (playerFrame.alive)
                        defeatedSeconds = 0;
                    else
                        defeatedSeconds += frame.clampedSeconds;
                    std::vector<gameplay::MatchEvent> matchEvents;
                    if (matchFlow)
                        matchEvents = matchFlow->advance(gameState, frame.clampedSeconds);
                    publishMatchEvents(gameUi.get(), presenter, localId(), matchEvents);
                    // A new round restores the bots and returns the player to its spawn.
                    const bool newRound =
                        std::any_of(matchEvents.begin(), matchEvents.end(), [&](const auto &event) {
                            return event.kind == gameplay::MatchEventKind::PhaseChanged &&
                                   event.phase == gameplay::MatchPhase::InProgress &&
                                   gameState.round > 1;
                        });
                    if (newRound && squad) {
                        squad->reset();
                        player = std::make_unique<gameplay::Player>(
                            runtimeEntities, playerTuning, starterWeapon,
                            authoredScene.world().physics, gameplayContent);
                        playerAliveLastFrame = true;
                        playerKiller = 0;
                        deathKiller = 0;
                        deathFlow.reset();
                        if (matchFlow)
                            matchFlow->playerSpawned(gameState, localId());
                    }
                    if (gameUi && matchFlow && activeGameMode)
                        publishMatchHud(*gameUi, *activeGameMode, gameState, localId(), presenter);
                    const bool waveDue =
                        std::any_of(matchEvents.begin(), matchEvents.end(), [&](const auto &event) {
                            return event.kind == gameplay::MatchEventKind::WaveRespawn &&
                                   (event.team < 0 ||
                                    event.team ==
                                        gameplay::spawnTeamOf(gameState,
                                                              activeController
                                                                  ? activeController->controllerId()
                                                                  : 0));
                        });
                    if (playerAliveLastFrame && !playerFrame.alive) {
                        deathKiller = playerKiller;
                        fallenCamera = playerFrame.camera;
                    }
                    if (playerAliveLastFrame && !playerFrame.alive && matchFlow &&
                        activeController) {
                        // The starter runtime has no player-damage path, so every player death
                        // is environmental (a fall out of the arena) and has no killer.
                        // Bot damage names the bot; a fall out of the arena has no killer.
                        const std::uint64_t killer = playerKiller;
                        playerKiller = 0;
                        publishMatchEvents(
                            gameUi.get(), presenter, localId(),
                            matchFlow->kill(gameState, killer, activeController->controllerId()));
                    }
                    playerAliveLastFrame = playerFrame.alive;
                    // The death flow decides when the defeated player spawns again: after the delay
                    // (auto) or when the respawn action is pressed after it (manual).
                    gameplay::DeathFlowInput deathInput;
                    deathInput.seconds = static_cast<float>(frame.clampedSeconds);
                    deathInput.alive = playerFrame.alive;
                    deathInput.killer = deathKiller;
                    deathInput.canRespawn =
                        activeGameMode && activeGameMode->canRespawn(respawnsUsed);
                    deathInput.waveDue = waveDue;
                    deathInput.respawnPressed = gameInput.action(InputAction::Respawn).pressed;
                    const auto deathState = deathFlow.advance(deathInput);
                    if (deathState.respawn && gameplayScriptContext &&
                        gameplayScriptContext->respawn)
                        (void)gameplayScriptContext->respawn();
                    if (activeGameMode && activePawnCamera.mode != scene::CameraMode::FirstPerson) {
                        auto cameraTarget = playerFrame.state.feet;
                        if (gameplayScriptContext && gameplayScriptContext->viewTarget != 0 &&
                            runtimeWorld)
                            if (const auto *view =
                                    runtimeWorld->find(gameplayScriptContext->viewTarget))
                                cameraTarget = runtimeWorld->worldTransform(view->id).position;
                        playerFrame.camera = cameraManager.update(
                            cameraTarget, playerFrame.camera.yaw, playerFrame.camera.pitch,
                            activePawnCamera, &player->physicsWorld(), frame.clampedSeconds);
                        bool pawnMoved = false;
                        for (auto &entity : runtimeEntities)
                            if (entity.id == pawnEntityId) {
                                entity.transform.position = playerFrame.state.feet;
                                entity.transform.rotation.y = playerFrame.camera.yaw;
                                pawnMoved = true;
                                break;
                            }
                        if (pawnMoved)
                            renderer->setScenario(runtimeEntities);
                    }
                    if (physics::applyBodyTransforms(runtimeEntities, playerFrame.bodies) > 0)
                        renderer->setScenario(runtimeEntities);
                    // ADR 0047/0048: replaced destructibles leave the runtime scene (Return
                    // restores them); damaged copies, cell runs and debris are appended with the
                    // other presentation entities.
                    const auto &hidden = playerFrame.destruction.hidden;
                    if (std::erase_if(runtimeEntities, [&](const scene::Entity &entity) {
                            return std::find(hidden.begin(), hidden.end(), entity.id) !=
                                   hidden.end();
                        }) > 0)
                        renderer->setScenario(runtimeEntities);
                    for (const auto &event : playerFrame.destruction.events)
                        log.info("subsystem=destruction event=" +
                                 std::string(gameplay::destructionEventName(event.kind)) +
                                 " entity=" + std::to_string(event.entity) +
                                 " fragments=" + std::to_string(event.fragments) +
                                 " cells=" + std::to_string(event.cells));
                    for (const auto &effect : playerFrame.destruction.effects)
                        weaponFeedback.spawn(effect);
                    for (const auto &explosion : playerFrame.destruction.explosions)
                        weaponFeedback.addShake(explosion.position, explosion.shake,
                                                explosion.radius);
                    cuePlayer.play(audio, playerFrame.destruction.sounds, activeAudio);
                    // Defeated: the camera stays where the player fell or circles the killer.
                    if (deathState.active) {
                        const auto killerFeet = squadFeet.find(deathState.killer);
                        const core::Vec3 *killerAt =
                            killerFeet != squadFeet.end() ? &killerFeet->second : nullptr;
                        playerFrame.camera = gameplay::deathCamera(deathFlow.rules(), fallenCamera,
                                                                   killerAt, deathState.elapsed);
                    }
                    camera = playerFrame.camera;
                    graphRuntime.advance(frame.clampedSeconds);
                    for (const auto &hit : playerFrame.combat.damageEvents)
                        graphRuntime.hit(hit.target, hit.damage);
                    const auto &scriptLogs = graphRuntime.logs();
                    for (; scriptLogCursor < scriptLogs.size(); ++scriptLogCursor)
                        log.info("subsystem=script event=log " + scriptLogs[scriptLogCursor]);
                    const auto &scriptDiagnostics = graphRuntime.diagnostics();
                    for (; scriptDiagnosticCursor < scriptDiagnostics.size();
                         ++scriptDiagnosticCursor)
                        log.info("subsystem=script event=diagnostic " +
                                 scriptDiagnostics[scriptDiagnosticCursor]);
                    // Legacy single clip only when the CC0 weapon set is missing.
                    if (playerFrame.combat.shots > 0 && firingClip &&
                        !cuePlayer.loaded(gameplayContent->cueHandle(starterWeapon.fireSound))) {
                        for (int shot = 0; shot < playerFrame.combat.shots; ++shot) {
                            const auto played = audio.playOneShot(firingClip, camera.position, .9f);
                            if (played)
                                activeAudio.push_back(played.handle);
                        }
                    }
                }
                if (started && !paused && squad) {
                    if (gameInput.action(InputAction::Reset).pressed)
                        squad->reset();
                    // Match bots (ADR 0065) fight only in modes that fill bot slots. The legacy
                    // starter bot keeps its behaviour: it neither shoots the player nor reacts to
                    // the player's shots.
                    const bool botsFight = activeGameMode && activeGameMode->asset().botSlots > 0;
                    gameplay::BotSquadPlayer squadPlayer;
                    squadPlayer.playerId = localId();
                    squadPlayer.team = gameplay::spawnTeamOf(gameState, localId());
                    squadPlayer.feet = playerFrame.state.feet;
                    squadPlayer.radius = playerTuning.capsuleRadius;
                    squadPlayer.height = playerTuning.capsuleHeight;
                    // Bots fight only while the match is live: in warmup, between rounds and after
                    // the match they roam (ADR 0067).
                    const bool matchLive =
                        !matchFlow || gameState.phase == gameplay::MatchPhase::InProgress;
                    squadPlayer.alive = botsFight && player && playerFrame.alive && matchLive;
                    squadPlayer.firedShot = playerFrame.combat.shots > 0;
                    const auto squadFrame = squad->advance(
                        static_cast<float>(frame.clampedSeconds), squadPlayer,
                        botsFight ? std::span<const gameplay::TargetState>(playerFrame.targets)
                                  : std::span<const gameplay::TargetState>{},
                        activeGameMode.get());
                    if (player) {
                        const auto outcome = gameplay::applyBotSquadFrame(
                            *player, matchFlow.get(), gameState, localId(), squadFrame);
                        if (squadFrame.playerDamage > 0) {
                            graphRuntime.damaged(
                                localId(),
                                squadFrame.playerDamage *
                                    player->incomingScale(scene::DamageType::Bullet),
                                scene::DamageType::Bullet);
                            log.info("subsystem=bot event=player-damage amount=" +
                                     std::to_string(squadFrame.playerDamage) +
                                     " shielded=" + std::to_string(outcome.shielded) +
                                     " health=" + std::to_string(outcome.healthAfter) +
                                     " defeated=" + std::to_string(outcome.playerDefeated));
                            if (outcome.playerDefeated) {
                                graphRuntime.defeated(localId());
                                playerKiller = outcome.killer;
                            }
                        }
                        publishMatchEvents(gameUi.get(), presenter, localId(), outcome.events);
                    }
                    for (const auto &hit : squadFrame.hits)
                        graphRuntime.hit(hit.target, hit.damage);
                    squadOwners.clear();
                    for (const auto &pose : squadFrame.poses) {
                        squadFeet[pose.playerId] = pose.feet;
                        squadOwners.push_back(
                            {pose.entity,
                             {pose.feet, gameplay::botMeshYaw(pose), pose.yaw, pose.aimPitch},
                             pose.visible});
                        for (auto &actor : runtimeEntities) {
                            if (actor.id == pose.entity) {
                                // The character at the bot's feet, hidden while it is defeated.
                                actor.transform.position =
                                    pose.visible ? pose.feet
                                                 : core::Vec3{pose.feet.x, -1000.f, pose.feet.z};
                                actor.transform.rotation = {0, gameplay::botMeshYaw(pose), 0};
                            } else if (pose.body != 0 && actor.id == pose.body && botsFight &&
                                       player) {
                                // The player's shots hit the bot where it stands; the volume is
                                // removed while it is defeated or spawn-protected.
                                gameplay::moveSquadBody(player->physicsWorld(), actor,
                                                        pose.bodyPosition, pose.hittable);
                            }
                        }
                        const auto actor = std::find_if(
                            animatedActors.begin(), animatedActors.end(),
                            [&](const auto &candidate) { return candidate.id == pose.entity; });
                        const auto &wanted = gameplay::botClipFor(squadClips, pose);
                        if (actor != animatedActors.end() && !actor->graph && !wanted.empty() &&
                            actor->settings.clip != wanted) {
                            actor->settings.clip = wanted;
                            animationSystem.play(actor->id, actor->resource, actor->settings);
                        }
                    }
                    for (const auto &respawn : squadFrame.respawned)
                        log.info("subsystem=bot event=respawned bot=" +
                                 std::to_string(respawn.playerId));
                    std::vector<gameplay::WeaponFeedback::RemoteShot> botShots;
                    for (const auto &shot : squadFrame.shots) {
                        // Shots leave the held weapon's muzzle (ADR 0067).
                        const auto muzzle = squadWeapons.muzzle(shot.entity);
                        botShots.push_back(
                            {muzzle ? *muzzle : shot.origin, shot.end, shot.direction});
                    }
                    weaponFeedback.playRemoteShots(squadWeapon, botShots);
                    renderer->setScenario(runtimeEntities);
                }
                if (started && !paused && !animatedActors.empty()) {
                    if (activeGameMode && pawnEntityId != 0 && !character &&
                        activePawnCamera.mode != scene::CameraMode::FirstPerson) {
                        const float horizontalSpeed =
                            std::hypot(playerFrame.state.velocity.x, playerFrame.state.velocity.z);
                        const auto &characterAsset = activePawnCharacterAsset;
                        const std::string &clip = !playerFrame.state.grounded
                                                      ? characterAsset.jumpClip
                                                  : horizontalSpeed > .2f ? characterAsset.walkClip
                                                                          : characterAsset.idleClip;
                        const auto actor = std::find_if(
                            animatedActors.begin(), animatedActors.end(),
                            [&](const auto &candidate) { return candidate.id == pawnEntityId; });
                        if (actor != animatedActors.end() && actor->settings.clip != clip) {
                            actor->settings.clip = clip;
                            animationSystem.play(actor->id, actor->resource, actor->settings);
                        }
                    }
                    animationSystem.advance(frame.clampedSeconds);
                    for (const auto &actor : animatedActors) {
                        const auto vertices = animationSystem.deform(actor.id);
                        renderer->setAnimatedMesh(actor.id, actor.mesh, vertices);
                    }
                }
                if (started && player && playerFrame.droppedSeconds > 0) {
                    log.info("subsystem=timing event=catch-up-dropped seconds=" +
                             std::to_string(playerFrame.droppedSeconds));
                }
                if (started && player && playerFrame.combat.startedReload) {
                    log.info("subsystem=weapon event=reload-started magazine=" +
                             std::to_string(playerFrame.weapon.magazine) +
                             " reserve=" + std::to_string(playerFrame.weapon.reserve));
                }
                if (started && player && playerFrame.combat.hits > 0) {
                    hitMarker = .12f;
                    log.info("subsystem=combat event=hit hits=" +
                             std::to_string(playerFrame.combat.hits) +
                             " distance=" + std::to_string(playerFrame.combat.lastHitDistance));
                }
                if (started && player && playerFrame.combat.kills > 0) {
                    log.info("subsystem=combat event=target-down total-kills=" +
                             std::to_string(lastKills + playerFrame.combat.kills));
                }
                if (started && player)
                    lastKills += playerFrame.combat.kills;
                hitMarker = std::max(0.f, hitMarker - static_cast<float>(frame.realSeconds));
                for (std::size_t i = 0;
                     started && player && i < targetTints.size() && i < playerFrame.targets.size();
                     ++i) {
                    const auto &target = playerFrame.targets[i];
                    const float ratio = target.maxHealth > 0 ? target.health / target.maxHealth : 0;
                    targetTints[i] =
                        target.alive
                            ? std::array<float, 4>{.1f + .75f * ratio, .2f * ratio, .2f * ratio, 1}
                            : std::array<float, 4>{.12f, .12f, .12f, 1};
                }
                if (started && player)
                    renderer->setTargetTints(targetTints);
                const float reloadProgress =
                    started && player && playerFrame.weapon.reloading
                        ? std::clamp(1.f - playerFrame.weapon.reloadRemaining / weaponReloadSeconds,
                                     0.f, 1.f)
                        : -1.f;
                int targetHealth = 0;
                if (started && player)
                    for (const auto &target : playerFrame.targets)
                        targetHealth += static_cast<int>(target.health);
                const renderer::HudState hudState{
                    .crosshair = started && player && !paused,
                    .hitMarkerSeconds = hitMarker,
                    .reloadProgress = reloadProgress,
                    .outOfAmmo = started && player && playerFrame.weapon.magazine == 0 &&
                                 playerFrame.weapon.reserve == 0 && !playerFrame.weapon.reloading,
                    .magazine = started && player ? playerFrame.weapon.magazine : -1,
                    .reserve = started && player ? playerFrame.weapon.reserve : -1,
                    .targetHealth = started && player ? targetHealth : -1,
                    .playerHealth = started && player ? playerFrame.health : -1,
                    .weaponName =
                        started && player ? playerFrame.equippedWeaponName : std::string{},
                    .crosshairSpread = started && player ? playerFrame.weapon.spread : 0.f};
                if (gameUi) {
                    gameUi->setHud(hudState, started && player);
                    ui::GameUiInput uiInput;
                    if (const auto pointer = window.pointerPosition()) {
                        uiInput.pointerValid = true;
                        uiInput.pointerX = pointer->first;
                        uiInput.pointerY = pointer->second;
                    }
                    uiInput.pointerDown = inputRouter.primaryDown;
                    uiInput.wheel = uiWheel;
                    uiInput.typed = textEvents.typed;
                    uiInput.textBackspace = textEvents.textBackspace;
                    uiInput.textDelete = textEvents.textDelete;
                    uiInput.textHome = textEvents.textHome;
                    uiInput.textEnd = textEvents.textEnd;
                    uiInput.textShift = textEvents.textShift;
                    uiInput.textSelectAll = textEvents.textSelectAll;
                    uiInput.textCopy = textEvents.textCopy;
                    uiInput.textCut = textEvents.textCut;
                    uiInput.textPaste = textEvents.textPaste;
                    const auto navPressed = [&](const char *name) {
                        return inputManager.action("ui", name).pressed;
                    };
                    uiInput.navUp = navPressed("ui-up");
                    uiInput.navDown = navPressed("ui-down");
                    uiInput.navLeft = navPressed("ui-left");
                    uiInput.navRight = navPressed("ui-right");
                    uiInput.navAccept = navPressed("ui-accept");
                    uiInput.navBack = navPressed("ui-back");
                    for (const auto &name : gameplayActionNames) {
                        const auto &state = inputManager.action("gameplay", name);
                        if (state.pressed)
                            uiInput.pressedActions.push_back(name);
                        if (state.released)
                            uiInput.releasedActions.push_back(name);
                    }
                    // Death screen (ADR 0067): the widget the mode names, driven by the death flow.
                    if (activeGameMode) {
                        gameUi->setDeathScreen(started ? activeGameMode->asset().deathScreenWidget
                                                       : std::string());
                        const auto &deathShown = deathFlow.state();
                        const auto killedBy =
                            deathShown.killer == 0
                                ? std::string("the environment")
                                : gameplay::matchPlayerLabel(deathShown.killer, localId());
                        for (const auto &[name, value] :
                             gameplay::deathScreenValues(deathShown, killedBy))
                            gameUi->manager().setGlobal(name, value);
                    }
                    const auto [windowWidth, windowHeight] = window.pixelSize();
                    gameUi->update(frame.clampedSeconds, {0, 0, windowWidth, windowHeight},
                                   uiInput);
                    gameUi->render(windowWidth, windowHeight);
                    uiBlocksInput = gameUi->blocksGameInput();
                    // The UI owns the cursor and mouse capture; apply changes only on transitions
                    // so Tab (manual capture toggle) keeps working.
                    const bool wantCursor = !started || gameUi->manager().cursorVisible();
                    const bool wantCapture = started && !gameUi->manager().cursorVisible();
                    if (wantCursor != uiCursorShown) {
                        window.setCursorVisible(wantCursor);
                        uiCursorShown = wantCursor;
                    }
                    if (wantCapture != uiCaptured) {
                        window.setMouseCaptured(wantCapture);
                        uiCaptured = wantCapture;
                    }
                }
                // The pixel HUD is only the fallback when no HUD widget was created.
                renderer->setHud(gameUi && gameUi->hudProvided()
                                     ? renderer::HudState{.crosshair = false}
                                     : hudState);
                if (started && player && !playerFrame.alive)
                    gameTitle = "Defeated | F: Restart | Q: Return";
                if (started && player)
                    camera = playerFrame.camera;
                core::Vec3 muzzle = camera.position;
                std::optional<core::Vec3> ejection;
                if (started && player && character) {
                    // Body, rifle and shot effects ride on top of the simulated scene each frame.
                    gameplay::CharacterView view;
                    view.camera = playerFrame.camera;
                    view.feet = playerFrame.state.feet;
                    view.velocity = playerFrame.state.velocity;
                    view.grounded = playerFrame.state.grounded;
                    view.weapon = playerFrame.weapon;
                    if (!paused)
                        view.combat = playerFrame.combat;
                    view.reloadSeconds = weaponReloadSeconds;
                    const auto characterFrame = character->advance(
                        view, paused ? 0.f : static_cast<float>(frame.clampedSeconds));
                    characterScene = runtimeEntities;
                    gameplay::appendCharacterEntities(characterScene, characterFrame);
                    renderer->setAnimatedMesh(gameplay::characterBodyId,
                                              characterFrame.body.meshAsset,
                                              characterFrame.bodyVertices);
                    camera = characterFrame.camera;
                    muzzle = characterFrame.muzzle;
                    ejection = characterFrame.ejection;
                } else if (started && player) {
                    characterScene = runtimeEntities;
                    // Bodiless fallback: shots leave from just below and right of the eye.
                    muzzle = {camera.position.x + std::cos(camera.yaw) * .12f -
                                  std::sin(camera.yaw) * .5f,
                              camera.position.y - .12f,
                              camera.position.z - std::sin(camera.yaw) * .12f -
                                  std::cos(camera.yaw) * .5f};
                }
                if (started && player) {
                    // Tracers, flash, impacts, decals, shake and weapon sounds (ADR 0046).
                    gameplay::FeedbackView feedbackView;
                    feedbackView.camera = camera;
                    feedbackView.muzzle = muzzle;
                    feedbackView.ejection = ejection;
                    feedbackView.weapon = playerFrame.weapon;
                    if (!paused)
                        feedbackView.combat = playerFrame.combat;
                    feedbackView.reloadSeconds = weaponReloadSeconds;
                    feedbackView.cues = playerFrame.weaponCues;
                    for (const auto &hit : playerFrame.targetDamage) {
                        graphRuntime.damaged(hit.entity, hit.damage, hit.type);
                        if (hit.killed)
                            graphRuntime.defeated(hit.entity);
                    }
                    weaponFeedback.advance(feedbackView,
                                           paused ? 0.f : static_cast<float>(frame.clampedSeconds));
                    const auto &effects = weaponFeedback.entities();
                    characterScene.insert(characterScene.end(), effects.begin(), effects.end());
                    const auto markers = gameplay::worldMarkers(playerFrame);
                    characterScene.insert(characterScene.end(), markers.begin(), markers.end());
                    characterScene.insert(characterScene.end(),
                                          playerFrame.destruction.debris.begin(),
                                          playerFrame.destruction.debris.end());
                    if (squadWeapons.active()) {
                        // Bot weapons follow this frame's animation pose.
                        const auto held = squadWeapons.place(squadOwners, animationSystem);
                        characterScene.insert(characterScene.end(), held.begin(), held.end());
                    }
                    renderer->setScenario(characterScene);
                    cuePlayer.play(audio, weaponFeedback.sounds(), activeAudio);
                    const auto shake = weaponFeedback.shake();
                    camera.pitch = std::clamp(camera.pitch + shake.pitch, -1.5f, 1.5f);
                    camera.yaw += shake.yaw;
                    camera.verticalFov = renderer::verticalFovFromHorizontal(
                                             videoSettings.fieldOfView, viewportAspect) *
                                         shake.fovScale;
                    hitMarker = std::max(hitMarker, weaponFeedback.hitMarkerSeconds());
                }
                if (!(started && player))
                    camera.verticalFov = renderer::verticalFovFromHorizontal(
                        videoSettings.fieldOfView, viewportAspect);
                renderer->setCamera(camera);
                renderer->setPostProcess(
                    renderer::resolvePostProcessVolumes(runtimeEntities, camera.position));
                if (navigationDebug) {
                    auto [vertices, indices] =
                        navigationOverlay(*navigationDebug, camera, viewportAspect);
                    if (!navigationOverlayReported) {
                        log.info("subsystem=navigation event=runtime-overlay-geometry vertices=" +
                                 std::to_string(vertices.size()) +
                                 " triangles=" + std::to_string(indices.size() / 3));
                        log.flush();
                        navigationOverlayReported = true;
                    }
                    renderer->drawUi(vertices, indices);
                }
                const float cosinePitch = std::cos(camera.pitch);
                audio.setListener({camera.position,
                                   {std::sin(camera.yaw) * cosinePitch, std::sin(camera.pitch),
                                    -std::cos(camera.yaw) * cosinePitch},
                                   {0, 1, 0}});
            }
            audio.update(static_cast<float>(frame.clampedSeconds));
            std::erase_if(activeAudio, [&](const auto handle) {
                const auto state = audio.state(handle);
                return state == fps::audio::PlaybackState::Completed ||
                       state == fps::audio::PlaybackState::Stopped ||
                       state == fps::audio::PlaybackState::Invalid;
            });
            std::erase_if(emitterPlayback, [&](const auto &entry) {
                const auto state = audio.state(entry.second);
                return state == fps::audio::PlaybackState::Completed ||
                       state == fps::audio::PlaybackState::Stopped ||
                       state == fps::audio::PlaybackState::Invalid;
            });
            if (titleElapsed >= .25) {
                std::ostringstream title;
                title << std::fixed << std::setprecision(1) << "FPS Starter - " << gameTitle
                      << " | frame=" << frame.realSeconds * 1000
                      << "ms avg=" << timing.statistics().averageSeconds * 1000 << "ms fps="
                      << (timing.statistics().averageSeconds > 0
                              ? 1 / timing.statistics().averageSeconds
                              : 0)
                      << " | move=" << gameInput.moveX() << ',' << gameInput.moveY()
                      << " camera=" << camera.position.x << ',' << camera.position.z;
                if (player)
                    title << " feet=" << playerFrame.state.feet.x << ',' << playerFrame.state.feet.y
                          << ',' << playerFrame.state.feet.z
                          << " grounded=" << playerFrame.state.grounded;
                title << " capture=" << (window.mouseCaptured() ? "on" : "off");
                window.setTitle(title.str());
                // ADR 0033: periodic input debug dump, flattened to keep one record per line.
                auto debugInput = inputManager.debugDump();
                std::replace(debugInput.begin(), debugInput.end(), '\n', ' ');
                log.info("subsystem=input event=debug-dump " + debugInput);
                titleElapsed = 0;
            }
            const bool presented = running && renderer && renderer->render();
            if (profile && presented) {
                // FPS_ENGINE_PROFILE=1: frame rate and GPU pass times every two seconds.
                ++profileFrames;
                profileSeconds += frame.realSeconds;
                if (profileSeconds >= 2.0) {
                    const auto stats = renderer->statistics();
                    std::cerr << "profile fps="
                              << static_cast<double>(profileFrames) / profileSeconds
                              << " gpu-shadow-ms=" << stats.gpuShadowMilliseconds
                              << " gpu-scene-ms=" << stats.gpuSceneMilliseconds
                              << " gpu-present-ms=" << stats.gpuPresentMilliseconds
                              << " sun-cascades=" << stats.sunCascades
                              << " cascades-cached=" << stats.sunShadowCachedCascades
                              << " sun-draws=" << stats.shadowDrawCalls
                              << " local-shadowed=" << stats.shadowedLights
                              << " scene-draws=" << stats.drawCalls
                              << " scene-target=" << stats.renderWidth << 'x' << stats.renderHeight
                              << " view-culled=" << stats.viewDistanceCulled << '\n'
                              << std::flush;
                    profileFrames = 0;
                    profileSeconds = 0;
                }
            }
            if (options.frameLimit && ++frames >= *options.frameLimit) {
                log.info("subsystem=application event=frame-limit-reached");
                running = false;
            }
            if (running && !presented) {
                // Idle shell pacing only; not a simulation step or frame-time guarantee.
                window.idle();
            }
        }
        if (renderer) {
            renderer->finish();
        }
        if (gameUi)
            gameUi->end();
        if (player) {
            player.reset();
            log.info("subsystem=physics event=shutdown");
        }
        squad.reset();
    }
    log.info("subsystem=platform event=shutdown");
    log.info("subsystem=core event=shutdown");
    log.info("subsystem=application event=shutdown status=success");
    log.flush();
}

} // namespace fps::core
