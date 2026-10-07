#pragma once

#include "engine/resources/resource-manager.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace fps::resources {

struct RegisteredAsset {
    ResourceId id;
    std::filesystem::path path;
    ResourceKind kind = ResourceKind::Image;
    std::uintmax_t size = 0;
    std::filesystem::file_time_type modified{};
    ResourceState state = ResourceState::Missing;
};

struct ValidationIssue {
    std::string assetId;
    std::string message;
};

// Read-only project inventory layered over ResourceManager stable identities and dependency edges.
class AssetRegistry {
  public:
    using NamingRule = std::function<std::string(const RegisteredAsset &)>;

    AssetRegistry(ResourceManager &resources, std::filesystem::path assetRoot);
    void scan();
    // Refreshes one changed/renamed path; absent paths are removed from the inventory.
    void refresh(const std::filesystem::path &relativePath);
    const std::vector<RegisteredAsset> &assets() const noexcept;
    std::vector<ResourceId> dependencies(const ResourceId &id) const;
    std::vector<ResourceId> referencers(const ResourceId &id) const;
    std::vector<ValidationIssue> validate(NamingRule namingRule = {}) const;

  private:
    ResourceManager &resources;
    std::filesystem::path root;
    std::vector<RegisteredAsset> entries;
    void upsert(const std::filesystem::path &relativePath);
};

} // namespace fps::resources
