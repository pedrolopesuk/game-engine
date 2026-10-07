#pragma once

#include "engine/core/input.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

namespace fps::core {

struct ApplicationOptions {
    bool showHelp = false;
    bool showVersion = false;
    std::optional<std::filesystem::path> logFile;
    // Absent means interactive run-until-close. Bounded launches are for tests/demos only.
    std::optional<std::uint32_t> frameLimit;
    // Project-relative starter weapon Blueprint (`gameobjects/rifle-a.fpsobj` by default).
    std::filesystem::path weapon = "gameobjects/rifle-a.fpsobj";
    InputBindings bindings = defaultInputBindings();
    bool render = true;
    bool requireValidation = false;
};

// Arguments exclude argv[0]. Unknown, duplicate, or incomplete options throw invalid_argument.
// Returned paths own their storage; no view into argv survives parsing.
ApplicationOptions parseCommandLine(std::span<const std::string_view> arguments);

} // namespace fps::core
