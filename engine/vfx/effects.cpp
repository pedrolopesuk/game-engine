#include "engine/vfx/effects.hpp"

#include "engine/animation/pose-math.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fps::vfx {
namespace {

constexpr float pi = 3.14159265f;
constexpr const char *whiteTexture = "materials/white.png";

// Pool slot layout inside the effect id range: each slot keeps one entity id for its life.
constexpr std::uint64_t tracerSlot = 0;
constexpr std::uint64_t flashSlot = 0x1000;
constexpr std::uint64_t particleSlot = 0x2000;
constexpr std::uint64_t decalSlot = 0x4000;
constexpr std::uint64_t lightSlot = 0x6000;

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
float lerp(float a, float b, float t) {
    return a + (b - a) * t;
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
    return animation::eulerFromRotation(m);
}

std::array<float, 4> tintAt(const scene::EmitterAsset &emitter, float life,
                            const std::array<float, 3> &shade) {
    std::array<float, 4> tint{};
    for (std::size_t channel = 0; channel < 3; ++channel)
        tint[channel] = std::clamp(
            lerp(emitter.colorStart[channel], emitter.colorEnd[channel], life) * shade[channel],
            0.f, 1.f);
    const float emissive = lerp(emitter.emissiveStart, emitter.emissiveEnd, life);
    // scene.frag: alpha above 1.5 is an unlit surface whose radiance is rgb * (alpha - 1).
    tint[3] = emissive > .5f ? 1 + emissive : 1;
    return tint;
}

void setEntity(scene::Entity &entity, std::uint64_t id, const std::string &mesh,
               core::Vec3 position, core::Vec3 scale, core::Vec3 rotation,
               const std::array<float, 4> &tint) {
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
    entity.destructible.reset();
    entity.explosive.reset();
    entity.light.reset();
    entity.collider.shape = scene::ColliderShape::None;
    entity.collider.collisionEnabled = false;
    entity.collider.queryEnabled = false;
    entity.collider.target = 0;
}

} // namespace

EffectSystem::EffectSystem(std::shared_ptr<const gameplay::GameplayContent> content,
                           std::uint32_t seed)
    : library(content ? std::move(content) : std::make_shared<const gameplay::GameplayContent>()),
      state(seed ? seed : 1u) {
    const auto &settings = library->settings();
    maxTracers = static_cast<std::size_t>(settings.maxTracers);
    maxFlashes = static_cast<std::size_t>(settings.maxFlashParts);
    maxParticles = static_cast<std::size_t>(settings.maxParticles);
    maxDecals = static_cast<std::size_t>(settings.maxDecals);
    maxSounds = static_cast<std::size_t>(settings.maxPendingSounds);
    maxLights = static_cast<std::size_t>(settings.maxEffectLights);
    tracers.reserve(maxTracers);
    flashes.reserve(maxFlashes);
    particles.reserve(maxParticles);
    decals.reserve(maxDecals);
    lights.reserve(maxLights);
    pendingEmitters.reserve(maxParticles);
    soundQueue.reserve(maxSounds);
    frameSounds.reserve(maxSounds);
    output.reserve(maxTracers + maxFlashes + maxParticles + maxDecals + maxLights);
}

float EffectSystem::random01() {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
}

float EffectSystem::random(float low, float high) {
    return low + (high - low) * random01();
}

float EffectSystem::sample(const scene::FloatRange &range) {
    return range.max > range.min ? random(range.min, range.max) : range.min;
}

void EffectSystem::reset() {
    tracers.clear();
    flashes.clear();
    particles.clear();
    decals.clear();
    lights.clear();
    pendingEmitters.clear();
    soundQueue.clear();
    frameSounds.clear();
    output.clear();
    nextParticle = nextDecal = 0;
}

void EffectSystem::playSound(std::uint32_t cue, core::Vec3 position, float delay, float gain,
                             float pitch) {
    if (cue == 0 || maxSounds == 0 || !finite(position))
        return;
    if (soundQueue.size() >= maxSounds)
        soundQueue.erase(soundQueue.begin()); // drop the oldest under extreme load
    soundQueue.push_back({{cue, position, gain, pitch}, std::max(0.f, delay)});
}

