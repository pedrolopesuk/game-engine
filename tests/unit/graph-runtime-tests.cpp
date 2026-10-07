#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "gameplay/graph-runtime.hpp"

#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}
} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_graph_runtime_tests <assets-root>");
        (void)argv;
        const auto root =
            std::filesystem::temp_directory_path() /
            ("fps-graph-runtime-" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(root / "gameobjects");
        struct Cleanup {
            std::filesystem::path path;
            ~Cleanup() {
                std::error_code ignored;
                std::filesystem::remove_all(path, ignored);
            }
        } cleanup{root};
        using namespace fps;
        resources::ResourceManager manager(root);
        scene::GameObjectBlueprint blueprint{
            "Scripted Target", {scene::ScriptComponent{"gameobjects/target.fpsgraph"}}};
        scene::saveGameObjectBlueprint(root / "gameobjects/target.fpsobj", blueprint);
        script::Graph graph;
        graph.nodes = {
            {1, script::Op::Event, "OnHit", {{"then", script::Type::Execution, true}}, false},
            {2,
             script::Op::Log,
             "damage-received",
             {{"in", script::Type::Execution, false}},
             false},
            {3, script::Op::Event, "OnBegin", {{"then", script::Type::Execution, true}}, false},
            {4, script::Op::Log, "began", {{"in", script::Type::Execution, false}}, false},
            {5, script::Op::Event, "OnTick", {{"then", script::Type::Execution, true}}, false},
            {6, script::Op::Log, "ticked", {{"in", script::Type::Execution, false}}, false}};
        graph.links = {{1, "then", 2, "in"}, {3, "then", 4, "in"}, {5, "then", 6, "in"}};
        script::save(root / "gameobjects/target.fpsgraph", graph);
        auto entity = scene::Entity{};
        entity.id = 42;
        entity.gameObject = scene::GameObjectInstance{"gameobjects/target.fpsobj", {}};
        gameplay::GameplayGraphRuntime runtime;
        runtime.start(manager, {entity});
        require(runtime.diagnostics().empty() && runtime.logs().size() == 1 &&
                    runtime.logs().front().find("began") != std::string::npos,
                "valid component graph must compile and fire OnBegin at runtime start");
        runtime.advance(1.0 / 60.0);
        require(runtime.logs().size() == 2 &&
                    runtime.logs().back().find("ticked") != std::string::npos,
                "OnTick must execute at the bounded fixed-step cadence");
        runtime.hit(42, 25);
        require(runtime.logs().size() == 3 &&
                    runtime.logs().back().find("damage-received") != std::string::npos,
                "OnHit must dispatch to the ScriptComponent on that entity");
        runtime.hit(7, 25);
        require(runtime.logs().size() == 3, "hits on other entities must not dispatch this script");

        scene::GameObjectBlueprint missing{
            "Missing Graph", {scene::ScriptComponent{"gameobjects/missing.fpsgraph"}}};
        scene::saveGameObjectBlueprint(root / "gameobjects/missing.fpsobj", missing);
        entity.id = 43;
        entity.gameObject = scene::GameObjectInstance{"gameobjects/missing.fpsobj", {}};
        runtime.start(manager, {entity});
        require(!runtime.diagnostics().empty() &&
                    runtime.diagnostics().front().find("missing.fpsgraph") != std::string::npos,
                "missing component graph must surface an actionable runtime diagnostic");

        script::Graph invalidGraph;
        invalidGraph.nodes = {{9, script::Op::Call, "unbound-native", {}, false}};
        script::save(root / "gameobjects/invalid.fpsgraph", invalidGraph);
        scene::GameObjectBlueprint invalid{
            "Invalid Graph", {scene::ScriptComponent{"gameobjects/invalid.fpsgraph"}}};
        scene::saveGameObjectBlueprint(root / "gameobjects/invalid.fpsobj", invalid);
        entity.id = 44;
        entity.gameObject = scene::GameObjectInstance{"gameobjects/invalid.fpsobj", {}};
        runtime.start(manager, {entity});
        require(!runtime.diagnostics().empty() &&
                    runtime.diagnostics().front().find("node=9") != std::string::npos,
                "non-compiling graph must surface its compiler node diagnostic");

        const auto graphResource =
            manager.loadGraph(resources::ResourceKind::VisualScript, "gameobjects/target.fpsgraph");
        require(graphResource &&
                    graphResource.info.id.value == "script://gameobjects/target.fpsgraph",
                "visual script graph must have ResourceManager identity and cached source data");
        const auto wrongKind = manager.loadGraph(resources::ResourceKind::AnimationGraph,
                                                 "gameobjects/target.fpsgraph");
        require(!wrongKind, "graph resource kind must reject an extension mismatch");
        std::cout << "graph runtime checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "graph runtime failure: " << error.what() << '\n';
        return 1;
    }
}
