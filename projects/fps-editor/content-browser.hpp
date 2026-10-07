#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fps::editor {

// Editor-only organization persisted beside the project manifest, never in runtime assets.
class ContentCollections {
  public:
    explicit ContentCollections(std::filesystem::path projectRoot);
    void load();
    void save() const;
    void create(std::string name);
    void add(std::string_view collection, std::string relativeAssetPath);
    void remove(std::string_view collection, std::string_view relativeAssetPath);
    void setTags(std::string relativeAssetPath, std::vector<std::string> tags);
    const std::vector<std::string> &members(std::string_view collection) const;
    const std::vector<std::string> &tags(std::string_view relativeAssetPath) const;
    const std::unordered_map<std::string, std::vector<std::string>> &collections() const noexcept;

  private:
    std::filesystem::path filePath;
    std::unordered_map<std::string, std::vector<std::string>> collectionMembers;
    std::unordered_map<std::string, std::vector<std::string>> assetTags;
};

} // namespace fps::editor
