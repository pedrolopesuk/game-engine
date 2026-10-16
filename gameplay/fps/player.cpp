#include "gameplay/fps/player.hpp"
#include "engine/core/timing.hpp"
#include "engine/gameplay/gameplay-framework.hpp"
#include "engine/scene/arena.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>

namespace fps::gameplay {
namespace {

[[noreturn]] void fail(const std::string &reason) {
    throw std::runtime_error("player configuration failed: " + reason +
                             "; correct assets/player.cfg or rebuild fps_assets");
}

void validate(const PlayerConfig &config) {
    const auto inRange = [](float number, float low, float high) {
        return std::isfinite(number) && number >= low && number <= high;
    };
    if (!inRange(config.speed, .1f, 10) || !inRange(config.sprintSpeed, config.speed, 20) ||
        !inRange(config.jumpSpeed, 1, 10) || !inRange(config.gravity, 1, 50) ||
        !inRange(config.sensitivity, .0001f, .02f) || !inRange(config.acceleration, 0, 500) ||
        !inRange(config.deceleration, 0, 500) || !inRange(config.airControl, 0, 1) ||
        !inRange(config.stepHeight, 0, 1) || !inRange(config.maxSlopeDegrees, 0, 89) ||
        !inRange(config.capsuleRadius, .1f, 2) ||
        !inRange(config.capsuleHeight, config.capsuleRadius * 2, 5) ||
        static_cast<unsigned>(config.movementMode) >
            static_cast<unsigned>(scene::MovementMode::Swim)) {
        fail("speed/sprint/jump/gravity/sensitivity are outside supported finite ranges");
    }
}

scene::MovementTuningAsset movementTuning(const PlayerConfig &config) {
    scene::MovementTuningAsset tuning;
    tuning.walkSpeed = config.speed;
    tuning.sprintSpeed = config.sprintSpeed;
    tuning.acceleration = config.acceleration;
    tuning.deceleration = config.deceleration;
    tuning.jumpSpeed = config.jumpSpeed;
    tuning.gravity = config.gravity;
    tuning.airControl = config.airControl;
    tuning.stepHeight = config.stepHeight;
    tuning.maxSlopeDegrees = config.maxSlopeDegrees;
    return tuning;
}

physics::CharacterSettings characterSettings(const PlayerConfig &config,
                                             const scene::WorldPhysics &world = {}) {
    physics::CharacterSettings settings{config.spawn, config.gravity, config.jumpSpeed, world};
    settings.stepHeight = config.stepHeight;
    settings.maxSlopeDegrees = config.maxSlopeDegrees;
    settings.capsuleRadius = config.capsuleRadius;
    settings.capsuleHeight = config.capsuleHeight;
    return settings;
}

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

} // namespace

PlayerConfig loadPlayerConfig(const std::filesystem::path &root) {
    std::filesystem::path path;
    try {
        const auto canonicalRoot = std::filesystem::canonical(root);
        path = std::filesystem::canonical(canonicalRoot / "player.cfg");
        if (path.parent_path() != canonicalRoot || !std::filesystem::is_regular_file(path)) {
            fail("file must remain inside the asset root");
        }
        if (std::filesystem::file_size(path) > 4096) {
            fail("file exceeds 4096 bytes");
        }
    } catch (const std::filesystem::filesystem_error &) {
        fail("missing or inaccessible player.cfg");
    }
    std::ifstream file(path);
    if (!file) {
        fail("player.cfg could not be read");
    }
    std::array<char, 4097> buffer{};
    file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    if (file.bad() || file.gcount() > 4096) {
        fail("player.cfg read failed or exceeds 4096 bytes");
    }
    std::istringstream contents(
        std::string(buffer.data(), static_cast<std::size_t>(file.gcount())));
    PlayerConfig config;
    constexpr std::array keys{"version", "speed",       "sprint-speed", "jump-speed",
                              "gravity", "sensitivity", "invert-look"};
    std::array<bool, keys.size()> seen{};
    std::string line;
    while (std::getline(contents, line)) {
        const auto text = trim(line);
        if (text.empty() || text.front() == '#') {
            continue;
        }
        const auto equals = text.find('=');
        if (equals == std::string_view::npos) {
            fail("expected key=value");
        }
        const auto key = trim(text.substr(0, equals));
        const auto value = trim(text.substr(equals + 1));
        std::size_t index = 0;
        while (index < keys.size() && key != keys[index]) {
            ++index;
        }
        if (index == keys.size() || seen[index]) {
            fail("unknown or duplicate tuning key");
        }
        seen[index] = true;
        if (index == 0) {
            if (value != "1") {
                fail("unsupported version; expected 1");
            }
        } else if (index == 6) {
            if (value != "0" && value != "1") {
                fail("invert-look must be 0 or 1");
            }
            config.invertLook = value == "1";
        } else {
            float number = 0;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()) {
                fail("invalid numeric tuning value");
            }
            const std::array<float *, 5> fields{&config.speed, &config.sprintSpeed,
                                                &config.jumpSpeed, &config.gravity,
                                                &config.sensitivity};
            *fields[index - 1] = number;
        }
    }
    for (const auto found : seen) {
        if (!found) {
            fail("missing required tuning field");
        }
    }
    validate(config);
    return config;
}

