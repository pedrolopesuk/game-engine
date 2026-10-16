#include "engine/gameplay/gameplay-framework.hpp"
#include "engine/gameplay/match-flow.hpp"
#include "engine/gameplay/match-hud.hpp"
#include "engine/scene/gameplay-assets.hpp"
#include "engine/scene/scene.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <typename Fn> bool rejects(Fn &&fn) {
    try {
        fn();
    } catch (const std::exception &) {
        return true;
    }
    return false;
}

fps::scene::GameModeAsset teamMode(int teamCount, int maxPlayers, bool friendlyFire) {
    fps::scene::GameModeAsset mode;
    mode.name = "Team Test";
    mode.defaultPawn = "gameobjects/fps-character.fpsobj";
    for (int index = 0; index < teamCount; ++index) {
        fps::scene::GameTeamAsset team;
        team.name = index == 0 ? "Red" : "Blue";
        team.colour = {index == 0 ? 1.f : 0.f, 0.f, index == 0 ? 0.f : 1.f, 1.f};
        team.maxPlayers = maxPlayers;
        team.friendlyFire = friendlyFire;
        mode.teams.push_back(team);
    }
    return mode;
}

void migrationAndFormat() {
    using namespace fps;
    // A v2 document has no team records and must load as free-for-all with the default kill score.
    const auto v2 = scene::parseGameMode(
        "fps-game-mode 2\nname \"Legacy\"\ndefault-pawn \"gameobjects/fps-character.fpsobj\"\n"
        "default-controller player\n");
    require(v2.teams.empty() && v2.killScore == 1,
            "a v2 game mode should migrate to free-for-all with kill score 1");
    require(scene::serializeGameMode(v2).starts_with("fps-game-mode 5"),
            "a serialized game mode should declare version 5");

    // A v1 document migrates through every step to v5 with free-for-all and open-ended defaults.
    const auto v1 = scene::parseGameMode(
        "fps-game-mode 1\nname \"Legacy\"\ndefault-pawn \"gameobjects/fps-character.fpsobj\"\n"
        "default-controller player\nrespawn-enabled 1\nrespawn-delay 2\nmaximum-respawns -1\n");
    require(
        v1.teams.empty() && v1.respawnEnabled && v1.respawnMode == scene::RespawnMode::Individual &&
            v1.spawnProtectionSeconds == 0 && v1.roundCount == 1 && v1.roundSeconds == 0 &&
            v1.scoreLimit == 0 && v1.killScore == 1,
        "a v1 game mode should migrate to v5 keeping its respawn policy and free-play defaults");
    require(scene::parseGameMode(scene::serializeGameMode(v1)) == v1,
            "a migrated game mode should round-trip at the current version");

    auto authored = teamMode(2, 5, true);
    authored.killScore = 3;
    const auto text = scene::serializeGameMode(authored);
    require(scene::parseGameMode(text) == authored,
            "team records and kill score should round-trip exactly");
    require(text.find("team \"Red\" 1 0 0 1 5 1") != std::string::npos,
            "team records should serialize as quoted name, colour, max players and friendly fire");

    require(rejects([] { (void)fps::scene::parseGameMode("fps-game-mode 9\n"); }),
            "unknown game-mode versions should still fail");
    require(rejects([] {
                (void)fps::scene::parseGameMode(
                    "fps-game-mode 3\ndefault-pawn \"gameobjects/fps-character.fpsobj\"\n"
                    "team \"Red\" 1 0 0 1 0 2\n");
            }),
            "a friendly-fire flag other than 0 or 1 should fail");
    require(rejects([] {
                (void)fps::scene::parseGameMode(
                    "fps-game-mode 3\ndefault-pawn \"gameobjects/fps-character.fpsobj\"\n"
                    "team \"Red\" 1 0 0 1 0 0\nteam \"Red\" 0 1 0 1 0 0\n");
            }),
            "duplicate team names should fail validation");
    auto tooMany = teamMode(static_cast<int>(scene::maximumGameTeams) + 1, 0, false);
    require(!scene::validate(tooMany).empty(), "more teams than the limit should fail validation");
    auto badColour = teamMode(2, 0, false);
    badColour.teams[1].colour[0] = 1.5f;
    require(!scene::validate(badColour).empty(), "colour channels above 1 should fail validation");
}

