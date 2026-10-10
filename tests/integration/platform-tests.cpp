#include "engine/core/application.hpp"
#include "engine/core/command-line.hpp"
#include "engine/platform/window.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

void require(bool condition, std::string_view description) {
    if (!condition) {
        throw std::runtime_error(std::string(description));
    }
}

void pushWindowEvent(SDL_EventType type, SDL_WindowID id, int width = 0, int height = 0) {
    SDL_Event event{};
    event.type = type;
    event.window.windowID = id;
    event.window.data1 = width;
    event.window.data2 = height;
    require(SDL_PushEvent(&event), "test event could not be enqueued");
}

void pushKey(SDL_WindowID id, SDL_Scancode key, bool down, bool repeat = false) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.windowID = id;
    event.key.scancode = key;
    event.key.repeat = repeat;
    require(SDL_PushEvent(&event), "test key could not be enqueued");
}

std::optional<fps::platform::WindowEvent> nextEvent(fps::platform::Window &window) {
    // SDL's poll sentinel ends a cycle. Events injected after it arrive on the next cycle,
    // just as the real application's next loop iteration polls them again.
    for (int cycle = 0; cycle < 4; ++cycle) {
        if (const auto event = window.pollEvent()) {
            return event;
        }
    }
    return std::nullopt;
}

} // namespace