std::vector<TargetState> targetsFromScene(std::span<const scene::Entity> entities) {
    std::vector<TargetState> targets;
    for (const auto &entity : entities) {
        if (entity.collider.target != 0) {
            targets.push_back({entity.collider.target, 100.0f, 100.0f, true});
        }
    }
    return targets;
}

namespace {

// Inventory slot capacity for a weapon loadout (ADR 0064). Stacks occupy one slot each.
constexpr std::uint32_t kLoadoutSlots = 12;

constexpr std::array<core::InputAction, 9> kWeaponSlotActions{
    core::InputAction::WeaponSlot1, core::InputAction::WeaponSlot2, core::InputAction::WeaponSlot3,
    core::InputAction::WeaponSlot4, core::InputAction::WeaponSlot5, core::InputAction::WeaponSlot6,
    core::InputAction::WeaponSlot7, core::InputAction::WeaponSlot8, core::InputAction::WeaponSlot9};

} // namespace

struct Player::Impl {
    PlayerConfig config;
    CharacterMovement movement;
    physics::World world;
    Combat combat;
    gameplay::Destruction destruction{std::span<const scene::Entity>{}, nullptr};
    gameplay::Inventory inventory{kLoadoutSlots};
    std::vector<WeaponLoadoutEntry> loadoutEntries; // empty = single-weapon legacy behavior
    std::unordered_map<std::string, WeaponState> savedWeapons; // holstered magazine/reserve
    core::FixedStepper stepper;
    core::Camera camera;
    core::Vec3 previous;
    std::uint64_t ticks = 0;
    int health = 100;
    bool alive = true;
    bool jump = false;
    bool reset = false;
    bool reload = false;

    explicit Impl(const PlayerConfig &config, const scene::WeaponComponent &weapon)
        : config(config), movement(movementTuning(config)), world(characterSettings(config)),
          combat(weapon, std::vector<float>(scene::arenaTargets.size(), 100.0f)) {
        previous = world.state().feet;
        camera.position = {previous.x, previous.y + 1.6f, previous.z};
    }

