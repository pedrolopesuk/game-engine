#pragma once

#include "engine/audio/sound-cues.hpp"
#include "engine/core/camera.hpp"
#include "engine/gameplay/gameplay-content.hpp"
#include "engine/scene/scene.hpp"
#include "engine/vfx/effect-spawn.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace fps::vfx {

// Stable render-id range for effect entities (one id per pool slot, never authored).
inline constexpr std::uint64_t effectBaseId = 0xFFFF'FF00'0001'0000ull;

// Generic effect runtime: plays Effect assets into fixed pools whose capacities come from the
// project settings (tracers, flash parts, particles, decals, delayed sounds). Pure presentation:
// no physics, GPU or audio ownership, and no heap allocation per frame once the pools are warm.
class EffectSystem {
  public:
    explicit EffectSystem(std::shared_ptr<const gameplay::GameplayContent> content,
                          std::uint32_t seed = 0x5EED'F00Du);

    // Queues an effect; emitters with a spawn delay appear when their delay elapses.
    void spawn(const EffectSpawn &request);
    // Queues a cue after `delay` seconds (bounded queue; the oldest entry is dropped when full).
    void playSound(std::uint32_t cue, core::Vec3 position, float delay, float gain = 1,
                   float pitch = 1);
    // Ages everything; collects due sounds. Non-finite or negative seconds throw
    // std::invalid_argument; zero seconds keeps the pools frozen.
    void advance(float seconds);
    // Moves sounds whose delay has elapsed (including zero-delay sounds queued since the last
    // advance) into this frame's sounds() without aging anything.
    void flushDueSounds();
    void reset();

    // Render entities for the current pools; storage is reused between frames.
    const std::vector<scene::Entity> &entities();
    std::span<const audio::SoundRequest> sounds() const;

    std::size_t activeTracers() const;
    std::size_t activeFlashes() const;
    std::size_t activeParticles() const;
    std::size_t activeDecals() const;
    std::size_t activeLights() const;
    std::size_t pendingSounds() const;
    core::Vec3 tracerHead(std::size_t index) const;
    // Remaining lifetime (s) of each live particle, in pool order (tests).
    std::vector<float> particleLifetimes() const;
    const gameplay::GameplayContent &content() const {
        return *library;
    }

  private:
    struct Tracer {
        const scene::EmitterAsset *emitter = nullptr;
        core::Vec3 start, end, direction;
        float distance = 0, age = 0, speed = 0, length = 0, width = 0;
    };
    struct Flash {
        const scene::EmitterAsset *emitter = nullptr;
        core::Vec3 position, forward, size;
        float roll = 0, scale = 1, age = 0, lifetime = .05f, offset = 0;
    };
    struct Particle {
        const scene::EmitterAsset *emitter = nullptr;
        core::Vec3 position, velocity, size;
        std::array<float, 3> shade{1, 1, 1};
        float age = 0, lifetime = 0, roll = 0;
    };
    struct Decal {
        const scene::EmitterAsset *emitter = nullptr;
        core::Vec3 position, normal, size;
        float roll = 0, age = 0, lifetime = 0, shade = 1;
    };
    // Transient point light (ADR 0050) rendered as a mesh-less entity carrying a LightComponent.
    struct Light {
        core::Vec3 position;
        std::array<float, 4> color{1, 1, 1, 1};
        float intensity = 0, radius = 1, age = 0, lifetime = .05f;
    };
    struct PendingEmitter {
        EffectSpawn request;
        const scene::EmitterAsset *emitter = nullptr;
        float delay = 0, scale = 1, roll = 0;
    };
    struct PendingSound {
        audio::SoundRequest request;
        float delay = 0;
    };

    float random01();
    float random(float low, float high);
    float sample(const scene::FloatRange &range);
    void emit(const EffectSpawn &request, const scene::EmitterAsset &emitter, float scale,
              float roll);

    std::shared_ptr<const gameplay::GameplayContent> library;
    std::uint32_t state;
    std::size_t maxTracers, maxFlashes, maxParticles, maxDecals, maxSounds, maxLights;
    std::vector<Tracer> tracers;
    std::vector<Flash> flashes;
    std::vector<Particle> particles;
    std::vector<Decal> decals;
    std::vector<Light> lights;
    std::vector<PendingEmitter> pendingEmitters;
    std::vector<PendingSound> soundQueue;
    std::vector<audio::SoundRequest> frameSounds;
    std::vector<scene::Entity> output;
    std::size_t nextParticle = 0;
    std::size_t nextDecal = 0;
};

} // namespace fps::vfx
