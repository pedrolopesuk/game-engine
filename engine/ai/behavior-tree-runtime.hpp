#pragma once

// Deterministic Behavior Tree runtime. One runner owns per-AI instance memory for a single tree,
// a shared Blackboard and a set of host callbacks that expose the world (movement, navigation,
// perception, FPS-only tasks). Ticks advance the tree at the caller's fixed step; the active
// branch is exposed for the editor's live debugger.

#include "engine/ai/behavior-tree.hpp"
#include "engine/ai/blackboard.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace fps::ai {

enum class TaskStatus : std::uint8_t { Running = 0, Success = 1, Failure = 2 };
const char *taskStatusName(TaskStatus status) noexcept;

// Result of a perception scan used by the UpdateTarget service.
struct AcquiredTarget {
    bool found = false;
    std::uint64_t entity = 0;
    core::Vec3 location{};
};

// Host callbacks. Empty callbacks report "unsupported" for the tasks that need them. FPS and other
// modules register their behavior (fire, run a gameplay graph, play a clip) here; no library types
// cross this boundary.
struct BehaviorTreeContext {
    std::function<core::Vec3()> position;
    std::function<core::Vec3()> forward;
    std::function<void(core::Vec3)> move;
    std::function<void(core::Vec3)> look;
    std::function<std::optional<std::vector<core::Vec3>>(core::Vec3, core::Vec3)> findPath;
    std::function<AcquiredTarget()> acquireTarget;
    std::function<bool()> fire;
    std::function<bool(std::string_view)> runGraph;
    std::function<bool(std::string_view)> playAnimation;
};

struct BehaviorTreeDebugState {
    // Node names (root first) currently on the active branch; empty when the tree is idle.
    std::vector<std::string> activePath;
    // Project-relative source asset that produced this debug state; empty for unsourced test trees.
    std::string assetPath;
};

class BehaviorTreeRunner {
  public:
    BehaviorTreeRunner(BehaviorTreeAsset asset, Blackboard &blackboard, BehaviorTreeContext context,
                       std::string assetPath = {});
    ~BehaviorTreeRunner();
    BehaviorTreeRunner(const BehaviorTreeRunner &) = delete;
    BehaviorTreeRunner &operator=(const BehaviorTreeRunner &) = delete;

    // Advances the tree once. Throws std::invalid_argument for a non-finite/negative delta.
    TaskStatus tick(float deltaSeconds);
    void reset();
    const BehaviorTreeDebugState &debug() const noexcept;
    const BehaviorTreeAsset &asset() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fps::ai