void EffectSystem::spawn(const EffectSpawn &request) {
    const auto *effect = library->effect(request.effect);
    if (!effect || !finite(request.position))
        return;
    const float scale = sample(effect->scaleJitter);
    const float roll = random(0, 2 * pi);
    for (const auto &emitter : effect->emitters) {
        const float delay = sample(emitter.delay);
        if (delay > 0) {
            if (pendingEmitters.size() < pendingEmitters.capacity())
                pendingEmitters.push_back({request, &emitter, delay, scale, roll});
            continue;
        }
        emit(request, emitter, scale, roll);
    }
    if (effect->lightIntensity > 0 && maxLights > 0) {
        if (lights.size() >= maxLights)
            lights.erase(lights.begin()); // the oldest light makes room
        Light light;
        light.position = add(request.position, scaled(normalized(request.direction, {0, 0, -1}),
                                                      effect->lightOffset * scale));
        light.color = effect->lightColor;
        light.color[3] = 1;
        light.intensity = effect->lightIntensity * request.gain;
        light.radius = effect->lightRadius * scale;
        light.lifetime = std::max(.001f, effect->lightLifetime);
        lights.push_back(light);
    }
    if (const auto cue = library->effectSound(request.effect))
        playSound(cue, request.position, sample(effect->soundDelay),
                  effect->soundVolume * request.gain);
}

void EffectSystem::emit(const EffectSpawn &request, const scene::EmitterAsset &emitter, float scale,
                        float roll) {
    if (emitter.probability < 1 && random01() >= emitter.probability)
        return;
    const int count = static_cast<int>(std::lround(sample(emitter.count)));
    const auto normal = normalized(request.normal, {0, 1, 0});
    const auto forward = normalized(request.direction, {0, 0, -1});
    const auto sampleSize = [&] {
        core::Vec3 size;
        if (emitter.uniformSize) {
            const float t = random01();
            size = {lerp(emitter.sizeX.min, emitter.sizeX.max, t),
                    lerp(emitter.sizeY.min, emitter.sizeY.max, t),
                    lerp(emitter.sizeZ.min, emitter.sizeZ.max, t)};
        } else
            size = {sample(emitter.sizeX), sample(emitter.sizeY), sample(emitter.sizeZ)};
        float factor = scale;
        if (emitter.scaleWithExtent)
            factor *= std::clamp(request.extent, .5f, 2.f);
        return scaled(size, factor);
    };
    for (int item = 0; item < count; ++item) {
        switch (emitter.type) {
        case scene::EmitterType::Tracer: {
            const auto delta = sub(request.end, request.position);
            const float distance = length(delta);
            if (maxTracers == 0 || distance <= .2f || !finite(delta))
                return;
            if (tracers.size() >= maxTracers)
                tracers.erase(tracers.begin());
            tracers.push_back({&emitter, request.position, request.end, scaled(delta, 1 / distance),
                               distance, 0, std::max(1.f, sample(emitter.speed)),
                               sample(emitter.sizeZ) * scale, sample(emitter.sizeX) * scale});
            break;
        }
        case scene::EmitterType::Flash: {
            if (maxFlashes == 0)
                return;
            if (flashes.size() >= maxFlashes)
                flashes.erase(flashes.begin());
            Flash flash;
            flash.emitter = &emitter;
            flash.position = request.position;
            flash.forward = forward;
            flash.size = sampleSize();
            flash.roll = roll;
            flash.scale = 1;
            flash.lifetime = std::max(.001f, sample(emitter.lifetime));
            flash.offset = emitter.offset * scale;
            flashes.push_back(flash);
            break;
        }
        case scene::EmitterType::Burst: {
            if (maxParticles == 0)
                return;
            Particle p;
            p.emitter = &emitter;
            core::Vec3 axis = normal;
            core::Vec3 base = normal;
            switch (emitter.direction) {
            case scene::EmitterDirection::Normal:
                break;
            case scene::EmitterDirection::Reflect: {
                const auto mirrored = sub(forward, scaled(normal, 2 * dot(forward, normal)));
                base = normalized(add(scaled(normal, emitter.normalBias),
                                      scaled(mirrored, 1 - emitter.normalBias)),
                                  normal);
                break;
            }
            case scene::EmitterDirection::Forward:
                axis = base = forward;
                break;
            case scene::EmitterDirection::Eject:
                axis = forward;
                base = normalized(add(normalized(request.right, {1, 0, 0}),
                                      scaled(normalized(request.up, {0, 1, 0}), emitter.upward)),
                                  {1, 0, 0});
                break;
            case scene::EmitterDirection::Radial:
                base = normalized({random(-1, 1), random(-.3f, 1), random(-1, 1)}, {0, 1, 0});
                break;
            }
            core::Vec3 direction;
            if (emitter.direction == scene::EmitterDirection::Radial)
                direction = normalized({base.x, base.y + emitter.upward, base.z}, {0, 1, 0});
            else {
                const float s = emitter.spread;
                direction = add(base, {random(-s, s), random(-s, s), random(-s, s)});
                if (emitter.direction != scene::EmitterDirection::Eject)
                    direction.y += emitter.upward;
                direction = normalized(direction, base);
            }
            p.position = add(request.position, scaled(axis, emitter.offset));
            if (emitter.direction == scene::EmitterDirection::Eject)
                p.position = add(p.position, scaled(normalized(request.up, {0, 1, 0}), .02f));
            if (emitter.volumeSpawn)
                p.position = add(p.position, {random(-.5f, .5f) * request.volume.x,
                                              random(-.5f, .5f) * request.volume.y,
                                              random(-.5f, .5f) * request.volume.z});
            p.velocity = scaled(direction, sample(emitter.speed));
            p.size = sampleSize();
            const float shade = sample(emitter.shade);
            p.shade = {shade, shade, shade};
            p.lifetime = std::max(.001f, sample(emitter.lifetime));
            p.roll = random(0, 2 * pi);
            if (particles.size() < maxParticles)
                particles.push_back(p);
            else {
                // Full pool: recycle round-robin so the stalest slot goes first.
                particles[nextParticle % maxParticles] = p;
                nextParticle = (nextParticle + 1) % maxParticles;
            }
            break;
        }
        case scene::EmitterType::Decal: {
            if (!request.decals || maxDecals == 0)
                return;
            Decal decal;
            decal.emitter = &emitter;
            decal.normal = normal;
            decal.position = add(request.position, scaled(normal, emitter.offset));
            const float width = sample(emitter.sizeX) * scale;
            decal.size = {width, sample(emitter.sizeY),
                          emitter.uniformSize ? width : sample(emitter.sizeZ) * scale};
            decal.roll = random(0, 2 * pi);
            decal.lifetime = sample(emitter.lifetime);
            decal.shade = sample(emitter.shade);
            if (decals.size() < maxDecals)
                decals.push_back(decal);
            else
                decals[nextDecal] = decal;
            nextDecal = (nextDecal + 1) % maxDecals;
            break;
        }
        }
    }
}

