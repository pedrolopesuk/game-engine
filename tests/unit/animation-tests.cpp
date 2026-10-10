#include "engine/animation/animation-system.hpp"
#include "engine/animation/rotation-frame.hpp"

#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

std::shared_ptr<const fps::resources::Mesh> makeMesh() {
    using namespace fps;
    auto mesh = std::make_shared<resources::Mesh>();
    mesh->skeleton.push_back({"root", -1});
    mesh->vertices = {{{0, 0, 0}, {0, 0, 1}, {0, 0}},
                      {{1, 0, 0}, {0, 0, 1}, {1, 0}},
                      {{0, 1, 0}, {0, 0, 1}, {0, 1}}};
    mesh->indices = {0, 1, 2};
    mesh->skin.resize(3);
    for (auto &influence : mesh->skin) {
        influence.joints = {0, 0, 0, 0};
        influence.weights = {1, 0, 0, 0};
    }
    resources::AnimationClip linear;
    linear.name = "move";
    linear.duration = 1;
    resources::AnimationChannel translation;
    translation.joint = 0;
    translation.path = resources::AnimationPath::Translation;
    translation.keys = {{0, {0, 0, 0, 0}}, {1, {0, 2, 0, 0}}};
    linear.channels.push_back(translation);
    resources::AnimationChannel rotation;
    rotation.joint = 0;
    rotation.path = resources::AnimationPath::Rotation;
    rotation.keys = {{0, {0, 0, 0, 1}}, {1, {0, 0, .70710678f, .70710678f}}};
    linear.channels.push_back(rotation);
    mesh->animations.push_back(linear);
    auto step = linear;
    step.name = "step";
    step.channels[0].interpolation = resources::AnimationInterpolation::Step;
    mesh->animations.push_back(step);
    return mesh;
}
} // namespace

