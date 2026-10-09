#pragma once

#include "engine/core/camera.hpp"

#include <cstdint>

namespace fps::gameplay {

// One request to play an Effect asset (ADR 0048). Producers (weapon feedback, destruction,
// explosions) only describe where; EffectSystem owns the pools. The frame vectors orient the
// emitters: `normal` for surface impacts, `direction` for the ray/forward axis, `right`/`up` for
// weapon ejection; `end` is a tracer's destination; `volume`/`extent` size debris bursts.
struct EffectSpawn {
    std::uint32_t effect = 0; // GameplayContent effect handle
    core::Vec3 position;
    core::Vec3 normal{0, 1, 0};
    core::Vec3 direction{0, 0, -1};
    core::Vec3 right{1, 0, 0};
    core::Vec3 up{0, 1, 0};
    core::Vec3 end;
    core::Vec3 volume{};
    float extent = 1;
    float gain = 1;
    // Static world surface: decal emitters only leave marks when true (movable or breakable
    // surfaces would leave them floating).
    bool decals = true;
};

} // namespace fps::gameplay
