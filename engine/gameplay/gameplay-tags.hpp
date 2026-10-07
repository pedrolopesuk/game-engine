#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fps::gameplay {

struct TagId {
    std::uint64_t value = 0;
    explicit operator bool() const noexcept {
        return value != 0;
    }
    bool operator==(const TagId &) const = default;
};

struct GameplayTag {
    TagId id;
    std::string name;
    TagId parent;
};

// Project data format: `fps-gameplay-tags 1`, followed by one canonical tag name per line.
// Parent names must be explicitly declared. IDs are deterministic hashes, never registry indices.
class GameplayTagRegistry {
  public:
    void load(const std::filesystem::path &path);
    void loadText(std::string_view contents);
    TagId find(std::string_view name) const;
    const GameplayTag *get(TagId id) const noexcept;
    bool matches(TagId value, TagId parent) const noexcept;
    const std::vector<GameplayTag> &tags() const noexcept {
        return ordered;
    }

    static TagId stableId(std::string_view canonicalName) noexcept;

    // Canonical file text for `names` (parents must precede children); validated by loadText.
    static std::string serialize(const std::vector<std::string> &names);
    // Validates through loadText, writes atomically; the existing file survives any failure.
    static void save(const std::filesystem::path &path, const std::vector<std::string> &names);

  private:
    std::vector<GameplayTag> ordered;
    std::unordered_map<std::string, TagId> byName;
    std::unordered_map<std::uint64_t, std::size_t> byId;
};

} // namespace fps::gameplay
