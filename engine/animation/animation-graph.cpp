#include "engine/animation/animation-system.hpp"

#include "engine/scene/versioned-document.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace fps::animation {
namespace {
using Quaternion = std::array<float, 4>;
core::Mat4 compose(core::Vec3 t, core::Vec3 s, Quaternion q) {
    float norm = 0;
    for (const auto value : q)
        norm += value * value;
    norm = std::sqrt(norm);
    if (!std::isfinite(norm) || norm < 1e-8f)
        throw std::invalid_argument("animation graph pose contains invalid rotation");
    for (auto &value : q)
        value /= norm;
    const auto [x, y, z, w] = q;
    auto result = core::identity();
    result.at(0, 0) = (1 - 2 * (y * y + z * z)) * s.x;
    result.at(1, 0) = (2 * (x * y + z * w)) * s.x;
    result.at(2, 0) = (2 * (x * z - y * w)) * s.x;
    result.at(0, 1) = (2 * (x * y - z * w)) * s.y;
    result.at(1, 1) = (1 - 2 * (x * x + z * z)) * s.y;
    result.at(2, 1) = (2 * (y * z + x * w)) * s.y;
    result.at(0, 2) = (2 * (x * z + y * w)) * s.z;
    result.at(1, 2) = (2 * (y * z - x * w)) * s.z;
    result.at(2, 2) = (1 - 2 * (x * x + y * y)) * s.z;
    result.at(0, 3) = t.x;
    result.at(1, 3) = t.y;
    result.at(2, 3) = t.z;
    return result;
}
core::Mat4 matrix(const std::array<float, 16> &values) {
    core::Mat4 result;
    result.values = values;
    return result;
}
std::array<float, 4> sampleChannel(const resources::AnimationChannel &channel, float time,
                                   const std::array<float, 4> &fallback) {
    if (channel.keys.empty())
        return fallback;
    const auto upper = std::upper_bound(channel.keys.begin(), channel.keys.end(), time,
                                        [](float t, const auto &key) { return t < key.time; });
    if (upper == channel.keys.begin())
        return upper->value;
    if (upper == channel.keys.end())
        return channel.keys.back().value;
    const auto &left = *(upper - 1);
    const auto &right = *upper;
    if (channel.interpolation == resources::AnimationInterpolation::Step)
        return left.value;
    const auto amount = (time - left.time) / (right.time - left.time);
    std::array<float, 4> result{};
    if (channel.path == resources::AnimationPath::Rotation) {
        auto a = left.value;
        auto b = right.value;
        float cosine = 0;
        for (std::size_t i = 0; i < 4; ++i)
            cosine += a[i] * b[i];
        if (cosine < 0) {
            cosine = -cosine;
            for (auto &component : b)
                component = -component;
        }
        if (cosine > .9995f) {
            for (std::size_t i = 0; i < 4; ++i)
                result[i] = a[i] + (b[i] - a[i]) * amount;
        } else {
            const auto angle = std::acos(std::clamp(cosine, -1.f, 1.f));
            const auto sine = std::sin(angle);
            for (std::size_t i = 0; i < 4; ++i)
                result[i] = a[i] * std::sin((1 - amount) * angle) / sine +
                            b[i] * std::sin(amount * angle) / sine;
        }
        return result;
    }
    for (std::size_t i = 0; i < 4; ++i)
        result[i] = left.value[i] + (right.value[i] - left.value[i]) * amount;
    return result;
}
const GraphNode *node(const AnimationGraph &graph, std::string_view name) {
    const auto found = std::find_if(graph.nodes.begin(), graph.nodes.end(),
                                    [&](const auto &item) { return item.name == name; });
    return found == graph.nodes.end() ? nullptr : &*found;
}
const resources::AnimationClip *clip(const resources::Mesh &mesh, std::string_view name) {
    const auto found = std::find_if(mesh.animations.begin(), mesh.animations.end(),
                                    [&](const auto &item) { return item.name == name; });
    return found == mesh.animations.end() ? nullptr : &*found;
}
const GraphParameter *parameter(const AnimationGraph &graph, std::string_view name) {
    const auto found = std::find_if(graph.parameters.begin(), graph.parameters.end(),
                                    [&](const auto &item) { return item.name == name; });
    return found == graph.parameters.end() ? nullptr : &*found;
}
const GraphState *stateByName(const AnimationGraph &graph, std::string_view name) {
    const auto found = std::find_if(graph.states.begin(), graph.states.end(),
                                    [&](const auto &item) { return item.name == name; });
    return found == graph.states.end() ? nullptr : &*found;
}
bool extractsRoot(const AnimationGraph &graph, const std::string &name,
                  std::unordered_set<std::string> &visited) {
    if (!visited.insert(name).second)
        return false;
    const auto *item = node(graph, name);
    if (!item)
        return false;
    if (item->kind == GraphNodeKind::Clip)
        return item->extractRootMotion;
    if (item->kind == GraphNodeKind::Blend1D)
        return std::any_of(item->points.begin(), item->points.end(), [&](const auto &point) {
            return extractsRoot(graph, point.node, visited);
        });
    return extractsRoot(graph, item->base, visited) || extractsRoot(graph, item->overlay, visited);
}
void collectClips(const AnimationGraph &graph, const std::string &name,
                  const std::unordered_map<std::string, float> &floats,
                  std::unordered_set<std::string> &clips,
                  std::unordered_set<std::string> &visited) {
    if (!visited.insert(name).second)
        return;
    const auto *item = node(graph, name);
    if (!item)
        return;
    if (item->kind == GraphNodeKind::Clip) {
        clips.insert(item->clip);
    } else if (item->kind == GraphNodeKind::Blend1D) {
        const auto x = floats.at(item->parameter);
        if (x <= item->points.front().value)
            collectClips(graph, item->points.front().node, floats, clips, visited);
        else if (x >= item->points.back().value)
            collectClips(graph, item->points.back().node, floats, clips, visited);
        else {
            const auto upper = std::upper_bound(item->points.begin(), item->points.end(), x,
                                                [](float v, const auto &p) { return v < p.value; });
            collectClips(graph, (upper - 1)->node, floats, clips, visited);
            collectClips(graph, upper->node, floats, clips, visited);
        }
    } else {
        collectClips(graph, item->base, floats, clips, visited);
        collectClips(graph, item->overlay, floats, clips, visited);
    }
}
float clampWeight(float value) {
    return std::clamp(value, 0.f, 1.f);
}
Pose blend(const Pose &a, const Pose &b, float amount) {
    if (a.size() != b.size())
        throw std::invalid_argument("animation graph poses have different joint counts");
    Pose result = a;
    amount = clampWeight(amount);
    for (std::size_t i = 0; i < result.size(); ++i) {
        auto &out = result[i];
        const auto &right = b[i];
        out.translation = {a[i].translation.x + (right.translation.x - a[i].translation.x) * amount,
                           a[i].translation.y + (right.translation.y - a[i].translation.y) * amount,
                           a[i].translation.z +
                               (right.translation.z - a[i].translation.z) * amount};
        out.scale = {a[i].scale.x + (right.scale.x - a[i].scale.x) * amount,
                     a[i].scale.y + (right.scale.y - a[i].scale.y) * amount,
                     a[i].scale.z + (right.scale.z - a[i].scale.z) * amount};
        auto leftQ = a[i].rotation;
        auto rightQ = right.rotation;
        float cosine = 0;
        for (std::size_t j = 0; j < 4; ++j)
            cosine += leftQ[j] * rightQ[j];
        if (cosine < 0) {
            cosine = -cosine;
            for (auto &component : rightQ)
                component = -component;
        }
        if (cosine > .9995f) {
            for (std::size_t j = 0; j < 4; ++j)
                out.rotation[j] = leftQ[j] + (rightQ[j] - leftQ[j]) * amount;
        } else {
            const auto angle = std::acos(std::clamp(cosine, -1.f, 1.f));
            const auto sine = std::sin(angle);
            for (std::size_t j = 0; j < 4; ++j)
                out.rotation[j] = leftQ[j] * std::sin((1 - amount) * angle) / sine +
                                  rightQ[j] * std::sin(amount * angle) / sine;
        }
        float norm = 0;
        for (const auto component : out.rotation)
            norm += component * component;
        norm = std::sqrt(norm);
        if (!std::isfinite(norm) || norm < 1e-8f)
            throw std::invalid_argument("animation graph produced an invalid rotation");
        for (auto &component : out.rotation)
            component /= norm;
    }
    return result;
}
Pose evaluateNode(const resources::Mesh &mesh, const AnimationGraph &graph, const std::string &name,
                  float time, const std::unordered_map<std::string, float> &floats,
                  std::unordered_set<std::string> &active) {
    if (!active.insert(name).second)
        throw std::invalid_argument("animation graph contains a node cycle at '" + name + "'");
    const auto *value = node(graph, name);
    if (!value)
        throw std::invalid_argument("animation graph references unknown node '" + name + "'");
    Pose result;
    if (value->kind == GraphNodeKind::Clip) {
        const auto *animation = clip(mesh, value->clip);
        if (!animation)
            throw std::invalid_argument("animation graph references unknown clip '" + value->clip +
                                        "'");
        result = samplePose(mesh, *animation, time);
    } else if (value->kind == GraphNodeKind::Blend1D) {
        const auto points = value->points;
        const auto x = floats.at(value->parameter);
        if (x <= points.front().value)
            result = evaluateNode(mesh, graph, points.front().node, time, floats, active);
        else if (x >= points.back().value)
            result = evaluateNode(mesh, graph, points.back().node, time, floats, active);
        else {
            const auto upper = std::upper_bound(points.begin(), points.end(), x,
                                                [](float v, const auto &p) { return v < p.value; });
            const auto &right = *upper;
            const auto &left = *(upper - 1);
            auto a = evaluateNode(mesh, graph, left.node, time, floats, active);
            auto b = evaluateNode(mesh, graph, right.node, time, floats, active);
            result = blend(a, b, (x - left.value) / (right.value - left.value));
        }
    } else {
        auto base = evaluateNode(mesh, graph, value->base, time, floats, active);
        auto overlay = evaluateNode(mesh, graph, value->overlay, time, floats, active);
        if (base.size() != overlay.size())
            throw std::invalid_argument("animation graph layer poses have different joint counts");
        result = base;
        const auto weight = clampWeight(value->layerWeight);
        for (std::size_t i = 0; i < result.size(); ++i) {
            if (value->layerMode == LayerMode::Masked &&
                std::find(value->jointMask.begin(), value->jointMask.end(), i) ==
                    value->jointMask.end())
                continue;
            if (value->layerMode == LayerMode::Additive) {
                result[i].translation.x += overlay[i].translation.x * weight;
                result[i].translation.y += overlay[i].translation.y * weight;
                result[i].translation.z += overlay[i].translation.z * weight;
                result[i].scale.x *= 1 + (overlay[i].scale.x - 1) * weight;
                result[i].scale.y *= 1 + (overlay[i].scale.y - 1) * weight;
                result[i].scale.z *= 1 + (overlay[i].scale.z - 1) * weight;
                Quaternion delta{0, 0, 0, 1};
                float cosine = overlay[i].rotation[3];
                if (cosine < 0) {
                    cosine = -cosine;
                    for (auto &component : overlay[i].rotation)
                        component = -component;
                }
                if (cosine > .9995f) {
                    for (std::size_t component = 0; component < 4; ++component)
                        delta[component] +=
                            (overlay[i].rotation[component] - delta[component]) * weight;
                } else {
                    const auto angle = std::acos(std::clamp(cosine, -1.f, 1.f));
                    const auto sine = std::sin(angle);
                    for (std::size_t component = 0; component < 4; ++component)
                        delta[component] =
                            delta[component] * std::sin((1 - weight) * angle) / sine +
                            overlay[i].rotation[component] * std::sin(weight * angle) / sine;
                }
                const auto &baseRotation = result[i].rotation;
                result[i].rotation = {baseRotation[3] * delta[0] + baseRotation[0] * delta[3] +
                                          baseRotation[1] * delta[2] - baseRotation[2] * delta[1],
                                      baseRotation[3] * delta[1] - baseRotation[0] * delta[2] +
                                          baseRotation[1] * delta[3] + baseRotation[2] * delta[0],
                                      baseRotation[3] * delta[2] + baseRotation[0] * delta[1] -
                                          baseRotation[1] * delta[0] + baseRotation[2] * delta[3],
                                      baseRotation[3] * delta[3] - baseRotation[0] * delta[0] -
                                          baseRotation[1] * delta[1] - baseRotation[2] * delta[2]};
            } else {
                const auto blended = blend(Pose{result[i]}, Pose{overlay[i]}, weight).front();
                result[i] = blended;
            }
        }
    }
    active.erase(name);
    return result;
}
void expect(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(std::string("animation graph asset: ") + message);
}
} // namespace

