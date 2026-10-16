#pragma once

#include "engine/ai/behavior-tree.hpp"
#include "engine/ai/blackboard.hpp"
#include "engine/animation/animation-system.hpp"
#include "engine/gameplay/gameplay-tags.hpp"
#include "engine/navigation/navigation-system.hpp"
#include "engine/resources/asset-registry.hpp"
#include "engine/resources/image.hpp"
#include "engine/resources/mesh.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/scene.hpp"
#include "engine/script/script.hpp"
#include "engine/ui/ui-asset.hpp"
#include "gameplay/fps/player.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <future>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fps::editor {

enum class AssetStatus { Unchecked, Loading, Ready, Stale, Failed, Unsupported, Missing };

struct AssetEntry {
    // Project-relative path is the browser identity; never serialize developer-specific paths.
    std::filesystem::path relativePath;
    std::size_t source = 0;
    std::string type;
    std::string resourceId;
    AssetStatus status = AssetStatus::Unchecked;
    std::string detail = "Not validated. Select Validate to check this asset.";
    // Last write time at scan; lets a rescan keep results for files that did not change.
    std::filesystem::file_time_type modified{};
};

struct AssetThumbnail {
    static constexpr std::uint32_t extent = 24;
    // Axis-aligned block of identical opaque-or-translucent pixels, in thumbnail pixel units
    // (end exclusive). Drawing blocks instead of one rectangle per pixel keeps UI geometry small.
    struct Block {
        std::uint8_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        std::array<std::uint8_t, 4> color{};
    };
    std::vector<std::uint8_t> rgba;
    std::vector<Block> blocks;
};

// Merges equal-colour horizontal runs, then stacks identical runs of consecutive rows. Fully
// transparent pixels produce no block. Computed once per thumbnail, never per frame.
inline std::vector<AssetThumbnail::Block> thumbnailBlocks(const std::vector<std::uint8_t> &rgba) {
    constexpr auto side = AssetThumbnail::extent;
    std::vector<AssetThumbnail::Block> blocks;
    if (rgba.size() != side * side * 4)
        return blocks;
    const auto pixel = [&](std::uint32_t x, std::uint32_t y) {
        const auto offset = (static_cast<std::size_t>(y) * side + x) * 4;
        return std::array<std::uint8_t, 4>{rgba[offset], rgba[offset + 1], rgba[offset + 2],
                                           rgba[offset + 3]};
    };
    // Blocks that ended on the previous row and may continue downwards.
    std::vector<std::size_t> open;
    for (std::uint32_t y = 0; y < side; ++y) {
        std::vector<std::size_t> next;
        for (std::uint32_t x = 0; x < side;) {
            const auto color = pixel(x, y);
            std::uint32_t end = x + 1;
            while (end < side && pixel(end, y) == color)
                ++end;
            if (color[3] != 0) {
                const auto extend = std::find_if(open.begin(), open.end(), [&](std::size_t index) {
                    const auto &block = blocks[index];
                    return block.x0 == x && block.x1 == end && block.color == color;
                });
                if (extend != open.end()) {
                    blocks[*extend].y1 = static_cast<std::uint8_t>(y + 1);
                    next.push_back(*extend);
                } else {
                    blocks.push_back({static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y),
                                      static_cast<std::uint8_t>(end),
                                      static_cast<std::uint8_t>(y + 1), color});
                    next.push_back(blocks.size() - 1);
                }
            }
            x = end;
        }
        open = std::move(next);
    }
    return blocks;
}

// Editor-only browser for project assets plus explicit linked source folders. Refresh/Validate are
// explicit; drawing never rescans/imports. Source paths stay editor preferences; scenes only refer
// to project-owned cooked assets. No placeholder import success.
class AssetBrowser {
    struct Root {
        std::filesystem::path path;
        std::string label;
    };

  public:
    explicit AssetBrowser(std::filesystem::path root, resources::ResourceManager *manager = nullptr)
        : roots{{std::move(root), "assets"}}, resourceManager(manager) {}

    void setResourceManager(resources::ResourceManager &manager) {
        resourceManager = &manager;
        refresh();
    }

