#include "gameplay/fps/combat.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace fps::gameplay {
namespace {

[[noreturn]] void fail(const std::string &reason) {
    throw std::runtime_error("weapon configuration failed: " + reason +
                             "; correct assets/weapon.cfg or rebuild fps_assets");
}

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

core::Vec3 normalize(core::Vec3 value) {
    const float length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    if (length <= 1e-6f)
        return {0, 0, -1};
    return {value.x / length, value.y / length, value.z / length};
}

float dot(core::Vec3 left, core::Vec3 right) {
    return left.x * right.x + left.y * right.y + left.z * right.z;
}

core::Vec3 cross(core::Vec3 left, core::Vec3 right) {
    return {left.y * right.z - left.z * right.y, left.z * right.x - left.x * right.z,
            left.x * right.y - left.y * right.x};
}

core::Vec3 rotate(core::Vec3 value, core::Vec3 axis, float radians) {
    const float cosine = std::cos(radians);
    const float sine = std::sin(radians);
    const core::Vec3 tangent = cross(axis, value);
    const float axial = dot(axis, value) * (1 - cosine);
    return {value.x * cosine + tangent.x * sine + axis.x * axial,
            value.y * cosine + tangent.y * sine + axis.y * axial,
            value.z * cosine + tangent.z * sine + axis.z * axial};
}

struct AimBasis {
    core::Vec3 right;
    core::Vec3 up;
};

// Right/up basis perpendicular to `forward`. The helper axis avoids degeneracy for vertical aim.
AimBasis aimBasis(core::Vec3 forward) {
    core::Vec3 helper{0, 1, 0};
    if (std::abs(forward.y) > .9f)
        helper = {1, 0, 0};
    const core::Vec3 right = normalize(cross(forward, helper));
    const core::Vec3 up = cross(right, forward);
    return {right, up};
}

// Deterministic [0,1) generator (ADR 0064). A fixed integer seed reproduces the same spread
// sequence across platforms and runs.
float nextUnit(std::uint32_t &state) {
    state = state * 1664525u + 1013904223u;
    return static_cast<float>((state >> 8) & 0xFFFFFFu) / 16777216.0f;
}

core::Vec3 spreadDirection(core::Vec3 forward, const AimBasis &basis, float radius,
                           std::uint32_t &rng) {
    if (radius <= 0)
        return forward;
    constexpr float pi = 3.14159265f;
    const float azimuth = 2 * pi * nextUnit(rng);
    const float distance = radius * std::sqrt(nextUnit(rng));
    const core::Vec3 offset{
        basis.right.x * std::cos(azimuth) * distance + basis.up.x * std::sin(azimuth) * distance,
        basis.right.y * std::cos(azimuth) * distance + basis.up.y * std::sin(azimuth) * distance,
        basis.right.z * std::cos(azimuth) * distance + basis.up.z * std::sin(azimuth) * distance};
    return normalize({forward.x + offset.x, forward.y + offset.y, forward.z + offset.z});
}

} // namespace

scene::WeaponComponent loadWeaponConfig(const std::filesystem::path &root) {
    std::filesystem::path path;
    try {
        const auto canonicalRoot = std::filesystem::canonical(root);
        path = std::filesystem::canonical(canonicalRoot / "weapon.cfg");
        if (path.parent_path() != canonicalRoot || !std::filesystem::is_regular_file(path)) {
            fail("file must remain inside the asset root");
        }
        if (std::filesystem::file_size(path) > 4096) {
            fail("file exceeds 4096 bytes");
        }
    } catch (const std::filesystem::filesystem_error &) {
        fail("missing or inaccessible weapon.cfg");
    }
    std::ifstream file(path);
    if (!file) {
        fail("weapon.cfg could not be read");
    }
    std::array<char, 4097> buffer{};
    file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    if (file.bad() || file.gcount() > 4096) {
        fail("weapon.cfg read failed or exceeds 4096 bytes");
    }
    std::istringstream contents(
        std::string(buffer.data(), static_cast<std::size_t>(file.gcount())));
    scene::WeaponComponent config;
    constexpr std::array keys{"version",  "name",    "damage",         "fire-interval",
                              "magazine", "reserve", "reload-seconds", "range"};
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
        } else if (index == 1) {
            if (value.empty() || value.size() > 32) {
                fail("name must be 1..32 characters");
            }
            config.weaponId = std::string(value);
            config.displayName = std::string(value);
        } else {
            float number = 0;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()) {
                fail("invalid numeric tuning value");
            }
            if (index == 3) {
                config.fireInterval = number;
            } else if (index == 6) {
                config.reloadSeconds = number;
            } else if (index == 7) {
                config.range = number;
            } else if (index == 2) {
                config.damage = number;
            } else {
                if (number != std::floor(number) || number < 0 || number > 100000) {
                    fail("magazine/reserve must be whole counts in 0..100000");
                }
                (index == 4 ? config.magazine : config.reserve) = static_cast<int>(number);
            }
        }
    }
    for (const auto found : seen) {
        if (!found) {
            fail("missing required tuning field");
        }
    }
    if (!std::isfinite(config.damage) || config.damage <= 0 || config.damage > 1000 ||
        !std::isfinite(config.fireInterval) || config.fireInterval <= 0 ||
        config.fireInterval > 10 || config.magazine <= 0 || config.reserve < 0 ||
        !std::isfinite(config.reloadSeconds) || config.reloadSeconds <= 0 ||
        config.reloadSeconds > 60 || !std::isfinite(config.range) || config.range <= 0 ||
        config.range > 1000) {
        fail("damage/interval/magazine/reserve/reload/range are outside supported ranges");
    }
    return config;
}

