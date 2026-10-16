#include "tests/unit/no-crt-dialogs.hpp"

#include "engine/ai/behavior-tree-runtime.hpp"
#include "engine/ai/behavior-tree.hpp"
#include "engine/ai/blackboard.hpp"
#include "engine/ai/perception.hpp"
#include "engine/scene/gameplay-assets.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace fps;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float left, float right, float epsilon = .0001f) {
    return std::abs(left - right) <= epsilon;
}

template <typename F> void expectThrow(F &&fn, const char *message) {
    bool threw = false;
    try {
        fn();
    } catch (const std::runtime_error &) {
        threw = true;
    } catch (const std::invalid_argument &) {
        threw = true;
    }
    require(threw, message);
}

// --- Blackboard ---------------------------------------------------------------------------------

void blackboardRoundTrip() {
    ai::BlackboardAsset asset;
    asset.name = "Bot";
    asset.entries = {{"HasTarget", ai::BlackboardKeyType::Bool},
                     {"Target", ai::BlackboardKeyType::Entity},
                     {"TargetLocation", ai::BlackboardKeyType::Vector},
                     {"MoveSpeed", ai::BlackboardKeyType::Float},
                     {"MoveSpeedName", ai::BlackboardKeyType::Name},
                     {"Count", ai::BlackboardKeyType::Int}};
    const auto text = ai::serializeBlackboard(asset);
    require(ai::parseBlackboard(text) == asset, "blackboard round-trip should be stable");
}

void blackboardRejection() {
    expectThrow([] { (void)ai::parseBlackboard("fps-blackboard 1\nkey nope \"X\"\n"); },
                "unknown key type should be rejected");
    expectThrow(
        [] { (void)ai::parseBlackboard("fps-blackboard 1\nkey bool \"A\"\nkey bool \"A\"\n"); },
        "duplicate key names should be rejected");
    expectThrow([] { (void)ai::parseBlackboard("fps-blackboard 2\nkey bool \"A\"\n"); },
                "unsupported version should be rejected");
    expectThrow([] { (void)ai::parseBlackboard("fps-blackboard 1\nkey bool \"\n"); },
                "unterminated quote should be rejected");
}

void blackboardRuntime() {
    ai::BlackboardAsset asset;
    asset.name = "Bot";
    asset.entries = {{"HasTarget", ai::BlackboardKeyType::Bool},
                     {"Target", ai::BlackboardKeyType::Entity},
                     {"TargetLocation", ai::BlackboardKeyType::Vector},
                     {"MoveSpeed", ai::BlackboardKeyType::Float}};
    ai::Blackboard board(asset);
    require(board.has("Target"), "declared keys should exist");
    require(board.setBool("HasTarget", true) && board.getBool("HasTarget"),
            "bool set/get should round-trip");
    require(!board.setFloat("HasTarget", 1), "type mismatch should fail");
    require(board.setEntity("Target", 42) && board.getEntity("Target") == 42, "entity round-trip");
    core::Vec3 location{1, 2, 3};
    require(board.setVector("TargetLocation", location) &&
                near(board.getVector("TargetLocation").x, 1),
            "vector round-trip");
    require(board.setFloat("MoveSpeed", 2.5f) && near(board.getFloat("MoveSpeed"), 2.5f),
            "float round-trip");
    require(board.getBool("Missing", true), "missing key should use the fallback");
}

// --- Behavior Tree asset ------------------------------------------------------------------------

void behaviorTreeRoundTrip() {
    const char *source = "fps-behavior-tree 1\n"
                         "name \"Bot Combat\"\n"
                         "node Selector \"Root\"\n"
                         "  node Sequence \"Engage\"\n"
                         "    decorator BlackboardCondition \"Has target\"\n"
                         "      key \"HasTarget\"\n"
                         "      comparison equals\n"
                         "      bool-value 1\n"
                         "    endnode\n"
                         "    node MoveTo \"Move\"\n"
                         "      key \"TargetLocation\"\n"
                         "      acceptance-radius 0.5\n"
                         "    endnode\n"
                         "  endnode\n"
                         "endnode\n";
    const auto asset = ai::parseBehaviorTree(source);
    const auto reserialized = ai::serializeBehaviorTree(asset);
    require(ai::parseBehaviorTree(reserialized) == asset,
            "behavior tree round-trip should be stable");
}