Pose samplePose(const resources::Mesh &mesh, const resources::AnimationClip &animation,
                float time) {
    if (!std::isfinite(time) || time < 0 || mesh.skeleton.empty())
        throw std::invalid_argument(
            "pose sampling requires a skeleton and finite nonnegative time");
    Pose pose;
    pose.reserve(mesh.skeleton.size());
    for (const auto &joint : mesh.skeleton)
        pose.push_back({joint.translation, joint.rotation, joint.scale});
    for (const auto &channel : animation.channels) {
        if (channel.joint >= pose.size())
            throw std::invalid_argument("animation channel references an invalid joint");
        auto sampled = sampleChannel(channel, time, {});
        auto &joint = pose[channel.joint];
        if (channel.path == resources::AnimationPath::Translation)
            joint.translation = {sampled[0], sampled[1], sampled[2]};
        else if (channel.path == resources::AnimationPath::Scale)
            joint.scale = {sampled[0], sampled[1], sampled[2]};
        else
            joint.rotation = sampled;
    }
    return pose;
}

Pose blendPoses(const Pose &a, const Pose &b, float weight) {
    if (!std::isfinite(weight))
        throw std::invalid_argument("pose blend weight must be finite");
    return blend(a, b, weight);
}

std::vector<core::Mat4> poseJointMatrices(const resources::Mesh &mesh, const Pose &pose) {
    if (pose.size() != mesh.skeleton.size() || pose.empty())
        throw std::invalid_argument("pose joint count must match the skeletal mesh");
    std::vector<core::Mat4> world;
    world.reserve(pose.size());
    for (std::size_t i = 0; i < pose.size(); ++i) {
        const auto local = compose(pose[i].translation, pose[i].scale, pose[i].rotation);
        const auto parent = mesh.skeleton[i].parent;
        if (parent >= static_cast<std::int32_t>(i) || parent < -1)
            throw std::invalid_argument("skeleton parent order is invalid");
        world.push_back(parent < 0 ? local : core::multiply(world[parent], local));
    }
    const auto inverse = matrix(mesh.meshBindInverse);
    for (auto &joint : world)
        joint = core::multiply(inverse, joint);
    return world;
}

