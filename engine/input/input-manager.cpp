#include "engine/input/input-manager.hpp"

#include "engine/core/input.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fps::input {

// ---- DeviceState ----

void DeviceState::reset() {
    keys.fill(false);
    keyWasPressed.fill(false);
    keyWasReleased.fill(false);
    currentModifiers = 0;
    mouseButtons.fill(false);
    mouseDeltaX_ = 0;
    mouseDeltaY_ = 0;
    gamepads_.clear();
    focused_ = false;
}

void DeviceState::apply(const KeyboardEvent &e) {
    setKey(e.keyCode, e.down);
    setModifiers(e.modifiers);
}

void DeviceState::apply(const MouseButtonEvent &e) {
    setMouseButton(e.button, e.down);
}

void DeviceState::apply(const MouseMotionEvent &e) {
    // Only relative (captured-pointer) motion drives look, matching the legacy InputState.
    if (e.relative)
        addMouseMotion(e.deltaX, e.deltaY);
}

void DeviceState::apply(const MouseWheelEvent &e) {
    wheelY_ += e.y;
}

void DeviceState::apply(const GamepadButtonEvent &e) {
    setGamepadButton(e.deviceId, e.button, e.down);
}

void DeviceState::apply(const GamepadAxisEvent &e) {
    setGamepadAxis(e.deviceId, e.axis, e.value);
}

void DeviceState::apply(const GamepadDeviceEvent &e) {
    if (e.connected) {
        auto &gp = gamepads_[e.deviceId];
        gp.name = e.name;
        gp.connected = true;
    } else {
        auto it = gamepads_.find(e.deviceId);
        if (it != gamepads_.end()) {
            it->second.connected = false;
            it->second.name = e.name;
        }
    }
}

void DeviceState::apply(const FocusEvent &e) {
    setFocused(e.focused);
}

void DeviceState::setKey(int keyCode, bool down) {
    if (keyCode < 0 || keyCode >= maxKeyCode)
        return;
    const bool wasDown = keys[keyCode];
    keys[keyCode] = down;
    if (down && !wasDown)
        keyWasPressed[keyCode] = true;
    if (!down && wasDown)
        keyWasReleased[keyCode] = true;
}

bool DeviceState::keyDown(int keyCode) const {
    if (keyCode < 0 || keyCode >= maxKeyCode)
        return false;
    return keys[keyCode];
}

bool DeviceState::keyPressed(int keyCode) const {
    if (keyCode < 0 || keyCode >= maxKeyCode)
        return false;
    return keyWasPressed[keyCode];
}

bool DeviceState::keyReleased(int keyCode) const {
    if (keyCode < 0 || keyCode >= maxKeyCode)
        return false;
    return keyWasReleased[keyCode];
}

void DeviceState::setMouseButton(int button, bool down) {
    if (button < 0 || button >= maxMouseButtons)
        return;
    const bool wasDown = mouseButtons[button];
    mouseButtons[button] = down;
    if (down && !wasDown)
        mouseButtonWasPressed[button] = true;
    if (!down && wasDown)
        mouseButtonWasReleased[button] = true;
}

bool DeviceState::mouseButtonDown(int button) const {
    if (button < 0 || button >= maxMouseButtons)
        return false;
    return mouseButtons[button];
}

bool DeviceState::mouseButtonPressed(int button) const {
    if (button < 0 || button >= maxMouseButtons)
        return false;
    return mouseButtonWasPressed[button];
}

bool DeviceState::mouseButtonReleased(int button) const {
    if (button < 0 || button >= maxMouseButtons)
        return false;
    return mouseButtonWasReleased[button];
}

void DeviceState::addMouseMotion(float dx, float dy) {
    mouseDeltaX_ += dx;
    mouseDeltaY_ += dy;
}

float DeviceState::mouseDeltaX() const {
    return mouseDeltaX_;
}
float DeviceState::mouseDeltaY() const {
    return mouseDeltaY_;
}

