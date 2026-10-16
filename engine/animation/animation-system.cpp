#include "engine/animation/animation-system.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fps::animation {
namespace {
using Quaternion = std::array<float, 4>;

core::Mat4 compose(core::Vec3 translation, core::Vec3 scale, Quaternion q) {
    const float length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!std::isfinite(length) || length < 1e-8f)
        throw std::invalid_argument("animation contains an invalid rotation quaternion");
    for (auto &value : q)
        value /= length;
    const auto x = q[0], y = q[1], z = q[2], w = q[3];
    auto result = core::identity();
    result.at(0, 0) = (1 - 2 * (y * y + z * z)) * scale.x;
    result.at(1, 0) = (2 * (x * y + z * w)) * scale.x;
    result.at(2, 0) = (2 * (x * z - y * w)) * scale.x;
    result.at(0, 1) = (2 * (x * y - z * w)) * scale.y;
    result.at(1, 1) = (1 - 2 * (x * x + z * z)) * scale.y;
    result.at(2, 1) = (2 * (y * z + x * w)) * scale.y;
    result.at(0, 2) = (2 * (x * z + y * w)) * scale.z;
    result.at(1, 2) = (2 * (y * z - x * w)) * scale.z;
    result.at(2, 2) = (1 - 2 * (x * x + y * y)) * scale.z;
    result.at(0, 3) = translation.x;
    result.at(1, 3) = translation.y;
    result.at(2, 3) = translation.z;
    return result;
}

core::Mat4 matrix(const std::array<float, 16> &values) {
    core::Mat4 result;
    result.values = values;
    return result;
}

float dot(const Quaternion &a, const Quaternion &b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
}

Quaternion slerp(Quaternion a, Quaternion b, float amount) {
    float cosine = dot(a, b);
    if (cosine < 0) {
        for (auto &value : b)
            value = -value;
        cosine = -cosine;
    }
    if (cosine > .9995f) {
        for (std::size_t i = 0; i < 4; ++i)
            a[i] += amount * (b[i] - a[i]);
        return a;
    }
    const auto angle = std::acos(std::clamp(cosine, -1.f, 1.f));
    const auto sine = std::sin(angle);
    const auto left = std::sin((1 - amount) * angle) / sine;
    const auto right = std::sin(amount * angle) / sine;
    for (std::size_t i = 0; i < 4; ++i)
        a[i] = a[i] * left + b[i] * right;
    return a;
}

std::array<float, 4> sample(const resources::AnimationChannel &channel, float time,
                            const std::array<float, 4> &fallback) {
    if (channel.keys.empty())
        return fallback;
    const auto upper =
        std::upper_bound(channel.keys.begin(), channel.keys.end(), time,
                         [](float value, const auto &key) { return value < key.time; });
    if (upper == channel.keys.begin())
        return upper->value;
    if (upper == channel.keys.end())
        return channel.keys.back().value;
    const auto &right = *upper;
    const auto &left = *(upper - 1);
    if (channel.interpolation == resources::AnimationInterpolation::Step)
        return left.value;
    const auto amount = (time - left.time) / (right.time - left.time);
    if (channel.path == resources::AnimationPath::Rotation)
        return slerp(left.value, right.value, amount);
    std::array<float, 4> result{};
    for (std::size_t i = 0; i < 4; ++i)
        result[i] = left.value[i] + (right.value[i] - left.value[i]) * amount;
    return result;
}

core::Vec3 transformPoint(const core::Mat4 &matrix, core::Vec3 point) {
    return {matrix.at(0, 0) * point.x + matrix.at(0, 1) * point.y + matrix.at(0, 2) * point.z +
                matrix.at(0, 3),
            matrix.at(1, 0) * point.x + matrix.at(1, 1) * point.y + matrix.at(1, 2) * point.z +
                matrix.at(1, 3),
            matrix.at(2, 0) * point.x + matrix.at(2, 1) * point.y + matrix.at(2, 2) * point.z +
                matrix.at(2, 3)};
}

