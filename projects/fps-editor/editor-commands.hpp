#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace fps::editor {

struct NativeMenuColumn;

enum MenuCommand : int {
    MenuNewProject = 100,
    MenuOpenProject,
    MenuOpenScene,
    MenuSaveScene,
    MenuSaveSceneAs,
    MenuReloadScene,
    MenuExit,
    MenuUndo,
    MenuRedo,
    MenuAddActor,
    MenuDeleteSelected,
    MenuContentDrawer,
    MenuBottomDock,
    MenuCollision,
    MenuLocalSpace,
    MenuFrameSelected,
    MenuPlay,
    MenuPause,
    MenuStop,
    MenuValidateAssets,
    MenuShortcuts,
    MenuAbout,
    MenuNewBlueprint,
    MenuSaveBlueprint,
    MenuCloseBlueprint,
    MenuAssetSearch,
    MenuAssetShowReferences,
    MenuAssetRenameMove,
    MenuBuildNavigation,
    MenuNavigationOverlay,
    MenuPreviewRoute,
    MenuToggleBlueprintHost,
    MenuToggleAssetWindows,
    // Create > Shape (ADR 0040), in scene::BuiltinShape order.
    MenuCreateCube,
    MenuCreateSphere,
    MenuCreateCylinder,
    MenuCreateCapsule,
    MenuCreatePlane,
    // Placement (ADR 0041).
    MenuDropToSurface,
    MenuSurfaceSnap,
    // Unreal-style r.VSync toggle (off by default).
    MenuVSync,
    // Create > Light / Audio and View > Show Icons (ADR 0050).
    MenuCreateDirectionalLight,
    MenuCreatePointLight,
    MenuCreateSpotLight,
    MenuCreateSoundEmitter,
    MenuShowIcons,
    // Create > Light > Sky Light and Build > Map Check (ADR 0051).
    MenuCreateSkyLight,
    MenuMapCheck,
    MenuCreatePostProcessVolume,
    // Settings > Engine Scalability (ADR 0053), in fps::renderer::QualityLevel order, and the
    // Video Settings panel.
    MenuScalabilityLow,
    MenuScalabilityMedium,
    MenuScalabilityHigh,
    MenuScalabilityEpic,
    MenuScalabilityCinematic,
    MenuVideoSettings,
    MenuProjectSettings,
    MenuBehaviorTreeDebugger,
};

struct EditorCommand {
    int id = 0;
    std::string label;
    std::string shortcut;
    // Palette group; empty commands are listed under "General".
    std::string category;
};

// Display order of command palette groups.
inline constexpr const char *editorCommandCategories[]{"File",  "Edit", "Create", "View",
                                                       "Build", "Play", "Assets", "Settings",
                                                       "Tools", "Help", "General"};

class EditorCommandRegistry {
  public:
    void add(EditorCommand command);
    const EditorCommand *find(int id) const;
    std::vector<const EditorCommand *> search(std::string_view query) const;
    const std::vector<EditorCommand> &commands() const {
        return commands_;
    }

  private:
    std::vector<EditorCommand> commands_;
};

EditorCommandRegistry makeEditorCommandRegistry();
std::vector<NativeMenuColumn> editorMenuColumns();

} // namespace fps::editor
