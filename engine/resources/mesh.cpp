#include "engine/resources/mesh.hpp"
#include "engine/resources/image.hpp"
#include <algorithm>
#include <bit>
#include <cctype>
#include <cgltf.h>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>

namespace fps::resources {
namespace {
constexpr std::size_t maxBytes = 32 * 1024 * 1024;
constexpr std::size_t maxVertices = 300000;
constexpr std::size_t maxIndices = 900000;
constexpr std::size_t maxJoints = 256;
constexpr std::size_t maxClips = 128;
// Whole-asset keyframe budget. Animation libraries ship many clips (the CC0 Quaternius
// mannequin has ~330k keys over 46 clips, ~7 MB cooked); 1M keys bounds memory at ~20 MB.
constexpr std::size_t maxAnimationKeys = 1u << 20;
[[noreturn]] void fail(const std::string &reason) {
    throw std::runtime_error("mesh import failed: " + reason +
                             "; use a static triangle GLB/glTF inside the source folder");
}
std::filesystem::path resolve(const std::filesystem::path &root,
                              const std::filesystem::path &relative) {
    if (relative.empty() || relative.has_root_path())
        fail("expected a relative asset path");
    const auto base = std::filesystem::canonical(root);
    const auto path = std::filesystem::weakly_canonical(base / relative);
    const auto match = std::mismatch(base.begin(), base.end(), path.begin(), path.end());
    if (match.first != base.end())
        fail("path outside source/project root");
    return path;
}
std::vector<std::uint8_t> read(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (!file || size <= 0 || size > static_cast<std::streamoff>(maxBytes))
        fail("missing, empty or oversized file (32 MiB limit)");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char *>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size())))
        fail("incomplete file read");
    return bytes;
}
void word(std::vector<std::uint8_t> &bytes, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes.push_back(static_cast<std::uint8_t>(value >> shift));
}
std::uint32_t word(const std::vector<std::uint8_t> &bytes, std::size_t &offset) {
    if (offset > bytes.size() || bytes.size() - offset < 4)
        fail("truncated cooked mesh");
    std::uint32_t value = 0;
    for (unsigned shift = 0; shift < 32; shift += 8)
        value |= static_cast<std::uint32_t>(bytes[offset++]) << shift;
    return value;
}
float number(const std::vector<std::uint8_t> &bytes, std::size_t &offset) {
    return std::bit_cast<float>(word(bytes, offset));
}
void validate(const Mesh &mesh) {
    if (mesh.vertices.empty() || mesh.vertices.size() > maxVertices || mesh.indices.empty() ||
        mesh.indices.size() > maxIndices || mesh.indices.size() % 3 != 0)
        fail("invalid/bounded triangle counts");
    for (const auto size : {mesh.authoredSize.x, mesh.authoredSize.y, mesh.authoredSize.z}) {
        if (!std::isfinite(size) || size <= 0 || size > 10000)
            fail("invalid model dimensions");
    }
    for (const auto &vertex : mesh.vertices) {
        if (mesh.skeleton.empty() &&
            (std::abs(vertex.position.x) > .5001f || std::abs(vertex.position.y) > .5001f ||
             std::abs(vertex.position.z) > .5001f))
            fail("cooked positions outside normalized bounds");
        for (const auto value :
             {vertex.position.x, vertex.position.y, vertex.position.z, vertex.normal.x,
              vertex.normal.y, vertex.normal.z, vertex.uv[0], vertex.uv[1]}) {
            if (!std::isfinite(value) || std::abs(value) > 1000000)
                fail("non-finite/extreme vertex data");
        }
    }
    for (const auto index : mesh.indices)
        if (index >= mesh.vertices.size())
            fail("index outside vertex buffer");
    if (mesh.skeleton.size() > maxJoints || mesh.animations.size() > maxClips ||
        (!mesh.skeleton.empty() && mesh.skin.size() != mesh.vertices.size()) ||
        (mesh.skeleton.empty() && !mesh.skin.empty()))
        fail("invalid/bounded skeleton or skin counts");
    for (const auto value : mesh.meshBindInverse)
        if (!std::isfinite(value) || std::abs(value) > 1000000)
            fail("invalid mesh bind inverse transform");
    for (std::size_t i = 0; i < mesh.skeleton.size(); ++i) {
        const auto &joint = mesh.skeleton[i];
        if (joint.name.empty() || joint.name.size() > 256 || joint.parent < -1 ||
            joint.parent >= static_cast<std::int32_t>(i))
            fail("invalid joint name or hierarchy");
        float rotationLength = 0;
        for (const auto value : joint.rotation) {
            if (!std::isfinite(value) || std::abs(value) > 1000000)
                fail("invalid joint rotation");
            rotationLength += value * value;
        }
        if (!std::isfinite(rotationLength) || rotationLength < .99f || rotationLength > 1.01f)
            fail("joint rotation must be normalized");
        for (const auto value : {joint.translation.x, joint.translation.y, joint.translation.z,
                                 joint.scale.x, joint.scale.y, joint.scale.z})
            if (!std::isfinite(value) || std::abs(value) > 1000000)
                fail("invalid joint transform");
        for (const auto value : joint.inverseBind)
            if (!std::isfinite(value) || std::abs(value) > 1000000)
                fail("invalid inverse bind matrix");
    }
    for (const auto &influence : mesh.skin) {
        float totalWeight = 0;
        for (std::size_t i = 0; i < influence.weights.size(); ++i) {
            const auto weight = influence.weights[i];
            if (!std::isfinite(weight) || weight < 0 || weight > 1 ||
                influence.joints[i] >= mesh.skeleton.size())
                fail("invalid skin joint index or weight");
            totalWeight += weight;
        }
        if (!std::isfinite(totalWeight) || std::abs(totalWeight - 1) > .001f)
            fail("skin weights must sum to one");
    }
    std::size_t totalKeys = 0;
    std::vector<std::string> clipNames;
    for (const auto &clip : mesh.animations) {
        if (clip.name.empty() || clip.name.size() > 256 || !std::isfinite(clip.duration) ||
            clip.duration <= 0 || clip.duration > 3600 || clip.channels.empty() ||
            clip.channels.size() > maxJoints * 3 ||
            std::find(clipNames.begin(), clipNames.end(), clip.name) != clipNames.end())
            fail("invalid animation clip metadata");
        clipNames.push_back(clip.name);
        for (const auto &channel : clip.channels) {
            if (channel.joint >= mesh.skeleton.size() || channel.keys.empty() ||
                channel.keys.size() > maxAnimationKeys - totalKeys)
                fail("invalid/bounded animation channel");
            totalKeys += channel.keys.size();
            float previous = -1;
            for (const auto &key : channel.keys) {
                if (!std::isfinite(key.time) || key.time < 0 || key.time > clip.duration ||
                    key.time <= previous)
                    fail("animation key times must increase within the clip");
                previous = key.time;
                for (const auto value : key.value)
                    if (!std::isfinite(value) || std::abs(value) > 1000000)
                        fail("invalid animation key value");
                if (channel.path == AnimationPath::Rotation) {
                    const float length = key.value[0] * key.value[0] + key.value[1] * key.value[1] +
                                         key.value[2] * key.value[2] + key.value[3] * key.value[3];
                    if (length < .99f || length > 1.01f)
                        fail("animation quaternion must be normalized");
                }
            }
        }
    }
}
std::vector<std::uint8_t> encode(const Mesh &mesh) {
    validate(mesh);
    std::vector<std::uint8_t> bytes{'F', 'P', 'S', 'M', 'E', 'S', 'H', '2'};
    word(bytes, static_cast<std::uint32_t>(mesh.vertices.size()));
    word(bytes, static_cast<std::uint32_t>(mesh.indices.size()));
    for (const auto value : {mesh.authoredSize.x, mesh.authoredSize.y, mesh.authoredSize.z})
        word(bytes, std::bit_cast<std::uint32_t>(value));
    for (const auto &vertex : mesh.vertices) {
        for (const auto value :
             {vertex.position.x, vertex.position.y, vertex.position.z, vertex.normal.x,
              vertex.normal.y, vertex.normal.z, vertex.uv[0], vertex.uv[1]})
            word(bytes, std::bit_cast<std::uint32_t>(value));
    }
    for (const auto index : mesh.indices)
        word(bytes, index);
    for (const auto value : mesh.meshBindInverse)
        word(bytes, std::bit_cast<std::uint32_t>(value));
    word(bytes, static_cast<std::uint32_t>(mesh.skeleton.size()));
    for (const auto &joint : mesh.skeleton) {
        word(bytes, static_cast<std::uint32_t>(joint.name.size()));
        bytes.insert(bytes.end(), joint.name.begin(), joint.name.end());
        word(bytes, static_cast<std::uint32_t>(joint.parent + 1));
        for (const auto value : {joint.translation.x, joint.translation.y, joint.translation.z})
            word(bytes, std::bit_cast<std::uint32_t>(value));
        for (const auto value : joint.rotation)
            word(bytes, std::bit_cast<std::uint32_t>(value));
        for (const auto value : {joint.scale.x, joint.scale.y, joint.scale.z})
            word(bytes, std::bit_cast<std::uint32_t>(value));
        for (const auto value : joint.inverseBind)
            word(bytes, std::bit_cast<std::uint32_t>(value));
    }
    word(bytes, static_cast<std::uint32_t>(mesh.skin.size()));
    for (const auto &influence : mesh.skin) {
        for (const auto joint : influence.joints)
            word(bytes, joint);
        for (const auto weight : influence.weights)
            word(bytes, std::bit_cast<std::uint32_t>(weight));
    }
    word(bytes, static_cast<std::uint32_t>(mesh.animations.size()));
    for (const auto &clip : mesh.animations) {
        word(bytes, static_cast<std::uint32_t>(clip.name.size()));
        bytes.insert(bytes.end(), clip.name.begin(), clip.name.end());
        word(bytes, std::bit_cast<std::uint32_t>(clip.duration));
        word(bytes, static_cast<std::uint32_t>(clip.channels.size()));
        for (const auto &channel : clip.channels) {
            word(bytes, channel.joint);
            word(bytes, static_cast<std::uint32_t>(channel.path));
            word(bytes, static_cast<std::uint32_t>(channel.interpolation));
            word(bytes, static_cast<std::uint32_t>(channel.keys.size()));
            for (const auto &key : channel.keys) {
                word(bytes, std::bit_cast<std::uint32_t>(key.time));
                for (const auto value : key.value)
                    word(bytes, std::bit_cast<std::uint32_t>(value));
            }
        }
    }
    if (bytes.size() > maxBytes)
        fail("cooked mesh exceeds 32 MiB limit");
    return bytes;
}
Mesh decode(const std::vector<std::uint8_t> &bytes) {
    const std::string magic1 = "FPSMESH1";
    const std::string magic2 = "FPSMESH2";
    const bool version2 =
        bytes.size() >= 8 && std::equal(magic2.begin(), magic2.end(), bytes.begin());
    if (bytes.size() < 28 ||
        (!version2 && !std::equal(magic1.begin(), magic1.end(), bytes.begin())))
        fail("unknown cooked mesh version/header");
    std::size_t offset = 8;
    const auto vertices = word(bytes, offset);
    const auto indices = word(bytes, offset);
    if (vertices == 0 || vertices > maxVertices || indices == 0 || indices > maxIndices ||
        bytes.size() <
            28 + static_cast<std::size_t>(vertices) * 32 + static_cast<std::size_t>(indices) * 4)
        fail("invalid cooked mesh counts/size");
    Mesh mesh;
    mesh.authoredSize = {number(bytes, offset), number(bytes, offset), number(bytes, offset)};
    mesh.vertices.resize(vertices);
    for (auto &vertex : mesh.vertices) {
        vertex.position = {number(bytes, offset), number(bytes, offset), number(bytes, offset)};
        vertex.normal = {number(bytes, offset), number(bytes, offset), number(bytes, offset)};
        vertex.uv = {number(bytes, offset), number(bytes, offset)};
    }
    mesh.indices.resize(indices);
    for (auto &index : mesh.indices)
        index = word(bytes, offset);
    if (version2) {
        for (auto &value : mesh.meshBindInverse)
            value = number(bytes, offset);
        const auto joints = word(bytes, offset);
        if (joints > maxJoints)
            fail("too many cooked skeleton joints");
        mesh.skeleton.resize(joints);
        for (auto &joint : mesh.skeleton) {
            const auto nameLength = word(bytes, offset);
            if (!nameLength || nameLength > 256 || offset > bytes.size() ||
                bytes.size() - offset < nameLength)
                fail("invalid cooked joint name");
            joint.name.assign(reinterpret_cast<const char *>(bytes.data() + offset), nameLength);
            offset += nameLength;
            joint.parent = static_cast<std::int32_t>(word(bytes, offset)) - 1;
            joint.translation = {number(bytes, offset), number(bytes, offset),
                                 number(bytes, offset)};
            for (auto &value : joint.rotation)
                value = number(bytes, offset);
            joint.scale = {number(bytes, offset), number(bytes, offset), number(bytes, offset)};
            for (auto &value : joint.inverseBind)
                value = number(bytes, offset);
        }
        const auto skinCount = word(bytes, offset);
        if (skinCount > maxVertices || (joints && skinCount != vertices) || (!joints && skinCount))
            fail("invalid cooked skin influence count");
        mesh.skin.resize(skinCount);
        for (auto &influence : mesh.skin) {
            for (auto &joint : influence.joints) {
                const auto value = word(bytes, offset);
                if (value > std::numeric_limits<std::uint16_t>::max())
                    fail("cooked skin joint index exceeds limit");
                joint = static_cast<std::uint16_t>(value);
            }
            for (auto &weight : influence.weights)
                weight = number(bytes, offset);
        }
        const auto clips = word(bytes, offset);
        if (clips > maxClips)
            fail("too many cooked animation clips");
        mesh.animations.resize(clips);
        std::size_t keyCount = 0;
        for (auto &clip : mesh.animations) {
            const auto nameLength = word(bytes, offset);
            if (!nameLength || nameLength > 256 || offset > bytes.size() ||
                bytes.size() - offset < nameLength)
                fail("invalid cooked clip name");
            clip.name.assign(reinterpret_cast<const char *>(bytes.data() + offset), nameLength);
            offset += nameLength;
            clip.duration = number(bytes, offset);
            const auto channels = word(bytes, offset);
            if (channels > maxJoints * 3)
                fail("too many cooked animation channels");
            clip.channels.resize(channels);
            for (auto &channel : clip.channels) {
                channel.joint = static_cast<std::uint16_t>(word(bytes, offset));
                const auto path = word(bytes, offset);
                const auto interpolation = word(bytes, offset);
                if (path > static_cast<std::uint32_t>(AnimationPath::Scale) || interpolation > 1)
                    fail("unknown cooked animation channel type");
                channel.path = static_cast<AnimationPath>(path);
                channel.interpolation = static_cast<AnimationInterpolation>(interpolation);
                const auto keys = word(bytes, offset);
                if (keys > maxAnimationKeys - keyCount)
                    fail("too many cooked animation keys");
                keyCount += keys;
                channel.keys.resize(keys);
                for (auto &key : channel.keys) {
                    key.time = number(bytes, offset);
                    for (auto &value : key.value)
                        value = number(bytes, offset);
                }
            }
        }
    }
    if (offset != bytes.size())
        fail("unexpected trailing cooked mesh data");
    validate(mesh);
    return mesh;
}
core::Vec3 subtract(core::Vec3 a, core::Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
core::Vec3 cross(core::Vec3 a, core::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
// Face normal of a triangle, or nothing for zero-area slivers. Exported art routinely contains a
// few collapsed triangles; they contribute no pixels, so the importer drops them instead of
// rejecting the asset. Non-finite positions still fail.
std::optional<core::Vec3> faceNormal(const std::array<MeshVertex, 3> &corners) {
    const auto n = cross(subtract(corners[1].position, corners[0].position),
                         subtract(corners[2].position, corners[0].position));
    const float length = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    if (!std::isfinite(length))
        fail("non-finite triangle");
    if (length < 1e-12f)
        return std::nullopt;
    return core::Vec3{n.x / length, n.y / length, n.z / length};
}
// Authored NORMAL when present and usable (smooth shading), otherwise the face normal.
core::Vec3 vertexNormal(const cgltf_accessor *normals, cgltf_size index, core::Vec3 face) {
    float value[3]{};
    if (!normals || index >= normals->count || !cgltf_accessor_read_float(normals, index, value, 3))
        return face;
    const float length = std::sqrt(value[0] * value[0] + value[1] * value[1] + value[2] * value[2]);
    if (!std::isfinite(length) || length < 1e-6f)
        return face;
    return {value[0] / length, value[1] / length, value[2] / length};
}
Mesh sourceMesh(const std::filesystem::path &root, const std::filesystem::path &relative,
                const std::vector<std::uint8_t> &bytes) {
    cgltf_options options{};
    cgltf_data *parsed = nullptr;
    if (cgltf_parse(&options, bytes.data(), bytes.size(), &parsed) != cgltf_result_success)
        fail("invalid glTF/GLB document");
    std::unique_ptr<cgltf_data, decltype(&cgltf_free)> data(parsed, cgltf_free);
    if (data->nodes_count > 4096 || data->buffers_count > 64 || data->accessors_count > 8192 ||
        data->skins_count > 1 || data->animations_count > maxClips ||
        data->extensions_required_count)
        fail("unsupported skin count, required extension or document limits");
    std::vector<std::vector<std::uint8_t>> external(data->buffers_count);
    std::vector<std::filesystem::path> sourceDependencies;
    std::size_t total = bytes.size();
    for (std::size_t i = 0; i < data->buffers_count; ++i) {
        auto &buffer = data->buffers[i];
        if (buffer.size > maxBytes)
            fail("buffer exceeds 32 MiB limit");
        if (!buffer.uri) {
            if (i != 0 || buffer.size > data->bin_size)
                fail("missing/truncated GLB binary buffer");
            buffer.data = const_cast<void *>(data->bin);
        } else {
            const std::string uri(buffer.uri);
            if (uri.find_first_of(":%?#\\") != std::string::npos)
                fail("data/remote/encoded buffer URIs unsupported; export GLB instead");
            std::u8string uri8;
            uri8.reserve(uri.size());
            for (const auto character : uri)
                uri8.push_back(static_cast<char8_t>(character));
            auto dependency =
                (relative.parent_path() / std::filesystem::path(uri8)).lexically_normal();
            const auto dependencyPath = resolve(root, dependency);
            dependency = dependency.lexically_normal();
            if (dependency.is_absolute() || dependency.has_root_path() ||
                std::any_of(dependency.begin(), dependency.end(),
                            [](const auto &part) { return part == ".."; }))
                fail("external buffer reference is not project-relative");
            sourceDependencies.push_back(std::move(dependency));
            external[i] = read(dependencyPath);
            total += external[i].size();
            if (total > maxBytes || external[i].size() < buffer.size)
                fail("aggregate buffer limit or truncated external buffer");
            buffer.data = external[i].data();
        }
        buffer.data_free_method = cgltf_data_free_method_none;
    }
    for (std::size_t i = 0; i < data->accessors_count; ++i) {
        const auto &accessor = data->accessors[i];
        if (accessor.is_sparse || accessor.count > maxIndices)
            fail("sparse/oversized accessor unsupported");
    }
    for (std::size_t i = 0; i < data->buffer_views_count; ++i) {
        if (data->buffer_views[i].has_meshopt_compression)
            fail("compressed buffer views unsupported");
    }
    if (cgltf_validate(data.get()) != cgltf_result_success)
        fail("invalid accessor/buffer/node data");
    Mesh mesh;
    mesh.sourceDependencies = std::move(sourceDependencies);
    if (data->skins_count) {
        const auto *skin = &data->skins[0];
        if (!skin->joints_count || skin->joints_count > maxJoints)
            fail("skin joint count must be between 1 and 256");
        std::vector<const cgltf_node *> jointNodes;
        std::vector<const cgltf_node *> pending;
        const auto includeJoint = [&](const auto &self, const cgltf_node *node) -> void {
            if (!node || std::find(pending.begin(), pending.end(), node) != pending.end())
                return;
            if (node->parent)
                self(self, node->parent);
            pending.push_back(node);
        };
        for (std::size_t i = 0; i < skin->joints_count; ++i)
            includeJoint(includeJoint, skin->joints[i]);
        if (pending.size() > maxJoints)
            fail("skin hierarchy exceeds 256 relevant nodes");
        std::vector<std::pair<const cgltf_node *, std::uint16_t>> nodeToJoint;
        for (const auto *node : pending) {
            if (node->has_matrix)
                fail("matrix-authored skeletal nodes are unsupported; use TRS transforms");
            SkeletonJoint joint;
            joint.name =
                node->name ? node->name : ("joint_" + std::to_string(mesh.skeleton.size()));
            joint.translation = {node->translation[0], node->translation[1], node->translation[2]};
            std::copy(std::begin(node->rotation), std::end(node->rotation), joint.rotation.begin());
            joint.scale = {node->scale[0], node->scale[1], node->scale[2]};
            if (node->parent) {
                const auto parent =
                    std::find_if(nodeToJoint.begin(), nodeToJoint.end(),
                                 [&](const auto &entry) { return entry.first == node->parent; });
                if (parent == nodeToJoint.end())
                    fail("could not retain skeletal parent hierarchy");
                joint.parent = parent->second;
            }
            nodeToJoint.emplace_back(node, static_cast<std::uint16_t>(mesh.skeleton.size()));
            mesh.skeleton.push_back(std::move(joint));
        }
        std::vector<std::uint16_t> skinJointMap(skin->joints_count);
        for (std::size_t i = 0; i < skin->joints_count; ++i) {
            const auto found =
                std::find_if(nodeToJoint.begin(), nodeToJoint.end(),
                             [&](const auto &entry) { return entry.first == skin->joints[i]; });
            if (found == nodeToJoint.end())
                fail("skin joint is missing from retained hierarchy");
            skinJointMap[i] = found->second;
            if (skin->inverse_bind_matrices) {
                float matrix[16]{};
                if (skin->inverse_bind_matrices->type != cgltf_type_mat4 ||
                    i >= skin->inverse_bind_matrices->count ||
                    !cgltf_accessor_read_float(skin->inverse_bind_matrices, i, matrix, 16))
                    fail("invalid inverse bind matrix accessor");
                std::copy(std::begin(matrix), std::end(matrix),
                          mesh.skeleton[found->second].inverseBind.begin());
            } else {
                mesh.skeleton[found->second].inverseBind = {1, 0, 0, 0, 0, 1, 0, 0,
                                                            0, 0, 1, 0, 0, 0, 0, 1};
            }
        }
        const auto *active =
            data->scene ? data->scene : (data->scenes_count ? &data->scenes[0] : nullptr);
        const cgltf_node *meshNode = nullptr;
        for (std::size_t n = 0; n < data->nodes_count; ++n) {
            const auto &node = data->nodes[n];
            if (!node.mesh)
                continue;
            const cgltf_node *ancestor = &node;
            std::size_t depth = 0;
            while (ancestor->parent) {
                if (++depth >= data->nodes_count)
                    fail("node hierarchy cycle");
                ancestor = ancestor->parent;
            }
            if (active && std::find(active->nodes, active->nodes + active->nodes_count, ancestor) ==
                              active->nodes + active->nodes_count)
                continue;
            if (node.skin != skin)
                fail("mixed static/skinned or multiple-skin mesh nodes are unsupported");
            if (meshNode)
                fail("one skinned mesh node is supported per imported asset");
            meshNode = &node;
        }
        if (!meshNode)
            fail("active scene contains no mesh node using its skin");
        float meshWorld[16]{};
        cgltf_node_transform_world(meshNode, meshWorld);
        // Invert the affine mesh-node transform with Gauss-Jordan elimination.
        float augmented[4][8]{};
        for (int row = 0; row < 4; ++row) {
            for (int column = 0; column < 4; ++column)
                augmented[row][column] = meshWorld[column * 4 + row];
            augmented[row][row + 4] = 1;
        }
        for (int column = 0; column < 4; ++column) {
            int pivot = column;
            for (int row = column + 1; row < 4; ++row)
                if (std::abs(augmented[row][column]) > std::abs(augmented[pivot][column]))
                    pivot = row;
            if (!std::isfinite(augmented[pivot][column]) ||
                std::abs(augmented[pivot][column]) < 1e-8f)
                fail("skinned mesh node transform is singular");
            if (pivot != column)
                for (int i = 0; i < 8; ++i)
                    std::swap(augmented[pivot][i], augmented[column][i]);
            const auto divisor = augmented[column][column];
            for (auto &value : augmented[column])
                value /= divisor;
            for (int row = 0; row < 4; ++row) {
                if (row == column)
                    continue;
                const auto factor = augmented[row][column];
                for (int i = 0; i < 8; ++i)
                    augmented[row][i] -= factor * augmented[column][i];
            }
        }
        for (int row = 0; row < 4; ++row)
            for (int column = 0; column < 4; ++column)
                mesh.meshBindInverse[column * 4 + row] = augmented[row][column + 4];

        for (std::size_t p = 0; p < meshNode->mesh->primitives_count; ++p) {
            const auto &primitive = meshNode->mesh->primitives[p];
            if (primitive.type != cgltf_primitive_type_triangles || primitive.targets_count ||
                primitive.has_draco_mesh_compression)
                fail("only uncompressed skinned triangle primitives are supported");
            const cgltf_accessor *positions = nullptr;
            const cgltf_accessor *uvs = nullptr;
            const cgltf_accessor *normals = nullptr;
            const cgltf_accessor *joints = nullptr;
            const cgltf_accessor *weights = nullptr;
            for (std::size_t a = 0; a < primitive.attributes_count; ++a) {
                const auto &attribute = primitive.attributes[a];
                if (attribute.type == cgltf_attribute_type_position)
                    positions = attribute.data;
                else if (attribute.type == cgltf_attribute_type_texcoord && attribute.index == 0)
                    uvs = attribute.data;
                else if (attribute.type == cgltf_attribute_type_normal)
                    normals = attribute.data->type == cgltf_type_vec3 ? attribute.data : nullptr;
                else if (attribute.type == cgltf_attribute_type_joints && attribute.index == 0)
                    joints = attribute.data;
                else if (attribute.type == cgltf_attribute_type_weights && attribute.index == 0)
                    weights = attribute.data;
                else if ((attribute.type == cgltf_attribute_type_joints ||
                          attribute.type == cgltf_attribute_type_weights) &&
                         attribute.index > 0)
                    fail("only JOINTS_0 and WEIGHTS_0 are supported");
            }
            if (!positions || positions->type != cgltf_type_vec3 || !joints || !weights ||
                joints->type != cgltf_type_vec4 || weights->type != cgltf_type_vec4 ||
                joints->count != positions->count || weights->count != positions->count)
                fail("skinned triangle requires matching POSITION, JOINTS_0 and WEIGHTS_0");
            if (joints->normalized ||
                (joints->component_type != cgltf_component_type_r_8u &&
                 joints->component_type != cgltf_component_type_r_16u) ||
                (weights->component_type != cgltf_component_type_r_32f &&
                 ((weights->component_type != cgltf_component_type_r_8u &&
                   weights->component_type != cgltf_component_type_r_16u) ||
                  !weights->normalized)))
                fail("JOINTS_0 must use unsigned byte/short and WEIGHTS_0 float or normalized "
                     "byte/short");
            const auto count = primitive.indices ? primitive.indices->count : positions->count;
            if (count % 3 || count > maxIndices - mesh.indices.size() ||
                count > maxVertices - mesh.vertices.size())
                fail("skinned triangle geometry exceeds vertex/index limits");
            for (std::size_t triangle = 0; triangle < count; triangle += 3) {
                std::array<MeshVertex, 3> vertices{};
                std::array<SkinInfluence, 3> influences{};
                std::array<cgltf_size, 3> sourceIndex{};
                for (std::size_t corner = 0; corner < 3; ++corner) {
                    const auto index =
                        primitive.indices
                            ? cgltf_accessor_read_index(primitive.indices, triangle + corner)
                            : triangle + corner;
                    if (index >= positions->count)
                        fail("skinned index outside POSITION accessor");
                    sourceIndex[corner] = index;
                    float position[3]{};
                    std::uint32_t jointIndices[4]{};
                    float jointWeights[4]{};
                    if (!cgltf_accessor_read_float(positions, index, position, 3) ||
                        !cgltf_accessor_read_uint(joints, index, jointIndices, 4) ||
                        !cgltf_accessor_read_float(weights, index, jointWeights, 4))
                        fail("unreadable skinned vertex accessor");
                    auto &vertex = vertices[corner];
                    vertex.position = {position[0], position[1], position[2]};
                    if (uvs && (index >= uvs->count ||
                                !cgltf_accessor_read_float(uvs, index, vertex.uv.data(), 2)))
                        fail("invalid skinned texture coordinate accessor");
                    float sum = 0;
                    for (std::size_t i = 0; i < 4; ++i) {
                        if (jointIndices[i] >= skinJointMap.size() ||
                            !std::isfinite(jointWeights[i]) || jointWeights[i] < 0)
                            fail("invalid JOINTS_0 index or WEIGHTS_0 value");
                        influences[corner].joints[i] = skinJointMap[jointIndices[i]];
                        influences[corner].weights[i] = jointWeights[i];
                        sum += jointWeights[i];
                    }
                    if (!std::isfinite(sum) || sum < 1e-8f)
                        fail("vertex skin weights must have a positive sum");
                    for (auto &weight : influences[corner].weights)
                        weight /= sum;
                }
                const auto face = faceNormal(vertices);
                if (!face)
                    continue;
                for (std::size_t corner = 0; corner < 3; ++corner) {
                    // Skinned normals stay in mesh-bind space, like positions.
                    vertices[corner].normal = vertexNormal(normals, sourceIndex[corner], *face);
                    mesh.indices.push_back(static_cast<std::uint32_t>(mesh.vertices.size()));
                    mesh.vertices.push_back(vertices[corner]);
                    mesh.skin.push_back(influences[corner]);
                }
            }
        }
        if (mesh.vertices.empty())
            fail("skinned mesh contains no triangle geometry");
        core::Vec3 minimum = mesh.vertices.front().position, maximum = minimum;
        for (const auto &vertex : mesh.vertices) {
            minimum = {std::min(minimum.x, vertex.position.x),
                       std::min(minimum.y, vertex.position.y),
                       std::min(minimum.z, vertex.position.z)};
            maximum = {std::max(maximum.x, vertex.position.x),
                       std::max(maximum.y, vertex.position.y),
                       std::max(maximum.z, vertex.position.z)};
        }
        mesh.authoredSize = {std::max(.01f, maximum.x - minimum.x),
                             std::max(.01f, maximum.y - minimum.y),
                             std::max(.01f, maximum.z - minimum.z)};
        for (std::size_t a = 0; a < data->animations_count; ++a) {
            const auto &source = data->animations[a];
            AnimationClip clip;
            clip.name = source.name ? source.name : ("Animation " + std::to_string(a + 1));
            for (std::size_t c = 0; c < source.channels_count; ++c) {
                const auto &sourceChannel = source.channels[c];
                if (!sourceChannel.sampler || !sourceChannel.target_node)
                    fail("animation channel is missing a target or sampler");
                if (sourceChannel.target_path == cgltf_animation_path_type_weights ||
                    sourceChannel.sampler->interpolation == cgltf_interpolation_type_cubic_spline)
                    fail("morph-weight and cubic-spline animation are unsupported");
                const auto joint =
                    std::find_if(nodeToJoint.begin(), nodeToJoint.end(), [&](const auto &entry) {
                        return entry.first == sourceChannel.target_node;
                    });
                if (joint == nodeToJoint.end())
                    fail("animation targets a node outside the retained skeleton hierarchy");
                AnimationChannel channel;
                channel.joint = joint->second;
                switch (sourceChannel.target_path) {
                case cgltf_animation_path_type_translation:
                    channel.path = AnimationPath::Translation;
                    break;
                case cgltf_animation_path_type_rotation:
                    channel.path = AnimationPath::Rotation;
                    break;
                case cgltf_animation_path_type_scale:
                    channel.path = AnimationPath::Scale;
                    break;
                default:
                    fail("unsupported animation target path");
                }
                if (sourceChannel.sampler->interpolation == cgltf_interpolation_type_step)
                    channel.interpolation = AnimationInterpolation::Step;
                else if (sourceChannel.sampler->interpolation != cgltf_interpolation_type_linear)
                    fail("unsupported animation interpolation mode");
                const auto *times = sourceChannel.sampler->input;
                const auto *values = sourceChannel.sampler->output;
                const std::size_t elementSize = channel.path == AnimationPath::Rotation ? 4 : 3;
                if (!times || !values || times->type != cgltf_type_scalar ||
                    values->count != times->count ||
                    values->type != (elementSize == 4 ? cgltf_type_vec4 : cgltf_type_vec3) ||
                    !times->count || times->count > maxAnimationKeys)
                    fail("invalid animation input/output accessor");
                for (std::size_t k = 0; k < times->count; ++k) {
                    AnimationKeyframe key;
                    float time = 0;
                    if (!cgltf_accessor_read_float(times, k, &time, 1) ||
                        !cgltf_accessor_read_float(values, k, key.value.data(), elementSize))
                        fail("unreadable animation sampler data");
                    key.time = time;
                    if (channel.path == AnimationPath::Rotation) {
                        const float length =
                            std::sqrt(key.value[0] * key.value[0] + key.value[1] * key.value[1] +
                                      key.value[2] * key.value[2] + key.value[3] * key.value[3]);
                        if (!std::isfinite(length) || length < 1e-8f)
                            fail("invalid animation quaternion");
                        for (auto &component : key.value)
                            component /= length;
                    }
                    clip.duration = std::max(clip.duration, time);
                    channel.keys.push_back(key);
                }
                clip.channels.push_back(std::move(channel));
            }
            if (!clip.channels.empty())
                mesh.animations.push_back(std::move(clip));
        }
        validate(mesh);
        return mesh;
    }
    // Skinless node animations (e.g. a prop lid opening) are not supported by the static path;
    // the mesh imports in its authored rest pose and those clips are ignored.
    // Bake each mesh node in the active scene (or the sole root hierarchy when no scene is
    // declared).
    for (std::size_t n = 0; n < data->nodes_count; ++n) {
        const auto &node = data->nodes[n];
        const cgltf_node *ancestor = &node;
        std::size_t depth = 0;
        while (ancestor->parent) {
            if (++depth >= data->nodes_count)
                fail("node hierarchy cycle");
            ancestor = ancestor->parent;
        }
        const auto *active =
            data->scene ? data->scene : (data->scenes_count ? &data->scenes[0] : nullptr);
        if (active && std::find(active->nodes, active->nodes + active->nodes_count, ancestor) ==
                          active->nodes + active->nodes_count)
            continue;
        if (!node.mesh)
            continue;
        float matrix[16]{};
        cgltf_node_transform_world(&node, matrix);
        for (const auto value : matrix)
            if (!std::isfinite(value))
                fail("non-finite node transform");
        for (std::size_t p = 0; p < node.mesh->primitives_count; ++p) {
            const auto &primitive = node.mesh->primitives[p];
            if (primitive.type != cgltf_primitive_type_triangles || primitive.targets_count ||
                primitive.has_draco_mesh_compression)
                fail("only uncompressed static triangle primitives are supported");
            const cgltf_accessor *positions = nullptr;
            const cgltf_accessor *uvs = nullptr;
            const cgltf_accessor *normals = nullptr;
            for (std::size_t a = 0; a < primitive.attributes_count; ++a) {
                const auto &attribute = primitive.attributes[a];
                if (attribute.type == cgltf_attribute_type_position)
                    positions = attribute.data;
                if (attribute.type == cgltf_attribute_type_texcoord && attribute.index == 0)
                    uvs = attribute.data;
                if (attribute.type == cgltf_attribute_type_normal &&
                    attribute.data->type == cgltf_type_vec3)
                    normals = attribute.data;
            }
            if (!positions || positions->type != cgltf_type_vec3)
                fail("triangle mesh requires POSITION vec3");
            const auto count = primitive.indices ? primitive.indices->count : positions->count;
            if (count % 3 || count > maxVertices - mesh.vertices.size() ||
                count > maxIndices - mesh.indices.size())
                fail("triangle geometry limit/count");
            if (primitive.indices && primitive.indices->type != cgltf_type_scalar)
                fail("indices must be scalar");
            // Normals use the inverse-transpose of the node basis (cofactor matrix with the sign of
            // the determinant) so non-uniform node scale keeps them perpendicular to the surface.
            const core::Vec3 c0{matrix[0], matrix[1], matrix[2]};
            const core::Vec3 c1{matrix[4], matrix[5], matrix[6]};
            const core::Vec3 c2{matrix[8], matrix[9], matrix[10]};
            const auto k0 = cross(c1, c2);
            const auto k1 = cross(c2, c0);
            const auto k2 = cross(c0, c1);
            const float orientation = c0.x * k0.x + c0.y * k0.y + c0.z * k0.z < 0 ? -1.f : 1.f;
            const auto transformNormal = [&](core::Vec3 n, core::Vec3 fallback) {
                const core::Vec3 t{(n.x * k0.x + n.y * k1.x + n.z * k2.x) * orientation,
                                   (n.x * k0.y + n.y * k1.y + n.z * k2.y) * orientation,
                                   (n.x * k0.z + n.y * k1.z + n.z * k2.z) * orientation};
                const float length = std::sqrt(t.x * t.x + t.y * t.y + t.z * t.z);
                return std::isfinite(length) && length > 1e-12f
                           ? core::Vec3{t.x / length, t.y / length, t.z / length}
                           : fallback;
            };
            for (std::size_t triangle = 0; triangle < count; triangle += 3) {
                std::array<MeshVertex, 3> vertices{};
                std::array<cgltf_size, 3> sourceIndex{};
                for (std::size_t corner = 0; corner < 3; ++corner) {
                    const auto index =
                        primitive.indices
                            ? cgltf_accessor_read_index(primitive.indices, triangle + corner)
                            : triangle + corner;
                    if (index >= positions->count)
                        fail("index outside POSITION accessor");
                    sourceIndex[corner] = index;
                    float position[3]{};
                    if (!cgltf_accessor_read_float(positions, index, position, 3))
                        fail("unreadable position accessor");
                    auto &v = vertices[corner];
                    v.position = {matrix[0] * position[0] + matrix[4] * position[1] +
                                      matrix[8] * position[2] + matrix[12],
                                  matrix[1] * position[0] + matrix[5] * position[1] +
                                      matrix[9] * position[2] + matrix[13],
                                  matrix[2] * position[0] + matrix[6] * position[1] +
                                      matrix[10] * position[2] + matrix[14]};
                    if (uvs && (index >= uvs->count ||
                                !cgltf_accessor_read_float(uvs, index, v.uv.data(), 2)))
                        fail("invalid texture coordinate accessor");
                }
                const auto face = faceNormal(vertices);
                if (!face)
                    continue;
                for (std::size_t corner = 0; corner < 3; ++corner) {
                    auto &vertex = vertices[corner];
                    // vertices hold world positions, so the face normal is already in world space.
                    vertex.normal =
                        normals ? transformNormal(vertexNormal(normals, sourceIndex[corner], *face),
                                                  *face)
                                : *face;
                    mesh.indices.push_back(static_cast<std::uint32_t>(mesh.vertices.size()));
                    mesh.vertices.push_back(vertex);
                }
            }
        }
    }
    if (mesh.vertices.empty())
        fail("active scene contains no triangle meshes");
    core::Vec3 minimum = mesh.vertices.front().position, maximum = minimum;
    for (const auto &v : mesh.vertices) {
        minimum = {std::min(minimum.x, v.position.x), std::min(minimum.y, v.position.y),
                   std::min(minimum.z, v.position.z)};
        maximum = {std::max(maximum.x, v.position.x), std::max(maximum.y, v.position.y),
                   std::max(maximum.z, v.position.z)};
    }
    mesh.authoredSize = {std::max(.01f, maximum.x - minimum.x),
                         std::max(.01f, maximum.y - minimum.y),
                         std::max(.01f, maximum.z - minimum.z)};
    const core::Vec3 center{(minimum.x + maximum.x) * .5f, (minimum.y + maximum.y) * .5f,
                            (minimum.z + maximum.z) * .5f};
    for (auto &v : mesh.vertices)
        v.position = {(v.position.x - center.x) / mesh.authoredSize.x,
                      (v.position.y - center.y) / mesh.authoredSize.y,
                      (v.position.z - center.z) / mesh.authoredSize.z};
    validate(mesh);
    return mesh;
}

struct SourceMaterial {
    std::array<float, 4> factor{.85f, .85f, .9f, 1};
    std::filesystem::path texture;
    // Full metallic-roughness material (ADR 0054); paths are source-root relative.
    std::filesystem::path normalTexture;
    std::filesystem::path metallicRoughnessTexture;
    std::filesystem::path occlusionTexture;
    std::filesystem::path emissiveTexture;
    float normalScale = 1;
    float roughness = 1;
    float metallic = 1;
    float occlusionStrength = 1;
    std::array<float, 3> emissive{0, 0, 0};
    int alphaMode = 0;
    float alphaCutoff = .5f;
    bool doubleSided = false;
    bool present = false;
    bool sameSurface(const SourceMaterial &other) const {
        return factor == other.factor && texture == other.texture &&
               normalTexture == other.normalTexture &&
               metallicRoughnessTexture == other.metallicRoughnessTexture &&
               occlusionTexture == other.occlusionTexture &&
               emissiveTexture == other.emissiveTexture && normalScale == other.normalScale &&
               roughness == other.roughness && metallic == other.metallic &&
               occlusionStrength == other.occlusionStrength && emissive == other.emissive &&
               alphaMode == other.alphaMode && alphaCutoff == other.alphaCutoff &&
               doubleSided == other.doubleSided;
    }
};

SourceMaterial sourceMaterial(const std::filesystem::path &root,
                              const std::filesystem::path &relative,
                              const std::vector<std::uint8_t> &bytes) {
    cgltf_options options{};
    cgltf_data *parsed = nullptr;
    if (cgltf_parse(&options, bytes.data(), bytes.size(), &parsed) != cgltf_result_success)
        fail("invalid glTF/GLB document while reading material");
    std::unique_ptr<cgltf_data, decltype(&cgltf_free)> data(parsed, cgltf_free);
    // External image on TEXCOORD_0 without a transform, confined to the source root.
    const auto texturePath = [&](const cgltf_texture_view &view,
                                 const char *slot) -> std::filesystem::path {
        if (!view.texture)
            return {};
        if (view.texcoord != 0 || view.has_transform || !view.texture->image ||
            !view.texture->image->uri)
            fail(std::string(slot) +
                 " texture must be an external image using TEXCOORD_0; embedded images and "
                 "texture transforms are unsupported");
        const std::string uri(view.texture->image->uri);
        if (uri.find_first_of(":%?#\\") != std::string::npos)
            fail("encoded/remote material image URIs are unsupported");
        std::u8string encoded;
        encoded.reserve(uri.size());
        for (const auto character : uri)
            encoded.push_back(static_cast<char8_t>(character));
        const auto resolved =
            resolve(root, relative.parent_path() / std::filesystem::path(encoded));
        return resolved.lexically_relative(std::filesystem::canonical(root));
    };
    const auto unit = [](float value, const char *field) {
        if (!std::isfinite(value) || value < 0 || value > 1)
            fail(std::string("invalid glTF ") + field);
        return value;
    };
    SourceMaterial result;
    bool materialSeen = false;
    for (std::size_t n = 0; n < data->nodes_count; ++n) {
        const auto &node = data->nodes[n];
        if (!node.mesh)
            continue;
        const cgltf_node *ancestor = &node;
        std::size_t depth = 0;
        while (ancestor->parent) {
            if (++depth >= data->nodes_count)
                fail("node hierarchy cycle");
            ancestor = ancestor->parent;
        }
        const auto *active =
            data->scene ? data->scene : (data->scenes_count ? &data->scenes[0] : nullptr);
        if (active && std::find(active->nodes, active->nodes + active->nodes_count, ancestor) ==
                          active->nodes + active->nodes_count)
            continue;
        for (std::size_t p = 0; p < node.mesh->primitives_count; ++p) {
            const auto *material = node.mesh->primitives[p].material;
            SourceMaterial current;
            if (material) {
                current.present = true;
                current.factor = {1, 1, 1, 1};
                if (material->has_pbr_specular_glossiness || material->has_clearcoat ||
                    material->has_transmission || material->has_volume || material->has_sheen ||
                    material->has_iridescence || material->has_diffuse_transmission ||
                    material->has_anisotropy || material->has_dispersion ||
                    material->has_specular || material->unlit)
                    fail("unsupported glTF material extension (specular-glossiness, clearcoat, "
                         "transmission, volume, sheen, iridescence, anisotropy, dispersion, "
                         "specular or unlit)");
                if (material->has_pbr_metallic_roughness) {
                    const auto &pbr = material->pbr_metallic_roughness;
                    for (std::size_t channel = 0; channel < current.factor.size(); ++channel)
                        current.factor[channel] =
                            unit(pbr.base_color_factor[channel], "base color factor");
                    current.texture = texturePath(pbr.base_color_texture, "base-color");
                    current.metallic = unit(pbr.metallic_factor, "metallic factor");
                    current.roughness = unit(pbr.roughness_factor, "roughness factor");
                    current.metallicRoughnessTexture =
                        texturePath(pbr.metallic_roughness_texture, "metallic-roughness");
                }
                current.normalTexture = texturePath(material->normal_texture, "normal");
                current.normalScale = material->normal_texture.scale;
                if (!std::isfinite(current.normalScale) || current.normalScale < 0 ||
                    current.normalScale > 8)
                    fail("invalid glTF normal texture scale");
                current.occlusionTexture = texturePath(material->occlusion_texture, "occlusion");
                current.occlusionStrength =
                    unit(material->occlusion_texture.scale, "occlusion strength");
                current.emissiveTexture = texturePath(material->emissive_texture, "emissive");
                const float strength = material->has_emissive_strength
                                           ? material->emissive_strength.emissive_strength
                                           : 1.f;
                for (std::size_t channel = 0; channel < current.emissive.size(); ++channel) {
                    current.emissive[channel] = material->emissive_factor[channel] * strength;
                    if (!std::isfinite(current.emissive[channel]) ||
                        current.emissive[channel] < 0 || current.emissive[channel] > 1000)
                        fail("invalid glTF emissive factor");
                }
                current.alphaMode = material->alpha_mode == cgltf_alpha_mode_mask    ? 1
                                    : material->alpha_mode == cgltf_alpha_mode_blend ? 2
                                                                                     : 0;
                current.alphaCutoff = unit(material->alpha_cutoff, "alpha cutoff");
                current.doubleSided = material->double_sided;
            }
            if (!materialSeen) {
                result = std::move(current);
                materialSeen = true;
            } else if (!current.sameSurface(result)) {
                fail("one shared material is supported per imported static model");
            } else {
                result.present = result.present || current.present;
            }
        }
    }
    return result;
}
} // namespace

Mesh loadMesh(const std::filesystem::path &root, const std::filesystem::path &relativePath) {
    const auto path = resolve(root, relativePath);
    const auto bytes = read(path);
    auto extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (extension == ".fpsmesh")
        return decode(bytes);
    if (extension != ".glb" && extension != ".gltf")
        fail("unsupported model extension");
    return sourceMesh(root, relativePath, bytes);
}

std::string importMesh(const std::filesystem::path &sourceRoot,
                       const std::filesystem::path &relativePath,
                       const std::filesystem::path &projectAssets) {
    const auto bytes = encode(loadMesh(sourceRoot, relativePath));
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto byte : bytes) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    std::ostringstream name;
    name << "imports/model-" << std::hex << std::setw(16) << std::setfill('0') << hash
         << ".fpsmesh";
    const auto relative = name.str();
    const auto target = resolve(projectAssets, relative);
    std::filesystem::create_directories(target.parent_path());
    if (std::filesystem::exists(target)) {
        if (read(target) != bytes)
            fail("import identity collision; existing asset was preserved");
        return relative;
    }
    // Content-addressed target is published only after a complete write and validation.
    auto temporary = target;
    temporary += ".tmp";
    if (std::filesystem::exists(temporary))
        fail("import temporary already exists; retry after the other import completes");
    try {
        {
            std::ofstream file(temporary, std::ios::binary);
            if (!file || !file.write(reinterpret_cast<const char *>(bytes.data()),
                                     static_cast<std::streamsize>(bytes.size())))
                fail("could not write project import");
        }
        (void)decode(read(temporary));
        std::filesystem::rename(temporary, target);
    } catch (...) {
        std::error_code error;
        std::filesystem::remove(temporary, error);
        throw;
    }
    return relative;
}

