#pragma once

#include "engine/ui/ui-runtime.hpp"
#include "engine/ui/ui-text-edit.hpp"

namespace fps::ui {

// Control metrics in layout units, shared by interaction (hit areas) and drawing.
inline constexpr float sliderHandleRadius = 10;
inline constexpr float sliderTrackHeight = 6;
inline constexpr float comboPopupPadding = 4;
inline constexpr float comboItemPadding = 12;

// One played or seeked widget animation of an instance (ADR 0063, part 11).
struct AnimationPlayback {
    std::string name;
    float time = 0;      // seconds into the animation
    float direction = 1; // +1 forward, -1 reverse
    bool playing = false;
};

// List View and Tile View (ADR 0063, part 14).
inline bool isListWidget(WidgetType type) {
    return type == WidgetType::ListView || type == WidgetType::TileView;
}

struct UiManager::Instance {
    std::string handle;
    std::string assetPath;
    UiAsset asset;
    LayoutTree tree;
    float scale = 1; // layout units to physical pixels
    Vec2 layoutViewport;
    std::unique_ptr<script::Instance> graph;
    std::size_t logCursor = 0;
    std::vector<AnimationPlayback> playbacks;
    bool failureReported = false;
    bool inViewport = false;
    int zOrder = 0;
    std::uint64_t stamp = 0;
    // Scroll Box offsets by widget name (runtime state, not authored; ADR 0063).
    std::map<std::string, float> scrollOffsets;
    // Editable Text state by widget name: the caret and selection (the text itself lives in the
    // widget's props).
    std::map<std::string, TextEdit> textEdits;
    // Seconds of UI time (Throbber animation).
    float animationSeconds = 0;
    // List View / Tile View (ADR 0063, part 14). `base` is the expanded tree before rows are
    // generated; the tree is rebuilt from it when the visible rows change (`rowSignature`).
    Widget base;
    std::string rowSignature;
    std::map<std::string, std::size_t> listSelection; // widget name -> selected item index
};

// Clips a polygon (a triangle in the geometry canvas) to an axis-aligned rectangle in pixels,
// interpolating every vertex attribute (UVs, colour, alpha). Sutherland-Hodgman; the result is
// empty when nothing is left.
std::vector<UiVertex> clipPolygonToRect(const std::vector<UiVertex> &polygon, const Rect &rect);

// Height of one Combo Box popup row and the popup rectangle (layout units) under `node`,
// flipped above the combo when it would leave `viewport`.
float comboItemHeight(const WidgetProps &props);
Rect comboPopupRect(const LayoutNode &node, Vec2 viewport);

} // namespace fps::ui