    const std::vector<AssetEntry> &entries() const {
        return items;
    }
    void updateNavigationStaleness(std::uint64_t sourceSignature) {
        if (!resourceManager)
            return;
        for (auto &entry : items) {
            if (entry.source != 0 || entry.type != "Navigation")
                continue;
            const auto resource = resourceManager->loadNavigation(entry.relativePath);
            entry.resourceId = resource.info.id.value;
            if (!resource) {
                entry.status = statusFor(resource.info.state);
                entry.detail = resource.info.diagnostic.describe();
            } else if (resource.data->sourceSignature != sourceSignature) {
                entry.status = AssetStatus::Stale;
                entry.detail = "Stale: source collider/settings signature differs from the active "
                               "scene. Use Bake Navigation to rebuild this resource.";
            } else {
                entry.status = AssetStatus::Ready;
                entry.detail = "Ready: versioned Detour navigation tile; source signature matches "
                               "the active scene.";
            }
        }
    }
    const std::string &scanError() const {
        return error;
    }
    resources::ResourceInfo resourceInfo(std::size_t index) const {
        const auto &entry = items.at(index);
        if (!resourceManager || entry.source != 0 ||
            (entry.type != "Image" && entry.type != "3D Model" && entry.type != "Game Object" &&
             entry.type != "Audio" && entry.type != "Navigation" && entry.type != "Data Table" &&
             entry.type != "Visual Script Graph" && entry.type != "Animation Graph" &&
             entry.type != "Blackboard" && entry.type != "Behavior Tree"))
            return {};
        return resourceManager->inspect(resourceIdFor(entry));
    }
    const AssetThumbnail *thumbnail(std::size_t index) {
        pollThumbnails();
        if (index >= items.size())
            return nullptr;
        const auto found = thumbnails.find(identity(items[index]));
        return found == thumbnails.end() ? nullptr : &found->second;
    }
    std::size_t sourceCount() const {
        return roots.size();
    }
    void removeLinkedFolder(std::size_t source) {
        if (source == 0 || source >= roots.size())
            throw std::runtime_error("the project assets folder cannot be unlinked");
        roots.erase(roots.begin() + static_cast<std::ptrdiff_t>(source));
    }
    const std::string &sourceName(std::size_t source) const {
        return roots.at(source).label;
    }
    const std::filesystem::path &sourcePath(std::size_t source) const {
        return roots.at(source).path;
    }
    void setProjectRoot(const std::filesystem::path &path) {
        const auto canonical = std::filesystem::canonical(path);
        if (!std::filesystem::is_directory(canonical))
            throw std::runtime_error("project asset root must be an existing directory");
        auto label = canonical.filename().string();
        if (label.empty())
            label = "assets";
        roots[0] = {canonical, std::move(label)};
        refresh();
    }
    void addLinkedFolder(const std::filesystem::path &path) {
        const auto canonical = std::filesystem::canonical(path);
        if (!std::filesystem::is_directory(canonical))
            throw std::runtime_error("linked source must be a directory");
        for (const auto &root : roots) {
            std::error_code fsError;
            if (std::filesystem::equivalent(root.path, canonical, fsError) && !fsError)
                return;
        }
        auto label = canonical.filename().string();
        if (label.empty())
            label = canonical.root_name().string();
        const auto base = label;
        std::size_t suffix = 2;
        while (std::any_of(roots.begin(), roots.end(),
                           [&](const Root &root) { return root.label == label; }))
            label = base + " (" + std::to_string(suffix++) + ")";
        roots.push_back({canonical, std::move(label)});
    }
    std::string importModel(std::size_t index, const std::filesystem::path &projectAssets) const {
        return importModelWithMaterial(index, projectAssets).meshAsset;
    }
    resources::ImportedModel
    importModelWithMaterial(std::size_t index, const std::filesystem::path &projectAssets) const {
        const auto &entry = items.at(index);
        const auto extension = lower(entry.relativePath.extension().string());
        if (extension != ".glb" && extension != ".gltf" && extension != ".fpsmesh")
            throw std::runtime_error("only static GLB/glTF models can be dragged into the scene");
        auto imported =
            resources::importModel(roots.at(entry.source).path, entry.relativePath, projectAssets);
        if (resourceManager &&
            std::filesystem::equivalent(projectAssets, resourceManager->projectRoot())) {
            const auto meshId =
                resourceManager->identify(resources::ResourceKind::Mesh, imported.meshAsset);
            resourceManager->registerImportSource(meshId, sourceReference(entry));
            if (!imported.baseColorTexture.empty()) {
                const auto textureId = resourceManager->identify(resources::ResourceKind::Image,
                                                                 imported.baseColorTexture);
                auto source = entry;
                source.relativePath = imported.baseColorSource;
                resourceManager->registerImportSource(textureId, sourceReference(source));
                resourceManager->registerImportDependency(meshId, textureId);
            }
        }
        return imported;
    }
    std::string importTexture(std::size_t index, const std::filesystem::path &projectAssets) const {
        const auto &entry = items.at(index);
        const auto extension = lower(entry.relativePath.extension().string());
        if (extension != ".bmp" && extension != ".png" && extension != ".jpg" &&
            extension != ".jpeg")
            throw std::runtime_error("texture drop supports validated BMP, PNG and JPEG images");
        const auto imported =
            resources::importImage(roots.at(entry.source).path, entry.relativePath, projectAssets);
        if (resourceManager &&
            std::filesystem::equivalent(projectAssets, resourceManager->projectRoot())) {
            const auto id = resourceManager->identify(resources::ResourceKind::Image, imported);
            resourceManager->registerImportSource(id, sourceReference(entry));
        }
        return imported;
    }

