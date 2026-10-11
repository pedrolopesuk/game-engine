#pragma once

// Implementation-only bridge for the Vulkan backend/tests. Never include from gameplay APIs.
struct SDL_Window;

namespace fps::platform {
class Window;

namespace detail {
struct WindowAccess {
    static SDL_Window *sdlWindow(Window &window);
    // Secondary window by id (0 = main); nullptr when the id is unknown.
    static SDL_Window *sdlWindow(Window &window, unsigned id);
};
} // namespace detail
} // namespace fps::platform
