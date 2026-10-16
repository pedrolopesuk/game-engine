#include "gameplay/fps/weapon-feedback.hpp"

#include "engine/gameplay/destruction.hpp"
#include "gameplay/fps/character-presentation.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fps::gameplay {
namespace {

// Speed of sound (m/s) for distance-delayed cues such as bullet impacts.
constexpr float speedOfSound = 343;

core::Vec3 add(core::Vec3 a, core::Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
core::Vec3 sub(core::Vec3 a, core::Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
core::Vec3 scaled(core::Vec3 v, float s) {
    return {v.x * s, v.y * s, v.z * s};
}
core::Vec3 cross(core::Vec3 a, core::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float length(core::Vec3 v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}
bool finite(core::Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

} // namespace

WeaponFeedback::WeaponFeedback(std::shared_ptr<const GameplayContent> library, std::uint32_t seed)
    : content(library ? std::move(library) : std::make_shared<const GameplayContent>()),
      system(content, seed) {}

void WeaponFeedback::setWeapon(const scene::WeaponComponent &weapon) {
    binding.muzzle = content->effectHandle(weapon.muzzleEffect);
    binding.tracer = content->effectHandle(weapon.tracerEffect);
    binding.casing = content->effectHandle(weapon.casingEffect);
    binding.fire = content->cueHandle(weapon.fireSound);
    binding.dryFire = content->cueHandle(weapon.dryFireSound);
    binding.reload = {content->cueHandle(weapon.reloadOutSound),
                      content->cueHandle(weapon.reloadInSound),
                      content->cueHandle(weapon.reloadBoltSound)};
    binding.tracerEvery = weapon.tracerEvery;
    binding.shake = weapon.shake;
    binding.fovKick = weapon.fovKick;
}

void WeaponFeedback::setScene(std::span<const scene::Entity> entities) {
    movable.clear();
    for (const auto &entity : entities) {
        // Destructibles get no bullet holes: once broken, a hole would float in the air.
        const bool breakable = entity.destructible && entity.destructible->enabled;
        movable[entity.id] = entity.collider.motion != scene::ColliderMotion::Static || breakable;
    }
}

int WeaponFeedback::playRemoteShots(const scene::WeaponComponent &weapon,
                                    std::span<const RemoteShot> shots) {
    int started = 0;
    if (!content)
        return started;
    const auto tracer = content->effectHandle(weapon.tracerEffect);
    const auto flash = content->effectHandle(weapon.muzzleEffect);
    const auto fire = content->cueHandle(weapon.fireSound);
    for (const auto &shot : shots) {
        vfx::EffectSpawn base;
        base.position = shot.origin;
        base.direction = shot.direction;
        base.normal = shot.direction;
        if (tracer) {
            auto spawn = base;
            spawn.effect = tracer;
            spawn.end = shot.end;
            system.spawn(spawn);
            ++started;
        }
        if (flash) {
            auto spawn = base;
            spawn.effect = flash;
            system.spawn(spawn);
            ++started;
        }
        if (fire)
            system.playSound(fire, shot.origin, 0), ++started;
    }
    return started;
}

void WeaponFeedback::reset() {
    system.reset();
    shakeEnergy = shakeTime = fovPunch = hitMarker = 0;
    reloadProgress = -1;
    reloadCues = {};
    shotCounter = 0;
}

void WeaponFeedback::spawn(const vfx::EffectSpawn &request) {
    system.spawn(request);
}

void WeaponFeedback::addShake(core::Vec3 center, float energy, float radius) {
    if (!finite(center) || !std::isfinite(energy) || energy <= 0 || !(radius > 0))
        return;
    const float distance = length(sub(listener, center));
    // Felt up to three blast radii away, strongest at the centre.
    const float falloff = std::clamp(1 - distance / (radius * 3), 0.f, 1.f);
    shakeEnergy = std::min(1.f, shakeEnergy + energy * falloff);
    fovPunch = std::min(.05f, fovPunch + .02f * energy * falloff);
}

void WeaponFeedback::advance(const FeedbackView &view, float seconds) {
    if (!std::isfinite(seconds) || seconds < 0)
        throw std::invalid_argument("weapon feedback needs a finite non-negative step");
    system.advance(seconds);
    const auto &camera = view.camera;
    listener = camera.position;
    const auto forward = aimForward(camera.yaw, camera.pitch);
    const core::Vec3 right{std::cos(camera.yaw), 0, -std::sin(camera.yaw)};
    const auto up = cross(right, forward);
    const auto muzzle = finite(view.muzzle) ? view.muzzle : camera.position;

    shakeTime += seconds;
    shakeEnergy = std::max(0.f, shakeEnergy - seconds * 6);
    fovPunch = std::max(0.f, fovPunch - seconds * .25f);
    hitMarker = std::max(0.f, hitMarker - seconds);

    for (const auto &cue : view.cues) {
        const auto handle = content ? content->cueHandle(cue.cue) : 0u;
        if (handle != 0)
            system.playSound(handle, cue.position ? *cue.position : muzzle, 0);
    }
    for (const auto &shot : view.combat.shotEnds) {
        ++shotCounter;
        vfx::EffectSpawn base;
        base.position = muzzle;
        base.direction = forward;
        base.right = right;
        base.up = up;
        base.normal = forward;
        if (binding.tracer && binding.tracerEvery > 0 &&
            (shotCounter - 1) % static_cast<std::uint32_t>(binding.tracerEvery) == 0) {
            auto tracer = base;
            tracer.effect = binding.tracer;
            tracer.end = shot.end;
            system.spawn(tracer);
        }
        if (binding.muzzle) {
            auto flash = base;
            flash.effect = binding.muzzle;
            system.spawn(flash);
        }
        if (binding.casing) {
            auto casing = base;
            casing.position = view.ejection && finite(*view.ejection) ? *view.ejection : muzzle;
            casing.effect = binding.casing;
            system.spawn(casing);
        }
        system.playSound(binding.fire, muzzle, 0);
        shakeEnergy = std::min(1.f, shakeEnergy + binding.shake);
        fovPunch = std::min(binding.fovKick * 4, fovPunch + binding.fovKick);

        if (!shot.hit)
            continue;
        if (shot.damaged)
            hitMarker = .15f;
        // Surface response comes only from the hit collider's Physical Material (or the
        // project default); never from names.
        const auto material = content->materialForSurface(shot.surfaceId);
        const auto links = content->materialLinks(material);
        const auto found = movable.find(shot.entity);
        // Runtime destruction bodies (cell runs, debris) can vanish: no decals on them either.
        const bool staticSurface = shot.target == 0 && !isDestructionBody(shot.entity) &&
                                   (found == movable.end() || !found->second);
        vfx::EffectSpawn impact;
        impact.position = shot.end;
        impact.normal = shot.normal;
        impact.direction = shot.direction;
        impact.decals = staticSurface;
        if (links.impactEffect) {
            impact.effect = links.impactEffect;
            system.spawn(impact);
        }
        if (links.decalEffect && staticSurface) {
            impact.effect = links.decalEffect;
            system.spawn(impact);
        }
        if (const auto *cue = content->cue(links.impactSound)) {
            const float distance = length(sub(shot.end, muzzle));
            system.playSound(links.impactSound, shot.end,
                             std::min(cue->distanceDelay, distance / speedOfSound));
        }
    }
    if (view.combat.dryFire)
        system.playSound(binding.dryFire, muzzle, 0);

    if (view.weapon.reloading) {
        const float total = std::max(.01f, view.reloadSeconds);
        reloadProgress = std::clamp(1 - view.weapon.reloadRemaining / total, 0.f, 1.f);
        for (std::size_t i = 0; i < reloadMarks.size(); ++i)
            if (!reloadCues[i] && reloadProgress >= reloadMarks[i]) {
                reloadCues[i] = true;
                system.playSound(binding.reload[i], muzzle, 0);
            }
    } else {
        reloadProgress = -1;
        reloadCues = {};
    }
    // Sounds queued with zero delay this frame are due now.
    system.flushDueSounds();
}

const std::vector<scene::Entity> &WeaponFeedback::entities() {
    return system.entities();
}

std::span<const audio::SoundRequest> WeaponFeedback::sounds() const {
    return system.sounds();
}

CameraShake WeaponFeedback::shake() const {
    const float e = shakeEnergy * shakeEnergy;
    return {e * .006f * std::sin(shakeTime * 71.f) + e * .003f * std::sin(shakeTime * 43.f),
            e * .005f * std::sin(shakeTime * 59.f + 1.3f), 1 + fovPunch};
}

float WeaponFeedback::hitMarkerSeconds() const {
    return hitMarker;
}

} // namespace fps::gameplay
