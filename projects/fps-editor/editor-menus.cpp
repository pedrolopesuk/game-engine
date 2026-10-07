#include "projects/fps-editor/editor-commands.hpp"
#include "projects/fps-editor/native-menu.hpp"

namespace fps::editor {

std::vector<NativeMenuColumn> editorMenuColumns() {
    return {
        {"&File",
         {{MenuNewProject, "&New Project...\tCtrl+Shift+N"},
          {MenuOpenProject, "&Open Project...\tCtrl+O"},
          {0, nullptr},
          {MenuOpenScene, "Open &Scene...\tCtrl+Shift+O"},
          {MenuSaveScene, "Save Scene\tCtrl+S"},
          {MenuSaveSceneAs, "Save Scene &As...\tCtrl+Shift+S"},
          {MenuSaveBlueprint, "Save Game Object Blueprint\tCtrl+Shift+B"},
          {MenuCloseBlueprint, "Close Game Object Blueprint\tCtrl+Shift+W"},
          {MenuNewBlueprint, "New Game Object Blueprint..."},
          {MenuReloadScene, "&Reload Scene"},
          {0, nullptr},
          {MenuExit, "E&xit\tAlt+F4"}}},
        {"&Edit",
         {{MenuUndo, "&Undo\tCtrl+Z"},
          {MenuRedo, "&Redo\tCtrl+Y"},
          {0, nullptr},
          {MenuAddActor, "&Add Actor\tCtrl+Shift+A"},
          {MenuDeleteSelected, "&Delete\tDel"}}},
        {"&Create",
         {{MenuCreateCube, "Shape: &Cube"},
          {MenuCreateSphere, "Shape: &Sphere"},
          {MenuCreateCylinder, "Shape: C&ylinder"},
          {MenuCreateCapsule, "Shape: C&apsule"},
          {MenuCreatePlane, "Shape: &Plane"}}},
        {"&View",
         {{MenuContentDrawer, "&Content Drawer\tCtrl+Space"},
          {MenuBottomDock, "&Bottom Dock"},
          {0, nullptr},
          {MenuCollision, "C&ollision Overlay"},
          {MenuNavigationOverlay, "&Navigation Overlay\tP"},
          {MenuLocalSpace, "&Local Transform Space\tX"},
          {MenuFrameSelected, "&Frame Selected\tF"},
          {0, nullptr},
          {MenuToggleBlueprintHost, "Blueprint Editor: &Window / Beside Viewport"}}},
        {"&Build",
         {{MenuBuildNavigation, "Build &Navigation"},
          {MenuPreviewRoute, "&Preview Navigation Route"}}},
        {"Pla&y",
         {{MenuPlay, "&Play\tAlt+P"}, {MenuPause, "&Pause\tF9"}, {MenuStop, "&Stop\tF10"}}},
        {"&Tools", {{MenuValidateAssets, "&Validate Project Assets"}}},
        {"&Help", {{MenuShortcuts, "&Keyboard Shortcuts"}, {0, nullptr}, {MenuAbout, "&About"}}},
    };
}
} // namespace fps::editor