void behaviorTreeRejection() {
    expectThrow(
        [] { (void)ai::parseBehaviorTree("fps-behavior-tree 1\nname \"X\"\nnode Nope \"R\"\n"); },
        "unknown node type should be rejected");
    expectThrow(
        [] { (void)ai::parseBehaviorTree("fps-behavior-tree 1\nname \"X\"\nnode MoveTo \"M\"\n"); },
        "a missing blackboard key should be rejected");
    expectThrow(
        [] {
            (void)ai::parseBehaviorTree(
                "fps-behavior-tree 1\nname \"X\"\nnode Selector \"R\"\nendnode\n");
        },
        "a composite without children should be rejected");
    expectThrow(
        [] {
            (void)ai::parseBehaviorTree(
                "fps-behavior-tree 1\nname \"X\"\nnode Sequence \"R\"\n  node MoveTo \"M\"\n    "
                "key "
                "\"Dest\"\n    node Wait \"W\"\n    endnode\n  endnode\nendnode\n");
        },
        "a task with children should be rejected");
}

// --- Runtime semantics --------------------------------------------------------------------------

ai::BehaviorTreeNode leaf(const char *name, ai::NodeType type = ai::NodeType::FinishWithResult) {
    ai::BehaviorTreeNode node;
    node.type = type;
    node.name = name;
    return node;
}

ai::BehaviorTreeAsset treeWith(ai::BehaviorTreeNode root) {
    ai::BehaviorTreeAsset asset;
    asset.name = "Test";
    asset.root = std::move(root);
    return asset;
}

void selectorAndSequence() {
    // Selector: fail then succeed -> Success.
    {
        ai::BehaviorTreeNode root = leaf("Root", ai::NodeType::Selector);
        auto fail = leaf("Fail");
        fail.result = ai::TaskResult::Failure;
        root.children.push_back(std::move(fail));
        root.children.push_back(leaf("Succeed"));
        ai::Blackboard board;
        ai::BehaviorTreeRunner runner(treeWith(std::move(root)), board, {});
        require(runner.tick(0.01f) == ai::TaskStatus::Success,
                "selector should return first success");
    }
    // Sequence: succeed then fail -> Failure.
    {
        ai::BehaviorTreeNode root = leaf("Root", ai::NodeType::Sequence);
        root.children.push_back(leaf("Succeed"));
        auto fail = leaf("Fail");
        fail.result = ai::TaskResult::Failure;
        root.children.push_back(std::move(fail));
        ai::Blackboard board;
        ai::BehaviorTreeRunner runner(treeWith(std::move(root)), board, {});
        require(runner.tick(0.01f) == ai::TaskStatus::Failure,
                "sequence should return first failure");
    }
}

void waitTask() {
    ai::BehaviorTreeNode wait = leaf("Wait", ai::NodeType::Wait);
    wait.numberA = 1.0f;
    ai::Blackboard board;
    ai::BehaviorTreeRunner runner(treeWith(std::move(wait)), board, {});
    require(runner.tick(0.25f) == ai::TaskStatus::Running, "wait should run before its duration");
    require(runner.tick(0.25f) == ai::TaskStatus::Running, "wait should keep running");
    require(runner.tick(0.5f) == ai::TaskStatus::Success, "wait should succeed after its duration");
}

void conditionGating() {
    // A Sequence gated by a false BlackboardCondition decorator fails; a Selector then picks the
    // second branch.
    ai::BlackboardAsset asset;
    asset.name = "BB";
    asset.entries = {{"HasTarget", ai::BlackboardKeyType::Bool}};
    ai::Blackboard board(asset);
    board.setBool("HasTarget", false);

    ai::BehaviorTreeNode root = leaf("Root", ai::NodeType::Selector);
    auto sequence = leaf("Engage", ai::NodeType::Sequence);
    ai::BehaviorTreeNode condition = leaf("Has target", ai::NodeType::BlackboardCondition);
    condition.key = "HasTarget";
    condition.value = true;
    sequence.decorators.push_back(std::move(condition));
    sequence.children.push_back(leaf("Fire", ai::NodeType::FinishWithResult));
    root.children.push_back(std::move(sequence));
    auto idle = leaf("Idle", ai::NodeType::Wait);
    idle.numberA = 5.0f;
    root.children.push_back(std::move(idle));

    ai::BehaviorTreeRunner runner(treeWith(std::move(root)), board, {});
    require(runner.tick(0.01f) == ai::TaskStatus::Running,
            "selector should fall through when gated");
    require(runner.debug().activePath.size() == 2 && runner.debug().activePath[1] == "Idle",
            "debugger should report the active branch");
}

