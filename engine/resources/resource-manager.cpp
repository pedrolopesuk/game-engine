#include "engine/resources/resource-manager.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>

namespace fps::resources {
namespace {

class ResourceFailure final : public std::runtime_error {
  public:
    ResourceFailure(ResourceError code, std::string message)
        : std::runtime_error(std::move(message)), code(code) {}
    ResourceError code;
};

struct FileStamp {
    bool exists = false;
    std::uintmax_t size = 0;
    std::filesystem::file_time_type modified{};
    bool operator==(const FileStamp &) const = default;
};

std::string lowerAscii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

bool samePathComponent(const std::filesystem::path &left, const std::filesystem::path &right) {
#ifdef _WIN32
    return lowerAscii(left.generic_string()) == lowerAscii(right.generic_string());
#else
    return left == right;
#endif
}

bool containsPath(const std::filesystem::path &root, const std::filesystem::path &path) {
    auto rootPart = root.begin();
    auto pathPart = path.begin();
    for (; rootPart != root.end() && pathPart != path.end(); ++rootPart, ++pathPart) {
        if (!samePathComponent(*rootPart, *pathPart))
            return false;
    }
    return rootPart == root.end();
}

std::size_t imageBytes(const Image &image) {
    return image.pixels.size();
}

std::size_t meshBytes(const Mesh &mesh) {
    std::size_t bytes =
        mesh.vertices.size() * sizeof(MeshVertex) + mesh.indices.size() * sizeof(std::uint32_t) +
        mesh.skin.size() * sizeof(SkinInfluence) + mesh.skeleton.size() * sizeof(SkeletonJoint);
    for (const auto &joint : mesh.skeleton)
        bytes += joint.name.size();
    for (const auto &clip : mesh.animations) {
        bytes += clip.name.size() + sizeof(AnimationClip) +
                 clip.channels.size() * sizeof(AnimationChannel);
        for (const auto &channel : clip.channels)
            bytes += channel.keys.size() * sizeof(AnimationKeyframe);
    }
    return bytes;
}

GameObjectSource loadGameObjectSource(const std::filesystem::path &root,
                                      const std::string &relative) {
    const auto path = root / relative;
    const auto size = std::filesystem::file_size(path);
    if (size > 256 * 1024)
        throw std::runtime_error("game-object document exceeds the 256 KiB limit");
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("game-object document could not be read");
    GameObjectSource result;
    result.contents.resize(static_cast<std::size_t>(size));
    input.read(result.contents.data(), static_cast<std::streamsize>(result.contents.size()));
    if (!input || input.peek() != std::char_traits<char>::eof())
        throw std::runtime_error("game-object document read was incomplete or changed size");
    return result;
}

GraphSource loadGraphSource(const std::filesystem::path &root, const std::string &relative) {
    const auto path = root / relative;
    const auto size = std::filesystem::file_size(path);
    if (size > 4 * 1024 * 1024)
        throw std::runtime_error("graph document exceeds the 4 MiB limit");
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("graph document could not be read");
    GraphSource result;
    result.contents.resize(static_cast<std::size_t>(size));
    input.read(result.contents.data(), static_cast<std::streamsize>(result.contents.size()));
    if (!input || input.peek() != std::char_traits<char>::eof())
        throw std::runtime_error("graph document read was incomplete or changed size");
    return result;
}

std::size_t resourceBytes(const Image &image) {
    return imageBytes(image);
}

std::size_t resourceBytes(const Mesh &mesh) {
    return meshBytes(mesh);
}

std::size_t resourceBytes(const GameObjectSource &source) {
    return source.contents.size();
}
std::size_t resourceBytes(const GraphSource &source) {
    return source.contents.size();
}

std::size_t resourceBytes(const AudioClip &clip) {
    return clip.pcm.size() * sizeof(std::int16_t);
}

std::size_t resourceBytes(const NavigationData &navigation) {
    return navigation.tileData.size() + navigation.debugVertices.size() * sizeof(float);
}

std::size_t resourceBytes(const DataTable &table) {
    std::size_t bytes = 0;
    for (const auto &row : table.botTuningRows)
        bytes += row.name.size() + sizeof(row);
    return bytes;
}

} // namespace

const char *resourceKindName(ResourceKind kind) noexcept {
    switch (kind) {
    case ResourceKind::Image:
        return "Image";
    case ResourceKind::Mesh:
        return "Static Mesh";
    case ResourceKind::GameObject:
        return "Game Object";
    case ResourceKind::Audio:
        return "Audio";
    case ResourceKind::Navigation:
        return "Navigation Mesh";
    case ResourceKind::DataTable:
        return "Data Table";
    case ResourceKind::VisualScript:
        return "Visual Script Graph";
    case ResourceKind::AnimationGraph:
        return "Animation Graph";
    case ResourceKind::PhysicalMaterial:
        return "Physical Material";
    case ResourceKind::Effect:
        return "Effect";
    case ResourceKind::SoundCue:
        return "Sound Cue";
    case ResourceKind::DestructionPreset:
        return "Destruction Preset";
    case ResourceKind::ProjectSettings:
        return "Project Settings";
    case ResourceKind::Character:
        return "Character";
    case ResourceKind::Weapon:
        return "Weapon";
    case ResourceKind::Ammo:
        return "Ammo";
    case ResourceKind::Projectile:
        return "Projectile";
    case ResourceKind::Item:
        return "Item";
    case ResourceKind::DamageTable:
        return "Damage Table";
    case ResourceKind::Widget:
        return "Widget Blueprint";
    case ResourceKind::GameMode:
        return "Game Mode";
    case ResourceKind::MovementTuning:
        return "Movement Tuning";
    case ResourceKind::UiStyle:
        return "UI Style";
    case ResourceKind::Blackboard:
        return "Blackboard";
    case ResourceKind::BehaviorTree:
        return "Behavior Tree";
    }
    return "Unknown";
}

const char *resourceStateName(ResourceState state) noexcept {
    switch (state) {
    case ResourceState::Missing:
        return "Missing";
    case ResourceState::Loading:
        return "Loading";
    case ResourceState::Ready:
        return "Ready";
    case ResourceState::Failed:
        return "Failed";
    }
    return "Unknown";
}

const char *resourceOriginName(ResourceOrigin origin) noexcept {
    switch (origin) {
    case ResourceOrigin::ProjectSource:
        return "Project Source";
    case ResourceOrigin::ImportedRuntime:
        return "Imported Runtime";
    }
    return "Unknown";
}

std::size_t ResourceIdHash::operator()(const ResourceId &id) const noexcept {
    return std::hash<std::string>{}(id.value);
}

std::string ResourceDiagnostic::describe() const {
    if (code == ResourceError::None)
        return {};
    std::string result = operation.empty() ? "Resource operation" : operation;
    result += ": ";
    result += message;
    if (!nextAction.empty())
        result += "; " + nextAction;
    return result;
}

struct ResourceManager::Impl {
    struct Record {
        ResourceInfo info;
        FileStamp stamp;
        bool hasStamp = false;
        std::vector<FileStamp> dependencyStamps;
        std::uint64_t lastUse = 0;
        std::shared_ptr<const Image> image;
        std::shared_ptr<const Mesh> mesh;
        std::shared_ptr<const GameObjectSource> gameObject;
        std::shared_ptr<const AudioClip> audio;
        std::shared_ptr<const NavigationData> navigation;
        std::shared_ptr<const DataTable> dataTable;
        std::shared_ptr<const GraphSource> graph;
    };

