#pragma once

#include "engine/gameplay/gameplay-framework.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace fps::gameplay {

// Events the match flow emits. The runtime routes them to the game-mode graph
// (OnMatchStateChanged, OnPlayerKilled, OnScoreChanged; ADR 0065).
enum class MatchEventKind : std::uint8_t { PhaseChanged, PlayerKilled, ScoreChanged, WaveRespawn };

struct MatchEvent {
    MatchEventKind kind = MatchEventKind::PhaseChanged;
    MatchPhase phase = MatchPhase::WaitingToStart; // PhaseChanged: the phase entered
    std::uint64_t player = 0;                      // PlayerKilled: killer (0 = environment)
    std::uint64_t victim = 0;                      // PlayerKilled: defeated player
    int score = 0;                                 // ScoreChanged: the player's new score
    int team = -1;                                 // WaveRespawn: team whose wave is due (-1 = all)
};

// Deterministic match state machine over a GameState. It owns no timers of its own: the caller
// advances it with the fixed simulation step. Kills and scores only count while InProgress.
//
//   WaitingToStart -> Warmup (when authored) -> InProgress -> RoundEnd -> InProgress ... ->
//   MatchEnd
//
// A round ends by time limit or by the last-team-standing condition. A match ends when the round
// count is reached, when a score reaches the score limit, or never when neither limit exists.
class MatchFlow {
  public:
    explicit MatchFlow(const GameMode &mode) noexcept : mode_(&mode) {}

    // Leaves WaitingToStart. Warmup is entered when authored, otherwise round 1 begins at once.
    std::vector<MatchEvent> start(GameState &state) const;
    // Advances phase timers by a finite, non-negative number of seconds.
    std::vector<MatchEvent> advance(GameState &state, double seconds) const;
    // Records a kill through GameMode::recordKill when InProgress; other phases return nothing.
    std::vector<MatchEvent> kill(GameState &state, std::uint64_t killer, std::uint64_t victim,
                                 std::span<const std::uint64_t> assists = {}) const;
    // Marks a respawned player alive again and starts spawn protection. Unknown players are
    // ignored.
    void playerSpawned(GameState &state, std::uint64_t player) const noexcept;
    // True while the player's spawn protection timer runs (ADR 0065).
    static bool isProtected(const GameState &state, std::uint64_t player) noexcept;

  private:
    const GameMode *mode_;
};

} // namespace fps::gameplay
