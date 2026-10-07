#include "engine/core/input.hpp"
#include "engine/core/log.hpp"
#include "engine/input/action-map.hpp"
#include "engine/input/input-events.hpp"
#include "engine/input/input-manager.hpp"
#include "engine/platform/window-native.hpp"
#include "engine/platform/window.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <chrono>
#include <cmath>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>

namespace {

void require(bool condition, std::string_view description) {
    if (!condition) {
        throw std::runtime_error(std::string(description));
    }
}

// Key scancodes matching the engine's action-map parser (SDL scancodes).
inline constexpr int kKeyW = 4 + ('w' - 'a');
inline constexpr int kKeyS = 4 + ('s' - 'a');
inline constexpr int kKeyA = 4 + ('a' - 'a');
inline constexpr int kKeyD = 4 + ('d' - 'a');
inline constexpr int kKeyR = 4 + ('r' - 'a');
inline constexpr int kKeyF = 4 + ('f' - 'a');
inline constexpr int kKeyP = 4 + ('p' - 'a');
inline constexpr int kKeyQ = 4 + ('q' - 'a');
inline constexpr int kKeySpace = 44;
inline constexpr int kKeyLeftShift = 225;
inline constexpr int kKeyLeftCtrl = 224;
inline constexpr int kKeyRightCtrl = 228;
inline constexpr int kKeyC = 4 + ('c' - 'a');
inline constexpr int kKeyEscape = 41;

struct TestFixture {
    fps::core::Log *log;
    fps::core::Log ownedLog{std::nullopt};
    fps::input::InputManager manager{&ownedLog};
    std::vector<fps::input::ActionMapError> errors;

    TestFixture() : log(&ownedLog) {}

    void loadDefaultMap() {
        std::istringstream ss("fps-input-map 1\n"
                              "context gameplay priority 100\n"
                              "action move-forward\n"
                              "  keyboard w\n"
                              "action move-back\n"
                              "  keyboard s\n"
                              "action move-left\n"
                              "  keyboard a\n"
                              "action move-right\n"
                              "  keyboard d\n"
                              "action jump\n"
                              "  keyboard space\n"
                              "  gamepad-button south\n"
                              "action sprint\n"
                              "  keyboard left-shift\n"
                              "  gamepad-button left-shoulder\n"
                              "action fire\n"
                              "  mouse left\n"
                              "  gamepad-button right-shoulder\n"
                              "action reload\n"
                              "  keyboard r\n"
                              "  gamepad-button west\n"
                              "action reset\n"
                              "  keyboard f\n"
                              "action pause\n"
                              "  keyboard p\n"
                              "  gamepad-button start\n"
                              "action return-to-menu\n"
                              "  keyboard q\n"
                              "  gamepad-button back\n"
                              "action look-x\n"
                              "  mouse-motion-x\n"
                              "  gamepad-axis right-x deadzone 0.1\n"
                              "action look-y\n"
                              "  mouse-motion-y\n"
                              "  gamepad-axis right-y deadzone 0.1 invert\n"
                              "endcontext\n"
                              "context ui priority 200\n"
                              "action menu-open\n"
                              "  keyboard escape\n"
                              "endcontext\n");
        auto map = fps::input::parseActionMap(ss, errors);
        require(errors.empty(), "default test map must parse without errors");
        manager.registerContext("gameplay", 100, map);
        manager.registerContext("ui", 200, map);
        manager.pushContext("gameplay");
    }

