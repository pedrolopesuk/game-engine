#include "engine/ai/behavior-tree-runtime.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fps::ai {
namespace {

float distance(core::Vec3 a, core::Vec3 b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

core::Vec3 normalized(core::Vec3 value) {
    const float length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    if (length <= 1e-6f)
        return {};
    return {value.x / length, value.y / length, value.z / length};
}

bool isConditionDecorator(NodeType type) {
    return type == NodeType::BlackboardCondition || type == NodeType::Cooldown ||
           type == NodeType::IsAtLocation;
}

bool abortsSelf(AbortMode mode) {
    return mode == AbortMode::Self || mode == AbortMode::Both;
}
bool abortsLowerPriority(AbortMode mode) {
    return mode == AbortMode::LowerPriority || mode == AbortMode::Both;
}

TaskStatus invert(TaskStatus status) {
    if (status == TaskStatus::Success)
        return TaskStatus::Failure;
    if (status == TaskStatus::Failure)
        return TaskStatus::Success;
    return TaskStatus::Running;
}

// Numeric comparison coerces bool/int/float to double; strings and vectors compare equality only.
bool valuesEqual(const BlackboardValue &left, const BlackboardValue &right) {
    if (left.index() != right.index())
        return false;
    switch (left.index()) {
    case 0:
        return std::get<bool>(left) == std::get<bool>(right);
    case 1:
        return std::get<std::int64_t>(left) == std::get<std::int64_t>(right);
    case 2:
        return std::get<float>(left) == std::get<float>(right);
    case 3: {
        const auto a = std::get<core::Vec3>(left);
        const auto b = std::get<core::Vec3>(right);
        return a.x == b.x && a.y == b.y && a.z == b.z;
    }
    case 4:
        return std::get<std::uint64_t>(left) == std::get<std::uint64_t>(right);
    case 5:
        return std::get<std::string>(left) == std::get<std::string>(right);
    default:
        return false;
    }
}

bool valueMatches(const BlackboardValue &left, const BlackboardValue &right,
                  Comparison comparison) {
    const auto asDouble = [](const BlackboardValue &value) -> double {
        if (std::holds_alternative<float>(value))
            return std::get<float>(value);
        if (std::holds_alternative<std::int64_t>(value))
            return static_cast<double>(std::get<std::int64_t>(value));
        if (std::holds_alternative<bool>(value))
            return std::get<bool>(value) ? 1.0 : 0.0;
        return 0.0;
    };
    const bool numeric =
        (std::holds_alternative<float>(left) || std::holds_alternative<std::int64_t>(left) ||
         std::holds_alternative<bool>(left)) &&
        (std::holds_alternative<float>(right) || std::holds_alternative<std::int64_t>(right) ||
         std::holds_alternative<bool>(right));

    switch (comparison) {
    case Comparison::Equal:
        return valuesEqual(left, right);
    case Comparison::NotEqual:
        return !valuesEqual(left, right);
    case Comparison::Less:
        return numeric && asDouble(left) < asDouble(right);
    case Comparison::LessEqual:
        return numeric && asDouble(left) <= asDouble(right);
    case Comparison::Greater:
        return numeric && asDouble(left) > asDouble(right);
    case Comparison::GreaterEqual:
        return numeric && asDouble(left) >= asDouble(right);
    case Comparison::Contains: {
        const auto *haystack = std::get_if<std::string>(&left);
        const auto *needle = std::get_if<std::string>(&right);
        return haystack && needle && haystack->find(*needle) != std::string::npos;
    }
    }
    return false;
}

} // namespace

const char *taskStatusName(TaskStatus status) noexcept {
    switch (status) {
    case TaskStatus::Running:
        return "Running";
    case TaskStatus::Success:
        return "Success";
    case TaskStatus::Failure:
        return "Failure";
    }
    return "unknown";
}

struct BehaviorTreeRunner::Impl {
    enum class Role : std::uint8_t { Child, Decorator, Service };

    struct FlatNode {
        const BehaviorTreeNode *node = nullptr;
        int parent = -1;
        Role role = Role::Child;
        std::vector<int> decorators;
        std::vector<int> services;
        std::vector<int> children;
    };

