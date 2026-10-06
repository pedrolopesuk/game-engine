#pragma once

#include "engine/core/camera.hpp"
#include <array>
#include <cstdint>

namespace fps::scene {

// Original immutable graybox arena. Full box extents are shared by rendering and collision;
// this is startup data, not an ECS, serialized world or independent physics copy.
struct ArenaBox {
    core::Vec3 position;
    core::Vec3 scale;
    std::array<float, 4> tint;
    float tiling = 1;
    // 0 = plain geometry; nonzero = damageable target id shared with the physics body.
    std::uint32_t target = 0;
};

inline constexpr std::array<ArenaBox, 10> arenaBoxes{{
    {{0, -.1f, -4}, {16, .2f, 16}, {.18f, .36f, .22f, 1}, 8},
    {{0, 1, -1}, {1.5f, 2, 1.5f}, {.9f, .32f, .08f, 1}},
    {{-3, .6f, -3}, {1.2f, 1.2f, 1.2f}, {.18f, .65f, .7f, 1}},
    {{2.8f, .8f, -4}, {1.6f, 1.6f, 1.6f}, {.7f, .2f, .65f, 1}},
    {{-1.8f, 1.4f, -7}, {1.5f, 2.8f, 1.5f}, {.65f, .6f, .12f, 1}},
    {{0, 1, -4}, {1.5f, 2, 1.5f}, {.08f, .25f, .9f, 1}},
    {{-8, 1.5f, -4}, {.3f, 3, 16}, {.4f, .4f, .4f, 1}, 4},
    {{8, 1.5f, -4}, {.3f, 3, 16}, {.4f, .4f, .4f, 1}, 4},
    {{0, 1.5f, -12}, {16, 3, .3f}, {.4f, .4f, .4f, 1}, 4},
    {{0, 1.5f, 4}, {16, 3, .3f}, {.4f, .4f, .4f, 1}, 4},
}};

// Hitscan targets: thin boards raised in clear air ahead of spawn (yaw 0 faces -Z) so they
// are reachable by fire but do not block ground movement through the graybox.
inline constexpr std::array<ArenaBox, 3> arenaTargets{{
    {{-4, 3.2f, -9}, {1.0f, 1.2f, .2f}, {.85f, .2f, .2f, 1}, 1, 1},
    {{0, 3.2f, -9}, {1.0f, 1.2f, .2f}, {.85f, .2f, .2f, 1}, 1, 2},
    {{4, 3.2f, -9}, {1.0f, 1.2f, .2f}, {.85f, .2f, .2f, 1}, 1, 3},
}};

} // namespace fps::scene
