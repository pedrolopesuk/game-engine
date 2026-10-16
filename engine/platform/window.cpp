#include "engine/platform/window.hpp"
#include "engine/platform/window-native.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <stdexcept>
#include <string>
#include <unordered_map>

namespace fps::platform {

namespace {

// Editing key for text entry, or nullopt for keys the window layer does not translate.
std::optional<TextKey> textKeyFor(SDL_Keycode key, SDL_Keymod mod) {
    const bool ctrl = (mod & SDL_KMOD_CTRL) != 0;
    switch (key) {
    case SDLK_BACKSPACE:
        return TextKey::Backspace;
    case SDLK_DELETE:
        return TextKey::Delete;
    case SDLK_HOME:
        return TextKey::Home;
    case SDLK_END:
        return TextKey::End;
    case SDLK_LEFT:
        return TextKey::Left;
    case SDLK_RIGHT:
        return TextKey::Right;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        return TextKey::Enter;
    case SDLK_A:
        return ctrl ? std::optional<TextKey>(TextKey::SelectAll) : std::nullopt;
    case SDLK_C:
        return ctrl ? std::optional<TextKey>(TextKey::Copy) : std::nullopt;
    case SDLK_X:
        return ctrl ? std::optional<TextKey>(TextKey::Cut) : std::nullopt;
    case SDLK_V:
        return ctrl ? std::optional<TextKey>(TextKey::Paste) : std::nullopt;
    default:
        return std::nullopt;
    }
}

std::optional<core::InputButton> keyboardButton(SDL_Scancode code) {
    if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z) {
        return static_cast<core::InputButton>(code - SDL_SCANCODE_A);
    }
    switch (code) {
    case SDL_SCANCODE_SPACE:
        return core::InputButton::Space;
    case SDL_SCANCODE_LSHIFT:
        return core::InputButton::LeftShift;
    case SDL_SCANCODE_LCTRL:
        return core::InputButton::LeftControl;
    default:
        return std::nullopt;
    }
}

std::optional<core::InputButton> mouseButton(Uint8 button) {
    switch (button) {
    case SDL_BUTTON_LEFT:
        return core::InputButton::MouseLeft;
    case SDL_BUTTON_RIGHT:
        return core::InputButton::MouseRight;
    case SDL_BUTTON_MIDDLE:
        return core::InputButton::MouseMiddle;
    default:
        return std::nullopt;
    }
}

// Translate SDL modifier state to engine modifier bit flags.
unsigned sdlModifiersToEngine(SDL_Keymod mod) {
    unsigned result = 0;
    if (mod & SDL_KMOD_LCTRL)
        result |= static_cast<unsigned>(input::Modifier::LeftCtrl);
    if (mod & SDL_KMOD_RCTRL)
        result |= static_cast<unsigned>(input::Modifier::RightCtrl);
    if (mod & SDL_KMOD_LSHIFT)
        result |= static_cast<unsigned>(input::Modifier::LeftShift);
    if (mod & SDL_KMOD_RSHIFT)
        result |= static_cast<unsigned>(input::Modifier::RightShift);
    if (mod & SDL_KMOD_LALT)
        result |= static_cast<unsigned>(input::Modifier::LeftAlt);
    if (mod & SDL_KMOD_RALT)
        result |= static_cast<unsigned>(input::Modifier::RightAlt);
    if (mod & (SDL_KMOD_LCTRL | SDL_KMOD_RCTRL))
        result |= static_cast<unsigned>(input::Modifier::Ctrl);
    if (mod & (SDL_KMOD_LSHIFT | SDL_KMOD_RSHIFT))
        result |= static_cast<unsigned>(input::Modifier::Shift);
    if (mod & (SDL_KMOD_LALT | SDL_KMOD_RALT))
        result |= static_cast<unsigned>(input::Modifier::Alt);
    return result;
}

// Map SDL gamepad button to engine GamepadButton.
std::optional<input::GamepadButton> gamepadButtonFromSDL(SDL_GamepadButton sdlButton) {
    using namespace input;
    switch (sdlButton) {
    case SDL_GAMEPAD_BUTTON_SOUTH:
        return GamepadButton::South;
    case SDL_GAMEPAD_BUTTON_EAST:
        return GamepadButton::East;
    case SDL_GAMEPAD_BUTTON_WEST:
        return GamepadButton::West;
    case SDL_GAMEPAD_BUTTON_NORTH:
        return GamepadButton::North;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        return GamepadButton::LeftShoulder;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        return GamepadButton::RightShoulder;
    case SDL_GAMEPAD_BUTTON_START:
        return GamepadButton::Start;
    case SDL_GAMEPAD_BUTTON_BACK:
        return GamepadButton::Back;
    case SDL_GAMEPAD_BUTTON_GUIDE:
        return GamepadButton::Guide;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:
        return GamepadButton::LeftStick;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
        return GamepadButton::RightStick;
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
        return GamepadButton::DPadUp;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        return GamepadButton::DPadDown;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        return GamepadButton::DPadLeft;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        return GamepadButton::DPadRight;
    default:
        return std::nullopt;
    }
}

// Map SDL gamepad axis to engine GamepadAxis.
std::optional<input::GamepadAxis> gamepadAxisFromSDL(SDL_GamepadAxis sdlAxis) {
    using namespace input;
    switch (sdlAxis) {
    case SDL_GAMEPAD_AXIS_LEFTX:
        return GamepadAxis::LeftX;
    case SDL_GAMEPAD_AXIS_LEFTY:
        return GamepadAxis::LeftY;
    case SDL_GAMEPAD_AXIS_RIGHTX:
        return GamepadAxis::RightX;
    case SDL_GAMEPAD_AXIS_RIGHTY:
        return GamepadAxis::RightY;
    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
        return GamepadAxis::LeftTrigger;
    case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
        return GamepadAxis::RightTrigger;
    default:
        return std::nullopt;
    }
}

// Normalizes a raw SDL axis value: sticks -1..1, triggers 0..1.
float normalizeAxisValue(SDL_GamepadAxis sdlAxis, Sint16 raw) {
    if (sdlAxis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || sdlAxis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
        return static_cast<float>(raw) / 32767.0f;
    }
    if (raw < 0)
        return static_cast<float>(raw) / 32768.0f;
    return static_cast<float>(raw) / 32767.0f;
}

struct VideoSession {
    bool gamepad = false;

