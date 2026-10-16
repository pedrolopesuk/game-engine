#pragma once

#include "engine/resources/audio-clip.hpp"
#include "engine/resources/data-table.hpp"
#include "engine/resources/image.hpp"
#include "engine/resources/mesh.hpp"
#include "engine/resources/navigation-data.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace fps::resources {

enum class ResourceKind : std::uint8_t {
    Image,
    Mesh,
    GameObject,
    Audio,
    Navigation,
    DataTable,
    VisualScript,
    AnimationGraph,
    // ADR 0048 gameplay content: versioned text documents parsed by engine/scene.
    PhysicalMaterial,
    Effect,
    SoundCue,
    DestructionPreset,
    ProjectSettings,
    // ADR 0052 player presentation: Character (.fpschar) and Weapon (.fpsweapon) assets.
    Character,
    Weapon,
    // ADR 0064 generic weapons: ammunition (.fpsammo) and projectile (.fpsprojectile) assets.
    Ammo,
    Projectile,
    // ADR 0055: Widget Blueprint (.fpsui) text documents parsed by engine/ui.
    Widget,
    // Issue #15: data-driven game modes and character movement tuning.
    GameMode,
    MovementTuning,
    // Issue #78: AI behavior trees and blackboards.
    Blackboard,
    BehaviorTree,
    // ADR 0063 part 8: UI styles (.fpsuistyle) referenced by widgets and the project default.
    UiStyle,
    // ADR 0064: inventory item definitions (.fpsitem) and damage type multipliers (.fpsdamage).
    Item,
    DamageTable
};

// True for kinds whose cached data is a GraphSource text snapshot (graphs and ADR 0048 assets).
constexpr bool isTextResourceKind(ResourceKind kind) noexcept {
    return kind == ResourceKind::VisualScript || kind == ResourceKind::AnimationGraph ||
           kind == ResourceKind::PhysicalMaterial || kind == ResourceKind::Effect ||
           kind == ResourceKind::SoundCue || kind == ResourceKind::DestructionPreset ||
           kind == ResourceKind::ProjectSettings || kind == ResourceKind::Character ||
           kind == ResourceKind::Weapon || kind == ResourceKind::Ammo ||
           kind == ResourceKind::Projectile || kind == ResourceKind::Widget ||
           kind == ResourceKind::GameMode || kind == ResourceKind::MovementTuning ||
           kind == ResourceKind::Blackboard || kind == ResourceKind::BehaviorTree ||
           kind == ResourceKind::UiStyle || kind == ResourceKind::Item ||
           kind == ResourceKind::DamageTable;
}
enum class ResourceState : std::uint8_t { Missing, Loading, Ready, Failed };
enum class ResourceOrigin : std::uint8_t { ProjectSource, ImportedRuntime };
enum class ResourceError : std::uint8_t {
    None,
    NotResident,
    MissingFile,
    PathOutsideProject,
    UnsupportedFormat,
    ImportFailed,
    DependencyCycle,
    DependencyMissing
};

// Project-scoped stable handle. Identity is resource kind plus a normalized project-relative path;
// absolute roots and object addresses are never serialized into the handle.
struct ResourceId {
    ResourceKind kind = ResourceKind::Image;
    std::string relativePath;
    std::string value;

    bool operator==(const ResourceId &other) const noexcept {
        return value == other.value;
    }
};

struct ResourceIdHash {
    std::size_t operator()(const ResourceId &id) const noexcept;
};

struct ResourceDiagnostic {
    ResourceError code = ResourceError::None;
    std::string operation;
    std::string message;
    std::string nextAction;

    std::string describe() const;
};

// Source bytes for a typed game-object document. Parsing and component validation stay above
// ResourceManager; this cache owns its stable identity, lifecycle, reload and diagnostics.
struct GameObjectSource {
    std::string contents;
};
struct GraphSource {
    std::string contents;
};

struct ResourceInfo {
    ResourceId id;
    ResourceOrigin origin = ResourceOrigin::ProjectSource;
    ResourceState state = ResourceState::Missing;
    std::uint64_t revision = 0;
    std::size_t residentBytes = 0;
    // Provenance is project-relative (`project://`) or a linked-source alias (`source://`); never
    // an absolute machine path. Content-identical imports can have multiple source references.
    std::vector<std::string> sourceReferences;
    std::vector<std::filesystem::path> sourceDependencies;
    std::vector<ResourceId> dependencies;
    std::vector<ResourceId> dependents;
    std::vector<ResourceState> transitions;
    ResourceDiagnostic diagnostic;
};

