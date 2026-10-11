#pragma once

#include "engine/scene/scene.hpp"
#include "projects/fps-editor/outliner-visibility.hpp"
#include "projects/fps-editor/selection-set.hpp"

#include <imgui.h>

#include <cstdint>
#include <vector>

namespace fps::editor {

// What the user did in the Outliner this frame. The caller applies clicks after the whole tree
// is drawn, so a Shift+click range can use the complete visible row order.
struct OutlinerEvents {
    std::uint64_t clicked = 0; // left-clicked row (0 = none)
    bool shift = false;
    bool ctrl = false;
    std::uint64_t context = 0;          // right-clicked row (0 = none)
    std::uint64_t toggledEye = 0;       // eye clicked this frame (0 = none)
    std::uint64_t toggledLock = 0;      // lock clicked this frame (0 = none)
    std::vector<std::uint64_t> visible; // drawn rows, top to bottom
};

// Draws the hierarchy rows under `parent`; selected rows are highlighted.
float drawOutliner(const scene::Scene &scene, std::uint64_t parent, const SelectionSet &selection,
                   const ImGuiTextFilter &filter, OutlinerEvents &events, float guideX = -1,
                   OutlinerVisibility *visibility = nullptr);

// Applies a recorded left click: plain = only that row, Ctrl = toggle, Shift = visible range.
// A right-clicked row outside the selection becomes the only selection; inside it, the primary.
inline void applyOutlinerEvents(SelectionSet &selection, const OutlinerEvents &events) {
    if (events.clicked != 0)
        selection.outlinerClick(events.visible, events.clicked, events.shift, events.ctrl);
    if (events.context != 0) {
        if (selection.contains(events.context))
            selection.setPrimary(events.context);
        else
            selection.selectOnly(events.context);
    }
}

} // namespace fps::editor