void DeviceState::setGamepadButton(int deviceId, GamepadButton button, bool down) {
    auto &gp = gamepads_[deviceId];
    if (gp.name.empty())
        gp.name = "Gamepad";
    gp.connected = true;
    const int idx = static_cast<int>(button);
    if (idx < 0 || idx >= maxGamepadButtons)
        return;
    const bool wasDown = gp.buttons[idx];
    gp.buttons[idx] = down;
    if (down && !wasDown)
        gp.buttonTransitions[idx] = true;
}

bool DeviceState::gamepadButtonDown(int deviceId, GamepadButton button) const {
    auto it = gamepads_.find(deviceId);
    if (it == gamepads_.end() || !it->second.connected)
        return false;
    const int idx = static_cast<int>(button);
    if (idx < 0 || idx >= maxGamepadButtons)
        return false;
    return it->second.buttons[idx];
}

bool DeviceState::gamepadButtonPressed(int deviceId, GamepadButton button) const {
    auto it = gamepads_.find(deviceId);
    if (it == gamepads_.end() || !it->second.connected)
        return false;
    const int idx = static_cast<int>(button);
    if (idx < 0 || idx >= maxGamepadButtons)
        return false;
    return it->second.buttonTransitions[idx];
}

void DeviceState::setGamepadAxis(int deviceId, GamepadAxis axis, float value) {
    auto &gp = gamepads_[deviceId];
    if (gp.name.empty())
        gp.name = "Gamepad";
    gp.connected = true;
    const int idx = static_cast<int>(axis);
    if (idx >= 0 && idx < maxGamepadAxes)
        gp.axes[idx] = value;
}

float DeviceState::gamepadAxisValue(int deviceId, GamepadAxis axis) const {
    auto it = gamepads_.find(deviceId);
    if (it == gamepads_.end() || !it->second.connected)
        return 0;
    const int idx = static_cast<int>(axis);
    if (idx < 0 || idx >= maxGamepadAxes)
        return 0;
    return it->second.axes[idx];
}

const DeviceState::GamepadState *DeviceState::getGamepad(int deviceId) const {
    auto it = gamepads_.find(deviceId);
    if (it == gamepads_.end() || !it->second.connected)
        return nullptr;
    return &it->second;
}

std::vector<GamepadInfo> DeviceState::connectedGamepads() const {
    std::vector<GamepadInfo> result;
    for (const auto &[id, gp] : gamepads_) {
        if (gp.connected)
            result.push_back({id, gp.name});
    }
    return result;
}

void DeviceState::setFocused(bool focused) {
    focused_ = focused;
    if (!focused) {
        // Releases made while another window owns focus are never delivered; drop held state
        // so keys and buttons cannot stick after focus returns.
        for (int code = 0; code < maxKeyCode; ++code)
            if (keys[code])
                setKey(code, false);
        for (int button = 0; button < maxMouseButtons; ++button)
            if (mouseButtons[button])
                setMouseButton(button, false);
        currentModifiers = 0;
        mouseDeltaX_ = 0;
        mouseDeltaY_ = 0;
    }
}
bool DeviceState::focused() const {
    return focused_;
}

void DeviceState::beginFrame() {
    keyWasPressed.fill(false);
    keyWasReleased.fill(false);
    mouseButtonWasPressed.fill(false);
    mouseButtonWasReleased.fill(false);
    mouseDeltaX_ = 0;
    mouseDeltaY_ = 0;
    wheelY_ = 0;
    for (auto &[_, gp] : gamepads_)
        gp.buttonTransitions.fill(false);
}

// ---- InputManager ----

namespace {

bool bindingsEqual(const std::vector<Binding> &a, const std::vector<Binding> &b) {
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto &x = a[i];
        const auto &y = b[i];
        if (x.target.kind != y.target.kind || x.target.keyCode != y.target.keyCode ||
            x.target.mouseButton != y.target.mouseButton || x.target.motionX != y.target.motionX ||
            x.target.wheelDirection != y.target.wheelDirection ||
            x.target.gamepadButton != y.target.gamepadButton ||
            x.target.gamepadAxis != y.target.gamepadAxis ||
            x.target.axisDirection != y.target.axisDirection || x.modifiers != y.modifiers ||
            x.deadZone != y.deadZone || x.threshold != y.threshold || x.invert != y.invert ||
            x.scale != y.scale)
            return false;
    }
    return true;
}

} // namespace

