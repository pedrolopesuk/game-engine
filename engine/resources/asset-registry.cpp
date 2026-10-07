#include "engine/resources/asset-registry.hpp"

#include "engine/scene/game-object-blueprint.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <system_error>
#include <unordered_set>

namespace fps::resources {
namespace {

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

std::optional<ResourceKind> kindFor(const std::filesystem::path &path) {
    const auto extension = lower(path.extension().string());
    if (extension == ".bmp" || extension == ".png" || extension == ".jpg" || extension == ".jpeg")
        return ResourceKind::Image;
    if (extension == ".gltf" || extension == ".glb" || extension == ".fpsmesh")
        return ResourceKind::Mesh;
    if (extension == ".fpsobj")
        return ResourceKind::GameObject;
    if (extension == ".wav")
        return ResourceKind::Audio;
    if (extension == ".fpsnav")
        return ResourceKind::Navigation;
    if (extension == ".fpstable")
        return ResourceKind::DataTable;
    return std::nullopt;
}

} // namespace

AssetRegistry::AssetRegistry(ResourceManager &resourceManager, std::filesystem::path assetRoot)
    : resources(resourceManager), root(std::filesystem::weakly_canonical(std::move(assetRoot))) {}

void AssetRegistry::scan() {
    entries.clear();
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator it(root, error), end; it != end && !error;
         it.increment(error)) {
        if (it->is_symlink(error) && it->is_directory(error)) {
            it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(error))
            continue;
        auto relative = it->path().lexically_relative(root);
        if (relative == ".fps-resource-index" ||
            relative.string().starts_with(".fps-resource-index."))
            continue;
        upsert(relative);
    }
    if (error)
        throw std::filesystem::filesystem_error("asset registry scan failed", root, error);
    std::sort(entries.begin(), entries.end(),
              [](const auto &a, const auto &b) { return a.id.value < b.id.value; });
}

void AssetRegistry::refresh(const std::filesystem::path &relativePath) {
    if (relativePath.empty() || relativePath.is_absolute() || relativePath.has_root_path() ||
        std::any_of(relativePath.begin(), relativePath.end(),
                    [](const auto &part) { return part == ".."; }))
        throw std::invalid_argument("asset registry refresh requires a confined relative path");
    const auto normalized = relativePath.lexically_normal();
    const auto found = std::find_if(entries.begin(), entries.end(),
                                    [&](const auto &asset) { return asset.path == normalized; });
    std::error_code error;
    if (!std::filesystem::is_regular_file(root / normalized, error)) {
        if (found != entries.end())
            entries.erase(found);
        return;
    }
    upsert(normalized);
    const auto refreshed = std::find_if(entries.begin(), entries.end(), [&](const auto &asset) {
        return asset.path == normalized;
    });
    if (refreshed != entries.end())
        refreshed->state = resources.reload(refreshed->id).state;
    std::sort(entries.begin(), entries.end(),
              [](const auto &a, const auto &b) { return a.id.value < b.id.value; });
}

void AssetRegistry::upsert(const std::filesystem::path &relativePath) {
    const auto kind = kindFor(relativePath);
    if (!kind)
        return;
    std::error_code error;
    const auto path = root / relativePath;
    const auto size = std::filesystem::file_size(path, error);
    if (error)
        return;
    const auto modified = std::filesystem::last_write_time(path, error);
    if (error)
        return;
    RegisteredAsset asset;
    asset.kind = *kind;
    asset.path = relativePath.lexically_normal();
    asset.id = resources.identify(*kind, asset.path);
    asset.size = size;
    asset.modified = modified;
    asset.state = resources.inspect(asset.id).state;
    const auto old = std::find_if(entries.begin(), entries.end(),
                                  [&](const auto &candidate) { return candidate.id == asset.id; });
    if (old == entries.end())
        entries.push_back(std::move(asset));
    else
        *old = std::move(asset);
}

const std::vector<RegisteredAsset> &AssetRegistry::assets() const noexcept {
    return entries;
}

std::vector<ResourceId> AssetRegistry::dependencies(const ResourceId &id) const {
    return resources.inspect(id).dependencies;
}

std::vector<ResourceId> AssetRegistry::referencers(const ResourceId &id) const {
    return resources.inspect(id).dependents;
}

std::vector<ValidationIssue> AssetRegistry::validate(NamingRule namingRule) const {
    std::vector<ValidationIssue> issues;
    std::unordered_set<std::string> known;
    for (const auto &asset : entries)
        known.insert(asset.id.value);
    for (const auto &asset : entries) {
        const auto namingIssue = namingRule ? namingRule(asset) : std::string{};
        if (!namingIssue.empty())
            issues.push_back({asset.id.value, namingIssue});
        ResourceInfo info;
        switch (asset.kind) {
        case ResourceKind::Image:
            info = resources.loadImage(asset.path).info;
            break;
        case ResourceKind::Mesh:
            info = resources.loadMesh(asset.path).info;
            break;
        case ResourceKind::GameObject:
            try {
                const auto resolved = scene::resolveGameObjectInstance(resources, asset.path);
                (void)resolved;
                info = resources.inspect(asset.id);
            } catch (const std::exception &error) {
                info =
                    resources.reportFailure(asset.id, "asset validation", error.what(),
                                            "Repair the Blueprint references and validate again.");
            }
            break;
        case ResourceKind::Audio:
            info = resources.loadAudio(asset.path).info;
            break;
        case ResourceKind::Navigation:
            info = resources.loadNavigation(asset.path).info;
            break;
        case ResourceKind::DataTable:
            info = resources.loadDataTable(asset.path).info;
            break;
        }
        if (info.state != ResourceState::Ready) {
            issues.push_back({asset.id.value, info.diagnostic.describe().empty()
                                                  ? "resource did not reach Ready state"
                                                  : info.diagnostic.describe()});
        }
        for (const auto &dependency : info.dependencies)
            if (!known.contains(dependency.value))
                issues.push_back({asset.id.value, "missing dependency: " + dependency.value});
    }
    return issues;
}

} // namespace fps::resources
