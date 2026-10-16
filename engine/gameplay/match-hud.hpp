#pragma once

#include "engine/gameplay/gameplay-framework.hpp"
#include "engine/gameplay/match-flow.hpp"
#include "engine/script/script.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace fps::gameplay {

// Global variables the match HUD (`.fpsui` bindings) reads, as name/value pairs (ADR 0065). Every
// name is published each frame while a match exists, so widget text never shows a raw {Variable}.
using MatchHudValues = std::vector<std::pair<std::string, script::Value>>;

inline constexpr std::size_t matchHudTeamRows = 8;
inline constexpr std::size_t matchHudKillFeedRows = 5;

// How a player is named on screen: "You" for the local player, otherwise "Player <id>".
std::string matchPlayerLabel(std::uint64_t player, std::uint64_t localPlayer);

// "m:ss" for a countdown, rounded up so the last second reads 0:01; negative input reads 0:00 and
// non-finite input (an unlimited round) reads "--:--".
std::string formatMatchClock(double seconds);

// One kill-feed row, for example "You > Player 2", or "Player 2 fell" when the killer is empty.
std::string killFeedLine(const std::string &killer, const std::string &victim);

// HUD globals for the match in `state`, from the point of view of `localPlayer`. `feed` holds the
// newest kill lines (most recent last), at most matchHudKillFeedRows are shown.
MatchHudValues matchHudValues(const GameMode &mode, const GameState &state,
                              std::uint64_t localPlayer, std::span<const std::string> feed);

// A game-mode graph event produced by the match flow (ADR 0065): the event name and its payload.
struct MatchScriptEvent {
    std::string name;
    std::vector<script::Value> arguments;
};

// Converts match flow events into game-mode graph events and keeps the newest kill-feed lines.
// Sandbox and editor Play share it so both report identical events and HUD values.
class MatchPresenter {
  public:
    // Graph events for `events`, in order. PlayerKilled also appends a kill-feed line.
    std::vector<MatchScriptEvent> consume(std::span<const MatchEvent> events,
                                          std::uint64_t localPlayer);
    // HUD globals for the current match, from the local player's point of view.
    MatchHudValues hud(const GameMode &mode, const GameState &state,
                       std::uint64_t localPlayer) const;
    void clearFeed() noexcept {
        killFeed_.clear();
    }
    const std::vector<std::string> &killFeed() const noexcept {
        return killFeed_;
    }

  private:
    std::vector<std::string> killFeed_;
};

// The team a player spawns for: its PlayerState team in team modes, -1 (any marker) otherwise.
int spawnTeamOf(const GameState &state, std::uint64_t playerId) noexcept;

} // namespace fps::gameplay
