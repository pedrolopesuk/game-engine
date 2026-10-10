#pragma once

#include "engine/core/camera.hpp"

namespace fps::animation {

// Converts the rotation portion of an engine matrix to the engine's X-then-Y-then-Z Euler angles.
core::Vec3 eulerFromRotation(const core::Mat4 &rotation);

// Analytic two-bone IK elbow placement. Reach is clamped to the chain's range, and `reached`
// receives the wrist position that the chain can attain.
core::Vec3 solveTwoBoneElbow(core::Vec3 shoulder, core::Vec3 target, core::Vec3 pole, float upper,
                             float lower, core::Vec3 &reached);

} // namespace fps::animation