ImportedModel importModel(const std::filesystem::path &sourceRoot,
                          const std::filesystem::path &relativePath,
                          const std::filesystem::path &projectAssets) {
    ImportedModel model;
    model.meshAsset = importMesh(sourceRoot, relativePath, projectAssets);
    auto extension = relativePath.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
    if (extension != ".gltf" && extension != ".glb")
        return model;
    const auto source = resolve(sourceRoot, relativePath);
    const auto material = sourceMaterial(sourceRoot, relativePath, read(source));
    model.baseColor = material.factor;
    model.hasBaseColorMaterial = material.present;
    if (!material.texture.empty()) {
        model.baseColorSource = material.texture;
        model.baseColorTexture = importImage(sourceRoot, material.texture, projectAssets);
    }
    const auto imported = [&](const std::filesystem::path &texture) {
        return texture.empty() ? std::string() : importImage(sourceRoot, texture, projectAssets);
    };
    auto &surface = model.material;
    surface.normalTexture = imported(material.normalTexture);
    surface.ormTexture = imported(material.metallicRoughnessTexture);
    surface.emissiveTexture = imported(material.emissiveTexture);
    surface.normalScale = material.normalScale;
    surface.roughness = material.roughness;
    surface.metallic = material.metallic;
    // The ORM slot holds occlusion in R only when glTF packs it into the metallic-roughness
    // image (ARM maps); a separate occlusion image is not combined.
    surface.occlusionStrength =
        !material.occlusionTexture.empty() &&
                material.occlusionTexture == material.metallicRoughnessTexture
            ? material.occlusionStrength
            : 0.f;
    surface.emissive = material.emissive;
    surface.alphaMode = material.alphaMode;
    surface.alphaCutoff = material.alphaCutoff;
    surface.doubleSided = material.doubleSided;
    return model;
}
} // namespace fps::resources
