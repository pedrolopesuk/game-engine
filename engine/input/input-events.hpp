#pragma once

// Engine-owned input-event types: platform-independent. SDL/Vulkan types never leak past
// the platform boundary. Tests inject these directly without an SDL subsystem.

#include <cstdint>
#include <string>
#include <variant>

namespace fps::input {

// Device classes used for binding dispatch and context ownership.
enum class DeviceClass : std::uint8_t { Keyboard, Mouse, Gamepad };

// Engine-owned gamepad button identifiers, mirroring SDL's logical button layout
// (SOUTH=A/Cross, EAST=B/Circle, WEST=X/Square, NORTH=Y/Triangle).
enum class GamepadButton : std::uint8_t {
    South,
    East,
    West,
    North,
    LeftShoulder,
    RightShoulder,
    Start,
    Back,
    Guide,
    LeftStick,
    RightStick,
    DPadUp,
    DPadDown,
    DPadLeft,
    DPadRight
};

// Engine-owned gamepad axis identifiers.
enum class GamepadAxis : std::uint8_t { LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger };

// Modifier bit flags for chord / trigger requirements. Keyboard modifiers distinguish
// left/right; gamepad shoulder buttons can also serve as modifiers.
enum Modifier : unsigned {
    NoModifier = 0,
    Ctrl = 1 << 0,
    Shift = 1 << 1,
    Alt = 1 << 2,
    LeftCtrl = 1 << 3,
    RightCtrl = 1 << 4,
    LeftShift = 1 << 5,
    RightShift = 1 << 6,
    LeftAlt = 1 << 7,
    RightAlt = 1 << 8,
    GamepadLeftShoulder = 1 << 9,
    GamepadRightShoulder = 1 << 10
};

inline Modifier operator|(Modifier a, Modifier b) {
    return static_cast<Modifier>(static_cast<unsigned>(a) | static_cast<unsigned>(b));
}
inline Modifier operator&(Modifier a, Modifier b) {
    return static_cast<Modifier>(static_cast<unsigned>(a) & static_cast<unsigned>(b));
}
// Returns true when every bit in `bit` is set in `flags`.
inline bool hasModifier(unsigned flags, Modifier bit) {
    return (flags & static_cast<unsigned>(bit)) != 0;
}

// Identifies one physical control that can trigger an action. Exactly one "kind" is active.
struct BindingTarget {
    enum class Kind {
        KeyboardKey,
        MouseButton,
        MouseMotion,
        MouseWheel,
        GamepadButton,
        GamepadAxis
    };
    Kind kind = Kind::KeyboardKey;

    int keyCode = 0;                                    // KeyboardKey: SDL scancode
    int mouseButton = 0;                                // MouseButton: SDL 1=left 2=middle 3=right
    bool motionX = false;                               // MouseMotion: true=X axis, false=Y axis
    int wheelDirection = 1;                             // MouseWheel: +1 = up / away, -1 = down
    GamepadButton gamepadButton = GamepadButton::South; // GamepadButton
    GamepadAxis gamepadAxis = GamepadAxis::LeftX;       // GamepadAxis
    // Directional filtering for gamepad axes: 0=both (analog), 1=negative-only, 2=positive-only.
    int axisDirection = 0;
};

// A single binding for an action: what triggers it and how it is interpreted.
struct Binding {
    BindingTarget target;
    unsigned modifiers = 0; // Required modifier flags (all must be held)
    float deadZone = 0.0f;  // Analog dead zone (normalized 0..1)
    float threshold = 1.0f; // Analog activation threshold (0..1 for triggers, 1 for digital)
    bool invert = false;    // Invert analog direction
    float scale = 1.0f;     // Output scale for analog actions (e.g. sensitivity)
};

// Resolved per-action state for one frame.
struct ActionState {
    bool held = false;
    bool pressed = false;
    bool released = false;
    float value = 0.0f; // Analog magnitude: sticks -1..1, triggers 0..1, motion delta.
};

// --- Engine-owned input events ---

struct KeyboardEvent {
    int keyCode; // SDL scancode
    bool down;
    unsigned modifiers; // Modifier bit flags at event time
};

struct MouseButtonEvent {
    int button; // SDL numbering: 1=left, 2=middle, 3=right
    bool down;
};

// Vertical wheel notches for this frame (positive = away from the user). ADR 0064 weapon switching.
struct MouseWheelEvent {
    float x = 0;
    float y = 0;
};

struct MouseMotionEvent {
    float deltaX = 0;
    float deltaY = 0;
    bool relative = true;
};

struct GamepadButtonEvent {
    int deviceId;
    GamepadButton button;
    bool down;
};

struct GamepadAxisEvent {
    int deviceId;
    GamepadAxis axis;
    float value; // Normalized: sticks -1..1, triggers 0..1
};

struct GamepadDeviceEvent {
    int deviceId;
    bool connected;
    std::string name;
};

struct FocusEvent {
    bool focused;
};

using InputEvent =
    std::variant<KeyboardEvent, MouseButtonEvent, MouseMotionEvent, MouseWheelEvent,
                 GamepadButtonEvent, GamepadAxisEvent, GamepadDeviceEvent, FocusEvent>;

} // namespace fps::input