core::Vec3 transformNormal(const core::Mat4 &matrix, core::Vec3 normal) {
    const auto a = matrix.at(0, 0), b = matrix.at(0, 1), c = matrix.at(0, 2);
    const auto d = matrix.at(1, 0), e = matrix.at(1, 1), f = matrix.at(1, 2);
    const auto g = matrix.at(2, 0), h = matrix.at(2, 1), i = matrix.at(2, 2);
    const auto c00 = e * i - f * h, c01 = f * g - d * i, c02 = d * h - e * g;
    const auto c10 = c * h - b * i, c11 = a * i - c * g, c12 = b * g - a * h;
    const auto c20 = b * f - c * e, c21 = c * d - a * f, c22 = a * e - b * d;
    const auto determinant = a * c00 + b * c01 + c * c02;
    if (!std::isfinite(determinant) || std::abs(determinant) < 1e-8f)
        throw std::invalid_argument("CPU skinning encountered a singular joint normal transform");
    const auto inverseDeterminant = 1 / determinant;
    return {(c00 * normal.x + c01 * normal.y + c02 * normal.z) * inverseDeterminant,
            (c10 * normal.x + c11 * normal.y + c12 * normal.z) * inverseDeterminant,
            (c20 * normal.x + c21 * normal.y + c22 * normal.z) * inverseDeterminant};
}

core::Vec3 normalized(core::Vec3 value) {
    const auto length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    return length > 1e-8f ? core::Vec3{value.x / length, value.y / length, value.z / length}
                          : core::Vec3{0, 1, 0};
}
} // namespace

std::vector<core::Mat4> skinMatrices(const resources::Mesh &mesh,
                                     const resources::AnimationClip &clip, float time) {
    if (mesh.skeleton.empty() || !std::isfinite(time))
        throw std::invalid_argument("skin evaluation requires a skeleton and finite time");
    std::vector<core::Vec3> translations;
    std::vector<core::Vec3> scales;
    std::vector<Quaternion> rotations;
    translations.reserve(mesh.skeleton.size());
    scales.reserve(mesh.skeleton.size());
    rotations.reserve(mesh.skeleton.size());
    for (const auto &joint : mesh.skeleton) {
        translations.push_back(joint.translation);
        scales.push_back(joint.scale);
        rotations.push_back(joint.rotation);
    }
    for (const auto &channel : clip.channels) {
        if (channel.joint >= mesh.skeleton.size())
            throw std::invalid_argument("animation channel references an invalid joint");
        const auto values = sample(channel, time, {});
        switch (channel.path) {
        case resources::AnimationPath::Translation:
            translations[channel.joint] = {values[0], values[1], values[2]};
            break;
        case resources::AnimationPath::Scale:
            scales[channel.joint] = {values[0], values[1], values[2]};
            break;
        case resources::AnimationPath::Rotation:
            rotations[channel.joint] = values;
            break;
        }
    }
    std::vector<core::Mat4> world;
    world.reserve(mesh.skeleton.size());
    for (std::size_t i = 0; i < mesh.skeleton.size(); ++i) {
        const auto local = compose(translations[i], scales[i], rotations[i]);
        const auto parent = mesh.skeleton[i].parent;
        if (parent >= static_cast<std::int32_t>(i) || parent < -1)
            throw std::invalid_argument("skeleton parent order is invalid");
        world.push_back(parent < 0 ? local : core::multiply(world[parent], local));
    }
    const auto meshBindInverse = matrix(mesh.meshBindInverse);
    std::vector<core::Mat4> result;
    result.reserve(mesh.skeleton.size());
    for (std::size_t i = 0; i < mesh.skeleton.size(); ++i)
        result.push_back(core::multiply(core::multiply(meshBindInverse, world[i]),
                                        matrix(mesh.skeleton[i].inverseBind)));
    return result;
}

std::vector<resources::MeshVertex> deformMesh(const resources::Mesh &mesh,
                                              const resources::AnimationClip &clip, float time) {
    if (mesh.skin.size() != mesh.vertices.size())
        throw std::invalid_argument("CPU skinning requires per-vertex influences");
    const auto matrices = skinMatrices(mesh, clip, time);
    auto result = mesh.vertices;
    for (std::size_t vertex = 0; vertex < result.size(); ++vertex) {
        core::Vec3 position{}, normal{};
        const auto &influence = mesh.skin[vertex];
        for (std::size_t i = 0; i < 4; ++i) {
            const auto weight = influence.weights[i];
            if (weight == 0)
                continue;
            const auto joint = influence.joints[i];
            if (joint >= matrices.size())
                throw std::invalid_argument("CPU skinning joint index is out of bounds");
            const auto p = transformPoint(matrices[joint], mesh.vertices[vertex].position);
            const auto n = transformNormal(matrices[joint], mesh.vertices[vertex].normal);
            position.x += p.x * weight;
            position.y += p.y * weight;
            position.z += p.z * weight;
            normal.x += n.x * weight;
            normal.y += n.y * weight;
            normal.z += n.z * weight;
        }
        result[vertex].position = position;
        result[vertex].normal = normalized(normal);
    }
    return result;
}