    struct NodeState {
        TaskStatus status = TaskStatus::Success;
        int activeChild = -1;
        float timer = 0;
        float cooldownRemaining = 0;
        int loopRemaining = 0;
        bool loopStarted = false;
        std::vector<core::Vec3> path;
        std::size_t nextPoint = 1;
        // MoveTo: where the cached path leads, and progress tracking for stuck detection.
        core::Vec3 pathGoal{};
        core::Vec3 progressPosition{};
        float progressTimer = 0;
        // FindStrafeLocation: the side the last strafe used (alternates).
        float strafeSide = 1;
    };

    BehaviorTreeAsset definition;
    Blackboard &blackboard;
    BehaviorTreeContext context;
    std::vector<FlatNode> flat;
    std::vector<NodeState> state;
    BehaviorTreeDebugState debug;

    Impl(BehaviorTreeAsset asset, Blackboard &bb, BehaviorTreeContext ctx, std::string assetPath)
        : definition(std::move(asset)), blackboard(bb), context(std::move(ctx)) {
        debug.assetPath = std::move(assetPath);
        flatten(definition.root, -1, Role::Child);
    }

    int flatten(const BehaviorTreeNode &node, int parent, Role role) {
        const int index = static_cast<int>(flat.size());
        flat.push_back({&node, parent, role, {}, {}, {}});
        state.emplace_back();
        for (const auto &decorator : node.decorators) {
            const int child = flatten(decorator, index, Role::Decorator);
            flat[index].decorators.push_back(child);
        }
        for (const auto &service : node.services) {
            const int child = flatten(service, index, Role::Service);
            flat[index].services.push_back(child);
        }
        for (const auto &childNode : node.children) {
            const int child = flatten(childNode, index, Role::Child);
            flat[index].children.push_back(child);
        }
        return index;
    }

    void resetState(int index) {
        state[index] = NodeState{};
    }
    // Aborts a running subtree because a higher-priority sibling took over: like resetSubtree, but
    // a Cooldown decorator keeps counting (the lock belongs to the AI, not to the branch).
    void abortSubtree(int index) {
        std::vector<std::pair<int, float>> cooldowns;
        collectCooldowns(index, cooldowns);
        resetSubtree(index);
        for (const auto &[node, remaining] : cooldowns)
            state[node].cooldownRemaining = remaining;
    }
    void collectCooldowns(int index, std::vector<std::pair<int, float>> &out) {
        for (const int decorator : flat[index].decorators)
            if (flat[decorator].node->type == NodeType::Cooldown)
                out.emplace_back(decorator, state[decorator].cooldownRemaining);
        for (const int child : flat[index].children)
            collectCooldowns(child, out);
    }
    void resetSubtree(int index) {
        resetState(index);
        for (const int decorator : flat[index].decorators)
            resetState(decorator);
        for (const int service : flat[index].services)
            resetState(service);
        for (const int child : flat[index].children)
            resetSubtree(child);
    }

    // --- Decorator condition evaluation ---------------------------------------------------------

    bool evaluateCondition(int index, float delta) {
        const auto *node = flat[index].node;
        auto &st = state[index];
        switch (node->type) {
        case NodeType::BlackboardCondition: {
            const auto current = blackboard.get(node->key);
            if (!current || !node->value)
                return false;
            return valueMatches(*current, *node->value, node->comparison);
        }
        case NodeType::Cooldown: {
            if (st.cooldownRemaining > 0) {
                st.cooldownRemaining -= delta;
                if (st.cooldownRemaining > 0)
                    return false;
            }
            st.cooldownRemaining = node->numberA;
            return true;
        }
        case NodeType::IsAtLocation: {
            if (!context.position || !blackboard.has(node->key))
                return false;
            const auto location = blackboard.getVector(node->key);
            return distance(context.position(), location) <= node->numberA;
        }
        default:
            return true;
        }
    }

    void tickServices(int index, float delta) {
        for (const int service : flat[index].services)
            tickService(service, delta);
    }