    struct ResolvedPath {
        std::string relative;
        std::filesystem::path absolute;
    };

    explicit Impl(std::filesystem::path root) {
        setRoot(root);
    }

    std::filesystem::path root;
    std::unordered_map<std::string, Record> records;
    std::unordered_map<std::string, std::vector<ResourceId>> dependencyMap;
    std::unordered_map<std::string, std::vector<ResourceId>> dependentMap;
    std::unordered_map<std::string, std::vector<ResourceId>> sceneDependencies;
    std::unordered_map<std::string, std::vector<ResourceId>> importDependencies;
    std::unordered_map<std::string, std::vector<std::string>> sourceReferences;
    std::size_t residentBytes = 0;
    std::uint64_t accessClock = 0;

    void setRoot(const std::filesystem::path &newRoot) {
        std::filesystem::path canonical;
        std::error_code error;
        canonical = std::filesystem::canonical(newRoot, error);
        if (error) {
            error.clear();
            if (std::filesystem::exists(newRoot, error) || error)
                throw std::runtime_error("resource project root is inaccessible");
            canonical = std::filesystem::absolute(newRoot).lexically_normal();
        } else if (!std::filesystem::is_directory(canonical)) {
            throw std::runtime_error("resource project root must be a directory");
        }
        if (canonical == root)
            return;
        root = std::move(canonical);
        records.clear();
        dependencyMap.clear();
        dependentMap.clear();
        sceneDependencies.clear();
        importDependencies.clear();
        sourceReferences.clear();
        residentBytes = 0;
        loadIndex();
    }

    std::string normalize(const std::filesystem::path &relative) const {
        if (relative.empty() || relative.is_absolute() || relative.has_root_path())
            throw ResourceFailure(ResourceError::PathOutsideProject,
                                  "expected a relative path inside the project asset root");
        auto text = relative.generic_string();
        std::replace(text.begin(), text.end(), '\\', '/');
        auto normalized = std::filesystem::path(text).lexically_normal();
        if (normalized.empty() || normalized.is_absolute() || normalized.has_root_path())
            throw ResourceFailure(ResourceError::PathOutsideProject,
                                  "path does not resolve to a project-relative resource");
        for (const auto &component : normalized) {
            if (component == "..")
                throw ResourceFailure(ResourceError::PathOutsideProject,
                                      "resource path escapes the project asset root");
        }
        auto result = normalized.generic_string();
#ifdef _WIN32
        result = lowerAscii(std::move(result));
#endif
        return result;
    }

    ResourceId identify(ResourceKind kind, const std::filesystem::path &relative) const {
        ResourceId id;
        id.kind = kind;
        id.relativePath = normalize(relative);
        const auto prefix = kind == ResourceKind::Image               ? "image://"
                            : kind == ResourceKind::Mesh              ? "mesh://"
                            : kind == ResourceKind::Audio             ? "audio://"
                            : kind == ResourceKind::Navigation        ? "nav://"
                            : kind == ResourceKind::DataTable         ? "table://"
                            : kind == ResourceKind::VisualScript      ? "script://"
                            : kind == ResourceKind::AnimationGraph    ? "animgraph://"
                            : kind == ResourceKind::PhysicalMaterial  ? "physmat://"
                            : kind == ResourceKind::Effect            ? "fx://"
                            : kind == ResourceKind::SoundCue          ? "cue://"
                            : kind == ResourceKind::DestructionPreset ? "destruct://"
                            : kind == ResourceKind::ProjectSettings   ? "settings://"
                            : kind == ResourceKind::Character         ? "character://"
                            : kind == ResourceKind::Weapon            ? "weapon://"
                            : kind == ResourceKind::Ammo              ? "ammo://"
                            : kind == ResourceKind::Projectile        ? "projectile://"
                            : kind == ResourceKind::Item              ? "item://"
                            : kind == ResourceKind::DamageTable       ? "damage://"
                            : kind == ResourceKind::Widget            ? "ui://"
                            : kind == ResourceKind::GameMode          ? "gamemode://"
                            : kind == ResourceKind::MovementTuning    ? "movement://"
                            : kind == ResourceKind::UiStyle           ? "uistyle://"
                                                                      : "gameobject://";
        id.value = std::string(prefix) + id.relativePath;
        return id;
    }

    ResourceId parseId(const std::string &value) const {
        constexpr std::string_view imagePrefix = "image://";
        constexpr std::string_view meshPrefix = "mesh://";
        constexpr std::string_view gameObjectPrefix = "gameobject://";
        constexpr std::string_view audioPrefix = "audio://";
        constexpr std::string_view navigationPrefix = "nav://";
        constexpr std::string_view tablePrefix = "table://";
        constexpr std::string_view scriptPrefix = "script://";
        constexpr std::string_view animationGraphPrefix = "animgraph://";
        constexpr std::pair<std::string_view, ResourceKind> contentPrefixes[]{
            {"physmat://", ResourceKind::PhysicalMaterial},
            {"fx://", ResourceKind::Effect},
            {"cue://", ResourceKind::SoundCue},
            {"destruct://", ResourceKind::DestructionPreset},
            {"settings://", ResourceKind::ProjectSettings},
            {"character://", ResourceKind::Character},
            {"weapon://", ResourceKind::Weapon},
            {"ammo://", ResourceKind::Ammo},
            {"projectile://", ResourceKind::Projectile},
            {"item://", ResourceKind::Item},
            {"damage://", ResourceKind::DamageTable},
            {"ui://", ResourceKind::Widget},
            {"gamemode://", ResourceKind::GameMode},
            {"movement://", ResourceKind::MovementTuning},
            {"uistyle://", ResourceKind::UiStyle}};
        for (const auto &[prefix, contentKind] : contentPrefixes)
            if (value.starts_with(prefix)) {
                const auto id = identify(contentKind, value.substr(prefix.size()));
                if (id.value == value)
                    return id;
            }
        if (value.starts_with(imagePrefix)) {
            const auto id = identify(ResourceKind::Image, value.substr(imagePrefix.size()));
            if (id.value == value)
                return id;
        } else if (value.starts_with(meshPrefix)) {
            const auto id = identify(ResourceKind::Mesh, value.substr(meshPrefix.size()));
            if (id.value == value)
                return id;
        } else if (value.starts_with(gameObjectPrefix)) {
            const auto id =
                identify(ResourceKind::GameObject, value.substr(gameObjectPrefix.size()));
            if (id.value == value)
                return id;
        } else if (value.starts_with(audioPrefix)) {
            const auto id = identify(ResourceKind::Audio, value.substr(audioPrefix.size()));
            if (id.value == value)
                return id;
        } else if (value.starts_with(navigationPrefix)) {
            const auto id =
                identify(ResourceKind::Navigation, value.substr(navigationPrefix.size()));
            if (id.value == value)
                return id;
        } else if (value.starts_with(tablePrefix)) {
            const auto id = identify(ResourceKind::DataTable, value.substr(tablePrefix.size()));
            if (id.value == value)
                return id;
        } else if (value.starts_with(scriptPrefix)) {
            const auto id = identify(ResourceKind::VisualScript, value.substr(scriptPrefix.size()));
            if (id.value == value)
                return id;
        } else if (value.starts_with(animationGraphPrefix)) {
            const auto id =
                identify(ResourceKind::AnimationGraph, value.substr(animationGraphPrefix.size()));
            if (id.value == value)
                return id;
        }
        throw std::runtime_error("resource index contains a non-normalized resource id");
    }

