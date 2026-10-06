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
        if (std::abs(vertex.position.x) > .5001f || std::abs(vertex.position.y) > .5001f ||
            std::abs(vertex.position.z) > .5001f)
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
}
std::vector<std::uint8_t> encode(const Mesh &mesh) {
    validate(mesh);
    std::vector<std::uint8_t> bytes{'F', 'P', 'S', 'M', 'E', 'S', 'H', '1'};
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
    return bytes;
}
Mesh decode(const std::vector<std::uint8_t> &bytes) {
    const std::string magic = "FPSMESH1";
    if (bytes.size() < 28 || !std::equal(magic.begin(), magic.end(), bytes.begin()))
        fail("unknown cooked mesh version/header");
    std::size_t offset = 8;
    const auto vertices = word(bytes, offset);
    const auto indices = word(bytes, offset);
    if (vertices == 0 || vertices > maxVertices || indices == 0 || indices > maxIndices ||
        bytes.size() !=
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
    validate(mesh);
    return mesh;
}
core::Vec3 subtract(core::Vec3 a, core::Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
core::Vec3 cross(core::Vec3 a, core::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
core::Vec3 normalized(core::Vec3 v) {
    const float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (!std::isfinite(length) || length < 1e-8f)
        fail("degenerate/non-finite triangle");
    return {v.x / length, v.y / length, v.z / length};
}
Mesh sourceMesh(const std::filesystem::path &root, const std::filesystem::path &relative,
                const std::vector<std::uint8_t> &bytes) {
    cgltf_options options{};
    cgltf_data *parsed = nullptr;
    if (cgltf_parse(&options, bytes.data(), bytes.size(), &parsed) != cgltf_result_success)
        fail("invalid glTF/GLB document");
    std::unique_ptr<cgltf_data, decltype(&cgltf_free)> data(parsed, cgltf_free);
    if (data->nodes_count > 4096 || data->buffers_count > 64 || data->accessors_count > 8192 ||
        data->skins_count || data->animations_count || data->extensions_required_count)
        fail("unsupported animated/skinned/required-extension model or document limits");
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
            for (std::size_t a = 0; a < primitive.attributes_count; ++a) {
                const auto &attribute = primitive.attributes[a];
                if (attribute.type == cgltf_attribute_type_position)
                    positions = attribute.data;
                if (attribute.type == cgltf_attribute_type_texcoord && attribute.index == 0)
                    uvs = attribute.data;
            }
            if (!positions || positions->type != cgltf_type_vec3)
                fail("triangle mesh requires POSITION vec3");
            const auto count = primitive.indices ? primitive.indices->count : positions->count;
            if (count % 3 || count > maxVertices - mesh.vertices.size() ||
                count > maxIndices - mesh.indices.size())
                fail("triangle geometry limit/count");
            if (primitive.indices && primitive.indices->type != cgltf_type_scalar)
                fail("indices must be scalar");
            for (std::size_t triangle = 0; triangle < count; triangle += 3) {
                std::array<MeshVertex, 3> vertices{};
                for (std::size_t corner = 0; corner < 3; ++corner) {
                    const auto index =
                        primitive.indices
                            ? cgltf_accessor_read_index(primitive.indices, triangle + corner)
                            : triangle + corner;
                    if (index >= positions->count)
                        fail("index outside POSITION accessor");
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
                const auto normal =
                    normalized(cross(subtract(vertices[1].position, vertices[0].position),
                                     subtract(vertices[2].position, vertices[0].position)));
                for (auto &vertex : vertices) {
                    vertex.normal = normal;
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
    bool present = false;
};

SourceMaterial sourceMaterial(const std::filesystem::path &root,
                              const std::filesystem::path &relative,
                              const std::vector<std::uint8_t> &bytes) {
    cgltf_options options{};
    cgltf_data *parsed = nullptr;
    if (cgltf_parse(&options, bytes.data(), bytes.size(), &parsed) != cgltf_result_success)
        fail("invalid glTF/GLB document while reading material");
    std::unique_ptr<cgltf_data, decltype(&cgltf_free)> data(parsed, cgltf_free);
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
                if (material->alpha_mode != cgltf_alpha_mode_opaque ||
                    material->has_pbr_specular_glossiness || material->has_clearcoat ||
                    material->has_transmission || material->has_volume || material->has_sheen ||
                    material->has_iridescence || material->has_diffuse_transmission ||
                    material->has_anisotropy || material->has_dispersion || material->has_specular)
                    fail("unsupported transparency or advanced material extension");
                if (material->normal_texture.texture || material->occlusion_texture.texture ||
                    material->emissive_texture.texture || material->unlit || material->double_sided)
                    fail("normal/occlusion/emissive maps, unlit and double-sided materials are "
                         "unsupported");
                if (material->has_pbr_metallic_roughness) {
                    const auto &pbr = material->pbr_metallic_roughness;
                    if (pbr.metallic_roughness_texture.texture || pbr.metallic_factor != 1.f ||
                        pbr.roughness_factor != 1.f)
                        fail("only default scalar metallic/roughness without a packed map is "
                             "supported by the basic material path");
                    for (std::size_t channel = 0; channel < current.factor.size(); ++channel) {
                        current.factor[channel] = pbr.base_color_factor[channel];
                        if (!std::isfinite(current.factor[channel]) ||
                            current.factor[channel] < 0 || current.factor[channel] > 1)
                            fail("invalid glTF base color factor");
                    }
                    const auto &view = pbr.base_color_texture;
                    if (view.texture) {
                        if (view.texcoord != 0 || view.has_transform || !view.texture->image ||
                            !view.texture->image->uri)
                            fail("base-color texture must be an external image using TEXCOORD_0; "
                                 "embedded images and texture transforms are unsupported");
                        const std::string uri(view.texture->image->uri);
                        if (uri.find_first_of(":%?#\\") != std::string::npos)
                            fail("encoded/remote material image URIs are unsupported");
                        std::u8string encoded;
                        encoded.reserve(uri.size());
                        for (const auto character : uri)
                            encoded.push_back(static_cast<char8_t>(character));
                        const auto resolved =
                            resolve(root, relative.parent_path() / std::filesystem::path(encoded));
                        current.texture =
                            resolved.lexically_relative(std::filesystem::canonical(root));
                    }
                }
            }
            if (!materialSeen) {
                result = std::move(current);
                materialSeen = true;
            } else if (current.factor != result.factor || current.texture != result.texture) {
                fail("one shared base-color material is supported per imported static model");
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
    return model;
}
} // namespace fps::resources
