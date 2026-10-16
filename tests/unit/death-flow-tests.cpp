// Death flow (ADR 0067): game mode fields and migration, the state machine, the death camera and
// the shipped death screen widget.
#include "engine/gameplay/death-flow.hpp"
#include "engine/ui/ui-asset.hpp"
#include "engine/ui/ui-runtime.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {

using namespace fps;
using namespace fps::gameplay;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b, float tolerance = 1e-3f) {
    return std::abs(a - b) <= tolerance;
}

std::string readFile(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("cannot read " + path.string());
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

template <typename Function> bool throws(Function function) {
    try {
        function();
    } catch (const std::exception &) {
        return true;
    }
    return false;
}

const char *modeHeader =
    "name \"Test\"\ndefault-pawn \"gameobjects/fps-character.fpsobj\"\ndefault-controller player\n";

void gameModeFormat(const std::filesystem::path &assets) {
    // v6 documents (no death fields) migrate with the legacy behaviour.
    const auto v6 = scene::parseGameMode(std::string("fps-game-mode 6\n") + modeHeader +
                                         "respawn-enabled 1\nrespawn-delay 4\n");
    require(v6.respawnTrigger == scene::RespawnTrigger::Auto && v6.deathScreenWidget.empty() &&
                near(v6.deathFadeSeconds, 1) && v6.deathCamera == scene::DeathCameraMode::Still &&
                near(v6.deathCameraDistance, 4) && near(v6.deathCameraOrbitSpeed, 30),
            "a v6 mode migrates to automatic respawn, no death screen and a still camera");
    require(v6.respawnEnabled && near(v6.respawnDelay, 4), "a v6 mode keeps its respawn rules");
    require(scene::serializeGameMode(v6).starts_with("fps-game-mode 7"),
            "a serialized mode declares version 7");

    // v1 still migrates through every step.
    const auto v1 = scene::parseGameMode(std::string("fps-game-mode 1\n") + modeHeader);
    require(v1.respawnTrigger == scene::RespawnTrigger::Auto && v1.deathScreenWidget.empty(),
            "a v1 mode migrates to the death flow defaults");

    // v7 round trip with every death field.
    scene::GameModeAsset custom;
    custom.defaultPawn = "gameobjects/fps-character.fpsobj";
    custom.respawnEnabled = true;
    custom.respawnTrigger = scene::RespawnTrigger::Manual;
    custom.deathScreenWidget = "ui/death-screen.fpsui";
    custom.deathFadeSeconds = 2.5f;
    custom.deathCamera = scene::DeathCameraMode::OrbitKiller;
    custom.deathCameraDistance = 6;
    custom.deathCameraOrbitSpeed = -45;
    const auto text = scene::serializeGameMode(custom);
    require(text.find("respawn-trigger manual") != std::string::npos &&
                text.find("death-camera orbit-killer") != std::string::npos,
            "the death fields are serialized by name");
    require(scene::parseGameMode(text) == custom, "a v7 mode round-trips its death fields");

    // Validation.
    const auto bad = [&](const std::string &line) {
        return throws([&] {
            (void)scene::parseGameMode(std::string("fps-game-mode 7\n") + modeHeader + line);
        });
    };
    require(bad("respawn-trigger sometimes\n"), "an unknown respawn trigger is rejected");
    require(bad("death-camera spin\n"), "an unknown death camera is rejected");
    require(bad("death-fade-seconds -1\n"), "a negative fade is rejected");
    require(bad("death-camera-distance 0\n"), "a zero orbit distance is rejected");
    require(bad("death-screen-widget \"ui/x.png\"\n"), "the death screen must be an .fpsui");
    require(!bad("death-screen-widget \"ui/death-screen.fpsui\"\n"), "a widget path is accepted");
    require(throws([&] { (void)scene::parseGameMode("fps-game-mode 8\n"); }),
            "a future version is rejected");
    const auto refs = scene::references(custom);
    require(std::any_of(refs.begin(), refs.end(),
                        [](const auto &item) { return item.first == "ui/death-screen.fpsui"; }),
            "the death screen is a tracked asset reference");

    // The shipped templates.
    const auto modes = assets / "game-modes";
    const auto deathmatch = scene::parseGameMode(readFile(modes / "deathmatch.fpsgamemode"));
    require(deathmatch.respawnTrigger == scene::RespawnTrigger::Auto &&
                deathmatch.deathScreenWidget == "ui/death-screen.fpsui" &&
                deathmatch.deathCamera == scene::DeathCameraMode::OrbitKiller,
            "Deathmatch respawns automatically and orbits the killer");
    const auto team = scene::parseGameMode(readFile(modes / "team-deathmatch.fpsgamemode"));
    require(team.respawnTrigger == scene::RespawnTrigger::Manual &&
                team.deathScreenWidget == "ui/death-screen.fpsui",
            "Team Deathmatch respawns manually");
    const auto elimination = scene::parseGameMode(readFile(modes / "elimination.fpsgamemode"));
    require(!elimination.respawnEnabled && !elimination.deathScreenWidget.empty(),
            "Elimination shows the death screen but never respawns inside a round");
}

DeathFlowRules autoRules() {
    DeathFlowRules rules;
    rules.respawnEnabled = true;
    rules.delay = 3;
    rules.fadeSeconds = 1;
    return rules;
}

DeathFlowInput step(float seconds, bool alive, std::uint64_t killer = 0) {
    DeathFlowInput input;
    input.seconds = seconds;
    input.alive = alive;
    input.killer = killer;
    return input;
}

void stateMachine() {
    {
        // Auto: fade to black, count down, respawn once when the delay ends, fade back in.
        DeathFlow flow;
        flow.configure(autoRules());
        auto state = flow.advance(step(.1f, true));
        require(!state.active && !state.visible && state.fade == 0, "alive: nothing on screen");
        state = flow.advance(step(.1f, false, 101));
        require(state.active && state.visible && near(state.fade, 0) && state.killer == 101,
                "the defeat starts the screen with the killer");
        state = flow.advance(step(.5f, false));
        require(near(state.fade, .5f) && state.countdown == 3 && !state.respawn,
                "the screen fades to black while the countdown runs");
        state = flow.advance(step(.6f, false));
        require(near(state.fade, 1) && state.countdown == 2 && near(state.secondsLeft, 1.9f),
                "the fade completes after the fade time and the countdown rounds up");
        state = flow.advance(step(1.8f, false));
        require(state.countdown == 1 && !state.respawn, "one second to go");
        state = flow.advance(step(.2f, false));
        require(state.respawn && state.countdown == 0 && !state.manual,
                "the player respawns when the delay ends");
        state = flow.advance(step(.1f, true));
        require(!state.active && !state.respawn && state.visible && state.fade < 1 &&
                    state.fade > 0,
                "after the respawn the screen fades back from black");
        state = flow.advance(step(1.f, true));
        require(!state.visible && state.fade == 0, "the screen is gone once faded");
        // A second defeat starts from scratch.
        state = flow.advance(step(.1f, false, 0));
        require(state.active && state.killer == 0 && near(state.elapsed, 0),
                "a new defeat starts again");
    }
    {
        // Manual: locked for the delay, then waits for the respawn action.
        auto rules = autoRules();
        rules.trigger = scene::RespawnTrigger::Manual;
        DeathFlow flow;
        flow.configure(rules);
        (void)flow.advance(step(.1f, false, 100));
        auto early = step(1.f, false);
        early.respawnPressed = true;
        auto state = flow.advance(early);
        require(state.manual && !state.waitingForInput && !state.respawn,
                "the respawn action does nothing during the lockout");
        state = flow.advance(step(2.5f, false));
        require(state.waitingForInput && !state.respawn && state.secondsLeft == 0,
                "after the delay the prompt waits for the player");
        state = flow.advance(step(5.f, false));
        require(state.waitingForInput && !state.respawn,
                "a manual respawn never happens by itself");
        auto press = step(.016f, false);
        press.respawnPressed = true;
        state = flow.advance(press);
        require(state.respawn, "the respawn action respawns the player");
    }
    {
        // No respawns left or respawn disabled: the player waits for the round.
        DeathFlow flow;
        auto rules = autoRules();
        flow.configure(rules);
        (void)flow.advance(step(.1f, false));
        auto none = step(10.f, false);
        none.canRespawn = false;
        auto state = flow.advance(none);
        require(state.waitingForRound && !state.respawn, "no respawn left: wait for the round");
        rules.respawnEnabled = false;
        flow.configure(rules);
        (void)flow.advance(step(.1f, false));
        state = flow.advance(step(10.f, false));
        require(state.waitingForRound && !state.respawn, "respawn disabled: wait for the round");
        flow.reset();
        require(!flow.state().active, "reset clears a defeat");
    }
    {
        // Wave mode respawns on the wave, not the delay.
        auto rules = autoRules();
        rules.wave = true;
        DeathFlow flow;
        flow.configure(rules);
        (void)flow.advance(step(.1f, false));
        auto state = flow.advance(step(10.f, false));
        require(!state.respawn, "a wave respawn ignores the delay");
        auto wave = step(.016f, false);
        wave.waveDue = true;
        require(flow.advance(wave).respawn, "the wave respawns the player");
    }
    {
        // A zero fade is instant.
        auto rules = autoRules();
        rules.fadeSeconds = 0;
        DeathFlow flow;
        flow.configure(rules);
        (void)flow.advance(step(.1f, false));
        require(near(flow.advance(step(.016f, false)).fade, 1), "no fade time means black at once");
    }
}

void camera() {
    core::Camera fallen;
    fallen.position = {4, 1.6f, 0};
    fallen.yaw = 1;
    fallen.pitch = -.2f;
    DeathFlowRules rules = autoRules();
    const auto still = deathCamera(rules, fallen, nullptr, 3);
    require(still.position == fallen.position && still.yaw == fallen.yaw,
            "a still death camera stays where the player fell");
    const core::Vec3 killer{0, 0, 0};
    require(deathCamera(rules, fallen, &killer, 3).position == fallen.position,
            "a still camera ignores the killer");
    rules.camera = scene::DeathCameraMode::OrbitKiller;
    rules.cameraDistance = 5;
    rules.cameraOrbitDegreesPerSecond = 90;
    require(deathCamera(rules, fallen, nullptr, 3).position == fallen.position,
            "an orbit camera without a killer stays still");
    const auto start = deathCamera(rules, fallen, &killer, 0);
    require(near(std::hypot(start.position.x - killer.x, start.position.z - killer.z), 5, 1e-3f),
            "the orbit camera keeps its distance from the killer");
    require(start.position.x > 4.9f, "the orbit starts on the side the player fell");
    const auto later = deathCamera(rules, fallen, &killer, 1);
    require(near(std::hypot(later.position.x - killer.x, later.position.z - killer.z), 5, 1e-3f) &&
                near(later.position.z, -5, 1e-3f),
            "the orbit advances by the authored speed (90 degrees in one second)");
    // The camera looks at the killer's chest.
    const float cosPitch = std::cos(later.pitch);
    const core::Vec3 forward{-std::sin(later.yaw) * cosPitch, std::sin(later.pitch),
                             -std::cos(later.yaw) * cosPitch};
    const core::Vec3 toKiller{killer.x - later.position.x, 1.3f - later.position.y,
                              killer.z - later.position.z};
    const float length =
        std::sqrt(toKiller.x * toKiller.x + toKiller.y * toKiller.y + toKiller.z * toKiller.z);
    require(near(forward.x, toKiller.x / length, 1e-3f) &&
                near(forward.y, toKiller.y / length, 1e-3f) &&
                near(forward.z, toKiller.z / length, 1e-3f),
            "the orbit camera looks at the killer");
    rules.cameraOrbitDegreesPerSecond = -90;
    require(deathCamera(rules, fallen, &killer, 1).position.z > 4.9f,
            "a negative speed orbits the other way");
}

void widget(const std::filesystem::path &assets) {
    const auto asset = ui::parseUi(readFile(assets / "ui" / "death-screen.fpsui"));
    // Every variable the widget reads is published by deathScreenValues.
    DeathFlowState shown;
    shown.active = shown.visible = true;
    shown.fade = 1;
    std::set<std::string> published;
    for (const auto &[name, value] : deathScreenValues(shown, "Player 101")) {
        (void)value;
        published.insert(name);
    }
    const auto source = readFile(assets / "ui" / "death-screen.fpsui");
    std::size_t at = 0;
    int used = 0;
    while ((at = source.find("Death.", at)) != std::string::npos) {
        auto end = at;
        while (end < source.size() &&
               (std::isalnum(static_cast<unsigned char>(source[end])) || source[end] == '.'))
            ++end;
        const auto name = source.substr(at, end - at);
        require(published.contains(name), "the widget reads unpublished variable " + name);
        ++used;
        at = end;
    }
    require(used >= 8, "the widget binds to the death values");

    ui::UiManager manager;
    const auto handle = manager.create(asset, "ui/death-screen.fpsui");
    require(manager.diagnostics().empty() && manager.addToViewport(handle, 50),
            "the death screen widget loads and shows");
    ui::UiInputFrame idle;
    const auto publish = [&](const DeathFlowState &state, const std::string &killer) {
        for (const auto &[name, value] : deathScreenValues(state, killer))
            manager.setGlobal(name, value);
        manager.update(.016, {1920, 1080}, idle);
    };
    publish({}, "");
    require(manager.visibility(handle, "Root") == ui::Visibility::Collapsed,
            "the death screen is collapsed while alive");

    DeathFlow flow;
    flow.configure(autoRules());
    (void)flow.advance(step(.1f, false, 101));
    auto state = flow.advance(step(.5f, false));
    publish(state, "Player 101");
    require(manager.visibility(handle, "Root") == ui::Visibility::SelfHitTestInvisible,
            "the screen shows while defeated and never blocks the pointer");
    require(near(manager.widgetProps(handle, "FadeToBlack")->renderOpacity, .5f),
            "the fade overlay follows Death.Fade");
    require(manager.text(handle, "KilledBy") == "Killed by Player 101", "the killer is named");
    require(manager.text(handle, "Countdown") == "Respawning in 3" &&
                manager.visibility(handle, "Countdown") == ui::Visibility::Visible &&
                manager.visibility(handle, "Prompt") == ui::Visibility::Collapsed &&
                manager.visibility(handle, "ManualWait") == ui::Visibility::Collapsed,
            "automatic mode shows the countdown");
    state = flow.advance(step(1.2f, false));
    publish(state, "Player 101");
    require(manager.text(handle, "Countdown") == "Respawning in 2", "the countdown ticks down");

    auto rules = autoRules();
    rules.trigger = scene::RespawnTrigger::Manual;
    flow.configure(rules);
    (void)flow.advance(step(.1f, false, 101));
    state = flow.advance(step(1.f, false));
    publish(state, "Player 101");
    require(manager.visibility(handle, "ManualWait") == ui::Visibility::Visible &&
                manager.visibility(handle, "Prompt") == ui::Visibility::Collapsed &&
                manager.visibility(handle, "Countdown") == ui::Visibility::Collapsed,
            "manual mode shows the lockout, not the countdown");
    state = flow.advance(step(3.f, false));
    publish(state, "Player 101");
    require(manager.visibility(handle, "Prompt") == ui::Visibility::Visible &&
                manager.text(handle, "Prompt") == "Press F to respawn" &&
                manager.visibility(handle, "ManualWait") == ui::Visibility::Collapsed,
            "manual mode prompts for the respawn action");

    auto elimination = step(.5f, false);
    elimination.canRespawn = false;
    state = flow.advance(elimination);
    publish(state, "Player 101");
    require(manager.visibility(handle, "WaitingForRound") == ui::Visibility::Visible &&
                manager.visibility(handle, "Prompt") == ui::Visibility::Collapsed,
            "no respawn left shows the waiting message");
}

} // namespace

int main(int argc, char **argv) {
    try {
        if (argc < 2)
            throw std::runtime_error("usage: fps_death_flow_tests <source-assets-root>");
        const std::filesystem::path assets = argv[1];
        gameModeFormat(assets);
        stateMachine();
        camera();
        widget(assets);
        std::cout << "death flow tests passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