void InputManager::logInfo(Log *log, const std::string &msg) {
    if (log)
        log->info(msg);
}

void InputManager::logWarning(Log *log, const std::string &msg) {
    if (log)
        log->warning(msg);
}

InputManager::InputManager(Log *log) : log_(log) {}

void InputManager::registerContext(std::string name, int priority, ActionMap amap) {
    for (auto &ctx : registeredContexts_) {
        if (ctx.name == name) {
            ctx.priority = priority;
            if (const auto *def = amap.findContext(name)) {
                ctx.actions = def->actions;
                ctx.defaultActions = def->actions;
            }
            resortActiveStack();
            resolvedCache_.clear();
            return;
        }
    }
    ActiveContext ctx;
    ctx.name = std::move(name);
    ctx.priority = priority;
    if (const auto *def = amap.findContext(ctx.name)) {
        ctx.actions = def->actions;
        ctx.defaultActions = def->actions;
    }
    registeredContexts_.push_back(std::move(ctx));
}

void InputManager::pushContext(const std::string &name) {
    for (auto &ctx : registeredContexts_) {
        if (ctx.name == name) {
            if (std::find(activeStack_.begin(), activeStack_.end(), &ctx) != activeStack_.end())
                return;
            activeStack_.push_back(&ctx);
            resortActiveStack();
            logInfo(log_, "Input: context '" + name + "' (priority " +
                              std::to_string(ctx.priority) + ") pushed, now active");
            return;
        }
    }
    logInfo(log_, "Input: context '" + name + "' not registered, push ignored");
}

void InputManager::popContext(const std::string &name) {
    activeStack_.erase(std::remove_if(activeStack_.begin(), activeStack_.end(),
                                      [&](ActiveContext *ctx) { return ctx->name == name; }),
                       activeStack_.end());
    logInfo(log_, "Input: context '" + name + "' popped");
}

void InputManager::setActive(const std::string &name, bool active) {
    for (auto &ctx : registeredContexts_) {
        if (ctx.name == name) {
            const bool wasActive =
                std::find(activeStack_.begin(), activeStack_.end(), &ctx) != activeStack_.end();
            if (active && !wasActive)
                pushContext(name);
            else if (!active && wasActive)
                popContext(name);
            return;
        }
    }
}

bool InputManager::isContextActive(const std::string &name) const {
    return std::any_of(activeStack_.begin(), activeStack_.end(),
                       [&](const ActiveContext *ctx) { return ctx->name == name; });
}

std::vector<std::string> InputManager::activeContexts() const {
    std::vector<std::string> result;
    for (const auto *ctx : activeStack_)
        result.push_back(ctx->name);
    return result;
}

void InputManager::resortActiveStack() {
    std::stable_sort(
        activeStack_.begin(), activeStack_.end(),
        [](const ActiveContext *a, const ActiveContext *b) { return a->priority > b->priority; });
}

void InputManager::beginFrame() {
    devices_.beginFrame();
    resolvedCache_.clear();
}

void InputManager::pushEvent(const InputEvent &event) {
    // Device state changes invalidate any action states resolved earlier this frame.
    resolvedCache_.clear();
    std::visit(
        [&](const auto &e) {
            using EventType = std::decay_t<decltype(e)>;
            if constexpr (std::is_same_v<EventType, KeyboardEvent>) {
                devices_.apply(e);
            } else if constexpr (std::is_same_v<EventType, MouseButtonEvent>) {
                devices_.apply(e);
            } else if constexpr (std::is_same_v<EventType, MouseMotionEvent>) {
                devices_.apply(e);
            } else if constexpr (std::is_same_v<EventType, MouseWheelEvent>) {
                devices_.apply(e);
            } else if constexpr (std::is_same_v<EventType, GamepadButtonEvent>) {
                devices_.apply(e);
            } else if constexpr (std::is_same_v<EventType, GamepadAxisEvent>) {
                devices_.apply(e);
            } else if constexpr (std::is_same_v<EventType, GamepadDeviceEvent>) {
                devices_.apply(e);
                changedGamepadNames_.push_back(e.name);
                if (e.connected)
                    logInfo(log_, "Input: gamepad connected: " + e.name + " (id " +
                                      std::to_string(e.deviceId) + ")");
                else
                    logInfo(log_, "Input: gamepad disconnected: " + e.name + " (id " +
                                      std::to_string(e.deviceId) + ")");
            } else if constexpr (std::is_same_v<EventType, FocusEvent>) {
                devices_.apply(e);
            }
        },
        event);
}

