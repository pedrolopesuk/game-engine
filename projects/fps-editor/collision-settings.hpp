#pragma once

// Editor presentation of collision data (no UI dependency, unit-tested). The engine stores two
// switches and two 32-bit channel masks; the editor shows them the way level designers expect:
// one "Collision Enabled" choice, one object channel and a "Responds To" channel list.

#include <array>
#include <cstdint>
#include <optional>

namespace fps::editor {

enum class CollisionEnabled : int {
    NoCollision = 0, // neither blocks movement nor answers queries/traces
    QueryOnly = 1,   // traces, hitscan and overlaps only
    PhysicsOnly = 2, // blocks movement, invisible to traces
    QueryAndPhysics = 3,
};

inline constexpr const char *collisionEnabledNames[]{"No Collision", "Query Only (traces, hits)",
                                                     "Physics Only (blocks movement)",
                                                     "Query and Physics"};

inline CollisionEnabled collisionEnabled(bool physics, bool query) {
    return static_cast<CollisionEnabled>((physics ? 2 : 0) | (query ? 1 : 0));
}

inline void applyCollisionEnabled(CollisionEnabled value, bool &physics, bool &query) {
    const auto bits = static_cast<int>(value);
    physics = (bits & 2) != 0;
    query = (bits & 1) != 0;
}

// Editor names for the first eight channel bits. Names are presentation only; the engine stores
// bits. Bit 0 is the engine's default world layer.
inline constexpr std::size_t namedCollisionChannels = 8;
inline constexpr std::array<const char *, namedCollisionChannels> collisionChannelNames{
    "World Static", "World Dynamic", "Pawn",    "Projectile",
    "Trigger",      "Physics Body",  "Vehicle", "Destructible"};

// Index of the single object-channel bit, or nullopt when the value is not exactly one bit.
inline std::optional<std::size_t> collisionChannelIndex(std::uint32_t layer) {
    if (layer == 0 || (layer & (layer - 1)) != 0)
        return std::nullopt;
    std::size_t index = 0;
    while ((layer >> index) != 1u)
        ++index;
    return index;
}

inline std::uint32_t collisionChannelBit(std::size_t index) {
    return index < 32 ? (1u << index) : 0u;
}

// Sets or clears one channel in a response mask, preserving every other bit.
inline std::uint32_t withCollisionResponse(std::uint32_t mask, std::size_t channel, bool responds) {
    const auto bit = collisionChannelBit(channel);
    return responds ? (mask | bit) : (mask & ~bit);
}

} // namespace fps::editor