void setValueAndCondition() {
    ai::BlackboardAsset asset;
    asset.name = "BB";
    asset.entries = {{"Flag", ai::BlackboardKeyType::Bool}};
    ai::Blackboard board(asset);

    ai::BehaviorTreeNode root = leaf("Root", ai::NodeType::Sequence);
    auto set = leaf("Set", ai::NodeType::SetBlackboardValue);
    set.key = "Flag";
    set.value = true;
    root.children.push_back(std::move(set));
    auto condition = leaf("Check", ai::NodeType::Sequence);
    ai::BehaviorTreeNode check = leaf("Cond", ai::NodeType::BlackboardCondition);
    check.key = "Flag";
    check.value = true;
    condition.decorators.push_back(std::move(check));
    condition.children.push_back(leaf("Done"));
    root.children.push_back(std::move(condition));

    ai::BehaviorTreeRunner runner(treeWith(std::move(root)), board, {});
    require(runner.tick(0.01f) == ai::TaskStatus::Success,
            "set blackboard value should satisfy a later condition");
}

void cooldownDecorator() {
    ai::Blackboard board;
    ai::BehaviorTreeNode root = leaf("Root", ai::NodeType::Sequence);
    ai::BehaviorTreeNode cooldown = leaf("Cooldown", ai::NodeType::Cooldown);
    cooldown.numberA = 1.0f;
    root.decorators.push_back(std::move(cooldown));
    root.children.push_back(leaf("Act"));

    ai::BehaviorTreeRunner runner(treeWith(std::move(root)), board, {});
    require(runner.tick(0.01f) == ai::TaskStatus::Success, "cooldown allows the first run");
    require(runner.tick(0.25f) == ai::TaskStatus::Failure, "cooldown blocks while cooling down");
    require(runner.tick(0.8f) == ai::TaskStatus::Success, "cooldown allows again after it elapses");
}

void moveToTask() {
    ai::BlackboardAsset asset;
    asset.name = "BB";
    asset.entries = {{"Dest", ai::BlackboardKeyType::Vector}};
    ai::Blackboard board(asset);
    board.setVector("Dest", {5, 0, 0});

    ai::BehaviorTreeNode move = leaf("Move", ai::NodeType::MoveTo);
    move.key = "Dest";
    move.numberA = 0.5f;

    core::Vec3 moved{};
    ai::BehaviorTreeContext context;
    context.position = [] { return core::Vec3{}; };
    context.move = [&](core::Vec3 direction) { moved = direction; };
    context.findPath = [](core::Vec3, core::Vec3) {
        return std::vector<core::Vec3>{{0, 0, 0}, {5, 0, 0}};
    };

    ai::BehaviorTreeRunner runner(treeWith(std::move(move)), board, std::move(context));
    require(runner.tick(0.01f) == ai::TaskStatus::Running, "move to should stay running");
    require(near(moved.x, 1) && near(moved.y, 0) && near(moved.z, 0),
            "move to should steer toward the destination");
}

// --- Perception ---------------------------------------------------------------------------------

void perceptionSight() {
    ai::PerceptionSettings settings;
    settings.sightRadius = 20;
    settings.loseSightRadius = 25;
    settings.peripheralHalfAngleDegrees = 90;
    settings.forgetTime = 2;
    ai::PerceptionComponent perception(settings);
    perception.setTeam(0);

    const ai::Observable target{10, {10, 0, 0}, 1};
    const std::vector<ai::Observable> observables{target};
    const auto clear = [](core::Vec3, core::Vec3) { return true; };

    perception.tick(0.016f, observables, clear, {0, 0, 0}, {1, 0, 0});
    require(perception.hasTarget(), "a target in front within radius and LOS should be seen");

    const auto blocked = [](core::Vec3, core::Vec3) { return false; };
    ai::PerceptionComponent occluded(settings);
    occluded.setTeam(0);
    occluded.tick(0.016f, observables, blocked, {0, 0, 0}, {1, 0, 0});
    require(!occluded.hasTarget(), "a target behind blocking geometry should not be seen");
}

void perceptionForget() {
    ai::PerceptionSettings settings;
    settings.sightRadius = 20;
    settings.forgetTime = 1;
    ai::PerceptionComponent perception(settings);
    perception.setTeam(0);
    const std::vector<ai::Observable> observables{{10, {5, 0, 0}, 1}};
    const auto clear = [](core::Vec3, core::Vec3) { return true; };
    perception.tick(0.016f, observables, clear, {0, 0, 0}, {1, 0, 0});
    require(perception.hasTarget(), "target should be seen initially");
    const std::vector<ai::Observable> none;
    for (int i = 0; i < 60; ++i)
        perception.tick(0.1f, none, clear, {0, 0, 0}, {1, 0, 0});
    require(!perception.hasTarget(), "a stale stimulus should be forgotten");
}

