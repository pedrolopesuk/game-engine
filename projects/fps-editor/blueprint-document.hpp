#pragma once

#include "engine/scene/game-object-blueprint.hpp"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace fps::editor {

// Editor document state for the engine-owned game-object resource. The editor never keeps a second
// serialized representation: edits are typed GameObjectBlueprint values saved through M4.2 APIs.
class BlueprintDocument {
  public:
    bool open = false;
    std::filesystem::path relativePath;
    scene::GameObjectBlueprint blueprint;
    scene::GameObjectBlueprint savedBlueprint;
    std::vector<scene::GameObjectBlueprint> undo;
    std::vector<scene::GameObjectBlueprint> redo;

    bool dirty() const {
        return open && blueprint != savedBlueprint;
    }

    void create(std::filesystem::path path, std::string name) {
        validatePath(path);
        relativePath = std::move(path);
        blueprint = {std::move(name), {}};
        savedBlueprint = {};
        undo.clear();
        redo.clear();
        open = true;
    }

    void load(scene::GameObjectBlueprint value, std::filesystem::path path) {
        validatePath(path);
        relativePath = std::move(path);
        blueprint = std::move(value);
        savedBlueprint = blueprint;
        undo.clear();
        redo.clear();
        open = true;
    }

    void commit(const scene::GameObjectBlueprint &before) {
        undo.push_back(before);
        redo.clear();
        if (undo.size() > 128)
            undo.erase(undo.begin());
    }

    bool undoEdit() {
        if (undo.empty())
            return false;
        redo.push_back(blueprint);
        blueprint = std::move(undo.back());
        undo.pop_back();
        return true;
    }

    bool redoEdit() {
        if (redo.empty())
            return false;
        undo.push_back(blueprint);
        blueprint = std::move(redo.back());
        redo.pop_back();
        return true;
    }

    void save(resources::ResourceManager &manager) {
        if (!open)
            throw std::runtime_error("no Game Object Blueprint is open");
        const auto errors = scene::validate(blueprint);
        if (!errors.empty())
            throw std::invalid_argument("cannot save Blueprint: " + errors.front().code + ": " +
                                        errors.front().message);
        std::filesystem::create_directories((manager.projectRoot() / relativePath).parent_path());
        scene::saveGameObjectBlueprint(manager.projectRoot() / relativePath, blueprint);
        const auto resource = manager.reloadGameObject(relativePath);
        if (!resource)
            throw std::runtime_error("saved Blueprint could not be reloaded: " +
                                     resource.info.diagnostic.describe());
        // Full resolution also validates every supported mesh/image reference and records edges.
        (void)scene::resolveGameObjectInstance(manager, relativePath);
        savedBlueprint = blueprint;
    }

  private:
    static void validatePath(const std::filesystem::path &path) {
        if (path.empty() || path.is_absolute() || path.has_root_path() ||
            path.extension() != ".fpsobj")
            throw std::invalid_argument("Blueprint path must be a project-relative .fpsobj file");
        for (const auto &part : path)
            if (part == ".." || part == ".")
                throw std::invalid_argument("Blueprint path must remain inside the project assets");
    }
};

} // namespace fps::editor