// ---- Evaluation ----

void InputManager::evaluateContext(const ActiveContext &ctx) const {
    auto &cache = resolvedCache_[ctx.name];
    for (const auto &actionEntry : ctx.actions) {
        ResolvedAction resolved;
        for (const auto &binding : actionEntry.bindings) {
            ResolvedAction fromBinding;
            evaluateBinding(binding, fromBinding);
            if (fromBinding.modified) {
                resolved.state.held = resolved.state.held || fromBinding.state.held;
                resolved.state.pressed = resolved.state.pressed || fromBinding.state.pressed;
                resolved.state.released = resolved.state.released || fromBinding.state.released;
                if (std::abs(fromBinding.state.value) > std::abs(resolved.state.value))
                    resolved.state.value = fromBinding.state.value;
                resolved.modified = true;
            }
        }
        if (resolved.modified)
            cache[actionEntry.name] = resolved;
    }
}

bool InputManager::checkModifiers(const Binding &binding) const {
    if (binding.modifiers == 0)
        return true;

    auto hasKey = [&](int code) { return devices_.keyDown(code); };

    // SDL scancodes: LCTRL=224, LSHIFT=225, LALT=226, RCTRL=228, RSHIFT=229, RALT=230.
    if (binding.modifiers & Ctrl) {
        if (!hasKey(224) && !hasKey(228))
            return false;
    }
    if (binding.modifiers & Shift) {
        if (!hasKey(225) && !hasKey(229))
            return false;
    }
    if (binding.modifiers & Alt) {
        if (!hasKey(226) && !hasKey(230))
            return false;
    }
    if (binding.modifiers & LeftCtrl) {
        if (!hasKey(224))
            return false;
    }
    if (binding.modifiers & RightCtrl) {
        if (!hasKey(228))
            return false;
    }
    if (binding.modifiers & LeftShift) {
        if (!hasKey(225))
            return false;
    }
    if (binding.modifiers & RightShift) {
        if (!hasKey(229))
            return false;
    }
    if (binding.modifiers & LeftAlt) {
        if (!hasKey(226))
            return false;
    }
    if (binding.modifiers & RightAlt) {
        if (!hasKey(230))
            return false;
    }

    if (binding.modifiers & GamepadLeftShoulder) {
        bool found = false;
        for (const auto &[id, _] : devices_.gamepads()) {
            if (devices_.gamepadButtonDown(id, GamepadButton::LeftShoulder)) {
                found = true;
                break;
            }
        }
        if (!found)
            return false;
    }
    if (binding.modifiers & GamepadRightShoulder) {
        bool found = false;
        for (const auto &[id, _] : devices_.gamepads()) {
            if (devices_.gamepadButtonDown(id, GamepadButton::RightShoulder)) {
                found = true;
                break;
            }
        }
        if (!found)
            return false;
    }
    return true;
}