std::vector<core::Mat4> poseSkinMatrices(const resources::Mesh &mesh, const Pose &pose) {
    if (pose.size() != mesh.skeleton.size() || pose.empty())
        throw std::invalid_argument("pose joint count must match the skeletal mesh");
    std::vector<core::Mat4> world;
    world.reserve(pose.size());
    for (std::size_t i = 0; i < pose.size(); ++i) {
        const auto local = compose(pose[i].translation, pose[i].scale, pose[i].rotation);
        const auto parent = mesh.skeleton[i].parent;
        if (parent >= static_cast<std::int32_t>(i) || parent < -1)
            throw std::invalid_argument("skeleton parent order is invalid");
        world.push_back(parent < 0 ? local : core::multiply(world[parent], local));
    }
    const auto inverse = matrix(mesh.meshBindInverse);
    std::vector<core::Mat4> result;
    result.reserve(pose.size());
    for (std::size_t i = 0; i < pose.size(); ++i)
        result.push_back(core::multiply(core::multiply(inverse, world[i]),
                                        matrix(mesh.skeleton[i].inverseBind)));
    return result;
}

std::vector<resources::MeshVertex> deformPose(const resources::Mesh &mesh, const Pose &pose) {
    if (mesh.skin.size() != mesh.vertices.size())
        throw std::invalid_argument("CPU pose deformation requires per-vertex influences");
    const auto matrices = poseSkinMatrices(mesh, pose);
    auto output = mesh.vertices;
    for (std::size_t vertex = 0; vertex < output.size(); ++vertex) {
        core::Vec3 position{}, normal{};
        for (std::size_t i = 0; i < 4; ++i) {
            const auto weight = mesh.skin[vertex].weights[i];
            if (weight == 0)
                continue;
            const auto joint = mesh.skin[vertex].joints[i];
            if (joint >= matrices.size())
                throw std::invalid_argument("CPU pose joint index is out of bounds");
            const auto &m = matrices[joint];
            const auto &v = mesh.vertices[vertex];
            position.x += (m.at(0, 0) * v.position.x + m.at(0, 1) * v.position.y +
                           m.at(0, 2) * v.position.z + m.at(0, 3)) *
                          weight;
            position.y += (m.at(1, 0) * v.position.x + m.at(1, 1) * v.position.y +
                           m.at(1, 2) * v.position.z + m.at(1, 3)) *
                          weight;
            position.z += (m.at(2, 0) * v.position.x + m.at(2, 1) * v.position.y +
                           m.at(2, 2) * v.position.z + m.at(2, 3)) *
                          weight;
            normal.x +=
                (m.at(0, 0) * v.normal.x + m.at(0, 1) * v.normal.y + m.at(0, 2) * v.normal.z) *
                weight;
            normal.y +=
                (m.at(1, 0) * v.normal.x + m.at(1, 1) * v.normal.y + m.at(1, 2) * v.normal.z) *
                weight;
            normal.z +=
                (m.at(2, 0) * v.normal.x + m.at(2, 1) * v.normal.y + m.at(2, 2) * v.normal.z) *
                weight;
        }
        const auto length =
            std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
        output[vertex].position = position;
        output[vertex].normal =
            length > 1e-8f ? core::Vec3{normal.x / length, normal.y / length, normal.z / length}
                           : core::Vec3{0, 1, 0};
    }
    return output;
}

