#include "gameplay/fps/destruction.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace fps::gameplay {
namespace {

using scene::DestructibleMaterial;

core::Vec3 add(core::Vec3 a, core::Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
core::Vec3 sub(core::Vec3 a, core::Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
core::Vec3 scaled(core::Vec3 v, float s) {
    return {v.x * s, v.y * s, v.z * s};
}
float length(core::Vec3 v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}
core::Vec3 normalized(core::Vec3 v, core::Vec3 fallback) {
    const float l = length(v);
    return l > 1e-6f && std::isfinite(l) ? scaled(v, 1 / l) : fallback;
}
bool finite(core::Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
float component(core::Vec3 v, int axis) {
    return axis == 0 ? v.x : axis == 1 ? v.y : v.z;
}
void setComponent(core::Vec3 &v, int axis, float value) {
    (axis == 0 ? v.x : axis == 1 ? v.y : v.z) = value;
}

// Scene Euler rotation (X then Y then Z) applied to a local vector.
core::Vec3 rotate(core::Vec3 rotation, core::Vec3 v) {
    const auto m = core::modelMatrix({}, {1, 1, 1}, rotation);
    return {m.at(0, 0) * v.x + m.at(0, 1) * v.y + m.at(0, 2) * v.z,
            m.at(1, 0) * v.x + m.at(1, 1) * v.y + m.at(1, 2) * v.z,
            m.at(2, 0) * v.x + m.at(2, 1) * v.y + m.at(2, 2) * v.z};
}

std::uint32_t xorshift(std::uint32_t &state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

float unit(std::uint32_t &state) {
    return static_cast<float>(xorshift(state) >> 8) / static_cast<float>(1u << 24);
}

std::uint32_t surfaceFor(DestructibleMaterial material) {
    switch (material) {
    case DestructibleMaterial::Glass:
        return 5; // surfaceGlass
    case DestructibleMaterial::Wood:
        return 2; // surfaceWood
    case DestructibleMaterial::Metal:
        return 3; // surfaceMetal
    case DestructibleMaterial::Concrete:
    case DestructibleMaterial::Custom:
        return 1; // surfaceConcrete
    }
    return 1;
}

SoundCue breakCue(DestructibleMaterial material) {
    switch (material) {
    case DestructibleMaterial::Glass:
        return SoundCue::GlassBreak;
    case DestructibleMaterial::Wood:
        return SoundCue::WoodBreak;
    case DestructibleMaterial::Metal:
        return SoundCue::ImpactMetal;
    case DestructibleMaterial::Concrete:
    case DestructibleMaterial::Custom:
        return SoundCue::ConcreteBreak;
    }
    return SoundCue::ConcreteBreak;
}

constexpr std::array<float, 4> sparkTint{1.f, .66f, .25f, 6.f};

} // namespace

std::vector<FragmentBox> fractureBox(core::Vec3 size, int count, float splinter,
                                     std::uint32_t seed) {
    count = std::clamp(count, 2, 64);
    splinter = std::isfinite(splinter) ? std::clamp(splinter, 0.f, 1.f) : 0.f;
    size = {std::abs(size.x), std::abs(size.y), std::abs(size.z)};
    if (!finite(size) || size.x <= 0 || size.y <= 0 || size.z <= 0)
        throw std::invalid_argument("fracture box size must be finite and positive");
    std::uint32_t state = seed ? seed : 0x9E37'79B9u;
    for (int warm = 0; warm < 4; ++warm)
        (void)xorshift(state);
    std::vector<FragmentBox> pieces;
    pieces.reserve(static_cast<std::size_t>(count));
    pieces.push_back({{}, size});
    // The source's longest axis is the grain: splinters run along it.
    int grain = 0;
    for (int axis = 1; axis < 3; ++axis)
        if (component(size, axis) > component(size, grain))
            grain = axis;
    while (static_cast<int>(pieces.size()) < count) {
        std::size_t largest = 0;
        float largestVolume = -1;
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            const auto s = pieces[i].size;
            const float volume = s.x * s.y * s.z;
            if (volume > largestVolume) {
                largestVolume = volume;
                largest = i;
            }
        }
        const auto box = pieces[largest];
        // Cut across big dimensions (size^2 weights avoid slicing thin panes into wafers). The
        // grain axis is down-weighted by splinter unless a piece is already a very long stick.
        std::array<float, 3> weights{};
        float maxOther = 0;
        for (int axis = 0; axis < 3; ++axis)
            if (axis != grain)
                maxOther = std::max(maxOther, component(box.size, axis));
        const bool overlong = component(box.size, grain) > 10 * std::max(maxOther, 1e-4f);
        float total = 0;
        for (int axis = 0; axis < 3; ++axis) {
            const float extent = component(box.size, axis);
            float weight = extent * extent;
            if (axis == grain && !overlong)
                weight *= (1 - splinter) * (1 - splinter) + .01f;
            weights[static_cast<std::size_t>(axis)] = weight;
            total += weight;
        }
        float pick = unit(state) * total;
        int axis = 2;
        for (int candidate = 0; candidate < 3; ++candidate) {
            pick -= weights[static_cast<std::size_t>(candidate)];
            if (pick <= 0) {
                axis = candidate;
                break;
            }
        }
        const float t = .3f + .4f * unit(state);
        const float extent = component(box.size, axis);
        const float low = component(box.center, axis) - extent * .5f;
        FragmentBox first = box, second = box;
        setComponent(first.size, axis, extent * t);
        setComponent(second.size, axis, extent * (1 - t));
        setComponent(first.center, axis, low + extent * t * .5f);
        setComponent(second.center, axis, low + extent * t + extent * (1 - t) * .5f);
        pieces[largest] = first;
        pieces.push_back(second);
    }
    return pieces;
}

float destructibleDensity(DestructibleMaterial material) {
    switch (material) {
    case DestructibleMaterial::Glass:
        return 2500;
    case DestructibleMaterial::Wood:
        return 450;
    case DestructibleMaterial::Concrete:
        return 2400;
    case DestructibleMaterial::Metal:
        return 7800;
    case DestructibleMaterial::Custom:
        return 1000;
    }
    return 1000;
}

Destruction::Destruction(std::span<const scene::Entity> entities, std::uint32_t seed)
    : state(seed ? seed : 1u) {
    for (const auto &entity : entities) {
        if (!entity.destructible || !entity.destructible->enabled || entity.id == 0)
            continue;
        if (scene::destructibleError(*entity.destructible))
            continue; // invalid settings never reach a runtime document; ignore defensively
        index[entity.id] = sources.size();
        Source source;
        source.entity = entity;
        source.settings = *entity.destructible;
        source.health = entity.destructible->health;
        sources.push_back(std::move(source));
    }
    fragments.reserve(maxFragments);
    particles.reserve(maxParticles);
    output.reserve(maxFragments + maxParticles);
}

void Destruction::attach(physics::World &world) {
    for (const auto &source : sources)
        if (source.settings.fractures && source.settings.impulseThreshold > 0)
            (void)world.setImpactReporting(source.entity.id, true);
}

bool Destruction::empty() const {
    return sources.empty();
}

float Destruction::random01() {
    return unit(state);
}

float Destruction::random(float low, float high) {
    return low + (high - low) * random01();
}

bool Destruction::applyDamage(std::uint64_t entity, float damage, core::Vec3 point,
                              core::Vec3 direction) {
    const auto found = index.find(entity);
    if (found == index.end() || !std::isfinite(damage) || damage <= 0)
        return false;
    auto &source = sources[found->second];
    if (source.broken || source.pending)
        return false;
    source.health -= damage;
    if (finite(point)) {
        source.hitPoint = point;
        source.hitDirection = finite(direction) ? direction : core::Vec3{};
        source.hasHit = true;
    }
    if (source.health <= 0) {
        if (source.settings.fractures)
            source.pending = true;
        else
            dent(source);
    }
    return true;
}

int Destruction::applyShots(const CombatEvents &combat, float damagePerHit) {
    int landed = 0;
    for (const auto &shot : combat.shotEnds)
        if (shot.hit && shot.entity != 0 &&
            applyDamage(shot.entity, damagePerHit, shot.end, shot.direction))
            ++landed;
    return landed;
}

int Destruction::applyRadialDamage(core::Vec3 center, float radius, float damage) {
    if (!finite(center) || !std::isfinite(radius) || radius <= 0 || !std::isfinite(damage))
        return 0;
    int landed = 0;
    for (const auto &source : sources) {
        const auto offset = sub(source.entity.transform.position, center);
        const float distance = length(offset);
        if (distance >= radius)
            continue;
        if (applyDamage(source.entity.id, damage * (1 - distance / radius), center,
                        normalized(offset, {0, 1, 0})))
            ++landed;
    }
    return landed;
}

void Destruction::dent(Source &source) {
    // Metal does not fracture: a spark shower and a heavy clang, then it is "fresh" again.
    source.health = source.settings.health;
    const auto center = source.hasHit ? source.hitPoint : source.entity.transform.position;
    for (int i = 0; i < 18; ++i) {
        Particle p;
        p.position = center;
        p.velocity = scaled(normalized({random(-1, 1), random(-.2f, 1), random(-1, 1)}, {0, 1, 0}),
                            random(4, 10));
        const float s = random(.008f, .014f);
        p.size = {s, s, s * 4};
        p.tint = sparkTint;
        p.lifetime = random(.15f, .4f);
        emit(p);
    }
    sounds.push_back({SoundCue::ImpactMetal, center, 1, random(.7f, .8f), true});
    events.push_back({source.entity.id, source.settings.material, center, 0, false});
}

void Destruction::emit(const Particle &particle) {
    if (particles.size() < maxParticles) {
        particles.push_back(particle);
        return;
    }
    particles[nextParticle % maxParticles] = particle;
    nextParticle = (nextParticle + 1) % maxParticles;
}

void Destruction::burst(const Source &source, core::Vec3 center, core::Vec3 size) {
    const float extent = std::max({size.x, size.y, size.z});
    const auto scatter = [&](float upward) {
        return normalized({random(-1, 1), random(-.3f, 1) + upward, random(-1, 1)}, {0, 1, 0});
    };
    const auto jitter = [&] {
        return add(center, {random(-.5f, .5f) * size.x, random(-.5f, .5f) * size.y,
                            random(-.5f, .5f) * size.z});
    };
    switch (source.settings.material) {
    case DestructibleMaterial::Glass:
        for (int i = 0; i < 28; ++i) {
            Particle p;
            p.position = jitter();
            p.velocity = scaled(scatter(.2f), random(2, 7));
            p.size = {random(.01f, .03f), random(.002f, .004f), random(.015f, .04f)};
            p.tint = {.78f, .9f, .97f, 1};
            p.lifetime = random(.5f, 1.1f);
            emit(p);
        }
        break;
    case DestructibleMaterial::Wood:
        for (int i = 0; i < 18; ++i) {
            Particle p;
            p.position = jitter();
            p.velocity = scaled(scatter(.3f), random(1.5f, 5));
            p.size = {random(.01f, .02f), random(.006f, .012f), random(.04f, .09f)};
            const float shade = random(.75f, 1.1f);
            p.tint = {.55f * shade, .38f * shade, .2f * shade, 1};
            p.lifetime = random(.6f, 1.2f);
            emit(p);
        }
        break;
    case DestructibleMaterial::Concrete:
    case DestructibleMaterial::Custom:
        for (int i = 0; i < 14; ++i) {
            Particle p;
            p.position = jitter();
            p.velocity = scaled(scatter(.2f), random(1, 4));
            const float s = random(.02f, .05f);
            p.size = {s, s, s};
            const float shade = random(.85f, 1.1f);
            p.tint = {.55f * shade, .53f * shade, .5f * shade, 1};
            p.lifetime = random(.5f, 1);
            emit(p);
        }
        for (int i = 0; i < 16; ++i) {
            // Dust burst: big slow puffs that swell and drift up while they fade.
            Particle p;
            p.position = jitter();
            p.velocity = scaled(scatter(.4f), random(.4f, 1.6f));
            const float s = random(.12f, .22f) * std::clamp(extent, .5f, 2.f);
            p.size = {s, s, s};
            p.tint = {.66f, .64f, .6f, 1};
            p.lifetime = random(.9f, 1.6f);
            p.gravity = -.25f;
            p.grows = true;
            emit(p);
        }
        break;
    case DestructibleMaterial::Metal:
        break; // handled by dent()
    }
}

void Destruction::expireOldest(physics::World &world) {
    if (fragments.empty())
        return;
    (void)world.removeBody(fragments.front().entity.id);
    fragments.erase(fragments.begin());
}

void Destruction::fracture(physics::World &world, Source &source) {
    source.pending = false;
    source.broken = true;
    source.health = 0;
    const auto &settings = source.settings;
    auto transform = source.entity.transform;
    core::Vec3 inherited{};
    if (const auto pose = world.bodyTransform(source.entity.id)) {
        transform.position = pose->position;
        transform.rotation = pose->rotation;
    }
    if (const auto velocity = world.bodyVelocity(source.entity.id))
        inherited = *velocity;
    const bool wasDynamic = source.entity.collider.motion == scene::ColliderMotion::Dynamic;
    (void)world.removeBody(source.entity.id);

    const auto size = transform.scale;
    const auto pieces =
        fractureBox(size, settings.fragmentCount, settings.splinter,
                    static_cast<std::uint32_t>(source.entity.id * 2654435761u) ^ 0xB5E5'7A11u);
    while (!fragments.empty() && fragments.size() + pieces.size() > maxFragments)
        expireOldest(world);
    const float volume = std::max(1e-6f, std::abs(size.x * size.y * size.z));
    const float totalMass = (wasDynamic && source.entity.collider.massKg > 0
                                 ? source.entity.collider.massKg
                                 : volume * destructibleDensity(settings.material)) *
                            settings.massScale;
    const auto origin = source.hasHit ? source.hitPoint : transform.position;
    const auto push = normalized(source.hitDirection, {});
    for (const auto &piece : pieces) {
        if (fragments.size() >= maxFragments)
            break;
        const auto center = add(transform.position, rotate(transform.rotation, piece.center));
        scene::Entity fragment;
        fragment.id = destructionFragmentBaseId + nextFragment++;
        fragment.name = "debris";
        fragment.mesh = true;
        fragment.meshAsset = "builtin:cube";
        fragment.textureAsset = source.entity.textureAsset;
        fragment.tint = source.entity.tint;
        fragment.tiling = source.entity.tiling;
        fragment.transform = {center, piece.size, transform.rotation};
        auto &collider = fragment.collider;
        collider.shape = scene::ColliderShape::Box;
        collider.motion = scene::ColliderMotion::Dynamic;
        collider.collisionEnabled = true;
        collider.queryEnabled = settings.debrisCollision;
        collider.friction = .6f;
        collider.restitution = settings.material == DestructibleMaterial::Glass ? .15f : .05f;
        collider.surfaceId = surfaceFor(settings.material);
        const float share = std::abs(piece.size.x * piece.size.y * piece.size.z) / volume;
        collider.massKg = std::clamp(totalMass * share, .01f, 100000.f);
        collider.linearDamping = .1f;
        collider.angularDamping = .25f;
        // Outward from the break origin, randomized by spread, nudged along the bullet.
        const auto outward = normalized(sub(center, origin), {0, 1, 0});
        const auto randomDirection =
            normalized({random(-1, 1), random(-.2f, 1), random(-1, 1)}, {0, 1, 0});
        const auto direction = normalized(
            add(scaled(outward, 1 - settings.spread), scaled(randomDirection, settings.spread)),
            outward);
        const float speed = settings.breakImpulse * random(.6f, 1.2f);
        auto velocity = add(inherited, scaled(direction, speed));
        velocity = add(velocity, scaled(push, settings.breakImpulse * .6f));
        velocity.y += settings.breakImpulse * .25f;
        collider.initialVelocity = velocity;
        const float spin = 2 + 8 * settings.spread;
        physics::BodyOptions options;
        options.angularVelocity = {random(-spin, spin), random(-spin, spin), random(-spin, spin)};
        options.debris = !settings.debrisCollision;
        if (!world.addBody(fragment, options))
            continue;
        Fragment live;
        live.entity = std::move(fragment);
        live.lifetime = settings.debrisLifetime * random(.85f, 1.15f);
        live.fade = std::min(settings.debrisFade, live.lifetime);
        fragments.push_back(std::move(live));
    }
    burst(source, transform.position, size);
    const float extent = std::max({size.x, size.y, size.z});
    sounds.push_back({breakCue(settings.material), transform.position, 1,
                      std::clamp(1.15f - .15f * extent, .8f, 1.1f) * random(.95f, 1.05f), true});
    brokenIds.push_back(source.entity.id);
    events.push_back({source.entity.id, settings.material, transform.position,
                      static_cast<int>(pieces.size()), true});
}

void Destruction::step(physics::World &world, float seconds) {
    if (!std::isfinite(seconds) || seconds < 0)
        throw std::invalid_argument("destruction needs a finite non-negative step");
    elapsed += seconds;
    const auto impacts = world.takeContactImpacts();
    if (elapsed > impactGraceSeconds)
        for (const auto &impact : impacts) {
            const auto found = index.find(impact.entity);
            if (found == index.end())
                continue;
            auto &source = sources[found->second];
            if (source.broken || source.pending || !source.settings.fractures ||
                source.settings.impulseThreshold <= 0 ||
                impact.impulse < source.settings.impulseThreshold)
                continue;
            // Chaos-like strain: one impact past the threshold breaks the object outright.
            source.pending = true;
            source.hitPoint = impact.point;
            source.hitDirection = {};
            source.hasHit = true;
        }
    for (auto &source : sources)
        if (source.pending && !source.broken)
            fracture(world, source);
    for (auto &fragment : fragments)
        fragment.age += seconds;
    for (auto fragment = fragments.begin(); fragment != fragments.end();) {
        if (fragment->age >= fragment->lifetime) {
            (void)world.removeBody(fragment->entity.id);
            fragment = fragments.erase(fragment);
        } else
            ++fragment;
    }
    for (auto &p : particles) {
        p.age += seconds;
        p.velocity.y -= p.gravity * seconds;
        p.velocity = scaled(p.velocity, std::max(0.f, 1 - 2 * seconds));
        p.position = add(p.position, scaled(p.velocity, seconds));
    }
    if (std::erase_if(particles, [](const Particle &p) { return p.age >= p.lifetime; }) > 0)
        nextParticle = 0;
}

const std::vector<std::uint64_t> &Destruction::broken() const {
    return brokenIds;
}

std::vector<BreakEvent> Destruction::takeBreaks() {
    auto taken = std::move(events);
    events.clear();
    return taken;
}

std::vector<SoundRequest> Destruction::takeSounds() {
    auto taken = std::move(sounds);
    sounds.clear();
    return taken;
}

const std::vector<scene::Entity> &Destruction::entities(const physics::World &world) {
    output.clear();
    for (const auto &fragment : fragments) {
        auto entity = fragment.entity;
        if (const auto pose = world.bodyTransform(entity.id)) {
            entity.transform.position = pose->position;
            entity.transform.rotation = pose->rotation;
        }
        const float remaining = fragment.lifetime - fragment.age;
        if (fragment.fade > 0 && remaining < fragment.fade) {
            const float t = std::clamp(remaining / fragment.fade, 0.f, 1.f);
            entity.transform.scale = scaled(entity.transform.scale, t * t * (3 - 2 * t));
        }
        // Render-only copy: the physics body already exists in the world.
        entity.collider.shape = scene::ColliderShape::None;
        entity.collider.collisionEnabled = false;
        entity.collider.queryEnabled = false;
        output.push_back(std::move(entity));
    }
    for (std::size_t i = 0; i < particles.size(); ++i) {
        const auto &p = particles[i];
        const float life = std::clamp(p.age / std::max(.001f, p.lifetime), 0.f, 1.f);
        auto size = p.size;
        if (p.grows)
            size = scaled(size, 1 + 1.8f * life);
        else
            size = scaled(size, 1 - .5f * life);
        auto tint = p.tint;
        if (tint[3] > 1.5f)
            tint[3] = 1 + (tint[3] - 1) * (1 - life);
        scene::Entity entity;
        entity.id = destructionParticleBaseId + i;
        entity.name = "fx";
        entity.mesh = true;
        entity.meshAsset = "builtin:cube";
        entity.textureAsset = "materials/white.png";
        const float spin = static_cast<float>(i) * 1.7f;
        entity.transform = {p.position, size, {spin + p.age * 6, spin * .5f + p.age * 4, 0}};
        entity.tint = tint;
        entity.collider = scene::disabledCollider();
        output.push_back(std::move(entity));
    }
    return output;
}

float Destruction::health(std::uint64_t entity) const {
    const auto found = index.find(entity);
    return found == index.end() ? -1.f : sources[found->second].health;
}

std::size_t Destruction::liveFragments() const {
    return fragments.size();
}

std::size_t Destruction::activeParticles() const {
    return particles.size();
}

std::vector<std::uint64_t> Destruction::fragmentIds() const {
    std::vector<std::uint64_t> ids;
    ids.reserve(fragments.size());
    for (const auto &fragment : fragments)
        ids.push_back(fragment.entity.id);
    return ids;
}

} // namespace fps::gameplay