    VideoSession() {
        SDL_SetMainReady();
        if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
            throw std::runtime_error(std::string("platform video initialization failed: ") +
                                     SDL_GetError() + "; check the desktop session/video driver");
        }
        // Gamepads are optional: keyboard/mouse play must keep working without the subsystem.
        gamepad = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    }

    ~VideoSession() {
        if (gamepad)
            SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
};

} // namespace

struct Window::Impl {
    VideoSession video;
    SDL_Window *window = nullptr;
    core::InputState input;
    bool captureToggleHeld = false;
    Window::KeySink keySink = nullptr;
    void *keyContext = nullptr;
    Window::InputEventSink eventSink = nullptr;
    void *eventContext = nullptr;
    void (*focusSink)(void *, bool) = nullptr;
    void *focusContext = nullptr;
    std::unordered_map<SDL_JoystickID, SDL_Gamepad *> gamepads;
    // Secondary windows keyed by their SDL window id (the public WindowId).
    std::unordered_map<SDL_WindowID, SDL_Window *> secondary;

    // Public id of the window an SDL event belongs to; nullopt for windows we do not own.
    std::optional<WindowId> idOf(SDL_WindowID sdl) const {
        if (sdl == SDL_GetWindowID(window))
            return mainWindowId;
        if (secondary.contains(sdl))
            return static_cast<WindowId>(sdl);
        return std::nullopt;
    }
    SDL_Window *find(WindowId id) const {
        if (id == mainWindowId)
            return window;
        const auto found = secondary.find(id);
        return found == secondary.end() ? nullptr : found->second;
    }
    DisplayMode displayMode = DisplayMode::Windowed;
    bool hasWindowedRect = false;
    int windowedX = 0, windowedY = 0, windowedWidth = 0, windowedHeight = 0;

