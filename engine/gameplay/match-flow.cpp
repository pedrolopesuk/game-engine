#include "engine/gameplay/match-flow.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace fps::gameplay {
namespace {

// A decided contestant: a team index in team mode, or a player id in free-for-all.
struct Outcome {
    int team = -1;
    std::uint64_t player = 0;
    bool draw = true;
};

bool teamMode(const GameMode &mode) noexcept {
    return !mode.teams().empty();
}

// Highest team or player score (or round wins). A tie for first place is a draw.
Outcome bestOf(const GameState &state, bool teams, bool byRoundWins) {
    Outcome outcome;
    if (teams) {
        const auto &values = byRoundWins ? state.teamRoundWins : state.teamScores;
        if (values.empty())
            return outcome;
        const auto best = std::max_element(values.begin(), values.end());
        if (std::count(values.begin(), values.end(), *best) != 1)
            return outcome;
        outcome.team = static_cast<int>(best - values.begin());
        outcome.draw = false;
        return outcome;
    }
    if (state.players.empty())
        return outcome;
    const auto value = [&](const PlayerState &player) {
        return byRoundWins ? player.roundWins : player.score;
    };
    const auto best = std::max_element(state.players.begin(), state.players.end(),
                                       [&](const PlayerState &left, const PlayerState &right) {
                                           return value(left) < value(right);
                                       });
    const auto ties =
        std::count_if(state.players.begin(), state.players.end(),
                      [&](const PlayerState &player) { return value(player) == value(*best); });
    if (ties != 1)
        return outcome;
    outcome.player = best->playerId;
    outcome.draw = false;
    return outcome;
}

// Survivors for last-team-standing. `withPlayers` counts contestants that have any member; the
// condition needs at least two such contestants so a lone registered player cannot end a round.
struct Survivors {
    int withPlayers = 0;
    int alive = 0;
    Outcome outcome;
};

Survivors survivors(const GameState &state, const GameMode &mode) {
    Survivors result;
    if (teamMode(mode)) {
        for (std::size_t index = 0; index < mode.teams().size(); ++index) {
            const int team = static_cast<int>(index);
            const auto members =
                std::count_if(state.players.begin(), state.players.end(),
                              [&](const PlayerState &player) { return player.team == team; });
            if (members == 0)
                continue;
            ++result.withPlayers;
            if (std::any_of(state.players.begin(), state.players.end(),
                            [&](const PlayerState &player) {
                                return player.team == team && player.alive;
                            })) {
                ++result.alive;
                result.outcome = {team, 0, false};
            }
        }
        return result;
    }
    result.withPlayers = static_cast<int>(state.players.size());
    for (const auto &player : state.players)
        if (player.alive) {
            ++result.alive;
            result.outcome = {-1, player.playerId, false};
        }
    return result;
}

bool scoreLimitReached(const GameState &state, const GameMode &mode) {
    const int limit = mode.asset().scoreLimit;
    if (limit <= 0)
        return false;
    if (teamMode(mode))
        return std::any_of(state.teamScores.begin(), state.teamScores.end(),
                           [&](int score) { return score >= limit; });
    return std::any_of(state.players.begin(), state.players.end(),
                       [&](const PlayerState &player) { return player.score >= limit; });
}

void enterPhase(GameState &state, MatchPhase phase, std::vector<MatchEvent> &events) {
    state.phase = phase;
    MatchEvent event;
    event.kind = MatchEventKind::PhaseChanged;
    event.phase = phase;
    events.push_back(event);
}

void beginRound(GameState &state, const GameMode &mode, int round,
                std::vector<MatchEvent> &events) {
    const auto &asset = mode.asset();
    state.round = round;
    state.roundRemaining = asset.roundSeconds;
    state.roundWinnerTeam = -1;
    state.roundWinnerPlayer = 0;
    for (auto &player : state.players) {
        player.alive = true;
        player.protectionRemaining = asset.spawnProtectionSeconds;
    }
    if (asset.respawnMode == scene::RespawnMode::Wave)
        std::fill(state.waveRemaining.begin(), state.waveRemaining.end(),
                  static_cast<double>(asset.respawnWaveSeconds));
    enterPhase(state, MatchPhase::InProgress, events);
}

void decideMatch(GameState &state, Outcome outcome, std::vector<MatchEvent> &events) {
    state.matchDecided = true;
    state.matchWinnerTeam = outcome.team;
    state.matchWinnerPlayer = outcome.player;
    state.phaseRemaining = 0;
    state.roundRemaining = 0;
    enterPhase(state, MatchPhase::MatchEnd, events);
}

// Records the round result. The match ends after the authored round count.
void settleRound(GameState &state, const GameMode &mode, Outcome round,
                 std::vector<MatchEvent> &events) {
    const bool teams = teamMode(mode);
    if (!round.draw) {
        if (teams) {
            state.teamRoundWins.resize(mode.teams().size(), 0);
            state.teamRoundWins[static_cast<std::size_t>(round.team)] += 1;
        } else {
            const auto winner = std::find_if(
                state.players.begin(), state.players.end(),
                [&](const PlayerState &player) { return player.playerId == round.player; });
            if (winner != state.players.end())
                winner->roundWins += 1;
        }
    }
    state.roundWinnerTeam = round.team;
    state.roundWinnerPlayer = round.player;
    if (state.round >= mode.asset().roundCount) {
        decideMatch(state, bestOf(state, teams, true), events);
        return;
    }
    state.phaseRemaining = mode.asset().roundEndSeconds;
    enterPhase(state, MatchPhase::RoundEnd, events);
}

} // namespace