    std::string normalizeSourceReference(const std::string &source) const {
        constexpr std::string_view projectPrefix = "project://";
        constexpr std::string_view linkedPrefix = "source://";
        std::string_view relative;
        std::string_view prefix;
        if (source.starts_with(projectPrefix)) {
            prefix = projectPrefix;
            relative = std::string_view(source).substr(projectPrefix.size());
        } else if (source.starts_with(linkedPrefix)) {
            prefix = linkedPrefix;
            relative = std::string_view(source).substr(linkedPrefix.size());
        } else {
            throw std::invalid_argument(
                "source reference must use a project:// or source:// relative URI");
        }
        try {
            return std::string(prefix) + normalize(std::filesystem::path(std::string(relative)));
        } catch (const ResourceFailure &error) {
            throw std::invalid_argument("invalid source reference: " + std::string(error.what()));
        }
    }

    std::filesystem::path indexPath() const {
        return root / ".fps-resource-index";
    }

    void loadIndex() {
        const auto path = indexPath();
        if (!std::filesystem::exists(path))
            return;
        std::ifstream input(path, std::ios::binary);
        std::string signature;
        unsigned version = 0;
        if (!input || !(input >> signature >> version) || signature != "fps-resource-index" ||
            version != 1)
            throw std::runtime_error(
                "resource index is malformed/unsupported; restore .fps-resource-index or reimport "
                "the project assets");
        std::string recordType, first, second;
        while (input >> recordType >> std::quoted(first)) {
            if (recordType == "source") {
                if (!(input >> std::quoted(second)))
                    throw std::runtime_error("resource index has a truncated source record");
                const auto id = parseId(first);
                const auto source = normalizeSourceReference(second);
                if (source != second)
                    throw std::runtime_error("resource index contains a non-normalized source URI");
                auto &sources = sourceReferences[id.value];
                if (std::find(sources.begin(), sources.end(), second) == sources.end())
                    sources.push_back(second);
            } else if (recordType == "dependency") {
                if (!(input >> std::quoted(second)))
                    throw std::runtime_error("resource index has a truncated dependency record");
                const auto parent = parseId(first);
                const auto dependency = parseId(second);
                auto &edges = importDependencies[parent.value];
                if (std::find(edges.begin(), edges.end(), dependency) == edges.end())
                    edges.push_back(dependency);
            } else {
                throw std::runtime_error("resource index contains an unknown record type");
            }
        }
        if (!input.eof())
            throw std::runtime_error("resource index contains malformed trailing data");
        rebuildGraph(sceneDependencies, importDependencies);
    }

    void saveIndex() const {
        auto temporary = indexPath();
        temporary += ".tmp";
        auto backup = indexPath();
        backup += ".bak";
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output)
            throw std::runtime_error("could not create temporary resource index");
        output << "fps-resource-index 1\n";
        std::vector<std::pair<std::string, std::string>> sources;
        for (const auto &[id, references] : sourceReferences)
            for (const auto &source : references)
                sources.emplace_back(id, source);
        std::sort(sources.begin(), sources.end());
        for (const auto &[id, source] : sources)
            output << "source " << std::quoted(id) << ' ' << std::quoted(source) << '\n';
        std::vector<std::pair<std::string, std::string>> edges;
        for (const auto &[parent, dependencies] : importDependencies)
            for (const auto &dependency : dependencies)
                edges.emplace_back(parent, dependency.value);
        std::sort(edges.begin(), edges.end());
        for (const auto &[parent, dependency] : edges)
            output << "dependency " << std::quoted(parent) << ' ' << std::quoted(dependency)
                   << '\n';
        output.close();
        if (!output) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw std::runtime_error("could not write resource index");
        }

