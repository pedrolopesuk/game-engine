#pragma once

#include "engine/core/input.hpp"
#include "engine/input/input-events.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace fps::platform {

// Engine-owned filesystem path to runtime assets/shaders; independent of working directory.
std::filesystem::path executableDirectory();
// Value of an environment variable, or nullopt when it is not set.
std::optional<std::string> environmentVariable(const char *name);

namespace detail {
struct WindowAccess;
}

struct WindowConfig {
    std::string title = "FPS Engine - SDL3 shell (renderer next)";
    int width = 1280;
    int height = 720;
    bool vulkan = false;
};

// How the window occupies the display (ADR 0053).
enum class DisplayMode {
    Windowed,
    // Borderless window covering the whole display it is on.
    Borderless,
    // Desktop fullscreen at the display's current video mode (no mode switch).
    Fullscreen
};

enum class WindowEventType {
    Quit,
    Resized,
    FocusGained,
    FocusLost,
    Minimized,
    Restored,
    CaptureChanged,
    CaptureUnavailable,
    MouseWheel
};

struct WindowEvent {
    WindowEventType type;
    int width = 0;
    int height = 0;
    float wheelX = 0;
    float wheelY = 0;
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
    // Editor tooling: move the OS cursor to window-relative logical coordinates. Ignored while
    // the mouse is captured or the window is unfocused. Returns whether the cursor moved.
    bool warpMouse(float x, float y);
    // Editor tooling: hide/show the OS cursor (e.g. during an infinite numeric-field drag).
    void setCursorVisible(bool visible);
    // Client area in physical pixels (the swapchain size) and the pointer inside it in the same
    // pixels; the pointer is nullopt while the window is unfocused or the mouse is captured.
    // Used by the game UI, which is laid out in pixels (ADR 0055).
    std::pair<int, int> pixelSize() const;
    std::optional<std::pair<float, float>> pointerPosition() const;
    void setTitle(std::string_view title);
    // Switches between windowed, borderless and fullscreen. Leaving windowed remembers the
    // window's position and size and returning restores them. Returns false and keeps the
    // current mode when the platform refuses. The swapchain follows through the Resized event.
    bool setDisplayMode(DisplayMode mode);
    DisplayMode displayMode() const;
    void idle();
    // Editor/tooling hook for raw SDL key events (keycode, pressed). Cleared by passing nullptr.
    // State (InputState) remains engine-typed; this only exposes key transitions for UI plumbing.
    using KeySink = void (*)(void *context, std::uint32_t keycode, bool pressed);
    void setKeySink(KeySink sink, void *context);

    // Optional sink that receives engine-owned input events (keyboard, mouse, gamepad, focus)
    // for the data-driven input framework. Emits one event per SDL event processed, even
    // for events the legacy InputState also consumes. Set to nullptr to disable.
    using InputEventSink = void (*)(void *context, const input::InputEvent &event);
    void setInputEventSink(InputEventSink sink, void *context);
    // Convenience: set focus on an external consumer (e.g. InputManager) when the Window
    // processes focus-gain/loss events.
    void setFocusSink(void (*sink)(void *context, bool focused), void *context);

  private:
    friend struct detail::WindowAccess;
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fps::platform
