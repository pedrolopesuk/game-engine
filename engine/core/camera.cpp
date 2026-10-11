#include "engine/core/camera.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fps::core {
namespace {

bool finite(Vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

float dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

void validate(const Camera &camera) {
    if (!finite(camera.position) || !std::isfinite(camera.yaw) || !std::isfinite(camera.pitch) ||
        !std::isfinite(camera.verticalFov) || camera.verticalFov <= 0 ||
        camera.verticalFov >= 3.14f || !std::isfinite(camera.nearPlane) ||
        !std::isfinite(camera.farPlane) || camera.nearPlane <= 0 ||
        camera.farPlane <= camera.nearPlane ||
        (camera.orthographic &&
         (!std::isfinite(camera.orthographicWidth) || camera.orthographicWidth <= 0))) {
        throw std::invalid_argument("camera position/angles/FOV/clip planes are invalid");
    }
}

} // namespace

float &Mat4::at(int row, int column) {
    if (row < 0 || row >= 4 || column < 0 || column >= 4) {
        throw std::out_of_range("matrix row/column must be in 0..3");
    }
    return values.at(static_cast<std::size_t>(column * 4 + row));
}

float Mat4::at(int row, int column) const {
    if (row < 0 || row >= 4 || column < 0 || column >= 4) {
        throw std::out_of_range("matrix row/column must be in 0..3");
    }
    return values.at(static_cast<std::size_t>(column * 4 + row));
}

Mat4 identity() {
    Mat4 result;
    for (int i = 0; i < 4; ++i) {
        result.at(i, i) = 1;
    }
    return result;
}

Mat4 multiply(const Mat4 &left, const Mat4 &right) {
    Mat4 result;
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            for (int i = 0; i < 4; ++i) {
                result.at(row, column) += left.at(row, i) * right.at(i, column);
            }
        }
    }
    return result;
}

Mat4 modelMatrix(Vec3 translation, Vec3 scale, Vec3 rotation) {
    if (!finite(translation) || !finite(scale) || !finite(rotation) || scale.x <= 0 ||
        scale.y <= 0 || scale.z <= 0) {
        throw std::invalid_argument("model translation/positive scale must be finite");
    }
    auto result = identity();
    result.at(0, 0) = scale.x;
    result.at(1, 1) = scale.y;
    result.at(2, 2) = scale.z;
    result.at(0, 3) = translation.x;
    result.at(1, 3) = translation.y;
    result.at(2, 3) = translation.z;
    if (rotation.x == 0 && rotation.y == 0 && rotation.z == 0) {
        return result;
    }
    auto x = identity();
    x.at(1, 1) = x.at(2, 2) = std::cos(rotation.x);
    x.at(1, 2) = -std::sin(rotation.x);
    x.at(2, 1) = std::sin(rotation.x);
    auto y = identity();
    y.at(0, 0) = y.at(2, 2) = std::cos(rotation.y);
    y.at(0, 2) = std::sin(rotation.y);
    y.at(2, 0) = -std::sin(rotation.y);
    auto z = identity();
    z.at(0, 0) = z.at(1, 1) = std::cos(rotation.z);
    z.at(0, 1) = -std::sin(rotation.z);
    z.at(1, 0) = std::sin(rotation.z);
    const auto orientation = multiply(z, multiply(y, x));
    const auto rotated = multiply(orientation, result);
    auto model = rotated;
    model.at(0, 3) = translation.x;
    model.at(1, 3) = translation.y;
    model.at(2, 3) = translation.z;
    return model;
}

float orthographicHeight(const Camera &camera, float aspect) {
    return camera.orthographicWidth / aspect;
}

Mat4 cameraMatrix(const Camera &camera, float aspect) {
    validate(camera);
    if (!std::isfinite(aspect) || aspect <= 0) {
        throw std::invalid_argument("camera aspect must be positive and finite");
    }
    const Vec3 right{std::cos(camera.yaw), 0, -std::sin(camera.yaw)};
    const Vec3 forward{-std::sin(camera.yaw) * std::cos(camera.pitch), std::sin(camera.pitch),
                       -std::cos(camera.yaw) * std::cos(camera.pitch)};
    const Vec3 up{-right.z * forward.y, right.z * forward.x - right.x * forward.z,
                  right.x * forward.y};
    auto view = identity();
    view.at(0, 0) = right.x;
    view.at(0, 1) = right.y;
    view.at(0, 2) = right.z;
    view.at(1, 0) = up.x;
    view.at(1, 1) = up.y;
    view.at(1, 2) = up.z;
    view.at(2, 0) = -forward.x;
    view.at(2, 1) = -forward.y;
    view.at(2, 2) = -forward.z;
    view.at(0, 3) = -dot(right, camera.position);
    view.at(1, 3) = -dot(up, camera.position);
    view.at(2, 3) = dot(forward, camera.position);
    Mat4 projection;
    if (camera.orthographic) {
        projection.at(0, 0) = 2 / camera.orthographicWidth;
        projection.at(1, 1) = -2 / orthographicHeight(camera, aspect);
        projection.at(2, 2) = -1 / (camera.farPlane - camera.nearPlane);
        projection.at(2, 3) = -camera.nearPlane / (camera.farPlane - camera.nearPlane);
        projection.at(3, 3) = 1;
    } else {
        const float focal = 1 / std::tan(camera.verticalFov / 2);
        projection.at(0, 0) = focal / aspect;
        projection.at(1, 1) = -focal;
        projection.at(2, 2) = camera.farPlane / (camera.nearPlane - camera.farPlane);
        projection.at(2, 3) =
            camera.farPlane * camera.nearPlane / (camera.nearPlane - camera.farPlane);
        projection.at(3, 2) = -1;
    }
    const auto result = multiply(projection, view);
    for (const auto value : result.values) {
        if (!std::isfinite(value)) {
            throw std::invalid_argument(
                "camera projection is not representable; reduce extreme values");
        }
    }
    return result;
}

void updateCamera(Camera &camera, const InputState &input, double seconds,
                  const CameraControls &controls) {
    validate(camera);
    if (!std::isfinite(seconds) || seconds < 0 || seconds > 0.25 ||
        !std::isfinite(controls.speed) || controls.speed <= 0 ||
        !std::isfinite(controls.sprintSpeed) || controls.sprintSpeed <= 0 ||
        !std::isfinite(controls.radiansPerMouseCount) || controls.radiansPerMouseCount <= 0) {
        throw std::invalid_argument("preview camera controls/delta are invalid; use clamped delta");
    }
    if (!input.focused()) {
        return;
    }
    camera.yaw =
        std::remainder(camera.yaw - input.mouseX() * controls.radiansPerMouseCount, 6.2831853f);
    camera.pitch =
        std::clamp(camera.pitch - input.mouseY() * controls.radiansPerMouseCount, -1.5f, 1.5f);
    const float x = static_cast<float>(input.moveX());
    const float y = static_cast<float>(input.moveY());
    const float length = std::sqrt(x * x + y * y);
    if (length > 0) {
        const float speed =
            input.action(InputAction::Sprint).held ? controls.sprintSpeed : controls.speed;
        const float distance = speed * static_cast<float>(seconds) / length;
        camera.position.x += (x * std::cos(camera.yaw) - y * std::sin(camera.yaw)) * distance;
        camera.position.z += (-x * std::sin(camera.yaw) - y * std::cos(camera.yaw)) * distance;
    }
}

} // namespace fps::core
