#include "engine/animation/animation-system.hpp"

#include <cmath>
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
        std::cout << "Animation interpolation, CPU deformation and independent playback passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
