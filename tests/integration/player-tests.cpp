#include "engine/core/timing.hpp"
#include "engine/physics/world.hpp"
#include "gameplay/fps/player.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const char *message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
template <typename Function> void rejects(Function function, const char *message) {
    try {
        function();
    } catch (const std::exception &error) {
        require(std::string(error.what()).find(message) != std::string::npos,
                "wrong rejection cause");
        return;
    }
    throw std::runtime_error("invalid physics/player data was accepted");
}

struct TemporaryRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-player-tests-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryRoot() {
        require(std::filesystem::create_directory(path), "new fixture root required");
    }
    ~TemporaryRoot() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

fps::gameplay::PlayerFrame simulate(unsigned rate) {
    fps::gameplay::Player player;
    fps::core::InputState input;
    input.setFocused(true);
    input.setButton(fps::core::InputButton::A, true);
    fps::gameplay::PlayerFrame state;
    for (unsigned frame = 0; frame < rate; ++frame) {
        input.beginFrame();
        state = player.advance(input, 1.0 / rate);
    }
    require(state.ticks == 60, "one second must produce sixty ticks at every render rate");
    require(std::abs(state.state.feet.x + 4) < .02f, "movement must travel four meters per second");
    return state;
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_player_tests <built-assets-root>");
        using namespace fps;
        const auto tuning = gameplay::loadPlayerConfig(argv[1]);
        require(tuning.speed == 4 && tuning.jumpSpeed == 5, "built tuning must be used");
        core::FixedStepper budget;
        const auto stalled = budget.advance(.25);
        require(stalled.count == 8 && std::abs(stalled.droppedSeconds - 7.0 / 60) < 1e-8 &&
                    stalled.alpha < 1e-6,
                "stall budget must drop excess whole ticks");
        require(budget.advance(0).count == 0, "dropped backlog must not be caught up later");
        rejects([&] { budget.advance(-1); }, "clamped delta");
        rejects([&] { budget.advance(std::numeric_limits<double>::quiet_NaN()); }, "clamped delta");
        rejects([] { core::FixedStepper invalid(0); }, "fixed step");
        const auto thirty = simulate(30);
        for (const auto rate : {60u, 120u, 144u}) {
            const auto other = simulate(rate);
            require(std::abs(other.state.feet.x - thirty.state.feet.x) < 1e-5f &&
                        std::abs(other.state.feet.y - thirty.state.feet.y) < 1e-5f,
                    "render frequency must not change physical position");
        }
        {
            physics::World fall({{2, 3, 2}, 9.81f, 5});
            physics::World independent;
            for (int tick = 0; tick < 180; ++tick) {
                fall.step({}, false);
                independent.step({}, false);
            }
            require(fall.state().grounded && std::abs(fall.state().feet.y) < .04f,
                    "falling character must land on floor, not pass through it");
            require(independent.state().grounded,
                    "concurrent worlds must retain shared type registration");
        }
        {
            physics::World world;
            for (int tick = 0; tick < 180; ++tick) {
                world.step({0, 0, -8}, false);
            }
            require(world.state().feet.z > .02f && world.state().feet.z < .15f,
                    "player must stop at near object's front face with capsule radius");
            require(world.state().grounded, "wall contact must preserve floor grounding");
            world.reset();
            for (int tick = 0; tick < 180; ++tick) {
                world.step({8, 0, 0}, false);
            }
            require(world.state().feet.x < 7.6f && world.state().feet.x > 7.4f,
                    "player must collide with perimeter wall, not leave arena");
            rejects([&] { world.step({0, 1, 0}, false); }, "horizontal velocity");
        }
        gameplay::Player player(tuning);
        core::InputState input;
        input.setFocused(true);
        player.advance(input, 1.0 / 60);
        input.beginFrame();
        input.setButton(core::InputButton::Space, true);
        require(player.advance(input, 0).ticks == 1, "jump render frame may have no tick");
        input.beginFrame();
        auto jumped = player.advance(input, 1.0 / 60);
        require(jumped.state.velocity.y > 4 && !jumped.state.grounded,
                "buffered Space press must start a physical jump on the next tick");
        float peak = jumped.state.feet.y;
        for (int tick = 0; tick < 180; ++tick) {
            input.beginFrame();
            if (tick == 12) {
                input.setButton(core::InputButton::Space, false);
                input.setButton(core::InputButton::Space, true);
            }
            const auto frame = player.advance(input, 1.0 / 60);
            peak = std::max(peak, frame.state.feet.y);
            jumped = frame;
        }
        require(
            peak > 1 && peak < 1.35f && jumped.state.grounded &&
                std::abs(jumped.state.feet.y) < .04f,
            "airborne press must not add a second jump; held jump must land without auto-bouncing");
        input.beginFrame();
        input.setButton(core::InputButton::Space, false);
        input.setButton(core::InputButton::Space, true);
        player.advance(input, 0);
        input.setFocused(false);
        input.beginFrame();
        const auto cancelled = player.advance(input, 1.0 / 60);
        require(cancelled.state.grounded, "focus loss must cancel buffered jump");
        input.setFocused(true);
        input.beginFrame();
        input.setButton(core::InputButton::A, true);
        input.setButton(core::InputButton::W, true);
        gameplay::Player diagonal;
        const auto start = diagonal.advance(input, 0).state.feet;
        for (int i = 0; i < 30; ++i) {
            input.beginFrame();
            jumped = diagonal.advance(input, 1.0 / 60);
        }
        const auto dx = jumped.state.feet.x - start.x;
        const auto dz = jumped.state.feet.z - start.z;
        require(std::abs(std::sqrt(dx * dx + dz * dz) - 2) < .02f,
                "diagonal speed must be normalized");
        input.setFocused(false);
        input.beginFrame();
        const auto stopped = diagonal.advance(input, 1.0 / 60);
        require(stopped.state.velocity.x == 0 && stopped.state.velocity.z == 0,
                "focus loss must stop horizontal intent");
        input.setFocused(true);
        input.beginFrame();
        input.setButton(core::InputButton::F, true);
        const auto reset = diagonal.advance(input, 1.0 / 60);
        require(std::abs(reset.state.feet.x) < .01f && reset.state.feet.z == 3,
                "reset action must restore spawn on a tick");
        TemporaryRoot fixture;
        const std::string valid = "version=1\nspeed=4\nsprint-speed=8\njump-speed=5\ngravity=9."
                                  "81\nsensitivity=0.0025\ninvert-look=0\n";
        for (const auto &invalid : {std::string("version=2\n"), valid + "speed=3\n",
                                    valid + "unknown=2\n", std::string("version=1\nspeed=nan\n")}) {
            {
                std::ofstream file(fixture.path / "player.cfg");
                file << invalid;
            }
            rejects([&] { gameplay::loadPlayerConfig(fixture.path); },
                    "player configuration failed");
        }
        {
            std::ofstream file(fixture.path / "player.cfg");
            file << valid;
        }
        require(gameplay::loadPlayerConfig(fixture.path).speed == 4,
                "configuration recovery must work");
        auto invalid = tuning;
        invalid.gravity = std::numeric_limits<float>::infinity();
        rejects([&] { gameplay::Player rejected(invalid); }, "finite ranges");
        std::cout << "Actual Jolt floor/wall/gravity/jump, fixed-step equivalence, input/reset and "
                     "tuning checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