void InputManager::evaluateBinding(const Binding &binding, ResolvedAction &out) const {
    if (!checkModifiers(binding)) {
        out.modified = false;
        return;
    }
    out.modified = true;
    const auto &target = binding.target;

    switch (target.kind) {
    case BindingTarget::Kind::KeyboardKey: {
        const bool held = devices_.keyDown(target.keyCode);
        out.state.held = held;
        out.state.pressed = devices_.keyPressed(target.keyCode);
        out.state.released = devices_.keyReleased(target.keyCode);
        out.state.value = held ? 1.0f : 0.0f;
        break;
    }
    case BindingTarget::Kind::MouseButton: {
        const bool held = devices_.mouseButtonDown(target.mouseButton);
        out.state.held = held;
        out.state.pressed = devices_.mouseButtonPressed(target.mouseButton);
        out.state.released = devices_.mouseButtonReleased(target.mouseButton);
        out.state.value = held ? 1.0f : 0.0f;
        break;
    }
    case BindingTarget::Kind::MouseWheel: {
        const float notches =
            devices_.mouseWheelDelta() * static_cast<float>(target.wheelDirection);
        out.state.held = notches > 0;
        out.state.pressed = out.state.held;
        out.state.value = notches > 0 ? notches : 0.0f;
        break;
    }
    case BindingTarget::Kind::MouseMotion: {
        float delta = target.motionX ? devices_.mouseDeltaX() : devices_.mouseDeltaY();
        if (binding.invert)
            delta = -delta;
        delta *= binding.scale;
        out.state.held = delta != 0;
        out.state.pressed = delta != 0;
        out.state.value = delta;
        out.state.released = delta == 0;
        break;
    }
    case BindingTarget::Kind::GamepadButton: {
        bool anyDown = false;
        bool anyPressed = false;
        for (const auto &[id, _] : devices_.gamepads()) {
            if (devices_.gamepadButtonDown(id, target.gamepadButton))
                anyDown = true;
            if (devices_.gamepadButtonPressed(id, target.gamepadButton))
                anyPressed = true;
        }
        out.state.held = anyDown;
        out.state.pressed = anyPressed;
        out.state.released = false;
        out.state.value = anyDown ? 1.0f : 0.0f;
        break;
    }
    case BindingTarget::Kind::GamepadAxis: {
        float rawValue = 0;
        const auto connected = devices_.connectedGamepads();
        if (!connected.empty())
            rawValue = devices_.gamepadAxisValue(connected[0].deviceId, target.gamepadAxis);
        if (std::abs(rawValue) < binding.deadZone)
            rawValue = 0;
        float value = rawValue;
        if (binding.invert)
            value = -value;

        const bool isStick =
            target.gamepadAxis == GamepadAxis::LeftX || target.gamepadAxis == GamepadAxis::LeftY ||
            target.gamepadAxis == GamepadAxis::RightX || target.gamepadAxis == GamepadAxis::RightY;

        if (isStick) {
            if (target.axisDirection == 1 && value > 0)
                value = 0;
            if (target.axisDirection == 2 && value < 0)
                value = 0;
            out.state.held = std::abs(value) > binding.threshold;
            out.state.pressed = std::abs(value) > binding.threshold;
            out.state.value = value * binding.scale;
            out.state.released = std::abs(value) <= binding.threshold;
        } else {
            out.state.held = value >= binding.threshold;
            out.state.pressed = value >= binding.threshold;
            out.state.value = value;
            out.state.released = value < binding.threshold;
        }
        break;
    }
    }
}

// ---- Action queries ----

const ActiveContext *InputManager::findContextPtr(const std::string &name) const {
    auto it = std::find_if(registeredContexts_.begin(), registeredContexts_.end(),
                           [&](const ActiveContext &ctx) { return ctx.name == name; });
    return it == registeredContexts_.end() ? nullptr : &*it;
}

const ActionState &InputManager::action(const std::string &context,
                                        const std::string &actionName) const {
    static const ActionState empty{};
    const ActiveContext *ctx = findContextPtr(context);
    if (!ctx)
        return empty;

    auto &cache = resolvedCache_[context];
    auto it = cache.find(actionName);
    if (it != cache.end())
        return it->second.state;

    evaluateContext(*ctx);
    it = cache.find(actionName);
    return it != cache.end() ? it->second.state : empty;
}

float InputManager::actionValue(const std::string &context, const std::string &actionName) const {
    return action(context, actionName).value;
}

bool InputManager::keyDown(int keyCode) const {
    return devices_.keyDown(keyCode);
}

std::vector<GamepadInfo> InputManager::connectedGamepads() const {
    return devices_.connectedGamepads();
}

bool InputManager::hasFocused() const {
    return devices_.focused();
}

std::vector<GamepadInfo> InputManager::gamepadsChanged() {
    std::vector<GamepadInfo> result;
    auto connected = devices_.connectedGamepads();
    for (const auto &name : changedGamepadNames_) {
        bool found = false;
        for (const auto &gp : connected) {
            if (gp.name == name) {
                result.push_back(gp);
                found = true;
            }
        }
        if (!found)
            result.push_back({0, name});
    }
    changedGamepadNames_.clear();
    return result;
}