void EffectSystem::advance(float seconds) {
    if (!std::isfinite(seconds) || seconds < 0)
        throw std::invalid_argument("effect system needs a finite non-negative step");
    frameSounds.clear();
    for (auto &tracer : tracers)
        tracer.age += seconds;
    // Gone once the streak's tail has reached the impact point.
    std::erase_if(tracers,
                  [](const Tracer &t) { return t.age * t.speed - t.length * .65f >= t.distance; });
    for (auto &flash : flashes)
        flash.age += seconds;
    std::erase_if(flashes, [](const Flash &f) { return f.age >= f.lifetime; });
    for (auto &p : particles) {
        p.age += seconds;
        p.velocity.y -= p.emitter->gravity * seconds;
        p.velocity = scaled(p.velocity, std::max(0.f, 1 - p.emitter->drag * seconds));
        p.position = add(p.position, scaled(p.velocity, seconds));
    }
    if (std::erase_if(particles, [](const Particle &p) { return p.age >= p.lifetime; }) > 0)
        nextParticle = 0;
    for (auto &decal : decals)
        decal.age += seconds;
    if (std::erase_if(decals,
                      [](const Decal &d) { return d.lifetime > 0 && d.age >= d.lifetime; }) > 0)
        nextDecal = decals.size() % std::max<std::size_t>(1, maxDecals);
    for (auto &light : lights)
        light.age += seconds;
    std::erase_if(lights, [](const Light &l) { return l.age >= l.lifetime; });
    // Delayed emitters and sounds.
    for (auto &pending : pendingEmitters)
        pending.delay -= seconds;
    for (std::size_t i = 0; i < pendingEmitters.size(); ++i)
        if (pendingEmitters[i].delay <= 0)
            emit(pendingEmitters[i].request, *pendingEmitters[i].emitter, pendingEmitters[i].scale,
                 pendingEmitters[i].roll);
    std::erase_if(pendingEmitters, [](const PendingEmitter &p) { return p.delay <= 0; });
    for (auto &pending : soundQueue)
        pending.delay -= seconds;
    flushDueSounds();
}

void EffectSystem::flushDueSounds() {
    for (const auto &pending : soundQueue)
        if (pending.delay <= 0)
            frameSounds.push_back(pending.request);
    std::erase_if(soundQueue, [](const PendingSound &p) { return p.delay <= 0; });
}