void perceptionHearingAndDamage() {
    ai::PerceptionSettings settings;
    settings.hearingRange = 30;
    ai::PerceptionComponent perception(settings);
    perception.setTeam(0);

    perception.reportNoise({.location = {20, 0, 0}, .loudness = 1, .instigator = 77}, {0, 0, 0});
    require(perception.hasTarget() && perception.bestTarget()->source == 77,
            "a loud noise within range should reveal its instigator");

    ai::PerceptionComponent far(settings);
    far.setTeam(0);
    far.reportNoise({.location = {100, 0, 0}, .loudness = 1, .instigator = 77}, {0, 0, 0});
    require(!far.hasTarget(), "a noise beyond hearing range should be ignored");

    ai::PerceptionComponent damaged(settings);
    damaged.setTeam(0);
    damaged.reportDamage(88, {3, 0, 0}, 40);
    require(damaged.hasTarget() && damaged.bestTarget()->source == 88,
            "damage sense should reveal the attacker");
}

// --- Shipped bot assets drive the generic runtime ----------------------------------------------

std::string readFile(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("cannot read " + path.string());
    return std::string((std::istreambuf_iterator<char>(file)), {});
}

void botAssetsDrive(const char *assetRoot) {
    const std::filesystem::path root(assetRoot);
    const auto blackboardAsset = ai::parseBlackboard(readFile(root / "ai" / "bot.fpsbb"));
    const auto treeAsset = ai::parseBehaviorTree(readFile(root / "ai" / "bot-combat.fpsbt"));
    require(blackboardAsset.entries.size() == 6, "shipped bot blackboard should declare six keys");

    ai::Blackboard board(blackboardAsset);
    core::Vec3 position{0, 0, 0};
    core::Vec3 steered{};
    ai::BehaviorTreeContext context;
    context.position = [&] { return position; };
    context.forward = [] { return core::Vec3{0, 0, -1}; };
    context.move = [&](core::Vec3 direction) { steered = direction; };
    context.look = [](core::Vec3) {};
    context.findPath = [](core::Vec3 from, core::Vec3 to) {
        return std::vector<core::Vec3>{from, to};
    };
    context.acquireTarget = [] { return ai::AcquiredTarget{true, 42, {10, 0, 0}}; };
    context.fire = [] { return true; };

    ai::BehaviorTreeRunner runner(treeAsset, board, std::move(context), "ai/bot-combat.fpsbt");
    for (int i = 0; i < 40; ++i)
        runner.tick(1.0f / 60.0f);
    require(runner.debug().assetPath == "ai/bot-combat.fpsbt",
            "runner debug state should identify the exact Behavior Tree asset");
    require(board.getBool("HasTarget"), "the bot tree should perceive a target");
    require(board.getEntity("Target") == 42, "the bot tree should write the target entity");
    require(steered.x > 0, "the bot tree should steer toward the acquired target");
}

// --- Game mode AI fields (v2) -------------------------------------------------------------------

void gameModeV2() {
    const char *v1 =
        "fps-game-mode 1\nname \"GM\"\ndefault-pawn \"gameobjects/starter-bot.fpsobj\"\n"
        "default-controller ai\n";
    const auto migrated = scene::parseGameMode(v1);
    require(migrated.defaultBehaviorTree.empty() && migrated.defaultBlackboard.empty(),
            "a v1 game mode should migrate with empty AI fields");
    require(scene::serializeGameMode(migrated).starts_with("fps-game-mode 7"),
            "a serialized game mode should declare version 7");

    auto authored = migrated;
    authored.defaultBehaviorTree = "ai/bot-combat.fpsbt";
    authored.defaultBlackboard = "ai/bot.fpsbb";
    const auto roundTripped = scene::parseGameMode(scene::serializeGameMode(authored));
    require(roundTripped.defaultBehaviorTree == "ai/bot-combat.fpsbt" &&
                roundTripped.defaultBlackboard == "ai/bot.fpsbb",
            "AI fields should round-trip");
}

} // namespace

// --- fps-behavior-tree 2 (ADR 0067)
// -----------------------------------------------------------------

