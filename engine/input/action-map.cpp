#include "engine/input/action-map.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <sstream>
#include <string>

namespace fps::input {

namespace {

// Key name → engine key code (int). Values use SDL scancode numbers so the Window's
// existing SDL event translation and this parser agree without the input module
// depending on SDL headers.
int keyNameToCode(std::string_view name) {
    if (name.size() == 1 && name[0] >= '1' && name[0] <= '9')
        return 30 + (name[0] - '1'); // SDL_SCANCODE_1 = 30 .. SDL_SCANCODE_9 = 38
    if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z')
        return 4 + (name[0] - 'a'); // SDL_SCANCODE_A = 4
    if (name == "space")
        return 44; // SDL_SCANCODE_SPACE
    if (name == "left-ctrl")
        return 224; // SDL_SCANCODE_LCTRL
    if (name == "left-shift")
        return 225; // SDL_SCANCODE_LSHIFT
    if (name == "left-alt")
        return 226; // SDL_SCANCODE_LALT
    if (name == "right-ctrl")
        return 228; // SDL_SCANCODE_RCTRL
    if (name == "right-shift")
        return 229; // SDL_SCANCODE_RSHIFT
    if (name == "right-alt")
        return 230; // SDL_SCANCODE_RALT
    if (name == "tab")
        return 43; // SDL_SCANCODE_TAB
    if (name == "escape")
        return 41; // SDL_SCANCODE_ESCAPE
    if (name == "return" || name == "enter")
        return 40; // SDL_SCANCODE_RETURN
    if (name == "backspace")
        return 42; // SDL_SCANCODE_BACKSPACE
    if (name == "right")
        return 79; // SDL_SCANCODE_RIGHT
    if (name == "left")
        return 80; // SDL_SCANCODE_LEFT
    if (name == "down")
        return 81; // SDL_SCANCODE_DOWN
    if (name == "up")
        return 82; // SDL_SCANCODE_UP
    return -1;
}

int mouseNameToCode(std::string_view name) {
    // SDL button numbering: 1=left, 2=middle, 3=right.
    if (name == "left")
        return 1;
    if (name == "middle")
        return 2;
    if (name == "right")
        return 3;
    return -1;
}

bool parseGamepadButton(std::string_view name, GamepadButton &out) {
    if (name == "south") {
        out = GamepadButton::South;
        return true;
    }
    if (name == "east") {
        out = GamepadButton::East;
        return true;
    }
    if (name == "west") {
        out = GamepadButton::West;
        return true;
    }
    if (name == "north") {
        out = GamepadButton::North;
        return true;
    }
    if (name == "left-shoulder") {
        out = GamepadButton::LeftShoulder;
        return true;
    }
    if (name == "right-shoulder") {
        out = GamepadButton::RightShoulder;
        return true;
    }
    if (name == "start") {
        out = GamepadButton::Start;
        return true;
    }
    if (name == "back") {
        out = GamepadButton::Back;
        return true;
    }
    if (name == "guide") {
        out = GamepadButton::Guide;
        return true;
    }
    if (name == "left-stick") {
        out = GamepadButton::LeftStick;
        return true;
    }
    if (name == "right-stick") {
        out = GamepadButton::RightStick;
        return true;
    }
    if (name == "dpad-up") {
        out = GamepadButton::DPadUp;
        return true;
    }
    if (name == "dpad-down") {
        out = GamepadButton::DPadDown;
        return true;
    }
    if (name == "dpad-left") {
        out = GamepadButton::DPadLeft;
        return true;
    }
    if (name == "dpad-right") {
        out = GamepadButton::DPadRight;
        return true;
    }
    return false;
}

bool parseGamepadAxis(std::string_view name, GamepadAxis &out) {
    if (name == "left-x") {
        out = GamepadAxis::LeftX;
        return true;
    }
    if (name == "left-y") {
        out = GamepadAxis::LeftY;
        return true;
    }
    if (name == "right-x") {
        out = GamepadAxis::RightX;
        return true;
    }
    if (name == "right-y") {
        out = GamepadAxis::RightY;
        return true;
    }
    if (name == "left-trigger") {
        out = GamepadAxis::LeftTrigger;
        return true;
    }
    if (name == "right-trigger") {
        out = GamepadAxis::RightTrigger;
        return true;
    }
    return false;
}

float parseFloat(std::string_view text, bool &ok) {
    float result = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end) {
        ok = false;
        return 0;
    }
    ok = true;
    return result;
}

std::string_view trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r");
    if (first == std::string_view::npos)
        return {};
    return s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}

} // namespace