        std::error_code error;
        const bool existed = std::filesystem::exists(indexPath());
        if (existed) {
            std::filesystem::remove(backup, error);
            error.clear();
            std::filesystem::rename(indexPath(), backup, error);
            if (error) {
                std::filesystem::remove(temporary, error);
                throw std::runtime_error("could not preserve existing resource index");
            }
        }
        std::filesystem::rename(temporary, indexPath(), error);
        if (error) {
            if (existed) {
                std::error_code restoreError;
                std::filesystem::rename(backup, indexPath(), restoreError);
            }
            std::filesystem::remove(temporary, error);
            throw std::runtime_error("could not atomically replace resource index");
        }
        if (existed)
            std::filesystem::remove(backup, error);
    }

    using DependencyGraph = std::unordered_map<std::string, std::vector<ResourceId>>;

    void rebuildGraph(const DependencyGraph &scene, const DependencyGraph &imports) {
        DependencyGraph combined = imports;
        for (const auto &[parent, dependencies] : scene) {
            auto &target = combined[parent];
            for (const auto &dependency : dependencies)
                if (std::find(target.begin(), target.end(), dependency) == target.end())
                    target.push_back(dependency);
        }
        const auto reaches = [&](const auto &self, const std::string &from,
                                 const std::string &target,
                                 std::unordered_set<std::string> &visited) -> bool {
            if (from == target)
                return true;
            if (!visited.insert(from).second)
                return false;
            const auto found = combined.find(from);
            if (found == combined.end())
                return false;
            return std::any_of(
                found->second.begin(), found->second.end(),
                [&](const ResourceId &id) { return self(self, id.value, target, visited); });
        };
        for (const auto &[parent, dependencies] : combined) {
            for (const auto &dependency : dependencies) {
                std::unordered_set<std::string> visited;
                if (reaches(reaches, dependency.value, parent, visited))
                    throw std::invalid_argument("resource dependency graph cannot contain cycles");
            }
        }
        std::unordered_map<std::string, std::vector<ResourceId>> reverse;
        for (const auto &[parent, dependencies] : combined) {
            const auto parentId = parseId(parent);
            for (const auto &dependency : dependencies)
                reverse[dependency.value].push_back(parentId);
        }
        dependencyMap = std::move(combined);
        dependentMap = std::move(reverse);
    }

    ResolvedPath resolveRelative(const std::filesystem::path &relative) const {
        const auto normalized = normalize(relative);
        std::filesystem::path candidate;
        try {
            candidate = std::filesystem::weakly_canonical(root / normalized);
        } catch (const std::filesystem::filesystem_error &) {
            throw ResourceFailure(ResourceError::ImportFailed, "resource path cannot be resolved");
        }
        if (!containsPath(root, candidate))
            throw ResourceFailure(ResourceError::PathOutsideProject,
                                  "resource resolves outside the project asset root");
        return {normalized, std::move(candidate)};
    }

    ResolvedPath resolve(ResourceKind kind, const std::filesystem::path &relative) const {
        auto result = resolveRelative(relative);
        const auto extension =
            lowerAscii(std::filesystem::path(result.relative).extension().string());
        const bool supported =
            kind == ResourceKind::Image ? (extension == ".bmp" || extension == ".png" ||
                                           extension == ".jpg" || extension == ".jpeg")
            : kind == ResourceKind::Mesh
                ? (extension == ".fpsmesh" || extension == ".gltf" || extension == ".glb")
            : kind == ResourceKind::GameObject        ? extension == ".fpsobj"
            : kind == ResourceKind::Audio             ? extension == ".wav"
            : kind == ResourceKind::Navigation        ? extension == ".fpsnav"
            : kind == ResourceKind::DataTable         ? extension == ".fpstable"
            : kind == ResourceKind::VisualScript      ? extension == ".fpsgraph"
            : kind == ResourceKind::PhysicalMaterial  ? extension == ".fpsphysmat"
            : kind == ResourceKind::Effect            ? extension == ".fpsfx"
            : kind == ResourceKind::SoundCue          ? extension == ".fpscue"
            : kind == ResourceKind::DestructionPreset ? extension == ".fpsdestruct"
            : kind == ResourceKind::ProjectSettings   ? extension == ".fpssettings"
            : kind == ResourceKind::Character         ? extension == ".fpschar"
            : kind == ResourceKind::Weapon            ? extension == ".fpsweapon"
            : kind == ResourceKind::Ammo              ? extension == ".fpsammo"
            : kind == ResourceKind::Projectile        ? extension == ".fpsprojectile"
            : kind == ResourceKind::Item              ? extension == ".fpsitem"
            : kind == ResourceKind::DamageTable       ? extension == ".fpsdamage"
            : kind == ResourceKind::Widget            ? extension == ".fpsui"
            : kind == ResourceKind::GameMode          ? extension == ".fpsgamemode"
            : kind == ResourceKind::MovementTuning    ? extension == ".fpsmove"
            : kind == ResourceKind::Blackboard        ? extension == ".fpsbb"
            : kind == ResourceKind::BehaviorTree      ? extension == ".fpsbt"
            : kind == ResourceKind::UiStyle           ? extension == ".fpsuistyle"
                                                      : extension == ".fpanim";
        if (!supported)
            throw ResourceFailure(ResourceError::UnsupportedFormat,
                                  std::string("unsupported ") + resourceKindName(kind) +
                                      " extension '" + extension + "'");
        return result;
    }

    static FileStamp stamp(const std::filesystem::path &path) {
        std::error_code error;
        const bool regular = std::filesystem::is_regular_file(path, error);
        if (error == std::errc::no_such_file_or_directory || error == std::errc::not_a_directory)
            return {};
        if (error)
            throw ResourceFailure(ResourceError::ImportFailed,
                                  "resource metadata is inaccessible: " + error.message());
        if (!regular)
            return {};
        FileStamp result;
        result.exists = true;
        result.size = std::filesystem::file_size(path, error);
        if (error)
            throw ResourceFailure(ResourceError::ImportFailed, "file size could not be read");
        result.modified = std::filesystem::last_write_time(path, error);
        if (error)
            throw ResourceFailure(ResourceError::ImportFailed,
                                  "modification time could not be read");
        return result;
    }

    static ResourceOrigin origin(const std::string &relative) {
        return relative.rfind("imports/", 0) == 0 ? ResourceOrigin::ImportedRuntime
                                                  : ResourceOrigin::ProjectSource;
    }

    static void transition(Record &record, ResourceState state) {
        if (record.info.state == state && !record.info.transitions.empty())
            return;
        record.info.state = state;
        record.info.transitions.push_back(state);
        constexpr std::size_t historyLimit = 32;
        if (record.info.transitions.size() > historyLimit)
            record.info.transitions.erase(record.info.transitions.begin());
    }

    Record &recordFor(const ResourceId &id) {
        auto [it, inserted] = records.try_emplace(id.value);
        if (inserted) {
            it->second.info.id = id;
            it->second.info.origin = origin(id.relativePath);
            if (const auto source = sourceReferences.find(id.value);
                source != sourceReferences.end())
                it->second.info.sourceReferences = source->second;
            it->second.info.state = ResourceState::Missing;
            it->second.info.transitions.push_back(ResourceState::Missing);
        }
        it->second.lastUse = ++accessClock;
        return it->second;
    }

    ResourceInfo infoFor(const ResourceId &id) const {
        const auto found = records.find(id.value);
        ResourceInfo info;
        if (found == records.end()) {
            info.id = id;
            info.origin = origin(id.relativePath);
            if (const auto source = sourceReferences.find(id.value);
                source != sourceReferences.end())
                info.sourceReferences = source->second;
            info.state = ResourceState::Missing;
            info.transitions = {ResourceState::Missing};
            info.diagnostic = {ResourceError::NotResident, "inspect", "resource is not cached",
                               "Request it through the resource manager to load it."};
        } else {
            info = found->second.info;
            if (const auto source = sourceReferences.find(id.value);
                source != sourceReferences.end())
                info.sourceReferences = source->second;
        }
        if (const auto dependencies = dependencyMap.find(id.value);
            dependencies != dependencyMap.end())
            info.dependencies = dependencies->second;
        if (const auto dependents = dependentMap.find(id.value); dependents != dependentMap.end())
            info.dependents = dependents->second;
        return info;
    }

    void clearData(Record &record, ResourceError error, const std::string &operation,
                   const std::string &message, const std::string &action) {
        residentBytes -= std::min(residentBytes, record.info.residentBytes);
        record.info.residentBytes = 0;
        record.image.reset();
        record.mesh.reset();
        record.gameObject.reset();
        record.audio.reset();
        record.navigation.reset();
        record.dataTable.reset();
        record.graph.reset();
        record.info.diagnostic = {error, operation, message, action};
    }

    void trimCache(const std::string &protectedId) {
        const auto residentCount = [&] {
            return static_cast<std::size_t>(
                std::count_if(records.begin(), records.end(), [](const auto &item) {
                    return item.second.info.residentBytes != 0;
                }));
        };
        while (residentBytes > ResourceManager::maximumCachedBytes ||
               residentCount() > ResourceManager::maximumCachedResources) {
            auto candidate = records.end();
            for (auto it = records.begin(); it != records.end(); ++it) {
                if (it->first == protectedId || it->second.info.state != ResourceState::Ready ||
                    it->second.info.residentBytes == 0)
                    continue;
                if (candidate == records.end() || it->second.lastUse < candidate->second.lastUse)
                    candidate = it;
            }
            if (candidate == records.end())
                break;
            clearData(candidate->second, ResourceError::NotResident, "cache eviction",
                      "resource was evicted from the bounded CPU cache",
                      "Request the project-relative resource again to reload it.");
            transition(candidate->second, ResourceState::Missing);
        }
    }

    template <typename T, typename Loader>
    ResourceSnapshot<T> load(const ResourceId &id, bool force, Loader &&loader,
                             bool propagate = true) {
        auto &record = recordFor(id);
        const auto oldStamp = record.stamp;
        const bool previouslyReady = record.info.state == ResourceState::Ready;
        ResolvedPath resolved;
        FileStamp currentStamp;
        try {
            resolved = resolve(id.kind, id.relativePath);
            currentStamp = stamp(resolved.absolute);
        } catch (const ResourceFailure &failure) {
            record.info.id = id;
            record.info.origin = origin(id.relativePath);
            clearData(record, failure.code, force ? "reload" : "load", failure.what(),
                      failure.code == ResourceError::PathOutsideProject
                          ? "Move the asset under the selected project asset root."
                          : "Check the project asset path and supported format.");
            transition(record, ResourceState::Failed);
            return snapshot<T>(record);
        }
        std::vector<FileStamp> currentDependencyStamps;
        currentDependencyStamps.reserve(record.info.sourceDependencies.size());
        bool dependencyStampsReadable = true;
        for (const auto &dependency : record.info.sourceDependencies) {
            try {
                const auto resolvedDependency = resolveRelative(dependency);
                currentDependencyStamps.push_back(stamp(resolvedDependency.absolute));
            } catch (const ResourceFailure &) {
                currentDependencyStamps.push_back({});
                dependencyStampsReadable = false;
            }
        }
        const bool dependenciesChanged =
            currentDependencyStamps != record.dependencyStamps || !dependencyStampsReadable;
        if (!currentStamp.exists) {
            if (!force && record.info.state == ResourceState::Missing && record.hasStamp &&
                record.stamp == currentStamp)
                return snapshot<T>(record);
            transition(record, ResourceState::Loading);
            record.stamp = currentStamp;
            record.hasStamp = true;
            clearData(record, ResourceError::MissingFile, force ? "reload" : "load",
                      "project resource is missing: " + resolved.relative,
                      "Restore the file under the project assets folder, then Refresh or Reload.");
            transition(record, ResourceState::Missing);
            if (propagate && previouslyReady)
                reloadDependents(id);
            return snapshot<T>(record);
        }
        if (!force && record.info.state == ResourceState::Ready && record.hasStamp &&
            record.stamp == currentStamp && !dependenciesChanged) {
            record.lastUse = ++accessClock;
            return snapshot<T>(record);
        }
        if (!force &&
            (record.info.state == ResourceState::Failed ||
             (record.info.state == ResourceState::Missing &&
              record.info.diagnostic.code != ResourceError::NotResident)) &&
            record.hasStamp && record.stamp == currentStamp && !dependenciesChanged)
            return snapshot<T>(record);

        transition(record, ResourceState::Loading);
        record.info.diagnostic = {};
        const bool changed =
            force || !record.hasStamp || record.stamp != currentStamp || dependenciesChanged;
        try {
            auto loaded = std::make_shared<const T>(loader(root, resolved.relative));
            const auto loadedBytes = resourceBytes(*loaded);
            std::vector<std::filesystem::path> sourceDependencies;
            if constexpr (std::is_same_v<T, Mesh>)
                sourceDependencies = loaded->sourceDependencies;
            std::vector<FileStamp> sourceDependencyStamps;
            sourceDependencyStamps.reserve(sourceDependencies.size());
            for (const auto &dependency : sourceDependencies) {
                const auto dependencyPath = resolveRelative(dependency);
                const auto dependencyStamp = stamp(dependencyPath.absolute);
                if (!dependencyStamp.exists)
                    throw ResourceFailure(ResourceError::DependencyMissing,
                                          "missing source dependency " + dependencyPath.relative);
                sourceDependencyStamps.push_back(dependencyStamp);
            }
            residentBytes -= std::min(residentBytes, record.info.residentBytes);
            record.image.reset();
            record.mesh.reset();
            record.gameObject.reset();
            record.audio.reset();
            record.navigation.reset();
            record.dataTable.reset();
            record.graph.reset();
            if constexpr (std::is_same_v<T, Image>)
                record.image = loaded;
            else if constexpr (std::is_same_v<T, Mesh>)
                record.mesh = loaded;
            else if constexpr (std::is_same_v<T, GameObjectSource>)
                record.gameObject = loaded;
            else if constexpr (std::is_same_v<T, AudioClip>)
                record.audio = loaded;
            else if constexpr (std::is_same_v<T, NavigationData>)
                record.navigation = loaded;
            else if constexpr (std::is_same_v<T, DataTable>)
                record.dataTable = loaded;
            else
                record.graph = loaded;
            record.info.sourceDependencies = std::move(sourceDependencies);
            record.dependencyStamps = std::move(sourceDependencyStamps);
            record.stamp = currentStamp;
            record.hasStamp = true;
            record.info.id = id;
            record.info.origin = origin(resolved.relative);
            record.info.revision++;
            record.info.residentBytes = loadedBytes;
            record.info.diagnostic = {};
            residentBytes += loadedBytes;
            transition(record, ResourceState::Ready);
        } catch (const std::exception &error) {
            residentBytes -= std::min(residentBytes, record.info.residentBytes);
            record.image.reset();
            record.mesh.reset();
            record.gameObject.reset();
            record.audio.reset();
            record.navigation.reset();
            record.dataTable.reset();
            record.info.residentBytes = 0;
            record.stamp = currentStamp;
            record.hasStamp = true;
            const auto message = std::string(error.what());
            const bool missingDependency =
                (id.kind == ResourceKind::Mesh &&
                 lowerAscii(std::filesystem::path(resolved.relative).extension().string()) ==
                     ".gltf" &&
                 message.find("missing") != std::string::npos) ||
                (!record.info.sourceDependencies.empty() &&
                 (message.find("missing") != std::string::npos ||
                  message.find("truncated external buffer") != std::string::npos));
            const auto code = missingDependency ? ResourceError::DependencyMissing
                              : message.find("outside project root") != std::string::npos
                                  ? ResourceError::PathOutsideProject
                              : message.find("unsupported") != std::string::npos
                                  ? ResourceError::UnsupportedFormat
                                  : ResourceError::ImportFailed;
            record.info.diagnostic = {code, force ? "reload" : "load",
                                      "failed to load " + resolved.relative + ": " + message,
                                      missingDependency
                                          ? "Restore the referenced source dependency, then Reload."
                                          : "Repair or replace the source asset, then Reload it."};
            transition(record, ResourceState::Failed);
        }
        trimCache(id.value);
        const auto result = snapshot<T>(record);
        if (propagate &&
            (changed || previouslyReady != (record.info.state == ResourceState::Ready)))
            reloadDependents(id);
        return result;
    }

    template <typename T> ResourceSnapshot<T> snapshot(const Record &record) const {
        ResourceSnapshot<T> result;
        result.info = record.info;
        if (const auto dependencies = dependencyMap.find(record.info.id.value);
            dependencies != dependencyMap.end())
            result.info.dependencies = dependencies->second;
        if (const auto dependents = dependentMap.find(record.info.id.value);
            dependents != dependentMap.end())
            result.info.dependents = dependents->second;
        if constexpr (std::is_same_v<T, Image>)
            result.data = record.image;
        else if constexpr (std::is_same_v<T, Mesh>)
            result.data = record.mesh;
        else if constexpr (std::is_same_v<T, GameObjectSource>)
            result.data = record.gameObject;
        else if constexpr (std::is_same_v<T, AudioClip>)
            result.data = record.audio;
        else if constexpr (std::is_same_v<T, NavigationData>)
            result.data = record.navigation;
        else if constexpr (std::is_same_v<T, DataTable>)
            result.data = record.dataTable;
        else
            result.data = record.graph;
        return result;
    }

    ResourceInfo reloadId(const ResourceId &id, bool propagate = true) {
        if (id.value.empty())
            throw std::invalid_argument("resource id is empty");
        if (id.kind == ResourceKind::Image)
            (void)load<Image>(id, true, fps::resources::loadImage, propagate);
        else if (id.kind == ResourceKind::Mesh)
            (void)load<Mesh>(id, true, fps::resources::loadMesh, propagate);
        else if (id.kind == ResourceKind::GameObject)
            (void)load<GameObjectSource>(id, true, loadGameObjectSource, propagate);
        else if (id.kind == ResourceKind::Audio)
            (void)load<AudioClip>(id, true, fps::resources::loadAudioClip, propagate);
        else if (id.kind == ResourceKind::Navigation)
            (void)load<NavigationData>(id, true, fps::resources::loadNavigationData, propagate);
        else if (id.kind == ResourceKind::DataTable)
            (void)load<DataTable>(
                id, true,
                [](const auto &root, const auto &relative) {
                    return fps::resources::loadDataTable(root / relative);
                },
                propagate);
        else
            (void)load<GraphSource>(id, true, loadGraphSource, propagate);
        return infoFor(id);
    }

    void reloadDependents(const ResourceId &changed) {
        const auto found = dependentMap.find(changed.value);
        if (found == dependentMap.end())
            return;
        const auto dependents = found->second;
        std::unordered_set<std::string> visited{changed.value};
        for (const auto &dependent : dependents)
            reloadDependent(dependent, visited);
    }

    void reloadDependent(const ResourceId &id, std::unordered_set<std::string> &visited) {
        if (!visited.insert(id.value).second)
            return;
        auto record = records.find(id.value);
        if (record == records.end())
            return;
        if (record->second.info.state == ResourceState::Missing &&
            record->second.info.diagnostic.code == ResourceError::NotResident)
            return; // An explicitly unloaded/evicted dependent will reload on its next request.
        if (id.kind == ResourceKind::Image)
            (void)load<Image>(id, true, fps::resources::loadImage, false);
        else if (id.kind == ResourceKind::Mesh)
            (void)load<Mesh>(id, true, fps::resources::loadMesh, false);
        else if (id.kind == ResourceKind::GameObject)
            (void)load<GameObjectSource>(id, true, loadGameObjectSource, false);
        else if (id.kind == ResourceKind::Audio)
            (void)load<AudioClip>(id, true, fps::resources::loadAudioClip, false);
        else if (id.kind == ResourceKind::Navigation)
            (void)load<NavigationData>(id, true, fps::resources::loadNavigationData, false);
        else if (id.kind == ResourceKind::DataTable)
            (void)load<DataTable>(
                id, true,
                [](const auto &root, const auto &relative) {
                    return fps::resources::loadDataTable(root / relative);
                },
                false);
        else
            (void)load<GraphSource>(id, true, loadGraphSource, false);
        const auto dependencies = dependencyMap.find(id.value);
        if (dependencies != dependencyMap.end()) {
            for (const auto &dependency : dependencies->second) {
                auto depInfo = infoFor(dependency);
                if (depInfo.state == ResourceState::Missing &&
                    depInfo.diagnostic.code == ResourceError::NotResident)
                    depInfo = reloadId(dependency, false);
                if (depInfo.state != ResourceState::Ready) {
                    auto &dependent = records.at(id.value);
                    clearData(dependent, ResourceError::DependencyMissing, "dependency reload",
                              "dependency is not ready: " + dependency.value,
                              "Repair or Reload the dependency, then retry this resource.");
                    transition(dependent, ResourceState::Failed);
                    break;
                }
            }
        }
        if (const auto children = dependentMap.find(id.value); children != dependentMap.end()) {
            const auto copy = children->second;
            for (const auto &child : copy)
                reloadDependent(child, visited);
        }
    }
};