Combat::Combat(const scene::WeaponComponent &config, std::vector<float> targetHealth)
    : config(config) {
    if (targetHealth.empty()) {
        throw std::invalid_argument("combat requires at least one target");
    }
    for (std::uint32_t i = 0; i < targetHealth.size(); ++i) {
        if (!std::isfinite(targetHealth[i]) || targetHealth[i] <= 0 || targetHealth[i] > 100000) {
            throw std::invalid_argument("target health must be finite and positive");
        }
        targetList.push_back({i + 1, targetHealth[i], targetHealth[i], true});
    }
    reset();
}

Combat::Combat(const scene::WeaponComponent &config, std::vector<TargetState> targets)
    : config(config), targetList(std::move(targets)) {
    if (targetList.empty()) {
        throw std::invalid_argument("combat requires at least one target");
    }
    for (const auto &target : targetList) {
        if (target.id == 0 || !std::isfinite(target.maxHealth) || target.maxHealth <= 0 ||
            target.maxHealth > 100000) {
            throw std::invalid_argument("target id/health must be finite and positive");
        }
    }
    reset();
}

Combat::Combat() : targetList({{1, 100, 100, true}}) {
    reset();
}

namespace {

WeaponState freshWeaponState(const scene::WeaponComponent &weapon) {
    return {weapon.magazine, weapon.reserve, false, 0, 0, weapon.spreadBase, 0, 0, false};
}

} // namespace

void Combat::setWeapon(const scene::WeaponComponent &weaponConfig,
                       const std::optional<WeaponState> &saved) {
    config = weaponConfig;
    state = saved ? *saved : freshWeaponState(config);
    triggerHeld = false;
    pendingBurst = 0;
}

void Combat::reset() {
    state = freshWeaponState(config);
    triggerHeld = false;
    pendingBurst = 0;
    randomState = 0x9E37'79B9u;
    for (auto &target : targetList) {
        target.health = target.maxHealth;
        target.alive = true;
    }
}

bool Combat::reviveTarget(std::uint32_t id) {
    for (auto &target : targetList)
        if (target.id == id) {
            target.health = target.maxHealth;
            target.alive = true;
            return true;
        }
    return false;
}