std::vector<MatchEvent> MatchFlow::start(GameState &state) const {
    std::vector<MatchEvent> events;
    if (state.phase != MatchPhase::WaitingToStart)
        return events;
    const auto &asset = mode_->asset();
    const auto expected = mode_->teams().size();
    if (state.teamScores.size() != expected || state.teamRoundWins.size() != expected ||
        state.waveRemaining.size() != std::max<std::size_t>(1, expected))
        throw std::logic_error("game state must be initialized before the match starts");
    if (asset.warmupSeconds > 0) {
        state.phaseRemaining = asset.warmupSeconds;
        enterPhase(state, MatchPhase::Warmup, events);
    } else {
        beginRound(state, *mode_, 1, events);
    }
    return events;
}

std::vector<MatchEvent> MatchFlow::advance(GameState &state, double seconds) const {
    if (!std::isfinite(seconds) || seconds < 0)
        throw std::invalid_argument("match time step must be finite and non-negative");
    std::vector<MatchEvent> events;
    for (auto &player : state.players)
        player.protectionRemaining = std::max(0.0, player.protectionRemaining - seconds);
    switch (state.phase) {
    case MatchPhase::Warmup:
        state.phaseRemaining -= seconds;
        if (state.phaseRemaining <= 0)
            beginRound(state, *mode_, 1, events);
        break;
    case MatchPhase::InProgress:
        if (mode_->asset().respawnMode == scene::RespawnMode::Wave) {
            const auto waveSeconds = static_cast<double>(mode_->asset().respawnWaveSeconds);
            for (std::size_t team = 0; team < state.waveRemaining.size(); ++team) {
                state.waveRemaining[team] -= seconds;
                if (state.waveRemaining[team] > 0)
                    continue;
                state.waveRemaining[team] = waveSeconds;
                MatchEvent wave;
                wave.kind = MatchEventKind::WaveRespawn;
                wave.team = teamMode(*mode_) ? static_cast<int>(team) : -1;
                events.push_back(wave);
            }
        }
        if (mode_->asset().roundSeconds > 0) {
            state.roundRemaining -= seconds;
            if (state.roundRemaining <= 0) {
                state.roundRemaining = 0;
                settleRound(state, *mode_, bestOf(state, teamMode(*mode_), false), events);
            }
        }
        break;
    case MatchPhase::RoundEnd:
        state.phaseRemaining -= seconds;
        if (state.phaseRemaining <= 0)
            beginRound(state, *mode_, state.round + 1, events);
        break;
    case MatchPhase::WaitingToStart:
    case MatchPhase::MatchEnd:
        break;
    }
    return events;
}

std::vector<MatchEvent> MatchFlow::kill(GameState &state, std::uint64_t killer,
                                        std::uint64_t victim,
                                        std::span<const std::uint64_t> assists) const {
    std::vector<MatchEvent> events;
    if (state.phase != MatchPhase::InProgress)
        return events;
    if (!mode_->recordKill(state, killer, victim, assists))
        return events;
    MatchEvent killed;
    killed.kind = MatchEventKind::PlayerKilled;
    killed.player = killer;
    killed.victim = victim;
    events.push_back(killed);
    if (killer != 0 && killer != victim && mode_->asset().killScore > 0) {
        const auto scorer =
            std::find_if(state.players.begin(), state.players.end(),
                         [&](const PlayerState &player) { return player.playerId == killer; });
        MatchEvent scored;
        scored.kind = MatchEventKind::ScoreChanged;
        scored.player = killer;
        scored.score = scorer->score;
        events.push_back(scored);
    }
    if (scoreLimitReached(state, *mode_)) {
        decideMatch(state, bestOf(state, teamMode(*mode_), false), events);
        return events;
    }
    if (mode_->asset().winCondition == scene::MatchWinCondition::LastTeamStanding) {
        const auto left = survivors(state, *mode_);
        if (left.withPlayers >= 2 && left.alive == 1)
            settleRound(state, *mode_, left.outcome, events);
    }
    return events;
}

void MatchFlow::playerSpawned(GameState &state, std::uint64_t player) const noexcept {
    const auto found =
        std::find_if(state.players.begin(), state.players.end(),
                     [&](const PlayerState &candidate) { return candidate.playerId == player; });
    if (found == state.players.end())
        return;
    found->alive = true;
    found->protectionRemaining = mode_->asset().spawnProtectionSeconds;
}

bool MatchFlow::isProtected(const GameState &state, std::uint64_t player) noexcept {
    const auto found =
        std::find_if(state.players.begin(), state.players.end(),
                     [&](const PlayerState &candidate) { return candidate.playerId == player; });
    return found != state.players.end() && found->protectionRemaining > 0;
}

} // namespace fps::gameplay