// ---- Debug dump ----

std::string InputManager::debugDump() const {
    std::ostringstream oss;
    oss << "InputManager active contexts (" << activeStack_.size() << "):\n";
    for (const auto *ctx : activeStack_) {
        oss << "  [" << ctx->priority << "] " << ctx->name << "\n";
        for (const auto &a : ctx->actions) {
            const auto &state = action(ctx->name, a.name);
            oss << "    " << a.name << ": held=" << (state.held ? '1' : '0')
                << " pressed=" << (state.pressed ? '1' : '0')
                << " released=" << (state.released ? '1' : '0') << " value=" << state.value << "\n";
        }
    }
    return oss.str();
}

// ---- Rebinding ----

void InputManager::rebind(const std::string &context, const std::string &actionName,
                          const std::vector<Binding> &newBindings) {
    rebindAction(context, actionName, newBindings);
}

void InputManager::rebindAction(const std::string &context, const std::string &actionName,
                                const std::vector<Binding> &newBindings) {
    for (auto &ctx : registeredContexts_) {
        if (ctx.name != context)
            continue;
        for (auto &a : ctx.actions) {
            if (a.name == actionName) {
                a.bindings = newBindings;
                resolvedCache_.clear();
                logInfo(log_, "Input: rebound '" + actionName + "' in context '" + context + "'");
                return;
            }
        }
    }
    logWarning(log_, "Input: cannot rebind '" + actionName + "' in context '" + context +
                         "' (not found)");
}

bool InputManager::saveUserBindings(const std::filesystem::path &path) const {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path);
    if (!out)
        return false;
    out << "fps-input-rebind 1\n";
    // Persist only actions whose bindings differ from the registered defaults so the file
    // stays a set of user overrides (ADR 0033) and applies cleanly to maps with other actions.
    for (const auto &ctx : registeredContexts_) {
        std::vector<const ActionEntry *> changed;
        for (std::size_t i = 0; i < ctx.actions.size(); ++i) {
            const auto &a = ctx.actions[i];
            const bool same = i < ctx.defaultActions.size() &&
                              ctx.defaultActions[i].name == a.name &&
                              bindingsEqual(ctx.defaultActions[i].bindings, a.bindings);
            if (!same)
                changed.push_back(&a);
        }
        if (changed.empty())
            continue;
        out << "context " << ctx.name << "\n";
        for (const auto *a : changed) {
            out << "  action " << a->name << "\n";
            for (const auto &b : a->bindings)
                out << "    " << bindingToString(b) << "\n";
        }
        out << "endcontext\n";
    }
    logInfo(log_, "Input: saved user bindings to " + path.string());
    return true;
}

bool InputManager::loadUserBindings(const std::filesystem::path &path) {
    if (!std::filesystem::exists(path))
        return false;
    std::ifstream in(path);
    if (!in)
        return false;
    std::vector<ActionMapError> errors;
    RebindSet rebind = parseRebindSet(in, errors);
    if (!errors.empty()) {
        for (const auto &e : errors)
            logInfo(log_, "Input rebind parse error: " + e.message);
    }
    for (const auto &entry : rebind.entries)
        rebindAction(entry.context, entry.action, entry.bindings);
    logInfo(log_, "Input: loaded user bindings from " + path.string());
    return true;
}

// ---- Serialization helpers ----