int main() {
    try {
        using namespace fps;
        const auto composed =
            animation::rotationY(.31f) * animation::rotationX(-.22f) * animation::rotationZ(.13f);
        const auto restored =
            animation::rotationFromQuaternion(animation::quaternionFromRotation(composed));
        const core::Vec3 sample{.3f, -.8f, .5f};
        const auto expected = composed.apply(sample);
        const auto actual = restored.apply(sample);
        require(std::abs(expected.x - actual.x) < 1e-5f &&
                    std::abs(expected.y - actual.y) < 1e-5f &&
                    std::abs(expected.z - actual.z) < 1e-5f,
                "rotation-frame quaternion conversion must preserve composed orientation");
        const auto aligned = animation::alignFrames({1, 0, 0}, {0, 1, 0}, {0, 0, -1}, {0, 1, 0});
        const auto mappedAxis = aligned.apply({1, 0, 0});
        require(std::abs(mappedAxis.x) < 1e-5f && std::abs(mappedAxis.y) < 1e-5f &&
                    std::abs(mappedAxis.z + 1) < 1e-5f,
                "frame alignment must map its primary axis exactly");
        const auto reversed = animation::rotationFromTo({1, 0, 0}, {-1, 0, 0}).apply({1, 0, 0});
        require(std::abs(reversed.x + 1) < 1e-5f && std::abs(reversed.y) < 1e-5f &&
                    std::abs(reversed.z) < 1e-5f,
                "direction alignment must handle the anti-parallel case");
        const auto quarterTurn = animation::rotationFromTo({1, 0, 0}, {0, 1, 0}).apply({1, 0, 0});
        require(std::abs(quarterTurn.x) < 1e-5f && std::abs(quarterTurn.y - 1) < 1e-5f &&
                    std::abs(quarterTurn.z) < 1e-5f,
                "direction alignment must rotate around the complete cross-product axis");

        const auto mesh = makeMesh();
        const auto halfway = animation::deformMesh(*mesh, mesh->animations[0], .5f);
        require(std::abs(halfway[0].position.y - 1) < .001f,
                "LINEAR translation must interpolate at explicit time");
        require(std::abs(halfway[1].position.x - .7071f) < .02f &&
                    std::abs(halfway[1].position.y - 1.7071f) < .02f,
                "rotation channels must use quaternion interpolation");
        const auto stepped = animation::deformMesh(*mesh, mesh->animations[1], .5f);
        require(std::abs(stepped[0].position.y) < .001f,
                "STEP interpolation must preserve the preceding key");

        animation::AnimationSystem system;
        system.play(10, mesh, {"move", 1, true});
        system.play(11, mesh, {"move", 2, false});
        system.advance(.25);
        require(std::abs(system.state(10)->time - .25f) < .001f &&
                    std::abs(system.state(11)->time - .5f) < .001f,
                "stable scene entities must advance independently at their configured speed");
        system.pause(10, true);
        system.advance(.5);
        require(std::abs(system.state(10)->time - .25f) < .001f &&
                    std::abs(system.state(11)->time - 1.f) < .001f,
                "pause and non-looping clip completion must be deterministic");
        system.play(12, mesh, {"move", 1, true});
        system.advance(.75);
        require(std::abs(system.state(12)->time - .75f) < .001f,
                "new playback must not inherit another entity's clock");
        system.advance(.5);
        require(std::abs(system.state(12)->time - .25f) < .001f,
                "looping playback must wrap by clip duration");
        require(system.stop(12) && system.state(12)->stopped &&
                    std::abs(system.state(12)->time) < .001f,
                "Stop must return playback to its initial pose");

        animation::AnimationGraph graph;
        graph.entryState = "idle";
        graph.parameters.push_back({"speed", animation::ParameterKind::Float, 0, false});
        graph.parameters.push_back({"moving", animation::ParameterKind::Boolean, 0, false});
        graph.nodes = {{"idle-clip", animation::GraphNodeKind::Clip, "step"},
                       {"move-clip", animation::GraphNodeKind::Clip, "move", true},
                       {"locomotion",
                        animation::GraphNodeKind::Blend1D,
                        {},
                        false,
                        "speed",
                        {{0, "idle-clip"}, {1, "move-clip"}}}};
        graph.states = {{"idle", "locomotion"}, {"moving", "move-clip"}};
        graph.transitions = {
            {"idle", "moving", .5f, {"moving", animation::ConditionOperator::Equal, 0, true}}};
        graph.notifies = {{"move", "step", .1f}};
        const auto errors = animation::validateGraph(graph, *mesh);
        require(errors.empty(), "valid clip/blend/state graph must pass validation");
        animation::GraphPlayer player(mesh, graph, {}, {true, 0});
        player.setFloat("speed", .5f);
        auto blended = player.advance(.25f);
        require(std::abs(blended.pose[0].translation.y - .25f) < .001f,
                "1D blend must deterministically mix sampled local joint poses");
        require(animation::deformPose(*mesh, blended.pose).size() == mesh->vertices.size(),
                "graph poses must feed the existing CPU deformation path");
        animation::AnimationSystem graphSystem;
        graphSystem.playGraph(99, mesh, graph);
        require(graphSystem.graphState(99) == std::optional<std::string>("idle") &&
                    graphSystem.setGraphBool(99, "moving", true),
                "AnimationSystem must own graph state and accept typed parameter updates");
        graphSystem.advance(.5);
        require(graphSystem.graphState(99) == std::optional<std::string>("moving") &&
                    graphSystem.deform(99).size() == mesh->vertices.size(),
                "graph-driven AnimationSystem playback must transition and deform its entity");
        auto maskedGraph = graph;
        maskedGraph.nodes.push_back({"masked",
                                     animation::GraphNodeKind::Layer,
                                     {},
                                     false,
                                     {},
                                     {},
                                     "idle-clip",
                                     "move-clip",
                                     animation::LayerMode::Masked,
                                     .5f,
                                     {0}});
        maskedGraph.states[0].node = "masked";
        animation::GraphPlayer maskedPlayer(mesh, maskedGraph);
        const auto maskedPose = maskedPlayer.advance(.5f);
        require(std::abs(maskedPose.pose[0].translation.y - .5f) < .001f,
                "joint-masked layered blend must affect only its authored joints");
        player.setBool("moving", true);
        auto crossfade = player.advance(.25f);
        require(player.state() == "moving" &&
                    std::abs(crossfade.pose[0].translation.y - .75f) < .01f,
                "state transitions must advance their crossfade by explicit delta time");
        auto finishedFade = player.advance(.25f);
        require(std::abs(finishedFade.pose[0].translation.y - 1.5f) < .01f,
                "crossfade must reach its target at the configured duration");
        require(finishedFade.rootMotion.y > 0,
                "opt-in root motion must report the sampled root translation delta");
        const auto notify = player.advance(.5f);
        require(notify.notifies.size() == 1 && notify.notifies[0] == "step",
                "notify crossing a looping clip boundary must fire once per advance");

        const auto graphFile = std::filesystem::temp_directory_path() / "animation-test.fpanim";
        animation::saveGraph(graphFile, graph);
        const auto loadedGraph = animation::loadGraph(graphFile);
        std::filesystem::remove(graphFile);
        require(loadedGraph.nodes.size() == graph.nodes.size() &&
                    loadedGraph.transitions.size() == 1 && loadedGraph.notifies.size() == 1,
                "versioned graph assets must round-trip graph nodes, transitions and notifies");
        auto invalid = graph;
        invalid.nodes[1].clip = "missing";
        invalid.nodes[2].points[0].node = "locomotion";
        invalid.transitions[0].condition.parameter = "unknown";
        const auto invalidErrors = animation::validateGraph(invalid, *mesh);
        require(std::any_of(invalidErrors.begin(), invalidErrors.end(),
                            [](const auto &error) { return error.code == "graph.clip"; }) &&
                    std::any_of(invalidErrors.begin(), invalidErrors.end(),
                                [](const auto &error) { return error.code == "graph.cycle"; }) &&
                    std::any_of(invalidErrors.begin(), invalidErrors.end(),
                                [](const auto &error) {
                                    return error.code == "graph.condition-parameter";
                                }),
                "unknown clips, node cycles and bad transition parameters need diagnostics");
        std::cout
            << "Animation interpolation, graph evaluation, CPU deformation and playback passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
