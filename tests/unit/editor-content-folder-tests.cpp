#include "engine/resources/asset-registry.hpp"
#include "engine/resources/resource-manager.hpp"
#include "projects/fps-editor/content-folders.hpp"

#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace fps::editor;
namespace fs = std::filesystem;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

struct TempRoot {
    fs::path path = fs::temp_directory_path() /
                    ("fps-folders-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TempRoot() {
        fs::create_directories(path);
    }
    ~TempRoot() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

void write(const fs::path &path, const std::string &text) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
}

std::string read(const fs::path &path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

template <typename Function> bool throws(Function function) {
    try {
        function();
    } catch (const std::exception &) {
        return true;
    }
    return false;
}

void namesAreValidated() {
    require(folderNameProblem("Audio").empty(), "plain name is valid");
    require(folderNameProblem("my folder 2").empty(), "spaces inside are valid");
    for (const char *bad :
         {"", ".", "..", "a/b", "a\\b", "a:b", "x*", "q?", "a|b", "trail.", "trail "})
        require(!folderNameProblem(bad).empty(), "invalid folder names are rejected");
    require(!folderNameProblem(std::string(65, 'a')).empty(), "overlong names are rejected");
}

void createRenameDelete(const fs::path &root) {
    const auto created = createContentFolder(root, {}, "ui");
    require(created == fs::path("ui") && fs::is_directory(root / "ui"), "folder is created");
    const auto nested = createContentFolder(root, "ui", "menus");
    require(nested == fs::path("ui/menus") && fs::is_directory(root / "ui" / "menus"),
            "nested folder is created");
    require(throws([&] { createContentFolder(root, {}, "ui"); }), "duplicate folder is rejected");
    require(throws([&] { createContentFolder(root, "missing", "x"); }),
            "missing parent is rejected");
    require(throws([&] { createContentFolder(root, "../outside", "x"); }),
            "a parent outside the assets root is rejected");
    require(throws([&] { createContentFolder(root, {}, "a/b"); }), "separators are rejected");

    require(renameEmptyFolder(root, "ui/menus", "screens") == fs::path("ui/screens") &&
                fs::is_directory(root / "ui" / "screens") && !fs::exists(root / "ui" / "menus"),
            "an empty folder is renamed in place");
    require(throws([&] { renameEmptyFolder(root, "ui/screens", "bad/name"); }),
            "rename validates the new name");
    createContentFolder(root, "ui", "other");
    require(throws([&] { renameEmptyFolder(root, "ui/screens", "other"); }),
            "rename onto an existing folder is rejected");
    write(root / "ui" / "screens" / "hud.fpsui", "x");
    require(throws([&] { renameEmptyFolder(root, "ui/screens", "renamed"); }),
            "a folder with assets cannot be renamed");
    require(throws([&] { deleteEmptyFolder(root, "ui/screens"); }),
            "a folder with assets cannot be deleted");
    require(fs::exists(root / "ui" / "screens" / "hud.fpsui"), "refused delete keeps the assets");
    deleteEmptyFolder(root, "ui/other");
    require(!fs::exists(root / "ui" / "other"), "an empty folder is deleted");
    require(throws([&] { deleteEmptyFolder(root, {}); }), "the root cannot be deleted");
    require(throws([&] { deleteEmptyFolder(root, "../x"); }), "paths outside the root are refused");
}

void listsEmptyFoldersAndBuildsRows(const fs::path &root) {
    createContentFolder(root, {}, "empty");
    createContentFolder(root, "empty", "deeper");
    const auto folders = listFolders(root);
    require(std::find(folders.begin(), folders.end(), "empty/deeper") != folders.end(),
            "empty folders are listed");
    const auto collapsed = visibleFolderRows(folders, {});
    require(std::none_of(collapsed.begin(), collapsed.end(),
                         [](const FolderRow &row) { return row.path == "empty/deeper"; }),
            "children of collapsed folders are hidden");
    const auto emptyRow = std::find_if(collapsed.begin(), collapsed.end(),
                                       [](const FolderRow &row) { return row.path == "empty"; });
    require(emptyRow != collapsed.end() && emptyRow->hasChildren && !emptyRow->expanded &&
                emptyRow->depth == 0,
            "a collapsed parent shows an expand arrow");
    const auto open = visibleFolderRows(folders, {"empty"});
    const auto deeper = std::find_if(
        open.begin(), open.end(), [](const FolderRow &row) { return row.path == "empty/deeper"; });
    require(deeper != open.end() && deeper->depth == 1 && !deeper->hasChildren,
            "expanding shows children one level in");
    const auto forced = visibleFolderRows(folders, {}, "empty/deeper");
    require(std::any_of(forced.begin(), forced.end(),
                        [](const FolderRow &row) { return row.path == "empty/deeper"; }),
            "the selected folder is always revealed");
}

void expandedStatePersists() {
    const std::set<std::string> state{"ui", "ui/menus", "audio"};
    require(parseExpandedFolders(serializeExpandedFolders(state)) == state,
            "expanded folders round-trip");
    require(parseExpandedFolders("").empty() && parseExpandedFolders("garbage 1\nopen x\n").empty(),
            "foreign text keeps the defaults");
    require(parseExpandedFolders("fps-content-folders 2\nopen a\n").empty(), "unknown version");
    const auto sanitized =
        parseExpandedFolders("fps-content-folders 1\nopen ../escape\nopen /abs\nopen ok\nopen \n");
    require(sanitized == std::set<std::string>{"ok"}, "unsafe entries are dropped");
}

void dropDestinationRules() {
    require(dropDestination("audio/shot.wav", "sfx") == fs::path("sfx/shot.wav"),
            "a drop keeps the file name");
    require(dropDestination("audio/shot.wav", {}) == fs::path("shot.wav"), "drop onto the root");
    require(dropDestination("audio/shot.wav", "audio").empty(),
            "dropping onto the current folder moves nothing");
    int moves = 0;
    require(moveAssetToFolder("a/x.wav", "a", [&](auto &&, auto &&) { ++moves; }).empty() &&
                moves == 0,
            "a no-op drop never calls the transactional move");
    fs::path seenFrom, seenTo;
    const auto moved = moveAssetToFolder("a/x.wav", "b", [&](const auto &from, const auto &to) {
        seenFrom = from;
        seenTo = to;
    });
    require(moved == fs::path("b/x.wav") && seenFrom == fs::path("a/x.wav") &&
                seenTo == fs::path("b/x.wav"),
            "a drop calls the move once with from and to");
}

// A real registry move: the Blueprint that references the mesh is rewritten with the new path.
void dropFixesUpReferences(const fs::path &sandbox) {
    TempRoot temp;
    const auto assets = temp.path / "assets";
    fs::create_directories(assets / "gameobjects");
    fs::copy_file(sandbox / "assets/gameobjects/animated-flag.fpsmesh",
                  assets / "gameobjects" / "original.fpsmesh");
    write(assets / "gameobjects" / "fixture.fpsobj",
          "fps-game-object 1\nname \"Fixture Object\"\ncomponent mesh\nmesh "
          "\"gameobjects/original.fpsmesh\"\ntexture \"\"\ntint 1 1 1 1\ntiling "
          "1\nendcomponent\n");
    createContentFolder(assets, {}, "meshes");
    fps::resources::ResourceManager manager(assets);
    fps::resources::AssetRegistry registry(manager, assets);
    registry.scan();
    const auto moved =
        moveAssetToFolder("gameobjects/original.fpsmesh", "meshes",
                          [&](const auto &from, const auto &to) { registry.renameMove(from, to); });
    require(moved == fs::path("meshes/original.fpsmesh"), "the asset lands in the folder");
    require(fs::exists(assets / "meshes" / "original.fpsmesh") &&
                !fs::exists(assets / "gameobjects" / "original.fpsmesh"),
            "the file moved");
    require(read(assets / "gameobjects" / "fixture.fpsobj").find("meshes/original.fpsmesh") !=
                std::string::npos,
            "references to the moved asset are rewritten");
    // A move onto an existing file fails and leaves both in place (transactional).
    fs::copy_file(assets / "meshes" / "original.fpsmesh", assets / "gameobjects" / "again.fpsmesh");
    createContentFolder(assets, {}, "clash");
    fs::copy_file(assets / "gameobjects" / "again.fpsmesh", assets / "clash" / "again.fpsmesh");
    registry.scan();
    require(throws([&] {
                moveAssetToFolder(
                    "gameobjects/again.fpsmesh", "clash",
                    [&](const auto &from, const auto &to) { registry.renameMove(from, to); });
            }),
            "a drop onto an existing name is refused");
    require(fs::exists(assets / "gameobjects" / "again.fpsmesh") &&
                fs::exists(assets / "clash" / "again.fpsmesh"),
            "a refused drop changes nothing");
}

} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::invalid_argument("Usage: fps_editor_content_folder_tests <sandbox project>");
        namesAreValidated();
        {
            TempRoot temp;
            createRenameDelete(temp.path);
        }
        {
            TempRoot temp;
            listsEmptyFoldersAndBuildsRows(temp.path);
        }
        expandedStatePersists();
        dropDestinationRules();
        dropFixesUpReferences(argv[1]);
    } catch (const std::exception &error) {
        std::cerr << "editor content folder test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "editor content folder tests passed\n";
    return 0;
}
