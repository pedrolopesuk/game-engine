#include "engine/gameplay/gameplay-framework.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace fps::gameplay {
namespace {

float length(core::Vec3 value) {
    return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
}

core::Vec3 moveToward(core::Vec3 current, core::Vec3 target, float maximumDelta) {
    const core::Vec3 difference{target.x - current.x, target.y - current.y, target.z - current.z};
    const float distance = length(difference);
    if (distance <= maximumDelta || distance == 0)
        return target;
    const float scale = maximumDelta / distance;
    return {current.x + difference.x * scale, current.y + difference.y * scale,
            current.z + difference.z * scale};
}

std::string safeEntityName(std::string name) {
    for (auto &character : name)
        if (std::isspace(static_cast<unsigned char>(character)))
            character = '_';
    if (name.empty())
        return "DefaultPawn";
    if (name.size() > 64)
        name.resize(64);
    return name;
}

} // namespace

CharacterMovement::CharacterMovement(scene::MovementTuningAsset tuning)
    : settings(std::move(tuning)) {
    const auto errors = scene::validate(settings);
    if (!errors.empty())
        throw std::invalid_argument("invalid character movement tuning: " + errors.front());
}

MovementCommand CharacterMovement::command(float right, float forward, float vertical, bool sprint,
                                           bool jump, bool grounded, scene::MovementMode mode,
                                           float yaw, float deltaSeconds) {
    if (!std::isfinite(right) || !std::isfinite(forward) || !std::isfinite(vertical) ||
        !std::isfinite(yaw) || !std::isfinite(deltaSeconds) || deltaSeconds < 0)
        throw std::invalid_argument("character movement input and time must be finite");
    const float inputLength = std::max(1.f, std::sqrt(right * right + forward * forward));
    right /= inputLength;
    forward /= inputLength;
    const float baseSpeed = mode == scene::MovementMode::Fly    ? settings.flySpeed
                            : mode == scene::MovementMode::Swim ? settings.swimSpeed
                            : sprint                            ? settings.sprintSpeed
                                                                : settings.walkSpeed;
    const core::Vec3 desired{(right * std::cos(yaw) - forward * std::sin(yaw)) * baseSpeed, 0,
                             (-right * std::sin(yaw) - forward * std::cos(yaw)) * baseSpeed};
    const bool airborne = !grounded || mode == scene::MovementMode::Fall;
    const float control = airborne ? settings.airControl : 1.f;
    const float acceleration =
        length(desired) > length(planarVelocity) ||
                (desired.x * planarVelocity.x + desired.z * planarVelocity.z) < 0
            ? settings.acceleration
            : settings.deceleration;
    if (acceleration <= 0)
        planarVelocity = desired;
    else
        planarVelocity = moveToward(planarVelocity, desired,
                                    acceleration * control * static_cast<float>(deltaSeconds));

    MovementCommand result;
    result.horizontalVelocity = planarVelocity;
    result.jump = jump && mode == scene::MovementMode::Walk && grounded;
    if (mode == scene::MovementMode::Fly) {
        result.gravityScale = 0;
        result.verticalInput = std::clamp(vertical, -1.f, 1.f) * settings.flySpeed;
        result.overrideVerticalVelocity = true;
    } else if (mode == scene::MovementMode::Swim) {
        result.gravityScale = .2f;
        if (vertical != 0) {
            result.verticalInput = std::clamp(vertical, -1.f, 1.f) * settings.swimSpeed;
            result.overrideVerticalVelocity = true;
        }
    }
    if (deltaSeconds == 0)
        result.jump = false;
    return result;
}

bool Controller::possess(std::uint64_t pawnId) noexcept {
    if (pawnId == 0)
        return false;
    possessedPawn = pawnId;
    return true;
}

GameMode::GameMode(scene::GameModeAsset asset) : definition(std::move(asset)) {
    const auto errors = scene::validate(definition);
    if (!errors.empty())
        throw std::invalid_argument("invalid game mode: " + errors.front());
}

void GameMode::initializeState(GameState &state) const {
    state.teamScores.assign(definition.teams.size(), 0);
    state.teamRoundWins.assign(definition.teams.size(), 0);
    state.waveRemaining.assign(std::max<std::size_t>(1, definition.teams.size()), 0);
}

