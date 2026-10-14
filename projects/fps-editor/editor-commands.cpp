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
    commands.add({MenuNewProject, "New Project...", "Ctrl+Shift+N", "File"});
    commands.add({MenuOpenProject, "Open Project...", "Ctrl+O", "File"});
    commands.add({MenuOpenScene, "Open Scene...", "Ctrl+Shift+O", "File"});
    commands.add({MenuSaveScene, "Save Scene", "Ctrl+S", "File"});
    commands.add({MenuSaveSceneAs, "Save Scene As...", "Ctrl+Shift+S", "File"});
    commands.add({MenuSaveBlueprint, "Save Game Object Blueprint", "Ctrl+Shift+B", "File"});
    commands.add({MenuCloseBlueprint, "Close Game Object Blueprint", "Ctrl+Shift+W", "File"});
    commands.add({MenuNewBlueprint, "New Game Object Blueprint...", {}, "File"});
    commands.add({MenuReloadScene, "Reload Scene", {}, "File"});
    commands.add({MenuExit, "Exit", "Alt+F4", "File"});
    commands.add({MenuUndo, "Undo", "Ctrl+Z", "Edit"});
    commands.add({MenuRedo, "Redo", "Ctrl+Y", "Edit"});
    commands.add({MenuAddActor, "Add Actor", "Ctrl+Shift+A", "Edit"});
    commands.add({MenuDeleteSelected, "Delete Selected", "Del", "Edit"});
    commands.add({MenuDropToSurface, "Drop to Surface", "End", "Edit"});
    commands.add({MenuSurfaceSnap, "Toggle Surface Snap", {}, "Edit"});
    commands.add({MenuCreateCube, "Shape: Cube", {}, "Create"});
    commands.add({MenuCreateSphere, "Shape: Sphere", {}, "Create"});
    commands.add({MenuCreateCylinder, "Shape: Cylinder", {}, "Create"});
    commands.add({MenuCreateCapsule, "Shape: Capsule", {}, "Create"});
    commands.add({MenuCreatePlane, "Shape: Plane", {}, "Create"});
    commands.add({MenuCreateDirectionalLight, "Light: Directional (Sun)", {}, "Create"});
    commands.add({MenuCreatePointLight, "Light: Point", {}, "Create"});
    commands.add({MenuCreateSpotLight, "Light: Spot", {}, "Create"});
    commands.add({MenuCreateSkyLight, "Light: Sky Light", {}, "Create"});
    commands.add({MenuCreateSoundEmitter, "Audio: Sound Emitter", {}, "Create"});
    commands.add({MenuCreatePostProcessVolume, "Volume: Post Process Volume", {}, "Create"});
    commands.add({MenuContentDrawer, "Content", "Ctrl+Space", "View"});
    commands.add({MenuBottomDock, "Toggle Bottom Dock", {}, "View"});
    commands.add({MenuCollision, "Collision Overlay", {}, "View"});
    commands.add({MenuShowIcons, "Show Icons", {}, "View"});
    commands.add({MenuLocalSpace, "Local Transform Space", "X", "View"});
    commands.add({MenuFrameSelected, "Frame Selected", "F", "View"});
    commands.add({MenuPlay, "Play", "Alt+P", "Play"});
    commands.add({MenuPause, "Pause / Resume", "F9", "Play"});
    commands.add({MenuStop, "Stop", "F10", "Play"});
    commands.add({MenuValidateAssets, "Validate Project Assets", {}, "Tools"});
    commands.add({MenuShortcuts, "Keyboard Shortcuts", {}, "Help"});
    commands.add({MenuAbout, "About", {}, "Help"});
    commands.add({MenuAssetSearch, "Search Project Assets", "Ctrl+Shift+F", "Assets"});
    commands.add({MenuAssetShowReferences, "Show References for Selected Asset", {}, "Assets"});
    commands.add({MenuAssetRenameMove, "Rename or Move Selected Asset", {}, "Assets"});
    commands.add({MenuBuildNavigation, "Build Navigation", {}, "Build"});
    commands.add({MenuMapCheck, "Map Check", {}, "Build"});
    commands.add({MenuToggleBlueprintHost,
                  "Cycle Blueprint Editor Window: Separate / Docked in Main / Beside Viewport",
                  {},
                  "View"});
    commands.add({MenuToggleAssetWindows,
                  "Toggle Asset Editors: Separate Windows / Docked in Main Window",
                  {},
                  "View"});
    commands.add({MenuNavigationOverlay, "Navigation Overlay", "P", "View"});
    commands.add({MenuVSync, "VSync (r.VSync)", {}, "View"});
    commands.add({MenuPreviewRoute, "Preview Navigation Route", {}, "Build"});
    commands.add({MenuScalabilityLow, "Engine Scalability: Low (scalability 0)", {}, "Settings"});
    commands.add(
        {MenuScalabilityMedium, "Engine Scalability: Medium (scalability 1)", {}, "Settings"});
    commands.add({MenuScalabilityHigh, "Engine Scalability: High (scalability 2)", {}, "Settings"});
    commands.add({MenuScalabilityEpic, "Engine Scalability: Epic (scalability 3)", {}, "Settings"});
    commands.add({MenuScalabilityCinematic,
                  "Engine Scalability: Cinematic (scalability 4)",
                  {},
                  "Settings"});
    commands.add({MenuVideoSettings, "Video Settings...", {}, "Settings"});
    commands.add({MenuProjectSettings, "Project Settings...", {}, "Settings"});
    commands.add({MenuBehaviorTreeDebugger, "Behavior Tree Debugger (Starter Bot)", {}, "Tools"});
    return commands;
}

} // namespace fps::editor
