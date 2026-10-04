#include "engine/core/camera.hpp"
#include "engine/core/log.hpp"
#include "engine/platform/window-native.hpp"
#include "engine/platform/window.hpp"
#include "engine/renderer/renderer.hpp"

#include <SDL3/SDL.h>

#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {

void require(bool condition, std::string_view description) {
    if (!condition) {
        throw std::runtime_error(std::string(description));
    }
}

void pump(fps::platform::Window &window) {
    while (window.pollEvent()) {
    }
}

void renderFrames(fps::platform::Window &window, fps::renderer::Renderer &renderer, int count) {
    for (int i = 0; i < count; ++i) {
        pump(window);
        renderer.render();
    }
}

} // namespace

int main(int argc, char **argv) {
    try {
        const bool strict = argc == 2 && std::string_view(argv[1]) == "--require-validation";
        if (argc > 2 || (argc == 2 && !strict)) {
            throw std::invalid_argument("Usage: fps_renderer_tests [--require-validation]");
        }
        fps::core::Log log(std::nullopt);
        fps::platform::WindowConfig config;
        config.title = "FPS Engine - GPU integration test";
        config.vulkan = true;
        fps::platform::Window window(config);
        auto *native = fps::platform::detail::WindowAccess::sdlWindow(window);
        for (int cycle = 0; cycle < 2; ++cycle) {
            fps::renderer::Renderer renderer(window, log, strict);
            renderFrames(window, renderer, 120);
            const auto original = renderer.statistics();
            require(original.presentedFrames >= 100, "clear frames were not presented");
            require(original.drawCalls == 10,
                    "scene must submit floor, five objects and four walls");
            require(original.textureUploads == 1, "scene must upload one shared texture");
            fps::core::Camera camera;
            camera.position.x = 2;
            camera.yaw = 0.3f;
            renderer.setCamera(camera);
            renderFrames(window, renderer, 8);
            require(!strict || original.validationEnabled, "strict test requires validation");
            require(!strict || original.synchronizationValidation,
                    "strict GPU acceptance requires synchronization validation");
            require(SDL_SetWindowSize(native, 800 + cycle * 32, 600), "native resize failed");
            SDL_Delay(100);
            renderer.requestResize();
            renderFrames(window, renderer, 8);
            require(renderer.statistics().swapchainRecreations > original.swapchainRecreations,
                    "resize must recreate the swapchain");
            require(SDL_MinimizeWindow(native), "native minimize failed");
            SDL_Delay(100);
            pump(window);
            require((SDL_GetWindowFlags(native) & SDL_WINDOW_MINIMIZED) != 0,
                    "native window did not minimize");
            require(!renderer.render(), "minimized window must skip rendering");
            require(SDL_RestoreWindow(native), "native restore failed");
            SDL_Delay(100);
            renderer.requestResize();
            renderFrames(window, renderer, 8);
            renderer.finish();
            const auto final = renderer.statistics();
            require(final.presentedFrames > original.presentedFrames,
                    "restored window must resume presentation");
            require(final.validationErrors == 0 && final.validationWarnings == 0,
                    "GPU scenario reported validation errors/warnings");
            require(final.textureUploads == 1, "frames and resize must not re-upload the texture");
        }
        std::cout << "GPU clear/resize/minimize/restore/reinitialization checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
