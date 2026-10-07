#include "engine/core/application.hpp"
#include "engine/core/command-line.hpp"

#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

int main(int argc, char **argv) {
    try {
        std::vector<std::string_view> arguments;
        for (int i = 1; i < argc; ++i) {
            arguments.emplace_back(argv[i]);
        }
        const auto options = fps::core::parseCommandLine(arguments);
        if (options.showHelp) {
            std::cout << "FPS Starter - project-backed FPS sandbox\n"
                         "Usage: fps_sandbox [--help] [--version] [--log-file PATH] [--frames N] "
                         "[--weapon rifle-a|rifle-b] [--bind action=button]\n"
                         "Opens a depth-tested 3D scene; close the window to exit.\n"
                         "--log-file appends logs; parent directory must already exist.\n"
                         "--frames bounds a test/demo launch (1..1000000 loop iterations).\n";
            std::cout
                << "--bind action=button overrides one action; repeat for different actions.\n"
                   "Actions: move-forward, move-back, move-left, move-right, jump, sprint, fire, "
                   "reload, reset, pause, return-to-menu.\n"
                   "Buttons: a..z, space, left-shift, left-ctrl, mouse-left/right/middle.\n"
                   "Defaults: WASD, Space jump, Left Shift sprint, F reset, LMB fire, R reload.\n"
                   "Tab toggles mouse capture; Esc releases it; focus loss resets input.\n"
                   "Start with Space, pause with P, restart with F, return with Q.\n"
                   "WASD walks with collision/gravity; captured mouse aims at authored targets.\n"
                   "Choose the data-backed rifle with --weapon rifle-a|rifle-b; simulation uses "
                   "60 Hz ticks.\n";
            std::cout << "--no-render runs the SDL-only shell (headless/dummy video tests).\n"
                         "--require-validation fails if Khronos validation/debug layers are "
                         "unavailable.\n"
                         "Vulkan 1.1 graphics/presentation and a driver loader are required by "
                         "default.\n";
            return 0;
        }
        if (options.showVersion) {
            std::cout << "FPS Engine " << FPS_ENGINE_VERSION << '\n';
            return 0;
        }
        fps::core::runApplication(options);
        return 0;
    } catch (const std::invalid_argument &error) {
        std::cerr << "level=error subsystem=command-line event=invalid-options detail="
                  << error.what() << "; run fps_sandbox --help\n";
        return 2;
    } catch (const std::exception &error) {
        std::cerr << "level=error subsystem=application event=startup-failed detail="
                  << error.what() << '\n';
        return 1;
    }
}
