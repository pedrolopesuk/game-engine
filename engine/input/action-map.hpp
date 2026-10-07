#pragma once

// Data-driven action map: named contexts with priority, named actions and bindings.
// Loaded from a versioned text asset (fps-input-map 1).

#include "engine/input/input-events.hpp"

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace fps::input {

// One named action with one or more alternative bindings.
struct ActionEntry {
    std::string name;
    std::vector<Binding> bindings;
};

// A context owns an action map and a priority for the context stack.
struct ContextDefinition {
    std::string name;
    int priority = 0;
    std::vector<ActionEntry> actions;

    // Looks up an action by name within this context. Returns nullptr if absent.
    const ActionEntry *findAction(const std::string &actionName) const;
};

// A loaded action map containing all contexts defined in an asset.
struct ActionMap {
    unsigned version = 1;
    std::vector<ContextDefinition> contexts;

    // Looks up a context by name. Returns nullptr if absent.
    const ContextDefinition *findContext(const std::string &contextName) const;
};

// Parses the text format and returns diagnostics for malformed content.
// The format is versioned (fps-input-map 1) and line-based:
//
//   fps-input-map 1
//   context gameplay priority 100
//   action move-forward
//     keyboard w
//     gamepad-button south
//     gamepad-axis left-y deadzone 0.2 invert
//   endcontext
//
struct ActionMapError {
    std::string message;
};

ActionMap loadActionMap(const std::filesystem::path &path, std::vector<ActionMapError> &errors);
ActionMap parseActionMap(std::istream &input, std::vector<ActionMapError> &errors);

// Rebinding overrides: per-context, per-action replacement bindings.
struct RebindEntry {
    std::string context;
    std::string action;
    std::vector<Binding> bindings;
};

struct RebindSet {
    unsigned version = 1;
    std::vector<RebindEntry> entries;
};

RebindSet loadRebindSet(const std::filesystem::path &path, std::vector<ActionMapError> &errors);
RebindSet parseRebindSet(std::istream &input, std::vector<ActionMapError> &errors);

// Applies rebinding overrides from `rebind` onto `map`. For each matching action,
// the existing bindings are replaced; actions/contexts not listed in `rebind` are
// left untouched.
void applyRebinds(ActionMap &map, const RebindSet &rebind);

} // namespace fps::input