    Impl(const std::vector<scene::Entity> &entities, const PlayerConfig &config,
         const scene::WeaponComponent &weapon, const scene::WorldPhysics &worldPhysics,
         const std::shared_ptr<const GameplayContent> &content)
        : config(config), movement(movementTuning(config)),
          world(entities, characterSettings(config, worldPhysics)), destruction(entities, content) {
        destruction.attach(world);
        auto targets = targetsFromScene(entities);
        if (targets.empty()) {
            // Combat requires a target; a targetless scene still plays movement with no boards.
            targets.push_back({1, 100.0f, 100.0f, true});
        }
        combat = Combat(weapon, std::move(targets));
        if (content) {
            // Penetration per runtime surface slot; slot 0 is the project default material.
            std::vector<Combat::Penetration> penetration(content->materialCount() + 1);
            for (std::uint32_t slot = 0; slot < penetration.size(); ++slot)
                if (const auto *material = content->material(content->materialForSurface(slot)))
                    penetration[slot] = {material->penetrationDepth, material->penetrationDamage};
            combat.setPenetration(std::move(penetration));
        }
        previous = world.state().feet;
        camera.position = {previous.x, previous.y + 1.6f, previous.z};
    }

    void installLoadout(const std::vector<WeaponLoadoutEntry> &entries) {
        if (entries.empty())
            throw std::invalid_argument("weapon loadout requires at least one weapon");
        gameplay::Inventory fresh{kLoadoutSlots};
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const auto &entry = entries[i];
            if (entry.item.weaponSlot == 0 || entry.item.weaponSlot > 9)
                throw std::invalid_argument("loadout item '" + entry.item.id +
                                            "' must occupy weapon slot 1..9");
            for (std::size_t j = 0; j < i; ++j)
                if (entries[j].item.id == entry.item.id)
                    throw std::invalid_argument("duplicate loadout item '" + entry.item.id + "'");
            if (!fresh.registerItem(entry.item))
                throw std::invalid_argument("invalid loadout item '" + entry.item.id + "'");
            if (fresh.add(entry.item.id, entry.count) != 0)
                throw std::invalid_argument("loadout does not fit in the inventory");
        }
        // The inventory cycles by (bucket, registration order); the starting weapon mirrors that.
        const auto first =
            std::min_element(entries.begin(), entries.end(),
                             [](const WeaponLoadoutEntry &a, const WeaponLoadoutEntry &b) {
                                 return a.item.weaponSlot < b.item.weaponSlot;
                             });
        inventory = std::move(fresh);
        loadoutEntries = entries;
        savedWeapons.clear();
        combat.setWeapon(first->weapon);
        inventory.cycleWeapon(1);
    }

    void handleWeaponSwitchInput(const core::InputState &input) {
        if (input.action(core::InputAction::WeaponNext).pressed)
            inventory.cycleWeapon(1);
        if (input.action(core::InputAction::WeaponPrevious).pressed)
            inventory.cycleWeapon(-1);
        for (std::size_t bucket = 0; bucket < kWeaponSlotActions.size(); ++bucket) {
            if (input.action(kWeaponSlotActions[bucket]).pressed) {
                inventory.selectWeaponSlot(static_cast<std::uint32_t>(bucket + 1));
                break;
            }
        }
    }

    // A holstered weapon keeps its magazine and reserve; a raised weapon resumes from saved state.
    void applyWeaponSwitchEvent(const gameplay::WeaponSwitchEvent &event) {
        if (event.kind == gameplay::WeaponSwitchEvent::Kind::Holstered) {
            savedWeapons[event.itemId] = combat.weapon();
            return;
        }
        const auto entry = std::find_if(
            loadoutEntries.begin(), loadoutEntries.end(),
            [&](const WeaponLoadoutEntry &candidate) { return candidate.item.id == event.itemId; });
        if (entry == loadoutEntries.end())
            return;
        const auto saved = savedWeapons.find(event.itemId);
        combat.setWeapon(entry->weapon, saved == savedWeapons.end()
                                            ? std::nullopt
                                            : std::optional<WeaponState>(saved->second));
    }

    PlayerFrame advance(const core::InputState &input, double seconds) {
        // Validate/plan before consuming look or commands; invalid time cannot partly advance
        // state.
        const auto plan = stepper.advance(seconds);
        core::CameraControls look;
        look.speed = config.speed;
        look.sprintSpeed = config.sprintSpeed;
        look.radiansPerMouseCount = config.sensitivity;
        const auto oldPitch = camera.pitch;
        core::updateCamera(camera, input, 0, look);
        if (config.invertLook && input.focused()) {
            camera.pitch = std::clamp(oldPitch + input.mouseY() * config.sensitivity, -1.5f, 1.5f);
        }
        if (!input.focused()) {
            jump = false;
            reset = false;
            reload = false;
        } else {
            jump = jump || input.action(core::InputAction::Jump).pressed;
            reset = reset || input.action(core::InputAction::Reset).pressed;
            reload =
                reload || (config.enableCombat && input.action(core::InputAction::Reload).pressed);
        }
        if (!loadoutEntries.empty() && config.enableCombat && input.focused())
            handleWeaponSwitchInput(input);
        const bool fireHeld = config.enableCombat && input.action(core::InputAction::Fire).held;
        const float x = static_cast<float>(input.moveX());
        const float forward = static_cast<float>(input.moveY());
        CombatEvents combatEvents;
        for (unsigned tick = 0; tick < plan.count; ++tick) {
            previous = world.state().feet;
            if (reset) {
                world.reset();
                movement.reset();
                combat.reset();
                if (!loadoutEntries.empty())
                    installLoadout(loadoutEntries);
                health = 100;
                alive = true;
                previous = world.state().feet;
                camera.yaw = 0;
                camera.pitch = -.12f;
                reset = false;
                jump = false;
                reload = false;
            } else if (!alive) {
                jump = false;
                reload = false;
            } else if (previous.y < -20) {
                // Falling out of the authored arena is the starter game's single environmental
                // damage/death path. Reset remains explicit so the HUD can show the defeated state.
                health = 0;
                alive = false;
                jump = false;
                reload = false;
            } else {
                const float verticalIntent = input.action(core::InputAction::Jump).held ? 1.f : 0.f;
                const auto command = movement.command(
                    x, forward, verticalIntent, input.action(core::InputAction::Sprint).held, jump,
                    world.state().grounded, config.movementMode, camera.yaw,
                    static_cast<float>(core::simulationStepSeconds));
                world.step({command.horizontalVelocity, command.jump, command.gravityScale,
                            command.verticalInput, command.overrideVerticalVelocity});
                const auto feet = world.state().feet;
                const core::Vec3 eye{feet.x, feet.y + 1.6f, feet.z};
                const core::Vec3 aim{-std::sin(camera.yaw) * std::cos(camera.pitch),
                                     std::sin(camera.pitch),
                                     -std::cos(camera.yaw) * std::cos(camera.pitch)};
                if (world.state().feet.y < -20) {
                    health = 0;
                    alive = false;
                    world.reset();
                    previous = world.state().feet;
                    jump = false;
                    reload = false;
                    ++ticks;
                    continue;
                }
                if (!loadoutEntries.empty()) {
                    for (const auto &event :
                         inventory.update(static_cast<float>(core::simulationStepSeconds)))
                        applyWeaponSwitchEvent(event);
                }
                const bool armed = loadoutEntries.empty() || inventory.weaponReady();
                const auto events = combat.tick(world, eye, aim, fireHeld && armed, reload,
                                                static_cast<float>(core::simulationStepSeconds));
                // Bullets push what they hit (ADR 0046): dynamic bodies only, mass-scaled.
                applyShotImpulses(world, events);
                // ADR 0047: shots damage destructibles; impacts and debris advance per tick.
                if (!destruction.empty()) {
                    for (const auto &shot : events.shotEnds)
                        if (shot.hit && shot.entity != 0)
                            destruction.applyDamage(
                                shot.entity, combat.weaponConfig().damage * shot.damageScale,
                                combat.weaponConfig().damageType, shot.end, shot.direction);
                    destruction.step(world, static_cast<float>(core::simulationStepSeconds));
                }
                combatEvents.dryFire = combatEvents.dryFire || events.dryFire;
                combatEvents.shots += events.shots;
                combatEvents.hits += events.hits;
                combatEvents.kills += events.kills;
                if (events.lastHitDistance > 0) {
                    combatEvents.lastHitDistance = events.lastHitDistance;
                }
                combatEvents.startedReload = combatEvents.startedReload || events.startedReload;
                combatEvents.damageEvents.insert(combatEvents.damageEvents.end(),
                                                 events.damageEvents.begin(),
                                                 events.damageEvents.end());
                combatEvents.shotEnds.insert(combatEvents.shotEnds.end(), events.shotEnds.begin(),
                                             events.shotEnds.end());
                jump = false; // airborne attempts are consumed too; held Space cannot auto-jump.
                reload = false;
            }
            ++ticks;
        }
        PlayerFrame::Destruction destroyed;
        if (!destruction.empty()) {
            destroyed.hidden = destruction.hidden();
            destroyed.broken = destruction.broken();
            destroyed.debris = destruction.entities(world);
            destroyed.events = destruction.takeEvents();
            destroyed.sounds = destruction.takeSounds();
            destroyed.effects = destruction.takeEffects();
            destroyed.explosions = destruction.takeExplosions();
        }
        const auto state = world.state();
        const auto alpha = static_cast<float>(plan.alpha);
        camera.position = {previous.x + (state.feet.x - previous.x) * alpha,
                           previous.y + (state.feet.y - previous.y) * alpha + 1.6f,
                           previous.z + (state.feet.z - previous.z) * alpha};
        return {camera,
                state,
                combat.weapon(),
                combat.targets(),
                combatEvents,
                ticks,
                plan.droppedSeconds,
                health,
                alive,
                world.dynamicBodyTransforms(),
                std::move(destroyed),
                inventory.equippedItem().value_or(std::string{}),
                inventory.weaponReady() || loadoutEntries.empty(),
                combat.weaponConfig().displayName};
    }
};

