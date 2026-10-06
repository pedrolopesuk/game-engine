#include "engine/platform/window.hpp"
#include "engine/platform/window-native.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <stdexcept>
#include <string>

namespace fps::platform {

namespace {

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

struct VideoSession {
    VideoSession() {
        SDL_SetMainReady();
        if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
            throw std::runtime_error(std::string("platform video initialization failed: ") +
                                     SDL_GetError() + "; check the desktop session/video driver");
        }
    }

    ~VideoSession() {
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

    Impl(const WindowConfig &config, core::InputBindings bindings) : input(bindings) {
        const auto flags = SDL_WINDOW_RESIZABLE | (config.vulkan ? SDL_WINDOW_VULKAN : 0);
        window = SDL_CreateWindow(config.title.c_str(), config.width, config.height, flags);
        if (!window) {
            const std::string error = SDL_GetError();
            throw std::runtime_error(
                "platform window creation failed: " + error +
                "; check the desktop/video driver; --no-render runs the shell");
        }
        input.setFocused((SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0);
    }

    ~Impl() {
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

std::optional<WindowEvent> Window::pollEvent() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) {
            return WindowEvent{WindowEventType::Quit};
        }
        const auto id = SDL_GetWindowID(impl->window);
        if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.windowID == id) {
            const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f;
            return WindowEvent{WindowEventType::MouseWheel, 0, 0, event.wheel.x * direction,
                               event.wheel.y * direction};
        }
        if ((event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) &&
            event.key.windowID == id) {
            if (impl->keySink && event.key.key != 0) {
                impl->keySink(impl->keyContext, event.key.key, event.type == SDL_EVENT_KEY_DOWN);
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
            if (const auto button = mouseButton(event.button.button)) {
                impl->input.setButton(*button, event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
            }
            continue;
        }
        if (event.type == SDL_EVENT_MOUSE_MOTION && event.motion.windowID == id) {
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
            return WindowEvent{WindowEventType::FocusGained};
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            impl->input.setFocused(false);
            impl->captureToggleHeld = false;
            if (!setMouseCaptured(false)) {
                throw std::runtime_error(std::string("platform mouse release failed: ") +
                                         SDL_GetError());
            }
            return WindowEvent{WindowEventType::FocusLost};
        case SDL_EVENT_WINDOW_MINIMIZED:
            impl->input.setFocused(false);
            impl->captureToggleHeld = false;
            if (!setMouseCaptured(false)) {
                throw std::runtime_error(std::string("platform mouse release failed: ") +
                                         SDL_GetError());
            }
            return WindowEvent{WindowEventType::Minimized};
        case SDL_EVENT_WINDOW_RESTORED:
            return WindowEvent{WindowEventType::Restored};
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

void Window::setTitle(std::string_view title) {
    if (!SDL_SetWindowTitle(impl->window, std::string(title).c_str())) {
        throw std::runtime_error(std::string("platform window title update failed: ") +
                                 SDL_GetError());
    }
}

void Window::idle() {
    SDL_Delay(16);
}

SDL_Window *detail::WindowAccess::sdlWindow(Window &window) {
    return window.impl->window;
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