const ActionEntry *ContextDefinition::findAction(const std::string &actionName) const {
    const auto it = std::find_if(actions.begin(), actions.end(),
                                 [&](const ActionEntry &a) { return a.name == actionName; });
    return it == actions.end() ? nullptr : &*it;
}

const ContextDefinition *ActionMap::findContext(const std::string &contextName) const {
    const auto it = std::find_if(contexts.begin(), contexts.end(),
                                 [&](const ContextDefinition &c) { return c.name == contextName; });
    return it == contexts.end() ? nullptr : &*it;
}

ActionMap loadActionMap(const std::filesystem::path &path, std::vector<ActionMapError> &errors) {
    std::ifstream file(path);
    if (!file) {
        errors.push_back({"could not open action-map file: " + path.string()});
        return {};
    }
    return parseActionMap(file, errors);
}

RebindSet loadRebindSet(const std::filesystem::path &path, std::vector<ActionMapError> &errors) {
    std::ifstream file(path);
    if (!file) {
        errors.push_back({"could not open rebinding file: " + path.string()});
        return {};
    }
    return parseRebindSet(file, errors);
}

static Binding parseBindingLine(std::string_view spec, std::vector<ActionMapError> &errors) {
    Binding binding;
    std::istringstream tokens{std::string(spec)};
    std::string kind;
    tokens >> kind;

    if (kind == "keyboard") {
        binding.target.kind = BindingTarget::Kind::KeyboardKey;
        std::string keyName;
        tokens >> keyName;
        const auto code = keyNameToCode(keyName);
        if (code < 0) {
            errors.push_back({"unknown keyboard key: " + keyName});
            return binding;
        }
        binding.target.keyCode = code;
    } else if (kind == "mouse") {
        binding.target.kind = BindingTarget::Kind::MouseButton;
        std::string buttonName;
        tokens >> buttonName;
        const auto code = mouseNameToCode(buttonName);
        if (code < 0) {
            errors.push_back({"unknown mouse button: " + buttonName});
            return binding;
        }
        binding.target.mouseButton = code;
    } else if (kind == "mouse-wheel-up" || kind == "mouse-wheel-down") {
        binding.target.kind = BindingTarget::Kind::MouseWheel;
        binding.target.wheelDirection = (kind == "mouse-wheel-up") ? 1 : -1;
    } else if (kind == "mouse-motion-x" || kind == "mouse-motion-y") {
        binding.target.kind = BindingTarget::Kind::MouseMotion;
        binding.target.motionX = (kind == "mouse-motion-x");
    } else if (kind == "gamepad-button") {
        binding.target.kind = BindingTarget::Kind::GamepadButton;
        std::string buttonName;
        tokens >> buttonName;
        if (!parseGamepadButton(buttonName, binding.target.gamepadButton)) {
            errors.push_back({"unknown gamepad button: " + buttonName});
            return binding;
        }
    } else if (kind == "gamepad-axis") {
        binding.target.kind = BindingTarget::Kind::GamepadAxis;
        std::string axisName;
        tokens >> axisName;
        if (!parseGamepadAxis(axisName, binding.target.gamepadAxis)) {
            errors.push_back({"unknown gamepad axis: " + axisName});
            return binding;
        }
        if (binding.target.gamepadAxis == GamepadAxis::LeftTrigger ||
            binding.target.gamepadAxis == GamepadAxis::RightTrigger) {
            binding.target.axisDirection = 0; // triggers are one-directional (0..1)
        }
    } else {
        errors.push_back({"unknown binding kind: " + kind});
        return binding;
    }

    // Parse optional trailing modifiers: deadzone, threshold, invert, scale, negative, positive.
    std::string option;
    while (tokens >> option) {
        if (option == "deadzone") {
            std::string val;
            tokens >> val;
            bool ok = false;
            const auto f = parseFloat(val, ok);
            if (!ok || f < 0 || f > 1) {
                errors.push_back({"invalid deadzone: " + val});
                continue;
            }
            binding.deadZone = f;
        } else if (option == "threshold") {
            std::string val;
            tokens >> val;
            bool ok = false;
            const auto f = parseFloat(val, ok);
            if (!ok || f < 0 || f > 1) {
                errors.push_back({"invalid threshold: " + val});
                continue;
            }
            binding.threshold = f;
        } else if (option == "invert") {
            binding.invert = true;
        } else if (option == "scale") {
            std::string val;
            tokens >> val;
            bool ok = false;
            const auto f = parseFloat(val, ok);
            if (!ok || f <= 0) {
                errors.push_back({"invalid scale: " + val});
                continue;
            }
            binding.scale = f;
        } else if (option == "negative") {
            binding.target.axisDirection = 1;
        } else if (option == "positive") {
            binding.target.axisDirection = 2;
        } else if (option == "modifiers") {
            // Consume modifier names until end of line.
            std::string modName;
            while (tokens >> modName) {
                unsigned mod = 0;
                if (modName == "ctrl")
                    mod = Ctrl;
                else if (modName == "shift")
                    mod = Shift;
                else if (modName == "alt")
                    mod = Alt;
                else if (modName == "left-ctrl")
                    mod = LeftCtrl;
                else if (modName == "right-ctrl")
                    mod = RightCtrl;
                else if (modName == "left-shift")
                    mod = LeftShift;
                else if (modName == "right-shift")
                    mod = RightShift;
                else if (modName == "left-alt")
                    mod = LeftAlt;
                else if (modName == "right-alt")
                    mod = RightAlt;
                else if (modName == "gamepad-left-shoulder")
                    mod = GamepadLeftShoulder;
                else if (modName == "gamepad-right-shoulder")
                    mod = GamepadRightShoulder;
                else {
                    errors.push_back({"unknown modifier: " + modName});
                    continue;
                }
                binding.modifiers |= mod;
            }
        } else {
            errors.push_back({"unknown binding option: " + option});
        }
    }
    return binding;
}