    void refresh() {
        if (resourceManager)
            (void)resourceManager->refresh();
        // Rescans keep validation results for unchanged files (same source, path and write time),
        // so reopening the drawer or refreshing does not discard work already done.
        auto previous = std::move(items);
        items.clear();
        error.clear();
        try {
            for (std::size_t source = 0; source < roots.size(); ++source) {
                const auto root = std::filesystem::canonical(roots[source].path);
                if (!std::filesystem::is_directory(root))
                    throw std::runtime_error("linked asset root is not a directory");
                std::size_t visited = 0;
                for (auto iterator = std::filesystem::recursive_directory_iterator(root);
                     iterator != std::filesystem::recursive_directory_iterator(); ++iterator) {
                    if (++visited > 4096 || items.size() >= 512) {
                        error = "Asset list limit reached (512 files / 4096 entries per source). "
                                "Remove files or link a smaller folder.";
                        break;
                    }
                    const auto &file = *iterator;
                    const bool link = file.is_symlink();
                    const auto relative = file.path().lexically_relative(root);
                    if (source == 0 && (relative == ".fps-resource-index" ||
                                        relative == ".fps-resource-index.tmp" ||
                                        relative == ".fps-resource-index.bak"))
                        continue;
                    if (file.is_directory()) {
                        if (link)
                            iterator.disable_recursion_pending();
                        continue;
                    }
                    if (!file.is_regular_file() && !link)
                        continue;
                    AssetEntry asset{relative, source, typeFor(relative)};
                    asset.resourceId = resourceIdentity(asset);
                    std::error_code timeError;
                    asset.modified = std::filesystem::last_write_time(file.path(), timeError);
                    try {
                        (void)resolve(roots[source].path, relative);
                        const auto prior = std::find_if(
                            previous.begin(), previous.end(), [&](const AssetEntry &entry) {
                                return entry.source == source && entry.relativePath == relative;
                            });
                        if (!timeError && prior != previous.end() &&
                            prior->modified == asset.modified &&
                            prior->status != AssetStatus::Missing) {
                            asset.status = prior->status;
                            asset.detail = prior->detail;
                        }
                        if (source == 0 && resourceManager &&
                            (asset.type == "Image" || asset.type == "3D Model" ||
                             asset.type == "Game Object" || asset.type == "Audio" ||
                             asset.type == "Navigation" || asset.type == "Data Table" ||
                             asset.type == "Visual Script Graph" ||
                             asset.type == "Animation Graph" || asset.type == "Blackboard" ||
                             asset.type == "Behavior Tree")) {
                            const auto info = resourceManager->inspect(resourceIdFor(asset));
                            if (info.diagnostic.code != resources::ResourceError::NotResident) {
                                asset.status = statusFor(info.state);
                                asset.detail = info.state == resources::ResourceState::Ready
                                                   ? "Resource " + info.id.value + " is ready."
                                                   : info.diagnostic.describe();
                            }
                        }
                    } catch (const std::exception &reason) {
                        asset.status = AssetStatus::Failed;
                        asset.detail = reason.what();
                    }
                    items.push_back(std::move(asset));
                }
            }
            // Required runtime files remain visible even when absent from the directory listing.
            for (const auto *required :
                 {"checker.bmp", "player.cfg", "weapon.cfg", "test-rifle.fpsobj"}) {
                if (std::none_of(items.begin(), items.end(), [&](const AssetEntry &entry) {
                        return entry.source == 0 && entry.relativePath == required;
                    })) {
                    AssetEntry missing{required, 0, typeFor(required)};
                    missing.resourceId = resourceIdentity(missing);
                    missing.status = AssetStatus::Missing;
                    missing.detail =
                        "Missing required asset. Rebuild fps_assets and keep assets beside the "
                        "executable.";
                    items.push_back(std::move(missing));
                }
            }
            if (resourceManager) {
                for (const auto &resource : resourceManager->resources()) {
                    if (resource.diagnostic.code != resources::ResourceError::MissingFile)
                        continue;
                    const auto relative = std::filesystem::path(resource.id.relativePath);
                    const auto listed =
                        std::any_of(items.begin(), items.end(), [&](const AssetEntry &entry) {
                            return entry.source == 0 && entry.relativePath == relative;
                        });
                    if (listed)
                        continue;
                    AssetEntry missing{relative, 0, typeFor(relative)};
                    missing.resourceId = resource.id.value;
                    missing.status = AssetStatus::Missing;
                    missing.detail = resource.diagnostic.describe();
                    items.push_back(std::move(missing));
                }
            }
            std::sort(items.begin(), items.end(), [](const AssetEntry &a, const AssetEntry &b) {
                return a.source != b.source
                           ? a.source < b.source
                           : a.relativePath.generic_string() < b.relativePath.generic_string();
            });
            ++thumbnailGeneration;
            thumbnails.clear();
            startThumbnailJob();
        } catch (const std::exception &reason) {
            error = std::string("Asset scan failed: ") + reason.what() +
                    "; rebuild fps_assets and check the executable-relative assets directory.";
        }
    }

    void renameMove(const std::filesystem::path &from, const std::filesystem::path &to) {
        if (!resourceManager || roots.empty())
            throw std::runtime_error("asset move requires an active project ResourceManager");
        resources::AssetRegistry registry(*resourceManager, roots.front().path);
        registry.scan();
        registry.renameMove(from, to);
        refresh();
    }

    // ADR 0048 gameplay content kinds, keyed by Content type label.
    static std::optional<resources::ResourceKind> contentKind(const std::string &type) {
        if (type == "Physical Material")
            return resources::ResourceKind::PhysicalMaterial;
        if (type == "Effect")
            return resources::ResourceKind::Effect;
        if (type == "Sound Cue")
            return resources::ResourceKind::SoundCue;
        if (type == "Destruction Preset")
            return resources::ResourceKind::DestructionPreset;
        if (type == "Project Settings")
            return resources::ResourceKind::ProjectSettings;
        if (type == "Character")
            return resources::ResourceKind::Character;
        if (type == "Weapon")
            return resources::ResourceKind::Weapon;
        if (type == "Ammo")
            return resources::ResourceKind::Ammo;
        if (type == "Projectile")
            return resources::ResourceKind::Projectile;
        if (type == "Item")
            return resources::ResourceKind::Item;
        if (type == "Widget Blueprint")
            return resources::ResourceKind::Widget;
        if (type == "Blackboard")
            return resources::ResourceKind::Blackboard;
        if (type == "Behavior Tree")
            return resources::ResourceKind::BehaviorTree;
        return std::nullopt;
    }

