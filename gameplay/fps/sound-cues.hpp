#pragma once

#include "engine/core/camera.hpp"

#include <cstdint>

namespace fps::gameplay {

// Presentation sound requests shared by weapon feedback (ADR 0046) and destruction (ADR 0047).
// WeaponAudio binds each cue to its CC0 clip set; producers never own audio resources.
enum class SoundCue : std::uint8_t {
    Shot,
    DryFire,
    MagOut,
    MagIn,
    Bolt,
    ImpactConcrete,
    ImpactWood,
    ImpactMetal,
    ImpactTarget,
    ShellCasing,
    GlassBreak,
    WoodBreak,
    ConcreteBreak,
    Count
};

struct SoundRequest {
    SoundCue cue = SoundCue::Shot;
    core::Vec3 position;
    float gain = 1;
    float pitch = 1;
    bool spatial = true;
};

} // namespace fps::gameplay