Player::Player(const PlayerConfig &config, const scene::WeaponComponent &weapon) {
    validate(config);
    impl = std::make_unique<Impl>(config, weapon);
}
Player::Player(std::span<const scene::Entity> entities, const PlayerConfig &config,
               const scene::WeaponComponent &weapon, const scene::WorldPhysics &worldPhysics,
               std::shared_ptr<const GameplayContent> content) {
    validate(config);
    // Runtime surface slots, material friction/restitution and densities (ADR 0048).
    std::vector<scene::Entity> prepared(entities.begin(), entities.end());
    if (content)
        content->prepare(prepared);
    impl = std::make_unique<Impl>(prepared, config, weapon, worldPhysics, content);
}
Player::~Player() = default;

void Player::setWeaponLoadout(std::vector<WeaponLoadoutEntry> entries) {
    impl->installLoadout(entries);
}
PlayerFrame Player::advance(const core::InputState &input, double clampedSeconds) {
    return impl->advance(input, clampedSeconds);
}
const physics::World &Player::physicsWorld() const noexcept {
    return impl->world;
}
physics::World &Player::physicsWorld() noexcept {
    return impl->world;
}
bool Player::applyDamage(float amount, bool invulnerable) {
    if (!std::isfinite(amount) || amount < 0)
        throw std::invalid_argument("player damage must be finite and non-negative");
    if (invulnerable || amount == 0 || !impl->alive)
        return false;
    impl->health -= static_cast<int>(std::ceil(amount));
    if (impl->health > 0)
        return false;
    impl->health = 0;
    impl->alive = false;
    return true;
}

int Player::applyRadialDamage(core::Vec3 center, float radius, float damage, scene::DamageType type,
                              float falloff) {
    return impl->destruction.applyRadialDamage(center, radius, damage, type, falloff);
}

} // namespace fps::gameplay