ResourceManager::ResourceManager(std::filesystem::path projectAssetRoot)
    : impl(std::make_unique<Impl>(std::move(projectAssetRoot))) {}
ResourceManager::~ResourceManager() = default;
ResourceManager::ResourceManager(ResourceManager &&) noexcept = default;
ResourceManager &ResourceManager::operator=(ResourceManager &&) noexcept = default;

const std::filesystem::path &ResourceManager::projectRoot() const noexcept {
    return impl->root;
}

void ResourceManager::setProjectRoot(const std::filesystem::path &root) {
    impl->setRoot(root);
}

ResourceId ResourceManager::identify(ResourceKind kind,
                                     const std::filesystem::path &relativePath) const {
    return impl->identify(kind, relativePath);
}

ResourceSnapshot<Image> ResourceManager::loadImage(const std::filesystem::path &relativePath) {
    try {
        const auto id = identify(ResourceKind::Image, relativePath);
        return impl->load<Image>(id, false, fps::resources::loadImage);
    } catch (const ResourceFailure &error) {
        ResourceSnapshot<Image> result;
        result.info.state = error.code == ResourceError::MissingFile ? ResourceState::Missing
                                                                     : ResourceState::Failed;
        result.info.diagnostic = {error.code, "load image", error.what(),
                                  "Use a project-relative supported image path and try again."};
        result.info.transitions = {ResourceState::Missing, ResourceState::Loading,
                                   result.info.state};
        return result;
    }
}