void behaviorTreeV2Format() {
    // A v1 document migrates unchanged.
    const auto v1 =
        ai::parseBehaviorTree("fps-behavior-tree 1\nname \"Old\"\n"
                              "node Selector \"R\"\n  node Wait \"W\"\n    wait-seconds 1\n"
                              "  endnode\nendnode\n");
    require(ai::serializeBehaviorTree(v1).starts_with("fps-behavior-tree 2"),
            "a serialized behavior tree declares version 2");
    expectThrow([] { (void)ai::parseBehaviorTree("fps-behavior-tree 3\nname \"X\"\n"); },
                "a future behavior tree version is rejected");

    // Every new node and property round-trips.
    ai::BehaviorTreeNode root = {};
    root.type = ai::NodeType::Sequence;
    root.name = "Root";
    root.memory = true;
    ai::BehaviorTreeNode random;
    random.type = ai::NodeType::FindRandomLocation;
    random.name = "Random";
    random.key = "Patrol";
    random.numberA = 4;
    random.numberB = 20;
    ai::BehaviorTreeNode cover;
    cover.type = ai::NodeType::FindCoverLocation;
    cover.name = "Cover";
    cover.key = "CoverSpot";
    cover.sourceKey = "Threat";
    cover.numberA = 9;
    ai::BehaviorTreeNode strafe;
    strafe.type = ai::NodeType::FindStrafeLocation;
    strafe.name = "Strafe";
    strafe.key = "Target";
    strafe.resultKey = "StrafeSpot";
    strafe.sourceKey = "EngageDistance";
    strafe.numberA = 2.5f;
    strafe.numberB = 7;
    ai::BehaviorTreeNode move;
    move.type = ai::NodeType::MoveTo;
    move.name = "Move";
    move.key = "Patrol";
    move.numberA = 1;
    move.numberB = 2;
    ai::BehaviorTreeNode reload;
    reload.type = ai::NodeType::ReloadWeapon;
    reload.name = "Reload";
    root.children = {random, cover, strafe, move, reload};
    const auto asset = treeWith(root);
    const auto text = ai::serializeBehaviorTree(asset);
    require(text.find("memory 1") != std::string::npos &&
                text.find("max-distance 20") != std::string::npos &&
                text.find("search-radius 9") != std::string::npos &&
                text.find("keep-distance 7") != std::string::npos &&
                text.find("repath-distance 2") != std::string::npos,
            "the new properties are serialized by name");
    require(ai::parseBehaviorTree(text) == asset, "a v2 behavior tree round-trips");

    // Rejections.
    const auto bad = [](const char *body) {
        expectThrow(
            [&] {
                (void)ai::parseBehaviorTree(std::string("fps-behavior-tree 2\nname \"X\"\n") +
                                            body);
            },
            body);
    };
    bad("node Selector \"R\"\n  memory 1\n  node Wait \"W\"\n  endnode\nendnode\n");
    bad("node Sequence \"R\"\n  node FindCoverLocation \"C\"\n    key \"K\"\n    search-radius 5\n"
        "  endnode\nendnode\n");
    bad("node Sequence \"R\"\n  node FindStrafeLocation \"S\"\n    key \"T\"\n    strafe-step 2\n"
        "  endnode\nendnode\n");
    bad("node Sequence \"R\"\n  node FindRandomLocation \"F\"\n    key \"K\"\n    min-distance 9\n"
        "    max-distance 3\n  endnode\nendnode\n");
    bad("node Sequence \"R\"\n  node FindStrafeLocation \"S\"\n    key \"T\"\n    result-key "
        "\"D\"\n"
        "    strafe-step 0\n  endnode\nendnode\n");
    bad("node Sequence \"R\"\n  node Wait \"W\"\n    memory 2\n  endnode\nendnode\n");
}

// A tree host that records what it was asked to do.
struct Probe {
    core::Vec3 position{};
    std::vector<core::Vec3> moves;
    int pathQueries = 0;
    bool pathAvailable = true;
    int reloads = 0;
};

ai::BehaviorTreeContext probeContext(Probe &probe) {
    ai::BehaviorTreeContext context;
    context.position = [&probe] { return probe.position; };
    context.move = [&probe](core::Vec3 direction) { probe.moves.push_back(direction); };
    context.findPath = [&probe](core::Vec3 from,
                                core::Vec3 to) -> std::optional<std::vector<core::Vec3>> {
        ++probe.pathQueries;
        if (!probe.pathAvailable)
            return std::nullopt;
        return std::vector<core::Vec3>{from, to};
    };
    context.randomLocation = [](float minimum, float maximum) -> std::optional<core::Vec3> {
        return core::Vec3{minimum + 1, 0, maximum};
    };
    context.coverLocation = [](core::Vec3 threat, float radius) -> std::optional<core::Vec3> {
        return core::Vec3{threat.x + radius, 0, threat.z};
    };
    context.navigablePoint = [](core::Vec3 point) -> std::optional<core::Vec3> { return point; };
    context.reload = [&probe]() {
        ++probe.reloads;
        return probe.reloads >= 3 ? ai::TaskStatus::Success : ai::TaskStatus::Running;
    };
    return context;
}