    void validate(std::size_t index) {
        auto &entry = items.at(index);
        try {
            const auto extension = lower(entry.relativePath.extension().string());
            const auto name = lower(entry.relativePath.filename().string());
            if (const auto kind = contentKind(entry.type);
                kind && entry.source == 0 && resourceManager) {
                // Re-read so edits made in the asset editors are what gets validated.
                const auto resource = resourceManager->reloadGraph(*kind, entry.relativePath);
                entry.resourceId = resource.info.id.value;
                entry.status = statusFor(resource.info.state);
                if (!resource) {
                    entry.detail = resource.info.diagnostic.describe();
                    return;
                }
                try {
                    const auto &text = resource.data->contents;
                    std::string summary;
                    if (*kind == resources::ResourceKind::PhysicalMaterial) {
                        const auto material = scene::parsePhysicalMaterial(text);
                        summary = material.name + "; friction " +
                                  std::to_string(material.friction) + ", density " +
                                  std::to_string(material.density) + " kg/m3, bullet x" +
                                  std::to_string(material.multiplier(scene::DamageType::Bullet)) +
                                  ", explosive x" +
                                  std::to_string(material.multiplier(scene::DamageType::Explosive));
                    } else if (*kind == resources::ResourceKind::Effect) {
                        const auto effect = scene::parseEffect(text);
                        summary = effect.name + "; " + std::to_string(effect.emitters.size()) +
                                  " emitters";
                    } else if (*kind == resources::ResourceKind::SoundCue) {
                        const auto cue = scene::parseSoundCue(text);
                        summary =
                            cue.name + "; " + std::to_string(cue.clips.size()) + " clip variations";
                    } else if (*kind == resources::ResourceKind::DestructionPreset) {
                        const auto preset = scene::parseDestructionPreset(text);
                        summary = preset.name + "; " +
                                  scene::destructionModeNames[static_cast<int>(preset.mode)].name +
                                  " mode, health " + std::to_string(preset.health);
                    } else if (*kind == resources::ResourceKind::Character) {
                        const auto character = scene::parseCharacter(text);
                        summary = character.name + "; body " + character.bodyMesh + ", " +
                                  std::to_string(character.hiddenJoints.size()) +
                                  " first-person hidden joints";
                    } else if (*kind == resources::ResourceKind::Weapon) {
                        const auto weapon = scene::parseWeaponPresentation(text);
                        summary = weapon.name + "; mesh " + weapon.mesh + ", " +
                                  std::to_string(weapon.reload.size()) + " reload keyframes";
                    } else if (*kind == resources::ResourceKind::Ammo) {
                        const auto ammo = scene::parseAmmo(text);
                        summary = ammo.name + "; stack " + std::to_string(ammo.maxStack) +
                                  ", penetration " + std::to_string(ammo.penetrationDepth) + " m";
                    } else if (*kind == resources::ResourceKind::Projectile) {
                        const auto projectile = scene::parseProjectile(text);
                        summary = projectile.name + "; " + std::to_string(projectile.speed) +
                                  " m/s, " + std::to_string(projectile.bounces) + " bounces";
                    } else if (*kind == resources::ResourceKind::Item) {
                        const auto item = scene::parseItem(text);
                        summary = item.name + "; stack " + std::to_string(item.maxStack) +
                                  (item.weaponSlot > 0
                                       ? ", weapon slot " + std::to_string(item.weaponSlot)
                                       : std::string("; not a weapon"));
                    } else if (*kind == resources::ResourceKind::Widget) {
                        const auto widget = fps::ui::parseUi(text);
                        summary = std::to_string(fps::ui::countWidgets(widget.root)) + " widgets" +
                                  (widget.graph.empty() ? "; no graph" : "; graph " + widget.graph);
                    } else if (*kind == resources::ResourceKind::Blackboard) {
                        const auto blackboard = ai::parseBlackboard(text);
                        summary = blackboard.name + "; " +
                                  std::to_string(blackboard.entries.size()) + " keys";
                    } else if (*kind == resources::ResourceKind::BehaviorTree) {
                        const auto tree = ai::parseBehaviorTree(text);
                        summary = tree.name;
                    } else {
                        const auto settings = scene::parseProjectSettings(text);
                        summary = "default material '" + settings.defaultPhysicalMaterial +
                                  "'; debris budget " + std::to_string(settings.debrisBudget);
                    }
                    entry.detail = "Resource " + entry.resourceId + ": " + summary + ". Ready.";
                } catch (const std::exception &error) {
                    const auto id = resourceManager->identify(*kind, entry.relativePath);
                    const auto info = resourceManager->reportFailure(
                        id, "validate gameplay content", error.what(),
                        "Fix the asset in its editor, then Validate again.");
                    entry.status = statusFor(info.state);
                    entry.detail = info.diagnostic.describe();
                }
                return;
            }
            if (entry.source == 0 && resourceManager &&
                (entry.type == "Image" || entry.type == "3D Model" || entry.type == "Audio" ||
                 entry.type == "Navigation" || entry.type == "Data Table" ||
                 entry.type == "Visual Script Graph" || entry.type == "Animation Graph")) {
                if (entry.type == "Image") {
                    const auto resource = resourceManager->loadImage(entry.relativePath);
                    entry.resourceId = resource.info.id.value;
                    entry.status = statusFor(resource.info.state);
                    if (resource)
                        entry.detail = "Resource " + entry.resourceId + ": RGBA8 image " +
                                       std::to_string(resource.data->width) + " x " +
                                       std::to_string(resource.data->height) + ". Ready.";
                    else
                        entry.detail = resource.info.diagnostic.describe();
                } else if (entry.type == "3D Model") {
                    const auto resource = resourceManager->loadMesh(entry.relativePath);
                    entry.resourceId = resource.info.id.value;
                    entry.status = statusFor(resource.info.state);
                    if (resource)
                        entry.detail = "Resource " + entry.resourceId + ": static triangle mesh, " +
                                       std::to_string(resource.data->vertices.size()) +
                                       " vertices / " +
                                       std::to_string(resource.data->indices.size() / 3) +
                                       " triangles; Ready.";
                    else
                        entry.detail = resource.info.diagnostic.describe();
                } else if (entry.type == "Navigation") {
                    const auto resource = resourceManager->loadNavigation(entry.relativePath);
                    entry.resourceId = resource.info.id.value;
                    entry.status = statusFor(resource.info.state);
                    if (resource) {
                        navigation::NavigationSystem runtime(*resource.data);
                        if (runtime.debugTriangles().empty())
                            throw std::runtime_error(
                                "navigation tile contains no walkable polygons");
                        entry.detail = "Resource " + entry.resourceId +
                                       ": versioned Detour tile, " +
                                       std::to_string(resource.data->tileData.size()) + " bytes; " +
                                       "source signature " +
                                       std::to_string(resource.data->sourceSignature) + ".";
                    } else {
                        entry.detail = resource.info.diagnostic.describe();
                    }
                } else if (entry.type == "Data Table") {
                    const auto resource = resourceManager->loadDataTable(entry.relativePath);
                    entry.resourceId = resource.info.id.value;
                    entry.status = statusFor(resource.info.state);
                    if (resource) {
                        entry.detail = "Resource " + entry.resourceId + ": BotTuning table, " +
                                       std::to_string(resource.data->botTuningRows.size()) +
                                       " typed rows.";
                        for (const auto &row : resource.data->botTuningRows)
                            entry.detail += "\n" + row.name + " | speed " +
                                            std::to_string(row.speed) + " | range " +
                                            std::to_string(row.perceptionRange) + " | reaction " +
                                            std::to_string(row.reactionSeconds) + " | aim error " +
                                            std::to_string(row.aimErrorDegrees) + " | engage " +
                                            std::to_string(row.engageDistance);
                    } else {
                        entry.detail = resource.info.diagnostic.describe();
                    }
                } else if (entry.type == "Visual Script Graph" || entry.type == "Animation Graph") {
                    const auto kind = entry.type == "Visual Script Graph"
                                          ? resources::ResourceKind::VisualScript
                                          : resources::ResourceKind::AnimationGraph;
                    const auto resource = resourceManager->loadGraph(kind, entry.relativePath);
                    entry.resourceId = resource.info.id.value;
                    entry.status = statusFor(resource.info.state);
                    if (resource) {
                        try {
                            if (kind == resources::ResourceKind::VisualScript) {
                                const auto graph = script::deserialize(resource.data->contents);
                                const auto program = script::compile(graph);
                                if (!program.valid())
                                    throw std::runtime_error(program.diagnostics.front().message);
                                entry.detail = "Resource " + entry.resourceId + ": compiled " +
                                               std::to_string(program.instructions.size()) +
                                               " bounded instructions; Ready.";
                            } else {
                                (void)animation::loadGraph(roots[0].path / entry.relativePath);
                                entry.detail = "Resource " + entry.resourceId +
                                               ": versioned animation graph parsed; mesh-specific "
                                               "validation occurs on Blueprint assignment.";
                            }
                        } catch (const std::exception &error) {
                            const auto id = resourceManager->identify(kind, entry.relativePath);
                            const auto info = resourceManager->reportFailure(
                                id, "validate graph", error.what(),
                                "Fix the graph document, then Validate again.");
                            entry.status = statusFor(info.state);
                            entry.detail = info.diagnostic.describe();
                        }
                    } else {
                        entry.detail = resource.info.diagnostic.describe();
                    }
                } else {
                    const auto resource = resourceManager->loadAudio(entry.relativePath);
                    entry.resourceId = resource.info.id.value;
                    entry.status = statusFor(resource.info.state);
                    if (resource)
                        entry.detail = "Resource " + entry.resourceId + ": PCM16 mono WAV, " +
                                       std::to_string(resource.data->sampleRate) + " Hz, " +
                                       std::to_string(resource.data->frameCount) + " frames / " +
                                       std::to_string(resource.data->durationSeconds) +
                                       " seconds; Ready.";
                    else
                        entry.detail = resource.info.diagnostic.describe();
                }
                return;
            }
            if (entry.source == 0 && resourceManager && entry.type == "Game Object") {
                const auto resolved =
                    scene::resolveGameObjectInstance(*resourceManager, entry.relativePath);
                const auto id = resourceManager->identify(resources::ResourceKind::GameObject,
                                                          entry.relativePath);
                entry.resourceId = id.value;
                entry.detail = "Ready: " + resolved.displayName + "; " +
                               std::to_string(resolved.components.size()) +
                               " typed components; resource references validated.";
                entry.status = AssetStatus::Ready;
                return;
            }
            const auto path = resolve(roots.at(entry.source).path, entry.relativePath);
            if ((name == "player.cfg" || name == "weapon.cfg") &&
                lower(path.filename().string()) != name) {
                throw std::runtime_error(
                    "tuning symlink must retain its player.cfg/weapon.cfg filename; "
                    "remove the renamed alias and Refresh");
            }
            if (extension == ".bmp" || extension == ".png" || extension == ".jpg" ||
                extension == ".jpeg") {
                const auto image =
                    resources::loadImage(roots.at(entry.source).path, entry.relativePath);
                entry.detail = "Ready: RGBA8 image " + std::to_string(image.width) + " x " +
                               std::to_string(image.height) + ". Ready for material assignment.";
            } else if (extension == ".wav") {
                const auto clip =
                    resources::loadAudioClip(roots.at(entry.source).path, entry.relativePath);
                entry.detail =
                    "Ready: PCM16 mono WAV, " + std::to_string(clip.sampleRate) + " Hz, " +
                    std::to_string(clip.frameCount) + " frames / " +
                    std::to_string(clip.durationSeconds) +
                    " seconds. Copy under the project asset root to use it in a Blueprint.";
            } else if (name == "player.cfg") {
                const auto config = gameplay::loadPlayerConfig(path.parent_path());
                entry.detail = "Ready: player speed " + std::to_string(config.speed) +
                               " m/s; sprint " + std::to_string(config.sprintSpeed) + " m/s.";
            } else if (name == "weapon.cfg") {
                const auto config = gameplay::loadWeaponConfig(path.parent_path());
                entry.detail = "Ready: " + config.displayName + "; damage " +
                               std::to_string(config.damage) + "; magazine " +
                               std::to_string(config.magazine) + "; reload " +
                               std::to_string(config.reloadSeconds) + " s.";
            } else if (extension == ".fptags") {
                gameplay::GameplayTagRegistry registry;
                registry.load(path);
                entry.detail = "Ready: " + std::to_string(registry.tags().size()) +
                               " canonical gameplay tags; hierarchy and stable IDs validated.";
            } else if (extension == ".fps") {
                if (std::filesystem::file_size(path) > 16 * 1024 * 1024) {
                    throw std::runtime_error(
                        "scene validation limit is 16 MiB; reduce the scene file");
                }
                const auto scene = scene::Scene::load(path);
                entry.detail = "Ready: scene with " + std::to_string(scene.entities().size()) +
                               " entities; validated by the scene loader.";
            } else if (extension == ".gltf" || extension == ".glb" || extension == ".fpsmesh") {
                const auto mesh =
                    resources::loadMesh(roots.at(entry.source).path, entry.relativePath);
                entry.detail = "Ready: static triangle mesh, " +
                               std::to_string(mesh.vertices.size()) + " vertices / " +
                               std::to_string(mesh.indices.size() / 3) + " triangles; bounds " +
                               std::to_string(mesh.authoredSize.x) + " x " +
                               std::to_string(mesh.authoredSize.y) + " x " +
                               std::to_string(mesh.authoredSize.z) + " m.";
            } else {
                entry.status = AssetStatus::Unsupported;
                entry.detail =
                    "No importer for this asset yet. Supported: BMP/PNG/JPEG images, "
                    "PCM16 mono WAV, static triangle GLB/glTF, game-object .fpsobj, player.cfg, "
                    "weapon.cfg, navigation .fpsnav, .fpstable tables, .fptags registries, .fps "
                    "scenes and gameplay content (.fpsphysmat, .fpsfx, .fpscue, .fpsdestruct, "
                    ".fpssettings).";
                return;
            }
            entry.status = AssetStatus::Ready;
        } catch (const std::exception &reason) {
            std::error_code ignored;
            entry.status =
                std::filesystem::exists(roots.at(entry.source).path / entry.relativePath, ignored)
                    ? AssetStatus::Failed
                    : AssetStatus::Missing;
            entry.detail = std::string("Validation failed: ") + reason.what();
        }
    }