ResourceSnapshot<Mesh> ResourceManager::loadMesh(const std::filesystem::path &relativePath) {
    try {
        const auto id = identify(ResourceKind::Mesh, relativePath);
        return impl->load<Mesh>(id, false, fps::resources::loadMesh);
    } catch (const ResourceFailure &error) {
        ResourceSnapshot<Mesh> result;
        result.info.state = error.code == ResourceError::MissingFile ? ResourceState::Missing
                                                                     : ResourceState::Failed;
        result.info.diagnostic = {error.code, "load mesh", error.what(),
                                  "Use a project-relative static GLB/glTF or .fpsmesh resource."};
        result.info.transitions = {ResourceState::Missing, ResourceState::Loading,
                                   result.info.state};
        return result;
    }
}

ResourceSnapshot<GameObjectSource>
ResourceManager::loadGameObject(const std::filesystem::path &relativePath) {
    try {
        return impl->load<GameObjectSource>(identify(ResourceKind::GameObject, relativePath), false,
                                            loadGameObjectSource);
    } catch (const ResourceFailure &error) {
        ResourceSnapshot<GameObjectSource> result;
        result.info.state = error.code == ResourceError::MissingFile ? ResourceState::Missing
                                                                     : ResourceState::Failed;
        result.info.diagnostic = {error.code, "load game-object resource", error.what(),
                                  "Use a project-relative .fpsobj file under the asset root."};
        result.info.transitions = {ResourceState::Missing, ResourceState::Loading,
                                   result.info.state};
        return result;
    }
}

