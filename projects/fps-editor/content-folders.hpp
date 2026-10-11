#pragma once

// Folder operations of the Content panel's folder tree: listing real folders (including empty
// ones), expand/collapse state and its persistence, create / rename / delete-empty, and the
// destination of an asset dropped onto a folder. Pure filesystem and string logic with no UI, so
// the editor and the tests share it. Asset moves themselves go through the transactional
// AssetRegistry::renameMove (reference fix-up) supplied by the caller.

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fps::editor {

constexpr std::size_t maxContentFolders = 1024;
constexpr std::size_t maxContentFolderDepth = 12;

// A folder name is one path segment: no separators, no dots-only names, no characters Windows
// rejects, no trailing space or dot.
inline std::string folderNameProblem(std::string_view name) {
    if (name.empty())
        return "Folder name cannot be empty";
    if (name == "." || name == "..")
        return "Folder name cannot be '.' or '..'";
    if (name.find_first_of("\\/:*?\"<>|") != std::string_view::npos)
        return "Folder name cannot contain \\ / : * ? \" < > |";
    for (const char character : name)
        if (static_cast<unsigned char>(character) < 32)
            return "Folder name cannot contain control characters";
    if (name.back() == ' ' || name.back() == '.')
        return "Folder name cannot end with a space or a dot";
    if (name.size() > 64)
        return "Folder name is limited to 64 characters";
    return {};
}

// Every directory below `root` (project-relative, generic separators, sorted), empty ones included.
// Symlinked directories are skipped; the walk is bounded.
inline std::vector<std::string> listFolders(const std::filesystem::path &root) {
    std::set<std::string> result;
    std::error_code error;
    if (!std::filesystem::is_directory(root, error))
        return {};
    for (std::filesystem::recursive_directory_iterator it(root, error), end; !error && it != end;
         it.increment(error)) {
        if (it->is_symlink(error)) {
            it.disable_recursion_pending();
            continue;
        }
        if (!it->is_directory(error))
            continue;
        const auto relative = std::filesystem::relative(it->path(), root, error);
        if (error || relative.empty())
            break;
        if (static_cast<std::size_t>(std::distance(relative.begin(), relative.end())) >
            maxContentFolderDepth) {
            it.disable_recursion_pending();
            continue;
        }
        result.insert(relative.generic_string());
        if (result.size() >= maxContentFolders)
            break;
    }
    return {result.begin(), result.end()};
}

struct FolderRow {
    std::string path; // Project-relative, e.g. "ui/menus".
    std::string name;
    int depth = 0;
    bool hasChildren = false;
    bool expanded = false;
};

// Rows to draw for `folders` (sorted, closed under parents): a folder is visible when every
// ancestor is expanded. `forceVisible` (the selected folder) expands its ancestors so a selection
// is never hidden.
inline std::vector<FolderRow> visibleFolderRows(const std::vector<std::string> &folders,
                                                const std::set<std::string> &expanded,
                                                std::string_view forceVisible = {}) {
    std::set<std::string> all(folders.begin(), folders.end());
    // Parents of listed folders always exist as rows, even when only a leaf was supplied.
    for (const auto &folder : folders)
        for (auto parent = std::filesystem::path(folder).parent_path(); !parent.empty();
             parent = parent.parent_path())
            all.insert(parent.generic_string());
    std::set<std::string> open = expanded;
    for (auto parent = std::filesystem::path(std::string(forceVisible)).parent_path();
         !parent.empty(); parent = parent.parent_path())
        open.insert(parent.generic_string());
    std::vector<FolderRow> rows;
    for (const auto &folder : all) {
        const std::filesystem::path path(folder);
        bool shown = true;
        for (auto parent = path.parent_path(); !parent.empty(); parent = parent.parent_path())
            if (!open.contains(parent.generic_string())) {
                shown = false;
                break;
            }
        if (!shown)
            continue;
        FolderRow row;
        row.path = folder;
        row.name = path.filename().string();
        row.depth = static_cast<int>(std::distance(path.begin(), path.end())) - 1;
        row.hasChildren = std::any_of(all.begin(), all.end(), [&](const std::string &other) {
            return other.size() > folder.size() && other.starts_with(folder + "/");
        });
        row.expanded = open.contains(folder);
        rows.push_back(std::move(row));
    }
    return rows;
}

// "fps-content-folders 1\nopen <path>\n..."
inline std::string serializeExpandedFolders(const std::set<std::string> &expanded) {
    std::ostringstream out;
    out << "fps-content-folders 1\n";
    for (const auto &folder : expanded)
        out << "open " << folder << '\n';
    return out.str();
}

inline std::set<std::string> parseExpandedFolders(std::string_view text) {
    std::istringstream in{std::string(text)};
    std::string signature;
    int version = 0;
    if (!(in >> signature >> version) || signature != "fps-content-folders" || version != 1)
        return {};
    std::set<std::string> result;
    std::string line;
    std::getline(in, line);
    while (std::getline(in, line) && result.size() < maxContentFolders) {
        if (!line.starts_with("open ") || line.size() <= 5)
            continue;
        const auto folder = line.substr(5);
        const std::filesystem::path path(folder);
        if (path.has_root_path() || folder.find("..") != std::string::npos)
            continue;
        result.insert(folder);
    }
    return result;
}

inline std::filesystem::path confinedFolder(const std::filesystem::path &root,
                                            const std::filesystem::path &relative) {
    if (relative.is_absolute() || relative.has_root_path() ||
        std::any_of(relative.begin(), relative.end(),
                    [](const auto &part) { return part == ".."; }))
        throw std::invalid_argument("folder path must stay inside the project assets");
    return (root / relative).lexically_normal();
}

// Creates `<parent>/<name>`; returns its project-relative path. Fails when it already exists.
inline std::filesystem::path createContentFolder(const std::filesystem::path &root,
                                                 const std::filesystem::path &parent,
                                                 std::string_view name) {
    if (const auto problem = folderNameProblem(name); !problem.empty())
        throw std::invalid_argument(problem);
    const auto relative = (parent / std::string(name)).lexically_normal();
    const auto absolute = confinedFolder(root, relative);
    if (!parent.empty() && !std::filesystem::is_directory(confinedFolder(root, parent)))
        throw std::runtime_error("parent folder does not exist: " + parent.generic_string());
    if (std::filesystem::exists(absolute))
        throw std::runtime_error("a file or folder named '" + std::string(name) +
                                 "' already exists here");
    std::filesystem::create_directory(absolute);
    return relative;
}

inline bool folderIsEmpty(const std::filesystem::path &root,
                          const std::filesystem::path &relative) {
    const auto absolute = confinedFolder(root, relative);
    return std::filesystem::is_directory(absolute) &&
           std::filesystem::directory_iterator(absolute) == std::filesystem::directory_iterator();
}

// Renames an empty folder in place; returns the new project-relative path.
inline std::filesystem::path renameEmptyFolder(const std::filesystem::path &root,
                                               const std::filesystem::path &relative,
                                               std::string_view newName) {
    if (relative.empty())
        throw std::invalid_argument("the assets root cannot be renamed");
    if (const auto problem = folderNameProblem(newName); !problem.empty())
        throw std::invalid_argument(problem);
    if (!folderIsEmpty(root, relative))
        throw std::runtime_error("only empty folders can be renamed; move the assets out first");
    const auto target = (relative.parent_path() / std::string(newName)).lexically_normal();
    const auto absoluteTarget = confinedFolder(root, target);
    if (target == relative)
        return relative;
    if (std::filesystem::exists(absoluteTarget))
        throw std::runtime_error("a file or folder named '" + std::string(newName) +
                                 "' already exists here");
    std::filesystem::rename(confinedFolder(root, relative), absoluteTarget);
    return target;
}

// Deletes a folder only when it is completely empty.
inline void deleteEmptyFolder(const std::filesystem::path &root,
                              const std::filesystem::path &relative) {
    if (relative.empty())
        throw std::invalid_argument("the assets root cannot be deleted");
    if (!folderIsEmpty(root, relative))
        throw std::runtime_error("only empty folders can be deleted; move the assets out first");
    std::filesystem::remove(confinedFolder(root, relative));
}

// Where `asset` lands when dropped on `folder` (empty = the assets root); nullopt-like empty path
// when it already lives there.
inline std::filesystem::path dropDestination(const std::filesystem::path &asset,
                                             const std::filesystem::path &folder) {
    const auto destination = (folder / asset.filename()).lexically_normal();
    return destination == asset.lexically_normal() ? std::filesystem::path{} : destination;
}

// Moves a dropped asset into a folder through the supplied transactional move (the asset registry
// rewrites every reference or rolls the whole move back). Returns the new relative path, or an
// empty path when nothing had to move.
inline std::filesystem::path moveAssetToFolder(
    const std::filesystem::path &asset, const std::filesystem::path &folder,
    const std::function<void(const std::filesystem::path &, const std::filesystem::path &)> &move) {
    const auto destination = dropDestination(asset, folder);
    if (destination.empty())
        return {};
    move(asset, destination);
    return destination;
}

} // namespace fps::editor
