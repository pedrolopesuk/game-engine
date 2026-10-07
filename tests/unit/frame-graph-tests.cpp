#include "engine/renderer/frame-graph.hpp"

#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace fps::renderer;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <typename Function> void rejects(Function function, const char *message) {
    try {
        function();
    } catch (const std::invalid_argument &) {
        return;
    }
    throw std::runtime_error(message);
}

FramePassUsage write(FrameResourceHandle resource, ResourceState state) {
    return {resource, state, true};
}
FramePassUsage read(FrameResourceHandle resource, ResourceState state) {
    return {resource, state, false};
}

bool hasTransition(const std::vector<FrameTransition> &transitions, FrameResourceHandle resource,
                   ResourceState from, ResourceState to) {
    for (const auto &transition : transitions)
        if (transition.resource == resource && transition.from == from && transition.to == to)
            return true;
    return false;
}

void forwardFrameOrderAndTransitions() {
    FrameGraph graph;
    const auto backbuffer = graph.createResource(
        {"backbuffer", true, ResourceState::Undefined, ResourceState::Present});
    const auto depth = graph.createResource({"depth"});
    std::vector<std::string> ran;
    // Declared out of dependency-free order on purpose: HUD and UI only touch the backbuffer.
    graph.addPass("scene",
                  {write(backbuffer, ResourceState::ColorAttachment),
                   write(depth, ResourceState::DepthAttachment)},
                  [&](const CompiledFramePass &) { ran.push_back("scene"); });
    graph.addPass("hud", {write(backbuffer, ResourceState::ColorAttachment)},
                  [&](const CompiledFramePass &) { ran.push_back("hud"); });
    graph.addPass("ui", {write(backbuffer, ResourceState::ColorAttachment)},
                  [&](const CompiledFramePass &) { ran.push_back("ui"); });
    const auto compiled = graph.execute();
    require(ran == std::vector<std::string>{"scene", "hud", "ui"},
            "passes must run in stable dependency order");
    require(compiled.culled.empty(), "passes writing the presented image must not be culled");
    require(hasTransition(compiled.order[0].before, backbuffer, ResourceState::Undefined,
                          ResourceState::ColorAttachment),
            "first color write must transition from undefined");
    require(hasTransition(compiled.order[0].before, depth, ResourceState::Undefined,
                          ResourceState::DepthAttachment),
            "transient depth must start undefined");
    require(hasTransition(compiled.order[1].before, backbuffer, ResourceState::ColorAttachment,
                          ResourceState::ColorAttachment),
            "write-after-write in the same state must still report a dependency");
    require(compiled.finalTransitions.size() == 1 &&
                hasTransition(compiled.finalTransitions, backbuffer, ResourceState::ColorAttachment,
                              ResourceState::Present),
            "imported backbuffer must end in its declared final state");
    require(compiled.lifetimes[depth.index].first == 0 && compiled.lifetimes[depth.index].last == 0,
            "transient depth lives only for the scene pass");
    require(compiled.lifetimes[backbuffer.index].first == 0 &&
                compiled.lifetimes[backbuffer.index].last == 2,
            "backbuffer lifetime spans all three passes");
}

void unusedPassesAreCulled() {
    FrameGraph graph;
    const auto backbuffer = graph.createResource(
        {"backbuffer", true, ResourceState::Undefined, ResourceState::Present});
    const auto shadow = graph.createResource({"shadow-map"});
    const auto debug = graph.createResource({"debug-target"});
    int shadowRuns = 0;
    int debugRuns = 0;
    graph.addPass("shadow", {write(shadow, ResourceState::DepthAttachment)},
                  [&](const CompiledFramePass &) { ++shadowRuns; });
    graph.addPass("debug", {write(debug, ResourceState::ColorAttachment)},
                  [&](const CompiledFramePass &) { ++debugRuns; });
    graph.addPass("lighting",
                  {read(shadow, ResourceState::ShaderRead),
                   write(backbuffer, ResourceState::ColorAttachment)},
                  [](const CompiledFramePass &) {});
    const auto compiled = graph.execute();
    require(shadowRuns == 1, "a pass whose output is consumed must run");
    require(debugRuns == 0, "a pass with no consumed output must be culled");
    require(compiled.culled.size() == 1 && compiled.culled[0] == 1,
            "culled list must name the unused pass");
    require(hasTransition(compiled.order[1].before, shadow, ResourceState::DepthAttachment,
                          ResourceState::ShaderRead),
            "reading a written depth target must transition it to shader-read");
    require(compiled.lifetimes[debug.index].first == -1,
            "a resource touched only by culled passes has no lifetime");
}