    Impl(const WindowConfig &config, core::InputBindings bindings) : input(bindings) {
        const auto flags = SDL_WINDOW_RESIZABLE | (config.vulkan ? SDL_WINDOW_VULKAN : 0);
        window = SDL_CreateWindow(config.title.c_str(), config.width, config.height, flags);
        if (!window) {
            const std::string error = SDL_GetError();
            throw std::runtime_error(
                "platform window creation failed: " + error +
                "; check the desktop/video driver; --no-render runs the shell");
        }
        SDL_StartTextInput(window); // characters arrive as TextInput events (UTF-8)
        input.setFocused((SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0);
    }

    ~Impl() {
        for (auto &[_, gp] : gamepads)
            SDL_CloseGamepad(gp);
        for (auto &[_, child] : secondary)
            SDL_DestroyWindow(child);
        SDL_DestroyWindow(window);
    }
};

Window::Window(const WindowConfig &config, core::InputBindings bindings) {
    if (config.width <= 0 || config.height <= 0) {
        throw std::invalid_argument("platform window dimensions must be positive");
    }
    impl = std::make_unique<Impl>(config, bindings);
}

Window::~Window() = default;

void Window::setKeySink(KeySink sink, void *context) {
    impl->keySink = sink;
    impl->keyContext = context;
}

void Window::setInputEventSink(InputEventSink sink, void *context) {
    impl->eventSink = sink;
    impl->eventContext = context;
}

void Window::setFocusSink(void (*sink)(void *, bool), void *context) {
    impl->focusSink = sink;
    impl->focusContext = context;
}

std::optional<WindowEvent> Window::pollEvent() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) {
            return WindowEvent{WindowEventType::Quit};
        }
        const auto id = SDL_GetWindowID(impl->window);
        // Secondary windows: keys reach the key sink (focused-window shortcuts and text entry),
        // wheel and window events are reported with their window id. Pointer position and buttons
        // are polled through pointerState().
        if (const auto secondaryWindow = [&]() -> std::optional<WindowId> {
                SDL_WindowID source = 0;
                if (event.type == SDL_EVENT_MOUSE_WHEEL)
                    source = event.wheel.windowID;
                else if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP)
                    source = event.key.windowID;
                else if (event.type >= SDL_EVENT_WINDOW_FIRST &&
                         event.type <= SDL_EVENT_WINDOW_LAST)
                    source = event.window.windowID;
                else
                    return std::nullopt;
                if (source == id || !impl->secondary.contains(source))
                    return std::nullopt;
                return static_cast<WindowId>(source);
            }()) {
            const WindowId child = *secondaryWindow;
            switch (event.type) {
            case SDL_EVENT_MOUSE_WHEEL: {
                const float direction =
                    event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f;
                return WindowEvent{WindowEventType::MouseWheel, 0,    0, event.wheel.x * direction,
                                   event.wheel.y * direction,   child};
            }
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
                if (impl->keySink && event.key.key != 0)
                    impl->keySink(impl->keyContext, event.key.key,
                                  event.type == SDL_EVENT_KEY_DOWN);
                continue;
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                return WindowEvent{WindowEventType::CloseRequested, 0, 0, 0, 0, child};
            case SDL_EVENT_WINDOW_RESIZED:
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                return WindowEvent{
                    WindowEventType::Resized, event.window.data1, event.window.data2, 0, 0, child};
            case SDL_EVENT_WINDOW_MOVED:
                return WindowEvent{
                    WindowEventType::Moved, event.window.data1, event.window.data2, 0, 0, child};
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                return WindowEvent{WindowEventType::FocusGained, 0, 0, 0, 0, child};
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                return WindowEvent{WindowEventType::FocusLost, 0, 0, 0, 0, child};
            case SDL_EVENT_WINDOW_MINIMIZED:
                return WindowEvent{WindowEventType::Minimized, 0, 0, 0, 0, child};
            case SDL_EVENT_WINDOW_RESTORED:
                return WindowEvent{WindowEventType::Restored, 0, 0, 0, 0, child};
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
                return WindowEvent{WindowEventType::DisplayScaleChanged, 0, 0, 0, 0, child};
            default:
                continue;
            }
        }

        // --- Gamepad device hotplug ---
        if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
            const SDL_JoystickID instanceId = event.gdevice.which;
            const char *name = SDL_GetGamepadNameForID(instanceId);
            const std::string gpName = name ? name : "Unknown Gamepad";
            SDL_Gamepad *gp = SDL_OpenGamepad(instanceId);
            if (gp)
                impl->gamepads[instanceId] = gp;
            if (impl->eventSink)
                impl->eventSink(
                    impl->eventContext,
                    input::GamepadDeviceEvent{static_cast<int>(instanceId), true, gpName});
            continue;
        }
        if (event.type == SDL_EVENT_GAMEPAD_REMOVED) {
            const SDL_JoystickID instanceId = event.gdevice.which;
            const char *name = SDL_GetGamepadNameForID(instanceId);
            const std::string gpName = name ? name : "Unknown Gamepad";
            auto it = impl->gamepads.find(instanceId);
            if (it != impl->gamepads.end()) {
                SDL_CloseGamepad(it->second);
                impl->gamepads.erase(it);
            }
            if (impl->eventSink)
                impl->eventSink(
                    impl->eventContext,
                    input::GamepadDeviceEvent{static_cast<int>(instanceId), false, gpName});
            continue;
        }

        // --- Gamepad button ---
        if ((event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
             event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) &&
            impl->eventSink) {
            const auto button =
                gamepadButtonFromSDL(static_cast<SDL_GamepadButton>(event.gbutton.button));
            if (button)
                impl->eventSink(impl->eventContext,
                                input::GamepadButtonEvent{static_cast<int>(event.gbutton.which),
                                                          *button, event.gbutton.down});
            continue;
        }

        // --- Gamepad axis ---
        if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && impl->eventSink) {
            const auto axis = gamepadAxisFromSDL(static_cast<SDL_GamepadAxis>(event.gaxis.axis));
            if (axis) {
                const float value = normalizeAxisValue(
                    static_cast<SDL_GamepadAxis>(event.gaxis.axis), event.gaxis.value);
                impl->eventSink(
                    impl->eventContext,
                    input::GamepadAxisEvent{static_cast<int>(event.gaxis.which), *axis, value});
            }
            continue;
        }

        if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.windowID == id) {
            const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f;
            if (impl->eventSink)
                impl->eventSink(
                    impl->eventContext,
                    input::MouseWheelEvent{event.wheel.x * direction, event.wheel.y * direction});
            return WindowEvent{WindowEventType::MouseWheel, 0, 0, event.wheel.x * direction,
                               event.wheel.y * direction};
        }
        if (event.type == SDL_EVENT_TEXT_INPUT && event.text.windowID == id &&
            impl->input.focused()) {
            WindowEvent typed{WindowEventType::TextInput};
            typed.text = event.text.text ? event.text.text : "";
            return typed;
        }
        if ((event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) &&
            event.key.windowID == id) {
            // Emit engine InputEvent for the input framework (before any early-exit).
            if (impl->eventSink) {
                impl->eventSink(impl->eventContext,
                                input::KeyboardEvent{static_cast<int>(event.key.scancode),
                                                     event.type == SDL_EVENT_KEY_DOWN,
                                                     sdlModifiersToEngine(event.key.mod)});
            }
            if (impl->keySink && event.key.key != 0) {
                impl->keySink(impl->keyContext, event.key.key, event.type == SDL_EVENT_KEY_DOWN);
            }
            if (event.type == SDL_EVENT_KEY_DOWN && impl->input.focused()) {
                if (const auto key = textKeyFor(event.key.key, event.key.mod)) {
                    WindowEvent edit{WindowEventType::TextKeyDown};
                    edit.textKey = *key;
                    edit.shift = (event.key.mod & SDL_KMOD_SHIFT) != 0;
                    return edit;
                }
            }
            if (event.key.repeat || !impl->input.focused()) {
                continue;
            }
            if (event.key.scancode == SDL_SCANCODE_TAB) {
                if (event.type == SDL_EVENT_KEY_UP) {
                    impl->captureToggleHeld = false;
                    continue;
                }
                if (impl->captureToggleHeld) {
                    continue;
                }
                impl->captureToggleHeld = true;
                const bool success = setMouseCaptured(!mouseCaptured());
                return WindowEvent{success ? WindowEventType::CaptureChanged
                                           : WindowEventType::CaptureUnavailable};
            }
            // Re-capture while a game session wants the pointer: any click on/in the window when
            // capture was lost (Esc, focus churn) re-engages it, so gameplay keys keep working.
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_ESCAPE) {
                const bool success = setMouseCaptured(false);
                return WindowEvent{success ? WindowEventType::CaptureChanged
                                           : WindowEventType::CaptureUnavailable};
            }
            if (const auto button = keyboardButton(event.key.scancode)) {
                impl->input.setButton(*button, event.type == SDL_EVENT_KEY_DOWN);
            }
            continue;
        }
        if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
             event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
            event.button.windowID == id) {
            if (impl->eventSink)
                impl->eventSink(impl->eventContext,
                                input::MouseButtonEvent{static_cast<int>(event.button.button),
                                                        event.type == SDL_EVENT_MOUSE_BUTTON_DOWN});
            if (const auto button = mouseButton(event.button.button)) {
                impl->input.setButton(*button, event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
            }
            continue;
        }
        if (event.type == SDL_EVENT_MOUSE_MOTION && event.motion.windowID == id) {
            if (impl->eventSink)
                impl->eventSink(impl->eventContext,
                                input::MouseMotionEvent{static_cast<float>(event.motion.xrel),
                                                        static_cast<float>(event.motion.yrel),
                                                        mouseCaptured()});
            if (mouseCaptured()) {
                impl->input.addMouseMotion(event.motion.xrel, event.motion.yrel);
            }
            continue;
        }
        if (event.type < SDL_EVENT_WINDOW_FIRST || event.type > SDL_EVENT_WINDOW_LAST ||
            event.window.windowID != SDL_GetWindowID(impl->window)) {
            continue;
        }
        switch (event.type) {
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            return WindowEvent{WindowEventType::Quit};
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            return WindowEvent{WindowEventType::Resized, event.window.data1, event.window.data2};
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            impl->input.setFocused(true);
            if (impl->focusSink)
                impl->focusSink(impl->focusContext, true);
            if (impl->eventSink)
                impl->eventSink(impl->eventContext, input::FocusEvent{true});
            return WindowEvent{WindowEventType::FocusGained};
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            impl->input.setFocused(false);
            impl->captureToggleHeld = false;
            if (impl->focusSink)
                impl->focusSink(impl->focusContext, false);
            if (impl->eventSink)
                impl->eventSink(impl->eventContext, input::FocusEvent{false});
            if (!setMouseCaptured(false)) {
                throw std::runtime_error(std::string("platform mouse release failed: ") +
                                         SDL_GetError());
            }
            return WindowEvent{WindowEventType::FocusLost};
        case SDL_EVENT_WINDOW_MINIMIZED:
            impl->input.setFocused(false);
            impl->captureToggleHeld = false;
            if (impl->focusSink)
                impl->focusSink(impl->focusContext, false);
            if (impl->eventSink)
                impl->eventSink(impl->eventContext, input::FocusEvent{false});
            if (!setMouseCaptured(false)) {
                throw std::runtime_error(std::string("platform mouse release failed: ") +
                                         SDL_GetError());
            }
            return WindowEvent{WindowEventType::Minimized};
        case SDL_EVENT_WINDOW_RESTORED:
            return WindowEvent{WindowEventType::Restored};
        case SDL_EVENT_WINDOW_MOVED:
            return WindowEvent{WindowEventType::Moved, event.window.data1, event.window.data2};
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
            return WindowEvent{WindowEventType::DisplayScaleChanged};
        default:
            break;
        }
    }
    return std::nullopt;
}