std::vector<GraphDiagnostic> validateGraph(const AnimationGraph &graph, const resources::Mesh &mesh,
                                           const std::vector<GraphEvent> &notifies,
                                           RootMotionSettings rootMotion) {
    std::vector<GraphDiagnostic> errors;
    const auto add = [&](std::string code, std::string message) {
        errors.push_back({std::move(code), std::move(message)});
    };
    if (graph.nodes.empty() || graph.nodes.size() > 128)
        add("graph.nodes", "graph must contain 1..128 nodes");
    std::unordered_set<std::string> names;
    for (const auto &item : graph.nodes)
        if (item.name.empty() || item.name.size() > 64 || !names.insert(item.name).second)
            add("graph.node-name", "node names must be unique and contain 1..64 characters");
    names.clear();
    for (const auto &item : graph.parameters)
        if (item.name.empty() || item.name.size() > 64 || !names.insert(item.name).second ||
            !std::isfinite(item.floatDefault))
            add("graph.parameter", "parameter names/defaults are invalid or duplicated");
    names.clear();
    for (const auto &item : graph.states)
        if (item.name.empty() || item.name.size() > 64 || !names.insert(item.name).second)
            add("graph.state", "state names must be unique and nonempty");
    if (!stateByName(graph, graph.entryState))
        add("graph.entry", "entry state is unknown");
    for (const auto &item : graph.nodes) {
        if (item.kind == GraphNodeKind::Clip) {
            if (!clip(mesh, item.clip))
                add("graph.clip", "unknown clip '" + item.clip + "'");
        } else if (item.kind == GraphNodeKind::Blend1D) {
            if (!parameter(graph, item.parameter) ||
                parameter(graph, item.parameter)->kind != ParameterKind::Float)
                add("graph.parameter", "blend node references an unknown or non-float parameter");
            if (item.points.size() < 2 || item.points.size() > 32)
                add("graph.blend-points", "1D blend nodes require 2..32 points");
            float previous = -std::numeric_limits<float>::infinity();
            for (const auto &point : item.points) {
                if (!std::isfinite(point.value) || point.value <= previous)
                    add("graph.blend-range", "blend point values must be finite and increasing");
                previous = point.value;
                if (!node(graph, point.node))
                    add("graph.node", "blend point references unknown node '" + point.node + "'");
            }
        } else if (item.kind == GraphNodeKind::Layer) {
            if (!node(graph, item.base) || !node(graph, item.overlay))
                add("graph.node", "layer references an unknown input node");
            if (!std::isfinite(item.layerWeight) || item.layerWeight < 0 || item.layerWeight > 1)
                add("graph.layer-weight", "layer weight must be finite and within [0,1]");
            for (const auto joint : item.jointMask)
                if (joint >= mesh.skeleton.size())
                    add("graph.joint-mask", "joint mask index is outside the skeleton");
        }
    }
    for (const auto &item : graph.states)
        if (!node(graph, item.node))
            add("graph.node", "state references unknown node '" + item.node + "'");
    for (const auto &item : graph.transitions) {
        if (!stateByName(graph, item.from) || !stateByName(graph, item.to))
            add("graph.transition-state", "transition references an unknown state");
        if (!std::isfinite(item.crossfadeSeconds) || item.crossfadeSeconds < 0 ||
            item.crossfadeSeconds > 30)
            add("graph.crossfade", "crossfade duration must be finite and within [0,30]");
        const auto *declared = parameter(graph, item.condition.parameter);
        if (!declared)
            add("graph.condition-parameter",
                "transition references unknown parameter '" + item.condition.parameter + "'");
        else if (declared->kind == ParameterKind::Float && !std::isfinite(item.condition.value))
            add("graph.condition-value", "float transition condition must be finite");
        else if (declared->kind == ParameterKind::Boolean &&
                 item.condition.operation != ConditionOperator::Equal &&
                 item.condition.operation != ConditionOperator::NotEqual)
            add("graph.condition-operator", "boolean conditions support only equality operators");
    }
    for (const auto &event : notifies) {
        const auto *animation = clip(mesh, event.clip);
        if (!animation)
            add("graph.notify-clip", "notify references unknown clip '" + event.clip + "'");
        else if (event.name.empty() || !std::isfinite(event.clipTime) || event.clipTime < 0 ||
                 event.clipTime > animation->duration)
            add("graph.notify-time", "notify name/time is outside its clip");
    }
    if (rootMotion.enabled && rootMotion.joint >= mesh.skeleton.size())
        add("graph.root-motion", "root-motion joint is outside the skeleton");
    std::unordered_map<std::string, unsigned> marks;
    const auto visit = [&](const auto &self, const std::string &name) -> void {
        if (marks[name] == 1) {
            add("graph.cycle", "pose graph contains a cycle at '" + name + "'");
            return;
        }
        if (marks[name] == 2)
            return;
        const auto *item = node(graph, name);
        if (!item)
            return;
        marks[name] = 1;
        if (item->kind == GraphNodeKind::Blend1D)
            for (const auto &point : item->points)
                self(self, point.node);
        if (item->kind == GraphNodeKind::Layer) {
            self(self, item->base);
            self(self, item->overlay);
        }
        marks[name] = 2;
    };
    for (const auto &item : graph.nodes)
        visit(visit, item.name);
    return errors;
}