    void reload(std::size_t index) {
        auto &entry = items.at(index);
        if (contentKind(entry.type)) {
            validate(index); // validation re-reads gameplay content documents
            return;
        }
        if (resourceManager && entry.source == 0 &&
            (entry.type == "Image" || entry.type == "3D Model" || entry.type == "Game Object" ||
             entry.type == "Audio" || entry.type == "Navigation" || entry.type == "Data Table" ||
             entry.type == "Visual Script Graph" || entry.type == "Animation Graph")) {
            const auto id = resourceIdFor(entry);
            const auto info = resourceManager->reload(id);
            entry.resourceId = info.id.value;
            entry.status = statusFor(info.state);
            entry.detail = info.state == resources::ResourceState::Ready
                               ? "Resource " + info.id.value + " reloaded successfully."
                               : info.diagnostic.describe();
            if (entry.type == "Game Object")
                validate(index);
            else if (entry.type == "Navigation")
                validate(index);
            return;
        }
        validate(index);
    }

  private:
    std::vector<Root> roots;
    std::vector<AssetEntry> items;
    std::string error;
    resources::ResourceManager *resourceManager = nullptr;
    using ThumbnailMap = std::unordered_map<std::string, AssetThumbnail>;
    std::jthread thumbnailWorker;
    std::future<std::pair<std::uint64_t, ThumbnailMap>> thumbnailResult;
    ThumbnailMap thumbnails;
    std::uint64_t thumbnailGeneration = 0;

