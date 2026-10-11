#pragma once

#include "engine/core/input.hpp"

#include <array>

namespace fps::core {

struct Vec3 {
    float x = 0;
    float y = 0;
    float z = 0;
    bool operator==(const Vec3 &) const = default;
};

// Column-major, column-vector transforms; right-handed, meters, +Y up, forward -Z.
struct Mat4 {
    std::array<float, 16> values{};
    float &at(int row, int column);
    float at(int row, int column) const;
};

Mat4 identity();
Mat4 multiply(const Mat4 &left, const Mat4 &right);
// Euler rotation in radians, applied X then Y then Z (Rz * Ry * Rx).
Mat4 modelMatrix(Vec3 translation, Vec3 scale, Vec3 rotation = {});

struct Camera {
    Vec3 position{0, 2.2f, 6};
    float yaw = 0;
    float pitch = -0.12f;
    float verticalFov = 1.04719755f;
    float nearPlane = 0.05f;
    float farPlane = 100;
};

struct CameraControls {
    float speed = 4;
    float sprintSpeed = 8;
    float radiansPerMouseCount = 0.0025f;
};

// Vulkan projection uses depth 0..1 and flips projection Y for a positive-height viewport.
// Invalid camera/aspect/clip data throws invalid_argument, rather than submitting NaN matrices.
Mat4 cameraMatrix(const Camera &camera, float aspect);
// Preview camera only: yaw-relative horizontal motion and mouse look; no player/physics state.
void updateCamera(Camera &camera, const InputState &input, double seconds,
                  const CameraControls &controls = {});

} // namespace fps::core
