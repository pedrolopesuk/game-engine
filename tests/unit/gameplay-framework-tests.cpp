#include "engine/core/timing.hpp"
#include "engine/gameplay/gameplay-framework.hpp"
#include "engine/gameplay/match-flow.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float left, float right, float epsilon = .0001f) {
    return std::abs(left - right) <= epsilon;
}

void exerciseMode(fps::resources::ResourceManager &resources, fps::scene::Scene scene,
                  const std::filesystem::path &modePath, fps::scene::CameraMode expectedCamera) {
    using namespace fps;
    const auto asset = gameplay::loadGameMode(resources, modePath);
    gameplay::GameMode mode(asset);
    gameplay::PlayerController controller;
    const auto spawned = mode.spawnDefaultPawn(scene, resources, controller);
    require(spawned.entity != 0 && controller.pawn() == spawned.entity,
            "GameMode should spawn and possess its default pawn");
    require(near(spawned.position.x, 0) && near(spawned.position.y, 0) &&
                near(spawned.position.z, 3) && scene.find(spawned.entity),
            "GameMode should instantiate at the authored PlayerStart and retain the runtime actor");
    const auto camera = std::find_if(
        spawned.composition.components.begin(), spawned.composition.components.end(),
        [](const auto &part) { return std::holds_alternative<scene::CameraComponent>(part); });
    const auto movement = std::find_if(
        spawned.composition.components.begin(), spawned.composition.components.end(),
        [](const auto &part) { return std::holds_alternative<scene::MovementComponent>(part); });
    require(camera != spawned.composition.components.end() &&
                std::get<scene::CameraComponent>(*camera).mode == expectedCamera,
            "mode-specific camera component should resolve from the pawn Blueprint");
    require(movement != spawned.composition.components.end(),
            "default pawn should resolve its movement component");

    const auto tuning = gameplay::loadMovementTuning(
        resources, std::get<scene::MovementComponent>(*movement).tuningResource);
    gameplay::CharacterMovement movementComponent(tuning);
    physics::CharacterSettings physicsSettings;
    physicsSettings.spawn = spawned.position;
    physicsSettings.gravity = tuning.gravity;
    physicsSettings.jumpSpeed = tuning.jumpSpeed;
    physicsSettings.stepHeight = tuning.stepHeight;
    physicsSettings.maxSlopeDegrees = tuning.maxSlopeDegrees;
    physics::World physicsWorld(scene.worldEntities(), physicsSettings);
    const auto initial = physicsWorld.state().feet;
    for (int tick = 0; tick < 60; ++tick) {
        const auto command = movementComponent.command(
            0, 1, 0, false, false, physicsWorld.state().grounded, scene::MovementMode::Walk, 0,
            static_cast<float>(core::simulationStepSeconds));
        physicsWorld.step({command.horizontalVelocity, command.jump, command.gravityScale,
                           command.verticalInput, command.overrideVerticalVelocity});
    }
    require(physicsWorld.state().feet.z < initial.z - 1,
            "both genre presets should produce real collision-world movement");
    controller.unpossess();
    require(controller.pawn() == 0, "Unpossess should clear the controller's stable pawn id");
}

} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("expected the sandbox asset root");
        const std::filesystem::path assets(argv[1]);
        fps::resources::ResourceManager resources(assets);

        const auto mode = fps::scene::parseGameMode(
            "fps-game-mode 1\nname \"Example\"\ndefault-pawn \"gameobjects/fps-character.fpsobj\"\n"
            "default-controller player\nhud-widget \"ui/hud.fpsui\"\ncamera-mode first-person\n"
            "respawn-enabled 1\nrespawn-delay 2\nmaximum-respawns -1\n");
        require(fps::scene::parseGameMode(fps::scene::serializeGameMode(mode)) == mode,
                "game-mode format should round-trip");
        require(fps::gameplay::GameMode(mode).canRespawn(100),
                "negative maximum respawns should mean unlimited");
        bool rejectedMode = false;
        try {
            (void)fps::scene::parseGameMode("fps-game-mode 9\n");
        } catch (const std::exception &) {
            rejectedMode = true;
        }
        require(rejectedMode, "unknown game-mode versions should fail");

        const auto tuning = fps::scene::MovementTuningAsset{};
        require(fps::scene::parseMovementTuning(fps::scene::serializeMovementTuning(tuning)) ==
                    tuning,
                "movement tuning format should round-trip");
        bool rejectedMovement = false;
        try {
            (void)fps::scene::parseMovementTuning("fps-movement 1\nwalk-speed nan\n");
        } catch (const std::exception &) {
            rejectedMovement = true;
        }
        require(rejectedMovement, "non-finite movement values should fail validation");

        const auto fpsTuning =
            fps::gameplay::loadMovementTuning(resources, "movement/fps-standard.fpsmove");
        fps::gameplay::CharacterMovement movementComponent(fpsTuning);
        const auto actual = movementComponent.command(
            .6f, .8f, 0, false, false, true, fps::scene::MovementMode::Walk, .4f, 1.f / 60.f);
        const float oldLength = std::max(1.f, std::sqrt(.6f * .6f + .8f * .8f));
        require(near(actual.horizontalVelocity.x,
                     (.6f * std::cos(.4f) - .8f * std::sin(.4f)) * 4 / oldLength) &&
                    near(actual.horizontalVelocity.z,
                         (-.6f * std::sin(.4f) - .8f * std::cos(.4f)) * 4 / oldLength),
                "new movement policy should preserve the legacy FPS planar velocity");
        const auto flying = movementComponent.command(0, 1, 1, false, false, false,
                                                      fps::scene::MovementMode::Fly, 0, 1.f / 60.f);
        const auto swimming = movementComponent.command(
            0, 1, -1, false, false, false, fps::scene::MovementMode::Swim, 0, 1.f / 60.f);
        require(flying.gravityScale == 0 && flying.overrideVerticalVelocity &&
                    near(flying.verticalInput, fpsTuning.flySpeed) && swimming.gravityScale > 0 &&
                    swimming.overrideVerticalVelocity &&
                    near(swimming.verticalInput, -fpsTuning.swimSpeed),
                "Fly and Swim modes should produce their configured vertical movement policies");

        auto level = fps::scene::Scene::defaultArena();
        const auto start = level.create("PlayerStart", {{0, 0, 3}, {1, 1, 1}}, false, {1, 1, 1, 1},
                                        1, 0, fps::scene::disabledCollider());
        level.find(start)->playerStart = true;
        fps::physics::CharacterSettings trajectorySettings;
        trajectorySettings.spawn = {0, 0, 3};
        trajectorySettings.gravity = fpsTuning.gravity;
        trajectorySettings.jumpSpeed = fpsTuning.jumpSpeed;
        trajectorySettings.stepHeight = fpsTuning.stepHeight;
        trajectorySettings.maxSlopeDegrees = fpsTuning.maxSlopeDegrees;
        fps::physics::World legacyTrajectory(level.worldEntities(), trajectorySettings);
        fps::physics::World componentTrajectory(level.worldEntities(), trajectorySettings);
        fps::gameplay::CharacterMovement trajectoryMovement(fpsTuning);
        for (int tick = 0; tick < 120; ++tick) {
            const float right = tick < 60 ? 0.f : 1.f;
            const float forward = tick < 60 ? 1.f : .25f;
            const float yaw = .35f;
            const bool jump = tick == 24;
            const float inputLength = std::max(1.f, std::sqrt(right * right + forward * forward));
            const float speed = tick >= 80 ? fpsTuning.sprintSpeed : fpsTuning.walkSpeed;
            legacyTrajectory.step(
                {(right * std::cos(yaw) - forward * std::sin(yaw)) * speed / inputLength, 0,
                 (-right * std::sin(yaw) - forward * std::cos(yaw)) * speed / inputLength},
                jump);
            const auto command = trajectoryMovement.command(
                right, forward, 0, tick >= 80, jump, componentTrajectory.state().grounded,
                fps::scene::MovementMode::Walk, yaw,
                static_cast<float>(fps::core::simulationStepSeconds));
            componentTrajectory.step({command.horizontalVelocity, command.jump,
                                      command.gravityScale, command.verticalInput,
                                      command.overrideVerticalVelocity});
            const auto oldState = legacyTrajectory.state();
            const auto newState = componentTrajectory.state();
            require(
                near(oldState.feet.x, newState.feet.x, .00001f) &&
                    near(oldState.feet.y, newState.feet.y, .00001f) &&
                    near(oldState.feet.z, newState.feet.z, .00001f) &&
                    oldState.grounded == newState.grounded,
                "data-driven movement must reproduce legacy FPS trajectories at each fixed tick");
        }
        exerciseMode(resources, level, "game-modes/fps.fpsgamemode",
                     fps::scene::CameraMode::FirstPerson);
        exerciseMode(resources, level, "game-modes/third-person.fpsgamemode",
                     fps::scene::CameraMode::ThirdPerson);

        const auto scenePath =
            std::filesystem::temp_directory_path() /
            ("fps-gameplay-framework-" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".fps");
        level.world().gameModeOverride = "game-modes/third-person.fpsgamemode";
        level.save(scenePath);
        const auto loadedLevel = fps::scene::Scene::load(scenePath);
        std::error_code ignored;
        std::filesystem::remove(scenePath, ignored);
        require(loadedLevel.sameContent(level) && loadedLevel.find(start)->playerStart &&
                    loadedLevel.world().gameModeOverride == "game-modes/third-person.fpsgamemode",
                "scene v20 should round-trip PlayerStart actors and per-level GameMode overrides");

        const auto migratedSettings =
            fps::scene::parseProjectSettings("fps-project-settings 1\ndebris-budget 128\n");
        require(migratedSettings.debrisBudget == 128 && migratedSettings.defaultGameMode.empty(),
                "project-settings v1 should migrate with no default Game Mode");

        auto respawnAsset = fps::gameplay::loadGameMode(resources, "game-modes/fps.fpsgamemode");
        respawnAsset.respawnEnabled = true;
        respawnAsset.maximumRespawns = 1;
        fps::gameplay::GameMode respawnMode(respawnAsset);
        auto respawnWorld = level;
        fps::gameplay::PlayerController controller;
        const auto firstPawn =
            respawnMode.spawnDefaultPawn(respawnWorld, resources, controller).entity;
        require(!respawnMode.respawn(respawnWorld, resources, controller, firstPawn, 0, 2.99),
                "respawn requests before the authored delay should be rejected");
        const auto nextPawn =
            respawnMode.respawn(respawnWorld, resources, controller, firstPawn, 0, 3);
        require(nextPawn && !respawnWorld.find(firstPawn) &&
                    controller.pawn() == nextPawn->entity && respawnMode.canRespawn(0) &&
                    !respawnMode.canRespawn(1),
                "respawn should replace the defeated pawn and enforce its configured limit");

        auto scriptContext = std::make_shared<fps::gameplay::GameplayScriptContext>();
        auto scriptWorld = respawnWorld;
        scriptContext->world = &scriptWorld;
        scriptContext->resources = &resources;
        scriptContext->controller = &controller;
        fps::gameplay::GameState state;
        scriptContext->state = &state;
        fps::scene::CameraMode scriptCamera = fps::scene::CameraMode::FirstPerson;
        scriptContext->cameraMode = &scriptCamera;
        scriptContext->respawn = [] { return true; };
        auto bindings = fps::gameplay::makeGameplayBindings(scriptContext);
        const auto invoke = [&](const char *name, std::vector<fps::script::Value> args = {}) {
            const auto *function = bindings.implementation(name);
            require(function != nullptr, "required generic gameplay script node is registered");
            return (*function)(args);
        };
        require(std::get<std::uint64_t>(invoke("GetPlayerPawn").front()) == controller.pawn() &&
                    std::get<std::uint64_t>(invoke("GetPlayerController").front()) == 1,
                "player pawn/controller query nodes should return stable runtime identities");
        require(std::get<bool>(invoke("SetScore", {std::int64_t{12}}).front()) &&
                    std::get<std::int64_t>(invoke("GetScore").front()) == 12,
                "score script nodes should read and write the possessed PlayerState");
        require(std::get<bool>(invoke("SetCameraMode", {std::int64_t{2}}).front()) &&
                    scriptCamera == fps::scene::CameraMode::TopDown,
                "Set Camera Mode should apply a supported camera mode");
        require(std::get<bool>(invoke("SetViewTarget", {controller.pawn()}).front()) &&
                    scriptContext->viewTarget == controller.pawn(),
                "Set View Target should validate and retain a world entity id");
        require(std::get<bool>(invoke("Respawn").front()),
                "Respawn should dispatch through the current game-mode host");
        const auto possessed = controller.pawn();
        require(std::get<bool>(invoke("Unpossess").front()) && controller.pawn() == 0 &&
                    std::get<bool>(invoke("Possess", {possessed}).front()) &&
                    controller.pawn() == possessed,
                "Possess and Unpossess script nodes should mutate the active Controller");
        const auto spawnedByScript =
            invoke("SpawnActor",
                   {std::string("gameobjects/fps-character.fpsobj"), fps::core::Vec3{2, 0, 2}});
        const auto scriptActor = std::get<std::uint64_t>(spawnedByScript.front());
        require(scriptActor != 0 && scriptWorld.find(scriptActor),
                "Spawn Actor should resolve a Blueprint and mutate the runtime world");

        // Typed blackboard script nodes cover every key kind (issue #78).
        fps::ai::BlackboardAsset boardAsset;
        boardAsset.name = "ScriptBoard";
        boardAsset.entries = {{"Flag", fps::ai::BlackboardKeyType::Bool},
                              {"Count", fps::ai::BlackboardKeyType::Int},
                              {"Speed", fps::ai::BlackboardKeyType::Float},
                              {"Location", fps::ai::BlackboardKeyType::Vector},
                              {"Target", fps::ai::BlackboardKeyType::Entity},
                              {"Label", fps::ai::BlackboardKeyType::Name}};
        fps::ai::Blackboard scriptBoard(boardAsset);
        scriptContext->aiBlackboard = &scriptBoard;
        require(std::get<bool>(invoke("SetBlackboardBool", {std::string("Flag"), true}).front()) &&
                    std::get<bool>(invoke("GetBlackboardBool", {std::string("Flag")}).front()),
                "bool blackboard nodes should round-trip");
        require(std::get<bool>(
                    invoke("SetBlackboardInt", {std::string("Count"), std::int64_t{7}}).front()) &&
                    std::get<std::int64_t>(
                        invoke("GetBlackboardInt", {std::string("Count")}).front()) == 7,
                "int blackboard nodes should round-trip");
        require(std::get<bool>(invoke("SetBlackboardFloat", {std::string("Speed"), 2.5}).front()) &&
                    std::get<double>(invoke("GetBlackboardFloat", {std::string("Speed")}).front()) >
                        2.49,
                "float blackboard nodes should round-trip");
        const fps::core::Vec3 location{1, 2, 3};
        require(std::get<bool>(
                    invoke("SetBlackboardVector", {std::string("Location"), location}).front()) &&
                    std::get<fps::core::Vec3>(
                        invoke("GetBlackboardVector", {std::string("Location")}).front())
                            .x == 1,
                "vector blackboard nodes should round-trip");
        require(
            std::get<bool>(invoke("SetBlackboardEntity", {std::string("Target"), std::uint64_t{42}})
                               .front()) &&
                std::get<std::uint64_t>(
                    invoke("GetBlackboardEntity", {std::string("Target")}).front()) == 42,
            "entity blackboard nodes should round-trip");
        require(std::get<bool>(
                    invoke("SetBlackboardName", {std::string("Label"), std::string("Patrol")})
                        .front()) &&
                    std::get<std::string>(
                        invoke("GetBlackboardName", {std::string("Label")}).front()) == "Patrol",
                "name blackboard nodes should round-trip");

        fps::gameplay::CameraManager cameraManager;
        fps::scene::CameraComponent cameraSettings;
        for (const auto cameraMode :
             {fps::scene::CameraMode::FirstPerson, fps::scene::CameraMode::ThirdPerson,
              fps::scene::CameraMode::TopDown, fps::scene::CameraMode::Orbit}) {
            cameraSettings.mode = cameraMode;
            const auto camera =
                cameraManager.update({0, 0, 0}, .2f, -.1f, cameraSettings, nullptr, 1.f / 60.f);
            require(std::isfinite(camera.position.x) && std::isfinite(camera.position.y) &&
                        std::isfinite(camera.position.z) && std::isfinite(camera.verticalFov),
                    "every shared camera mode should produce a valid view camera");
        }

        const auto pawn =
            fps::scene::loadGameObjectBlueprint(resources, "gameobjects/fps-character.fpsobj");
        require(pawn.components.size() == 4,
                "Pawn Blueprint should provide Character, Camera and Movement components");
        // Ship templates (ADR 0065): data-only modes that load, validate and run a match.
        struct Template {
            const char *path;
            std::size_t teams;
            fps::scene::MatchWinCondition win;
            int rounds;
        };
        for (const auto &shipped : {Template{"game-modes/deathmatch.fpsgamemode", 0,
                                             fps::scene::MatchWinCondition::MostScore, 1},
                                    Template{"game-modes/team-deathmatch.fpsgamemode", 2,
                                             fps::scene::MatchWinCondition::MostScore, 1},
                                    Template{"game-modes/elimination.fpsgamemode", 2,
                                             fps::scene::MatchWinCondition::LastTeamStanding, 5}}) {
            const auto asset = fps::gameplay::loadGameMode(resources, shipped.path);
            require(asset.teams.size() == shipped.teams && asset.winCondition == shipped.win &&
                        asset.roundCount == shipped.rounds && fps::scene::validate(asset).empty(),
                    "every shipped game-mode template should load with its authored rules");
            const fps::gameplay::GameMode templateMode(asset);
            fps::gameplay::GameState templateState;
            templateMode.initializeState(templateState);
            for (std::uint64_t player = 1; player <= 4; ++player)
                (void)templateMode.addPlayer(templateState, player);
            fps::gameplay::MatchFlow templateFlow(templateMode);
            templateFlow.start(templateState);
            require(templateState.phase == fps::gameplay::MatchPhase::Warmup ||
                        templateState.phase == fps::gameplay::MatchPhase::InProgress,
                    "a shipped template should enter its match flow");
        }

        std::cout << "gameplay framework assets, possession, PlayerStart spawning and both "
                     "movement modes passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "gameplay framework test failed: " << error.what() << '\n';
        return 1;
    }
}