    void tickService(int index, float delta) {
        const auto *node = flat[index].node;
        auto &st = state[index];
        st.timer += delta;
        const float interval = node->numberA > 0 ? node->numberA : 0.2f;
        if (st.timer < interval)
            return;
        st.timer = 0;
        if (node->type == NodeType::UpdateTarget) {
            if (context.acquireTarget) {
                const auto target = context.acquireTarget();
                if (!node->key.empty())
                    blackboard.setEntity(node->key, target.found ? target.entity : 0);
                if (!node->sourceKey.empty())
                    blackboard.setVector(node->sourceKey, target.location);
                if (!node->resultKey.empty())
                    blackboard.setBool(node->resultKey, target.found);
            }
        } else if (node->type == NodeType::DefaultFocus) {
            if (context.look && context.position && blackboard.has(node->key)) {
                const auto target = blackboard.getVector(node->key);
                const auto direction =
                    normalized({target.x - context.position().x, target.y - context.position().y,
                                target.z - context.position().z});
                if (direction.x != 0 || direction.y != 0 || direction.z != 0)
                    context.look(direction);
            }
        }
    }

    // --- Task / composite execution -------------------------------------------------------------

    TaskStatus executeNode(int index, float delta) {
        const auto *node = flat[index].node;
        auto &st = state[index];
        switch (node->type) {
        case NodeType::Selector:
        case NodeType::Sequence:
        case NodeType::SimpleParallel:
            return executeComposite(index, delta);
        case NodeType::MoveTo:
            return executeMoveTo(index, delta);
        case NodeType::Wait:
            return executeWait(st, delta, node->numberA);
        case NodeType::WaitBlackboardTime:
            return executeWait(st, delta, blackboard.getFloat(node->key, 0));
        case NodeType::RotateToFace:
            return executeRotateToFace(node);
        case NodeType::SetBlackboardValue:
            return executeSetValue(node);
        case NodeType::RunGraph:
            return executeRunGraph(node);
        case NodeType::PlayAnimation:
            return executePlayAnimation(node);
        case NodeType::FireWeapon:
            return executeFireWeapon();
        case NodeType::FindRandomLocation:
            return executeFindRandom(node);
        case NodeType::FindCoverLocation:
            return executeFindCover(node);
        case NodeType::FindStrafeLocation:
            return executeFindStrafe(index);
        case NodeType::ReloadWeapon:
            return context.reload ? context.reload() : TaskStatus::Failure;
        case NodeType::FinishWithResult:
            return node->result == TaskResult::Success ? TaskStatus::Success : TaskStatus::Failure;
        default:
            return TaskStatus::Failure;
        }
    }

    TaskStatus executeComposite(int index, float delta) {
        const auto *node = flat[index].node;
        auto &st = state[index];
        if (node->type == NodeType::SimpleParallel) {
            if (flat[index].children.empty())
                return TaskStatus::Failure;
            const auto mainStatus = tick(flat[index].children[0], delta);
            for (std::size_t i = 1; i < flat[index].children.size(); ++i)
                (void)tick(flat[index].children[i], delta);
            if (node->finishMode == FinishMode::Immediate)
                return mainStatus;
            if (mainStatus == TaskStatus::Failure)
                return TaskStatus::Failure;
            if (mainStatus == TaskStatus::Running)
                return TaskStatus::Running;
            for (std::size_t i = 1; i < flat[index].children.size(); ++i)
                if (state[flat[index].children[i]].status == TaskStatus::Running)
                    return TaskStatus::Running;
            return TaskStatus::Success;
        }

        const int previous = st.activeChild;
        const auto abortPrevious = [&](int taken) {
            // A higher-priority child took over from a running one: clean the old branch.
            if (previous >= 0 && previous != taken &&
                static_cast<std::size_t>(previous) < flat[index].children.size())
                abortSubtree(flat[index].children[static_cast<std::size_t>(previous)]);
        };
        if (node->type == NodeType::Selector) {
            for (std::size_t i = 0; i < flat[index].children.size(); ++i) {
                const auto result = tick(flat[index].children[i], delta);
                if (result != TaskStatus::Failure) {
                    abortPrevious(static_cast<int>(i));
                    st.activeChild = result == TaskStatus::Running ? static_cast<int>(i) : -1;
                    return result;
                }
            }
            abortPrevious(-1);
            st.activeChild = -1;
            return TaskStatus::Failure;
        }
        // Sequence. With memory it resumes at the child that was running; without it every tick
        // re-checks from the first child (so a failing early child interrupts the later ones).
        std::size_t first = 0;
        if (node->memory && previous >= 0 &&
            static_cast<std::size_t>(previous) < flat[index].children.size())
            first = static_cast<std::size_t>(previous);
        for (std::size_t i = first; i < flat[index].children.size(); ++i) {
            const auto result = tick(flat[index].children[i], delta);
            if (result != TaskStatus::Success) {
                st.activeChild =
                    node->memory && result != TaskStatus::Running ? -1 : static_cast<int>(i);
                return result;
            }
        }
        st.activeChild = -1;
        return TaskStatus::Success;
    }