void saveGraph(const std::filesystem::path &path, const AnimationGraph &graph) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output)
        throw std::runtime_error("could not create animation graph asset");
    output << std::setprecision(std::numeric_limits<float>::max_digits10);
    output << "fps-animation-graph 1\nentry " << std::quoted(graph.entryState) << '\n';
    for (const auto &item : graph.parameters)
        output << "parameter " << (item.kind == ParameterKind::Float ? "float" : "bool") << ' '
               << std::quoted(item.name) << ' ' << item.floatDefault << ' '
               << (item.boolDefault ? 1 : 0) << '\n';
    for (const auto &item : graph.nodes) {
        if (item.kind == GraphNodeKind::Clip)
            output << "clip " << std::quoted(item.name) << ' ' << std::quoted(item.clip) << ' '
                   << (item.extractRootMotion ? 1 : 0) << '\n';
        else if (item.kind == GraphNodeKind::Blend1D) {
            output << "blend1d " << std::quoted(item.name) << ' ' << std::quoted(item.parameter)
                   << ' ' << item.points.size() << '\n';
            for (const auto &point : item.points)
                output << "point " << point.value << ' ' << std::quoted(point.node) << '\n';
        } else {
            output << "layer " << std::quoted(item.name) << ' '
                   << (item.layerMode == LayerMode::Masked ? "masked" : "additive") << ' '
                   << std::quoted(item.base) << ' ' << std::quoted(item.overlay) << ' '
                   << item.layerWeight << ' ' << item.jointMask.size();
            for (const auto joint : item.jointMask)
                output << ' ' << joint;
            output << '\n';
        }
    }
    for (const auto &item : graph.states)
        output << "state " << std::quoted(item.name) << ' ' << std::quoted(item.node) << '\n';
    for (const auto &item : graph.transitions)
        output << "transition " << std::quoted(item.from) << ' ' << std::quoted(item.to) << ' '
               << item.crossfadeSeconds << ' ' << std::quoted(item.condition.parameter) << ' '
               << static_cast<unsigned>(item.condition.operation) << ' ' << item.condition.value
               << ' ' << (item.condition.boolValue ? 1 : 0) << '\n';
    for (const auto &event : graph.notifies)
        output << "notify " << std::quoted(event.clip) << ' ' << std::quoted(event.name) << ' '
               << event.clipTime << '\n';
    if (!output)
        throw std::runtime_error("could not write animation graph asset");
}

