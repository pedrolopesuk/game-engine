#pragma once

#include "engine/core/input.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace fps::platform {

// Engine-owned filesystem path to runtime assets/shaders; independent of working directory.
std::filesystem::path executableDirectory();

namespace detail {
struct WindowAccess;
}

struct WindowConfig {
    std::string title = "FPS Engine - SDL3 shell (renderer next)";
    int width = 1280;
    int height = 720;
    bool vulkan = false;
};

enum class WindowEventType {
    Quit,
    Resized,
    FocusGained,
    FocusLost,
    Minimized,
    Restored,
    CaptureChanged,
    CaptureUnavailable
};

struct WindowEvent {
    WindowEventType type;
    int width = 0;
    int height = 0;
};

// Single application window/event-queue owner. Construct, poll, and destroy on the main thread.
// Each owner balances its SDL video reference, including failed initialization paths.
// SDL handles/events never cross the public boundary. Vulkan windows reserve a Vulkan-capable
// surface; the renderer separately owns the actual instance/device/swapchain.
class Window {
  public:
    explicit Window(const WindowConfig &config,
                    core::InputBindings bindings = core::defaultInputBindings());
    ~Window();
    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;

    // nullopt ends this poll cycle. Call again in the next loop to pump newly arrived events.
    std::optional<WindowEvent> pollEvent();
    void beginFrame();
    const core::InputState &input() const;
    // Capture is opt-in and requires focus. A false result leaves the requested change unapplied.
    // Focus loss/minimize explicitly releases mode; gaining focus never restores it automatically.
    bool setMouseCaptured(bool captured);
    bool mouseCaptured() const;
    void setTitle(std::string_view title);
    void idle();

  private:
    friend struct detail::WindowAccess;
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fps::platform