    // Convenience: beginFrame + push event + query.
    void frameEvent(const fps::input::InputEvent &e) {
        manager.beginFrame();
        manager.pushEvent(e);
    }
};

// ---- Action map parsing ----

void actionMapParsingTests() {
    std::istringstream ss("fps-input-map 1\n"
                          "context gameplay priority 100\n"
                          "action jump\n"
                          "  keyboard space\n"
                          "  gamepad-button south\n"
                          "endcontext\n"
                          "# trailing comment\n");
    std::vector<fps::input::ActionMapError> errors;
    auto map = fps::input::parseActionMap(ss, errors);
    require(errors.empty(), "valid action map must parse without errors");
    require(map.version == 1, "version must be 1");
    require(map.contexts.size() == 1, "must have one context");
    require(map.contexts[0].name == "gameplay", "context name");
    require(map.contexts[0].priority == 100, "context priority");
    require(map.contexts[0].actions.size() == 1, "must have one action");
    require(map.contexts[0].actions[0].name == "jump", "action name");
    require(map.contexts[0].actions[0].bindings.size() == 2, "action must have two bindings");

    // Gamepad with all options.
    std::istringstream ss2("fps-input-map 1\n"
                           "context c priority 50\n"
                           "action move\n"
                           "  gamepad-axis left-y deadzone 0.15 threshold 0.5 invert negative "
                           "scale 2 modifiers left-ctrl\n"
                           "endcontext\n");
    std::vector<fps::input::ActionMapError> e2;
    auto map2 = fps::input::parseActionMap(ss2, e2);
    require(e2.empty(), "gamepad axis with all options must parse");
    const auto &b = map2.contexts[0].actions[0].bindings[0];
    require(b.deadZone == 0.15f, "deadzone must be parsed");
    require(b.threshold == 0.5f, "threshold must be parsed");
    require(b.invert == true, "invert must be parsed");
    require(b.scale == 2.0f, "scale must be parsed");
    require(b.target.axisDirection == 1, "negative direction must be parsed");
    require(fps::input::hasModifier(b.modifiers, fps::input::LeftCtrl),
            "left-ctrl modifier must be parsed");
}

// ---- Action map error handling ----

void actionMapErrorTests() {
    using namespace fps::input;
    std::vector<ActionMapError> errors;

    // Bad version.
    {
        std::istringstream ss("fps-input-map 99\n");
        auto map = parseActionMap(ss, errors);
        require(!errors.empty(), "bad version must produce an error");
        require(map.contexts.empty(), "bad version must not populate contexts");
    }
    errors.clear();

    // Unknown keyword.
    {
        std::istringstream ss("fps-input-map 1\n"
                              "context gameplay priority 100\n"
                              "bogus-line\n"
                              "endcontext\n");
        errors.clear();
        auto map = parseActionMap(ss, errors);
        require(!errors.empty(), "unknown keyword must produce an error");
    }

    // Action outside context.
    {
        std::istringstream ss("fps-input-map 1\naction jump\n  keyboard space\n");
        errors.clear();
        parseActionMap(ss, errors);
        require(!errors.empty(), "action outside context must error");
    }

    // Binding outside action.
    {
        std::istringstream ss("fps-input-map 1\n"
                              "context gameplay priority 100\n"
                              "keyboard w\n"
                              "endcontext\n");
        errors.clear();
        parseActionMap(ss, errors);
        require(!errors.empty(), "binding outside action must error");
    }

    // Unknown keyboard key.
    {
        std::istringstream ss("fps-input-map 1\n"
                              "context gameplay priority 100\n"
                              "action jump\n"
                              "  keyboard zz\n"
                              "endcontext\n");
        errors.clear();
        parseActionMap(ss, errors);
        require(!errors.empty(), "unknown key must error");
    }

    // Unknown gamepad button.
    {
        std::istringstream ss("fps-input-map 1\n"
                              "context gameplay priority 100\n"
                              "action jump\n"
                              "  gamepad-button nonsense\n"
                              "endcontext\n");
        errors.clear();
        parseActionMap(ss, errors);
        require(!errors.empty(), "unknown gamepad button must error");
    }

    // Unknown gamepad axis.
    {
        std::istringstream ss("fps-input-map 1\n"
                              "context gameplay priority 100\n"
                              "action move\n"
                              "  gamepad-axis bogus\n"
                              "endcontext\n");
        errors.clear();
        parseActionMap(ss, errors);
        require(!errors.empty(), "unknown gamepad axis must error");
    }

    // Invalid deadzone range.
    {
        std::istringstream ss("fps-input-map 1\n"
                              "context gameplay priority 100\n"
                              "action move\n"
                              "  gamepad-axis left-y deadzone 5\n"
                              "endcontext\n");
        errors.clear();
        parseActionMap(ss, errors);
        require(!errors.empty(), "deadzone > 1 must error");
    }

    // Unknown modifier.
    {
        std::istringstream ss("fps-input-map 1\n"
                              "context gameplay priority 100\n"
                              "action jump\n"
                              "  keyboard space modifiers bogus\n"
                              "endcontext\n");
        errors.clear();
        parseActionMap(ss, errors);
        require(!errors.empty(), "unknown modifier must error");
    }

    // Unterminated context.
    {
        std::istringstream ss("fps-input-map 1\n"
                              "context gameplay priority 100\n"
                              "action jump\n"
                              "  keyboard space\n");
        errors.clear();
        parseActionMap(ss, errors);
        require(!errors.empty(), "unterminated context must error");
    }

    // Missing file.
    {
        errors.clear();
        auto map = loadActionMap(std::filesystem::path("nonexistent-file.fpsinput"), errors);
        require(!errors.empty(), "missing file must produce an error");
        require(map.contexts.empty(), "missing file must return empty map");
    }
}

// ---- RebindSet parsing ----

void rebindSetParsingTests() {
    using namespace fps::input;
    std::istringstream ss("fps-input-rebind 1\n"
                          "context gameplay\n"
                          "action jump\n"
                          "  gamepad-button east\n"
                          "action fire\n"
                          "  keyboard r\n"
                          "endcontext\n");
    std::vector<ActionMapError> errors;
    auto rebind = parseRebindSet(ss, errors);
    require(errors.empty(), "valid rebind set must parse without errors");
    require(rebind.version == 1, "rebind version must be 1");
    require(rebind.entries.size() == 2, "must have two rebind entries");
    require(rebind.entries[0].context == "gameplay", "entry 0 context");
    require(rebind.entries[0].action == "jump", "entry 0 action");
    require(rebind.entries[0].bindings.size() == 1, "entry 0 must have one binding");
    require(rebind.entries[1].context == "gameplay", "entry 1 context");
    require(rebind.entries[1].action == "fire", "entry 1 action");
    require(rebind.entries[1].bindings.size() == 1, "entry 1 must have one binding");

    // Empty file.
    std::istringstream ss2("fps-input-rebind 1\n");
    std::vector<ActionMapError> e2;
    auto rebind2 = parseRebindSet(ss2, e2);
    require(e2.empty(), "empty rebind set must not error");
    require(rebind2.entries.empty(), "empty rebind set must have no entries");

    // Bad version.
    std::istringstream ss3("fps-input-rebind 9\n");
    std::vector<ActionMapError> e3;
    parseRebindSet(ss3, e3);
    require(!e3.empty(), "bad rebind version must error");
}

void applyRebindsTests() {
    using namespace fps::input;
    std::istringstream def("fps-input-map 1\n"
                           "context gameplay priority 100\n"
                           "action jump\n"
                           "  keyboard space\n"
                           "action fire\n"
                           "  mouse left\n"
                           "endcontext\n");
    std::vector<ActionMapError> errors;
    auto map = parseActionMap(def, errors);
    require(errors.empty(), "default map must parse");
    require(map.contexts[0].actions[0].bindings[0].target.keyCode == kKeySpace,
            "default jump binding must be space");

    std::istringstream red("fps-input-rebind 1\n"
                           "context gameplay\n"
                           "action jump\n"
                           "  gamepad-button east\n"
                           "endcontext\n");
    auto rebind = parseRebindSet(red, errors);
    applyRebinds(map, rebind);

    const auto *ctx = map.findContext("gameplay");
    require(ctx != nullptr, "context must exist");
    const auto *jump = ctx->findAction("jump");
    require(jump != nullptr, "jump action must exist");
    require(jump->bindings.size() == 1, "jump must have one bound binding after rebind");
    require(jump->bindings[0].target.kind == BindingTarget::Kind::GamepadButton,
            "jump must be rebound to gamepad button");

    // Fire should be untouched.
    const auto *fire = ctx->findAction("fire");
    require(fire != nullptr && fire->bindings.size() == 1, "fire must be untouched");
}

// ---- Context stack ----

void contextStackTests() {
    TestFixture f;
    f.loadDefaultMap();

    require(f.manager.isContextActive("gameplay"), "gameplay must be active after push");
    require(!f.manager.isContextActive("ui"), "ui must not be active");
    auto active = f.manager.activeContexts();
    require(active.size() == 1 && active[0] == "gameplay", "one active context");

    // Priority ordering: ui (200) should come before gameplay (100).
    f.manager.pushContext("ui");
    active = f.manager.activeContexts();
    require(active.size() == 2, "two active contexts");
    require(active[0] == "ui", "highest priority context must be first");
    require(active[1] == "gameplay", "lower priority context must be second");

    // Duplicate push is a no-op.
    f.manager.pushContext("ui");
    active = f.manager.activeContexts();
    require(active.size() == 2, "duplicate push must not duplicate context");

    // Pop removes from the stack.
    f.manager.popContext("ui");
    active = f.manager.activeContexts();
    require(active.size() == 1 && active[0] == "gameplay", "pop must remove context");

    // setActive toggle.
    f.manager.setActive("ui", true);
    require(f.manager.isContextActive("ui"), "setActive(true) must activate");
    f.manager.setActive("ui", false);
    require(!f.manager.isContextActive("ui"), "setActive(false) must deactivate");
}

// ---- Keyboard evaluation ----

void keyboardEvaluationTests() {
    TestFixture f;
    f.loadDefaultMap();
    f.manager.beginFrame();

    // Press W → move-forward held + pressed.
    f.frameEvent(fps::input::KeyboardEvent{kKeyW, true, 0});
    const auto &fwd = f.manager.action("gameplay", "move-forward");
    require(fwd.held, "W must set move-forward held");
    require(fwd.pressed, "W press must set move-forward pressed");
    require(fwd.value == 1.0f, "W must give value 1.0");

    // S → move-back.
    f.frameEvent(fps::input::KeyboardEvent{kKeyS, true, 0});
    const auto &bk = f.manager.action("gameplay", "move-back");
    require(bk.held, "S must set move-back held");

    // Release W → move-forward released.
    f.frameEvent(fps::input::KeyboardEvent{kKeyW, false, 0});
    const auto &fwd2 = f.manager.action("gameplay", "move-forward");
    require(!fwd2.held, "W release must clear held");
    require(fwd2.released, "W release must set released");

    // Re-press W (after release) → held + pressed (new transition).
    f.frameEvent(fps::input::KeyboardEvent{kKeyW, true, 0});
    const auto &fwd3 = f.manager.action("gameplay", "move-forward");
    require(fwd3.held, "W re-press must set held");
    require(fwd3.pressed, "W re-press must set pressed");

    // Hold W across frames (no release) → held, not pressed.
    f.frameEvent(fps::input::KeyboardEvent{kKeyW, true, 0});
    const auto &fwd4 = f.manager.action("gameplay", "move-forward");
    require(fwd4.held, "W must still be held");
    require(!fwd4.pressed, "repeated W must not re-trigger pressed");
}

// ---- Mouse evaluation ----

void mouseEvaluationTests() {
    TestFixture f;
    f.loadDefaultMap();
    f.manager.beginFrame();
    f.frameEvent(fps::input::FocusEvent{true});

    // Mouse left → fire held + pressed.
    f.frameEvent(fps::input::MouseButtonEvent{1, true});
    const auto &fire = f.manager.action("gameplay", "fire");
    require(fire.held, "mouse left must set fire held");
    require(fire.pressed, "mouse left must set fire pressed");

    // Mouse release → fire released.
    f.frameEvent(fps::input::MouseButtonEvent{1, false});
    const auto &fire2 = f.manager.action("gameplay", "fire");
    require(!fire2.held, "mouse release must clear fire held");
    require(fire2.released, "mouse release must set fire released");

    // Mouse motion → look-x value.
    f.manager.beginFrame();
    f.frameEvent(fps::input::MouseMotionEvent{10.0f, -5.0f, true});
    const auto &lookX = f.manager.action("gameplay", "look-x");
    const auto &lookY = f.manager.action("gameplay", "look-y");
    require(lookX.value == 10.0f, "mouse motion X must propagate to look-x");
    require(lookY.value == -5.0f, "look-Y mouse delta must be -5 (no invert on mouse binding)");

    // Bridge: buildInputState should carry mouse motion.
    auto state = f.manager.buildInputState("gameplay");
    require(std::abs(state.mouseX() - 10.0f) < 1e-5f, "bridge must carry look-x to mouseX");
    require(std::abs(state.mouseY() - (-5.0f)) < 1e-5f,
            "bridge must carry look-y (inverted) to mouseY");
}

// ---- Gamepad evaluation ----

void gamepadEvaluationTests() {
    TestFixture f;
    f.loadDefaultMap();
    f.manager.beginFrame();
    f.frameEvent(fps::input::FocusEvent{true});

    // Gamepad button south → jump.
    f.frameEvent(fps::input::GamepadButtonEvent{0, fps::input::GamepadButton::South, true});
    const auto &jump = f.manager.action("gameplay", "jump");
    require(jump.held, "gamepad south must set jump held");
    require(jump.pressed, "gamepad south must set jump pressed");

    // Gamepad right shoulder → fire.
    f.manager.beginFrame();
    f.frameEvent(fps::input::GamepadButtonEvent{0, fps::input::GamepadButton::RightShoulder, true});
    const auto &fire = f.manager.action("gameplay", "fire");
    require(fire.held, "gamepad right-shoulder must set fire held");

    // (Deadzone/axis value tests are covered in gamepadAxisEvaluationTests below.)
}

void gamepadAxisEvaluationTests() {
    TestFixture f;
    // Custom map with dedicated axis actions for precise testing.
    std::istringstream ss("fps-input-map 1\n"
                          "context gameplay priority 100\n"
                          "action look-x\n"
                          "  gamepad-axis right-x deadzone 0.1\n"
                          "action look-y\n"
                          "  gamepad-axis right-y deadzone 0.1 invert\n"
                          "action trigger-fire\n"
                          "  gamepad-axis right-trigger threshold 0.5\n"
                          "action move-y\n"
                          "  gamepad-axis left-y deadzone 0.2 negative scale 1\n"
                          "endcontext\n");
    std::vector<fps::input::ActionMapError> errors;
    auto map = fps::input::parseActionMap(ss, errors);
    require(errors.empty(), "axis test map must parse");
    f.manager.registerContext("gameplay", 100, map);
    f.manager.pushContext("gameplay");
    f.manager.beginFrame();
    f.frameEvent(fps::input::FocusEvent{true});

    // Deadzone: value below 0.1 → zero.
    f.frameEvent(fps::input::GamepadAxisEvent{0, fps::input::GamepadAxis::RightX, 0.05f});
    require(f.manager.actionValue("gameplay", "look-x") == 0.0f, "deadzone must zero small axis");

    // Above deadzone → value passes through.
    f.manager.beginFrame();
    f.frameEvent(fps::input::GamepadAxisEvent{0, fps::input::GamepadAxis::RightX, 0.5f});
    require(std::abs(f.manager.actionValue("gameplay", "look-x") - 0.5f) < 1e-5f,
            "axis above deadzone must pass through");

    // Invert on look-y: negative input → positive output.
    f.manager.beginFrame();
    f.frameEvent(fps::input::GamepadAxisEvent{0, fps::input::GamepadAxis::RightY, -0.7f});
    require(std::abs(f.manager.actionValue("gameplay", "look-y") - 0.7f) < 1e-5f,
            "inverted axis must negate value");

    // Direction filter: negative-only on left-y. Positive value → zeroed.
    f.manager.beginFrame();
    f.frameEvent(fps::input::GamepadAxisEvent{0, fps::input::GamepadAxis::LeftY, 0.8f});
    require(f.manager.actionValue("gameplay", "move-y") == 0.0f,
            "positive value on negative-only binding must be zeroed");

    // Direction filter: negative-only. Negative value → active.
    f.manager.beginFrame();
    f.frameEvent(fps::input::GamepadAxisEvent{0, fps::input::GamepadAxis::LeftY, -0.8f});
    require(std::abs(f.manager.actionValue("gameplay", "move-y") - (-0.8f)) < 1e-5f,
            "negative value on negative-only binding must pass through");

    // Trigger threshold: below threshold → not held.
    f.manager.beginFrame();
    f.frameEvent(fps::input::GamepadAxisEvent{0, fps::input::GamepadAxis::RightTrigger, 0.3f});
    const auto &trigBelow = f.manager.action("gameplay", "trigger-fire");
    require(!trigBelow.held, "trigger below threshold must not be held");

    // Trigger threshold: at/above threshold → held.
    f.manager.beginFrame();
    f.frameEvent(fps::input::GamepadAxisEvent{0, fps::input::GamepadAxis::RightTrigger, 0.6f});
    const auto &trigAbove = f.manager.action("gameplay", "trigger-fire");
    require(trigAbove.held, "trigger above threshold must be held");
    require(std::abs(trigAbove.value - 0.6f) < 1e-5f, "trigger value must pass through");
}

// ---- Modifiers / chords ----

void modifierTests() {
    TestFixture f;
    std::istringstream ss("fps-input-map 1\n"
                          "context gameplay priority 100\n"
                          "action crouch\n"
                          "  keyboard c\n"
                          "action special\n"
                          "  keyboard f modifiers ctrl\n"
                          "endcontext\n");
    std::vector<fps::input::ActionMapError> errors;
    auto map = fps::input::parseActionMap(ss, errors);
    require(errors.empty(), "modifier test map must parse");
    f.manager.registerContext("gameplay", 100, map);
    f.manager.pushContext("gameplay");
    f.manager.beginFrame();
    f.frameEvent(fps::input::FocusEvent{true});

    // Plain F without modifier → not active.
    f.frameEvent(fps::input::KeyboardEvent{kKeyF, true, 0});
    require(!f.manager.action("gameplay", "special").held,
            "F without Ctrl must not trigger special");

    // F with Ctrl (left) → active.
    f.manager.beginFrame();
    f.frameEvent(
        fps::input::KeyboardEvent{kKeyLeftCtrl, true, fps::input::Ctrl | fps::input::LeftCtrl});
    f.frameEvent(fps::input::KeyboardEvent{kKeyF, true, fps::input::Ctrl | fps::input::LeftCtrl});
    require(f.manager.action("gameplay", "special").held, "Ctrl+F must trigger special");

    // Left-ctrl specific modifier.
    std::istringstream ss2("fps-input-map 1\n"
                           "context gameplay2 priority 100\n"
                           "action left-only\n"
                           "  keyboard c modifiers left-ctrl\n"
                           "endcontext\n");
    std::vector<fps::input::ActionMapError> e2;
    auto map2 = fps::input::parseActionMap(ss2, e2);
    require(e2.empty(), "left-ctrl map must parse");
    f.manager.registerContext("gameplay2", 100, map2);
    f.manager.pushContext("gameplay2");
    f.manager.beginFrame();
    f.frameEvent(fps::input::FocusEvent{true});

    // Release all previously held keys.
    f.frameEvent(fps::input::KeyboardEvent{kKeyLeftCtrl, false, 0});
    f.frameEvent(fps::input::KeyboardEvent{kKeyF, false, 0});

    // Right Ctrl only must NOT satisfy left-ctrl modifier.
    f.frameEvent(fps::input::KeyboardEvent{kKeyRightCtrl, true, fps::input::RightCtrl});
    f.frameEvent(fps::input::KeyboardEvent{kKeyC, true, fps::input::RightCtrl});
    require(!f.manager.action("gameplay2", "left-only").held,
            "right Ctrl alone must not satisfy left-ctrl modifier");

    // Left Ctrl satisfies left-ctrl modifier.
    f.manager.beginFrame();
    f.frameEvent(fps::input::KeyboardEvent{kKeyLeftCtrl, true, fps::input::LeftCtrl});
    f.frameEvent(fps::input::KeyboardEvent{kKeyC, true, fps::input::LeftCtrl});
    require(f.manager.action("gameplay2", "left-only").held,
            "left Ctrl must satisfy left-ctrl modifier");
}

// ---- Hot-plug ----

void hotPlugTests() {
    TestFixture f;
    std::vector<fps::input::ActionMapError> errors;
    std::istringstream ss("fps-input-map 1\n"
                          "context gameplay priority 100\n"
                          "action jump\n"
                          "  gamepad-button south\n"
                          "endcontext\n");
    auto map = fps::input::parseActionMap(ss, errors);
    require(errors.empty(), "hotplug map must parse");
    f.manager.registerContext("gameplay", 100, map);
    f.manager.pushContext("gameplay");
    f.manager.beginFrame();
    f.frameEvent(fps::input::FocusEvent{true});

    // No gamepads initially.
    require(f.manager.connectedGamepads().empty(), "no gamepads before hot-plug");

    // Connect a gamepad.
    f.frameEvent(fps::input::GamepadDeviceEvent{0, true, "TestPad Pro"});
    auto changed = f.manager.gamepadsChanged();
    require(changed.size() == 1, "gamepadsChanged must report one new gamepad");
    require(changed[0].name == "TestPad Pro" && changed[0].deviceId == 0,
            "gamepad info must match connect event");
    require(f.manager.connectedGamepads().size() == 1, "one connected gamepad");

    // Gamepad button works after connect.
    f.frameEvent(fps::input::GamepadButtonEvent{0, fps::input::GamepadButton::South, true});
    require(f.manager.action("gameplay", "jump").held, "gamepad button must trigger jump");

    // gamepadsChanged is edge-triggered (empty on second call).
    require(f.manager.gamepadsChanged().empty(), "gamepadsChanged must clear after read");

    // Disconnect.
    f.frameEvent(fps::input::GamepadDeviceEvent{0, false, "TestPad Pro"});
    changed = f.manager.gamepadsChanged();
    require(changed.size() == 1, "gamepadsChanged must report disconnect");
    require(f.manager.connectedGamepads().empty(), "no gamepads after disconnect");
}

// ---- Debug dump ----

void debugDumpTests() {
    TestFixture f;
    f.loadDefaultMap();
    f.manager.pushContext("ui");

    auto dump = f.manager.debugDump();
    require(dump.find("InputManager active contexts") != std::string::npos,
            "debugDump must mention active contexts");
    require(dump.find("gameplay") != std::string::npos, "debugDump must list gameplay");
    require(dump.find("ui") != std::string::npos, "debugDump must list ui");
    require(dump.find("[200]") != std::string::npos, "debugDump must show ui priority");
    require(dump.find("[100]") != std::string::npos, "debugDump must show gameplay priority");
    require(dump.find("move-forward") != std::string::npos, "debugDump must list actions");
}

// ---- Rebinding persistence ----

void rebindingPersistenceTests() {
    TestFixture f;
    f.loadDefaultMap();
    f.manager.beginFrame();
    f.frameEvent(fps::input::FocusEvent{true});

    // Rebind move-forward to 'r'.
    fps::input::Binding newBinding;
    newBinding.target.kind = fps::input::BindingTarget::Kind::KeyboardKey;
    newBinding.target.keyCode = kKeyR;
    f.manager.rebind("gameplay", "move-forward", {newBinding});

    // 'w' no longer triggers move-forward.
    f.frameEvent(fps::input::KeyboardEvent{kKeyW, true, 0});
    require(!f.manager.action("gameplay", "move-forward").held, "old binding must be gone");

    // 'r' now triggers move-forward.
    f.frameEvent(fps::input::KeyboardEvent{kKeyR, true, 0});
    require(f.manager.action("gameplay", "move-forward").held, "new binding must work");

    // Save to a temp file and reload into a fresh manager.
    const auto tmpDir =
        std::filesystem::temp_directory_path() /
        ("fps-input-tests-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(tmpDir);
    const auto bindPath = tmpDir / "input-rebinding.fpsinput";

    require(f.manager.saveUserBindings(bindPath), "saveUserBindings must succeed");

    TestFixture f2;
    std::istringstream ss("fps-input-map 1\n"
                          "context gameplay priority 100\n"
                          "action move-forward\n"
                          "  keyboard w\n"
                          "endcontext\n");
    std::vector<fps::input::ActionMapError> errors;
    auto map = fps::input::parseActionMap(ss, errors);
    require(errors.empty(), "reload map must parse");
    f2.manager.registerContext("gameplay", 100, map);
    f2.manager.pushContext("gameplay");
    f2.manager.beginFrame();
    f2.frameEvent(fps::input::FocusEvent{true});

    // Before reload: 'w' works.
    f2.frameEvent(fps::input::KeyboardEvent{kKeyW, true, 0});
    require(f2.manager.action("gameplay", "move-forward").held,
            "default binding works before load");

    // Load user bindings (rebinds to 'r').
    require(f2.manager.loadUserBindings(bindPath), "loadUserBindings must succeed");
    f2.manager.beginFrame();
    f2.frameEvent(fps::input::KeyboardEvent{kKeyR, true, 0});
    require(f2.manager.action("gameplay", "move-forward").held,
            "loaded rebinding must make 'r' trigger move-forward");

    f2.manager.beginFrame();
    f2.frameEvent(fps::input::KeyboardEvent{kKeyR, false, 0});
    f2.frameEvent(fps::input::KeyboardEvent{kKeyW, true, 0});
    require(!f2.manager.action("gameplay", "move-forward").held,
            "loaded rebinding must remove 'w' trigger");

    std::error_code ec;
    std::filesystem::remove_all(tmpDir, ec);
}

// ---- Bridge to InputState ----

void bridgeTests() {
    TestFixture f;
    f.loadDefaultMap();
    f.manager.beginFrame();
    f.frameEvent(fps::input::FocusEvent{true});

    // Jump via space → InputState::action(Jump) pressed.
    f.frameEvent(fps::input::KeyboardEvent{kKeySpace, true, 0});
    auto state = f.manager.buildInputState("gameplay");
    require(state.action(fps::core::InputAction::Jump).held, "bridge must map jump held");
    require(state.action(fps::core::InputAction::Jump).pressed, "bridge must map jump pressed");

    // W/S movement → moveY.
    f.manager.beginFrame();
    f.frameEvent(fps::input::KeyboardEvent{kKeyW, true, 0});
    f.frameEvent(fps::input::KeyboardEvent{kKeyS, true, 0});
    state = f.manager.buildInputState("gameplay");
    require(state.moveY() == 0, "opposing move bindings must cancel in bridge");

    // Release S so only W is held.
    f.manager.beginFrame();
    f.frameEvent(fps::input::KeyboardEvent{kKeyS, false, 0});
    state = f.manager.buildInputState("gameplay");
    require(state.moveY() == 1, "W alone must produce move-forward intent in bridge");

    // Mouse left → fire held.
    f.manager.beginFrame();
    f.frameEvent(fps::input::MouseButtonEvent{1, true});
    state = f.manager.buildInputState("gameplay");
    require(state.action(fps::core::InputAction::Fire).held, "bridge must map fire held");

    // Unfocused → no actions set.
    f.manager.beginFrame();
    f.frameEvent(fps::input::FocusEvent{false});
    f.frameEvent(fps::input::KeyboardEvent{kKeyW, true, 0});
    state = f.manager.buildInputState("gameplay");
    require(!state.action(fps::core::InputAction::MoveForward).held,
            "unfocused bridge must not set actions");
    require(!state.focused(), "bridge must reflect focus loss");
}

// ---- Window integration (SDL) ----

void windowIntegrationTests() {
    // Requires SDL_VIDEODRIVER=dummy (set via CTest environment).
    // The Window's VideoSession initializes SDL video+gamepad; we rely on that.
    fps::core::Log log{std::nullopt};
    fps::input::InputManager manager{&log};
    std::vector<fps::input::ActionMapError> errors;
    std::istringstream ss("fps-input-map 1\n"
                          "context gameplay priority 100\n"
                          "action jump\n"
                          "  keyboard space\n"
                          "action fire\n"
                          "  mouse left\n"
                          "endcontext\n");
    auto map = fps::input::parseActionMap(ss, errors);
    require(errors.empty(), "window test map must parse");
    manager.registerContext("gameplay", 100, map);
    manager.pushContext("gameplay");
    manager.beginFrame();
    manager.pushEvent(fps::input::FocusEvent{true});

    fps::platform::WindowConfig config;
    config.vulkan = false;
    config.title = "input test";
    config.width = 640;
    config.height = 480;
    fps::platform::Window window(config);

    // Wire the event sink.
    window.setInputEventSink(
        [](void *ctx, const fps::input::InputEvent &e) {
            static_cast<fps::input::InputManager *>(ctx)->pushEvent(e);
        },
        &manager);

    // Find the SDL window ID via the Window's native handle.
    SDL_Window *native = fps::platform::detail::WindowAccess::sdlWindow(window);
    require(native != nullptr, "window must have a native SDL handle");
    SDL_WindowID windowId = SDL_GetWindowID(native);

    manager.beginFrame();
    SDL_PumpEvents();

    // Push a key event via SDL.
    SDL_Event keyEvent{};
    keyEvent.type = SDL_EVENT_KEY_DOWN;
    keyEvent.key.windowID = windowId;
    keyEvent.key.scancode = SDL_SCANCODE_SPACE;
    keyEvent.key.key = SDLK_SPACE;
    keyEvent.key.mod = 0;
    require(SDL_PushEvent(&keyEvent) == true, "SDL push key failed");

    // Poll until the event is consumed.
    while (window.pollEvent()) {
    }

    const auto &jump = manager.action("gameplay", "jump");
    require(jump.held, "window key event must reach InputManager via sink");
    require(jump.pressed, "window key event must register as press");

    // Push a mouse button event.
    manager.beginFrame();
    SDL_Event mouseEvent{};
    mouseEvent.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    mouseEvent.button.windowID = windowId;
    mouseEvent.button.button = SDL_BUTTON_LEFT;
    require(SDL_PushEvent(&mouseEvent) == true, "SDL push mouse failed");
    while (window.pollEvent()) {
    }
    const auto &fire = manager.action("gameplay", "fire");
    require(fire.held, "window mouse event must reach InputManager via sink");
}

// ---- Failure paths ----

void failurePathTests() {
    TestFixture f;

    // Query action on unregistered context → empty state.
    const auto &state = f.manager.action("nonexistent", "jump");
    require(!state.held && !state.pressed && !state.released,
            "unregistered context must yield empty action state");

    // buildInputState on unregistered context → empty InputState.
    auto input = f.manager.buildInputState("nonexistent");
    require(!input.focused() || input.focused() == false,
            "unregistered context bridge must yield unfocused state");

    // loadUserBindings on nonexistent file → false.
    require(!f.manager.loadUserBindings(std::filesystem::path("definitely-nonexistent.fpsinput")),
            "loadUserBindings on missing file must return false");
}

} // namespace

int main() {
    try {
        actionMapParsingTests();
        actionMapErrorTests();
        rebindSetParsingTests();
        applyRebindsTests();
        contextStackTests();
        keyboardEvaluationTests();
        mouseEvaluationTests();
        gamepadEvaluationTests();
        gamepadAxisEvaluationTests();
        modifierTests();
        hotPlugTests();
        debugDumpTests();
        rebindingPersistenceTests();
        bridgeTests();
        windowIntegrationTests();
        failurePathTests();
        std::cout << "Input framework checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
