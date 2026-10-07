#include "engine/core/command-line.hpp"
#include "engine/core/log.hpp"

#include <array>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

void require(bool condition, std::string_view description) {
    if (!condition) {
        throw std::runtime_error(std::string(description));
    }
}

template <std::size_t N> void rejects(const std::array<std::string_view, N> &arguments) {
    try {
        fps::core::parseCommandLine(arguments);
    } catch (const std::invalid_argument &) {
        return;
    }
    throw std::runtime_error("invalid command line was accepted");
}

} // namespace

int main() {
    try {
        const auto defaults = fps::core::parseCommandLine({});
        require(!defaults.showHelp && !defaults.showVersion && !defaults.logFile &&
                    !defaults.frameLimit && defaults.render && !defaults.requireValidation &&
                    defaults.weapon == "gameobjects/rifle-a.fpsobj",
                "default options must not enable optional behavior");
        const std::array<std::string_view, 4> arguments{"--help", "--version", "--log-file",
                                                        "logs/session with spaces.log"};
        const auto options = fps::core::parseCommandLine(arguments);
        require(options.showHelp && options.showVersion, "information flags must parse");
        require(options.logFile == "logs/session with spaces.log", "log path must be preserved");
        rejects(std::array<std::string_view, 1>{"--unknown"});
        rejects(std::array<std::string_view, 1>{"--log-file"});
        rejects(std::array<std::string_view, 2>{"--log-file", ""});
        rejects(std::array<std::string_view, 2>{"--log-file", "--help"});
        rejects(std::array<std::string_view, 2>{"--help", "--help"});
        rejects(std::array<std::string_view, 2>{"--version", "--version"});
        rejects(std::array<std::string_view, 4>{"--log-file", "a", "--log-file", "b"});
        const auto bounded =
            fps::core::parseCommandLine(std::array<std::string_view, 2>{"--frames", "3"});
        require(bounded.frameLimit == 3u, "bounded run must parse its limit");
        rejects(std::array<std::string_view, 1>{"--frames"});
        for (const auto value : {"", "0", "-1", "+1", "abc", "1x", "1000001", "4294967296"}) {
            rejects(std::array<std::string_view, 2>{"--frames", value});
        }
        rejects(std::array<std::string_view, 4>{"--frames", "1", "--frames", "2"});
        const auto rifleB =
            fps::core::parseCommandLine(std::array<std::string_view, 2>{"--weapon", "rifle-b"});
        require(rifleB.weapon == "gameobjects/rifle-b.fpsobj",
                "the alternate starter Blueprint must be selectable at launch");
        rejects(std::array<std::string_view, 2>{"--weapon", "unknown"});
        rejects(std::array<std::string_view, 4>{"--weapon", "rifle-a", "--weapon", "rifle-b"});
        rejects(std::array<std::string_view, 3>{"--no-render", "--weapon", "rifle-b"});
        require(fps::core::parseInputAction("pause") == fps::core::InputAction::Pause &&
                    fps::core::parseInputAction("return-to-menu") ==
                        fps::core::InputAction::ReturnToMenu,
                "starter game flow controls must use the engine action bindings");
        rejects(std::array<std::string_view, 2>{"--no-render", "--no-render"});
        rejects(std::array<std::string_view, 2>{"--require-validation", "--require-validation"});
        rejects(std::array<std::string_view, 2>{"--no-render", "--require-validation"});
        for (int i = 0; i < 2; ++i) {
            fps::core::Log log(std::nullopt);
            log.info("subsystem=core event=lifecycle-test");
            log.flush();
        }
        std::cout << "Core options and repeated lifecycle checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
