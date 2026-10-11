#include "engine/core/camera.hpp"

#include <array>
#include <cmath>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition, const char *message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
float depth(const fps::core::Mat4 &matrix, float z) {
    return (matrix.at(2, 2) * z + matrix.at(2, 3)) / (matrix.at(3, 2) * z + matrix.at(3, 3));
}
template <typename Function> void rejects(Function function) {
    try {
        function();
    } catch (const std::invalid_argument &) {
        return;
    }
    throw std::runtime_error("invalid camera data accepted");
}
} // namespace

int main() {
    try {
        using namespace fps::core;
        Camera camera;
        camera.position = {};
        camera.pitch = 0;
        const auto projection = cameraMatrix(camera, 2);
        require(std::abs(depth(projection, -camera.nearPlane)) < 1e-5f,
                "near depth must map to zero");
        require(std::abs(depth(projection, -camera.farPlane) - 1) < 1e-5f,
                "far depth must map to one");
        require(projection.at(1, 1) < 0, "Vulkan projection must flip Y");
        const auto model = modelMatrix({1, 2, 3}, {2, 3, 4});
        const auto composed = multiply(identity(), model);
        require(composed.at(2, 2) == 4 && composed.at(0, 3) == 1,
                "column-major transform composition failed");
        InputState input;
        input.setFocused(true);
        input.setButton(InputButton::W, true);
        Camera sixty, oneTwenty;
        for (int i = 0; i < 60; ++i) {
            updateCamera(sixty, input, 1.0 / 60);
        }
        for (int i = 0; i < 120; ++i) {
            updateCamera(oneTwenty, input, 1.0 / 120);
        }
        require(std::abs(sixty.position.z - 2) < .001f &&
                    std::abs(sixty.position.z - oneTwenty.position.z) < .001f,
                "camera speed must be independent of loop rate");
        input.setButton(InputButton::D, true);
        Camera diagonal;
        const auto before = diagonal.position;
        updateCamera(diagonal, input, .25);
        const auto dx = diagonal.position.x - before.x;
        const auto dz = diagonal.position.z - before.z;
        require(std::abs(std::sqrt(dx * dx + dz * dz) - 1) < .001f,
                "diagonal motion must not be faster");
        input.addMouseMotion(100, -10000);
        Camera looking;
        updateCamera(looking, input, 0);
        require(looking.yaw < 0 && looking.pitch == 1.5f,
                "look counts must update yaw and clamp pitch without dt scaling");
        input.setFocused(false);
        const auto stopped = diagonal.position;
        updateCamera(diagonal, input, .25);
        require(diagonal.position.x == stopped.x && diagonal.position.z == stopped.z,
                "focus loss must stop camera motion");
        rejects([&] { cameraMatrix(camera, 0); });
        camera.nearPlane = camera.farPlane;
        rejects([&] { cameraMatrix(camera, 1); });
        camera = Camera{};
        camera.position.x = std::numeric_limits<float>::quiet_NaN();
        rejects([&] { cameraMatrix(camera, 1); });
        camera = Camera{};
        camera.nearPlane = 1e30f;
        camera.farPlane = 2e30f;
        rejects([&] { cameraMatrix(camera, 1); });
        rejects([&] { modelMatrix({}, {0, 1, 1}); });
        // Orthographic projection (ADR 0062): box volume, linear depth, no perspective divide.
        {
            Camera ortho;
            ortho.position = {};
            ortho.yaw = 0;
            ortho.pitch = 0;
            ortho.orthographic = true;
            ortho.orthographicWidth = 20;
            const float aspect = 2;
            const auto matrix = cameraMatrix(ortho, aspect);
            const auto project = [&](Vec3 point) {
                std::array<float, 4> clip{};
                for (int row = 0; row < 4; ++row)
                    clip[row] = matrix.at(row, 0) * point.x + matrix.at(row, 1) * point.y +
                                matrix.at(row, 2) * point.z + matrix.at(row, 3);
                return clip;
            };
            require(std::abs(orthographicHeight(ortho, aspect) - 10) < 1e-5f,
                    "orthographic height is width / aspect");
            const auto edge = project({10, 5, -10});
            require(std::abs(edge[3] - 1) < 1e-6f, "orthographic w must stay 1");
            require(std::abs(edge[0] - 1) < 1e-5f && std::abs(edge[1] + 1) < 1e-5f,
                    "half width/height map to +-1 with Vulkan Y flipped");
            require(std::abs(project({0, 0, -ortho.nearPlane})[2]) < 1e-5f,
                    "orthographic near maps to depth 0");
            require(std::abs(project({0, 0, -ortho.farPlane})[2] - 1) < 1e-5f,
                    "orthographic far maps to depth 1");
            const float mid = (ortho.nearPlane + ortho.farPlane) * .5f;
            require(std::abs(project({0, 0, -mid})[2] - .5f) < 1e-4f,
                    "orthographic depth is linear");
            // Size does not depend on distance.
            const auto nearPoint = project({4, 0, -5});
            const auto farPoint = project({4, 0, -50});
            require(std::abs(nearPoint[0] - farPoint[0]) < 1e-6f,
                    "orthographic x must not shrink with distance");
            Camera invalid = ortho;
            invalid.orthographicWidth = 0;
            rejects([&] { cameraMatrix(invalid, 1); });
            invalid.orthographicWidth = std::numeric_limits<float>::infinity();
            rejects([&] { cameraMatrix(invalid, 1); });
            // A perspective camera ignores the orthographic width.
            Camera perspective;
            perspective.orthographicWidth = -1;
            (void)cameraMatrix(perspective, 1);
        }
        std::cout << "Camera projection, transforms, input and timing checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