    static std::string identity(const AssetEntry &entry) {
        return std::to_string(entry.source) + ":" + entry.relativePath.generic_string();
    }

    std::string sourceReference(const AssetEntry &entry) const {
        const auto kind = entry.source == 0 ? "project://" : "source://";
        const auto path = entry.source == 0 ? entry.relativePath.generic_string()
                                            : roots.at(entry.source).label + "/" +
                                                  entry.relativePath.generic_string();
        return kind + path;
    }

    resources::ResourceId resourceIdFor(const AssetEntry &entry) const {
        if (entry.type == "Image")
            return resourceManager->identify(resources::ResourceKind::Image, entry.relativePath);
        if (entry.type == "3D Model")
            return resourceManager->identify(resources::ResourceKind::Mesh, entry.relativePath);
        if (entry.type == "Game Object")
            return resourceManager->identify(resources::ResourceKind::GameObject,
                                             entry.relativePath);
        if (entry.type == "Audio")
            return resourceManager->identify(resources::ResourceKind::Audio, entry.relativePath);
        if (entry.type == "Navigation")
            return resourceManager->identify(resources::ResourceKind::Navigation,
                                             entry.relativePath);
        if (entry.type == "Data Table")
            return resourceManager->identify(resources::ResourceKind::DataTable,
                                             entry.relativePath);
        if (entry.type == "Visual Script Graph")
            return resourceManager->identify(resources::ResourceKind::VisualScript,
                                             entry.relativePath);
        if (entry.type == "Animation Graph")
            return resourceManager->identify(resources::ResourceKind::AnimationGraph,
                                             entry.relativePath);
        if (const auto kind = contentKind(entry.type))
            return resourceManager->identify(*kind, entry.relativePath);
        throw std::runtime_error("asset type has no runtime resource identity");
    }