std::optional<std::uint64_t> selectPlayerStart(const scene::Scene &world, int team) {
    std::optional<std::uint64_t> fitting;
    std::optional<std::uint64_t> any;
    for (const auto &entity : world.entities()) {
        if (!entity.playerStart)
            continue;
        if (!any || entity.id < *any)
            any = entity.id;
        const bool fits =
            team < 0 || entity.playerStartTeam == -1 || entity.playerStartTeam == team;
        if (fits && (!fitting || entity.id < *fitting))
            fitting = entity.id;
    }
    return fitting ? fitting : any;
}

std::optional<int> GameMode::addPlayer(GameState &state, std::uint64_t playerId) const {
    if (playerId == 0)
        throw std::invalid_argument("player identity must be nonzero");
    if (const auto existing =
            std::find_if(state.players.begin(), state.players.end(),
                         [&](const PlayerState &player) { return player.playerId == playerId; });
        existing != state.players.end())
        return existing->team;
    if (definition.teams.empty()) {
        state.players.push_back({playerId, 0, 0, 0, 0, 0});
        return 0;
    }
    if (state.teamScores.size() != definition.teams.size())
        throw std::logic_error("game state must be initialized before players join");
    std::optional<int> chosen;
    int chosenCount = 0;
    for (std::size_t index = 0; index < definition.teams.size(); ++index) {
        const auto &team = definition.teams[index];
        const int count = static_cast<int>(std::count_if(
            state.players.begin(), state.players.end(),
            [&](const PlayerState &player) { return player.team == static_cast<int>(index); }));
        if (team.maxPlayers != 0 && count >= team.maxPlayers)
            continue;
        if (!chosen || count < chosenCount) {
            chosen = static_cast<int>(index);
            chosenCount = count;
        }
    }
    if (chosen)
        state.players.push_back({playerId, 0, *chosen, 0, 0, 0});
    return chosen;
}

bool GameMode::allowsDamage(int attackerTeam, int victimTeam) const noexcept {
    if (definition.teams.empty())
        return true;
    const int count = static_cast<int>(definition.teams.size());
    if (attackerTeam < 0 || victimTeam < 0 || attackerTeam >= count || victimTeam >= count)
        return false;
    if (attackerTeam != victimTeam)
        return true;
    return definition.teams[static_cast<std::size_t>(attackerTeam)].friendlyFire;
}

bool GameMode::recordKill(GameState &state, std::uint64_t killer, std::uint64_t victim,
                          std::span<const std::uint64_t> assists) const {
    if (victim == 0)
        return false;
    const auto victimTeam = addPlayer(state, victim);
    if (!victimTeam)
        return false;
    const auto killerTeam = killer == 0 ? std::nullopt : addPlayer(state, killer);
    if (killer != 0 && !killerTeam)
        return false;
    if (killer != 0 && killer != victim && !definition.teams.empty() &&
        *killerTeam == *victimTeam && !allowsDamage(*killerTeam, *victimTeam))
        return false;
    const auto find = [&](std::uint64_t id) {
        return std::find_if(state.players.begin(), state.players.end(),
                            [&](const PlayerState &player) { return player.playerId == id; });
    };
    if (!find(victim)->alive)
        return false;
    find(victim)->deaths += 1;
    find(victim)->alive = false;
    if (killer == 0 || killer == victim)
        return true;
    find(killer)->kills += 1;
    find(killer)->score += definition.killScore;
    if (*killerTeam >= 0 && static_cast<std::size_t>(*killerTeam) < state.teamScores.size())
        state.teamScores[static_cast<std::size_t>(*killerTeam)] += definition.killScore;
    for (std::size_t index = 0; index < assists.size(); ++index) {
        const auto assist = assists[index];
        if (assist == 0 || assist == killer || assist == victim ||
            std::find(assists.begin(), assists.begin() + static_cast<std::ptrdiff_t>(index),
                      assist) != assists.begin() + static_cast<std::ptrdiff_t>(index))
            continue;
        if (addPlayer(state, assist))
            find(assist)->assists += 1;
    }
    return true;
}

