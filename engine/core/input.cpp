#include "engine/core/input.hpp"

#include <cmath>
#include <stdexcept>

namespace fps::core {

InputBindings defaultInputBindings() {
    return {
        InputButton::W,       InputButton::S,         InputButton::A,         InputButton::D,
        InputButton::Space,   InputButton::LeftShift, InputButton::MouseLeft, InputButton::R,
        InputButton::F,       InputButton::P,         InputButton::Q,         InputButton::Unbound,
        InputButton::Unbound, InputButton::Unbound,   InputButton::Unbound,   InputButton::Unbound,
        InputButton::Unbound, InputButton::Unbound,   InputButton::Unbound,   InputButton::Unbound,
        InputButton::Unbound, InputButton::Unbound,   InputButton::Unbound};
}

std::optional<InputAction> parseInputAction(std::string_view name) {
    constexpr std::array names{"move-forward",
                               "move-back",
                               "move-left",
                               "move-right",
                               "jump",
                               "sprint",
                               "fire",
                               "reload",
                               "reset",
                               "pause",
                               "return-to-menu",
                               "weapon-next",
                               "weapon-previous",
                               "weapon-slot-1",
                               "weapon-slot-2",
                               "weapon-slot-3",
                               "weapon-slot-4",
                               "weapon-slot-5",
                               "weapon-slot-6",
                               "weapon-slot-7",
                               "weapon-slot-8",
                               "weapon-slot-9",
                               "drop",
                               "respawn"};
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (name == names[i]) {
            return static_cast<InputAction>(i);
        }
    }
    return std::nullopt;
}

std::optional<InputButton> parseInputButton(std::string_view name) {
    if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z') {
        return static_cast<InputButton>(name[0] - 'a');
    }
    constexpr std::array names{"space",      "left-shift",  "left-ctrl",
                               "mouse-left", "mouse-right", "mouse-middle"};
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (name == names[i]) {
            return static_cast<InputButton>(static_cast<std::size_t>(InputButton::Space) + i);
        }
    }
    return std::nullopt;
}

InputState::InputState(InputBindings bindings) : bindings(bindings) {
    for (const auto button : bindings) {
        if (static_cast<std::size_t>(button) >= inputButtonCount) {
            throw std::invalid_argument("input binding contains an invalid button");
        }
    }
}

void InputState::beginFrame() {
    for (auto &action : actions) {
        action.pressed = false;
        action.released = false;
    }
    lookX = 0;
    lookY = 0;
}

void InputState::setFocused(bool focused) {
    hasFocus = focused;
    if (!focused) {
        for (auto &action : actions) {
            action.pressed = false;
            action.released = action.released || action.held;
            action.held = false;
        }
        lookX = 0;
        lookY = 0;
    }
}

void InputState::setButton(InputButton button, bool down) {
    if (!hasFocus) {
        return;
    }
    for (std::size_t i = 0; i < bindings.size(); ++i) {
        if (bindings[i] == button && actions[i].held != down) {
            actions[i].held = down;
            actions[i].pressed = actions[i].pressed || down;
            actions[i].released = actions[i].released || !down;
        }
    }
}

void InputState::addMouseMotion(float x, float y) {
    if (hasFocus && std::isfinite(x) && std::isfinite(y)) {
        lookX += x;
        lookY += y;
    }
}

void InputState::setAction(InputAction action, const ActionState &state) {
    if (!hasFocus)
        return;
    auto &target = actions[static_cast<std::size_t>(action)];
    target.held = state.held;
    target.pressed = target.pressed || state.pressed;
    target.released = target.released || state.released;
}

const ActionState &InputState::action(InputAction action) const {
    return actions.at(static_cast<std::size_t>(action));
}

bool InputState::focused() const {
    return hasFocus;
}

float InputState::mouseX() const {
    return lookX;
}

float InputState::mouseY() const {
    return lookY;
}

int InputState::moveX() const {
    return static_cast<int>(action(InputAction::MoveRight).held) -
           static_cast<int>(action(InputAction::MoveLeft).held);
}

int InputState::moveY() const {
    return static_cast<int>(action(InputAction::MoveForward).held) -
           static_cast<int>(action(InputAction::MoveBack).held);
}

} // namespace fps::core
