#pragma once

// Blackboard asset (.fpsbb) and its per-AI runtime instance memory. A blackboard declares a set
// of typed keys (bool, int, float, vector, entity, name); behavior trees and AI perception read
// and write those keys by name. The asset is a versioned text document with round-trip and
// rejection tests; the runtime instance is a small deterministic store owned by one AI.

#include "engine/core/camera.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace fps::ai {

enum class BlackboardKeyType : std::uint8_t {
    Bool = 0,
    Int = 1,
    Float = 2,
    Vector = 3,
    Entity = 4,
    Name = 5
};

const char *blackboardKeyTypeName(BlackboardKeyType type) noexcept;
std::optional<BlackboardKeyType> blackboardKeyTypeFromName(std::string_view name);

struct BlackboardEntry {
    std::string name;
    BlackboardKeyType type = BlackboardKeyType::Float;
    bool operator==(const BlackboardEntry &) const = default;
};

inline constexpr std::uint32_t blackboardFormatVersion = 1;

struct BlackboardAsset {
    std::string name = "Blackboard";
    std::vector<BlackboardEntry> entries;
    bool operator==(const BlackboardAsset &) const = default;
};

BlackboardAsset parseBlackboard(std::string_view text);
std::string serializeBlackboard(const BlackboardAsset &asset);
std::vector<std::string> validateBlackboard(const BlackboardAsset &asset);

using BlackboardValue =
    std::variant<bool, std::int64_t, float, core::Vec3, std::uint64_t, std::string>;

// Display form used by the behavior-tree debugger and tests.
std::string blackboardValueToString(const BlackboardValue &value);

class Blackboard {
  public:
    Blackboard() = default;
    explicit Blackboard(const BlackboardAsset &asset);

    bool has(std::string_view key) const noexcept;
    BlackboardKeyType type(std::string_view key) const;

    // Returns false when the key is absent or its declared type does not match the value.
    bool set(std::string_view key, BlackboardValue value);
    bool setBool(std::string_view key, bool value);
    bool setInt(std::string_view key, std::int64_t value);
    bool setFloat(std::string_view key, float value);
    bool setVector(std::string_view key, core::Vec3 value);
    bool setEntity(std::string_view key, std::uint64_t value);
    bool setName(std::string_view key, std::string value);

    std::optional<BlackboardValue> get(std::string_view key) const;
    bool getBool(std::string_view key, bool fallback = false) const;
    std::int64_t getInt(std::string_view key, std::int64_t fallback = 0) const;
    float getFloat(std::string_view key, float fallback = 0) const;
    core::Vec3 getVector(std::string_view key, core::Vec3 fallback = {}) const;
    std::uint64_t getEntity(std::string_view key, std::uint64_t fallback = 0) const;
    std::string getName(std::string_view key, std::string fallback = {}) const;

    const std::vector<BlackboardEntry> &entries() const noexcept;
    std::size_t size() const noexcept;
    void clear() noexcept;

  private:
    std::vector<BlackboardEntry> entries_;
    std::vector<BlackboardValue> values_;
    std::size_t index(std::string_view key) const noexcept;
};

} // namespace fps::ai
