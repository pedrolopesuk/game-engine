#include "projects/fps-editor/asset-editor-host.hpp"
#include "projects/fps-editor/editor-commands.hpp"

#include <cassert>
#include <stdexcept>

int main() {
    auto commands = fps::editor::makeEditorCommandRegistry();
    assert(commands.find(fps::editor::MenuSaveScene));
    assert(commands.find(fps::editor::MenuSaveScene)->shortcut == "Ctrl+S");
    assert(commands.search("blueprint").size() == 4);
    assert(commands.search("NOT A COMMAND").empty());
    assert(commands.find(fps::editor::MenuAssetSearch));
    assert(commands.find(fps::editor::MenuAssetShowReferences));
    assert(commands.find(fps::editor::MenuAssetRenameMove));
    bool duplicateRejected = false;
    try {
        commands.add({fps::editor::MenuSaveScene, "Duplicate", {}});
    } catch (const std::invalid_argument &) {
        duplicateRejected = true;
    }
    assert(duplicateRejected);

    fps::editor::AssetEditorHost host;
    host.upsert({"scene", "starter_arena.fps", fps::editor::AssetEditorKind::Scene, true});
    host.upsert({"blueprint:test-rifle", "test-rifle.fpsobj",
                 fps::editor::AssetEditorKind::Blueprint, false});
    assert(host.documents().size() == 2);
    assert(host.active() && host.active()->id == "scene");
    assert(host.activate("blueprint:test-rifle"));
    assert(host.active()->kind == fps::editor::AssetEditorKind::Blueprint);
    assert(!host.activate("missing"));
    host.close("blueprint:test-rifle");
    assert(host.active() && host.active()->id == "scene");
    host.close("scene");
    assert(host.active() == nullptr);
}