SpawnedPawn GameMode::spawnDefaultPawn(scene::Scene &world, resources::ResourceManager &resources,
                                       Controller &controller, int team) const {
    if (controller.pawn() != 0)
        throw std::logic_error("controller must unpossess before spawning another pawn");
    if (controller.controllerClass() != definition.defaultController)
        throw std::invalid_argument("controller class does not match the game mode default");

    core::Vec3 position{0, 0, 3};
    core::Vec3 rotation{};
    if (const auto marker = selectPlayerStart(world, team)) {
        const auto transform = world.worldTransform(*marker);
        position = transform.position;
        rotation = transform.rotation;
    }

    auto candidate = world;
    scene::Transform transform;
    transform.position = position;
    transform.rotation = rotation;
    const auto id = candidate.create(safeEntityName(definition.name) + "_Pawn", transform, false,
                                     {1, 1, 1, 1}, 1, 0, scene::disabledCollider());
    candidate.setGameObjectInstance(id, definition.defaultPawn);
    auto resolved = scene::resolveGameObjectInstance(resources, *candidate.find(id));
    Pawn pawn;
    pawn.entity = id;
    bool hasCharacter = false, hasCamera = false, hasMovement = false;
    for (const auto &component : resolved.composition.components) {
        if (const auto *character = std::get_if<scene::CharacterComponent>(&component)) {
            pawn.character = *character;
            hasCharacter = true;
        } else if (const auto *camera = std::get_if<scene::CameraComponent>(&component)) {
            pawn.camera = *camera;
            hasCamera = true;
        } else if (const auto *movement = std::get_if<scene::MovementComponent>(&component)) {
            pawn.movement = *movement;
            hasMovement = true;
        }
    }
    if (!hasCharacter || !hasCamera || !hasMovement)
        throw std::runtime_error(
            "default Pawn Blueprint requires Character, Camera and Movement components");
    if (!controller.possess(id))
        throw std::runtime_error("controller rejected a zero pawn identity");
    world = std::move(candidate);
    return {id, position, rotation, std::move(resolved.composition)};
}

bool GameMode::canRespawn(int respawnsUsed) const noexcept {
    return definition.respawnEnabled && respawnsUsed >= 0 &&
           (definition.maximumRespawns < 0 || respawnsUsed < definition.maximumRespawns);
}

std::optional<SpawnedPawn> GameMode::respawn(scene::Scene &world,
                                             resources::ResourceManager &resources,
                                             Controller &controller, std::uint64_t defeatedPawn,
                                             int respawnsUsed, double secondsSinceDefeat,
                                             int team) const {
    const double requiredDelay =
        definition.respawnMode == scene::RespawnMode::Wave ? 0 : definition.respawnDelay;
    if (!canRespawn(respawnsUsed) || !std::isfinite(secondsSinceDefeat) ||
        secondsSinceDefeat < requiredDelay || defeatedPawn == 0 ||
        controller.pawn() != defeatedPawn || !world.find(defeatedPawn))
        return std::nullopt;
    auto candidate = world;
    if (!candidate.destroy(defeatedPawn))
        return std::nullopt;
    PlayerController player;
    AIController ai;
    Controller &temporary = definition.defaultController == scene::ControllerClass::Player
                                ? static_cast<Controller &>(player)
                                : static_cast<Controller &>(ai);
    const auto spawned = spawnDefaultPawn(candidate, resources, temporary, team);
    // `spawnDefaultPawn` has already validated and resolved every authored dependency. The only
    // controller mutation below is an unconditional bind to its fresh, nonzero scene identity.
    world = std::move(candidate);
    controller.unpossess();
    if (!controller.possess(spawned.entity))
        throw std::logic_error("controller rejected a validated respawn pawn");
    return spawned;
}