const std::vector<scene::Entity> &EffectSystem::entities() {
    std::size_t count = 0;
    const auto next = [&]() -> scene::Entity & {
        if (count == output.size())
            output.emplace_back();
        return output[count++];
    };
    for (std::size_t i = 0; i < tracers.size(); ++i) {
        const auto &t = tracers[i];
        const float head = std::min(t.distance, t.age * t.speed + t.length * .35f);
        const float tail = std::clamp(head - t.length, 0.f, t.distance);
        const float span = head - tail;
        if (span <= .01f)
            continue;
        const auto center = add(t.start, scaled(t.direction, (head + tail) * .5f));
        setEntity(next(), effectBaseId + tracerSlot + i, t.emitter->mesh, center,
                  {t.width, t.width, span}, orient(t.direction, 2, 0),
                  tintAt(*t.emitter, 0, {1, 1, 1}));
    }
    for (std::size_t i = 0; i < flashes.size(); ++i) {
        const auto &f = flashes[i];
        const float life = std::clamp(f.age / f.lifetime, 0.f, 1.f);
        const float grow = f.scale * lerp(f.emitter->scaleStart, f.emitter->scaleEnd, life);
        setEntity(next(), effectBaseId + flashSlot + i, f.emitter->mesh,
                  add(f.position, scaled(f.forward, f.offset * grow)), scaled(f.size, grow),
                  orient(f.forward, 2, f.roll), tintAt(*f.emitter, life, {1, 1, 1}));
    }
    for (std::size_t i = 0; i < particles.size(); ++i) {
        const auto &p = particles[i];
        const auto &emitter = *p.emitter;
        const float life = std::clamp(p.age / p.lifetime, 0.f, 1.f);
        auto size = scaled(p.size, lerp(emitter.scaleStart, emitter.scaleEnd, life));
        if (emitter.stretch > 0)
            size.z *= 1 + emitter.stretch * length(p.velocity);
        const auto rotation = emitter.spin > 0
                                  ? core::Vec3{p.roll + p.age * emitter.spin,
                                               p.roll * .5f + p.age * emitter.spin * .67f, 0}
                                  : orient(p.velocity, 2, p.roll);
        setEntity(next(), effectBaseId + particleSlot + i, emitter.mesh, p.position, size, rotation,
                  tintAt(emitter, life, p.shade));
    }
    for (std::size_t i = 0; i < decals.size(); ++i) {
        const auto &d = decals[i];
        setEntity(next(), effectBaseId + decalSlot + i, d.emitter->mesh, d.position, d.size,
                  orient(d.normal, 1, d.roll), tintAt(*d.emitter, 0, {d.shade, d.shade, d.shade}));
    }
    for (std::size_t i = 0; i < lights.size(); ++i) {
        const auto &l = lights[i];
        const float remaining = 1 - std::clamp(l.age / l.lifetime, 0.f, 1.f);
        auto &entity = next();
        setEntity(entity, effectBaseId + lightSlot + i, {}, l.position, {1, 1, 1}, {},
                  {1, 1, 1, 1});
        entity.mesh = false;
        scene::LightComponent light;
        light.type = scene::LightType::Point;
        light.color = l.color;
        light.intensity = l.intensity * remaining * remaining;
        light.radius = std::clamp(l.radius, .1f, 1000.f);
        entity.light = light;
    }
    output.resize(count);
    return output;
}

std::span<const audio::SoundRequest> EffectSystem::sounds() const {
    return frameSounds;
}

std::size_t EffectSystem::activeTracers() const {
    return tracers.size();
}
std::size_t EffectSystem::activeFlashes() const {
    return flashes.size();
}
std::size_t EffectSystem::activeParticles() const {
    return particles.size();
}
std::size_t EffectSystem::activeDecals() const {
    return decals.size();
}
std::size_t EffectSystem::activeLights() const {
    return lights.size();
}
std::size_t EffectSystem::pendingSounds() const {
    return soundQueue.size();
}

core::Vec3 EffectSystem::tracerHead(std::size_t index) const {
    const auto &t = tracers.at(index);
    const float head = std::min(t.distance, t.age * t.speed + t.length * .35f);
    return add(t.start, scaled(t.direction, head));
}

std::vector<float> EffectSystem::particleLifetimes() const {
    std::vector<float> result;
    result.reserve(particles.size());
    for (const auto &p : particles)
        result.push_back(p.lifetime);
    return result;
}

} // namespace fps::vfx
