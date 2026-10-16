#pragma once

#include "engine/core/camera.hpp"
#include "engine/scene/gameplay-assets.hpp"
#include "engine/script/script.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace fps::gameplay {

// Death flow (ADR 0067): what the local player sees and can do between being defeated and
// spawning again. The game mode decides (respawn-trigger auto|manual, respawn-delay, fade, death
// camera); the UI shows the death screen widget the mode names. Pure state machine: the caller
// feeds it the player's alive state each frame and spawns the player when `respawn` is true.

struct DeathFlowRules {
    bool respawnEnabled = false;
    scene::RespawnTrigger trigger = scene::RespawnTrigger::Auto;
    float delay = 3;       // seconds before a respawn is allowed (also the manual lockout)
    float fadeSeconds = 1; // fade to black after the defeat, and back from black after the respawn
    bool wave = false;     // respawns come with the team wave instead of after `delay`
    scene::DeathCameraMode camera = scene::DeathCameraMode::Still;
    float cameraDistance = 4;
    float cameraOrbitDegreesPerSecond = 30;
};
DeathFlowRules deathFlowRules(const scene::GameModeAsset &asset);

struct DeathFlowInput {
    float seconds = 0;
    bool alive = true;
    std::uint64_t killer = 0;    // player id of the last attacker (0 = environment)
    bool canRespawn = true;      // the mode still allows a respawn (maximum respawns not used up)
    bool waveDue = false;        // a wave respawn is due this frame (wave mode)
    bool respawnPressed = false; // the respawn action was pressed this frame
};

struct DeathFlowState {
    bool active = false;          // defeated: the death screen is up
    bool visible = false;         // the screen is on screen (active, or fading back in)
    float fade = 0;               // 0 = no fade, 1 = black
    float secondsLeft = 0;        // until a respawn is allowed (0 when it is)
    int countdown = 0;            // secondsLeft rounded up, for "Respawning in {n}"
    bool manual = false;          // the mode wants the respawn action
    bool waitingForInput = false; // manual, delay over: "Press F to respawn"
    bool waitingForRound = false; // no respawn left: the player waits for the next round
    bool respawn = false;         // true on the frame the player must be respawned
    float elapsed = 0;            // seconds since the defeat
    std::uint64_t killer = 0;
};

class DeathFlow {
  public:
    void configure(const DeathFlowRules &rules);
    const DeathFlowRules &rules() const noexcept {
        return rules_;
    }
    // Forgets a defeat in progress (a new Play session or round).
    void reset();
    DeathFlowState advance(const DeathFlowInput &input);
    const DeathFlowState &state() const noexcept {
        return state_;
    }

  private:
    DeathFlowRules rules_;
    DeathFlowState state_;
    bool wasAlive_ = true;
};

// Camera while defeated. `fallen` is the camera at the moment of the defeat. Still keeps it; Orbit
// Killer circles `killerFeet` (nullptr = unknown killer, then Still) at the rule's distance and
// speed, starting from the side the player fell on, and looks at the killer's chest.
core::Camera deathCamera(const DeathFlowRules &rules, const core::Camera &fallen,
                         const core::Vec3 *killerFeet, float elapsedSeconds);

// The globals the death screen widget binds to, as name/value pairs:
//   Death.Visible (bool), Death.Layer (visibility name), Death.Fade (0..1), Death.KilledBy (text),
//   Death.Seconds (int), Death.Countdown (bool: show "Respawning in"), Death.Manual (bool: manual
//   respawn locked, show the wait), Death.Prompt (bool: show the "press to respawn" prompt),
//   Death.Waiting (bool: no respawn left, waiting for the next round).
std::vector<std::pair<std::string, script::Value>> deathScreenValues(const DeathFlowState &state,
                                                                     const std::string &killedBy);

} // namespace fps::gameplay