ActionMap parseActionMap(std::istream &input, std::vector<ActionMapError> &errors) {
    ActionMap map;
    std::string line;
    int lineNumber = 0;
    ContextDefinition *currentContext = nullptr;
    ActionEntry *currentAction = nullptr;

    while (std::getline(input, line)) {
        ++lineNumber;
        const auto text = trim(line);
        if (text.empty() || text[0] == '#')
            continue;

        std::istringstream parser{std::string(text)};
        std::string keyword;
        parser >> keyword;

        if (keyword == "fps-input-map") {
            unsigned version = 0;
            parser >> version;
            if (version != 1) {
                errors.push_back({"unsupported action-map version: " + std::to_string(version) +
                                  " at line " + std::to_string(lineNumber)});
                return map;
            }
            map.version = version;
        } else if (keyword == "context") {
            std::string name;
            int priority = 0;
            std::string priStr;
            parser >> name;
            parser >> priStr; // "priority"
            parser >> priority;
            if (priStr != "priority" || name.empty()) {
                errors.push_back({"malformed context at line " + std::to_string(lineNumber)});
                continue;
            }
            map.contexts.push_back({name, priority, {}});
            currentContext = &map.contexts.back();
            currentAction = nullptr;
        } else if (keyword == "action") {
            std::string name;
            parser >> name;
            if (!currentContext || name.empty()) {
                errors.push_back({"action outside context at line " + std::to_string(lineNumber)});
                continue;
            }
            currentContext->actions.push_back({name, {}});
            currentAction = &currentContext->actions.back();
        } else if (keyword == "keyboard" || keyword == "mouse" || keyword == "mouse-motion-x" ||
                   keyword == "mouse-motion-y" || keyword == "mouse-wheel-up" ||
                   keyword == "mouse-wheel-down" || keyword == "gamepad-button" ||
                   keyword == "gamepad-axis") {
            if (!currentAction) {
                errors.push_back({"binding outside action at line " + std::to_string(lineNumber)});
                continue;
            }
            auto binding = parseBindingLine(text, errors);
            currentAction->bindings.push_back(binding);
        } else if (keyword == "endcontext") {
            currentContext = nullptr;
            currentAction = nullptr;
        } else {
            errors.push_back(
                {"unknown keyword '" + keyword + "' at line " + std::to_string(lineNumber)});
        }
    }
    if (currentContext) {
        errors.push_back({"unterminated context '" + currentContext->name + "'"});
    }
    return map;
}