CombatEvents Combat::tick(const physics::World &world, core::Vec3 origin, core::Vec3 forward,
                          bool fireHeld, bool reloadPressed, float seconds) {
    if (!std::isfinite(seconds) || seconds <= 0 || seconds > .25) {
        throw std::invalid_argument("combat requires a finite positive fixed tick");
    }
    CombatEvents events;
    const float interval =
        config.roundsPerMinute > 0 ? 60.0f / config.roundsPerMinute : config.fireInterval;
    const auto reloadDuration = [&](bool empty) {
        if (empty && config.emptyReloadSeconds > 0)
            return config.emptyReloadSeconds;
        if (!empty && config.tacticalReloadSeconds > 0)
            return config.tacticalReloadSeconds;
        return config.reloadSeconds;
    };
    const auto beginReload = [&]() -> bool {
        if (state.reloading || state.reserve <= 0 || state.magazine >= config.magazine) {
            return false;
        }
        state.reloading = true;
        state.tacticalReload = state.magazine > 0;
        state.reloadRemaining = reloadDuration(state.magazine == 0);
        events.startedReload = true;
        return true;
    };
    const bool freshFire = fireHeld && !triggerHeld;
    const core::Vec3 aim = normalize(forward);
    const AimBasis basis = aimBasis(aim);
    const auto aimDirection = [&](float spreadRadians) {
        core::Vec3 direction = aim;
        if (state.recoilPitch != 0)
            direction = rotate(direction, basis.right, state.recoilPitch);
        if (state.recoilYaw != 0)
            direction = rotate(direction, basis.up, state.recoilYaw);
        return spreadDirection(direction, basis, spreadRadians, randomState);
    };

    if (state.reloading) {
        // A tactical (non-empty) reload may be aborted by a fresh trigger pull when the weapon
        // allows it. Empty reloads always run to completion so an emptied magazine stays usable.
        if (config.reloadCancelAllowed && state.tacticalReload && freshFire) {
            state.reloading = false;
            state.reloadRemaining = 0;
        } else {
            state.reloadRemaining -= seconds;
            if (state.reloadRemaining <= 0) {
                const int needed = config.magazine - state.magazine;
                const int taken = std::min(needed, state.reserve);
                state.magazine += taken;
                state.reserve -= taken;
                state.reloading = false;
                state.reloadRemaining = 0;
                // Ready immediately: a finished reload must not inherit a stale shot cooldown.
                state.cooldownRemaining = 0;
            }
        }
    } else {
        state.cooldownRemaining = std::max(0.0f, state.cooldownRemaining - seconds);
        state.spread = std::max(config.spreadBase, state.spread - config.spreadRecovery * seconds);
        if (freshFire && state.magazine == 0)
            events.dryFire = true;

        bool wantFire = fireHeld;
        if (config.triggerMode == scene::WeaponTriggerMode::Semi) {
            wantFire = freshFire;
        } else if (config.triggerMode == scene::WeaponTriggerMode::Burst) {
            if (freshFire)
                pendingBurst = config.burstCount;
            wantFire = pendingBurst > 0;
        }

        while (wantFire && state.magazine > 0 && state.cooldownRemaining <= 0) {
            state.magazine -= 1;
            state.cooldownRemaining = interval;
            ++events.shots;
            state.recoilPitch += config.recoilPitch;
            state.recoilYaw += config.recoilYaw;
            state.spread = std::min(1.0f, state.spread + config.spreadBloomPerShot);
            const core::Vec3 direction = aimDirection(state.spread);

            if (config.fireMode == scene::WeaponFireMode::Projectile) {
                if (projectileSpawn)
                    projectileSpawn(origin, direction);
            } else {
                core::Vec3 from = origin;
                float remaining = config.range;
                float damageScale = 1;
                bool continued = false;
                // At most two penetrations per round keep the cost bounded.
                for (int segment = 0; segment < 3; ++segment) {
                    const auto hit =
                        world.raycast(from, direction, remaining, physics::QueryFilter{});
                    if (!hit) {
                        if (!continued) {
                            CombatEvents::Shot miss;
                            miss.end = {origin.x + direction.x * config.range,
                                        origin.y + direction.y * config.range,
                                        origin.z + direction.z * config.range};
                            miss.direction = direction;
                            miss.normal = {-direction.x, -direction.y, -direction.z};
                            events.shotEnds.push_back(miss);
                        }
                        break;
                    }
                    CombatEvents::Shot shot;
                    shot.end = hit->point;
                    shot.hit = true;
                    shot.direction = direction;
                    shot.normal = hit->normal;
                    shot.entity = hit->entity;
                    shot.surfaceId = hit->surfaceId;
                    shot.target = hit->target;
                    shot.continued = continued;
                    shot.damageScale = damageScale;
                    events.shotEnds.push_back(shot);
                    events.lastHitDistance = hit->distance;
                    if (hit->target != 0) {
                        const auto found =
                            std::find_if(targetList.begin(), targetList.end(),
                                         [&](const TargetState &t) { return t.id == hit->target; });
                        if (found != targetList.end() && found->alive) {
                            const float damage =
                                config.damage * damageScale * targetScaleFor(config.damageType);
                            events.shotEnds.back().damaged = true;
                            ++events.hits;
                            found->health -= damage;
                            events.damageEvents.push_back({found->id, damage, config.damageType});
                            if (found->health <= 0) {
                                found->health = 0;
                                found->alive = false;
                                ++events.kills;
                                events.damageEvents.back().killed = true;
                            }
                        }
                        break; // targets stop the round
                    }
                    const std::size_t slot =
                        hit->surfaceId < penetration.size() ? hit->surfaceId : std::size_t{0};
                    if (slot >= penetration.size() || penetration[slot].depth <= 0)
                        break;
                    // Probe past the entry by the material's penetration depth and cast back: the
                    // first surface met is the exit face when the material is thin enough.
                    const float depth = penetration[slot].depth;
                    const core::Vec3 probe{hit->point.x + direction.x * depth,
                                           hit->point.y + direction.y * depth,
                                           hit->point.z + direction.z * depth};
                    const auto back =
                        world.raycast(probe, {-direction.x, -direction.y, -direction.z}, depth,
                                      physics::QueryFilter{});
                    if (!back || back->entity != hit->entity || back->distance < 1e-3f)
                        break;
                    remaining -= hit->distance + depth - back->distance + .01f;
                    if (remaining <= 0)
                        break;
                    const float exit = back->distance - .01f;
                    from = {probe.x - direction.x * exit, probe.y - direction.y * exit,
                            probe.z - direction.z * exit};
                    damageScale *= penetration[slot].damage;
                    continued = true;
                }
            }

            if (config.triggerMode == scene::WeaponTriggerMode::Semi)
                wantFire = false;
            else if (config.triggerMode == scene::WeaponTriggerMode::Burst && --pendingBurst <= 0)
                wantFire = false;
        }
        // Deterministic empty-reload: an emptied magazine always reloads when reserve remains,
        // whether the player held or tapped fire to empty it.
        if (state.magazine == 0 && state.reserve > 0) {
            beginReload();
        }
    }
    if (reloadPressed) {
        beginReload();
    }
    triggerHeld = fireHeld;
    return events;
}

