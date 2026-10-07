#include "engine/core/command-line.hpp"

#include <charconv>
#include <stdexcept>
#include <string>

namespace fps::core {

ApplicationOptions parseCommandLine(std::span<const std::string_view> arguments) {
    ApplicationOptions options;
    std::array<bool, inputActionCount> rebound{};
    bool weaponSpecified = false;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const auto argument = arguments[i];
        if (argument == "--help" && !options.showHelp) {
            options.showHelp = true;
        } else if (argument == "--version" && !options.showVersion) {
            options.showVersion = true;
        } else if (argument == "--log-file" && !options.logFile) {
            if (++i == arguments.size() || arguments[i].empty() || arguments[i].starts_with("--")) {
                throw std::invalid_argument("--log-file requires a nonempty file path");
            }
            options.logFile = std::filesystem::path(std::string(arguments[i]));
        } else if (argument == "--frames" && !options.frameLimit) {
            if (++i == arguments.size()) {
                throw std::invalid_argument("--frames requires an integer from 1 to 1000000");
            }
            const auto value = arguments[i];
            std::uint32_t frames = 0;
            const auto result = std::from_chars(value.data(), value.data() + value.size(), frames);
            if (result.ec != std::errc{} || result.ptr != value.data() + value.size() ||
                frames == 0 || frames > 1000000) {
                throw std::invalid_argument("--frames requires an integer from 1 to 1000000");
            }
            options.frameLimit = frames;
        } else if (argument == "--weapon" && !weaponSpecified) {
            if (++i == arguments.size() || arguments[i].empty() || arguments[i].starts_with("--")) {
                throw std::invalid_argument("--weapon requires rifle-a or rifle-b");
            }
            if (arguments[i] == "rifle-a")
                options.weapon = "gameobjects/rifle-a.fpsobj";
            else if (arguments[i] == "rifle-b")
                options.weapon = "gameobjects/rifle-b.fpsobj";
            else
                throw std::invalid_argument("--weapon must be rifle-a or rifle-b");
            weaponSpecified = true;
        } else if (argument == "--no-render" && options.render) {
            options.render = false;
        } else if (argument == "--require-validation" && !options.requireValidation) {
            options.requireValidation = true;
        } else if (argument == "--bind") {
            if (++i == arguments.size()) {
                throw std::invalid_argument("--bind requires action=button; run --help for names");
            }
            const auto value = arguments[i];
            const auto separator = value.find('=');
            const auto action = parseInputAction(value.substr(0, separator));
            const auto button = separator == std::string_view::npos
                                    ? std::nullopt
                                    : parseInputButton(value.substr(separator + 1));
            if (!action || !button) {
                throw std::invalid_argument(
                    "invalid input binding; use action=button names from --help");
            }
            const auto index = static_cast<std::size_t>(*action);
            if (rebound[index]) {
                throw std::invalid_argument("duplicate binding for the same action");
            }
            options.bindings[index] = *button;
            rebound[index] = true;
        } else {
            throw std::invalid_argument("unknown or duplicate option: " + std::string(argument));
        }
    }
    if (!options.render && options.requireValidation) {
        throw std::invalid_argument("--require-validation cannot be combined with --no-render");
    }
    if (weaponSpecified && !options.render)
        throw std::invalid_argument("--weapon requires rendered gameplay");
    return options;
}

} // namespace fps::core
