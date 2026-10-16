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
#include <vector>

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

// Identifies a window owned by a `Window`. 0 is always the main window; secondary windows created
// with `createWindow` get a non-zero id that is never reused while the owner lives (ADR 0060).
using WindowId = std::uint32_t;
inline constexpr WindowId mainWindowId = 0;

enum class WindowEventType {
    Quit,
    Resized,
    FocusGained,
    FocusLost,
    Minimized,
    Restored,
    CaptureChanged,
    CaptureUnavailable,
    MouseWheel,
    // The user asked to close a secondary window (title bar X, Alt+F4). The window stays open
    // until the owner calls destroyWindow. The main window reports Quit instead.
    CloseRequested,
    // The window moved; x/y in `width`/`height` are its new desktop position.
    Moved,
    // The window now sits on a display with a different content scale.
    DisplayScaleChanged,
    // Characters typed (UTF-8 in `text`), and editing keys for text fields (`textKey`, `shift`).
    TextInput,
    TextKeyDown
};

// Editing keys for text entry, translated from the platform keys so no platform types leave the
// window layer.
enum class TextKey {
    None,
    Backspace,
    Delete,
    Home,
    End,
    Left,
    Right,
    Enter,
    SelectAll,
    Copy,
    Cut,
    Paste
};

struct WindowEvent {
    WindowEventType type;
    int width = 0;
    int height = 0;
    float wheelX = 0;
    float wheelY = 0;
    // Which window the event belongs to; mainWindowId for every event of the main window.
    WindowId window = mainWindowId;
    std::string text;                // TextInput: UTF-8 characters
    TextKey textKey = TextKey::None; // TextKeyDown
    bool shift = false;              // TextKeyDown: Shift held
};

// A secondary top-level OS window (editor asset editors, ImGui platform viewports). The window is
// Vulkan-capable; the renderer attaches a UI-only swapchain to it.
struct SecondaryWindowConfig {
    std::string title;
    int x = 0;
    int y = 0;
    int width = 800;
    int height = 600;
    // False lets the OS pick the position.
    bool hasPosition = false;
    // Title bar, border and system buttons (minimize/maximize/close).
    bool decorated = true;
    // False hides the window from the taskbar and Alt+Tab (tooltips, popups).
    bool taskbarIcon = true;
    bool alwaysOnTop = false;
    // False shows the window without stealing keyboard focus.
    bool focusOnShow = true;
    // Owned by the main window (stays above it, minimizes with it). False makes a free-standing
    // top-level window.
    bool ownedByMain = false;
    bool resizable = true;
    // False creates the window hidden; call showWindow once position, size and title are set.
    bool showOnCreate = true;
};

// One desktop display. Coordinates are desktop pixels; `contentScale` is the DPI scale (1 = 96).
struct MonitorInfo {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    int workX = 0;
    int workY = 0;
    int workWidth = 0;
    int workHeight = 0;
    float contentScale = 1;
    bool primary = false;
};

// Pointer button bits in PointerState::buttons.
inline constexpr std::uint32_t pointerLeft = 1;
inline constexpr std::uint32_t pointerRight = 2;
inline constexpr std::uint32_t pointerMiddle = 4;

// Desktop-space pointer for editor tooling that spans several windows.
struct PointerState {
    float x = 0;
    float y = 0;
    std::uint32_t buttons = 0;
    // The window of this application under the pointer, nullopt over other applications.
    std::optional<WindowId> hovered;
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

    // --- Secondary windows (ADR 0060). All calls use mainWindowId (0) for the main window; an
    // unknown id is ignored (setters), returns false/zero (getters). Positions are desktop pixels
    // of the window's client area top-left, sizes are logical client sizes.
    WindowId createWindow(const SecondaryWindowConfig &config);
    void destroyWindow(WindowId id);
    bool hasWindow(WindowId id) const;
    void setWindowTitle(WindowId id, std::string_view title);
    void setWindowPosition(WindowId id, int x, int y);
    std::pair<int, int> windowPosition(WindowId id) const;
    void setWindowSize(WindowId id, int width, int height);
    std::pair<int, int> windowSize(WindowId id) const;
    std::pair<int, int> windowPixelSize(WindowId id) const;
    void showWindow(WindowId id, bool focus);
    void focusWindow(WindowId id);
    void raiseWindow(WindowId id);
    // Whether the window may take keyboard focus at all. Popup/tooltip host windows (ImGui's
    // NoFocusOnClick) set this false so hovering or clicking them never steals activation from
    // their owner (the editor window stays active while its dropdown is open). No-op elsewhere.
    void setWindowFocusable(WindowId id, bool focusable);
    bool windowFocused(WindowId id) const;
    bool windowMinimized(WindowId id) const;
    void setWindowOpacity(WindowId id, float opacity);
    // While true, mouse input passes through the window to whatever is underneath (a window being
    // dragged by the editor UI while the pointer peeks behind it). Windows only; a no-op elsewhere.
    void setWindowInputTransparent(WindowId id, bool transparent);
    // DPI scale of the display the window is on (1 = 96 DPI).
    float windowDisplayScale(WindowId id) const;
    // The window that currently has keyboard focus, nullopt when another application has it.
    std::optional<WindowId> focusedWindow() const;
    PointerState pointerState() const;
    // Keeps receiving pointer position/buttons while a button is held outside every window.
    void capturePointer(bool captured);
    // Moves the OS cursor to desktop coordinates (infinite-drag wrap in any window).
    bool warpPointer(float x, float y);
    std::vector<MonitorInfo> monitors() const;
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
