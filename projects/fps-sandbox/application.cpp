#include "engine/core/application.hpp"
#include "engine/animation/animation-system.hpp"
#include "engine/audio/audio-module.hpp"
#include "engine/audio/audio-system.hpp"
#include "engine/core/camera.hpp"
#include "engine/core/command-line.hpp"
#include "engine/core/log.hpp"
#include "engine/core/timing.hpp"
#include "engine/gameplay/gameplay-tags.hpp"
#include "engine/modules/module-registry.hpp"
#include "engine/navigation/navigation-system.hpp"
#include "engine/platform/window.hpp"
#include "engine/renderer/renderer.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/scene.hpp"
#include "engine/script/script.hpp"
#include "gameplay/fps/bot.hpp"
#include "gameplay/fps/player.hpp"
#include "gameplay/graph-runtime.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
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
            projected[corner] = {
                clip[0] / clip[3], clip[1] / clip[3], 0, 0, .04f, .86f, .14f, .42f};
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
        log.info("subsystem=project event=loaded scene=" + project.scene.generic_string() +
                 " entities=" + std::to_string(authoredScene.entities().size()));
        fps::audio::AudioSystem audio(options.render &&
                                      moduleRegistry.hasRuntimeFeature("audio.playback"));
        log.info(audio.status().available
                     ? "subsystem=audio event=initialized backend=miniaudio"
                     : "subsystem=audio event=unavailable detail=" + audio.status().diagnostic);
        std::unique_ptr<renderer::Renderer> renderer;
        std::unique_ptr<navigation::NavigationSystem> navigationDebug;
        std::unique_ptr<gameplay::Bot> bot;
        std::uint64_t botEntityId = 0;
        core::Vec3 botSpawn{};
        gameplay::BotFrame botFrame;
        bool navigationOverlayReported = false;
        std::unique_ptr<gameplay::Player> player;
        std::vector<scene::Entity> runtimeEntities;
        struct AnimatedActor {
            std::uint64_t id = 0;
            std::string mesh;
            animation::PlaybackSettings settings;
            std::shared_ptr<const resources::Mesh> resource;
            std::optional<animation::AnimationGraph> graph;
        };
        std::vector<AnimatedActor> animatedActors;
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
        animation::AnimationSystem animationSystem;
        gameplay::GameplayGraphRuntime graphRuntime;
        std::size_t scriptLogCursor = 0;
        std::size_t scriptDiagnosticCursor = 0;
        gameplay::PlayerConfig playerTuning;
        scene::WeaponComponent starterWeapon;
        float weaponReloadSeconds = 1;
        bool started = false;
        bool paused = false;
        if (options.render) {
            renderer = std::make_unique<renderer::Renderer>(window, log, options.requireValidation);
            renderer->setAssetRoot(project.assets);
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
                if (!entity.gameObject)
                    continue;
                if (entity.gameObject->blueprintResource == "gameobjects/starter-bot.fpsobj")
                    botEntityId = entity.id;
                const auto composition =
                    scene::resolveGameObjectInstance(renderer->resourceManager(), entity);
                const scene::MeshComponent *meshComponent = nullptr;
                const scene::AnimationComponent *animationComponent = nullptr;
                const scene::AudioEmitterComponent *audioEmitter = nullptr;
                for (const auto &component : composition.composition.components) {
                    if (const auto *mesh = std::get_if<scene::MeshComponent>(&component))
                        meshComponent = mesh;
                    if (const auto *animation = std::get_if<scene::AnimationComponent>(&component))
                        animationComponent = animation;
                    if (const auto *emitter = std::get_if<scene::AudioEmitterComponent>(&component))
                        audioEmitter = emitter;
                }
                if (animationComponent && meshComponent) {
                    const auto mesh =
                        renderer->resourceManager().loadMesh(meshComponent->meshResource);
                    std::optional<animation::AnimationGraph> graph;
                    if (!animationComponent->graphResource.empty()) {
                        const auto graphSource = renderer->resourceManager().loadGraph(
                            resources::ResourceKind::AnimationGraph,
                            animationComponent->graphResource);
                        if (!graphSource)
                            throw std::runtime_error("Animation graph failed to load: " +
                                                     graphSource.info.diagnostic.describe());
                        graph = animation::loadGraph(project.assets /
                                                     animationComponent->graphResource);
                    }
                    animatedActors.push_back(
                        {entity.id,
                         meshComponent->meshResource,
                         {animationComponent->clip, animationComponent->playbackSpeed,
                          animationComponent->loop},
                         mesh.data,
                         std::move(graph)});
                }
                if (audioEmitter) {
                    const auto clip =
                        renderer->resourceManager().loadAudio(audioEmitter->audioResource);
                    if (!clip)
                        throw std::runtime_error("AudioEmitterComponent failed to load: " +
                                                 clip.info.diagnostic.describe());
                    audioEmitters.push_back(
                        {entity.id, entity.transform.position, *audioEmitter, clip.data});
                }
            }
            playerTuning = gameplay::loadPlayerConfig(project.assets);
            starterWeapon = scene::loadWeaponComponent(renderer->resourceManager(), options.weapon);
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
            weaponReloadSeconds = starterWeapon.reloadSeconds;
            renderer->setScenario(runtimeEntities);
            // The level's World Settings drive the final image exactly as in the editor.
            renderer->setPostProcess(
                renderer::postProcessFromWorld(authoredScene.world().postProcess));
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
        while (running) {
            const auto frame = timing.record(clock.tick());
            titleElapsed += frame.realSeconds;
            if (frame.realSeconds > frame.clampedSeconds) {
                log.info("subsystem=timing event=delta-clamped real-seconds=" +
                         std::to_string(frame.realSeconds));
            }
            window.beginFrame();
            while (const auto event = window.pollEvent()) {
                switch (event->type) {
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
            if (renderer) {
                const auto &input = window.input();
                const auto &startAction = input.action(InputAction::Jump);
                if (!started && startAction.pressed) {
                    player = std::make_unique<gameplay::Player>(runtimeEntities, playerTuning,
                                                                starterWeapon);
                    auto botWorld = runtimeEntities;
                    std::erase_if(botWorld,
                                  [&](const auto &item) { return item.id == botEntityId; });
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
                    bot = std::make_unique<gameplay::Bot>(botWorld, *navigationDebug, botSpawn,
                                                          botConfig, botWeapon);
                    graphRuntime.start(renderer->resourceManager(), runtimeEntities);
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
                    window.setMouseCaptured(true);
                    log.info("subsystem=game event=started weapon=" + starterWeapon.weaponId);
                    gameTitle = "Playing " + starterWeapon.displayName +
                                " | P: Pause | F: Restart | Q: Return";
                } else if (started && input.action(InputAction::Pause).pressed) {
                    paused = !paused;
                    for (const auto &actor : animatedActors)
                        animationSystem.pause(actor.id, paused);
                    for (const auto handle : activeAudio)
                        (void)(paused ? audio.pause(handle) : audio.resume(handle));
                    if (paused)
                        window.setMouseCaptured(false);
                    else
                        window.setMouseCaptured(true);
                    log.info(paused ? "subsystem=game event=paused"
                                    : "subsystem=game event=resumed");
                    gameTitle = paused ? "Paused | P: Resume | F: Restart | Q: Return"
                                       : "Playing | P: Pause | F: Restart | Q: Return";
                }
                if (started && input.action(InputAction::ReturnToMenu).pressed) {
                    graphRuntime.stop();
                    audio.stopAll();
                    activeAudio.clear();
                    emitterPlayback.clear();
                    player.reset();
                    bot.reset();
                    for (auto &entity : runtimeEntities)
                        if (entity.id == botEntityId)
                            entity.transform.position = botSpawn;
                    for (const auto &actor : animatedActors) {
                        animationSystem.remove(actor.id);
                        renderer->setAnimatedMesh(actor.id, actor.mesh, {});
                    }
                    started = false;
                    paused = false;
                    camera = startCamera;
                    window.setMouseCaptured(false);
                    targetTints.fill({.85f, .2f, .2f, 1});
                    renderer->setTargetTints(targetTints);
                    gameTitle = "Start | Space: Start | X: Quit";
                    log.info("subsystem=game event=returned-to-start");
                }
                if (started && !paused && player) {
                    playerFrame = player->advance(input, frame.clampedSeconds);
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
                    if (playerFrame.combat.shots > 0 && firingClip) {
                        for (int shot = 0; shot < playerFrame.combat.shots; ++shot) {
                            const auto played = audio.playOneShot(firingClip, camera.position, .9f);
                            if (played)
                                activeAudio.push_back(played.handle);
                        }
                    }
                }
                if (started && !paused && bot) {
                    if (input.action(InputAction::Reset).pressed) {
                        bot->reset();
                        for (auto &entity : runtimeEntities)
                            if (entity.id == botEntityId)
                                entity.transform.position = botSpawn;
                    }
                    botFrame = bot->advance(static_cast<float>(frame.clampedSeconds));
                    for (const auto &hit : botFrame.combat.damageEvents)
                        graphRuntime.hit(hit.target, hit.damage);
                    const auto actor =
                        std::find_if(runtimeEntities.begin(), runtimeEntities.end(),
                                     [&](const auto &item) { return item.id == botEntityId; });
                    if (actor != runtimeEntities.end())
                        actor->transform.position = botFrame.position;
                    renderer->setScenario(runtimeEntities);
                }
                if (started && !paused && !animatedActors.empty()) {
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
                renderer->setHud(
                    {.crosshair = started && player && !paused,
                     .hitMarkerSeconds = hitMarker,
                     .reloadProgress = reloadProgress,
                     .outOfAmmo = started && player && playerFrame.weapon.magazine == 0 &&
                                  playerFrame.weapon.reserve == 0 && !playerFrame.weapon.reloading,
                     .magazine = started && player ? playerFrame.weapon.magazine : -1,
                     .reserve = started && player ? playerFrame.weapon.reserve : -1,
                     .targetHealth = started && player ? targetHealth : -1,
                     .playerHealth = started && player ? playerFrame.health : -1});
                if (started && player && !playerFrame.alive)
                    gameTitle = "Defeated | F: Restart | Q: Return";
                if (started && player)
                    camera = playerFrame.camera;
                renderer->setCamera(camera);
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
                      << " | move=" << window.input().moveX() << ',' << window.input().moveY()
                      << " camera=" << camera.position.x << ',' << camera.position.z;
                if (player)
                    title << " feet=" << playerFrame.state.feet.x << ',' << playerFrame.state.feet.y
                          << ',' << playerFrame.state.feet.z
                          << " grounded=" << playerFrame.state.grounded;
                title << " capture=" << (window.mouseCaptured() ? "on" : "off");
                window.setTitle(title.str());
                titleElapsed = 0;
            }
            const bool presented = running && renderer && renderer->render();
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
        if (player) {
            player.reset();
            log.info("subsystem=physics event=shutdown");
        }
        bot.reset();
    }
    log.info("subsystem=platform event=shutdown");
    log.info("subsystem=core event=shutdown");
    log.info("subsystem=application event=shutdown status=success");
    log.flush();
}

} // namespace fps::core