ResourceSnapshot<AudioClip> ResourceManager::loadAudio(const std::filesystem::path &relativePath) {
    try {
        return impl->load<AudioClip>(identify(ResourceKind::Audio, relativePath), false,
                                     fps::resources::loadAudioClip);
    } catch (const ResourceFailure &error) {
        ResourceSnapshot<AudioClip> result;
        result.info.state = error.code == ResourceError::MissingFile ? ResourceState::Missing
                                                                     : ResourceState::Failed;
        result.info.diagnostic = {error.code, "load audio", error.what(),
                                  "Use a project-relative PCM16 mono .wav under the asset root."};
        result.info.transitions = {ResourceState::Missing, ResourceState::Loading,
                                   result.info.state};
        return result;
    }
}

ResourceSnapshot<NavigationData>
ResourceManager::loadNavigation(const std::filesystem::path &relativePath) {
    try {
        return impl->load<NavigationData>(identify(ResourceKind::Navigation, relativePath), false,
                                          fps::resources::loadNavigationData);
    } catch (const ResourceFailure &error) {
        ResourceSnapshot<NavigationData> result;
        result.info.state = error.code == ResourceError::MissingFile ? ResourceState::Missing
                                                                     : ResourceState::Failed;
        result.info.diagnostic = {error.code, "load navigation mesh", error.what(),
                                  "Bake or restore a versioned .fpsnav inside the project assets."};
        result.info.transitions = {ResourceState::Missing, ResourceState::Loading,
                                   result.info.state};
        return result;
    }
}

ResourceSnapshot<DataTable>
ResourceManager::loadDataTable(const std::filesystem::path &relativePath) {
    try {
        return impl->load<DataTable>(identify(ResourceKind::DataTable, relativePath), false,
                                     [](const auto &root, const auto &relative) {
                                         return fps::resources::loadDataTable(root / relative);
                                     });
    } catch (const ResourceFailure &error) {
        ResourceSnapshot<DataTable> result;
        result.info.state = error.code == ResourceError::MissingFile ? ResourceState::Missing
                                                                     : ResourceState::Failed;
        result.info.diagnostic = {error.code, "load data table", error.what(),
                                  "Use a project-relative version-1 .fpstable asset."};
        result.info.transitions = {ResourceState::Missing, ResourceState::Loading,
                                   result.info.state};
        return result;
    }
}

ResourceSnapshot<GraphSource>
ResourceManager::loadGraph(ResourceKind kind, const std::filesystem::path &relativePath) {
    if (!isTextResourceKind(kind))
        throw std::invalid_argument("text resource kind must be a graph or gameplay content kind");
    try {
        return impl->load<GraphSource>(identify(kind, relativePath), false, loadGraphSource);
    } catch (const ResourceFailure &error) {
        ResourceSnapshot<GraphSource> result;
        result.info.state = error.code == ResourceError::MissingFile ? ResourceState::Missing
                                                                     : ResourceState::Failed;
        result.info.diagnostic = {
            error.code, "load graph", error.what(),
            "Use a project-relative graph or gameplay content document under the asset root."};
        result.info.transitions = {ResourceState::Missing, ResourceState::Loading,
                                   result.info.state};
        return result;
    }
}

ResourceSnapshot<Image> ResourceManager::reloadImage(const std::filesystem::path &relativePath) {
    try {
        return impl->load<Image>(identify(ResourceKind::Image, relativePath), true,
                                 fps::resources::loadImage);
    } catch (const ResourceFailure &error) {
        ResourceSnapshot<Image> result;
        result.info.state = ResourceState::Failed;
        result.info.diagnostic = {error.code, "reload image", error.what(),
                                  "Repair the path under the project asset root."};
        result.info.transitions = {ResourceState::Missing, ResourceState::Loading,
                                   ResourceState::Failed};
        return result;
    }
}

ResourceSnapshot<Mesh> ResourceManager::reloadMesh(const std::filesystem::path &relativePath) {
    try {
        return impl->load<Mesh>(identify(ResourceKind::Mesh, relativePath), true,
                                fps::resources::loadMesh);
    } catch (const ResourceFailure &error) {
        ResourceSnapshot<Mesh> result;
        result.info.state = ResourceState::Failed;
        result.info.diagnostic = {error.code, "reload mesh", error.what(),
                                  "Repair the path under the project asset root."};
        result.info.transitions = {ResourceState::Missing, ResourceState::Loading,
                                   ResourceState::Failed};
        return result;
    }
}

ResourceSnapshot<GameObjectSource>
ResourceManager::reloadGameObject(const std::filesystem::path &relativePath) {
    try {
        return impl->load<GameObjectSource>(identify(ResourceKind::GameObject, relativePath), true,
                                            loadGameObjectSource);
    } catch (const ResourceFailure &error) {
        ResourceSnapshot<GameObjectSource> result;
        result.info.state = ResourceState::Failed;
        result.info.diagnostic = {error.code, "reload game-object resource", error.what(),
                                  "Repair the path under the project asset root."};
        result.info.transitions = {ResourceState::Missing, ResourceState::Loading,
                                   ResourceState::Failed};
        return result;
    }
}

ResourceSnapshot<AudioClip>
ResourceManager::reloadAudio(const std::filesystem::path &relativePath) {
    try {
        return impl->load<AudioClip>(identify(ResourceKind::Audio, relativePath), true,
                                     fps::resources::loadAudioClip);
    } catch (const ResourceFailure &error) {
        ResourceSnapshot<AudioClip> result;
        result.info.state = ResourceState::Failed;
        result.info.diagnostic = {error.code, "reload audio", error.what(),
                                  "Repair the WAV inside the asset root, then retry Reload."};
        result.info.transitions = {ResourceState::Missing, ResourceState::Loading,
                                   ResourceState::Failed};
        return result;
    }
}

ResourceSnapshot<NavigationData>
ResourceManager::reloadNavigation(const std::filesystem::path &relativePath) {
    try {
        return impl->load<NavigationData>(identify(ResourceKind::Navigation, relativePath), true,
                                          fps::resources::loadNavigationData);
    } catch (const ResourceFailure &error) {
        ResourceSnapshot<NavigationData> result;
        result.info.state = ResourceState::Failed;
        result.info.diagnostic = {error.code, "reload navigation mesh", error.what(),
                                  "Repair the .fpsnav data or rebake from the current scene."};
        result.info.transitions = {ResourceState::Missing, ResourceState::Loading,
                                   ResourceState::Failed};
        return result;
    }
}

ResourceSnapshot<DataTable>
ResourceManager::reloadDataTable(const std::filesystem::path &relativePath) {
    try {
        return impl->load<DataTable>(identify(ResourceKind::DataTable, relativePath), true,
                                     [](const auto &root, const auto &relative) {
                                         return fps::resources::loadDataTable(root / relative);
                                     });
    } catch (const ResourceFailure &error) {
        ResourceSnapshot<DataTable> result;
        result.info.state = ResourceState::Failed;
        result.info.diagnostic = {error.code, "reload data table", error.what(),
                                  "Repair the table schema/rows under the project asset root."};
        result.info.transitions = {ResourceState::Missing, ResourceState::Loading,
                                   ResourceState::Failed};
        return result;
    }
}

ResourceSnapshot<GraphSource>
ResourceManager::reloadGraph(ResourceKind kind, const std::filesystem::path &relativePath) {
    if (!isTextResourceKind(kind))
        throw std::invalid_argument("text resource kind must be a graph or gameplay content kind");
    try {
        return impl->load<GraphSource>(identify(kind, relativePath), true, loadGraphSource);
    } catch (const ResourceFailure &error) {
        ResourceSnapshot<GraphSource> result;
        result.info.state = ResourceState::Failed;
        result.info.diagnostic = {error.code, "reload graph", error.what(),
                                  "Repair the graph path under the project asset root."};
        result.info.transitions = {ResourceState::Missing, ResourceState::Loading,
                                   ResourceState::Failed};
        return result;
    }
}

