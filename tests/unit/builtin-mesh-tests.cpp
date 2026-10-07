#include "engine/resources/builtin-mesh.hpp"
#include "projects/fps-editor/shape-actors.hpp"

#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace fps;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

core::Vec3 sub(core::Vec3 a, core::Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

core::Vec3 cross(core::Vec3 a, core::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float dot(core::Vec3 a, core::Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

struct Expected {
    scene::BuiltinShape shape;
    std::size_t vertices;
    std::size_t indices;
    core::Vec3 extent; // max - min of the bounds
};

} // namespace

int main() {
    try {
        // 32 segments; sphere 17 rings, capsule 18 rings (two 9-sample domes), cylinder 2 side
        // rings plus two 34-vertex caps. Pole rows emit one triangle per segment.
        const Expected expected[]{
            {scene::BuiltinShape::Cube, 24, 36, {1, 1, 1}},
            {scene::BuiltinShape::Sphere, 17 * 33, (16 * 32 * 2 - 2 * 32) * 3, {1, 1, 1}},
            {scene::BuiltinShape::Cylinder, 2 * 33 + 2 * 34, (32 * 2 + 2 * 32) * 3, {1, 1, 1}},
            {scene::BuiltinShape::Capsule, 18 * 33, (17 * 32 * 2 - 2 * 32) * 3, {1, 1, 1}},
            // Plane is a closed unit box; its thickness is the actor's Scale Y.
            {scene::BuiltinShape::Plane, 24, 36, {1, 1, 1}},
        };
        for (const auto &want : expected) {
            const auto name = std::string(scene::builtinShapeName(want.shape));
            const auto mesh = resources::generateBuiltinMesh(want.shape);
            require(mesh.vertices.size() == want.vertices && mesh.indices.size() == want.indices,
                    name + ": unexpected vertex/index count " +
                        std::to_string(mesh.vertices.size()) + "/" +
                        std::to_string(mesh.indices.size()));
            core::Vec3 low{1e9f, 1e9f, 1e9f};
            core::Vec3 high{-1e9f, -1e9f, -1e9f};
            for (const auto &vertex : mesh.vertices) {
                const auto &p = vertex.position;
                low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
                high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
                require(std::abs(std::sqrt(dot(vertex.normal, vertex.normal)) - 1) < 1e-4f,
                        name + ": normals must be unit length");
                require(vertex.uv[0] >= 0 && vertex.uv[0] <= 1 && vertex.uv[1] >= 0 &&
                            vertex.uv[1] <= 1,
                        name + ": UVs must stay within 0..1");
            }
            const auto extent = sub(high, low);
            require(std::abs(extent.x - want.extent.x) < 1e-3f &&
                        std::abs(extent.y - want.extent.y) < 1e-3f &&
                        std::abs(extent.z - want.extent.z) < 1e-3f &&
                        std::abs(high.x + low.x) < 1e-3f && std::abs(high.y + low.y) < 1e-3f &&
                        std::abs(high.z + low.z) < 1e-3f,
                    name + ": bounds must be the centred unit cube");
            for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
                require(mesh.indices[i] < mesh.vertices.size() &&
                            mesh.indices[i + 1] < mesh.vertices.size() &&
                            mesh.indices[i + 2] < mesh.vertices.size(),
                        name + ": index out of range");
                const auto &a = mesh.vertices[mesh.indices[i]];
                const auto &b = mesh.vertices[mesh.indices[i + 1]];
                const auto &c = mesh.vertices[mesh.indices[i + 2]];
                const auto face = cross(sub(b.position, a.position), sub(c.position, a.position));
                require(dot(face, face) > 1e-12f, name + ": degenerate triangle");
                const core::Vec3 normalSum{a.normal.x + b.normal.x + c.normal.x,
                                           a.normal.y + b.normal.y + c.normal.y,
                                           a.normal.z + b.normal.z + c.normal.z};
                require(dot(face, normalSum) > 0,
                        name + ": triangles must wind counter-clockwise around the outward normal");
            }
        }

        // Create > Shape spawns a matching collider for each shape.
        scene::Scene shapes;
        for (const auto shape : scene::builtinShapes) {
            const auto id = editor::createShapeActor(shapes, shape, {0, 1, 0});
            const auto *entity = shapes.find(id);
            require(entity && entity->meshAsset == scene::builtinShapeReference(shape) &&
                        entity->collider.motion == scene::ColliderMotion::Static &&
                        entity->transform.position.y == 1,
                    "shape actor must reference its built-in mesh at the spawn point");
            const auto expectedCollider =
                shape == scene::BuiltinShape::Sphere    ? scene::ColliderShape::Sphere
                : shape == scene::BuiltinShape::Capsule ? scene::ColliderShape::Capsule
                                                        : scene::ColliderShape::Box;
            require(entity->collider.shape == expectedCollider,
                    "shape actor collider must match its mesh");
        }
        std::cout << "built-in mesh tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