// Snapshots own immutable resource data. They remain valid if the manager reloads or evicts its
// cache entry; callers must request a new snapshot to observe the newer revision.
template <typename T> struct ResourceSnapshot {
    ResourceInfo info;
    std::shared_ptr<const T> data;

    explicit operator bool() const noexcept {
        return info.state == ResourceState::Ready && static_cast<bool>(data);
    }
};

// Synchronous project resource cache for the current real consumers (images and static meshes).
// All operations are single-thread/main-thread only. The opaque manager API leaves room for a
// future asynchronous implementation without exposing importer or renderer object addresses.
class ResourceManager {
  public:
    static constexpr std::size_t maximumCachedBytes = 256 * 1024 * 1024;
    static constexpr std::size_t maximumCachedResources = 512;

    explicit ResourceManager(std::filesystem::path projectAssetRoot);
    ~ResourceManager();
    ResourceManager(const ResourceManager &) = delete;
    ResourceManager &operator=(const ResourceManager &) = delete;
    ResourceManager(ResourceManager &&) noexcept;
    ResourceManager &operator=(ResourceManager &&) noexcept;

    const std::filesystem::path &projectRoot() const noexcept;
    void setProjectRoot(const std::filesystem::path &root);
    ResourceId identify(ResourceKind kind, const std::filesystem::path &relativePath) const;

    ResourceSnapshot<Image> loadImage(const std::filesystem::path &relativePath);
    ResourceSnapshot<Mesh> loadMesh(const std::filesystem::path &relativePath);
    ResourceSnapshot<GameObjectSource> loadGameObject(const std::filesystem::path &relativePath);
    ResourceSnapshot<AudioClip> loadAudio(const std::filesystem::path &relativePath);
    ResourceSnapshot<NavigationData> loadNavigation(const std::filesystem::path &relativePath);
    ResourceSnapshot<DataTable> loadDataTable(const std::filesystem::path &relativePath);
    ResourceSnapshot<GraphSource> loadGraph(ResourceKind kind,
                                            const std::filesystem::path &relativePath);
    // Text snapshot of any isTextResourceKind() document (same cache path as loadGraph).
    ResourceSnapshot<GraphSource> loadText(ResourceKind kind,
                                           const std::filesystem::path &relativePath) {
        return loadGraph(kind, relativePath);
    }
    ResourceSnapshot<Image> reloadImage(const std::filesystem::path &relativePath);
    ResourceSnapshot<Mesh> reloadMesh(const std::filesystem::path &relativePath);
    ResourceSnapshot<GameObjectSource> reloadGameObject(const std::filesystem::path &relativePath);
    ResourceSnapshot<AudioClip> reloadAudio(const std::filesystem::path &relativePath);
    ResourceSnapshot<NavigationData> reloadNavigation(const std::filesystem::path &relativePath);
    ResourceSnapshot<DataTable> reloadDataTable(const std::filesystem::path &relativePath);
    ResourceSnapshot<GraphSource> reloadGraph(ResourceKind kind,
                                              const std::filesystem::path &relativePath);
    ResourceInfo reload(const ResourceId &id);
    ResourceInfo reportFailure(const ResourceId &id, std::string operation, std::string message,
                               std::string nextAction,
                               ResourceError code = ResourceError::ImportFailed);
    ResourceInfo invalidate(const ResourceId &id);
    ResourceInfo unload(const ResourceId &id);
    ResourceInfo inspect(const ResourceId &id) const;
    std::vector<ResourceInfo> resources() const;
    std::vector<ResourceInfo> refresh();

    // Record project-owned importer provenance. Source references must be project:// or source://.
    void registerImportSource(const ResourceId &runtimeResource, std::string sourceReference);
    void registerImportDependency(const ResourceId &runtimeResource, const ResourceId &dependency);
    // Record a persistent resource dependency, including authored game-object references.
    void registerDependency(const ResourceId &resource, const ResourceId &dependency);

    // Replaces active-scene dependency edges, e.g. a placed mesh/material image pair. Persistent
    // import dependencies are retained; the combined graph is cycle-checked on every replacement.
    void replaceDependencies(std::span<const std::pair<ResourceId, ResourceId>> dependencies);
    std::size_t cachedBytes() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

const char *resourceKindName(ResourceKind kind) noexcept;
const char *resourceStateName(ResourceState state) noexcept;
const char *resourceOriginName(ResourceOrigin origin) noexcept;

} // namespace fps::resources
