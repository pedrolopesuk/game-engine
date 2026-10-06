#pragma once

#include "engine/scene/scene.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <string>

namespace fps::editor {

// Minimal versioned project manifest. Asset and startup-scene references remain project-relative.
struct ProjectDocument {
    std::filesystem::path file;
    std::filesystem::path assetDirectory = "assets";
    std::filesystem::path startupScene = "scenes/main.fps";

    std::filesystem::path root() const {
        return std::filesystem::absolute(file).parent_path();
    }
    std::filesystem::path assetRoot() const {
        return root() / assetDirectory;
    }
    std::filesystem::path sceneFile() const {
        return root() / startupScene;
    }

    static ProjectDocument create(const std::filesystem::path &path) {
        ProjectDocument project;
        project.file = std::filesystem::absolute(path).lexically_normal();
        if (project.file.extension() != ".fpsproj")
            throw std::runtime_error("project file must use the .fpsproj extension");
        if (std::filesystem::exists(project.file) || std::filesystem::exists(project.sceneFile()))
            throw std::runtime_error(
                "project or default scene already exists; choose a new location");
        std::filesystem::create_directories(project.assetRoot());
        std::filesystem::create_directories(project.sceneFile().parent_path());
        fps::scene::Scene::defaultArena().save(project.sceneFile());
        project.save();
        return project;
    }

    void save() const {
        validateRelative(assetDirectory, ".");
        validateRelative(startupScene, ".fps");
        if (file.empty() || file.extension() != ".fpsproj")
            throw std::runtime_error("project file must use the .fpsproj extension");
        std::filesystem::create_directories(root());
        const auto temporary = std::filesystem::path(file.string() + ".tmp");
        const auto backup = std::filesystem::path(file.string() + ".bak");
        {
            std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
            if (!output)
                throw std::runtime_error("could not create temporary project file");
            output << "fps-project 1\nassets " << std::quoted(assetDirectory.generic_string())
                   << "\nscene " << std::quoted(startupScene.generic_string()) << '\n';
            output.close();
            if (!output)
                throw std::runtime_error("could not write project file");
        }
        std::error_code error;
        const bool existed = std::filesystem::exists(file);
        if (existed) {
            std::filesystem::remove(backup, error);
            error.clear();
            std::filesystem::rename(file, backup, error);
            if (error) {
                std::filesystem::remove(temporary, error);
                throw std::runtime_error("could not preserve existing project file");
            }
        }
        std::filesystem::rename(temporary, file, error);
        if (error) {
            if (existed) {
                std::error_code restoreError;
                std::filesystem::rename(backup, file, restoreError);
            }
            std::filesystem::remove(temporary, error);
            throw std::runtime_error("could not replace project file");
        }
        if (existed)
            std::filesystem::remove(backup, error);
    }

    static ProjectDocument load(const std::filesystem::path &path) {
        if (path.extension() != ".fpsproj")
            throw std::runtime_error("project file must use the .fpsproj extension");
        std::ifstream input(path, std::ios::binary);
        if (!input)
            throw std::runtime_error("project file is missing or inaccessible");
        std::string header, key, value;
        unsigned version = 0;
        if (!(input >> header >> version) || header != "fps-project" || version != 1)
            throw std::runtime_error("unsupported or malformed project format/version");
        ProjectDocument project;
        project.file = std::filesystem::absolute(path).lexically_normal();
        bool hasAssets = false, hasScene = false;
        while (input >> key >> std::quoted(value)) {
            if (key == "assets" && !hasAssets) {
                project.assetDirectory = std::filesystem::path(value);
                validateRelative(project.assetDirectory, ".");
                hasAssets = true;
            } else if (key == "scene" && !hasScene) {
                project.startupScene = std::filesystem::path(value);
                validateRelative(project.startupScene, ".fps");
                hasScene = true;
            } else {
                throw std::runtime_error("unknown or duplicate project field: " + key);
            }
        }
        if (!input.eof() || !hasAssets || !hasScene)
            throw std::runtime_error("project file is truncated or has trailing malformed data");
        const auto root = std::filesystem::canonical(project.root());
        const auto assets = std::filesystem::canonical(project.assetRoot());
        const auto assetMatch =
            std::mismatch(root.begin(), root.end(), assets.begin(), assets.end());
        if (assetMatch.first != root.end() || !std::filesystem::is_directory(assets))
            throw std::runtime_error("project asset directory is missing");
        const auto scene = std::filesystem::weakly_canonical(project.sceneFile());
        const auto sceneMatch = std::mismatch(root.begin(), root.end(), scene.begin(), scene.end());
        if (sceneMatch.first != root.end() || !std::filesystem::is_regular_file(scene))
            throw std::runtime_error("project startup scene is missing or outside the project");
        return project;
    }

  private:
    static void validateRelative(const std::filesystem::path &path, const char *extension) {
        if (path.empty() || path.is_absolute() || path.has_root_path() ||
            path.generic_string().find_first_of("\\\r\n") != std::string::npos ||
            (extension[0] == '.' && extension[1] != '\0' && path.extension() != extension))
            throw std::runtime_error("project references must be relative and use supported paths");
        for (const auto &part : path)
            if (part == ".." || part == ".")
                throw std::runtime_error("project references cannot escape the project root");
    }
};

} // namespace fps::editor