core::Camera CameraManager::update(core::Vec3 target, float yaw, float pitch,
                                   const scene::CameraComponent &settings,
                                   const physics::World *world, double deltaSeconds) {
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0)
        throw std::invalid_argument("camera delta time must be finite and non-negative");
    constexpr float pi = 3.14159265358979323846f;
    core::Camera camera;
    camera.yaw = yaw;
    camera.pitch = pitch;
    camera.verticalFov = settings.fieldOfView * pi / 180.f;
    const core::Vec3 focus{target.x, target.y + settings.targetHeight, target.z};
    const float cosinePitch = std::cos(pitch);
    const core::Vec3 forward{-std::sin(yaw) * cosinePitch, std::sin(pitch),
                             -std::cos(yaw) * cosinePitch};
    switch (settings.mode) {
    case scene::CameraMode::FirstPerson:
        camera.position = target;
        break;
    case scene::CameraMode::ThirdPerson: {
        camera.position = {focus.x - forward.x * settings.springArmLength,
                           focus.y - forward.y * settings.springArmLength,
                           focus.z - forward.z * settings.springArmLength};
        if (world && settings.springArmLength > 0) {
            const core::Vec3 arm{-forward.x, -forward.y, -forward.z};
            if (const auto hit = world->sweepSphere(focus, .2f, arm, settings.springArmLength)) {
                const float distance = std::max(0.f, hit->distance - .12f);
                camera.position = {focus.x + arm.x * distance, focus.y + arm.y * distance,
                                   focus.z + arm.z * distance};
            }
        }
        break;
    }
    case scene::CameraMode::TopDown:
        camera.position = {target.x, target.y + settings.topDownHeight, target.z};
        camera.pitch = -pi * .5f + .001f;
        break;
    case scene::CameraMode::Orbit:
        orbitAngle += settings.orbitSpeed * static_cast<float>(deltaSeconds);
        camera.yaw = orbitAngle;
        camera.pitch = pitch;
        camera.position = {focus.x + std::sin(orbitAngle) * settings.springArmLength, focus.y + .5f,
                           focus.z + std::cos(orbitAngle) * settings.springArmLength};
        break;
    }
    return camera;
}

scene::GameModeAsset loadGameMode(resources::ResourceManager &resources,
                                  const std::filesystem::path &relativePath) {
    const auto source = resources.loadText(resources::ResourceKind::GameMode, relativePath);
    if (!source)
        throw std::runtime_error("game mode resource '" + source.info.id.value +
                                 "': " + source.info.diagnostic.describe());
    try {
        auto asset = scene::parseGameMode(source.data->contents);
        const auto modeId = resources.identify(resources::ResourceKind::GameMode, relativePath);
        resources.registerDependency(
            modeId, resources.identify(resources::ResourceKind::GameObject, asset.defaultPawn));
        if (!asset.hudWidget.empty())
            resources.registerDependency(
                modeId, resources.identify(resources::ResourceKind::Widget, asset.hudWidget));
        return asset;
    } catch (const std::exception &error) {
        resources.reportFailure(source.info.id, "validate game mode", error.what(),
                                "Repair the .fpsgamemode asset, then reload it.");
        throw;
    }
}

scene::MovementTuningAsset loadMovementTuning(resources::ResourceManager &resources,
                                              const std::filesystem::path &relativePath) {
    const auto source = resources.loadText(resources::ResourceKind::MovementTuning, relativePath);
    if (!source)
        throw std::runtime_error("movement tuning resource '" + source.info.id.value +
                                 "': " + source.info.diagnostic.describe());
    try {
        return scene::parseMovementTuning(source.data->contents);
    } catch (const std::exception &error) {
        resources.reportFailure(source.info.id, "validate movement tuning", error.what(),
                                "Repair the .fpsmove asset, then reload it.");
        throw;
    }
}

bool AIController::startBehaviorTree(const ai::BehaviorTreeAsset &tree,
                                     const ai::BlackboardAsset &blackboard,
                                     ai::BehaviorTreeContext context) {
    try {
        blackboard_ = std::make_unique<ai::Blackboard>(blackboard);
        runner_ = std::make_unique<ai::BehaviorTreeRunner>(tree, *blackboard_, std::move(context));
        emptyDebug_ = {};
        return true;
    } catch (const std::exception &) {
        blackboard_.reset();
        runner_.reset();
        return false;
    }
}

ai::TaskStatus AIController::tickAi(float deltaSeconds) {
    if (!runner_)
        return ai::TaskStatus::Failure;
    return runner_->tick(deltaSeconds);
}

void AIController::resetAi() noexcept {
    if (runner_)
        runner_->reset();
}

const ai::BehaviorTreeDebugState &AIController::aiDebug() const noexcept {
    return runner_ ? runner_->debug() : emptyDebug_;
}