void Window::beginFrame() {
    impl->input.beginFrame();
}

const core::InputState &Window::input() const {
    return impl->input;
}

bool Window::setMouseCaptured(bool captured) {
    if (captured && !impl->input.focused()) {
        return false;
    }
    return SDL_SetWindowRelativeMouseMode(impl->window, captured);
}

bool Window::mouseCaptured() const {
    return SDL_GetWindowRelativeMouseMode(impl->window);
}

bool Window::warpMouse(float x, float y) {
    if (mouseCaptured() || !impl->input.focused())
        return false;
    SDL_WarpMouseInWindow(impl->window, x, y);
    return true;
}

void Window::setCursorVisible(bool visible) {
    if (visible)
        SDL_ShowCursor();
    else
        SDL_HideCursor();
}

std::pair<int, int> Window::pixelSize() const {
    int width = 0, height = 0;
    SDL_GetWindowSizeInPixels(impl->window, &width, &height);
    return {width, height};
}

std::optional<std::pair<float, float>> Window::pointerPosition() const {
    if (!impl->input.focused() || mouseCaptured())
        return std::nullopt;
    float x = 0, y = 0;
    SDL_GetMouseState(&x, &y);
    int logicalWidth = 0, logicalHeight = 0;
    SDL_GetWindowSize(impl->window, &logicalWidth, &logicalHeight);
    const auto [pixelWidth, pixelHeight] = pixelSize();
    if (logicalWidth <= 0 || logicalHeight <= 0)
        return std::nullopt;
    return std::pair<float, float>{
        x * static_cast<float>(pixelWidth) / static_cast<float>(logicalWidth),
        y * static_cast<float>(pixelHeight) / static_cast<float>(logicalHeight)};
}

