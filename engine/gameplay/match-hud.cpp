#include "engine/gameplay/match-hud.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace fps::gameplay {
namespace {

const char *phaseLabel(MatchPhase phase) noexcept {
    switch (phase) {
    case MatchPhase::WaitingToStart:
        return "";
    case MatchPhase::Warmup:
        return "WARM UP";
    case MatchPhase::InProgress:
        return "FIGHT";
    case MatchPhase::RoundEnd:
        return "ROUND OVER";
    case MatchPhase::MatchEnd:
        return "MATCH OVER";
    }
    return "";
}

std::string playerLabel(std::uint64_t player, std::uint64_t localPlayer) {
    return player == localPlayer ? std::string("You") : "Player " + std::to_string(player);
}

} // namespace

std::string matchPlayerLabel(std::uint64_t player, std::uint64_t localPlayer) {
    return playerLabel(player, localPlayer);
}

std::string formatMatchClock(double seconds) {
    if (!std::isfinite(seconds))
        return "--:--";
    const auto total = static_cast<long long>(std::ceil(std::max(0.0, seconds)));
    char text[16];
    std::snprintf(text, sizeof(text), "%lld:%02lld", total / 60, total % 60);
    return text;
}

std::string killFeedLine(const std::string &killer, const std::string &victim) {
    if (killer.empty())
        return victim + " fell";
    return killer + " > " + victim;
}

MatchHudValues matchHudValues(const GameMode &mode, const GameState &state,
                              std::uint64_t localPlayer, std::span<const std::string> feed) {
    MatchHudValues values;
    const auto &asset = mode.asset();
    const bool active = state.phase != MatchPhase::WaitingToStart;
    const bool teams = !mode.teams().empty();

    values.emplace_back("Match.Active", script::Value(active));
    values.emplace_back("Match.Phase", script::Value(std::string(phaseLabel(state.phase))));
    std::string clock;
    switch (state.phase) {
    case MatchPhase::Warmup:
    case MatchPhase::RoundEnd:
        clock = formatMatchClock(state.phaseRemaining);
        break;
    case MatchPhase::InProgress:
        clock = asset.roundSeconds > 0 ? formatMatchClock(state.roundRemaining) : "--:--";
        break;
    case MatchPhase::WaitingToStart:
    case MatchPhase::MatchEnd:
        break;
    }
    values.emplace_back("Match.Clock", script::Value(clock));
    values.emplace_back("Match.RoundLabel",
                        script::Value(active && state.round > 0
                                          ? "Round " + std::to_string(state.round) + " / " +
                                                std::to_string(asset.roundCount)
                                          : std::string()));
    values.emplace_back("Match.FreeForAll", script::Value(active && !teams));

    const auto local =
        std::find_if(state.players.begin(), state.players.end(),
                     [&](const PlayerState &player) { return player.playerId == localPlayer; });
    const auto localValue = [&](int PlayerState::*field) -> std::int64_t {
        return local == state.players.end() ? 0 : (*local).*field;
    };
    values.emplace_back("Match.Kills", script::Value(localValue(&PlayerState::kills)));
    values.emplace_back("Match.Deaths", script::Value(localValue(&PlayerState::deaths)));
    values.emplace_back("Match.PlayerScore", script::Value(localValue(&PlayerState::score)));

    for (std::size_t row = 0; row < matchHudTeamRows; ++row) {
        const std::string prefix = "Team." + std::to_string(row) + ".";
        const bool present = active && teams && row < mode.teams().size();
        values.emplace_back(prefix + "Visible", script::Value(present));
        values.emplace_back(prefix + "Name",
                            script::Value(present ? mode.teams()[row].name : std::string()));
        values.emplace_back(prefix + "Score",
                            script::Value(static_cast<std::int64_t>(
                                row < state.teamScores.size() ? state.teamScores[row] : 0)));
        values.emplace_back(prefix + "Wins",
                            script::Value(static_cast<std::int64_t>(
                                row < state.teamRoundWins.size() ? state.teamRoundWins[row] : 0)));
    }

    std::string winner;
    if (state.matchDecided) {
        if (teams && state.matchWinnerTeam >= 0 &&
            static_cast<std::size_t>(state.matchWinnerTeam) < mode.teams().size())
            winner = mode.teams()[static_cast<std::size_t>(state.matchWinnerTeam)].name + " wins";
        else if (state.matchWinnerPlayer != 0)
            winner = state.matchWinnerPlayer == localPlayer
                         ? std::string("You win")
                         : playerLabel(state.matchWinnerPlayer, localPlayer) + " wins";
        else
            winner = "Draw";
    }
    values.emplace_back("Match.Ended", script::Value(state.matchDecided));
    values.emplace_back("Match.Winner", script::Value(winner));

    // Bottom-aligned: the newest line is always the last row, older lines rise above it.
    for (std::size_t row = 0; row < matchHudKillFeedRows; ++row) {
        const std::size_t fromNewest = matchHudKillFeedRows - row;
        const bool present = feed.size() >= fromNewest;
        values.emplace_back(
            "KillFeed." + std::to_string(row),
            script::Value(present ? feed[feed.size() - fromNewest] : std::string()));
    }
    values.emplace_back("Match.KillFeed", script::Value(!feed.empty()));
    return values;
}

std::vector<MatchScriptEvent> MatchPresenter::consume(std::span<const MatchEvent> events,
                                                      std::uint64_t localPlayer) {
    const auto label = [&](std::uint64_t player) {
        return player == localPlayer ? std::string("You") : "Player " + std::to_string(player);
    };
    std::vector<MatchScriptEvent> graphEvents;
    for (const auto &event : events) {
        switch (event.kind) {
        case MatchEventKind::PhaseChanged:
            graphEvents.push_back(
                {"OnMatchStateChanged", {script::Value(static_cast<std::int64_t>(event.phase))}});
            break;
        case MatchEventKind::PlayerKilled:
            graphEvents.push_back(
                {"OnPlayerKilled", {script::Value(event.player), script::Value(event.victim)}});
            killFeed_.push_back(killFeedLine(
                event.player == 0 ? std::string() : label(event.player), label(event.victim)));
            if (killFeed_.size() > matchHudKillFeedRows)
                killFeed_.erase(killFeed_.begin());
            break;
        case MatchEventKind::ScoreChanged:
            graphEvents.push_back({"OnScoreChanged",
                                   {script::Value(event.player),
                                    script::Value(static_cast<std::int64_t>(event.score))}});
            break;
        case MatchEventKind::WaveRespawn:
            break;
        }
    }
    return graphEvents;
}

MatchHudValues MatchPresenter::hud(const GameMode &mode, const GameState &state,
                                   std::uint64_t localPlayer) const {
    return matchHudValues(mode, state, localPlayer, killFeed_);
}

int spawnTeamOf(const GameState &state, std::uint64_t playerId) noexcept {
    if (state.teamScores.empty())
        return -1;
    const auto found =
        std::find_if(state.players.begin(), state.players.end(),
                     [&](const PlayerState &player) { return player.playerId == playerId; });
    return found == state.players.end() ? -1 : found->team;
}

} // namespace fps::gameplay