ResourceInfo ResourceManager::reload(const ResourceId &id) {
    if (id.value.empty())
        throw std::invalid_argument("resource id is empty");
    return impl->reloadId(id);
}

ResourceInfo ResourceManager::reportFailure(const ResourceId &id, std::string operation,
                                            std::string message, std::string nextAction,
                                            ResourceError code) {
    const auto normalized = identify(id.kind, id.relativePath);
    if (normalized != id)
        throw std::invalid_argument("resource failure requires a normalized project resource id");
    auto &record = impl->recordFor(id);
    impl->clearData(record, code, operation, message, nextAction);
    Impl::transition(record, ResourceState::Failed);
    return impl->infoFor(id);
}

ResourceInfo ResourceManager::invalidate(const ResourceId &id) {
    return reload(id);
}

ResourceInfo ResourceManager::unload(const ResourceId &id) {
    const auto found = impl->records.find(id.value);
    if (found == impl->records.end())
        return impl->infoFor(id);
    impl->clearData(found->second, ResourceError::NotResident, "unload",
                    "resource data was evicted from the manager cache",
                    "Use the same stable resource id to load it again.");
    Impl::transition(found->second, ResourceState::Missing);
    return impl->infoFor(id);
}

ResourceInfo ResourceManager::inspect(const ResourceId &id) const {
    return impl->infoFor(id);
}

std::vector<ResourceInfo> ResourceManager::resources() const {
    std::vector<ResourceInfo> result;
    result.reserve(impl->records.size());
    for (const auto &[key, record] : impl->records) {
        (void)key;
        result.push_back(impl->infoFor(record.info.id));
    }
    std::sort(result.begin(), result.end(),
              [](const ResourceInfo &a, const ResourceInfo &b) { return a.id.value < b.id.value; });
    return result;
}

std::vector<ResourceInfo> ResourceManager::refresh() {
    std::vector<ResourceId> ids;
    ids.reserve(impl->records.size());
    for (const auto &[key, record] : impl->records) {
        (void)key;
        ids.push_back(record.info.id);
    }
    for (const auto &id : ids) {
        const auto found = impl->records.find(id.value);
        if (found == impl->records.end())
            continue;
        if (id.kind == ResourceKind::Image)
            (void)impl->load<Image>(id, false, fps::resources::loadImage);
        else if (id.kind == ResourceKind::Mesh)
            (void)impl->load<Mesh>(id, false, fps::resources::loadMesh);
        else if (id.kind == ResourceKind::GameObject)
            (void)impl->load<GameObjectSource>(id, false, loadGameObjectSource);
        else if (id.kind == ResourceKind::Audio)
            (void)impl->load<AudioClip>(id, false, fps::resources::loadAudioClip);
        else if (id.kind == ResourceKind::Navigation)
            (void)impl->load<NavigationData>(id, false, fps::resources::loadNavigationData);
        else if (id.kind == ResourceKind::DataTable)
            (void)impl->load<DataTable>(id, false, [](const auto &root, const auto &relative) {
                return fps::resources::loadDataTable(root / relative);
            });
        else
            (void)impl->load<GraphSource>(id, false, loadGraphSource);
    }
    return resources();
}

void ResourceManager::replaceDependencies(
    std::span<const std::pair<ResourceId, ResourceId>> dependencies) {
    std::unordered_map<std::string, std::vector<ResourceId>> next;
    for (const auto &[parent, child] : dependencies) {
        const auto normalizedParent = identify(parent.kind, parent.relativePath);
        const auto normalizedChild = identify(child.kind, child.relativePath);
        if (parent.value != normalizedParent.value || child.value != normalizedChild.value)
            throw std::invalid_argument("resource dependency ids are not normalized project ids");
        if (parent == child)
            throw std::invalid_argument("resource cannot depend on itself");
        auto &outgoing = next[parent.value];
        if (std::find(outgoing.begin(), outgoing.end(), child) == outgoing.end())
            outgoing.push_back(child);
    }
    if (next == impl->sceneDependencies)
        return;
    impl->rebuildGraph(next, impl->importDependencies);
    impl->sceneDependencies = std::move(next);
}

void ResourceManager::registerImportSource(const ResourceId &runtimeResource,
                                           std::string sourceReference) {
    const auto normalizedId = identify(runtimeResource.kind, runtimeResource.relativePath);
    if (normalizedId != runtimeResource)
        throw std::invalid_argument("import provenance requires a normalized runtime resource id");
    sourceReference = impl->normalizeSourceReference(sourceReference);
    const auto old = impl->sourceReferences.find(runtimeResource.value);
    if (old != impl->sourceReferences.end() &&
        std::find(old->second.begin(), old->second.end(), sourceReference) != old->second.end())
        return;
    const std::optional<std::vector<std::string>> previous =
        old == impl->sourceReferences.end() ? std::nullopt
                                            : std::optional<std::vector<std::string>>(old->second);
    impl->sourceReferences[runtimeResource.value].push_back(std::move(sourceReference));
    if (const auto record = impl->records.find(runtimeResource.value);
        record != impl->records.end())
        record->second.info.sourceReferences = impl->sourceReferences[runtimeResource.value];
    try {
        impl->saveIndex();
    } catch (...) {
        if (previous)
            impl->sourceReferences[runtimeResource.value] = *previous;
        else
            impl->sourceReferences.erase(runtimeResource.value);
        if (const auto record = impl->records.find(runtimeResource.value);
            record != impl->records.end())
            record->second.info.sourceReferences = previous.value_or(std::vector<std::string>{});
        throw;
    }
}

void ResourceManager::registerImportDependency(const ResourceId &runtimeResource,
                                               const ResourceId &dependency) {
    registerDependency(runtimeResource, dependency);
}

void ResourceManager::registerDependency(const ResourceId &runtimeResource,
                                         const ResourceId &dependency) {
    const auto normalizedRuntime = identify(runtimeResource.kind, runtimeResource.relativePath);
    const auto normalizedDependency = identify(dependency.kind, dependency.relativePath);
    if (normalizedRuntime != runtimeResource || normalizedDependency != dependency ||
        runtimeResource == dependency)
        throw std::invalid_argument(
            "resource dependency ids must be normalized project resource ids");
    auto next = impl->importDependencies;
    auto &edges = next[runtimeResource.value];
    if (std::find(edges.begin(), edges.end(), dependency) != edges.end())
        return;
    edges.push_back(dependency);
    impl->rebuildGraph(impl->sceneDependencies, next);
    const auto previous = impl->importDependencies;
    impl->importDependencies = std::move(next);
    try {
        impl->saveIndex();
    } catch (...) {
        impl->importDependencies = previous;
        impl->rebuildGraph(impl->sceneDependencies, previous);
        throw;
    }
}

std::size_t ResourceManager::cachedBytes() const noexcept {
    return impl->residentBytes;
}

} // namespace fps::resources