    TaskStatus executeMoveTo(int index, float delta) {
        auto &st = state[index];
        const auto *node = flat[index].node;
        if (!context.position || !blackboard.has(node->key))
            return TaskStatus::Failure;
        const auto position = context.position();
        const auto destination = blackboard.getVector(node->key);
        const float acceptance = node->numberA > 0 ? node->numberA : 0.15f;
        if (distance(position, destination) <= acceptance) {
            st.path.clear();
            st.progressTimer = 0;
            return TaskStatus::Success;
        }
        // Stuck detection (ADR 0067): a mover that gains less than a third of a metre in 1.5 s is
        // blocked; the task fails so the tree can choose another action.
        if (st.progressTimer == 0)
            st.progressPosition = position;
        st.progressTimer += delta;
        if (st.progressTimer >= 1.5f) {
            const bool progressed = distance(position, st.progressPosition) >= .33f;
            st.progressTimer = 0;
            if (!progressed) {
                st.path.clear();
                return TaskStatus::Failure;
            }
        }
        core::Vec3 target = destination;
        if (context.findPath) {
            // A cached path is replaced when the destination moved (a chased target), when it has
            // been walked to its end without arriving, or when it never existed.
            const float repath = node->numberB > 0 ? node->numberB : .75f;
            if (!st.path.empty() &&
                (distance(st.pathGoal, destination) > repath || st.nextPoint >= st.path.size()))
                st.path.clear();
            if (st.path.empty()) {
                const auto route = context.findPath(position, destination);
                if (!route || route->size() < 2)
                    return TaskStatus::Failure; // unreachable: let the tree pick something else
                st.path = *route;
                st.nextPoint = 1;
                st.pathGoal = destination;
            }
            while (st.nextPoint < st.path.size() &&
                   distance(position, st.path[st.nextPoint]) < 0.3f)
                ++st.nextPoint;
            target = st.nextPoint < st.path.size() ? st.path[st.nextPoint] : destination;
        }
        if (context.move) {
            const auto direction =
                normalized({target.x - position.x, target.y - position.y, target.z - position.z});
            if (direction.x != 0 || direction.y != 0 || direction.z != 0)
                context.move(direction);
        }
        return TaskStatus::Running;
    }

    TaskStatus executeFindRandom(const BehaviorTreeNode *node) {
        if (!context.randomLocation)
            return TaskStatus::Failure;
        const auto point = context.randomLocation(node->numberA, node->numberB);
        if (!point || !blackboard.setVector(node->key, *point))
            return TaskStatus::Failure;
        return TaskStatus::Success;
    }

    TaskStatus executeFindCover(const BehaviorTreeNode *node) {
        if (!context.coverLocation || !blackboard.has(node->sourceKey))
            return TaskStatus::Failure;
        const auto point =
            context.coverLocation(blackboard.getVector(node->sourceKey), node->numberA);
        if (!point || !blackboard.setVector(node->key, *point))
            return TaskStatus::Failure;
        return TaskStatus::Success;
    }