void Window::setTitle(std::string_view title) {
    if (!SDL_SetWindowTitle(impl->window, std::string(title).c_str())) {
        throw std::runtime_error(std::string("platform window title update failed: ") +
                                 SDL_GetError());
    }
}

WindowId Window::createWindow(const SecondaryWindowConfig &config) {
    if (config.width <= 0 || config.height <= 0)
        throw std::invalid_argument("platform window dimensions must be positive");
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, config.title.c_str());
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, config.width);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, config.height);
    if (config.hasPosition) {
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, config.x);
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, config.y);
    }
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_VULKAN_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, config.resizable);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_BORDERLESS_BOOLEAN, !config.decorated);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_UTILITY_BOOLEAN, !config.taskbarIcon);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_ALWAYS_ON_TOP_BOOLEAN, config.alwaysOnTop);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_HIDDEN_BOOLEAN, true);
    if (config.ownedByMain)
        SDL_SetPointerProperty(props, SDL_PROP_WINDOW_CREATE_PARENT_POINTER, impl->window);
    SDL_Window *created = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);
    if (!created) {
        throw std::runtime_error(std::string("platform secondary window creation failed: ") +
                                 SDL_GetError() + "; check the desktop/video driver");
    }
    const SDL_WindowID sdlId = SDL_GetWindowID(created);
    impl->secondary.emplace(sdlId, created);
    if (config.showOnCreate)
        showWindow(static_cast<WindowId>(sdlId), config.focusOnShow);
    return static_cast<WindowId>(sdlId);
}