    std::string resourceIdentity(const AssetEntry &entry) const {
        if (entry.source != 0)
            return "source://" + roots.at(entry.source).label + "/" +
                   entry.relativePath.generic_string();
        if (resourceManager && entry.type == "Image")
            return resourceManager->identify(resources::ResourceKind::Image, entry.relativePath)
                .value;
        if (resourceManager && entry.type == "3D Model")
            return resourceManager->identify(resources::ResourceKind::Mesh, entry.relativePath)
                .value;
        if (resourceManager && entry.type == "Game Object")
            return resourceManager
                ->identify(resources::ResourceKind::GameObject, entry.relativePath)
                .value;
        if (resourceManager && entry.type == "Audio")
            return resourceManager->identify(resources::ResourceKind::Audio, entry.relativePath)
                .value;
        if (resourceManager && entry.type == "Navigation")
            return resourceManager
                ->identify(resources::ResourceKind::Navigation, entry.relativePath)
                .value;
        if (resourceManager && entry.type == "Data Table")
            return resourceManager->identify(resources::ResourceKind::DataTable, entry.relativePath)
                .value;
        if (resourceManager && entry.type == "Visual Script Graph")
            return resourceManager
                ->identify(resources::ResourceKind::VisualScript, entry.relativePath)
                .value;
        if (resourceManager && entry.type == "Animation Graph")
            return resourceManager
                ->identify(resources::ResourceKind::AnimationGraph, entry.relativePath)
                .value;
        if (resourceManager && contentKind(entry.type))
            return resourceManager->identify(*contentKind(entry.type), entry.relativePath).value;
        if (entry.type == "Scene")
            return "scene://" + entry.relativePath.generic_string();
        if (entry.type == "Player tuning" || entry.type == "Weapon tuning")
            return "config://" + entry.relativePath.generic_string();
        return {};
    }

    static AssetStatus statusFor(resources::ResourceState state) {
        switch (state) {
        case resources::ResourceState::Missing:
            return AssetStatus::Missing;
        case resources::ResourceState::Loading:
            return AssetStatus::Loading;
        case resources::ResourceState::Ready:
            return AssetStatus::Ready;
        case resources::ResourceState::Failed:
            return AssetStatus::Failed;
        }
        return AssetStatus::Failed;
    }

    void pollThumbnails() {
        if (thumbnailResult.valid() &&
            thumbnailResult.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try {
                auto [generation, completed] = thumbnailResult.get();
                if (generation == thumbnailGeneration)
                    thumbnails.insert(std::make_move_iterator(completed.begin()),
                                      std::make_move_iterator(completed.end()));
            } catch (const std::exception &) {
                // Preview generation is optional; validation still exposes the asset's real error.
            }
            if (thumbnailWorker.joinable())
                thumbnailWorker.join();
        }
    }

    void startThumbnailJob() {
        if (thumbnailWorker.joinable()) {
            thumbnailWorker.request_stop();
            thumbnailWorker.join(); // The worker checks cancellation between bounded asset decodes.
            if (thumbnailResult.valid()) {
                try {
                    (void)thumbnailResult.get();
                } catch (const std::exception &) {
                }
            }
        }
        const auto entries = items;
        std::vector<std::filesystem::path> rootsSnapshot;
        rootsSnapshot.reserve(roots.size());
        for (const auto &root : roots)
            rootsSnapshot.push_back(root.path);
        const auto generation = thumbnailGeneration;
        auto promise = std::make_shared<std::promise<std::pair<std::uint64_t, ThumbnailMap>>>();
        thumbnailResult = promise->get_future();
        thumbnailWorker = std::jthread([entries, rootsSnapshot, generation,
                                        promise](std::stop_token stop) {
            try {
                ThumbnailMap result;
                constexpr auto side = AssetThumbnail::extent;
                for (const auto &entry : entries) {
                    if (stop.stop_requested())
                        break;
                    try {
                        const auto extension = lower(entry.relativePath.extension().string());
                        AssetThumbnail thumbnail;
                        thumbnail.rgba.assign(side * side * 4, 0);
                        if (extension == ".bmp" || extension == ".png" || extension == ".jpg" ||
                            extension == ".jpeg") {
                            const auto image = resources::loadImage(rootsSnapshot.at(entry.source),
                                                                    entry.relativePath);
                            for (std::uint32_t y = 0; y < side; ++y) {
                                for (std::uint32_t x = 0; x < side; ++x) {
                                    const auto sx =
                                        std::min(image.width - 1, x * image.width / side);
                                    const auto sy =
                                        std::min(image.height - 1, y * image.height / side);
                                    const auto source =
                                        (static_cast<std::size_t>(sy) * image.width + sx) * 4;
                                    const auto target =
                                        (static_cast<std::size_t>(y) * side + x) * 4;
                                    std::copy_n(image.pixels.begin() +
                                                    static_cast<std::ptrdiff_t>(source),
                                                4,
                                                thumbnail.rgba.begin() +
                                                    static_cast<std::ptrdiff_t>(target));
                                }
                            }
                        } else if (extension == ".gltf" || extension == ".glb" ||
                                   extension == ".fpsmesh") {
                            const auto mesh = resources::loadMesh(rootsSnapshot.at(entry.source),
                                                                  entry.relativePath);
                            // Previews are approximate and cap raster work for dense source meshes.
                            constexpr std::size_t previewTriangleLimit = 20000;
                            for (std::size_t index = 0; index + 2 < mesh.indices.size() &&
                                                        index / 3 < previewTriangleLimit;
                                 index += 3) {
                                std::array<std::array<float, 2>, 3> p{};
                                for (std::size_t corner = 0; corner < 3; ++corner) {
                                    const auto &v = mesh.vertices.at(mesh.indices[index + corner]);
                                    p[corner] = {(v.position.x * .82f + .5f) * side,
                                                 (.5f - v.position.y * .82f) * side};
                                }
                                const auto minX = static_cast<int>(std::max(
                                    0.f, std::floor(std::min({p[0][0], p[1][0], p[2][0]}))));
                                const auto maxX = static_cast<int>(
                                    std::min(static_cast<float>(side - 1),
                                             std::ceil(std::max({p[0][0], p[1][0], p[2][0]}))));
                                const auto minY = static_cast<int>(std::max(
                                    0.f, std::floor(std::min({p[0][1], p[1][1], p[2][1]}))));
                                const auto maxY = static_cast<int>(
                                    std::min(static_cast<float>(side - 1),
                                             std::ceil(std::max({p[0][1], p[1][1], p[2][1]}))));
                                const auto edge = [](const auto &a, const auto &b, float x,
                                                     float y) {
                                    return (x - a[0]) * (b[1] - a[1]) - (y - a[1]) * (b[0] - a[0]);
                                };
                                const float area = edge(p[0], p[1], p[2][0], p[2][1]);
                                if (std::abs(area) < 1e-5f)
                                    continue;
                                for (int y = minY; y <= maxY; ++y) {
                                    for (int x = minX; x <= maxX; ++x) {
                                        const float e0 = edge(p[0], p[1], x + .5f, y + .5f);
                                        const float e1 = edge(p[1], p[2], x + .5f, y + .5f);
                                        const float e2 = edge(p[2], p[0], x + .5f, y + .5f);
                                        if ((e0 >= 0 && e1 >= 0 && e2 >= 0) ||
                                            (e0 <= 0 && e1 <= 0 && e2 <= 0)) {
                                            const auto pixel = (static_cast<std::size_t>(y) * side +
                                                                static_cast<std::size_t>(x)) *
                                                               4;
                                            thumbnail.rgba[pixel] = 85;
                                            thumbnail.rgba[pixel + 1] = 165;
                                            thumbnail.rgba[pixel + 2] = 220;
                                            thumbnail.rgba[pixel + 3] = 255;
                                        }
                                    }
                                }
                            }
                        } else {
                            continue;
                        }
                        thumbnail.blocks = thumbnailBlocks(thumbnail.rgba);
                        result.emplace(identity(entry), std::move(thumbnail));
                    } catch (const std::exception &) {
                        // Invalid/missing assets retain the status tile; a
                        // thumbnail failure never terminates the worker.
                    }
                }
                promise->set_value({generation, std::move(result)});
            } catch (...) {
                promise->set_exception(std::current_exception());
            }
        });
    }

