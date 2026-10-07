#include "engine/resources/builtin-mesh.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace fps::resources {
namespace {

constexpr float pi = 3.14159265358979f;
constexpr std::uint32_t segments = 32;

core::Vec3 normalized(core::Vec3 v) {
    const float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return length > 0 ? core::Vec3{v.x / length, v.y / length, v.z / length} : core::Vec3{0, 1, 0};
}

// One profile sample of a surface of revolution around +Y: radius, height and the 2D outward
// normal (radial, vertical). Profiles run top to bottom.
struct ProfilePoint {
    float radius = 0;
    float y = 0;
    float normalRadial = 0;
    float normalY = 0;
};

// Appends a lathed surface with outward counter-clockwise winding. Triangles that collapse at a
// zero-radius pole are skipped, so every emitted triangle has a nonzero area.
void lathe(Mesh &mesh, const std::vector<ProfilePoint> &profile) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto rings = static_cast<std::uint32_t>(profile.size());
    for (std::uint32_t ring = 0; ring < rings; ++ring) {
        const auto &point = profile[ring];
        for (std::uint32_t segment = 0; segment <= segments; ++segment) {
            const float phi = 2 * pi * static_cast<float>(segment) / segments;
            const float c = std::cos(phi);
            const float s = std::sin(phi);
            mesh.vertices.push_back(
                {{point.radius * c, point.y, point.radius * s},
                 normalized({point.normalRadial * c, point.normalY, point.normalRadial * s}),
                 {static_cast<float>(segment) / segments,
                  static_cast<float>(ring) / static_cast<float>(rings - 1)}});
        }
    }
    for (std::uint32_t ring = 0; ring + 1 < rings; ++ring)
        for (std::uint32_t segment = 0; segment < segments; ++segment) {
            const std::uint32_t a = base + ring * (segments + 1) + segment;
            const std::uint32_t b = a + segments + 1;
            const std::uint32_t c = b + 1;
            const std::uint32_t d = a + 1;
            if (profile[ring].radius > 0)
                mesh.indices.insert(mesh.indices.end(), {a, d, b});
            if (profile[ring + 1].radius > 0)
                mesh.indices.insert(mesh.indices.end(), {d, c, b});
        }
}

// Flat disc cap at height y facing +Y (up) or -Y.
void cap(Mesh &mesh, float y, float radius, bool up) {
    const auto center = static_cast<std::uint32_t>(mesh.vertices.size());
    const core::Vec3 normal{0, up ? 1.f : -1.f, 0};
    mesh.vertices.push_back({{0, y, 0}, normal, {.5f, .5f}});
    for (std::uint32_t segment = 0; segment <= segments; ++segment) {
        const float phi = 2 * pi * static_cast<float>(segment) / segments;
        const float c = std::cos(phi);
        const float s = std::sin(phi);
        mesh.vertices.push_back(
            {{radius * c, y, radius * s}, normal, {.5f + c * .5f, .5f + s * .5f}});
    }
    for (std::uint32_t segment = 0; segment < segments; ++segment) {
        const std::uint32_t current = center + 1 + segment;
        if (up)
            mesh.indices.insert(mesh.indices.end(), {center, current + 1, current});
        else
            mesh.indices.insert(mesh.indices.end(), {center, current, current + 1});
    }
}

// Half ellipsoid (radius r in XZ, half-height h in Y) centred at y0; upper or lower half.
// Normals are the ellipsoid gradient so they stay perpendicular to the authored surface.
void appendDome(std::vector<ProfilePoint> &profile, float y0, float r, float h, bool upper,
                std::uint32_t steps) {
    for (std::uint32_t i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / steps; // 0..1 along the quarter arc
        const float theta = upper ? t * pi * .5f : pi * .5f + t * pi * .5f;
        const float radial = std::sin(theta);
        const float vertical = std::cos(theta);
        const float nr = radial / r;
        const float ny = vertical / h;
        const float length = std::sqrt(nr * nr + ny * ny);
        profile.push_back({r * radial, y0 + h * vertical, nr / length, ny / length});
    }
}

Mesh cube() {
    Mesh mesh;
    constexpr std::array<core::Vec3, 8> corners{{{-.5f, -.5f, -.5f},
                                                 {.5f, -.5f, -.5f},
                                                 {.5f, .5f, -.5f},
                                                 {-.5f, .5f, -.5f},
                                                 {-.5f, -.5f, .5f},
                                                 {.5f, -.5f, .5f},
                                                 {.5f, .5f, .5f},
                                                 {-.5f, .5f, .5f}}};
    constexpr std::array<std::array<int, 4>, 6> faces{
        {{0, 1, 2, 3}, {4, 5, 6, 7}, {1, 5, 6, 2}, {0, 4, 7, 3}, {3, 2, 6, 7}, {0, 1, 5, 4}}};
    constexpr std::array<core::Vec3, 6> normals{
        {{0, 0, -1}, {0, 0, 1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}}};
    constexpr std::array<std::array<float, 2>, 4> uvs{{{0, 0}, {1, 0}, {1, 1}, {0, 1}}};
    for (std::uint32_t face = 0; face < 6; ++face) {
        for (std::uint32_t corner = 0; corner < 4; ++corner)
            mesh.vertices.push_back({corners[static_cast<std::size_t>(faces[face][corner])],
                                     normals[face], uvs[corner]});
        std::array<std::uint32_t, 6> triangles{0, 1, 2, 2, 3, 0};
        // Same outward fix-up as the renderer's fallback cube.
        if (face == 0 || face == 2 || face == 4) {
            std::swap(triangles[1], triangles[2]);
            std::swap(triangles[4], triangles[5]);
        }
        for (const auto index : triangles)
            mesh.indices.push_back(face * 4 + index);
    }
    return mesh;
}

} // namespace

Mesh generateBuiltinMesh(scene::BuiltinShape shape) {
    Mesh mesh;
    switch (shape) {
    case scene::BuiltinShape::Cube:
        return cube();
    case scene::BuiltinShape::Sphere: {
        std::vector<ProfilePoint> profile;
        appendDome(profile, 0, .5f, .5f, true, 8);
        profile.pop_back(); // the equator is emitted again by the lower dome
        appendDome(profile, 0, .5f, .5f, false, 8);
        lathe(mesh, profile);
        break;
    }
    case scene::BuiltinShape::Cylinder:
        lathe(mesh, {{.5f, .5f, 1, 0}, {.5f, -.5f, 1, 0}});
        cap(mesh, .5f, .5f, true);
        cap(mesh, -.5f, .5f, false);
        break;
    case scene::BuiltinShape::Capsule: {
        std::vector<ProfilePoint> profile;
        appendDome(profile, .25f, .5f, .25f, true, 8);
        appendDome(profile, -.25f, .5f, .25f, false, 8);
        lathe(mesh, profile);
        break;
    }
    case scene::BuiltinShape::Plane:
        // A closed unit box (ADR 0040 amendment): Scale Y is the visible thickness, matching the
        // thin Box collider, placement bounds and picking, and giving the inverted-hull selection
        // outline real back faces (a single quad z-fought with its own reversed hull).
        return cube();
    }
    return mesh;
}

} // namespace fps::resources
