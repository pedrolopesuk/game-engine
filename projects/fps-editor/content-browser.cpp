#include "projects/fps-editor/content-browser.hpp"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <string_view>

namespace fps::editor {
namespace {
bool confinedRelative(const std::filesystem::path &path) {
    return !path.empty() && !path.is_absolute() && !path.has_root_path() &&
           std::none_of(path.begin(), path.end(), [](const auto &part) { return part == ".."; });
}

void insertUnique(std::vector<std::string> &values, std::string value) {
    if (value.empty())
        throw std::invalid_argument("collection names, asset paths, and tags cannot be empty");
    if (std::find(values.begin(), values.end(), value) == values.end())
        values.push_back(std::move(value));
}
} // namespace

ContentCollections::ContentCollections(std::filesystem::path projectRoot)
    : filePath(std::filesystem::weakly_canonical(std::move(projectRoot)) / ".fps-editor-content") {}

void ContentCollections::load() {
    std::ifstream file(filePath, std::ios::binary);
    if (!file) {
        if (!std::filesystem::exists(filePath)) {
            collectionMembers.clear();
            assetTags.clear();
            return;
        }
        throw std::runtime_error("cannot read editor collections: " + filePath.string());
    }
    std::string header;
    if (!std::getline(file, header) || header != "fps-editor-content 1")
        throw std::runtime_error("unsupported editor content metadata version");
    std::unordered_map<std::string, std::vector<std::string>> collections;
    std::unordered_map<std::string, std::vector<std::string>> tags;
    std::string command;
    while (file >> command) {
        if (command == "collection") {
            std::string name;
            if (!(file >> std::quoted(name)) || name.empty() || collections.contains(name))
                throw std::runtime_error("invalid or duplicate editor collection");
            collections.emplace(std::move(name), std::vector<std::string>{});
        } else if (command == "member") {
            std::string collection;
            std::string path;
            if (!(file >> std::quoted(collection) >> std::quoted(path)) ||
                !collections.contains(collection) || !confinedRelative(path))
                throw std::runtime_error("invalid editor collection member");
            insertUnique(collections.at(collection), std::filesystem::path(path).generic_string());
        } else if (command == "tag") {
            std::string path;
            std::string tag;
            if (!(file >> std::quoted(path) >> std::quoted(tag)) || !confinedRelative(path) ||
                tag.empty())
                throw std::runtime_error("invalid editor asset tag");
            insertUnique(tags[std::filesystem::path(path).generic_string()], std::move(tag));
        } else {
            throw std::runtime_error("unknown editor content metadata record: " + command);
        }
    }
    if (!file.eof())
        throw std::runtime_error("malformed editor content metadata");
    collectionMembers = std::move(collections);
    assetTags = std::move(tags);
}

void ContentCollections::save() const {
    auto temporary = filePath;
    temporary += ".tmp";
    auto backup = filePath;
    backup += ".bak";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    if (!file)
        throw std::runtime_error("cannot write editor collection metadata");
    file << "fps-editor-content 1\n";
    std::vector<std::string> names;
    for (const auto &[name, _] : collectionMembers)
        names.push_back(name);
    std::sort(names.begin(), names.end());
    for (const auto &name : names) {
        file << "collection " << std::quoted(name) << '\n';
        for (const auto &path : collectionMembers.at(name))
            file << "member " << std::quoted(name) << ' ' << std::quoted(path) << '\n';
    }
    std::vector<std::string> paths;
    for (const auto &[path, _] : assetTags)
        paths.push_back(path);
    std::sort(paths.begin(), paths.end());
    for (const auto &path : paths)
        for (const auto &tag : assetTags.at(path))
            file << "tag " << std::quoted(path) << ' ' << std::quoted(tag) << '\n';
    file.flush();
    if (!file)
        throw std::runtime_error("failed writing editor collection metadata");
    file.close();
    std::error_code error;
    const bool hadOriginal = std::filesystem::exists(filePath);
    if (hadOriginal) {
        std::filesystem::rename(filePath, backup, error);
        if (error) {
            std::filesystem::remove(temporary);
            throw std::runtime_error("cannot back up editor collection metadata");
        }
    }
    std::filesystem::rename(temporary, filePath, error);
    if (error) {
        if (hadOriginal) {
            std::error_code ignored;
            std::filesystem::rename(backup, filePath, ignored);
        }
        std::filesystem::remove(temporary);
        throw std::runtime_error("cannot replace editor collection metadata");
    }
    if (hadOriginal)
        std::filesystem::remove(backup, error);
}

void ContentCollections::create(std::string name) {
    if (name.empty() ||
        !collectionMembers.emplace(std::move(name), std::vector<std::string>{}).second)
        throw std::invalid_argument("collection name is empty or already exists");
}

void ContentCollections::add(std::string_view collection, std::string relativeAssetPath) {
    if (!confinedRelative(relativeAssetPath))
        throw std::invalid_argument("collection asset path must be project-relative");
    const auto found = collectionMembers.find(std::string(collection));
    if (found == collectionMembers.end())
        throw std::invalid_argument("unknown editor collection");
    insertUnique(found->second, std::filesystem::path(relativeAssetPath).generic_string());
}

void ContentCollections::remove(std::string_view collection, std::string_view relativeAssetPath) {
    const auto found = collectionMembers.find(std::string(collection));
    if (found == collectionMembers.end())
        throw std::invalid_argument("unknown editor collection");
    std::erase(found->second, std::string(relativeAssetPath));
}

void ContentCollections::setTags(std::string relativeAssetPath, std::vector<std::string> values) {
    if (!confinedRelative(relativeAssetPath))
        throw std::invalid_argument("asset tag path must be project-relative");
    std::vector<std::string> unique;
    for (auto &value : values)
        insertUnique(unique, std::move(value));
    assetTags[std::filesystem::path(relativeAssetPath).generic_string()] = std::move(unique);
}

const std::vector<std::string> &ContentCollections::members(std::string_view name) const {
    static const std::vector<std::string> empty;
    const auto found = collectionMembers.find(std::string(name));
    return found == collectionMembers.end() ? empty : found->second;
}

const std::vector<std::string> &ContentCollections::tags(std::string_view path) const {
    static const std::vector<std::string> empty;
    const auto found = assetTags.find(std::string(path));
    return found == assetTags.end() ? empty : found->second;
}

const std::unordered_map<std::string, std::vector<std::string>> &
ContentCollections::collections() const noexcept {
    return collectionMembers;
}

} // namespace fps::editor
