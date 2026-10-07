#include "projects/fps-editor/editor-commands.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <utility>

namespace fps::editor {
namespace {
std::string lowercase(std::string_view value) {
    std::string result(value);
    std::transform(result.begin(), result.end(), result.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return result;
}
} // namespace

void EditorCommandRegistry::add(EditorCommand command) {
    if (command.id <= 0 || command.label.empty())
        throw std::invalid_argument("editor commands require a positive id and label");
    if (find(command.id))
        throw std::invalid_argument("duplicate editor command id: " + std::to_string(command.id));
    commands_.push_back(std::move(command));
}

const EditorCommand *EditorCommandRegistry::find(int id) const {
    const auto found = std::find_if(commands_.begin(), commands_.end(),
                                    [id](const auto &command) { return command.id == id; });
    return found == commands_.end() ? nullptr : &*found;
}

std::vector<const EditorCommand *> EditorCommandRegistry::search(std::string_view query) const {
    const auto needle = lowercase(query);
    std::vector<const EditorCommand *> matches;
    for (const auto &command : commands_)
        if (needle.empty() || lowercase(command.label).find(needle) != std::string::npos)
            matches.push_back(&command);
    return matches;
}

EditorCommandRegistry makeEditorCommandRegistry() {
    EditorCommandRegistry commands;
    commands.add({MenuNewProject, "New Project...", "Ctrl+Shift+N"});
    commands.add({MenuOpenProject, "Open Project...", "Ctrl+O"});
    commands.add({MenuOpenScene, "Open Scene...", "Ctrl+Shift+O"});
    commands.add({MenuSaveScene, "Save Scene", "Ctrl+S"});
    commands.add({MenuSaveSceneAs, "Save Scene As...", "Ctrl+Shift+S"});
    commands.add({MenuSaveBlueprint, "Save Game Object Blueprint", "Ctrl+Shift+B"});
    commands.add({MenuCloseBlueprint, "Close Game Object Blueprint", "Ctrl+Shift+W"});
    commands.add({MenuNewBlueprint, "New Game Object Blueprint...", {}});
    commands.add({MenuReloadScene, "Reload Scene", {}});
    commands.add({MenuExit, "Exit", "Alt+F4"});
    commands.add({MenuUndo, "Undo", "Ctrl+Z"});
    commands.add({MenuRedo, "Redo", "Ctrl+Y"});
    commands.add({MenuAddActor, "Add Actor", "Ctrl+Shift+A"});
    commands.add({MenuDeleteSelected, "Delete Selected", "Del"});
    commands.add({MenuContentDrawer, "Content Drawer", "Ctrl+Space"});
    commands.add({MenuBottomDock, "Toggle Bottom Dock", {}});
    commands.add({MenuCollision, "Collision Overlay", {}});
    commands.add({MenuLocalSpace, "Local Transform Space", "X"});
    commands.add({MenuFrameSelected, "Frame Selected", "F"});
    commands.add({MenuPlay, "Play", "Alt+P"});
    commands.add({MenuPause, "Pause / Resume", "F9"});
    commands.add({MenuStop, "Stop", "F10"});
    commands.add({MenuValidateAssets, "Validate Project Assets", {}});
    commands.add({MenuShortcuts, "Keyboard Shortcuts", {}});
    commands.add({MenuAbout, "About", {}});
    commands.add({MenuAssetSearch, "Search Project Assets", "Ctrl+Shift+F"});
    commands.add({MenuAssetShowReferences, "Show References for Selected Asset", {}});
    commands.add({MenuAssetRenameMove, "Rename or Move Selected Asset", {}});
    return commands;
}

} // namespace fps::editor