void teamJoinAndDamage() {
    using namespace fps;
    const gameplay::GameMode mode(teamMode(2, 2, false));
    gameplay::GameState state;
    mode.initializeState(state);
    require(state.teamScores.size() == 2, "team scores should be sized from the authored teams");

    // Balanced fill: the lowest index with the fewest players wins each join.
    require(mode.addPlayer(state, 10) == 0 && mode.addPlayer(state, 11) == 1 &&
                mode.addPlayer(state, 12) == 0 && mode.addPlayer(state, 13) == 1,
            "players should fill teams alternately while both have room");
    require(!mode.addPlayer(state, 14).has_value(),
            "a join should be refused when every team is full");
    require(mode.addPlayer(state, 10) == 0 && state.players.size() == 4,
            "re-adding a player should return the existing team without duplicating it");

    require(!mode.allowsDamage(0, 0), "friendly fire should be blocked when the team disables it");
    require(mode.allowsDamage(0, 1), "enemy damage should always be allowed");
    require(!mode.allowsDamage(-1, 1) && !mode.allowsDamage(0, 5),
            "invalid team ids should never allow damage");

    const gameplay::GameMode freeForAll(teamMode(0, 0, false));
    gameplay::GameState solo;
    freeForAll.initializeState(solo);
    require(solo.teamScores.empty() && freeForAll.addPlayer(solo, 1) == 0 &&
                freeForAll.addPlayer(solo, 2) == 0 && freeForAll.allowsDamage(0, 0),
            "free-for-all should keep every player on team 0 and allow damage");
}

void killScoringAndStats() {
    using namespace fps;
    auto asset = teamMode(2, 0, false);
    asset.killScore = 2;
    const gameplay::GameMode mode(asset);
    gameplay::GameState state;
    mode.initializeState(state);
    mode.addPlayer(state, 1); // team 0
    mode.addPlayer(state, 2); // team 1
    mode.addPlayer(state, 3); // team 0
    mode.addPlayer(state, 4); // team 1

    const std::array<std::uint64_t, 2> assists{3, 4};
    require(mode.recordKill(state, 2, 1, assists), "an enemy kill should be recorded");
    const auto &killer = *std::find_if(state.players.begin(), state.players.end(),
                                       [](const auto &p) { return p.playerId == 2; });
    const auto &victim = *std::find_if(state.players.begin(), state.players.end(),
                                       [](const auto &p) { return p.playerId == 1; });
    const auto &assistant = *std::find_if(state.players.begin(), state.players.end(),
                                          [](const auto &p) { return p.playerId == 3; });
    const auto &otherAssistant = *std::find_if(state.players.begin(), state.players.end(),
                                               [](const auto &p) { return p.playerId == 4; });
    require(killer.kills == 1 && killer.score == 2, "the killer should gain kill score");
    require(victim.deaths == 1 && victim.kills == 0, "the victim should record a death");
    require(assistant.assists == 1 && assistant.score == 0 && otherAssistant.assists == 1,
            "assists should count without adding score");
    require(state.teamScores[1] == 2 && state.teamScores[0] == 0,
            "the killer's team should gain the kill score");

    require(!mode.recordKill(state, 3, 1),
            "a friendly kill should be refused with friendly fire off");
    const auto &victimAfterBlocked = *std::find_if(state.players.begin(), state.players.end(),
                                                   [](const auto &p) { return p.playerId == 1; });
    require(victimAfterBlocked.deaths == 1, "a refused friendly kill should change nothing");

    const gameplay::MatchFlow flow(mode);
    flow.playerSpawned(state, 1);
    require(mode.recordKill(state, 1, 1), "a self-kill should be recorded as a death");
    const auto &self = *std::find_if(state.players.begin(), state.players.end(),
                                     [](const auto &p) { return p.playerId == 1; });
    require(self.deaths == 2 && self.kills == 0 && self.score == 0,
            "a self-kill should add a death and no score");

    require(mode.recordKill(state, 0, 4) && state.teamScores[1] == 2,
            "an environmental death should not award a kill");
    require(!mode.recordKill(state, 2, 0), "a kill with no victim should be refused");
}

