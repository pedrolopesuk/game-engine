#pragma once

#include "engine/gameplay/gameplay-framework.hpp"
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

// "m:ss" for a countdown, rounded up so the last second reads 0:01; negative input reads 0:00 and
// non-finite input (an unlimited round) reads "--:--".
std::string formatMatchClock(double seconds);

// One kill-feed row, for example "You > Player 2", or "Player 2 fell" when the killer is empty.
std::string killFeedLine(const std::string &killer, const std::string &victim);

// HUD globals for the match in `state`, from the point of view of `localPlayer`. `feed` holds the
// newest kill lines (most recent last), at most matchHudKillFeedRows are shown.
MatchHudValues matchHudValues(const GameMode &mode, const GameState &state,
                              std::uint64_t localPlayer, std::span<const std::string> feed);

} // namespace fps::gameplay
