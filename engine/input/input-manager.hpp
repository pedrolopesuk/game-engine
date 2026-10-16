#pragma once

// InputManager: data-driven input framework with context stack, device routing,
// gamepad hot-plug, rebinding persistence, dead-zone/trigger/modifier evaluation,
// and a debug dump. Produces core::InputState via a bridge for existing consumers.

#include "engine/core/log.hpp"
#include "engine/input/action-map.hpp"
#include "engine/input/input-events.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace fps::core {
class InputState;
class Log;
} // namespace fps::core

namespace fps::input {

using fps::core::Log;

inline constexpr int maxKeyCode = 256;
inline constexpr int maxMouseButtons = 8;
inline constexpr int maxGamepadButtons = 32;
inline constexpr int maxGamepadAxes = 6;

struct GamepadInfo {
    int deviceId = 0;
    std::string name;
};

// Tracks the live state of all input devices, updated from InputEvents.
class DeviceState {
  public:
    void reset();
    void apply(const KeyboardEvent &e);
    void apply(const MouseButtonEvent &e);
    void apply(const MouseMotionEvent &e);
    void apply(const MouseWheelEvent &e);
    void apply(const GamepadButtonEvent &e);
    void apply(const GamepadAxisEvent &e);
    void apply(const GamepadDeviceEvent &e);
    void apply(const FocusEvent &e);

    void setKey(int keyCode, bool down);
    [[nodiscard]] bool keyDown(int keyCode) const;
    [[nodiscard]] bool keyPressed(int keyCode) const;
    [[nodiscard]] bool keyReleased(int keyCode) const;
    void setModifiers(unsigned modifiers) {
        currentModifiers = modifiers;
    }
    [[nodiscard]] unsigned modifiers() const {
        return currentModifiers;
    }

    void setMouseButton(int button, bool down);
    [[nodiscard]] bool mouseButtonDown(int button) const;
    [[nodiscard]] bool mouseButtonPressed(int button) const;
    [[nodiscard]] bool mouseButtonReleased(int button) const;
    void addMouseMotion(float dx, float dy);
    [[nodiscard]] float mouseDeltaX() const;
    [[nodiscard]] float mouseDeltaY() const;
    [[nodiscard]] float mouseWheelDelta() const {
        return wheelY_;
    }

    struct GamepadState {
        std::string name;
        std::array<bool, maxGamepadButtons> buttons{};
        std::array<bool, maxGamepadButtons> buttonTransitions{}; // just-pressed this frame
        std::array<float, maxGamepadAxes> axes{};
        bool connected = true;
    };
    void setGamepadButton(int deviceId, GamepadButton button, bool down);
    [[nodiscard]] bool gamepadButtonDown(int deviceId, GamepadButton button) const;
    [[nodiscard]] bool gamepadButtonPressed(int deviceId, GamepadButton button) const;
    void setGamepadAxis(int deviceId, GamepadAxis axis, float value);
    [[nodiscard]] float gamepadAxisValue(int deviceId, GamepadAxis axis) const;
    [[nodiscard]] const GamepadState *getGamepad(int deviceId) const;
    [[nodiscard]] std::vector<GamepadInfo> connectedGamepads() const;
    [[nodiscard]] const std::unordered_map<int, GamepadState> &gamepads() const {
        return gamepads_;
    }

    void setFocused(bool focused);
    [[nodiscard]] bool focused() const;

    // Clears one-shot transitions and motion accumulators. Called at frame start.
    void beginFrame();

  private:
    std::array<bool, maxKeyCode> keys{};
    std::array<bool, maxKeyCode> keyWasPressed{};
    std::array<bool, maxKeyCode> keyWasReleased{};
    unsigned currentModifiers = 0;

    std::array<bool, maxMouseButtons> mouseButtons{};
    std::array<bool, maxMouseButtons> mouseButtonWasPressed{};
    std::array<bool, maxMouseButtons> mouseButtonWasReleased{};
    float mouseDeltaX_ = 0;
    float mouseDeltaY_ = 0;
    float wheelY_ = 0;

    std::unordered_map<int, GamepadState> gamepads_;

    bool focused_ = false;
};

// Active context entry in the stack.
struct ActiveContext {
    std::string name;
    int priority = 0;
    std::vector<ActionEntry> actions;
    // Bindings as registered from the action map; user files persist only differences.
    std::vector<ActionEntry> defaultActions;
};

// InputManager owns the context stack, device state, and binding evaluation.
class InputManager {
  public:
    explicit InputManager(Log *log = nullptr);

    // --- Context management ---
    void registerContext(std::string name, int priority, ActionMap amap);
    void pushContext(const std::string &name);
    void popContext(const std::string &name);
    void setActive(const std::string &name, bool active);
    [[nodiscard]] bool isContextActive(const std::string &name) const;
    [[nodiscard]] std::vector<std::string> activeContexts() const;

    // --- Event processing ---
    void beginFrame();
    void pushEvent(const InputEvent &event);

    // --- Action queries ---
    [[nodiscard]] const ActionState &action(const std::string &context,
                                            const std::string &actionName) const;
    [[nodiscard]] float actionValue(const std::string &context,
                                    const std::string &actionName) const;

    // --- Device queries ---
    [[nodiscard]] bool keyDown(int keyCode) const;
    [[nodiscard]] std::vector<GamepadInfo> connectedGamepads() const;
    [[nodiscard]] bool hasFocused() const;

    // --- Hot-plug ---
    [[nodiscard]] std::vector<GamepadInfo> gamepadsChanged();

    // --- Debug ---
    [[nodiscard]] std::string debugDump() const;

    // --- Rebinding ---
    void rebind(const std::string &context, const std::string &actionName,
                const std::vector<Binding> &newBindings);
    bool saveUserBindings(const std::filesystem::path &path) const;
    bool loadUserBindings(const std::filesystem::path &path);

    // --- Bridge ---
    // Builds a core::InputState from the resolved action states of a context.
    core::InputState buildInputState(const std::string &context) const;

  private:
    Log *log_ = nullptr;
    DeviceState devices_;
    // Deque keeps element addresses stable so activeStack_ pointers survive later registrations.
    std::deque<ActiveContext> registeredContexts_;
    std::vector<ActiveContext *> activeStack_;

    struct ResolvedAction {
        ActionState state;
        bool modified = false;
    };
    mutable std::unordered_map<std::string, std::unordered_map<std::string, ResolvedAction>>
        resolvedCache_;

    std::vector<std::string> changedGamepadNames_;

    void evaluateContext(const ActiveContext &ctx) const;
    void evaluateBinding(const Binding &binding, ResolvedAction &out) const;
    bool checkModifiers(const Binding &binding) const;
    void resortActiveStack();

    const ActiveContext *findContextPtr(const std::string &name) const;
    void rebindAction(const std::string &context, const std::string &actionName,
                      const std::vector<Binding> &newBindings);

    // Serialization helpers
    [[nodiscard]] std::string bindingToString(const Binding &b) const;
    [[nodiscard]] const char *keyCodeToName(int keyCode) const;
    [[nodiscard]] const char *keyCodeToLetter(int keyCode) const;
    [[nodiscard]] const char *mouseButtonToName(int button) const;
    [[nodiscard]] const char *gamepadButtonToName(GamepadButton button) const;
    [[nodiscard]] const char *gamepadAxisToName(GamepadAxis axis) const;

    static int bridgeAction(const std::string &name);

    static void logInfo(Log *log, const std::string &msg);
    static void logWarning(Log *log, const std::string &msg);
};

} // namespace fps::input
