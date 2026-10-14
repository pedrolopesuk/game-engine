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
    require(scene::serializeGameMode(migrated).starts_with("fps-game-mode 2"),
            "a serialized game mode should declare version 2");

    auto authored = migrated;
    authored.defaultBehaviorTree = "ai/bot-combat.fpsbt";
    authored.defaultBlackboard = "ai/bot.fpsbb";
    const auto roundTripped = scene::parseGameMode(scene::serializeGameMode(authored));
    require(roundTripped.defaultBehaviorTree == "ai/bot-combat.fpsbt" &&
                roundTripped.defaultBlackboard == "ai/bot.fpsbb",
            "AI fields should round-trip");
}

} // namespace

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
        if (argc > 1)
            botAssetsDrive(argv[1]);
    } catch (const std::exception &error) {
        std::fprintf(stderr, "FAILED: %s\n", error.what());
        return 1;
    }
    return 0;
}
