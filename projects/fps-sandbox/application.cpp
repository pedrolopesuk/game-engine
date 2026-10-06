#include "engine/core/application.hpp"
#include "engine/core/camera.hpp"
#include "engine/core/command-line.hpp"
#include "engine/core/log.hpp"
#include "engine/core/timing.hpp"
#include "engine/platform/window.hpp"
#include "engine/renderer/renderer.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/scene.hpp"
#include "gameplay/fps/player.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <string>

namespace fps::core {

void runApplication(const ApplicationOptions &options) {
    Log log(options.logFile);
    log.info("subsystem=application event=startup milestone=M2-player");
    log.info("subsystem=core event=initialized");
    {
        platform::WindowConfig config;
        config.vulkan = options.render;
        config.title = options.render ? "FPS Engine - Vulkan scene" : "FPS Engine - SDL3 shell";
        platform::Window window(config, options.bindings);
        log.info("subsystem=platform event=window-created width=1280 height=720");
        {
            const auto saved = scene::Scene::defaultArena();
            const auto path = std::filesystem::temp_directory_path() / "fps-engine-scene-check.fps";
            saved.save(path);
            const auto loaded = scene::Scene::load(path);
            log.info("subsystem=scene event=roundtrip version=" +
                     std::to_string(scene::Scene::formatVersion) +
                     " entities=" + std::to_string(loaded.entities().size()));
            std::error_code error;
            std::filesystem::remove(path, error);
        }
        std::unique_ptr<renderer::Renderer> renderer;
        std::unique_ptr<gameplay::Player> player;
        float weaponReloadSeconds = 1;
        if (options.render) {
            renderer = std::make_unique<renderer::Renderer>(window, log, options.requireValidation);
            const auto assets = platform::executableDirectory() / "assets";
            const auto tuning = gameplay::loadPlayerConfig(assets);
            const auto weapon =
                scene::loadWeaponComponent(renderer->resourceManager(), "test-rifle.fpsobj");
            weaponReloadSeconds = weapon.reloadSeconds;
            player = std::make_unique<gameplay::Player>(tuning, weapon);
            log.info("subsystem=physics event=initialized library=Jolt-5.3.0 bodies=13 tick-hz=60");
            log.info("subsystem=weapon event=initialized name=" + weapon.displayName +
                     " damage=" + std::to_string(weapon.damage) +
                     " magazine=" + std::to_string(weapon.magazine) +
                     " reserve=" + std::to_string(weapon.reserve) +
                     " reload-seconds=" + std::to_string(weapon.reloadSeconds));
        } else {
            log.info("subsystem=renderer event=disabled reason=explicit-no-render");
        }
        log.flush();
        bool running = true;
        std::uint32_t frames = 0;
        FrameClock clock;
        FrameTiming timing;
        double titleElapsed = 0;
        float lookX = 0;
        float lookY = 0;
        Camera camera;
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
            lookX += window.input().mouseX();
            lookY += window.input().mouseY();
            if (!window.input().focused()) {
                lookX = 0;
                lookY = 0;
            }
            if (renderer) {
                playerFrame = player->advance(window.input(), frame.clampedSeconds);
                camera = playerFrame.camera;
                if (playerFrame.droppedSeconds > 0) {
                    log.info("subsystem=timing event=catch-up-dropped seconds=" +
                             std::to_string(playerFrame.droppedSeconds));
                }
                if (playerFrame.combat.startedReload) {
                    log.info("subsystem=weapon event=reload-started magazine=" +
                             std::to_string(playerFrame.weapon.magazine) +
                             " reserve=" + std::to_string(playerFrame.weapon.reserve));
                }
                if (playerFrame.combat.hits > 0) {
                    hitMarker = .12f;
                    log.info("subsystem=combat event=hit hits=" +
                             std::to_string(playerFrame.combat.hits) +
                             " distance=" + std::to_string(playerFrame.combat.lastHitDistance));
                }
                if (playerFrame.combat.kills > 0) {
                    log.info("subsystem=combat event=target-down total-kills=" +
                             std::to_string(lastKills + playerFrame.combat.kills));
                }
                lastKills += playerFrame.combat.kills;
                hitMarker = std::max(0.f, hitMarker - static_cast<float>(frame.realSeconds));
                for (std::size_t i = 0; i < targetTints.size() && i < playerFrame.targets.size();
                     ++i) {
                    const auto &target = playerFrame.targets[i];
                    const float ratio = target.maxHealth > 0 ? target.health / target.maxHealth : 0;
                    targetTints[i] =
                        target.alive
                            ? std::array<float, 4>{.1f + .75f * ratio, .2f * ratio, .2f * ratio, 1}
                            : std::array<float, 4>{.12f, .12f, .12f, 1};
                }
                renderer->setTargetTints(targetTints);
                const float reloadProgress =
                    playerFrame.weapon.reloading
                        ? std::clamp(1.f - playerFrame.weapon.reloadRemaining / weaponReloadSeconds,
                                     0.f, 1.f)
                        : -1.f;
                int targetHealth = 0;
                for (const auto &target : playerFrame.targets) {
                    targetHealth += static_cast<int>(target.health);
                }
                renderer->setHud({.crosshair = true,
                                  .hitMarkerSeconds = hitMarker,
                                  .reloadProgress = reloadProgress,
                                  .outOfAmmo = playerFrame.weapon.magazine == 0 &&
                                               playerFrame.weapon.reserve == 0 &&
                                               !playerFrame.weapon.reloading,
                                  .magazine = playerFrame.weapon.magazine,
                                  .reserve = playerFrame.weapon.reserve,
                                  .targetHealth = targetHealth});
                renderer->setCamera(camera);
            }
            if (titleElapsed >= 0.25) {
                const auto stats = timing.statistics();
                std::ostringstream title;
                title << std::fixed << std::setprecision(1)
                      << (renderer ? "FPS Engine - Vulkan scene | frame="
                                   : "FPS Engine - SDL3 shell | frame=")
                      << frame.realSeconds * 1000 << "ms avg=" << stats.averageSeconds * 1000
                      << "ms fps=" << (stats.averageSeconds > 0 ? 1 / stats.averageSeconds : 0)
                      << " | move=" << window.input().moveX() << ',' << window.input().moveY()
                      << " fire=" << window.input().action(InputAction::Fire).held
                      << " look=" << lookX << ',' << lookY
                      << " capture=" << (window.mouseCaptured() ? "on" : "off")
                      << " presented=" << (renderer ? renderer->statistics().presentedFrames : 0)
                      << " draws=" << (renderer ? renderer->statistics().drawCalls : 0)
                      << " camera=" << camera.position.x << ',' << camera.position.z
                      << " feet=" << playerFrame.state.feet.x << ',' << playerFrame.state.feet.y
                      << ',' << playerFrame.state.feet.z
                      << " grounded=" << playerFrame.state.grounded
                      << " vy=" << playerFrame.state.velocity.y << " ticks=" << playerFrame.ticks
                      << " | ammo=" << playerFrame.weapon.magazine << '/'
                      << playerFrame.weapon.reserve
                      << " reloading=" << playerFrame.weapon.reloading;
                for (const auto &target : playerFrame.targets) {
                    title << " t" << target.id << '='
                          << (target.alive ? static_cast<int>(target.health) : 0);
                }
                title << " kills=" << lastKills
                      << " | LMB fire, R reload, Space jump, F reset, Tab capture, Esc release";
                window.setTitle(title.str());
                titleElapsed = 0;
                lookX = 0;
                lookY = 0;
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
    }
    log.info("subsystem=platform event=shutdown");
    log.info("subsystem=core event=shutdown");
    log.info("subsystem=application event=shutdown status=success");
    log.flush();
}

} // namespace fps::core