void sideEffectPassesSurvive() {
    FrameGraph graph;
    const auto capture = graph.createResource({"capture"});
    int captureRuns = 0;
    graph.addPass(
        "capture", {write(capture, ResourceState::TransferDestination)},
        [&](const CompiledFramePass &) { ++captureRuns; }, true);
    (void)graph.execute();
    require(captureRuns == 1, "side-effect passes must never be culled");
}

void readAfterReadNeedsNoTransition() {
    FrameGraph graph;
    const auto texture = graph.createResource(
        {"texture", true, ResourceState::ShaderRead, ResourceState::Undefined});
    const auto output =
        graph.createResource({"output", true, ResourceState::Undefined, ResourceState::Present});
    graph.addPass(
        "a",
        {read(texture, ResourceState::ShaderRead), write(output, ResourceState::ColorAttachment)},
        [](const CompiledFramePass &) {});
    graph.addPass(
        "b",
        {read(texture, ResourceState::ShaderRead), write(output, ResourceState::ColorAttachment)},
        [](const CompiledFramePass &) {});
    const auto compiled = graph.compile();
    for (const auto &entry : compiled.order)
        for (const auto &transition : entry.before)
            require(!(transition.resource == texture),
                    "an imported texture already in shader-read needs no transition for reads");
}

void invalidGraphsAreRejected() {
    rejects(
        [] {
            FrameGraph graph;
            const auto transient = graph.createResource({"transient"});
            const auto out = graph.createResource(
                {"out", true, ResourceState::Undefined, ResourceState::Present});
            graph.addPass("reader",
                          {read(transient, ResourceState::ShaderRead),
                           write(out, ResourceState::ColorAttachment)},
                          [](const CompiledFramePass &) {});
            (void)graph.compile();
        },
        "reading a transient before it is written must be rejected");
    rejects(
        [] {
            FrameGraph graph;
            const auto target = graph.createResource({"target"});
            graph.addPass(
                "dup",
                {write(target, ResourceState::ColorAttachment),
                 read(target, ResourceState::ShaderRead)},
                [](const CompiledFramePass &) {}, true);
            (void)graph.compile();
        },
        "listing a resource twice in one pass must be rejected");
    rejects(
        [] {
            FrameGraph graph;
            graph.addPass(
                "bad", {write(FrameResourceHandle{7}, ResourceState::ColorAttachment)},
                [](const CompiledFramePass &) {}, true);
            (void)graph.compile();
        },
        "unknown resource handles must be rejected");
    rejects(
        [] {
            FrameGraph graph;
            const auto target = graph.createResource({"target"});
            graph.addPass(
                "stateless", {write(target, ResourceState::Undefined)},
                [](const CompiledFramePass &) {}, true);
            (void)graph.compile();
        },
        "usages without a state must be rejected");
    rejects([] { FrameGraph().addPass("", {}, [](const CompiledFramePass &) {}); },
            "unnamed passes must be rejected");
    rejects([] { FrameGraph().addPass("nocallback", {}, {}); },
            "passes without a callback must be rejected");
    rejects(
        [] {
            FrameGraph graph;
            (void)graph.createResource({"t", false, ResourceState::ShaderRead});
        },
        "transients with an initial state must be rejected");
}
} // namespace

int main() {
    try {
        forwardFrameOrderAndTransitions();
        unusedPassesAreCulled();
        sideEffectPassesSurvive();
        readAfterReadNeedsNoTransition();
        invalidGraphsAreRejected();
        std::cout << "frame graph tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "frame graph test failed: " << error.what() << '\n';
        return 1;
    }
}