ai::BlackboardAsset probeBoard() {
    ai::BlackboardAsset asset;
    asset.name = "Probe";
    asset.entries = {
        {"Patrol", ai::BlackboardKeyType::Vector},     {"Target", ai::BlackboardKeyType::Vector},
        {"Threat", ai::BlackboardKeyType::Vector},     {"CoverSpot", ai::BlackboardKeyType::Vector},
        {"StrafeSpot", ai::BlackboardKeyType::Vector}, {"Distance", ai::BlackboardKeyType::Float},
        {"Flag", ai::BlackboardKeyType::Bool}};
    return asset;
}

void sequenceMemory() {
    // [Wait 1 s, Wait 1 s, Set Flag]. Without memory the second wait never lets the first one
    // finish twice, so the sequence cannot get past it; with memory it resumes where it was.
    const auto build = [](bool memory) {
        ai::BehaviorTreeNode root = leaf("Root", ai::NodeType::Sequence);
        root.memory = memory;
        auto first = leaf("First", ai::NodeType::Wait);
        first.numberA = 1;
        auto second = leaf("Second", ai::NodeType::Wait);
        second.numberA = 1;
        auto set = leaf("Set", ai::NodeType::SetBlackboardValue);
        set.key = "Flag";
        set.value = true;
        root.children = {first, second, set};
        return treeWith(root);
    };
    for (const bool memory : {false, true}) {
        ai::Blackboard board(probeBoard());
        Probe probe;
        ai::BehaviorTreeRunner runner(build(memory), board, probeContext(probe));
        bool finished = false;
        for (int tick = 0; tick < 60 * 5 && !finished; ++tick)
            finished = runner.tick(1.f / 60.f) == ai::TaskStatus::Success;
        require(finished == memory && board.getBool("Flag") == memory,
                memory ? "a Sequence with memory finishes its steps in order"
                       : "a Sequence without memory keeps re-checking its first step");
    }
    // A failing condition drops the memory: the sequence starts over when it becomes true again.
    ai::BehaviorTreeNode root = leaf("Root", ai::NodeType::Sequence);
    root.memory = true;
    ai::BehaviorTreeNode condition = leaf("Gate", ai::NodeType::BlackboardCondition);
    condition.key = "Flag";
    condition.value = true;
    root.decorators.push_back(condition);
    auto wait = leaf("Wait", ai::NodeType::Wait);
    wait.numberA = 1;
    root.children = {wait, leaf("Done")};
    ai::Blackboard board(probeBoard());
    Probe probe;
    ai::BehaviorTreeRunner runner(treeWith(root), board, probeContext(probe));
    board.setBool("Flag", true);
    for (int tick = 0; tick < 30; ++tick)
        (void)runner.tick(1.f / 60.f);
    board.setBool("Flag", false);
    require(runner.tick(1.f / 60.f) == ai::TaskStatus::Failure, "the gate closes the sequence");
    board.setBool("Flag", true);
    int ticks = 0;
    while (runner.tick(1.f / 60.f) != ai::TaskStatus::Success && ticks < 200)
        ++ticks;
    require(ticks >= 55, "a gated Sequence with memory restarts its wait after the gate reopens");
}

void selectorAbortsLowerBranch() {
    // Priority 1 needs Flag; priority 2 is a 1 s wait. When Flag turns on mid-wait the wait is
    // aborted and starts from zero the next time it runs.
    ai::BehaviorTreeNode root = leaf("Root", ai::NodeType::Selector);
    auto high = leaf("High", ai::NodeType::Sequence);
    ai::BehaviorTreeNode gate = leaf("Gate", ai::NodeType::BlackboardCondition);
    gate.key = "Flag";
    gate.value = true;
    high.decorators.push_back(gate);
    high.children.push_back(leaf("Act", ai::NodeType::Wait));
    high.children[0].numberA = 100;
    auto low = leaf("Low", ai::NodeType::Wait);
    low.numberA = 1;
    root.children = {high, low};
    ai::Blackboard board(probeBoard());
    Probe probe;
    ai::BehaviorTreeRunner runner(treeWith(root), board, probeContext(probe));
    for (int tick = 0; tick < 30; ++tick)
        (void)runner.tick(1.f / 60.f); // half a second into the low wait
    board.setBool("Flag", true);
    (void)runner.tick(1.f / 60.f);
    board.setBool("Flag", false);
    int ticks = 0;
    while (runner.tick(1.f / 60.f) != ai::TaskStatus::Success && ticks < 200)
        ++ticks;
    require(ticks >= 55, "an aborted lower-priority branch restarts from zero");
}

