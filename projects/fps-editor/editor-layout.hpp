#pragma once

#include <algorithm>
#include <cmath>

namespace fps::editor {

struct EditorRect {
    float x = 0;
    float y = 0;
    float width = 0;
    float height = 0;
};

struct EditorLayoutSettings {
    float rightWidth = 0;
    float outlinerHeight = 0;
    float expandedDockHeight = 0;
    bool dockExpanded = false;
    int bottomTab = 0;
    // Footer "Surface Snap" toggle (ADR 0041); optional trailing field in the layout file.
    bool surfaceSnap = false;
    // Area contents (ADR 0061): which editor type each right-column slot shows. false = Outliner on
    // top and Details below (default); true = Details on top and Outliner below.
    bool detailsOnTop = false;
};

enum class RightAreaType { Outliner, Details };
enum class RightAreaSlot { Top, Bottom };

// The editor-type switcher in an area header: choosing a type for a slot swaps the two areas when
// the other slot already shows it, so the right column always holds one of each.
inline void setRightAreaType(EditorLayoutSettings &settings, RightAreaSlot slot,
                             RightAreaType type) {
    const bool detailsTop = slot == RightAreaSlot::Top ? type == RightAreaType::Details
                                                       : type == RightAreaType::Outliner;
    settings.detailsOnTop = detailsTop;
}

inline RightAreaType rightAreaType(const EditorLayoutSettings &settings, RightAreaSlot slot) {
    const bool details = (slot == RightAreaSlot::Top) == settings.detailsOnTop;
    return details ? RightAreaType::Details : RightAreaType::Outliner;
}

struct EditorLayout {
    static constexpr float menuHeight = 0; // the menu bar is the native window menu
    static constexpr float toolbarHeight = 34;
    static constexpr float viewportToolbarHeight = 28;
    static constexpr float toolRailWidth = 36;
    // Matches the viewport toolbar so the footer can host the 28 px snap controls.
    static constexpr float statusHeight = 26;
    static constexpr float collapsedDockHeight = 26;
    static constexpr float splitterSize = 4;

    EditorRect menu;
    EditorRect toolbar;
    EditorRect toolRail;
    EditorRect viewportToolbar;
    EditorRect viewport;
    EditorRect rightColumn;
    EditorRect outliner;
    EditorRect inspector;
    EditorRect dock;
    EditorRect status;
    EditorRect rightSplitter;
    EditorRect rightStackSplitter;
    EditorRect dockSplitter;
    float rightWidth = 0;
    float outlinerHeight = 0;
    float dockHeight = 0;

    static EditorLayout calculate(float width, float height, const EditorLayoutSettings &settings) {
        // Whole-pixel geometry: 1 px panel seams must land on exact pixel columns/rows.
        width = std::max(std::round(width), 1.f);
        height = std::max(std::round(height), 1.f);
        const float rightMaximum = std::max(240.f, std::min(440.f, width * .42f));
        const float rightDefault = std::clamp(width * .265f, 240.f, rightMaximum);
        const float rightWidth =
            std::round(std::clamp(settings.rightWidth > 0 ? settings.rightWidth : rightDefault,
                                  std::min(240.f, rightMaximum), rightMaximum));
        const float dockMaximum = std::max(160.f, std::min(340.f, height * .42f));
        const float dockDefault = std::clamp(height * .30f, 150.f, dockMaximum);
        const float dockHeight = std::round(
            settings.dockExpanded
                ? std::clamp(settings.expandedDockHeight > 0 ? settings.expandedDockHeight
                                                             : dockDefault,
                             std::min(150.f, dockMaximum), dockMaximum)
                : std::min(collapsedDockHeight, std::max(1.f, height - statusHeight)));
        const float bodyTop = menuHeight + toolbarHeight;
        const float dockTop =
            std::max(bodyTop + viewportToolbarHeight + 90.f, height - statusHeight - dockHeight);
        const float rightHeight = std::max(1.f, dockTop - bodyTop);
        const float outlinerMaximum = std::max(112.f, rightHeight - 150.f);
        const float outlinerDefault = std::clamp(rightHeight * .34f, 112.f, outlinerMaximum);
        const float outlinerHeight = std::round(
            std::clamp(settings.outlinerHeight > 0 ? settings.outlinerHeight : outlinerDefault,
                       std::min(112.f, outlinerMaximum), outlinerMaximum));
        const float rightX = std::max(toolRailWidth + 260.f, width - rightWidth);
        const float centerWidth = std::max(1.f, rightX - toolRailWidth);
        const float viewportY = bodyTop + viewportToolbarHeight;
        const float viewportHeight = std::max(1.f, dockTop - viewportY);

        EditorLayout result;
        result.menu = {0, 0, width, menuHeight};
        result.toolbar = {0, menuHeight, width, toolbarHeight};
        result.toolRail = {0, bodyTop, toolRailWidth, rightHeight};
        result.viewportToolbar = {toolRailWidth, bodyTop, centerWidth, viewportToolbarHeight};
        result.viewport = {toolRailWidth, viewportY, centerWidth, viewportHeight};
        result.rightColumn = {rightX, bodyTop, rightWidth, rightHeight};
        result.outliner = {rightX, bodyTop, rightWidth, outlinerHeight};
        result.inspector = {rightX, bodyTop + outlinerHeight, rightWidth,
                            std::max(1.f, rightHeight - outlinerHeight)};
        result.dock = {0, dockTop, width, dockHeight};
        result.status = {0, height - statusHeight, width, statusHeight};
        result.rightSplitter = {rightX - splitterSize * .5f, bodyTop, splitterSize, rightHeight};
        result.rightStackSplitter = {rightX, bodyTop + outlinerHeight - splitterSize * .5f,
                                     rightWidth, splitterSize};
        result.dockSplitter = {0, dockTop - splitterSize * .5f, width, splitterSize};
        result.rightWidth = rightWidth;
        result.outlinerHeight = outlinerHeight;
        result.dockHeight = dockHeight;
        return result;
    }
};

} // namespace fps::editor