    // Picks a point beside the target (alternating sides) and, when a keep distance is set, nudged
    // toward or away from it so the agent settles at that range.
    TaskStatus executeFindStrafe(int index) {
        const auto *node = flat[index].node;
        auto &st = state[index];
        if (!context.position || !blackboard.has(node->key))
            return TaskStatus::Failure;
        const auto position = context.position();
        const auto target = blackboard.getVector(node->key);
        core::Vec3 toTarget{target.x - position.x, 0, target.z - position.z};
        const float range = std::sqrt(toTarget.x * toTarget.x + toTarget.z * toTarget.z);
        if (range < 1e-3f)
            return TaskStatus::Failure;
        const core::Vec3 forward{toTarget.x / range, 0, toTarget.z / range};
        const core::Vec3 side{-forward.z, 0, forward.x};
        float desired = node->numberB;
        if (!node->sourceKey.empty() && blackboard.has(node->sourceKey))
            desired = blackboard.getFloat(node->sourceKey, desired);
        const float step = node->numberA;
        // The keep distance is a preferred range: the agent only corrects when it is more than 30%
        // off, so it does not ping-pong on the edge of the ring (or walk behind cover to keep it).
        float radial = 0;
        if (desired > 0) {
            const float error = range - desired;
            const float band = desired * .3f;
            if (std::abs(error) > band)
                radial = std::clamp(error - (error > 0 ? band : -band), -step, step);
        }
        for (int attempt = 0; attempt < 2; ++attempt) {
            const float sign = attempt == 0 ? st.strafeSide : -st.strafeSide;
            core::Vec3 point{position.x + side.x * sign * step + forward.x * radial, position.y,
                             position.z + side.z * sign * step + forward.z * radial};
            if (context.navigablePoint) {
                const auto walkable = context.navigablePoint(point);
                if (!walkable)
                    continue;
                point = *walkable;
            }
            // Never sidestep out of the target's view (behind a pane, a crate): the agent would
            // lose it and walk back, then strafe away again.
            if (context.lineOfSight && !context.lineOfSight(point, target))
                continue;
            st.strafeSide = -sign; // the next strafe goes the other way
            if (!blackboard.setVector(node->resultKey, point))
                return TaskStatus::Failure;
            return TaskStatus::Success;
        }
        st.strafeSide = -st.strafeSide;
        return TaskStatus::Failure;
    }

    TaskStatus executeWait(NodeState &st, float delta, float duration) {
        if (duration <= 0)
            return TaskStatus::Success;
        st.timer += delta;
        if (st.timer >= duration) {
            st.timer = 0;
            return TaskStatus::Success;
        }
        return TaskStatus::Running;
    }

    TaskStatus executeRotateToFace(const BehaviorTreeNode *node) {
        if (!context.position || !context.look || !blackboard.has(node->key))
            return TaskStatus::Failure;
        const auto target = blackboard.getVector(node->key);
        const auto position = context.position();
        const auto direction =
            normalized({target.x - position.x, target.y - position.y, target.z - position.z});
        if (direction.x != 0 || direction.y != 0 || direction.z != 0)
            context.look(direction);
        return TaskStatus::Success;
    }

    TaskStatus executeSetValue(const BehaviorTreeNode *node) {
        if (!node->sourceKey.empty()) {
            const auto source = blackboard.get(node->sourceKey);
            if (!source || !blackboard.set(node->key, *source))
                return TaskStatus::Failure;
            return TaskStatus::Success;
        }
        if (!node->value || !blackboard.set(node->key, *node->value))
            return TaskStatus::Failure;
        return TaskStatus::Success;
    }

    TaskStatus executeRunGraph(const BehaviorTreeNode *node) {
        if (!context.runGraph)
            return TaskStatus::Failure;
        return context.runGraph(node->asset) ? TaskStatus::Success : TaskStatus::Failure;
    }
    TaskStatus executePlayAnimation(const BehaviorTreeNode *node) {
        if (!context.playAnimation)
            return TaskStatus::Failure;
        return context.playAnimation(node->asset) ? TaskStatus::Success : TaskStatus::Failure;
    }
    TaskStatus executeFireWeapon() {
        if (!context.fire)
            return TaskStatus::Failure;
        context.fire();
        return TaskStatus::Running;
    }