void navigationTasks() {
    ai::BehaviorTreeNode root = leaf("Root", ai::NodeType::Sequence);
    auto random = leaf("Random", ai::NodeType::FindRandomLocation);
    random.key = "Patrol";
    random.numberA = 3;
    random.numberB = 9;
    auto cover = leaf("Cover", ai::NodeType::FindCoverLocation);
    cover.key = "CoverSpot";
    cover.sourceKey = "Threat";
    cover.numberA = 6;
    auto strafe = leaf("Strafe", ai::NodeType::FindStrafeLocation);
    strafe.key = "Target";
    strafe.resultKey = "StrafeSpot";
    strafe.sourceKey = "Distance";
    strafe.numberA = 2;
    strafe.numberB = 5;
    root.children = {random, cover, strafe};
    ai::Blackboard board(probeBoard());
    board.setVector("Threat", {10, 0, 0});
    board.setVector("Target", {0, 0, -8}); // 8 m ahead (-Z) of an agent at the origin
    board.setFloat("Distance", 5);
    Probe probe;
    ai::BehaviorTreeRunner runner(treeWith(root), board, probeContext(probe));
    require(runner.tick(.01f) == ai::TaskStatus::Success, "the navigation tasks succeed");
    require(near(board.getVector("Patrol").x, 4) && near(board.getVector("Patrol").z, 9),
            "FindRandomLocation passes its distances to the host and stores the point");
    require(near(board.getVector("CoverSpot").x, 16),
            "FindCoverLocation passes the threat and radius to the host");
    // Strafe: 8 m from the target with a 5 m preferred range (30% band = 1.5 m) and a 2 m step:
    // sideways 2, forward 1.5 (the 3 m error minus the band).
    auto spot = board.getVector("StrafeSpot");
    require(near(std::abs(spot.x), 2) && near(spot.z, -1.5f),
            "FindStrafeLocation steps sideways and toward the keep distance");
    const float firstSide = spot.x;
    (void)runner.tick(.01f);
    spot = board.getVector("StrafeSpot");
    require(near(spot.x, -firstSide), "the next strafe goes the other way");
    // The keep distance can come from a blackboard key (the bot's tuning).
    board.setFloat("Distance", 20);
    (void)runner.tick(.01f);
    require(board.getVector("StrafeSpot").z > 1.9f,
            "a larger keep distance from the blackboard moves the agent away from the target");
    // Inside the band the agent only strafes.
    board.setFloat("Distance", 8.5f);
    (void)runner.tick(.01f);
    require(near(board.getVector("StrafeSpot").z, 0),
            "an agent near its preferred range does not move toward or away from the target");
    // Failures: a host that finds nothing fails the task.
    ai::BehaviorTreeContext none = probeContext(probe);
    none.randomLocation = [](float, float) -> std::optional<core::Vec3> { return std::nullopt; };
    ai::BehaviorTreeRunner failing(treeWith(root), board, none);
    require(failing.tick(.01f) == ai::TaskStatus::Failure, "no random location fails the task");
    ai::BehaviorTreeContext blind;
    ai::BehaviorTreeRunner unsupported(treeWith(root), board, blind);
    require(unsupported.tick(.01f) == ai::TaskStatus::Failure,
            "a host without navigation queries reports the tasks as unsupported");
}

void moveToRobustness() {
    ai::BehaviorTreeNode move = leaf("Move", ai::NodeType::MoveTo);
    move.key = "Patrol";
    move.numberA = .5f;
    {
        // Unreachable: no path means Failure, not a blind walk into the wall.
        ai::Blackboard board(probeBoard());
        board.setVector("Patrol", {10, 0, 0});
        Probe probe;
        probe.pathAvailable = false;
        ai::BehaviorTreeRunner runner(treeWith(move), board, probeContext(probe));
        require(runner.tick(.01f) == ai::TaskStatus::Failure && probe.moves.empty(),
                "MoveTo fails when the destination is unreachable");
    }
    {
        // A moving destination is re-pathed; a still one keeps its path.
        ai::Blackboard board(probeBoard());
        board.setVector("Patrol", {10, 0, 0});
        Probe probe;
        ai::BehaviorTreeRunner runner(treeWith(move), board, probeContext(probe));
        (void)runner.tick(.01f);
        probe.position = {1, 0, 0};
        (void)runner.tick(.01f);
        require(probe.pathQueries == 1, "a path is kept while the destination does not move");
        board.setVector("Patrol", {10, 0, 5});
        (void)runner.tick(.01f);
        require(probe.pathQueries == 2, "a destination that moved is re-pathed");
    }
    {
        // Stuck: an agent that does not get anywhere in 1.5 s fails the task.
        ai::Blackboard board(probeBoard());
        board.setVector("Patrol", {10, 0, 0});
        Probe probe;
        ai::BehaviorTreeRunner runner(treeWith(move), board, probeContext(probe));
        ai::TaskStatus status = ai::TaskStatus::Running;
        int ticks = 0;
        while (status == ai::TaskStatus::Running && ticks < 60 * 4) {
            status = runner.tick(1.f / 60.f);
            ++ticks;
        }
        require(status == ai::TaskStatus::Failure && ticks > 60 && ticks < 60 * 2,
                "a mover that makes no progress fails after about 1.5 s");
    }
}

