#pragma once

#include "engine/resources/mesh.hpp"
#include "engine/scene/builtin-shapes.hpp"

namespace fps::resources {

// Procedural geometry for the engine's built-in shapes (ADR 0040). Every mesh is centred on the
// origin inside the unit cube, has unit-length outward normals, counter-clockwise outward winding
// (cross(b - a, c - a) points outward, like the built-in cube) and 0..1 UVs.
// - Cube: 24 vertices / 36 indices, identical to the renderer's fallback cube.
// - Sphere: radius 0.5 UV sphere.
// - Cylinder: radius 0.5, height 1, Y axis, flat-shaded caps.
// - Capsule: authored for a 1:2:1 actor scale (the default spawn): hemispherical caps of local
//   height 0.25 and a 0.5 tall barrel, so at scale (1, 2, 1) it matches a Capsule collider.
// - Plane: single-sided 1 x 1 quad in XZ facing +Y at y = 0.
Mesh generateBuiltinMesh(scene::BuiltinShape shape);

} // namespace fps::resources