AnimationGraph loadGraph(const std::filesystem::path &path) {
    std::ifstream source(path, std::ios::binary);
    if (!source)
        throw std::runtime_error("could not open animation graph asset");
    std::ostringstream contents;
    contents << source.rdbuf();
    const auto document =
        scene::migrateVersionedDocument(contents.str(), "fps-animation-graph", 1, {});
    std::istringstream input(document);
    std::string signature;
    unsigned version = 0;
    expect(static_cast<bool>(input >> signature >> version) && signature == "fps-animation-graph" &&
               version == 1,
           "unsupported header");
    AnimationGraph graph;
    std::string kind;
    while (input >> kind) {
        if (kind == "entry") {
            expect(static_cast<bool>(input >> std::quoted(graph.entryState)), "malformed entry");
        } else if (kind == "parameter") {
            std::string type;
            GraphParameter value;
            int boolean = 0;
            expect(static_cast<bool>(input >> type >> std::quoted(value.name) >>
                                     value.floatDefault >> boolean),
                   "malformed parameter");
            expect(type == "float" || type == "bool", "unsupported parameter kind");
            expect(boolean == 0 || boolean == 1, "malformed boolean default");
            value.kind = type == "float" ? ParameterKind::Float : ParameterKind::Boolean;
            value.boolDefault = boolean != 0;
            graph.parameters.push_back(std::move(value));
        } else if (kind == "clip") {
            GraphNode value;
            int root = 0;
            expect(static_cast<bool>(input >> std::quoted(value.name) >> std::quoted(value.clip) >>
                                     root),
                   "malformed clip node");
            expect(root == 0 || root == 1, "malformed root-motion flag");
            value.kind = GraphNodeKind::Clip;
            value.extractRootMotion = root != 0;
            graph.nodes.push_back(std::move(value));
        } else if (kind == "blend1d") {
            GraphNode value;
            std::size_t count = 0;
            expect(static_cast<bool>(input >> std::quoted(value.name) >>
                                     std::quoted(value.parameter) >> count) &&
                       count <= 32,
                   "malformed blend node");
            value.kind = GraphNodeKind::Blend1D;
            for (std::size_t i = 0; i < count; ++i) {
                std::string marker;
                BlendPoint point;
                expect(
                    static_cast<bool>(input >> marker >> point.value >> std::quoted(point.node)) &&
                        marker == "point",
                    "malformed blend point");
                value.points.push_back(std::move(point));
            }
            graph.nodes.push_back(std::move(value));
        } else if (kind == "layer") {
            GraphNode value;
            std::string mode;
            std::size_t count = 0;
            expect(static_cast<bool>(input >> std::quoted(value.name) >> mode >>
                                     std::quoted(value.base) >> std::quoted(value.overlay) >>
                                     value.layerWeight >> count) &&
                       count <= 256,
                   "malformed layer node");
            expect(mode == "masked" || mode == "additive", "unsupported layer mode");
            value.kind = GraphNodeKind::Layer;
            value.layerMode = mode == "masked" ? LayerMode::Masked : LayerMode::Additive;
            for (std::size_t i = 0; i < count; ++i) {
                unsigned joint = 0;
                expect(static_cast<bool>(input >> joint) && joint <= UINT16_MAX,
                       "malformed joint mask");
                value.jointMask.push_back(static_cast<std::uint16_t>(joint));
            }
            graph.nodes.push_back(std::move(value));
        } else if (kind == "state") {
            GraphState value;
            expect(static_cast<bool>(input >> std::quoted(value.name) >> std::quoted(value.node)),
                   "malformed state");
            graph.states.push_back(std::move(value));
        } else if (kind == "transition") {
            GraphTransition value;
            unsigned operation = 0;
            int boolean = 0;
            expect(static_cast<bool>(input >> std::quoted(value.from) >> std::quoted(value.to) >>
                                     value.crossfadeSeconds >>
                                     std::quoted(value.condition.parameter) >> operation >>
                                     value.condition.value >> boolean),
                   "malformed transition");
            expect(operation <= static_cast<unsigned>(ConditionOperator::NotEqual) &&
                       (boolean == 0 || boolean == 1),
                   "invalid transition condition");
            value.condition.operation = static_cast<ConditionOperator>(operation);
            value.condition.boolValue = boolean != 0;
            graph.transitions.push_back(std::move(value));
        } else if (kind == "notify") {
            GraphEvent event;
            expect(static_cast<bool>(input >> std::quoted(event.clip) >> std::quoted(event.name) >>
                                     event.clipTime),
                   "malformed notify");
            graph.notifies.push_back(std::move(event));
        } else {
            throw std::runtime_error("animation graph asset: unknown record '" + kind + "'");
        }
    }
    expect(input.eof(), "trailing or malformed record");
    return graph;
}

