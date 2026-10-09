#pragma once

#include "engine/core/camera.hpp"

#include <cstdint>

namespace fps::gameplay {

// Presentation sound request (ADR 0048): a Sound Cue asset handle from GameplayContent plus where
// and how loud. The cue owns its clip variations, volume/pitch ranges, attenuation, bus and
// priority; `gain` and `pitch` multiply the cue's sampled values. Producers own no audio.
struct SoundRequest {
    std::uint32_t cue = 0; // GameplayContent cue handle (0 = silent)
    core::Vec3 position;
    float gain = 1;
    float pitch = 1;
};

} // namespace fps::gameplay