void Window::destroyWindow(WindowId id) {
    if (id == mainWindowId)
        return;
    const auto found = impl->secondary.find(id);
    if (found == impl->secondary.end())
        return;
    SDL_DestroyWindow(found->second);
    impl->secondary.erase(found);
}

bool Window::hasWindow(WindowId id) const {
    return impl->find(id) != nullptr;
}

void Window::setWindowTitle(WindowId id, std::string_view title) {
    if (auto *window = impl->find(id))
        SDL_SetWindowTitle(window, std::string(title).c_str());
}

void Window::setWindowPosition(WindowId id, int x, int y) {
    if (auto *window = impl->find(id))
        SDL_SetWindowPosition(window, x, y);
}

std::pair<int, int> Window::windowPosition(WindowId id) const {
    int x = 0, y = 0;
    if (auto *window = impl->find(id))
        SDL_GetWindowPosition(window, &x, &y);
    return {x, y};
}

void Window::setWindowSize(WindowId id, int width, int height) {
    if (auto *window = impl->find(id); window && width > 0 && height > 0)
        SDL_SetWindowSize(window, width, height);
}

std::pair<int, int> Window::windowSize(WindowId id) const {
    int width = 0, height = 0;
    if (auto *window = impl->find(id))
        SDL_GetWindowSize(window, &width, &height);
    return {width, height};
}

