#pragma once

#include "engine/audio/audio-system.hpp"
#include "engine/core/camera.hpp"

namespace fps::audio {

struct SpatialAttenuation {
    float gain = 1;
    float pan = 0;
};
struct StereoGains {
    float left = 0;
    float right = 0;
};

// Deterministic inverse-distance attenuation and horizontal stereo panning in engine coordinates.
SpatialAttenuation spatialAttenuation(core::Vec3 listenerPosition, core::Vec3 listenerForward,
                                      core::Vec3 listenerUp, core::Vec3 sourcePosition,
                                      float minimumDistance, float maximumDistance,
                                      AttenuationCurve curve = AttenuationCurve::InverseDistance);
StereoGains stereoGains(float playbackGain, float masterGain,
                        const SpatialAttenuation &spatial) noexcept;

} // namespace fps::audio