    // --- Tick -----------------------------------------------------------------------------------

    TaskStatus tick(int index, float delta) {
        auto &st = state[index];
        const auto *node = flat[index].node;
        tickServices(index, delta);

        // Condition decorators gate this node.
        for (const int decorator : flat[index].decorators) {
            if (!isConditionDecorator(flat[decorator].node->type))
                continue;
            const bool met = evaluateCondition(decorator, delta);
            if (met)
                continue;
            if (st.status == TaskStatus::Running &&
                (abortsSelf(flat[decorator].node->abort) || node->memory))
                resetSubtree(index);
            st.status = TaskStatus::Failure;
            return TaskStatus::Failure;
        }

        TaskStatus result = executeNode(index, delta);

        // Modifier decorators.
        for (const int decorator : flat[index].decorators) {
            const auto type = flat[decorator].node->type;
            if (type == NodeType::ForceSuccess) {
                if (result == TaskStatus::Failure)
                    result = TaskStatus::Success;
            } else if (type == NodeType::Inverter) {
                result = invert(result);
            } else if (type == NodeType::TimeLimit) {
                const float limit = flat[decorator].node->numberA;
                if (result == TaskStatus::Running) {
                    state[decorator].timer += delta;
                    if (state[decorator].timer >= limit) {
                        resetSubtree(index);
                        result = TaskStatus::Failure;
                    }
                } else {
                    state[decorator].timer = 0;
                }
            } else if (type == NodeType::Loop) {
                auto &loop = state[decorator];
                if (!loop.loopStarted) {
                    loop.loopStarted = true;
                    loop.loopRemaining = flat[decorator].node->integerA;
                }
                if (result == TaskStatus::Success) {
                    if (loop.loopRemaining == -1) {
                        resetSubtree(index);
                        result = TaskStatus::Running;
                    } else if (loop.loopRemaining > 0) {
                        --loop.loopRemaining;
                        if (loop.loopRemaining > 0) {
                            resetSubtree(index);
                            result = TaskStatus::Running;
                        }
                    }
                }
            }
        }

        st.status = result;
        return result;
    }

    void rebuildActivePath(int index, std::vector<std::string> &path) {
        path.push_back(flat[index].node->name.empty() ? nodeTypeName(flat[index].node->type)
                                                      : flat[index].node->name);
        const auto &st = state[index];
        if (st.activeChild >= 0 &&
            static_cast<std::size_t>(st.activeChild) < flat[index].children.size())
            rebuildActivePath(flat[index].children[st.activeChild], path);
    }

    TaskStatus tickTree(float delta) {
        if (!std::isfinite(delta) || delta < 0 || delta > 1.0f)
            throw std::invalid_argument("behavior tree tick requires finite delta in [0, 1]");
        debug.activePath.clear();
        const auto status = tick(0, delta);
        if (status == TaskStatus::Running)
            rebuildActivePath(0, debug.activePath);
        return status;
    }

    void resetTree() {
        resetSubtree(0);
        debug.activePath.clear();
    }
};

BehaviorTreeRunner::BehaviorTreeRunner(BehaviorTreeAsset asset, Blackboard &blackboard,
                                       BehaviorTreeContext context, std::string assetPath)
    : impl(std::make_unique<Impl>(std::move(asset), blackboard, std::move(context),
                                  std::move(assetPath))) {}
BehaviorTreeRunner::~BehaviorTreeRunner() = default;
TaskStatus BehaviorTreeRunner::tick(float deltaSeconds) {
    return impl->tickTree(deltaSeconds);
}
void BehaviorTreeRunner::reset() {
    impl->resetTree();
}
const BehaviorTreeDebugState &BehaviorTreeRunner::debug() const noexcept {
    return impl->debug;
}
const BehaviorTreeAsset &BehaviorTreeRunner::asset() const noexcept {
    return impl->definition;
}

} // namespace fps::ai
