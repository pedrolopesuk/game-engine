#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace fps::renderer {

// Engine-level resource states. The Vulkan backend maps each state to an image layout, access mask
// and pipeline stage; no graphics-API types appear here so the graph compiles and tests headless.
enum class ResourceState : std::uint8_t {
    Undefined,
    ColorAttachment,
    DepthAttachment,
    DepthRead,
    ShaderRead,
    TransferSource,
    TransferDestination,
    Present,
};

std::string_view resourceStateName(ResourceState state) noexcept;

struct FrameResourceHandle {
    std::uint32_t index = UINT32_MAX;
    [[nodiscard]] bool valid() const noexcept {
        return index != UINT32_MAX;
    }
    friend bool operator==(FrameResourceHandle, FrameResourceHandle) = default;
};

struct FrameResourceDesc {
    std::string name;
    // Imported resources (swapchain image, persistent textures) live outside the frame; their
    // initial and final states are supplied by the owner. Transient resources start Undefined.
    bool imported = false;
    ResourceState initialState = ResourceState::Undefined;
    // Required state after the frame for imported resources; ignored for transients.
    ResourceState finalState = ResourceState::Undefined;
};

struct FramePassUsage {
    FrameResourceHandle resource;
    ResourceState state = ResourceState::Undefined;
    bool writes = false;
};

struct FrameTransition {
    FrameResourceHandle resource;
    ResourceState from = ResourceState::Undefined;
    ResourceState to = ResourceState::Undefined;
};

struct CompiledFramePass {
    std::uint32_t pass = 0;
    // Transitions that must happen before this pass executes.
    std::vector<FrameTransition> before;
};

struct CompiledFrameGraph {
    std::vector<CompiledFramePass> order;
    // Passes removed because nothing they write is consumed by a later pass or an imported output.
    std::vector<std::uint32_t> culled;
    // Transitions after the last pass so imported resources reach their declared final state.
    std::vector<FrameTransition> finalTransitions;
    // First/last position in `order` that touches each resource (transient lifetime window).
    struct Lifetime {
        std::int32_t first = -1;
        std::int32_t last = -1;
    };
    std::vector<Lifetime> lifetimes;
};

// Declarative per-frame pass graph. Passes are declared in submission-agnostic order with the
// resources they read and write; compile() orders them by data dependencies (stable with respect
// to declaration order), culls passes with no consumed output, rejects read-before-write of
// transients, and derives the state transitions each pass needs. A pass only ever depends on
// earlier-declared passes, so cycles cannot be expressed. execute() runs the
// pass callbacks in compiled order. Single-threaded, rebuilt each frame; allocation is bounded
// by the number of declared passes/resources.
class FrameGraph {
  public:
    using Execute = std::function<void(const CompiledFramePass &)>;

    FrameResourceHandle createResource(FrameResourceDesc desc);
    // Returns the pass index. `sideEffect` passes (e.g. presentation, readback) are never culled.
    std::uint32_t addPass(std::string name, std::vector<FramePassUsage> usages, Execute execute,
                          bool sideEffect = false);

    // Throws std::invalid_argument with an actionable message on invalid graphs.
    [[nodiscard]] CompiledFrameGraph compile() const;
    // Compiles, then runs every surviving pass callback in order. Returns the compiled graph.
    CompiledFrameGraph execute() const;

    [[nodiscard]] std::size_t passCount() const noexcept {
        return passes.size();
    }
    [[nodiscard]] std::string_view passName(std::uint32_t pass) const;
    [[nodiscard]] std::string_view resourceName(FrameResourceHandle resource) const;

  private:
    struct Pass {
        std::string name;
        std::vector<FramePassUsage> usages;
        Execute execute;
        bool sideEffect = false;
    };
    std::vector<FrameResourceDesc> resources;
    std::vector<Pass> passes;
};

} // namespace fps::renderer
