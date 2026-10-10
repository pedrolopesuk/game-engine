#pragma once

#include "engine/ui/ui-asset.hpp"

#include <string>

namespace fps::editor {

// One undoable state of a Widget Blueprint document: the widget tree plus the serialized widget
// graph (graph edits in the Designer's Graph tab share the same timeline).
struct WidgetSnapshot {
    std::string document; // project-relative path, the document's identity
    fps::ui::UiAsset asset;
    std::string graph;
};

// What the editor implements so undo/redo can swap a snapshot with the live document. Returns
// false when the document is no longer open (the history entry is then skipped).
class WidgetSnapshotHost {
  public:
    virtual ~WidgetSnapshotHost() = default;
    virtual bool exchange(WidgetSnapshot &snapshot) = 0;
};

} // namespace fps::editor
