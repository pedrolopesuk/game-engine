#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace fps::scene {

// Engine-generated primitive meshes (ADR 0040). A scene entity's meshAsset selects one with a
// "builtin:<name>" reference; the legacy empty reference stays the built-in cube. Every shape fits
// the unit cube (-0.5..0.5), so entity scale is its size in metres, like the cube.
enum class BuiltinShape : std::uint8_t {
    Cube = 0,
    Sphere = 1,
    Cylinder = 2,
    Capsule = 3,
    Plane = 4
};

inline constexpr std::array<BuiltinShape, 5> builtinShapes{
    BuiltinShape::Cube, BuiltinShape::Sphere, BuiltinShape::Cylinder, BuiltinShape::Capsule,
    BuiltinShape::Plane};

inline constexpr std::string_view builtinMeshPrefix = "builtin:";

inline constexpr std::string_view builtinShapeName(BuiltinShape shape) {
    switch (shape) {
    case BuiltinShape::Cube:
        return "cube";
    case BuiltinShape::Sphere:
        return "sphere";
    case BuiltinShape::Cylinder:
        return "cylinder";
    case BuiltinShape::Capsule:
        return "capsule";
    case BuiltinShape::Plane:
        return "plane";
    }
    return "cube";
}

inline constexpr std::string_view builtinShapeReference(BuiltinShape shape) {
    switch (shape) {
    case BuiltinShape::Cube:
        return "builtin:cube";
    case BuiltinShape::Sphere:
        return "builtin:sphere";
    case BuiltinShape::Cylinder:
        return "builtin:cylinder";
    case BuiltinShape::Capsule:
        return "builtin:capsule";
    case BuiltinShape::Plane:
        return "builtin:plane";
    }
    return "builtin:cube";
}

// True for any reference in the reserved "builtin:" namespace (valid or not).
inline constexpr bool isBuiltinMeshReference(std::string_view reference) {
    return reference.starts_with(builtinMeshPrefix);
}

// Empty = cube (legacy); "builtin:<name>" = that shape; nullopt for anything else, including
// unknown builtin names and project .fpsmesh paths.
inline constexpr std::optional<BuiltinShape> builtinShapeFromReference(std::string_view reference) {
    if (reference.empty())
        return BuiltinShape::Cube;
    for (const auto shape : builtinShapes)
        if (reference == builtinShapeReference(shape))
            return shape;
    return std::nullopt;
}

} // namespace fps::scene