void matchFlowRules() {
    using namespace fps;
    // Free-for-all, warmup then a single timed round: kills during warmup do not score.
    auto solo = teamMode(0, 0, false);
    solo.warmupSeconds = 2;
    solo.roundSeconds = 10;
    const gameplay::GameMode soloMode(solo);
    gameplay::GameState soloState;
    soloMode.initializeState(soloState);
    soloMode.addPlayer(soloState, 1);
    soloMode.addPlayer(soloState, 2);
    gameplay::MatchFlow soloFlow(soloMode);
    require(soloFlow.start(soloState).size() == 1 &&
                soloState.phase == gameplay::MatchPhase::Warmup,
            "a match with warmup should enter Warmup first");
    require(soloFlow.start(soloState).empty(), "start should be idempotent");
    require(soloFlow.kill(soloState, 1, 2).empty() && soloState.players[0].kills == 0,
            "kills during warmup should not count");
    soloFlow.advance(soloState, 2.0);
    require(soloState.phase == gameplay::MatchPhase::InProgress && soloState.round == 1,
            "warmup should hand off to round 1");
    const auto killed = soloFlow.kill(soloState, 1, 2);
    require(killed.size() == 2 && killed[0].kind == gameplay::MatchEventKind::PlayerKilled &&
                killed[1].kind == gameplay::MatchEventKind::ScoreChanged && killed[1].score == 1,
            "a kill should emit PlayerKilled and ScoreChanged");
    soloFlow.advance(soloState, 10.0);
    require(soloState.phase == gameplay::MatchPhase::MatchEnd && soloState.matchDecided &&
                soloState.matchWinnerPlayer == 1,
            "a single-round match should end at the time limit with the leader winning");

    // Team deathmatch: the score limit ends the match immediately.
    auto tdm = teamMode(2, 0, false);
    tdm.scoreLimit = 3;
    tdm.roundCount = 2;
    const gameplay::GameMode tdmMode(tdm);
    gameplay::GameState tdmState;
    tdmMode.initializeState(tdmState);
    tdmMode.addPlayer(tdmState, 1); // team 0
    tdmMode.addPlayer(tdmState, 2); // team 1
    tdmMode.addPlayer(tdmState, 3); // team 0
    tdmMode.addPlayer(tdmState, 4); // team 1
    gameplay::MatchFlow tdmFlow(tdmMode);
    tdmFlow.start(tdmState);
    require(tdmState.phase == gameplay::MatchPhase::InProgress,
            "without warmup the first round should begin at start");
    tdmFlow.kill(tdmState, 1, 2);
    require(tdmFlow.kill(tdmState, 3, 2).empty(),
            "a second kill on a defeated player should be refused");
    tdmFlow.kill(tdmState, 3, 4);
    require(tdmState.phase == gameplay::MatchPhase::InProgress,
            "two kills should not reach a limit of three");
    tdmFlow.playerSpawned(tdmState, 2);
    tdmFlow.kill(tdmState, 1, 2);
    require(tdmState.phase == gameplay::MatchPhase::MatchEnd && tdmState.matchDecided &&
                tdmState.matchWinnerTeam == 0,
            "reaching the score limit should end the match for the leading team");
    require(tdmFlow.kill(tdmState, 1, 2).empty(),
            "kills after the match ends should not change the result");

    // Elimination: last-team-standing ends each round; two round wins decide a tie as a draw.
    auto elimination = teamMode(2, 0, false);
    elimination.winCondition = scene::MatchWinCondition::LastTeamStanding;
    elimination.roundCount = 2;
    elimination.roundEndSeconds = 1;
    const gameplay::GameMode elimMode(elimination);
    gameplay::GameState elim;
    elimMode.initializeState(elim);
    for (std::uint64_t id = 1; id <= 4; ++id)
        elimMode.addPlayer(elim, id); // 1,3 = red; 2,4 = blue
    gameplay::MatchFlow elimFlow(elimMode);
    elimFlow.start(elim);
    elimFlow.kill(elim, 1, 2);
    require(elim.phase == gameplay::MatchPhase::InProgress,
            "one surviving blue player should not end the round");
    elimFlow.kill(elim, 1, 4);
    require(elim.phase == gameplay::MatchPhase::RoundEnd && elim.teamRoundWins[0] == 1 &&
                elim.roundWinnerTeam == 0,
            "eliminating the last blue player should end round 1 for red");
    elimFlow.advance(elim, 1.0);
    require(elim.phase == gameplay::MatchPhase::InProgress && elim.round == 2 &&
                elim.players[1].alive && elim.players[3].alive,
            "the next round should start with every player alive");
    elimFlow.kill(elim, 2, 1);
    elimFlow.kill(elim, 2, 3);
    require(elim.teamRoundWins[1] == 1, "blue should win round 2");
    require(elim.phase == gameplay::MatchPhase::MatchEnd && elim.matchDecided &&
                elim.matchWinnerTeam == -1,
            "a tied round count should end the match as a draw");

    // Round time limit with most-score: the higher team score wins the round.
    auto timed = teamMode(2, 0, false);
    timed.roundSeconds = 5;
    timed.roundCount = 2;
    timed.roundEndSeconds = 0;
    const gameplay::GameMode timedMode(timed);
    gameplay::GameState timedState;
    timedMode.initializeState(timedState);
    timedMode.addPlayer(timedState, 1);
    timedMode.addPlayer(timedState, 2);
    gameplay::MatchFlow timedFlow(timedMode);
    timedFlow.start(timedState);
    timedFlow.kill(timedState, 1, 2);
    timedFlow.advance(timedState, 5.0);
    require(timedState.phase == gameplay::MatchPhase::RoundEnd &&
                timedState.teamRoundWins[0] == 1 && timedState.roundWinnerTeam == 0,
            "an expired round should award the leading team and enter RoundEnd");
    timedFlow.advance(timedState, 0.0);
    require(timedState.phase == gameplay::MatchPhase::InProgress && timedState.round == 2,
            "a zero round-end delay should start the next round on the next step");

    bool rejected = false;
    try {
        timedFlow.advance(timedState, -1.0);
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    require(rejected, "negative match time should be rejected");
}

void playerStartTeamTags() {
    using namespace fps;
    const auto dir = std::filesystem::temp_directory_path() / "fps-match-rules-tests";
    std::filesystem::create_directories(dir);
    const auto file = dir / "spawn-team.fps";
    scene::Scene world;
    const auto id = world.create("Spawn", {{0, 0, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0);
    world.find(id)->playerStart = true;
    world.find(id)->playerStartTeam = 1;
    world.save(file);
    const auto loaded = scene::Scene::load(file);
    require(loaded.find(id)->playerStart && loaded.find(id)->playerStartTeam == 1,
            "a PlayerStart team tag should round-trip through scene v22");

    // A v21 document has `player-start <0|1>` only and migrates to any team (-1).
    auto readAll = [&] {
        std::ifstream input(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    };
    auto writeAll = [&](const std::string &text) {
        std::ofstream output(file, std::ios::binary | std::ios::trunc);
        output << text;
    };
    std::string text = readAll();
    const auto header = text.find("fps-scene 22\n");
    const auto record = text.find("player-start 1 1\n");
    require(header == 0 && record != std::string::npos,
            "the saved scene should declare version 22 with a team-tagged PlayerStart");
    std::string v21 = text;
    v21.replace(0, std::string("fps-scene 22").size(), "fps-scene 21");
    v21.replace(record, std::string("player-start 1 1").size(), "player-start 1");
    writeAll(v21);
    require(scene::Scene::load(file).find(id)->playerStartTeam == -1,
            "a v21 PlayerStart should migrate to any team");

    std::string outOfRange = text;
    outOfRange.replace(record, std::string("player-start 1 1").size(), "player-start 1 9");
    writeAll(outOfRange);
    require(rejects([&] { (void)scene::Scene::load(file); }),
            "a PlayerStart team outside -1..7 should be rejected");
    std::filesystem::remove(file);
}

void respawnAndWaveRules() {
    using namespace fps;
    // Wave respawn: every due wave is an event for the team, and the round keeps running.
    auto wave = teamMode(2, 0, false);
    wave.respawnMode = scene::RespawnMode::Wave;
    wave.respawnWaveSeconds = 4;
    wave.spawnProtectionSeconds = 2;
    wave.roundCount = 2;
    const gameplay::GameMode waveMode(wave);
    gameplay::GameState state;
    waveMode.initializeState(state);
    waveMode.addPlayer(state, 1);
    waveMode.addPlayer(state, 2);
    const gameplay::MatchFlow flow(waveMode);
    flow.start(state);
    require(state.waveRemaining.size() == 2 && state.waveRemaining[0] == 4,
            "wave timers should start at the authored interval for every team");
    flow.kill(state, 2, 1);
    require(gameplay::MatchFlow::isProtected(state, 2),
            "players should be protected when a round starts their spawn");
    const auto waveEvents = flow.advance(state, 4.0);
    const auto isWave = [](const gameplay::MatchEvent &event, int team) {
        return event.kind == gameplay::MatchEventKind::WaveRespawn && event.team == team;
    };
    require(waveEvents.size() == 2 && isWave(waveEvents[0], 0) && isWave(waveEvents[1], 1),
            "each team's wave should emit one WaveRespawn event when its interval expires");
    require(state.phase == gameplay::MatchPhase::InProgress, "waves should not end the round");
    flow.playerSpawned(state, 1);
    require(gameplay::MatchFlow::isProtected(state, 1) && state.players[0].alive,
            "a respawned player should be alive and protected for the authored time");
    flow.advance(state, 2.0);
    require(!gameplay::MatchFlow::isProtected(state, 1),
            "spawn protection should expire after its authored time");

    // Free-for-all waves are one event with team -1 (every dead player respawns).
    auto freeForAll = teamMode(0, 0, false);
    freeForAll.respawnMode = scene::RespawnMode::Wave;
    freeForAll.respawnWaveSeconds = 1;
    freeForAll.roundSeconds = 30;
    const gameplay::GameMode ffaMode(freeForAll);
    gameplay::GameState ffa;
    ffaMode.initializeState(ffa);
    const gameplay::MatchFlow ffaFlow(ffaMode);
    ffaFlow.start(ffa);
    const auto ffaWave = ffaFlow.advance(ffa, 1.0);
    require(ffaWave.size() == 1 && ffaWave[0].team == -1,
            "free-for-all waves should be a single all-player event");

    // Wave mode needs a positive interval; the v5 fields round-trip.
    auto invalid = wave;
    invalid.respawnWaveSeconds = 0;
    require(!scene::validate(invalid).empty(), "a zero wave interval should fail validation");
    const auto text = scene::serializeGameMode(wave);
    require(scene::parseGameMode(text) == wave &&
                text.find("respawn-mode wave") != std::string::npos,
            "respawn mode, wave interval and spawn protection should round-trip");
    require(
        scene::parseGameMode("fps-game-mode 4\ndefault-pawn \"gameobjects/fps-character.fpsobj\"\n")
                .respawnMode == scene::RespawnMode::Individual,
        "a v4 game mode should migrate to individual respawn");
}

void teamPlayerStartSelection() {
    using namespace fps;
    scene::Scene world;
    const auto placeStart = [&](const char *name, int team, float x) {
        const auto id = world.create(name, {{x, 0, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0);
        world.find(id)->playerStart = true;
        world.find(id)->playerStartTeam = team;
        return id;
    };
    const auto redOne = placeStart("RedOne", 0, 1);
    const auto blueOne = placeStart("BlueOne", 1, 2);
    const auto untagged = placeStart("Any", -1, 3);
    require(gameplay::selectPlayerStart(world, 0) == redOne,
            "a team should spawn at its own lowest-id PlayerStart");
    require(gameplay::selectPlayerStart(world, 1) == blueOne,
            "the other team should spawn at its own PlayerStart");
    require(gameplay::selectPlayerStart(world, -1) == redOne,
            "free-for-all should keep the lowest-id PlayerStart regardless of tags");
    world.find(redOne)->playerStart = false;
    world.find(blueOne)->playerStart = false;
    require(gameplay::selectPlayerStart(world, 0) == untagged,
            "a team should fall back to an untagged PlayerStart when its own is missing");
    world.find(untagged)->playerStart = false;
    const auto fallback = placeStart("Enemy", 1, 4);
    require(gameplay::selectPlayerStart(world, 0) == fallback,
            "with no fitting marker a team should fall back to any PlayerStart");
    world.find(fallback)->playerStart = false;
    require(!gameplay::selectPlayerStart(world, 0).has_value(),
            "a level without PlayerStart markers should select none");
}

const fps::script::Value &hudValue(const fps::gameplay::MatchHudValues &values,
                                   const std::string &name) {
    for (const auto &[key, value] : values)
        if (key == name)
            return value;
    throw std::runtime_error("missing HUD value " + name);
}

void matchHudBindings() {
    using namespace fps;
    require(gameplay::formatMatchClock(0.2) == "0:01" && gameplay::formatMatchClock(61) == "1:01" &&
                gameplay::formatMatchClock(125.0) == "2:05" &&
                gameplay::formatMatchClock(-3) == "0:00" &&
                gameplay::formatMatchClock(std::numeric_limits<double>::infinity()) == "--:--",
            "the match clock should round up, clamp negatives and show --:-- when unlimited");
    require(gameplay::killFeedLine("You", "Player 2") == "You > Player 2" &&
                gameplay::killFeedLine("", "Player 2") == "Player 2 fell",
            "kill feed rows should name the killer, or record a fall without one");

    auto tdm = teamMode(2, 0, false);
    tdm.scoreLimit = 2;
    tdm.warmupSeconds = 3;
    const gameplay::GameMode mode(tdm);
    gameplay::GameState state;
    mode.initializeState(state);
    mode.addPlayer(state, 1); // team 0, local
    mode.addPlayer(state, 2); // team 1
    const std::vector<std::string> noFeed;
    require(
        !std::get<bool>(hudValue(gameplay::matchHudValues(mode, state, 1, noFeed), "Match.Active")),
        "the HUD should stay hidden before the match starts");

    gameplay::MatchFlow flow(mode);
    flow.start(state);
    auto values = gameplay::matchHudValues(mode, state, 1, noFeed);
    require(std::get<std::string>(hudValue(values, "Match.Phase")) == "WARM UP" &&
                std::get<std::string>(hudValue(values, "Match.Clock")) == "0:03",
            "warmup should show its phase and countdown");
    require(std::get<std::string>(hudValue(values, "Team.0.Name")) == "Red" &&
                std::get<bool>(hudValue(values, "Team.0.Visible")) &&
                !std::get<bool>(hudValue(values, "Team.2.Visible")),
            "team rows should show authored teams only");

    flow.advance(state, 3.0);
    flow.kill(state, 1, 2);
    const std::vector<std::string> feed{"You > Player 2"};
    values = gameplay::matchHudValues(mode, state, 1, feed);
    require(std::get<std::int64_t>(hudValue(values, "Match.Kills")) == 1 &&
                std::get<std::int64_t>(hudValue(values, "Team.0.Score")) == 1 &&
                std::get<std::string>(hudValue(values, "KillFeed.4")) == "You > Player 2" &&
                std::get<bool>(hudValue(values, "Match.KillFeed")),
            "kills should update the local counters, team score and the kill feed");
    require(std::get<std::string>(hudValue(values, "Match.Winner")).empty(),
            "no winner should be shown while the match runs");
    flow.playerSpawned(state, 2);
    flow.kill(state, 1, 2);
    values = gameplay::matchHudValues(mode, state, 1, feed);
    require(std::get<bool>(hudValue(values, "Match.Ended")) &&
                std::get<std::string>(hudValue(values, "Match.Winner")) == "Red wins",
            "the winning team should be named when the match ends");
}

} // namespace

int main() {
    try {
        migrationAndFormat();
        teamJoinAndDamage();
        killScoringAndStats();
        matchFlowRules();
        playerStartTeamTags();
        respawnAndWaveRules();
        teamPlayerStartSelection();
        matchHudBindings();
        std::cout << "match rules: team format, migration, join balance, friendly fire and kill "
                     "scoring passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "match rules test failed: " << error.what() << '\n';
        return 1;
    }
}