GraphPlayer::GraphPlayer(std::shared_ptr<const resources::Mesh> meshValue,
                         AnimationGraph graphValue, std::vector<GraphEvent> notifyValues,
                         RootMotionSettings rootValue)
    : mesh(std::move(meshValue)), graph(std::move(graphValue)), events(std::move(notifyValues)),
      rootMotion(rootValue), currentState(graph.entryState) {
    if (!mesh)
        throw std::invalid_argument("animation graph requires a retained skeletal Mesh");
    if (events.empty())
        events = graph.notifies;
    const auto errors = validateGraph(graph, *mesh, events, rootMotion);
    if (!errors.empty())
        throw std::invalid_argument("animation graph " + errors.front().code + ": " +
                                    errors.front().message);
    for (const auto &value : graph.parameters)
        if (value.kind == ParameterKind::Float)
            floats.emplace(value.name, value.floatDefault);
        else
            bools.emplace(value.name, value.boolDefault);
}

void GraphPlayer::setFloat(std::string_view name, float value) {
    const auto found = floats.find(std::string(name));
    if (found == floats.end() || !std::isfinite(value))
        throw std::invalid_argument("animation graph float parameter is unknown or non-finite");
    found->second = value;
}
void GraphPlayer::setBool(std::string_view name, bool value) {
    const auto found = bools.find(std::string(name));
    if (found == bools.end())
        throw std::invalid_argument("animation graph bool parameter is unknown");
    found->second = value;
}