void AnimationSystem::play(std::uint64_t entity, std::shared_ptr<const resources::Mesh> mesh,
                           const PlaybackSettings &settings) {
    if (!entity || !mesh || !std::isfinite(settings.speed) || settings.speed < 0 ||
        settings.speed > 16)
        throw std::invalid_argument("animation playback needs an entity, mesh and speed in [0,16]");
    const auto clip = std::find_if(mesh->animations.begin(), mesh->animations.end(),
                                   [&](const auto &value) { return value.name == settings.clip; });
    if (clip == mesh->animations.end())
        throw std::invalid_argument("animation clip was not found in the mesh resource");
    const auto index = static_cast<std::size_t>(clip - mesh->animations.begin());
    active[entity] = {std::move(mesh), index, {0, settings.speed, settings.loop, false, false}};
}

void AnimationSystem::playGraph(std::uint64_t entity, std::shared_ptr<const resources::Mesh> mesh,
                                AnimationGraph graph) {
    if (!entity || !mesh)
        throw std::invalid_argument("animation graph playback needs an entity and mesh");
    auto player = std::make_unique<GraphPlayer>(mesh, std::move(graph));
    ActivePlayback playback;
    playback.mesh = std::move(mesh);
    playback.graph = std::move(player);
    active[entity] = std::move(playback);
}

bool AnimationSystem::setGraphFloat(std::uint64_t entity, std::string_view name, float value) {
    const auto found = active.find(entity);
    if (found == active.end() || !found->second.graph)
        return false;
    found->second.graph->setFloat(name, value);
    return true;
}

bool AnimationSystem::setGraphBool(std::uint64_t entity, std::string_view name, bool value) {
    const auto found = active.find(entity);
    if (found == active.end() || !found->second.graph)
        return false;
    found->second.graph->setBool(name, value);
    return true;
}

std::optional<std::string> AnimationSystem::graphState(std::uint64_t entity) const {
    const auto found = active.find(entity);
    if (found == active.end() || !found->second.graph)
        return std::nullopt;
    return std::string(found->second.graph->state());
}

bool AnimationSystem::pause(std::uint64_t entity, bool paused) {
    const auto found = active.find(entity);
    if (found == active.end() || found->second.state.stopped)
        return false;
    found->second.state.paused = paused;
    return true;
}

bool AnimationSystem::stop(std::uint64_t entity) {
    const auto found = active.find(entity);
    if (found == active.end())
        return false;
    found->second.state.time = 0;
    found->second.state.paused = false;
    found->second.state.stopped = true;
    return true;
}

void AnimationSystem::remove(std::uint64_t entity) {
    active.erase(entity);
}

void AnimationSystem::advance(double deltaSeconds) {
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0 || deltaSeconds > 1)
        throw std::invalid_argument("animation delta must be finite and within [0,1]");
    for (auto &[entity, playback] : active) {
        (void)entity;
        auto &state = playback.state;
        if (state.paused || state.stopped)
            continue;
        if (playback.graph) {
            playback.graphResult = playback.graph->advance(static_cast<float>(deltaSeconds));
            state.time += static_cast<float>(deltaSeconds);
            continue;
        }
        const auto duration = playback.mesh->animations[playback.clip].duration;
        const auto next = state.time + static_cast<float>(deltaSeconds) * state.speed;
        state.time = state.loop ? std::fmod(next, duration) : std::min(next, duration);
    }
}

std::optional<PlaybackState> AnimationSystem::state(std::uint64_t entity) const {
    const auto found = active.find(entity);
    return found == active.end() ? std::nullopt : std::optional(found->second.state);
}

std::vector<resources::MeshVertex> AnimationSystem::deform(std::uint64_t entity) const {
    const auto found = active.find(entity);
    if (found == active.end())
        return {};
    const auto &playback = found->second;
    if (playback.graph)
        return deformPose(*playback.mesh, playback.graphResult.pose);
    return deformMesh(*playback.mesh, playback.mesh->animations[playback.clip],
                      playback.state.time);
}

std::optional<Pose> AnimationSystem::pose(std::uint64_t entity) const {
    const auto found = active.find(entity);
    if (found == active.end())
        return std::nullopt;
    const auto &playback = found->second;
    if (playback.graph)
        return playback.graphResult.pose;
    return samplePose(*playback.mesh, playback.mesh->animations[playback.clip],
                      playback.state.time);
}

} // namespace fps::animation
