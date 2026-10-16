#include "engine/gameplay/death-flow.hpp"

#include <algorithm>
#include <cmath>

namespace fps::gameplay {

namespace {
constexpr float pi = 3.14159265f;
} // namespace

DeathFlowRules deathFlowRules(const scene::GameModeAsset &asset) {
    DeathFlowRules rules;
    rules.respawnEnabled = asset.respawnEnabled;
    rules.trigger = asset.respawnTrigger;
    rules.delay = asset.respawnDelay;
    rules.fadeSeconds = asset.deathFadeSeconds;
    rules.wave = asset.respawnMode == scene::RespawnMode::Wave;
    rules.camera = asset.deathCamera;
    rules.cameraDistance = asset.deathCameraDistance;
    rules.cameraOrbitDegreesPerSecond = asset.deathCameraOrbitSpeed;
    return rules;
}

void DeathFlow::configure(const DeathFlowRules &rules) {
    rules_ = rules;
    reset();
}

void DeathFlow::reset() {
    state_ = {};
    wasAlive_ = true;
}

DeathFlowState DeathFlow::advance(const DeathFlowInput &input) {
    const float seconds = std::isfinite(input.seconds) ? std::max(0.f, input.seconds) : 0.f;
    const float fadeRate = rules_.fadeSeconds > 1e-4f ? 1.f / rules_.fadeSeconds : 1e6f;
    state_.respawn = false;
    state_.manual = rules_.trigger == scene::RespawnTrigger::Manual;
    if (input.alive) {
        wasAlive_ = true;
        state_.active = false;
        state_.waitingForInput = false;
        state_.waitingForRound = false;
        state_.secondsLeft = 0;
        state_.countdown = 0;
        state_.elapsed = 0;
        // Fade back in from black after a respawn.
        state_.fade = std::max(0.f, state_.fade - seconds * fadeRate);
        state_.visible = state_.fade > 0;
        return state_;
    }
    if (wasAlive_) {
        // The defeat itself: start the screen.
        wasAlive_ = false;
        state_.active = true;
        state_.elapsed = 0;
        state_.killer = input.killer;
    } else {
        state_.elapsed += seconds;
        if (input.killer != 0)
            state_.killer = input.killer;
    }
    state_.visible = true;
    state_.fade = std::min(1.f, state_.elapsed * fadeRate);
    const bool canRespawn = rules_.respawnEnabled && input.canRespawn;
    state_.waitingForRound = !canRespawn;
    state_.secondsLeft = std::max(0.f, rules_.delay - state_.elapsed);
    state_.countdown = static_cast<int>(std::ceil(state_.secondsLeft));
    state_.waitingForInput = false;
    if (!canRespawn)
        return state_;
    // Auto: respawn once the delay (or the wave) arrives. Manual: the delay is a lockout, then the
    // player chooses the moment with the respawn action.
    const bool timeUp = rules_.wave ? input.waveDue : state_.secondsLeft <= 0;
    if (state_.manual) {
        state_.waitingForInput = state_.secondsLeft <= 0;
        state_.respawn = state_.waitingForInput && input.respawnPressed;
    } else {
        state_.respawn = timeUp;
    }
    return state_;
}

core::Camera deathCamera(const DeathFlowRules &rules, const core::Camera &fallen,
                         const core::Vec3 *killerFeet, float elapsedSeconds) {
    if (rules.camera != scene::DeathCameraMode::OrbitKiller || !killerFeet)
        return fallen;
    const core::Vec3 centre{killerFeet->x, killerFeet->y + 1.3f, killerFeet->z};
    // Start on the side the player fell on, then circle.
    const float startAngle = std::atan2(fallen.position.x - centre.x, fallen.position.z - centre.z);
    const float angle =
        startAngle + elapsedSeconds * rules.cameraOrbitDegreesPerSecond * pi / 180.f;
    const float distance = std::max(.5f, rules.cameraDistance);
    core::Camera camera = fallen;
    camera.position = {centre.x + std::sin(angle) * distance, centre.y + .6f,
                       centre.z + std::cos(angle) * distance};
    const float dx = centre.x - camera.position.x;
    const float dy = centre.y - camera.position.y;
    const float dz = centre.z - camera.position.z;
    const float flat = std::sqrt(dx * dx + dz * dz);
    // Pawn convention: forward = (-sin yaw, -cos yaw).
    camera.yaw = std::atan2(-dx, -dz);
    camera.pitch = std::atan2(dy, std::max(flat, 1e-4f));
    return camera;
}

std::vector<std::pair<std::string, script::Value>> deathScreenValues(const DeathFlowState &state,
                                                                     const std::string &killedBy) {
    std::vector<std::pair<std::string, script::Value>> values;
    values.emplace_back("Death.Visible", script::Value(state.visible));
    // Binds to a visibility property: the layer is hit-test invisible while shown (never blocks
    // the pointer) and collapsed otherwise.
    values.emplace_back("Death.Layer", script::Value(std::string(
                                           state.visible ? "SelfHitTestInvisible" : "Collapsed")));
    values.emplace_back("Death.Fade", script::Value(static_cast<double>(state.fade)));
    values.emplace_back("Death.KilledBy", script::Value(killedBy));
    values.emplace_back("Death.Seconds", script::Value(static_cast<std::int64_t>(state.countdown)));
    values.emplace_back("Death.Countdown",
                        script::Value(state.active && !state.manual && !state.waitingForRound));
    values.emplace_back("Death.Manual",
                        script::Value(state.active && state.manual && !state.waitingForRound &&
                                      !state.waitingForInput));
    values.emplace_back("Death.Prompt", script::Value(state.active && state.waitingForInput));
    values.emplace_back("Death.Waiting", script::Value(state.active && state.waitingForRound));
    return values;
}

} // namespace fps::gameplay