EvaluationResult GraphPlayer::advance(float deltaSeconds) {
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0 || deltaSeconds > 1)
        throw std::invalid_argument("animation graph delta must be finite and within [0,1]");
    std::string selectedState;
    for (const auto &transition : graph.transitions) {
        if (transition.from != currentState)
            continue;
        const auto *declared = parameter(graph, transition.condition.parameter);
        bool pass = false;
        if (declared->kind == ParameterKind::Boolean) {
            pass = bools.at(declared->name) == transition.condition.boolValue;
            if (transition.condition.operation == ConditionOperator::NotEqual)
                pass = !pass;
            else if (transition.condition.operation != ConditionOperator::Equal)
                throw std::invalid_argument("boolean transition supports only == and !=");
        } else {
            const auto value = floats.at(declared->name), target = transition.condition.value;
            switch (transition.condition.operation) {
            case ConditionOperator::Greater:
                pass = value > target;
                break;
            case ConditionOperator::GreaterEqual:
                pass = value >= target;
                break;
            case ConditionOperator::Less:
                pass = value < target;
                break;
            case ConditionOperator::LessEqual:
                pass = value <= target;
                break;
            case ConditionOperator::Equal:
                pass = value == target;
                break;
            case ConditionOperator::NotEqual:
                pass = value != target;
                break;
            }
        }
        if (pass) {
            selectedState = transition.to;
            fadingFrom = currentState;
            fadeElapsed = 0;
            fadeDuration = transition.crossfadeSeconds;
            currentState = selectedState;
            break;
        }
    }
    graphTime += deltaSeconds;
    fadeElapsed += deltaSeconds;
    auto poseOf = [&](const std::string &stateName) {
        const auto *state = stateByName(graph, stateName);
        std::unordered_set<std::string> active;
        return evaluateNode(*mesh, graph, state->node, graphTime, floats, active);
    };
    const auto *current = stateByName(graph, currentState);
    const auto *previous = fadingFrom.empty() ? nullptr : stateByName(graph, fadingFrom);
    const float amount = fadeDuration <= 0 ? 1 : clampWeight(fadeElapsed / fadeDuration);
    auto pose = previous ? blend(poseOf(previous->name), poseOf(current->name), amount)
                         : poseOf(current->name);
    EvaluationResult result;
    result.pose = std::move(pose);
    result.rootMotion = {};
    const auto before = lastResult.pose.empty() ? result.pose : lastResult.pose;
    std::unordered_set<std::string> rootVisited;
    if (rootMotion.enabled && !result.pose.empty() &&
        extractsRoot(graph, current->node, rootVisited)) {
        result.rootMotion = {
            result.pose[rootMotion.joint].translation.x - before[rootMotion.joint].translation.x,
            result.pose[rootMotion.joint].translation.y - before[rootMotion.joint].translation.y,
            result.pose[rootMotion.joint].translation.z - before[rootMotion.joint].translation.z};
    }
    std::unordered_set<std::string> activeClips, visited;
    collectClips(graph, current->node, floats, activeClips, visited);
    if (previous) {
        visited.clear();
        collectClips(graph, previous->node, floats, activeClips, visited);
    }
    std::vector<std::pair<float, std::size_t>> fired;
    for (const auto &activeClip : activeClips) {
        const auto *animation = clip(*mesh, activeClip);
        if (!animation || animation->duration <= 0)
            continue;
        const auto oldTime = nodeTimes[activeClip];
        const auto total = oldTime + deltaSeconds;
        const auto newTime = std::fmod(total, animation->duration);
        for (std::size_t i = 0; i < events.size(); ++i) {
            const auto &event = events[i];
            if (event.clip != activeClip)
                continue;
            const bool crossed = total < animation->duration
                                     ? event.clipTime > oldTime && event.clipTime <= newTime
                                     : event.clipTime > oldTime || event.clipTime <= newTime;
            if (crossed) {
                const auto distance = event.clipTime > oldTime
                                          ? event.clipTime - oldTime
                                          : animation->duration - oldTime + event.clipTime;
                fired.emplace_back(distance, i);
            }
        }
        nodeTimes[activeClip] = newTime;
    }
    std::stable_sort(fired.begin(), fired.end(), [](const auto &a, const auto &b) {
        return a.first == b.first ? a.second < b.second : a.first < b.first;
    });
    for (const auto &[distance, index] : fired) {
        (void)distance;
        result.notifies.push_back(events[index].name);
    }
    if (fadeElapsed >= fadeDuration)
        fadingFrom.clear();
    lastResult = result;
    return result;
}
} // namespace fps::animation
