#include "engine/core/command-line.hpp"
#include "engine/core/input.hpp"
#include "engine/core/timing.hpp"

#include <array>
#include <cmath>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

void require(bool condition, std::string_view description) {
    if (!condition) {
        throw std::runtime_error(std::string(description));
    }
}

template <typename Function> void rejects(Function function) {
    try {
        function();
    } catch (const std::invalid_argument &) {
        return;
    }
    throw std::runtime_error("invalid input accepted");
}

void inputChecks() {
    using namespace fps::core;
    InputState input;
    input.setButton(InputButton::W, true);
    require(input.moveY() == 0, "unfocused input must be ignored");
    input.setFocused(true);
    input.setButton(InputButton::W, true);
    require(input.moveY() == 1 && input.action(InputAction::MoveForward).pressed,
            "press must generate intent and transition");
    input.beginFrame();
    input.setButton(InputButton::W, true);
    require(input.moveY() == 1 && !input.action(InputAction::MoveForward).pressed,
            "held/repeated input must not generate another press");
    input.setButton(InputButton::S, true);
    require(input.moveY() == 0, "opposing movement actions cancel");
    input.setButton(InputButton::W, false);
    require(input.moveY() == -1 && input.action(InputAction::MoveForward).released,
            "release must update intent and transition");
    input.setButton(InputButton::MouseLeft, true);
    input.addMouseMotion(3, -2);
    input.addMouseMotion(4, 1);
    require(input.mouseX() == 7 && input.mouseY() == -1,
            "relative motion must accumulate unscaled");
    input.setFocused(false);
    require(input.moveY() == 0 && !input.action(InputAction::Fire).held &&
                input.action(InputAction::Fire).released &&
                !input.action(InputAction::Fire).pressed && input.mouseX() == 0 &&
                input.mouseY() == 0,
            "focus loss must clear held, pending press, and motion state");
    input.setFocused(true);
    input.beginFrame();
    require(!input.action(InputAction::Fire).released && input.moveY() == 0,
            "regaining focus must not restore stale intent");
    input.setButton(InputButton::Space, true);
    input.setButton(InputButton::Space, false);
    require(!input.action(InputAction::Jump).held && input.action(InputAction::Jump).pressed &&
                input.action(InputAction::Jump).released,
            "a tap within one frame must preserve both transitions");
    input.addMouseMotion(std::numeric_limits<float>::infinity(), 1);
    require(input.mouseX() == 0, "nonfinite motion must be ignored");

    const std::array<std::string_view, 4> arguments{"--bind", "move-forward=f", "--bind",
                                                    "fire=mouse-right"};
    const auto options = parseCommandLine(arguments);
    InputState rebound(options.bindings);
    rebound.setFocused(true);
    rebound.setButton(InputButton::W, true);
    require(rebound.moveY() == 0, "rebound action must no longer use the default key");
    rebound.setButton(InputButton::F, true);
    rebound.setButton(InputButton::MouseRight, true);
    require(rebound.moveY() == 1 && rebound.action(InputAction::Fire).held,
            "validated keyboard and mouse overrides must reach input intent");
    for (const auto binding :
         {"", "move-forward", "move-forward=", "unknown=w", "fire=tab", "fire=x=y"}) {
        rejects([&] { parseCommandLine(std::array<std::string_view, 2>{"--bind", binding}); });
    }
    rejects([] { parseCommandLine(std::array<std::string_view, 1>{"--bind"}); });
    rejects([] {
        parseCommandLine(std::array<std::string_view, 4>{"--bind", "fire=f", "--bind", "fire=g"});
    });
    auto invalid = defaultInputBindings();
    invalid[0] = InputButton::Count;
    rejects([&] { InputState state(invalid); });
}

void timingChecks() {
    using namespace fps::core;
    FrameTiming timing;
    require(timing.statistics().count == 0, "empty timing stats must be defined");
    const auto normal = timing.record(0.016);
    require(normal.realSeconds == normal.clampedSeconds, "normal deltas must be preserved");
    const auto stalled = timing.record(2);
    require(stalled.realSeconds == 2 && stalled.clampedSeconds == 0.25,
            "stalls must be clamped only for simulation-facing delta");
    require(timing.statistics().maximumSeconds == 2, "diagnostics must not conceal stalls");
    for (int i = 0; i < 120; ++i) {
        timing.record(0.02);
    }
    const auto stats = timing.statistics();
    require(stats.count == 120 && std::abs(stats.averageSeconds - 0.02) < 1e-12 &&
                stats.maximumSeconds == 0.02,
            "rolling history must evict old stall samples");
    for (const auto invalid : {-1.0, std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::quiet_NaN()}) {
        rejects([&] { timing.record(invalid); });
        rejects([&] { FrameTiming invalidTiming(invalid); });
    }
    rejects([] { FrameTiming invalid(0); });
    FrameClock clock;
    require(clock.tick() >= 0 && clock.tick() >= 0, "clock ticks must be monotonic");
}

} // namespace

int main() {
    try {
        inputChecks();
        timingChecks();
        std::cout << "Input focus/transitions/bindings and timing checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