std::string InputManager::bindingToString(const Binding &b) const {
    const auto &t = b.target;
    std::ostringstream oss;
    switch (t.kind) {
    case BindingTarget::Kind::KeyboardKey:
        oss << "keyboard " << keyCodeToName(t.keyCode);
        break;
    case BindingTarget::Kind::MouseButton:
        oss << "mouse " << mouseButtonToName(t.mouseButton);
        break;
    case BindingTarget::Kind::MouseMotion:
        oss << "mouse-motion-" << (t.motionX ? "x" : "y");
        break;
    case BindingTarget::Kind::MouseWheel:
        oss << (t.wheelDirection > 0 ? "mouse-wheel-up" : "mouse-wheel-down");
        break;
    case BindingTarget::Kind::GamepadButton:
        oss << "gamepad-button " << gamepadButtonToName(t.gamepadButton);
        break;
    case BindingTarget::Kind::GamepadAxis:
        oss << "gamepad-axis " << gamepadAxisToName(t.gamepadAxis);
        if (t.axisDirection == 1)
            oss << " negative";
        else if (t.axisDirection == 2)
            oss << " positive";
        if (b.deadZone > 0)
            oss << " deadzone " << b.deadZone;
        if (b.invert)
            oss << " invert";
        if (b.threshold < 1.0f)
            oss << " threshold " << b.threshold;
        break;
    }
    if (t.kind != BindingTarget::Kind::GamepadAxis && b.invert)
        oss << " invert";
    if (b.scale != 1.0f)
        oss << " scale " << b.scale;
    if (b.modifiers != 0) {
        oss << " modifiers";
        if (hasModifier(b.modifiers, Ctrl))
            oss << " ctrl";
        if (hasModifier(b.modifiers, Shift))
            oss << " shift";
        if (hasModifier(b.modifiers, Alt))
            oss << " alt";
        if (hasModifier(b.modifiers, LeftCtrl))
            oss << " left-ctrl";
        if (hasModifier(b.modifiers, RightCtrl))
            oss << " right-ctrl";
        if (hasModifier(b.modifiers, LeftShift))
            oss << " left-shift";
        if (hasModifier(b.modifiers, RightShift))
            oss << " right-shift";
        if (hasModifier(b.modifiers, LeftAlt))
            oss << " left-alt";
        if (hasModifier(b.modifiers, RightAlt))
            oss << " right-alt";
        if (hasModifier(b.modifiers, GamepadLeftShoulder))
            oss << " gamepad-left-shoulder";
        if (hasModifier(b.modifiers, GamepadRightShoulder))
            oss << " gamepad-right-shoulder";
    }
    return oss.str();
}

