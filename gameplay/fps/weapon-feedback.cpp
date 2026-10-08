#include "gameplay/fps/weapon-feedback.hpp"

#include "gameplay/fps/character-presentation.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <string>

namespace fps::gameplay {
namespace {

constexpr float pi = 3.14159265f;

// Pool slot layout inside the feedback id range: each slot keeps one mesh for its whole life.
constexpr std::uint64_t tracerSlot = 0;
constexpr std::uint64_t flashSlot = 0x100;
constexpr std::uint64_t particleSlot = 0x200;
constexpr std::uint64_t decalSlot = 0x400;

// Emissive tints use alpha > 1.5 (scene.frag): rgb * (alpha - 1) is HDR radiance.
constexpr std::array<float, 4> tracerTint{1.f, .78f, .42f, 7.f};
constexpr std::array<float, 4> flashCoreTint{1.f, .86f, .55f, 9.f};
constexpr std::array<float, 4> flashBladeTint{1.f, .62f, .22f, 6.f};
constexpr std::array<float, 4> sparkTint{1.f, .66f, .25f, 6.f};
constexpr std::array<float, 4> decalTint{.035f, .032f, .03f, 1};
constexpr std::array<float, 4> brassTint{.78f, .58f, .24f, 1};
constexpr const char *whiteTexture = "materials/white.png";

core::Vec3 add(core::Vec3 a, core::Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
core::Vec3 sub(core::Vec3 a, core::Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
core::Vec3 scaled(core::Vec3 v, float s) {
    return {v.x * s, v.y * s, v.z * s};
}
float dot(core::Vec3 a, core::Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
core::Vec3 cross(core::Vec3 a, core::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float length(core::Vec3 v) {
    return std::sqrt(dot(v, v));
}
core::Vec3 normalized(core::Vec3 v, core::Vec3 fallback) {
    const float l = length(v);
    return l > 1e-6f && std::isfinite(l) ? scaled(v, 1 / l) : fallback;
}
bool finite(core::Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

// Scene Euler angles of an orthonormal basis whose `axis` column (0 = X, 1 = Y, 2 = Z) points
// along `direction`, rolled by `roll` radians about it.
core::Vec3 orient(core::Vec3 direction, int axis, float roll) {
    const auto main = normalized(direction, {0, 1, 0});
    const core::Vec3 hint = std::abs(main.y) < .95f ? core::Vec3{0, 1, 0} : core::Vec3{1, 0, 0};
    auto a = normalized(cross(hint, main), {1, 0, 0});
    auto b = cross(main, a);
    const float c = std::cos(roll), s = std::sin(roll);
    const auto ra = add(scaled(a, c), scaled(b, s));
    const auto rb = sub(scaled(b, c), scaled(a, s));
    std::array<core::Vec3, 3> columns{};
    // Keep the frame right-handed for each choice of main axis.
    if (axis == 2)
        columns = {ra, rb, main};
    else if (axis == 1)
        columns = {rb, main, ra};
    else
        columns = {main, ra, rb};
    core::Mat4 m = core::identity();
    for (int column = 0; column < 3; ++column) {
        m.at(0, column) = columns[static_cast<std::size_t>(column)].x;
        m.at(1, column) = columns[static_cast<std::size_t>(column)].y;
        m.at(2, column) = columns[static_cast<std::size_t>(column)].z;
    }
    return eulerFromRotation(m);
}

void setEntity(scene::Entity &entity, std::uint64_t id, const char *mesh, core::Vec3 position,
               core::Vec3 scale, core::Vec3 rotation, const std::array<float, 4> &tint) {
    // Assignments reuse string capacity, so a warm pool performs no heap allocation.
    entity.id = id;
    if (entity.name != "fx")
        entity.name = "fx";
    if (entity.meshAsset != mesh)
        entity.meshAsset = mesh;
    if (entity.textureAsset != whiteTexture)
        entity.textureAsset = whiteTexture;
    entity.mesh = true;
    entity.transform = {position, scale, rotation};
    entity.tint = tint;
    entity.tiling = 1;
    entity.target = 0;
    entity.parent = 0;
    entity.gameObject.reset();
    entity.collider.shape = scene::ColliderShape::None;
    entity.collider.collisionEnabled = false;
    entity.collider.queryEnabled = false;
    entity.collider.target = 0;
}

std::string lowered(std::string_view text) {
    std::string result(text);
    for (auto &c : result)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return result;
}

} // namespace

SurfaceKind classifySurface(std::uint32_t surfaceId, std::uint32_t target, std::string_view hint) {
    if (target != 0 || surfaceId == surfaceFlesh)
        return SurfaceKind::Target;
    if (surfaceId == surfaceConcrete)
        return SurfaceKind::Concrete;
    if (surfaceId == surfaceWood)
        return SurfaceKind::Wood;
    if (surfaceId == surfaceMetal)
        return SurfaceKind::Metal;
    if (surfaceId == surfaceGlass)
        return SurfaceKind::Glass;
    const auto text = lowered(hint);
    const auto has = [&](const char *word) { return text.find(word) != std::string::npos; };
    if (has("target") || has("bot"))
        return SurfaceKind::Target;
    if (has("glass") || has("window"))
        return SurfaceKind::Glass;
    if (has("wood") || has("crate") || has("plank"))
        return SurfaceKind::Wood;
    if (has("metal") || has("steel") || has("barrel") || has("iron"))
        return SurfaceKind::Metal;
    return SurfaceKind::Concrete;
}

WeaponFeedback::WeaponFeedback(std::uint32_t seed) : state(seed ? seed : 1u) {
    tracers.reserve(maxTracers);
    flashes.reserve(maxFlashes);
    particles.reserve(maxParticles);
    decals.reserve(maxDecals);
    pending.reserve(64);
    frameSounds.reserve(64);
    output.reserve(maxTracers + maxFlashes * 3 + maxParticles + maxDecals);
}

float WeaponFeedback::random01() {
    // xorshift32: deterministic per seed, cheap, no global state.
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
}

float WeaponFeedback::random(float low, float high) {
    return low + (high - low) * random01();
}

void WeaponFeedback::setScene(std::span<const scene::Entity> entities) {
    surfaces.clear();
    for (const auto &entity : entities) {
        std::string hint = entity.name + ' ' + entity.meshAsset + ' ' + entity.textureAsset;
        if (entity.gameObject)
            hint += ' ' + entity.gameObject->blueprintResource;
        const auto target = entity.collider.target != 0 ? entity.collider.target : entity.target;
        auto kind = classifySurface(entity.collider.surfaceId, target, hint);
        // Destructibles read as their material and get no bullet holes: once broken, a hole
        // would float where the object used to be (ADR 0047).
        const bool breakable =
            entity.destructible && entity.destructible->enabled && entity.destructible->fractures;
        if (entity.destructible && entity.destructible->enabled && target == 0 &&
            entity.collider.surfaceId == 0) {
            switch (entity.destructible->material) {
            case scene::DestructibleMaterial::Glass:
                kind = SurfaceKind::Glass;
                break;
            case scene::DestructibleMaterial::Wood:
                kind = SurfaceKind::Wood;
                break;
            case scene::DestructibleMaterial::Concrete:
                kind = SurfaceKind::Concrete;
                break;
            case scene::DestructibleMaterial::Metal:
                kind = SurfaceKind::Metal;
                break;
            case scene::DestructibleMaterial::Custom:
                break;
            }
        }
        surfaces[entity.id] = {kind, entity.collider.motion != scene::ColliderMotion::Static ||
                                         breakable};
    }
}

void WeaponFeedback::reset() {
    tracers.clear();
    flashes.clear();
    particles.clear();
    decals.clear();
    pending.clear();
    frameSounds.clear();
    output.clear();
    nextDecal = nextParticle = 0;
    shakeEnergy = shakeTime = fovPunch = hitMarker = 0;
    reloadProgress = -1;
    reloadCues = {};
    shotCounter = 0;
}

void WeaponFeedback::emitParticle(const Particle &particle) {
    if (particles.size() < maxParticles) {
        particles.push_back(particle);
        return;
    }
    // Full pool: recycle in round-robin order so the stalest slot goes first.
    particles[nextParticle % maxParticles] = particle;
    nextParticle = (nextParticle + 1) % maxParticles;
}

void WeaponFeedback::spawnImpact(const CombatEvents::Shot &shot, SurfaceKind kind, bool movable) {
    const auto normal = normalized(shot.normal, scaled(shot.direction, -1));
    // Ricochet cone: mostly along the surface normal, partly along the mirrored ray.
    const auto mirrored = sub(shot.direction, scaled(normal, 2 * dot(shot.direction, normal)));
    const auto base = normalized(add(scaled(normal, .7f), scaled(mirrored, .3f)), normal);
    const auto spray = [&](float spread) {
        return normalized(
            add(base, {random(-spread, spread), random(-spread, spread), random(-spread, spread)}),
            base);
    };
    const auto origin = add(shot.end, scaled(normal, .02f));
    switch (kind) {
    case SurfaceKind::Metal:
    case SurfaceKind::Target:
        for (int i = 0; i < 9; ++i) {
            Particle p;
            p.position = origin;
            p.velocity = scaled(spray(.8f), random(4, 11));
            const float s = random(.008f, .014f);
            p.size = {s, s, s * 4};
            p.tint = sparkTint;
            p.lifetime = random(.12f, .32f);
            p.gravity = 9.81f;
            emitParticle(p);
        }
        break;
    case SurfaceKind::Wood:
        for (int i = 0; i < 7; ++i) {
            Particle p;
            p.position = origin;
            p.velocity = scaled(spray(.7f), random(2, 5.5f));
            p.size = {random(.012f, .02f), random(.006f, .01f), random(.02f, .04f)};
            const float shade = random(.75f, 1.1f);
            p.tint = {.55f * shade, .38f * shade, .2f * shade, 1};
            p.lifetime = random(.35f, .7f);
            emitParticle(p);
        }
        break;
    case SurfaceKind::Glass:
        for (int i = 0; i < 8; ++i) {
            // Thin bright slivers that glint and fall fast.
            Particle p;
            p.position = origin;
            p.velocity = scaled(spray(.9f), random(2.5f, 6));
            p.size = {random(.01f, .02f), random(.002f, .004f), random(.015f, .03f)};
            p.tint = {.75f, .88f, .95f, 1};
            p.lifetime = random(.3f, .6f);
            emitParticle(p);
        }
        break;
    case SurfaceKind::Concrete:
        for (int i = 0; i < 6; ++i) {
            Particle p;
            p.position = origin;
            p.velocity = scaled(spray(.6f), random(1.5f, 4.5f));
            const float s = random(.012f, .022f);
            p.size = {s, s, s};
            const float shade = random(.85f, 1.1f);
            p.tint = {.55f * shade, .53f * shade, .5f * shade, 1};
            p.lifetime = random(.3f, .55f);
            emitParticle(p);
        }
        for (int i = 0; i < 3; ++i) {
            // Slow dust puffs that swell while they drift.
            Particle p;
            p.position = origin;
            p.velocity = scaled(spray(.5f), random(.4f, 1.1f));
            const float s = random(.05f, .08f);
            p.size = {s, s, s};
            p.tint = {.62f, .6f, .57f, 1};
            p.lifetime = random(.35f, .5f);
            p.gravity = -.3f;
            p.grows = true;
            emitParticle(p);
        }
        break;
    }
    // Metal also throws a couple of bright sparks for concrete-like ricochets.
    if (kind == SurfaceKind::Concrete && random01() < .5f) {
        Particle p;
        p.position = origin;
        p.velocity = scaled(spray(.9f), random(6, 10));
        p.size = {.008f, .008f, .03f};
        p.tint = sparkTint;
        p.lifetime = .12f;
        emitParticle(p);
    }
    // Persistent bullet hole on static world geometry; moving props and targets would leave it
    // floating, so they get particles only.
    if (!movable && kind != SurfaceKind::Target) {
        Decal decal;
        decal.position = add(shot.end, scaled(normal, .002f));
        decal.normal = normal;
        decal.size = kind == SurfaceKind::Wood ? random(.035f, .045f) : random(.04f, .06f);
        decal.roll = random(0, 2 * pi);
        if (decals.size() < maxDecals)
            decals.push_back(decal);
        else
            decals[nextDecal] = decal;
        nextDecal = (nextDecal + 1) % maxDecals;
    }
}

void WeaponFeedback::advance(const FeedbackView &view, float seconds) {
    if (!std::isfinite(seconds) || seconds < 0)
        throw std::invalid_argument("weapon feedback needs a finite non-negative step");
    frameSounds.clear();
    const auto &camera = view.camera;
    const auto forward = aimForward(camera.yaw, camera.pitch);
    const core::Vec3 right{std::cos(camera.yaw), 0, -std::sin(camera.yaw)};
    const auto up = cross(right, forward);
    const auto muzzle = finite(view.muzzle) ? view.muzzle : camera.position;

    // --- Age everything first so this frame's spawns are drawn at age zero ------------------
    for (auto &tracer : tracers)
        tracer.age += seconds;
    std::erase_if(tracers, [](const Tracer &t) {
        // Gone once the streak's tail has reached the impact point.
        return t.age * tracerSpeed - tracerLength * .65f >= t.distance;
    });
    for (auto &flash : flashes)
        flash.age += seconds;
    std::erase_if(flashes, [](const Flash &f) { return f.age >= flashSeconds; });
    for (auto &p : particles) {
        p.age += seconds;
        p.velocity.y -= p.gravity * seconds;
        const float drag = std::max(0.f, 1 - 2.5f * seconds);
        p.velocity = scaled(p.velocity, drag);
        p.position = add(p.position, scaled(p.velocity, seconds));
    }
    if (std::erase_if(particles, [](const Particle &p) { return p.age >= p.lifetime; }) > 0)
        nextParticle = 0;
    for (auto &entry : pending)
        entry.delay -= seconds;
    for (const auto &entry : pending)
        if (entry.delay <= 0)
            frameSounds.push_back(entry.request);
    std::erase_if(pending, [](const Pending &entry) { return entry.delay <= 0; });
    shakeTime += seconds;
    shakeEnergy = std::max(0.f, shakeEnergy - seconds * 6);
    fovPunch = std::max(0.f, fovPunch - seconds * .25f);
    hitMarker = std::max(0.f, hitMarker - seconds);

    // --- New shots -------------------------------------------------------------------------
    for (const auto &shot : view.combat.shotEnds) {
        ++shotCounter;
        // Bounded delayed-sound queue: drop the oldest casing/impact under extreme fire rates.
        while (pending.size() + 2 > pending.capacity())
            pending.erase(pending.begin());
        const auto delta = sub(shot.end, muzzle);
        const float distance = length(delta);
        if (distance > .2f && finite(delta)) {
            if (tracers.size() >= maxTracers)
                tracers.erase(tracers.begin());
            tracers.push_back({muzzle, shot.end, scaled(delta, 1 / distance), distance, 0});
        }
        if (flashes.size() >= maxFlashes)
            flashes.erase(flashes.begin());
        flashes.push_back({muzzle, forward, random(0, 2 * pi), random(.85f, 1.25f), 0});

        // Brass ejected to the right and up, tumbling down past the rifle.
        Particle brass;
        brass.position = add(muzzle, add(scaled(forward, -.35f), scaled(up, .02f)));
        brass.velocity = add(add(scaled(right, random(2.2f, 3.2f)), scaled(up, random(1.2f, 2))),
                             scaled(forward, random(-.4f, .2f)));
        brass.size = {.008f, .008f, .024f};
        brass.tint = brassTint;
        brass.lifetime = .6f;
        emitParticle(brass);

        frameSounds.push_back(
            {SoundCue::Shot, muzzle, random(.85f, 1), random(.95f, 1.05f), false});
        pending.push_back({{SoundCue::ShellCasing,
                            add(camera.position, add(scaled(up, -1.4f), scaled(right, .5f))),
                            random(.3f, .45f), random(.9f, 1.15f), true},
                           random(.38f, .55f)});
        shakeEnergy = std::min(1.f, shakeEnergy + .55f);
        fovPunch = std::min(.03f, fovPunch + .008f);

        if (!shot.hit)
            continue;
        SurfaceInfo info;
        if (const auto found = surfaces.find(shot.entity); found != surfaces.end())
            info = found->second;
        const auto kind = shot.target != 0 || shot.surfaceId != 0
                              ? classifySurface(shot.surfaceId, shot.target, {})
                              : info.kind;
        spawnImpact(shot, kind, info.movable);
        if (shot.damaged)
            hitMarker = .15f;
        const SoundCue impactCue = kind == SurfaceKind::Wood     ? SoundCue::ImpactWood
                                   : kind == SurfaceKind::Metal  ? SoundCue::ImpactMetal
                                   : kind == SurfaceKind::Target ? SoundCue::ImpactTarget
                                   : kind == SurfaceKind::Glass  ? SoundCue::GlassBreak
                                                                 : SoundCue::ImpactConcrete;
        // Impacts arrive a hair after the shot like the real crack-then-thud. A glass hit is a
        // quiet, bright tick of the shatter set.
        const bool glass = kind == SurfaceKind::Glass;
        pending.push_back({{impactCue, shot.end, glass ? random(.25f, .35f) : random(.7f, .9f),
                            glass ? random(1.4f, 1.6f) : random(.92f, 1.08f), true},
                           std::min(.12f, distance / 340.f)});
    }
    if (view.combat.dryFire)
        frameSounds.push_back({SoundCue::DryFire, muzzle, .8f, random(.97f, 1.03f), false});

    // --- Reload choreography sounds (match the left-hand path in CharacterPresentation) ------
    if (view.weapon.reloading) {
        const float total = std::max(.01f, view.reloadSeconds);
        reloadProgress = std::clamp(1 - view.weapon.reloadRemaining / total, 0.f, 1.f);
        constexpr std::array<float, 3> marks{.18f, .62f, .86f};
        constexpr std::array<SoundCue, 3> cues{SoundCue::MagOut, SoundCue::MagIn, SoundCue::Bolt};
        for (std::size_t i = 0; i < marks.size(); ++i)
            if (!reloadCues[i] && reloadProgress >= marks[i]) {
                reloadCues[i] = true;
                frameSounds.push_back({cues[i], muzzle, .9f, random(.98f, 1.02f), false});
            }
    } else {
        reloadProgress = -1;
        reloadCues = {};
    }
    build();
}

void WeaponFeedback::build() {
    std::size_t count = 0;
    const auto next = [&]() -> scene::Entity & {
        if (count == output.size())
            output.emplace_back();
        return output[count++];
    };
    for (std::size_t i = 0; i < tracers.size(); ++i) {
        const auto &t = tracers[i];
        const float head = std::min(t.distance, t.age * tracerSpeed + tracerLength * .35f);
        const float tail = std::clamp(head - tracerLength, 0.f, t.distance);
        const float span = head - tail;
        if (span <= .01f)
            continue;
        const auto center = add(t.start, scaled(t.direction, (head + tail) * .5f));
        setEntity(next(), weaponFeedbackBaseId + tracerSlot + i, "builtin:cube", center,
                  {.012f, .012f, span}, orient(t.direction, 2, 0), tracerTint);
    }
    for (std::size_t i = 0; i < flashes.size(); ++i) {
        const auto &f = flashes[i];
        const float t = std::clamp(f.age / flashSeconds, 0.f, 1.f);
        const float grow = f.scale * (.7f + .6f * t);
        const float fade = 1 - t * .6f;
        auto core = flashCoreTint;
        core[3] = 1 + (core[3] - 1) * fade;
        auto blade = flashBladeTint;
        blade[3] = 1 + (blade[3] - 1) * fade;
        const auto front = add(f.position, scaled(f.forward, .04f * grow));
        setEntity(next(), weaponFeedbackBaseId + flashSlot + i * 3, "builtin:sphere", front,
                  {.07f * grow, .07f * grow, .1f * grow}, orient(f.forward, 2, f.roll), core);
        setEntity(next(), weaponFeedbackBaseId + flashSlot + i * 3 + 1, "builtin:cube",
                  add(f.position, scaled(f.forward, .1f * grow)),
                  {.03f * grow, .03f * grow, .2f * grow}, orient(f.forward, 2, f.roll), blade);
        setEntity(next(), weaponFeedbackBaseId + flashSlot + i * 3 + 2, "builtin:cube", front,
                  {.16f * grow, .018f * grow, .018f * grow}, orient(f.forward, 2, f.roll), blade);
    }
    for (std::size_t i = 0; i < particles.size(); ++i) {
        const auto &p = particles[i];
        const float life = std::clamp(p.age / std::max(.001f, p.lifetime), 0.f, 1.f);
        auto size = p.size;
        if (p.grows)
            size = scaled(size, 1 + 1.5f * life);
        else if (p.tint[3] > 1.5f)
            size = scaled(size, 1 - .6f * life); // sparks burn out
        auto tint = p.tint;
        if (tint[3] > 1.5f)
            tint[3] = 1 + (tint[3] - 1) * (1 - life);
        // Stretch along velocity so fast sparks read as streaks.
        setEntity(next(), weaponFeedbackBaseId + particleSlot + i, "builtin:cube", p.position, size,
                  orient(p.velocity, 2, static_cast<float>(i)), tint);
    }
    for (std::size_t i = 0; i < decals.size(); ++i) {
        const auto &d = decals[i];
        setEntity(next(), weaponFeedbackBaseId + decalSlot + i, "builtin:cylinder", d.position,
                  {d.size, .002f, d.size}, orient(d.normal, 1, d.roll), decalTint);
    }
    output.resize(count);
}

const std::vector<scene::Entity> &WeaponFeedback::entities() const {
    return output;
}

std::span<const SoundRequest> WeaponFeedback::sounds() const {
    return frameSounds;
}

CameraShake WeaponFeedback::shake() const {
    const float e = shakeEnergy * shakeEnergy;
    return {e * .006f * std::sin(shakeTime * 71.f) + e * .003f * std::sin(shakeTime * 43.f),
            e * .005f * std::sin(shakeTime * 59.f + 1.3f), 1 + fovPunch};
}

float WeaponFeedback::hitMarkerSeconds() const {
    return hitMarker;
}

std::size_t WeaponFeedback::activeTracers() const {
    return tracers.size();
}
std::size_t WeaponFeedback::activeFlashes() const {
    return flashes.size();
}
std::size_t WeaponFeedback::activeParticles() const {
    return particles.size();
}
std::size_t WeaponFeedback::activeDecals() const {
    return decals.size();
}

core::Vec3 WeaponFeedback::tracerHead(std::size_t index) const {
    const auto &t = tracers.at(index);
    const float head = std::min(t.distance, t.age * tracerSpeed + tracerLength * .35f);
    return add(t.start, scaled(t.direction, head));
}

} // namespace fps::gameplay