int main() {
    try {
        try {
            fps::platform::Window invalid({"invalid", 0, 720});
            throw std::runtime_error("zero-sized window accepted");
        } catch (const std::invalid_argument &) {
        }
        {
            fps::platform::Window window({"window test", 640, 480});
            int count = 0;
            auto **windows = SDL_GetWindows(&count);
            require(windows && count == 1, "expected one live test window");
            const auto id = SDL_GetWindowID(windows[0]);
            require(SDL_SetWindowSize(windows[0], 800, 600), "native resize failed");
            SDL_free(windows);
            while (window.pollEvent()) {
            }
            pushWindowEvent(SDL_EVENT_WINDOW_RESIZED, id, 800, 600);
            const auto resized = nextEvent(window);
            require(resized && resized->type == fps::platform::WindowEventType::Resized &&
                        resized->width == 800 && resized->height == 600,
                    "resize event must preserve dimensions");
            const std::array events{
                std::pair{SDL_EVENT_WINDOW_FOCUS_LOST, fps::platform::WindowEventType::FocusLost},
                std::pair{SDL_EVENT_WINDOW_FOCUS_GAINED,
                          fps::platform::WindowEventType::FocusGained},
                std::pair{SDL_EVENT_WINDOW_MINIMIZED, fps::platform::WindowEventType::Minimized},
                std::pair{SDL_EVENT_WINDOW_RESTORED, fps::platform::WindowEventType::Restored},
                std::pair{SDL_EVENT_WINDOW_CLOSE_REQUESTED, fps::platform::WindowEventType::Quit}};
            for (const auto &[native, expected] : events) {
                pushWindowEvent(native, id);
                const auto translated = nextEvent(window);
                require(
                    translated && translated->type == expected,
                    "window event translation failed: native=" + std::to_string(native) +
                        " translated=" +
                        (translated ? std::to_string(static_cast<int>(translated->type)) : "none"));
            }
            pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_GAINED, id);
            nextEvent(window);
            SDL_Event wheel{};
            wheel.type = SDL_EVENT_MOUSE_WHEEL;
            wheel.wheel.windowID = id;
            wheel.wheel.y = 2;
            wheel.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
            require(SDL_PushEvent(&wheel), "wheel could not be enqueued");
            const auto scrolled = nextEvent(window);
            require(scrolled && scrolled->type == fps::platform::WindowEventType::MouseWheel &&
                        scrolled->wheelY == -2,
                    "wheel translation must normalize flipped scrolling");
            window.beginFrame();
            pushKey(id, SDL_SCANCODE_W, true);
            nextEvent(window);
            require(window.input().moveY() == 1, "native key must reach movement action");
            window.beginFrame();
            pushKey(id, SDL_SCANCODE_W, true, true);
            nextEvent(window);
            require(!window.input().action(fps::core::InputAction::MoveForward).pressed,
                    "native key repeat must not create a new press");
            const bool captureSupported = window.setMouseCaptured(true);
            require(window.mouseCaptured() == captureSupported,
                    "capture failure must not claim capture");
            SDL_Event mouse{};
            mouse.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            mouse.button.windowID = id;
            mouse.button.button = SDL_BUTTON_LEFT;
            require(SDL_PushEvent(&mouse), "mouse button could not be enqueued");
            nextEvent(window);
            require(window.input().action(fps::core::InputAction::Fire).held,
                    "native mouse button must reach fire action");
            SDL_Event motion{};
            motion.type = SDL_EVENT_MOUSE_MOTION;
            motion.motion.windowID = id;
            motion.motion.xrel = 5;
            motion.motion.yrel = -3;
            require(SDL_PushEvent(&motion), "mouse motion could not be enqueued");
            nextEvent(window);
            require(window.input().mouseX() == (captureSupported ? 5.0f : 0.0f),
                    "relative motion must be delivered only while captured");
            pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_LOST, id);
            nextEvent(window);
            require(window.input().moveY() == 0 && !window.mouseCaptured() &&
                        !window.input().action(fps::core::InputAction::Fire).held &&
                        window.input().mouseX() == 0,
                    "native focus loss must clear actions and release capture");
            pushKey(id, SDL_SCANCODE_W, true);
            nextEvent(window);
            require(window.input().moveY() == 0, "unfocused native keys must be ignored");
            pushWindowEvent(SDL_EVENT_WINDOW_FOCUS_GAINED, id);
            nextEvent(window);
            require(window.input().moveY() == 0 && !window.mouseCaptured(),
                    "focus regain must not restore held input or capture");
            pushKey(id + 1, SDL_SCANCODE_W, true);
            nextEvent(window);
            require(window.input().moveY() == 0, "another window's keys must be ignored");
            pushKey(id, SDL_SCANCODE_TAB, true);
            const auto capture = nextEvent(window);
            require(capture &&
                        (capture->type == fps::platform::WindowEventType::CaptureChanged ||
                         capture->type == fps::platform::WindowEventType::CaptureUnavailable),
                    "Tab must report capture state or driver unavailability");
            const bool capturedAfterPress = window.mouseCaptured();
            pushKey(id, SDL_SCANCODE_TAB, true);
            require(!nextEvent(window) && window.mouseCaptured() == capturedAfterPress,
                    "duplicate non-repeat Tab down must not toggle capture twice");
            window.beginFrame();
            pushKey(id, SDL_SCANCODE_TAB, true, true);
            require(!nextEvent(window) && window.mouseCaptured() == capturedAfterPress,
                    "held Tab across frames must not toggle capture again");
            pushKey(id, SDL_SCANCODE_TAB, false);
            nextEvent(window);
            pushKey(id, SDL_SCANCODE_TAB, true);
            const auto nextPress = nextEvent(window);
            require(nextPress &&
                        nextPress->type == fps::platform::WindowEventType::CaptureChanged &&
                        !window.mouseCaptured(),
                    "a released-and-pressed Tab must toggle capture off");
            pushKey(id, SDL_SCANCODE_TAB, false);
            nextEvent(window);
            pushKey(id, SDL_SCANCODE_ESCAPE, true);
            nextEvent(window);
            require(!window.mouseCaptured(), "Escape must release capture");
            pushWindowEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED, id + 1);
            require(!nextEvent(window), "another window's close must not close this one");
            SDL_Event quit{};
            quit.type = SDL_EVENT_QUIT;
            require(SDL_PushEvent(&quit), "quit could not be enqueued");
            const auto event = nextEvent(window);
            require(event && event->type == fps::platform::WindowEventType::Quit,
                    "global quit must be translated");
        }
        require(SDL_WasInit(SDL_INIT_VIDEO) == 0, "window destruction must release video");
        fps::core::ApplicationOptions options;
        options.frameLimit = 1;
        options.render = false;
        fps::core::runApplication(options);
        fps::core::runApplication(options);
        {
            // Display modes (ADR 0053), in a window of their own because a mode switch queues
            // window events asynchronously. A refused switch keeps the mode; windowed always
            // returns.
            fps::platform::Window modeWindow({"display mode test", 320, 240});
            require(modeWindow.displayMode() == fps::platform::DisplayMode::Windowed &&
                        modeWindow.setDisplayMode(fps::platform::DisplayMode::Windowed),
                    "windows start windowed");
            for (const auto mode :
                 {fps::platform::DisplayMode::Borderless, fps::platform::DisplayMode::Fullscreen}) {
                const bool switched = modeWindow.setDisplayMode(mode);
                require(modeWindow.displayMode() ==
                            (switched ? mode : fps::platform::DisplayMode::Windowed),
                        "a failed display mode switch must keep the current mode");
                require(modeWindow.setDisplayMode(fps::platform::DisplayMode::Windowed) &&
                            modeWindow.displayMode() == fps::platform::DisplayMode::Windowed,
                        "returning to windowed must succeed");
            }
        }
        require(SDL_WasInit(SDL_INIT_VIDEO) == 0, "repeated applications must release video");
        std::cout << "Platform lifecycle and event checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