const char *InputManager::keyCodeToName(int keyCode) const {
    if (keyCode >= 4 && keyCode <= 29)
        return keyCodeToLetter(keyCode);
    if (keyCode >= 30 && keyCode <= 38) {
        static constexpr const char *digits[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9"};
        return digits[keyCode - 30];
    }
    switch (keyCode) {
    case 44:
        return "space";
    case 224:
        return "left-ctrl";
    case 225:
        return "left-shift";
    case 226:
        return "left-alt";
    case 228:
        return "right-ctrl";
    case 229:
        return "right-shift";
    case 230:
        return "right-alt";
    case 43:
        return "tab";
    case 41:
        return "escape";
    case 40:
        return "return";
    case 42:
        return "backspace";
    case 79:
        return "right";
    case 80:
        return "left";
    case 81:
        return "down";
    case 82:
        return "up";
    default:
        return "unknown";
    }
}

const char *InputManager::keyCodeToLetter(int keyCode) const {
    static thread_local char buf[2] = {0, 0};
    buf[0] = static_cast<char>('a' + (keyCode - 4));
    return buf;
}

const char *InputManager::mouseButtonToName(int button) const {
    switch (button) {
    case 1:
        return "left";
    case 2:
        return "middle";
    case 3:
        return "right";
    default:
        return "unknown";
    }
}

const char *InputManager::gamepadButtonToName(GamepadButton button) const {
    switch (button) {
    case GamepadButton::South:
        return "south";
    case GamepadButton::East:
        return "east";
    case GamepadButton::West:
        return "west";
    case GamepadButton::North:
        return "north";
    case GamepadButton::LeftShoulder:
        return "left-shoulder";
    case GamepadButton::RightShoulder:
        return "right-shoulder";
    case GamepadButton::Start:
        return "start";
    case GamepadButton::Back:
        return "back";
    case GamepadButton::Guide:
        return "guide";
    case GamepadButton::LeftStick:
        return "left-stick";
    case GamepadButton::RightStick:
        return "right-stick";
    case GamepadButton::DPadUp:
        return "dpad-up";
    case GamepadButton::DPadDown:
        return "dpad-down";
    case GamepadButton::DPadLeft:
        return "dpad-left";
    case GamepadButton::DPadRight:
        return "dpad-right";
    }
    return "unknown";
}

const char *InputManager::gamepadAxisToName(GamepadAxis axis) const {
    switch (axis) {
    case GamepadAxis::LeftX:
        return "left-x";
    case GamepadAxis::LeftY:
        return "left-y";
    case GamepadAxis::RightX:
        return "right-x";
    case GamepadAxis::RightY:
        return "right-y";
    case GamepadAxis::LeftTrigger:
        return "left-trigger";
    case GamepadAxis::RightTrigger:
        return "right-trigger";
    }
    return "unknown";
}

// ---- Bridge ----

int InputManager::bridgeAction(const std::string &name) {
    if (name == "move-forward")
        return static_cast<int>(core::InputAction::MoveForward);
    if (name == "move-back")
        return static_cast<int>(core::InputAction::MoveBack);
    if (name == "move-left")
        return static_cast<int>(core::InputAction::MoveLeft);
    if (name == "move-right")
        return static_cast<int>(core::InputAction::MoveRight);
    if (name == "jump")
        return static_cast<int>(core::InputAction::Jump);
    if (name == "sprint")
        return static_cast<int>(core::InputAction::Sprint);
    if (name == "fire")
        return static_cast<int>(core::InputAction::Fire);
    if (name == "reload")
        return static_cast<int>(core::InputAction::Reload);
    if (name == "weapon-next")
        return static_cast<int>(core::InputAction::WeaponNext);
    if (name == "weapon-previous")
        return static_cast<int>(core::InputAction::WeaponPrevious);
    if (name == "weapon-slot-1")
        return static_cast<int>(core::InputAction::WeaponSlot1);
    if (name == "weapon-slot-2")
        return static_cast<int>(core::InputAction::WeaponSlot2);
    if (name == "weapon-slot-3")
        return static_cast<int>(core::InputAction::WeaponSlot3);
    if (name == "weapon-slot-4")
        return static_cast<int>(core::InputAction::WeaponSlot4);
    if (name == "weapon-slot-5")
        return static_cast<int>(core::InputAction::WeaponSlot5);
    if (name == "weapon-slot-6")
        return static_cast<int>(core::InputAction::WeaponSlot6);
    if (name == "weapon-slot-7")
        return static_cast<int>(core::InputAction::WeaponSlot7);
    if (name == "weapon-slot-8")
        return static_cast<int>(core::InputAction::WeaponSlot8);
    if (name == "weapon-slot-9")
        return static_cast<int>(core::InputAction::WeaponSlot9);
    if (name == "drop")
        return static_cast<int>(core::InputAction::Drop);
    if (name == "respawn")
        return static_cast<int>(core::InputAction::Respawn);

    if (name == "reset")
        return static_cast<int>(core::InputAction::Reset);
    if (name == "pause")
        return static_cast<int>(core::InputAction::Pause);
    if (name == "return-to-menu")
        return static_cast<int>(core::InputAction::ReturnToMenu);
    return -1;
}

core::InputState InputManager::buildInputState(const std::string &context) const {
    core::InputState state;
    state.beginFrame();
    state.setFocused(devices_.focused());

    const ActiveContext *ctx = findContextPtr(context);
    if (!ctx)
        return state;

    evaluateContext(*ctx);

    const auto &cache = resolvedCache_[context];
    for (const auto &actionEntry : ctx->actions) {
        const int mapped = bridgeAction(actionEntry.name);
        if (mapped < 0)
            continue;
        auto it = cache.find(actionEntry.name);
        if (it != cache.end()) {
            core::ActionState actionState;
            actionState.held = it->second.state.held;
            actionState.pressed = it->second.state.pressed;
            actionState.released = it->second.state.released;
            state.setAction(static_cast<core::InputAction>(mapped), actionState);
        }
    }

    // Bridge look actions to mouse motion for the camera.
    state.addMouseMotion(actionValue(context, "look-x"), actionValue(context, "look-y"));

    return state;
}

} // namespace fps::input
