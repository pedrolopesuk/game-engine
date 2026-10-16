#include "engine/resources/asset-registry.hpp"

#include "engine/ai/behavior-tree.hpp"
#include "engine/ai/blackboard.hpp"
#include "engine/resources/data-table.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/scene.hpp"
#include "engine/ui/ui-asset.hpp"
#include "engine/ui/ui-style.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <optional>
#include <sstream>
#include <system_error>
#include <unordered_set>

namespace fps::resources {
namespace {

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

std::string lowerText(std::string_view value) {
    std::string result(value);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

std::string readText(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("cannot read authored reference document: " + path.string());
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void writeText(const std::filesystem::path &path, const std::string &text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file)
        throw std::runtime_error("cannot stage authored reference document: " + path.string());
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.flush();
    if (!file)
        throw std::runtime_error("failed writing staged reference document: " + path.string());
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
    if (extension == ".fpsgraph")
        return ResourceKind::VisualScript;
    if (extension == ".fpsphysmat")
        return ResourceKind::PhysicalMaterial;
    if (extension == ".fpsfx")
        return ResourceKind::Effect;
    if (extension == ".fpscue")
        return ResourceKind::SoundCue;
    if (extension == ".fpsdestruct")
        return ResourceKind::DestructionPreset;
    if (extension == ".fpssettings")
        return ResourceKind::ProjectSettings;
    if (extension == ".fpschar")
        return ResourceKind::Character;
    if (extension == ".fpsweapon")
        return ResourceKind::Weapon;
    if (extension == ".fpsammo")
        return ResourceKind::Ammo;
    if (extension == ".fpsprojectile")
        return ResourceKind::Projectile;
    if (extension == ".fpsitem")
        return ResourceKind::Item;
    if (extension == ".fpsdamage")
        return ResourceKind::DamageTable;
    if (extension == ".fpsui")
        return ResourceKind::Widget;
    if (extension == ".fpsgamemode")
        return ResourceKind::GameMode;
    if (extension == ".fpsmove")
        return ResourceKind::MovementTuning;
    if (extension == ".fpsbb")
        return ResourceKind::Blackboard;
    if (extension == ".fpsuistyle")
        return ResourceKind::UiStyle;
    if (extension == ".fpsbt")
        return ResourceKind::BehaviorTree;
    if (extension == ".fpanim")
        return ResourceKind::AnimationGraph;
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
        case ResourceKind::VisualScript:
        case ResourceKind::AnimationGraph:
            info = resources.loadGraph(asset.kind, asset.path).info;
            break;
        case ResourceKind::PhysicalMaterial:
        case ResourceKind::Effect:
        case ResourceKind::SoundCue:
        case ResourceKind::DestructionPreset:
        case ResourceKind::Character:
        case ResourceKind::Weapon:
        case ResourceKind::Widget:
        case ResourceKind::GameMode:
        case ResourceKind::MovementTuning:
        case ResourceKind::Blackboard:
        case ResourceKind::BehaviorTree:
        case ResourceKind::UiStyle:
        case ResourceKind::Ammo:
        case ResourceKind::Projectile:
        case ResourceKind::Item:
        case ResourceKind::DamageTable:
        case ResourceKind::ProjectSettings: {
            // ADR 0048 content: parse + range-validate the document, then check that every
            // asset it references exists in the inventory.
            const auto text = resources.loadText(asset.kind, asset.path);
            info = text.info;
            if (!text)
                break;
            try {
                std::vector<std::pair<std::string, std::string>> referenced;
                const auto &contents = text.data->contents;
                if (asset.kind == ResourceKind::PhysicalMaterial)
                    referenced = scene::references(scene::parsePhysicalMaterial(contents));
                else if (asset.kind == ResourceKind::Effect)
                    referenced = scene::references(scene::parseEffect(contents));
                else if (asset.kind == ResourceKind::SoundCue)
                    referenced = scene::references(scene::parseSoundCue(contents));
                else if (asset.kind == ResourceKind::DestructionPreset)
                    referenced = scene::references(scene::parseDestructionPreset(contents));
                else if (asset.kind == ResourceKind::Character)
                    referenced = scene::references(scene::parseCharacter(contents));
                else if (asset.kind == ResourceKind::Weapon)
                    referenced = scene::references(scene::parseWeaponPresentation(contents));
                else if (asset.kind == ResourceKind::Ammo)
                    referenced = scene::references(scene::parseAmmo(contents));
                else if (asset.kind == ResourceKind::Projectile)
                    referenced = scene::references(scene::parseProjectile(contents));
                else if (asset.kind == ResourceKind::DamageTable)
                    (void)scene::parseDamageTable(contents);
                else if (asset.kind == ResourceKind::Item)
                    referenced = scene::references(scene::parseItem(contents));
                else if (asset.kind == ResourceKind::Widget)
                    referenced = ui::references(ui::parseUi(contents));
                else if (asset.kind == ResourceKind::UiStyle)
                    (void)ui::parseUiStyle(contents);
                else if (asset.kind == ResourceKind::GameMode)
                    referenced = scene::references(scene::parseGameMode(contents));
                else if (asset.kind == ResourceKind::MovementTuning)
                    referenced = scene::references(scene::parseMovementTuning(contents));
                else if (asset.kind == ResourceKind::Blackboard)
                    (void)ai::parseBlackboard(contents);
                else if (asset.kind == ResourceKind::BehaviorTree)
                    referenced = ai::behaviorTreeReferences(ai::parseBehaviorTree(contents));
                else
                    referenced = scene::references(scene::parseProjectSettings(contents));
                for (const auto &[path, extension] : referenced) {
                    const auto exists = std::any_of(
                        entries.begin(), entries.end(), [&](const RegisteredAsset &candidate) {
                            return candidate.path.generic_string() == path;
                        });
                    if (!exists)
                        issues.push_back({asset.id.value, "missing referenced asset: " + path});
                }
            } catch (const std::exception &error) {
                info = resources.reportFailure(asset.id, "asset validation", error.what(),
                                               "Repair the document fields and validate again.");
            }
            break;
        }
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

std::vector<RegisteredAsset> AssetRegistry::search(const AssetQuery &query) const {
    const auto needle = lowerText(query.text);
    std::vector<RegisteredAsset> matches;
    for (const auto &asset : entries) {
        if (query.kind && asset.kind != *query.kind)
            continue;
        if (query.state && asset.state != *query.state)
            continue;
        std::string searchable =
            lowerText(asset.path.filename().string() + " " + asset.path.generic_string() + " " +
                      resourceKindName(asset.kind));
        if (const auto tags = query.tagsByAsset.find(asset.id.value);
            tags != query.tagsByAsset.end())
            for (const auto &tag : tags->second)
                searchable += " " + lowerText(tag);
        if (!needle.empty() && searchable.find(needle) == std::string::npos)
            continue;
        matches.push_back(asset);
    }
    return matches;
}

void AssetRegistry::renameMove(const std::filesystem::path &from, const std::filesystem::path &to) {
    const auto validateRelative = [](const std::filesystem::path &path) {
        if (path.empty() || path.is_absolute() || path.has_root_path() ||
            std::any_of(path.begin(), path.end(), [](const auto &part) { return part == ".."; }))
            throw std::invalid_argument("asset move requires confined relative paths");
    };
    validateRelative(from);
    validateRelative(to);
    const auto source = (root / from).lexically_normal();
    const auto destination = (root / to).lexically_normal();
    const auto canonicalRoot = std::filesystem::weakly_canonical(root);
    const auto canonicalParent = std::filesystem::weakly_canonical(destination.parent_path());
    const auto rootString = canonicalRoot.generic_string() + "/";
    if (!canonicalParent.generic_string().starts_with(rootString) &&
        canonicalParent != canonicalRoot)
        throw std::invalid_argument("asset destination must remain inside the project asset root");
    if (std::filesystem::is_symlink(source) || !std::filesystem::is_regular_file(source))
        throw std::runtime_error("asset move source does not exist: " + from.generic_string());
    if (std::filesystem::exists(destination))
        throw std::runtime_error("asset move destination already exists: " + to.generic_string());
    if (lower(from.extension().string()) != lower(to.extension().string()))
        throw std::invalid_argument("asset move cannot change the asset file extension");

    struct Edit {
        std::filesystem::path path;
        std::filesystem::path staged;
        std::filesystem::path backup;
    };
    std::vector<Edit> edits;
    const auto projectRoot = root.parent_path();
    const auto oldText = "\"" + from.generic_string() + "\"";
    const auto newText = "\"" + to.generic_string() + "\"";
    try {
        for (std::filesystem::recursive_directory_iterator it(projectRoot), end; it != end; ++it) {
            if (it->is_symlink() && it->is_directory()) {
                it.disable_recursion_pending();
                continue;
            }
            if (!it->is_regular_file())
                continue;
            const auto filename = it->path().filename().string();
            if (filename.find(".content-stage") != std::string::npos ||
                filename.find(".content-backup") != std::string::npos)
                continue;
            const auto extension = lower(it->path().extension().string());
            if (extension != ".fpsobj" && extension != ".fps" && extension != ".fpstable" &&
                extension != ".fpsphysmat" && extension != ".fpsfx" && extension != ".fpscue" &&
                extension != ".fpsdestruct" && extension != ".fpssettings" &&
                extension != ".fpschar" && extension != ".fpsweapon" && extension != ".fpsammo" &&
                extension != ".fpsprojectile" && extension != ".fpsitem" && extension != ".fpsui" &&
                extension != ".fpsgamemode" && extension != ".fpsmove" && extension != ".fpsbb" &&
                extension != ".fpsbt")
                continue;
            if (it->path() == source)
                continue;
            auto original = readText(it->path());
            std::string updated;
            std::size_t cursor = 0;
            bool changed = false;
            while (true) {
                const auto position = original.find(oldText, cursor);
                if (position == std::string::npos)
                    break;
                updated.append(original, cursor, position - cursor);
                updated += newText;
                cursor = position + oldText.size();
                changed = true;
            }
            if (!changed)
                continue;
            updated.append(original, cursor, std::string::npos);
            const auto stem = it->path().stem().string();
            const auto suffix = it->path().extension().string();
            const auto stage = it->path().parent_path() / (stem + ".content-stage" + suffix);
            const auto backup = it->path().parent_path() / (stem + ".content-backup" + suffix);
            if (std::filesystem::exists(stage) || std::filesystem::exists(backup))
                throw std::runtime_error("asset move encountered an existing transaction file");
            edits.push_back({it->path(), stage, backup});
            writeText(stage, updated);
        }

        // Parse staged documents before mutating any project file. The loaders validate the
        // serialized structure; resource resolution is exercised after the destination is moved.
        for (const auto &edit : edits) {
            const auto extension = lower(edit.path.extension().string());
            if (extension == ".fps")
                (void)scene::Scene::load(edit.staged);
            else if (extension == ".fpstable")
                (void)loadDataTable(edit.staged);
            else if (extension == ".fpsobj") {
                auto temporaryRelative = edit.staged.lexically_relative(root);
                (void)scene::loadGameObjectBlueprint(resources, temporaryRelative);
            } else if (extension == ".fpsphysmat")
                (void)scene::parsePhysicalMaterial(readText(edit.staged));
            else if (extension == ".fpsfx")
                (void)scene::parseEffect(readText(edit.staged));
            else if (extension == ".fpscue")
                (void)scene::parseSoundCue(readText(edit.staged));
            else if (extension == ".fpsdestruct")
                (void)scene::parseDestructionPreset(readText(edit.staged));
            else if (extension == ".fpssettings")
                (void)scene::parseProjectSettings(readText(edit.staged));
            else if (extension == ".fpschar")
                (void)scene::parseCharacter(readText(edit.staged));
            else if (extension == ".fpsweapon")
                (void)scene::parseWeaponPresentation(readText(edit.staged));
            else if (extension == ".fpsammo")
                (void)scene::parseAmmo(readText(edit.staged));
            else if (extension == ".fpsprojectile")
                (void)scene::parseProjectile(readText(edit.staged));
            else if (extension == ".fpsitem")
                (void)scene::parseItem(readText(edit.staged));
            else if (extension == ".fpsui")
                (void)ui::parseUi(readText(edit.staged));
            else if (extension == ".fpsgamemode")
                (void)scene::parseGameMode(readText(edit.staged));
            else if (extension == ".fpsmove")
                (void)scene::parseMovementTuning(readText(edit.staged));
            else if (extension == ".fpsbb")
                (void)ai::parseBlackboard(readText(edit.staged));
            else if (extension == ".fpsbt")
                (void)ai::parseBehaviorTree(readText(edit.staged));
        }

        std::filesystem::create_directories(destination.parent_path());
        std::filesystem::rename(source, destination);
        try {
            for (auto &edit : edits) {
                std::filesystem::rename(edit.path, edit.backup);
                std::filesystem::rename(edit.staged, edit.path);
            }
        } catch (...) {
            for (auto it = edits.rbegin(); it != edits.rend(); ++it) {
                std::error_code ignored;
                if (std::filesystem::exists(it->backup, ignored)) {
                    std::filesystem::remove(it->path, ignored);
                    std::filesystem::rename(it->backup, it->path, ignored);
                }
            }
            std::filesystem::rename(destination, source);
            throw;
        }
        for (const auto &edit : edits)
            std::filesystem::remove(edit.backup);
        for (const auto &edit : edits)
            std::filesystem::remove(edit.staged);
        scan();
    } catch (...) {
        for (const auto &edit : edits) {
            std::error_code ignored;
            std::filesystem::remove(edit.staged, ignored);
        }
        throw;
    }
}

} // namespace fps::resources
