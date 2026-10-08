#include "engine/renderer/frame-graph.hpp"

#include <stdexcept>

namespace fps::renderer {

std::string_view resourceStateName(ResourceState state) noexcept {
    switch (state) {
    case ResourceState::Undefined:
        return "undefined";
    case ResourceState::ColorAttachment:
        return "color-attachment";
    case ResourceState::DepthAttachment:
        return "depth-attachment";
    case ResourceState::DepthRead:
        return "depth-read";
    case ResourceState::ShaderRead:
        return "shader-read";
    case ResourceState::TransferSource:
        return "transfer-source";
    case ResourceState::TransferDestination:
        return "transfer-destination";
    case ResourceState::Present:
        return "present";
    }
    return "unknown";
}

FrameResourceHandle FrameGraph::createResource(FrameResourceDesc desc) {
    if (desc.name.empty())
        throw std::invalid_argument("frame graph resource requires a name");
    if (!desc.imported && desc.initialState != ResourceState::Undefined)
        throw std::invalid_argument("frame graph transient resource '" + desc.name +
                                    "' cannot declare an initial state");
    resources.push_back(std::move(desc));
    return {static_cast<std::uint32_t>(resources.size() - 1)};
}

std::uint32_t FrameGraph::addPass(std::string name, std::vector<FramePassUsage> usages,
                                  Execute execute, bool sideEffect) {
    if (name.empty())
        throw std::invalid_argument("frame graph pass requires a name");
    if (!execute)
        throw std::invalid_argument("frame graph pass '" + name + "' requires an execute callback");
    passes.push_back({std::move(name), std::move(usages), std::move(execute), sideEffect});
    return static_cast<std::uint32_t>(passes.size() - 1);
}

std::string_view FrameGraph::passName(std::uint32_t pass) const {
    return passes.at(pass).name;
}

std::string_view FrameGraph::resourceName(FrameResourceHandle resource) const {
    return resources.at(resource.index).name;
}

CompiledFrameGraph FrameGraph::compile() const {
    const auto passCount = passes.size();
    const auto resourceCount = resources.size();
    // Validate usages and build backward dependencies. A pass may only depend on passes declared
    // before it (declaration order defines the producer), so the dependency graph is acyclic by
    // construction and declaration order is a valid, stable topological order.
    std::vector<std::vector<std::uint32_t>> dependencies(passCount);
    std::vector<std::int64_t> lastWriter(resourceCount, -1);
    std::vector<std::vector<std::uint32_t>> readersSinceWrite(resourceCount);
    for (std::uint32_t pass = 0; pass < passCount; ++pass) {
        const auto &declared = passes[pass];
        for (std::size_t i = 0; i < declared.usages.size(); ++i) {
            const auto &usage = declared.usages[i];
            if (!usage.resource.valid() || usage.resource.index >= resourceCount)
                throw std::invalid_argument("frame graph pass '" + declared.name +
                                            "' references an unknown resource");
            if (usage.state == ResourceState::Undefined)
                throw std::invalid_argument(
                    "frame graph pass '" + declared.name + "' uses resource '" +
                    resources[usage.resource.index].name + "' without a state");
            for (std::size_t j = 0; j < i; ++j) {
                if (declared.usages[j].resource == usage.resource)
                    throw std::invalid_argument(
                        "frame graph pass '" + declared.name + "' lists resource '" +
                        resources[usage.resource.index].name + "' more than once");
            }
        }
        for (const auto &usage : declared.usages) {
            const auto r = usage.resource.index;
            const auto &resource = resources[r];
            auto &deps = dependencies[pass];
            if (!usage.writes) {
                if (lastWriter[r] < 0 && !resource.imported)
                    throw std::invalid_argument("frame graph pass '" + declared.name +
                                                "' reads transient resource '" + resource.name +
                                                "' before any pass writes it");
                if (lastWriter[r] >= 0)
                    deps.push_back(static_cast<std::uint32_t>(lastWriter[r]));
                readersSinceWrite[r].push_back(pass);
                continue;
            }
            // Write-after-write and write-after-read keep their declared order.
            if (lastWriter[r] >= 0)
                deps.push_back(static_cast<std::uint32_t>(lastWriter[r]));
            for (const auto reader : readersSinceWrite[r])
                if (reader != pass)
                    deps.push_back(reader);
            readersSinceWrite[r].clear();
            lastWriter[r] = pass;
        }
    }

    // Liveness: side-effect passes and the final writer of each imported resource are roots
    // (their output leaves the frame); everything they transitively depend on stays live.
    std::vector<bool> live(passCount, false);
    std::vector<std::uint32_t> stack;
    for (std::uint32_t pass = 0; pass < passCount; ++pass)
        if (passes[pass].sideEffect)
            stack.push_back(pass);
    for (std::size_t r = 0; r < resourceCount; ++r)
        if (resources[r].imported && lastWriter[r] >= 0)
            stack.push_back(static_cast<std::uint32_t>(lastWriter[r]));
    while (!stack.empty()) {
        const auto pass = stack.back();
        stack.pop_back();
        if (live[pass])
            continue;
        live[pass] = true;
        for (const auto dependency : dependencies[pass])
            if (!live[dependency])
                stack.push_back(dependency);
    }

    CompiledFrameGraph compiled;
    compiled.lifetimes.resize(resourceCount);
    std::vector<ResourceState> current(resourceCount);
    std::vector<bool> lastUseWrote(resourceCount, false);
    for (std::size_t r = 0; r < resourceCount; ++r)
        current[r] = resources[r].imported ? resources[r].initialState : ResourceState::Undefined;
    for (std::uint32_t pass = 0; pass < passCount; ++pass) {
        if (!live[pass]) {
            compiled.culled.push_back(pass);
            continue;
        }
        CompiledFramePass entry{pass, {}};
        const auto position = static_cast<std::int32_t>(compiled.order.size());
        for (const auto &usage : passes[pass].usages) {
            const auto r = usage.resource.index;
            // A state change needs a layout/access transition; staying in the same state after a
            // write by an earlier pass still needs an execution+memory dependency, reported as a
            // same-state transition the backend maps to a barrier (or a subpass dependency).
            if (current[r] != usage.state || lastUseWrote[r])
                entry.before.push_back({usage.resource, current[r], usage.state});
            current[r] = usage.state;
            lastUseWrote[r] = usage.writes;
            auto &lifetime = compiled.lifetimes[r];
            if (lifetime.first < 0)
                lifetime.first = position;
            lifetime.last = position;
        }
        compiled.order.push_back(std::move(entry));
    }
    for (std::size_t r = 0; r < resourceCount; ++r) {
        const auto &resource = resources[r];
        if (resource.imported && resource.finalState != ResourceState::Undefined &&
            current[r] != resource.finalState)
            compiled.finalTransitions.push_back(
                {{static_cast<std::uint32_t>(r)}, current[r], resource.finalState});
    }
    return compiled;
}

CompiledFrameGraph FrameGraph::execute() const {
    auto compiled = compile();
    for (const auto &entry : compiled.order)
        passes[entry.pass].execute(entry);
    return compiled;
}

} // namespace fps::renderer