RebindSet parseRebindSet(std::istream &input, std::vector<ActionMapError> &errors) {
    RebindSet rebind;
    std::string line;
    int lineNumber = 0;
    std::string currentContext;
    std::string currentAction;
    // Accumulate bindings for the current (context, action) until the next action or context.
    std::vector<Binding> pendingBindings;

    auto flushPending = [&]() {
        if (!currentContext.empty() && !currentAction.empty() && !pendingBindings.empty()) {
            rebind.entries.push_back({currentContext, currentAction, pendingBindings});
        }
        pendingBindings.clear();
    };

    while (std::getline(input, line)) {
        ++lineNumber;
        const auto text = trim(line);
        if (text.empty() || text[0] == '#')
            continue;

        std::istringstream parser{std::string(text)};
        std::string keyword;
        parser >> keyword;

        if (keyword == "fps-input-rebind") {
            unsigned version = 0;
            parser >> version;
            if (version != 1) {
                errors.push_back({"unsupported rebind version: " + std::to_string(version)});
                return rebind;
            }
            rebind.version = version;
        } else if (keyword == "context") {
            flushPending();
            std::string name;
            parser >> name;
            currentContext = name;
            currentAction.clear();
        } else if (keyword == "action") {
            flushPending();
            std::string name;
            parser >> name;
            if (currentContext.empty()) {
                errors.push_back(
                    {"rebinding action outside context at line " + std::to_string(lineNumber)});
            }
            currentAction = name;
        } else if (keyword == "keyboard" || keyword == "mouse" || keyword == "mouse-motion-x" ||
                   keyword == "mouse-motion-y" || keyword == "mouse-wheel-up" ||
                   keyword == "mouse-wheel-down" || keyword == "gamepad-button" ||
                   keyword == "gamepad-axis") {
            if (currentAction.empty()) {
                errors.push_back(
                    {"rebinding binding outside action at line " + std::to_string(lineNumber)});
                continue;
            }
            auto binding = parseBindingLine(text, errors);
            pendingBindings.push_back(binding);
        } else if (keyword == "endcontext") {
            flushPending();
            currentContext.clear();
            currentAction.clear();
        } else {
            errors.push_back(
                {"unknown keyword '" + keyword + "' at line " + std::to_string(lineNumber)});
        }
    }
    flushPending();
    return rebind;
}

void applyRebinds(ActionMap &map, const RebindSet &rebind) {
    for (const auto &entry : rebind.entries) {
        auto *context = map.findContext(entry.context);
        if (!context)
            continue;
        auto *action = const_cast<ActionEntry *>(context->findAction(entry.action));
        if (!action)
            continue;
        action->bindings = entry.bindings;
    }
}

} // namespace fps::input