script::Bindings makeGameplayBindings(const std::shared_ptr<GameplayScriptContext> &context) {
    if (!context)
        throw std::invalid_argument("gameplay script bindings require a context");
    using script::Type;
    script::Bindings bindings;
    const auto add = [&](const char *name, std::vector<Type> inputs, std::vector<Type> outputs,
                         script::NativeFunction implementation) {
        bindings.addFunction(name, {name, std::move(inputs), std::move(outputs)},
                             std::move(implementation));
    };
    const auto boolValue = [](bool value) { return std::vector<script::Value>{value}; };
    add("Possess", {Type::EntityId}, {Type::Boolean}, [context, boolValue](const auto &args) {
        const auto id = std::get<std::uint64_t>(args[0]);
        return boolValue(context->controller && context->world && context->world->find(id) &&
                         context->controller->possess(id));
    });
    add("Unpossess", {}, {Type::Boolean}, [context, boolValue](const auto &) {
        if (!context->controller || context->controller->pawn() == 0)
            return boolValue(false);
        context->controller->unpossess();
        return boolValue(true);
    });
    add("GetPlayerPawn", {}, {Type::EntityId}, [context](const auto &) {
        return std::vector<script::Value>{
            static_cast<std::uint64_t>(context->controller ? context->controller->pawn() : 0)};
    });
    add("GetPlayerController", {}, {Type::EntityId}, [context](const auto &) {
        return std::vector<script::Value>{static_cast<std::uint64_t>(
            context->controller ? context->controller->controllerId() : 0)};
    });
    add("SpawnActor", {Type::String, Type::Vec3}, {Type::EntityId}, [context](const auto &args) {
        if (!context->world || !context->resources)
            return std::vector<script::Value>{std::uint64_t{0}};
        auto candidate = *context->world;
        scene::Transform transform;
        transform.position = std::get<core::Vec3>(args[1]);
        const auto name = std::filesystem::path(std::get<std::string>(args[0])).stem().string();
        const auto id = candidate.create(name.empty() ? "SpawnedActor" : name, transform, false,
                                         {1, 1, 1, 1}, 1, 0, scene::disabledCollider());
        candidate.setGameObjectInstance(id, std::get<std::string>(args[0]));
        const auto resolved =
            scene::resolveGameObjectInstance(*context->resources, *candidate.find(id));
        *candidate.find(id) = resolved.entity;
        *context->world = std::move(candidate);
        if (context->worldChanged)
            context->worldChanged();
        if (context->actorSpawned)
            context->actorSpawned(id);
        return std::vector<script::Value>{id};
    });
    add("SetViewTarget", {Type::EntityId}, {Type::Boolean}, [context, boolValue](const auto &args) {
        const auto id = std::get<std::uint64_t>(args[0]);
        if (!context->world || !context->world->find(id))
            return boolValue(false);
        context->viewTarget = id;
        return boolValue(true);
    });
    add("SetCameraMode", {Type::Integer}, {Type::Boolean}, [context, boolValue](const auto &args) {
        const auto value = std::get<std::int64_t>(args[0]);
        if (!context->cameraMode || value < 0 ||
            value > static_cast<std::int64_t>(scene::CameraMode::Orbit))
            return boolValue(false);
        *context->cameraMode = static_cast<scene::CameraMode>(value);
        return boolValue(true);
    });
    add("Respawn", {}, {Type::Boolean}, [context, boolValue](const auto &) {
        return boolValue(context->respawn && context->respawn());
    });
    add("GetScore", {}, {Type::Integer}, [context](const auto &) {
        if (!context->state || !context->controller)
            return std::vector<script::Value>{std::int64_t{0}};
        const auto id = context->controller->controllerId();
        const auto found =
            std::find_if(context->state->players.begin(), context->state->players.end(),
                         [id](const auto &player) { return player.playerId == id; });
        return std::vector<script::Value>{
            static_cast<std::int64_t>(found == context->state->players.end() ? 0 : found->score)};
    });
    add("SetScore", {Type::Integer}, {Type::Boolean}, [context, boolValue](const auto &args) {
        if (!context->state || !context->controller)
            return boolValue(false);
        const auto id = context->controller->controllerId();
        auto found = std::find_if(context->state->players.begin(), context->state->players.end(),
                                  [id](const auto &player) { return player.playerId == id; });
        if (found == context->state->players.end()) {
            context->state->players.push_back({id, 0, 0});
            found = std::prev(context->state->players.end());
        }
        const auto score = std::get<std::int64_t>(args[0]);
        if (score < std::numeric_limits<int>::min() || score > std::numeric_limits<int>::max())
            return boolValue(false);
        found->score = static_cast<int>(score);
        return boolValue(true);
    });
    // AI (issue #78) script nodes: typed blackboard access for every key kind (bool, int, float,
    // vector, entity, name). Set nodes return whether the key existed and matched the value type.
    const auto key = [](const auto &args) { return std::get<std::string>(args[0]); };
    add("SetBlackboardBool", {Type::String, Type::Boolean}, {Type::Boolean},
        [context, boolValue, key](const auto &args) {
            return boolValue(context->aiBlackboard &&
                             context->aiBlackboard->setBool(key(args), std::get<bool>(args[1])));
        });
    add("SetBlackboardInt", {Type::String, Type::Integer}, {Type::Boolean},
        [context, boolValue, key](const auto &args) {
            return boolValue(
                context->aiBlackboard &&
                context->aiBlackboard->setInt(key(args), std::get<std::int64_t>(args[1])));
        });
    add("SetBlackboardFloat", {Type::String, Type::Float}, {Type::Boolean},
        [context, boolValue, key](const auto &args) {
            return boolValue(context->aiBlackboard &&
                             context->aiBlackboard->setFloat(
                                 key(args), static_cast<float>(std::get<double>(args[1]))));
        });
    add("SetBlackboardVector", {Type::String, Type::Vec3}, {Type::Boolean},
        [context, boolValue, key](const auto &args) {
            return boolValue(
                context->aiBlackboard &&
                context->aiBlackboard->setVector(key(args), std::get<core::Vec3>(args[1])));
        });
    add("SetBlackboardEntity", {Type::String, Type::EntityId}, {Type::Boolean},
        [context, boolValue, key](const auto &args) {
            return boolValue(
                context->aiBlackboard &&
                context->aiBlackboard->setEntity(key(args), std::get<std::uint64_t>(args[1])));
        });
    add("SetBlackboardName", {Type::String, Type::String}, {Type::Boolean},
        [context, boolValue, key](const auto &args) {
            return boolValue(
                context->aiBlackboard &&
                context->aiBlackboard->setName(key(args), std::get<std::string>(args[1])));
        });
    add("GetBlackboardBool", {Type::String}, {Type::Boolean}, [context, key](const auto &args) {
        return std::vector<script::Value>{
            context->aiBlackboard ? context->aiBlackboard->getBool(key(args)) : false};
    });
    add("GetBlackboardInt", {Type::String}, {Type::Integer}, [context, key](const auto &args) {
        return std::vector<script::Value>{
            context->aiBlackboard ? context->aiBlackboard->getInt(key(args)) : std::int64_t{0}};
    });
    add("GetBlackboardFloat", {Type::String}, {Type::Float}, [context, key](const auto &args) {
        return std::vector<script::Value>{
            context->aiBlackboard ? static_cast<double>(context->aiBlackboard->getFloat(key(args)))
                                  : 0.0};
    });
    add("GetBlackboardVector", {Type::String}, {Type::Vec3}, [context, key](const auto &args) {
        return std::vector<script::Value>{
            context->aiBlackboard ? context->aiBlackboard->getVector(key(args)) : core::Vec3{}};
    });
    add("GetBlackboardEntity", {Type::String}, {Type::EntityId}, [context, key](const auto &args) {
        return std::vector<script::Value>{
            context->aiBlackboard ? context->aiBlackboard->getEntity(key(args)) : std::uint64_t{0}};
    });
    add("GetBlackboardName", {Type::String}, {Type::String}, [context, key](const auto &args) {
        return std::vector<script::Value>{
            context->aiBlackboard ? context->aiBlackboard->getName(key(args)) : std::string{}};
    });
    add("RunBehaviorTree", {Type::String}, {Type::Boolean}, [context, boolValue](const auto &args) {
        return boolValue(context->runBehaviorTree &&
                         context->runBehaviorTree(std::get<std::string>(args[0])));
    });
    add("ReportNoise", {Type::Vec3, Type::Float}, {Type::Boolean},
        [context, boolValue](const auto &args) {
            if (!context->reportNoise)
                return boolValue(false);
            ai::NoiseEvent event;
            event.location = std::get<core::Vec3>(args[0]);
            event.loudness = static_cast<float>(std::get<double>(args[1]));
            context->reportNoise(event);
            return boolValue(true);
        });
    return bindings;
}

} // namespace fps::gameplay