std::pair<int, int> Window::windowPixelSize(WindowId id) const {
    int width = 0, height = 0;
    if (auto *window = impl->find(id))
        SDL_GetWindowSizeInPixels(window, &width, &height);
    return {width, height};
}

void Window::showWindow(WindowId id, bool focus) {
    auto *window = impl->find(id);
    if (!window)
        return;
#ifdef _WIN32
    if (!focus) {
        // Shown without activation so a tooltip or popup never steals the keyboard.
        if (auto *hwnd = static_cast<HWND>(SDL_GetPointerProperty(
                SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr))) {
            ::ShowWindow(hwnd, SW_SHOWNA);
            return;
        }
    }
#else
    (void)focus;
#endif
    SDL_ShowWindow(window);
}

void Window::focusWindow(WindowId id) {
    if (auto *window = impl->find(id))
        SDL_RaiseWindow(window);
}

void Window::setWindowFocusable(WindowId id, bool focusable) {
    if (auto *window = impl->find(id))
        SDL_SetWindowFocusable(window, focusable);
}

void Window::raiseWindow(WindowId id) {
    focusWindow(id);
}

bool Window::windowFocused(WindowId id) const {
    auto *window = impl->find(id);
    return window && (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
}

bool Window::windowMinimized(WindowId id) const {
    auto *window = impl->find(id);
    return window && (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0;
}

void Window::setWindowOpacity(WindowId id, float opacity) {
    if (auto *window = impl->find(id))
        SDL_SetWindowOpacity(window, opacity);
}

void Window::setWindowInputTransparent(WindowId id, bool transparent) {
#ifdef _WIN32
    auto *window = impl->find(id);
    if (!window)
        return;
    if (auto *hwnd = static_cast<HWND>(SDL_GetPointerProperty(
            SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr))) {
        const LONG_PTR style = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        const LONG_PTR wanted = transparent ? (style | WS_EX_TRANSPARENT)
                                            : (style & ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT));
        if (wanted != style)
            ::SetWindowLongPtrW(hwnd, GWL_EXSTYLE, wanted);
    }
#else
    (void)id;
    (void)transparent;
#endif
}

float Window::windowDisplayScale(WindowId id) const {
    auto *window = impl->find(id);
    const float scale = window ? SDL_GetWindowDisplayScale(window) : 0.f;
    return scale > 0 ? scale : 1.f;
}

std::optional<WindowId> Window::focusedWindow() const {
    auto *focus = SDL_GetKeyboardFocus();
    return focus ? impl->idOf(SDL_GetWindowID(focus)) : std::nullopt;
}

PointerState Window::pointerState() const {
    PointerState state;
    const auto buttons = SDL_GetGlobalMouseState(&state.x, &state.y);
    if (buttons & SDL_BUTTON_LMASK)
        state.buttons |= pointerLeft;
    if (buttons & SDL_BUTTON_RMASK)
        state.buttons |= pointerRight;
    if (buttons & SDL_BUTTON_MMASK)
        state.buttons |= pointerMiddle;
    if (auto *hovered = SDL_GetMouseFocus())
        state.hovered = impl->idOf(SDL_GetWindowID(hovered));
    return state;
}

void Window::capturePointer(bool captured) {
    SDL_CaptureMouse(captured);
}

bool Window::warpPointer(float x, float y) {
    if (mouseCaptured())
        return false;
    return SDL_WarpMouseGlobal(x, y);
}

std::vector<MonitorInfo> Window::monitors() const {
    std::vector<MonitorInfo> result;
    int count = 0;
    SDL_DisplayID *displays = SDL_GetDisplays(&count);
    if (!displays)
        return result;
    const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    for (int i = 0; i < count; ++i) {
        SDL_Rect bounds{}, usable{};
        if (!SDL_GetDisplayBounds(displays[i], &bounds))
            continue;
        if (!SDL_GetDisplayUsableBounds(displays[i], &usable))
            usable = bounds;
        MonitorInfo info;
        info.x = bounds.x;
        info.y = bounds.y;
        info.width = bounds.w;
        info.height = bounds.h;
        info.workX = usable.x;
        info.workY = usable.y;
        info.workWidth = usable.w;
        info.workHeight = usable.h;
        const float scale = SDL_GetDisplayContentScale(displays[i]);
        info.contentScale = scale > 0 ? scale : 1.f;
        info.primary = displays[i] == primary;
        result.push_back(info);
    }
    SDL_free(displays);
    return result;
}

bool Window::setDisplayMode(DisplayMode mode) {
    if (mode == impl->displayMode)
        return true;
    SDL_Window *window = impl->window;
    if (impl->displayMode == DisplayMode::Windowed) {
        SDL_GetWindowPosition(window, &impl->windowedX, &impl->windowedY);
        SDL_GetWindowSize(window, &impl->windowedWidth, &impl->windowedHeight);
        impl->hasWindowedRect = impl->windowedWidth > 0 && impl->windowedHeight > 0;
    }
    bool ok = true;
    switch (mode) {
    case DisplayMode::Windowed:
        ok = SDL_SetWindowFullscreen(window, false);
        if (ok) {
            SDL_SyncWindow(window);
            ok = SDL_SetWindowBordered(window, true);
        }
        if (ok && impl->hasWindowedRect) {
            SDL_SetWindowSize(window, impl->windowedWidth, impl->windowedHeight);
            SDL_SetWindowPosition(window, impl->windowedX, impl->windowedY);
        }
        break;
    case DisplayMode::Borderless: {
        ok = SDL_SetWindowFullscreen(window, false);
        SDL_Rect bounds{};
        if (ok) {
            SDL_SyncWindow(window);
            ok = SDL_GetDisplayBounds(SDL_GetDisplayForWindow(window), &bounds) &&
                 SDL_SetWindowBordered(window, false);
        }
        if (ok) {
            SDL_SetWindowPosition(window, bounds.x, bounds.y);
            SDL_SetWindowSize(window, bounds.w, bounds.h);
        }
        break;
    }
    case DisplayMode::Fullscreen:
        ok = SDL_SetWindowFullscreen(window, true);
        break;
    }
    if (ok)
        SDL_SyncWindow(window);
    if (!ok)
        return false;
    impl->displayMode = mode;
    return true;
}

DisplayMode Window::displayMode() const {
    return impl->displayMode;
}

void Window::idle() {
    SDL_Delay(16);
}

SDL_Window *detail::WindowAccess::sdlWindow(Window &window) {
    return window.impl->window;
}

SDL_Window *detail::WindowAccess::sdlWindow(Window &window, unsigned id) {
    return window.impl->find(id);
}

std::optional<std::string> environmentVariable(const char *name) {
    const char *value = SDL_getenv(name);
    if (!value)
        return std::nullopt;
    return std::string(value);
}

std::filesystem::path executableDirectory() {
    const auto *base = SDL_GetBasePath();
    if (!base) {
        throw std::runtime_error("platform cannot resolve executable directory");
    }
    std::u8string utf8;
    for (auto *character = base; *character; ++character) {
        utf8.push_back(static_cast<char8_t>(*character));
    }
    return std::filesystem::path(utf8);
}

} // namespace fps::platform