void reloadTask() {
    ai::BehaviorTreeNode root = leaf("Root", ai::NodeType::Sequence);
    root.children = {leaf("Reload", ai::NodeType::ReloadWeapon), leaf("Done")};
    ai::Blackboard board(probeBoard());
    Probe probe;
    ai::BehaviorTreeRunner runner(treeWith(root), board, probeContext(probe));
    require(runner.tick(.01f) == ai::TaskStatus::Running, "ReloadWeapon runs while reloading");
    require(runner.tick(.01f) == ai::TaskStatus::Running, "still reloading");
    require(runner.tick(.01f) == ai::TaskStatus::Success && probe.reloads == 3,
            "ReloadWeapon succeeds when the host reports the reload done");
    ai::BehaviorTreeRunner unsupported(treeWith(root), board, {});
    require(unsupported.tick(.01f) == ai::TaskStatus::Failure,
            "a host without a weapon cannot reload");
}

// The shipped Deathmatch bot assets parse, validate and only use declared blackboard keys.
void deathmatchAssets(const std::filesystem::path &assets) {
    const auto read = [&](const char *relative) {
        std::ifstream file(assets / relative, std::ios::binary);
        std::stringstream text;
        text << file.rdbuf();
        return text.str();
    };
    const auto board = ai::parseBlackboard(read("ai/bot-deathmatch.fpsbb"));
    const auto tree = ai::parseBehaviorTree(read("ai/bot-deathmatch.fpsbt"));
    require(ai::parseBehaviorTree(ai::serializeBehaviorTree(tree)) == tree,
            "the Deathmatch tree round-trips");
    std::set<std::string> keys;
    for (const auto &entry : board.entries)
        keys.insert(entry.name);
    std::set<std::string> used;
    std::function<void(const ai::BehaviorTreeNode &)> visit =
        [&](const ai::BehaviorTreeNode &node) {
            for (const auto *name : {&node.key, &node.sourceKey, &node.resultKey})
                if (!name->empty())
                    used.insert(*name);
            for (const auto &decorator : node.decorators)
                visit(decorator);
            for (const auto &service : node.services)
                visit(service);
            for (const auto &child : node.children)
                visit(child);
        };
    visit(tree.root);
    for (const auto &name : used)
        require(keys.contains(name), ("the Deathmatch tree uses undeclared key " + name).c_str());
    // The behaviours the owner asked for exist as named branches.
    const auto has = [&](const char *name) {
        bool found = false;
        std::function<void(const ai::BehaviorTreeNode &)> search =
            [&](const ai::BehaviorTreeNode &n) {
                found |= n.name == name;
                for (const auto &child : n.children)
                    search(child);
            };
        search(tree.root);
        return found;
    };
    for (const auto *branch : {"Reload in cover", "Retreat when hurt", "Dodge when hit", "Engage",
                               "Investigate", "Roam"})
        require(has(branch),
                (std::string("the Deathmatch tree has a '") + branch + "' branch").c_str());
}

int main(int argc, char **argv) {
    try {
        blackboardRoundTrip();
        blackboardRejection();
        blackboardRuntime();
        behaviorTreeRoundTrip();
        behaviorTreeRejection();
        selectorAndSequence();
        waitTask();
        conditionGating();
        setValueAndCondition();
        cooldownDecorator();
        moveToTask();
        perceptionSight();
        perceptionForget();
        perceptionHearingAndDamage();
        gameModeV2();
        behaviorTreeV2Format();
        sequenceMemory();
        selectorAbortsLowerBranch();
        navigationTasks();
        moveToRobustness();
        reloadTask();
        if (argc > 1)
            botAssetsDrive(argv[1]);
        if (argc > 1)
            deathmatchAssets(argv[1]);
    } catch (const std::exception &error) {
        std::fprintf(stderr, "FAILED: %s\n", error.what());
        return 1;
    }
    return 0;
}