core::Vec3 shotImpulse(core::Vec3 direction, float mass) {
    if (!std::isfinite(mass) || mass <= 0)
        return {};
    const float length = std::sqrt(direction.x * direction.x + direction.y * direction.y +
                                   direction.z * direction.z);
    if (!std::isfinite(length) || length < 1e-6f)
        return {};
    const float deltaVelocity = std::clamp(14.f / std::sqrt(mass), .25f, 6.f);
    const float scale = mass * deltaVelocity / length;
    return {direction.x * scale, direction.y * scale, direction.z * scale};
}

int applyShotImpulses(physics::World &world, const CombatEvents &events) {
    int pushed = 0;
    for (const auto &shot : events.shotEnds) {
        if (!shot.hit || shot.entity == 0)
            continue;
        const auto mass = world.bodyMass(shot.entity);
        if (!mass)
            continue;
        if (world.applyImpulse(shot.entity, shot.end, shotImpulse(shot.direction, *mass)))
            ++pushed;
    }
    return pushed;
}

void Combat::setPenetration(std::vector<Penetration> bySurface) {
    penetration = std::move(bySurface);
}

void Combat::setTargetDamageScale(const std::array<float, 5> &scale) {
    targetDamageScale = scale;
}

void Combat::setProjectileSpawn(ProjectileSpawn spawn) {
    projectileSpawn = std::move(spawn);
}

std::optional<core::Vec3> Combat::consumeRound(core::Vec3 forward) {
    if (state.reloading || state.magazine <= 0 || state.cooldownRemaining > 0)
        return std::nullopt;
    state.magazine -= 1;
    state.cooldownRemaining =
        config.roundsPerMinute > 0 ? 60.0f / config.roundsPerMinute : config.fireInterval;
    state.recoilPitch += config.recoilPitch;
    state.recoilYaw += config.recoilYaw;
    state.spread = std::min(1.0f, state.spread + config.spreadBloomPerShot);
    const core::Vec3 aim = normalize(forward);
    const AimBasis basis = aimBasis(aim);
    core::Vec3 direction = aim;
    if (state.recoilPitch != 0)
        direction = rotate(direction, basis.right, state.recoilPitch);
    if (state.recoilYaw != 0)
        direction = rotate(direction, basis.up, state.recoilYaw);
    return spreadDirection(direction, basis, state.spread, randomState);
}

namespace {

std::vector<HealthTarget> healthOf(const std::vector<TargetState> &targets) {
    std::vector<HealthTarget> health;
    health.reserve(targets.size());
    for (const auto &target : targets)
        health.push_back(
            {target.id, target.position, target.health, target.maxHealth, target.alive});
    return health;
}

void writeBack(const std::vector<HealthTarget> &health, std::vector<TargetState> &targets) {
    for (std::size_t index = 0; index < targets.size(); ++index) {
        targets[index].health = health[index].health;
        targets[index].alive = health[index].alive;
    }
}

} // namespace

std::vector<DamageEvent> Combat::damageTargetPoint(std::uint32_t target, float damage,
                                                   scene::DamageType type) {
    auto health = healthOf(targetList);
    auto events = applyPointDamage(health, target, damage * targetScaleFor(type), type);
    writeBack(health, targetList);
    return events;
}

std::vector<DamageEvent> Combat::damageTargetRadial(core::Vec3 center, float radius, float damage,
                                                    scene::DamageType type, float falloff) {
    auto health = healthOf(targetList);
    auto events =
        applyRadialDamage(health, center, radius, damage * targetScaleFor(type), type, falloff);
    writeBack(health, targetList);
    return events;
}

const WeaponState &Combat::weapon() const {
    return state;
}

const std::vector<TargetState> &Combat::targets() const {
    return targetList;
}

} // namespace fps::gameplay