    static std::string lower(std::string value) {
        std::transform(value.begin(), value.end(), value.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return value;
    }

    static std::string typeFor(const std::filesystem::path &path) {
        const auto extension = lower(path.extension().string());
        const auto name = lower(path.filename().string());
        if (extension == ".bmp" || extension == ".png" || extension == ".jpg" ||
            extension == ".jpeg")
            return "Image";
        if (extension == ".gltf" || extension == ".glb" || extension == ".fpsmesh")
            return "3D Model";
        if (extension == ".fpsobj")
            return "Game Object";
        if (extension == ".wav")
            return "Audio";
        if (extension == ".fpsnav")
            return "Navigation";
        if (extension == ".fpstable")
            return "Data Table";
        if (extension == ".fpsgraph")
            return "Visual Script Graph";
        if (extension == ".fpanim")
            return "Animation Graph";
        if (extension == ".fptags")
            return "Gameplay Tags";
        if (extension == ".fpsphysmat")
            return "Physical Material";
        if (extension == ".fpsfx")
            return "Effect";
        if (extension == ".fpscue")
            return "Sound Cue";
        if (extension == ".fpsdestruct")
            return "Destruction Preset";
        if (extension == ".fpssettings")
            return "Project Settings";
        if (extension == ".fpschar")
            return "Character";
        if (extension == ".fpsweapon")
            return "Weapon";
        if (extension == ".fpsammo")
            return "Ammo";
        if (extension == ".fpsprojectile")
            return "Projectile";
        if (extension == ".fpsitem")
            return "Item";
        if (extension == ".fpsui")
            return "Widget Blueprint";
        if (extension == ".fpsbb")
            return "Blackboard";
        if (extension == ".fpsbt")
            return "Behavior Tree";
        if (name == "player.cfg")
            return "Player tuning";
        if (name == "weapon.cfg")
            return "Weapon tuning";
        if (extension == ".fps")
            return "Scene";
        return "Unsupported";
    }

    std::filesystem::path resolve(const std::filesystem::path &rootPath,
                                  const std::filesystem::path &relative) const {
        if (relative.empty() || relative.is_absolute() || relative.has_root_path()) {
            throw std::runtime_error("expected a project-relative asset path");
        }
        const auto root = std::filesystem::canonical(rootPath);
        const auto path = std::filesystem::weakly_canonical(root / relative);
        const auto match = std::mismatch(root.begin(), root.end(), path.begin(), path.end());
        if (match.first != root.end()) {
            throw std::runtime_error(
                "asset path outside project root; move the asset inside assets");
        }
        if (!std::filesystem::is_regular_file(path)) {
            throw std::runtime_error("missing or inaccessible asset; restore the file and Refresh");
        }
        return path;
    }
};

inline const char *assetStatusName(AssetStatus status) {
    switch (status) {
    case AssetStatus::Unchecked:
        return "Unchecked";
    case AssetStatus::Loading:
        return "Loading";
    case AssetStatus::Ready:
        return "Ready";
    case AssetStatus::Stale:
        return "Stale";
    case AssetStatus::Failed:
        return "Failed";
    case AssetStatus::Unsupported:
        return "Unsupported";
    case AssetStatus::Missing:
        return "Missing";
    }
    return "Unknown";
}

} // namespace fps::editor
