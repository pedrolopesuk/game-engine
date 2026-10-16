#pragma once

// Behavior Tree asset (.fpsbt): a versioned text document describing a rooted tree of composites,
// decorators, services and tasks. The generic engine owns this model and its execution; FPS-only
// behavior (firing a weapon) is registered by the FPS module as a named task.

#include "engine/ai/blackboard.hpp"
#include "engine/core/camera.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fps::ai {

inline constexpr std::uint32_t behaviorTreeFormatVersion = 2;

enum class NodeType : std::uint8_t {
    // Composites
    Selector = 0,
    Sequence = 1,
    SimpleParallel = 2,
    // Decorators
    BlackboardCondition = 3,
    Cooldown = 4,
    Loop = 5,
    TimeLimit = 6,
    IsAtLocation = 7,
    ForceSuccess = 8,
    Inverter = 9,
    // Services
    UpdateTarget = 10,
    DefaultFocus = 11,
    // Tasks
    MoveTo = 12,
    Wait = 13,
    WaitBlackboardTime = 14,
    RotateToFace = 15,
    SetBlackboardValue = 16,
    RunGraph = 17,
    PlayAnimation = 18,
    FireWeapon = 19,
    FinishWithResult = 20,
    // fps-behavior-tree 2 (ADR 0067): navigation-aware tasks and a host reload task.
    FindRandomLocation = 21, // key <- a random walkable point (min/max distance from the agent)
    FindCoverLocation = 22,  // key <- a walkable point hidden from the threat at source-key
    FindStrafeLocation = 23, // result-key <- a point beside/behind the target at key
    ReloadWeapon = 24        // reloads the held weapon; running until the reload completes
};

const char *nodeTypeName(NodeType type) noexcept;
std::optional<NodeType> nodeTypeFromName(std::string_view name);
bool isComposite(NodeType type) noexcept;
bool isDecorator(NodeType type) noexcept;
bool isService(NodeType type) noexcept;
bool isTask(NodeType type) noexcept;

enum class AbortMode : std::uint8_t { None = 0, Self = 1, LowerPriority = 2, Both = 3 };
const char *abortModeName(AbortMode mode) noexcept;
std::optional<AbortMode> abortModeFromName(std::string_view name);

enum class Comparison : std::uint8_t {
    Equal = 0,
    NotEqual = 1,
    Less = 2,
    LessEqual = 3,
    Greater = 4,
    GreaterEqual = 5,
    Contains = 6
};
const char *comparisonName(Comparison comparison) noexcept;
std::optional<Comparison> comparisonFromName(std::string_view name);

// Simple Parallel finishes when its main task finishes (Immediate) or when all children finish
// (Delayed).
enum class FinishMode : std::uint8_t { Immediate = 0, Delayed = 1 };
const char *finishModeName(FinishMode mode) noexcept;
std::optional<FinishMode> finishModeFromName(std::string_view name);

// Finish With Result reports an explicit terminal status.
enum class TaskResult : std::uint8_t { Success = 0, Failure = 1 };
const char *taskResultName(TaskResult result) noexcept;
std::optional<TaskResult> taskResultFromName(std::string_view name);

// One node. Every node may carry decorators and services (checked before the node itself runs);
// composites and single-child decorators carry children. Property fields are only meaningful for
// the node types documented on them and are validated per type.
struct BehaviorTreeNode {
    NodeType type = NodeType::Selector;
    std::string name;
    std::vector<BehaviorTreeNode> decorators;
    std::vector<BehaviorTreeNode> services;
    std::vector<BehaviorTreeNode> children;

    // Blackboard keys (BlackboardCondition, IsAtLocation, UpdateTarget, RotateToFace,
    // WaitBlackboardTime, and SetBlackboardValue's destination when source is a literal).
    std::string key;
    // SetBlackboardValue: the source key when copying key -> key.
    std::string sourceKey;
    // UpdateTarget: the boolean "has target" key it writes alongside the entity/location keys.
    std::string resultKey;
    // Comparison / SetBlackboardValue literal, written only when `value` is engaged.
    std::optional<BlackboardValue> value;
    Comparison comparison = Comparison::Equal;

    // Cooldown (seconds), Time Limit (seconds), service Tick Interval (seconds), MoveTo
    // Acceptance Radius (metres), Wait (seconds), FindRandomLocation minimum distance,
    // FindCoverLocation search radius, FindStrafeLocation strafe step (metres).
    float numberA = 0;
    // Secondary number: MoveTo re-path distance (0 = 0.75 m), FindRandomLocation maximum distance
    // (0 = anywhere on the navigation mesh), FindStrafeLocation preferred range (0 = keep the
    // current distance; the agent corrects only when more than 30% off it).
    float numberB = 0;
    // Sequence: resume at the child that was running instead of re-checking from the first child
    // every tick (Unreal's behavior). Needed for ordered multi-step actions.
    bool memory = false;
    // Loop count (-1 = infinite).
    int integerA = 1;
    AbortMode abort = AbortMode::None;
    FinishMode finishMode = FinishMode::Immediate;
    TaskResult result = TaskResult::Success;

    // RunGraph: project-relative .fpsgraph path. PlayAnimation: clip name on the mesh.
    std::string asset;

    bool operator==(const BehaviorTreeNode &) const = default;
};

struct BehaviorTreeAsset {
    std::string name = "Behavior Tree";
    BehaviorTreeNode root;
    bool operator==(const BehaviorTreeAsset &) const = default;
};

BehaviorTreeAsset parseBehaviorTree(std::string_view text);
std::string serializeBehaviorTree(const BehaviorTreeAsset &asset);
std::vector<std::string> validateBehaviorTree(const BehaviorTreeAsset &asset);
// Project-relative resource references named by the tree (currently RunGraph .fpsgraph paths).
std::vector<std::pair<std::string, std::string>>
behaviorTreeReferences(const BehaviorTreeAsset &asset);

} // namespace fps::ai
