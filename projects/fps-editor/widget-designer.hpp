#pragma once

// UI Designer document model (ADR 0055), the editor's UMG Designer: a Widget Blueprint
// (`.fpsui`) with its widget graph, the selection, canvas geometry helpers (anchor presets,
// move/resize math, picking) and editing operations. No ImGui here so the behaviour is unit
// tested; widget-designer-ui.hpp draws the panels. Every mutating operation leaves undo to the
// caller, which records a WidgetSnapshot in the editor-wide EditorTransactions timeline.

#include "engine/scene/gameplay-assets.hpp"
#include "engine/script/script.hpp"
#include "engine/ui/ui-asset.hpp"
#include "engine/ui/ui-layout.hpp"
#include "projects/fps-editor/widget-snapshot.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fps::editor {

// ---- Preview resolutions -----------------------------------------------------------------

struct ResolutionPreset {
    const char *label;
    int width;
    int height;
};
inline constexpr ResolutionPreset resolutionPresets[] = {{"1920 x 1080 (16:9)", 1920, 1080},
                                                         {"2560 x 1440 (16:9)", 2560, 1440},
                                                         {"1366 x 768", 1366, 768},
                                                         {"1280 x 720 (720p)", 1280, 720},
                                                         {"1024 x 768 (4:3)", 1024, 768},
                                                         {"2560 x 1080 (21:9)", 2560, 1080},
                                                         {"1080 x 1920 (portrait)", 1080, 1920}};
inline constexpr int resolutionPresetCount =
    static_cast<int>(sizeof(resolutionPresets) / sizeof(resolutionPresets[0]));

// ---- Palette -------------------------------------------------------------------------------

struct PaletteEntry {
    fps::ui::WidgetType type;
    const char *category;
    const char *label;
    const char *tooltip;
};
inline constexpr PaletteEntry palette[] = {
    {fps::ui::WidgetType::CanvasPanel, "Panel", "Canvas Panel",
     "Free layout: anchors, offsets, alignment and Z-Order."},
    {fps::ui::WidgetType::VerticalBox, "Panel", "Vertical Box", "Stacks children top to bottom."},
    {fps::ui::WidgetType::HorizontalBox, "Panel", "Horizontal Box",
     "Lines children up left to right."},
    {fps::ui::WidgetType::Overlay, "Panel", "Overlay", "Layers children on top of each other."},
    {fps::ui::WidgetType::Border, "Panel", "Border",
     "One child with a background, outline and padding."},
    {fps::ui::WidgetType::SizeBox, "Panel", "Size Box", "One child with a forced or limited size."},
    {fps::ui::WidgetType::Spacer, "Panel", "Spacer", "Empty space of a fixed size."},
    {fps::ui::WidgetType::ScrollBox, "Panel", "Scroll Box",
     "Scrolls its children along one axis; wheel or focus moves it."},
    {fps::ui::WidgetType::UniformGrid, "Panel", "Uniform Grid",
     "Equal cells; each child picks its row and column."},
    {fps::ui::WidgetType::Grid, "Panel", "Grid",
     "Tracks sized by content; children pick row, column and span."},
    {fps::ui::WidgetType::WrapBox, "Panel", "Wrap Box", "Flows children left to right and wraps."},
    {fps::ui::WidgetType::WidgetSwitcher, "Panel", "Widget Switcher",
     "Shows one child at a time, by active index."},
    {fps::ui::WidgetType::NamedSlot, "Panel", "Named Slot", "One child inset by its padding."},
    {fps::ui::WidgetType::UserWidget, "Panel", "User Widget",
     "A placed Widget Blueprint, with the properties it exposes."},
    {fps::ui::WidgetType::ListView, "Panel", "List View",
     "Rows from a script array; each visible item is an entry widget. Selection raises "
     "OnSelectionChanged."},
    {fps::ui::WidgetType::TileView, "Panel", "Tile View",
     "The same as a List View, wrapped into tile columns."},
    {fps::ui::WidgetType::Throbber, "Common", "Throbber", "An animated ring of dots."},
    {fps::ui::WidgetType::EditableText, "Common", "Editable Text",
     "A single line the player types into; fires OnTextChanged and OnTextCommitted."},
    {fps::ui::WidgetType::EditableTextBox, "Common", "Editable Text Box",
     "An Editable Text on a background with padding."},
    {fps::ui::WidgetType::Text, "Common", "Text", "A line or paragraph of text."},
    {fps::ui::WidgetType::RichText, "Common", "Rich Text",
     "Text with inline <b>, <i> and <color=#hex> tags."},
    {fps::ui::WidgetType::Image, "Common", "Image", "A texture with a tint."},
    {fps::ui::WidgetType::Button, "Common", "Button", "Clickable; holds one child (usually Text)."},
    {fps::ui::WidgetType::CheckBox, "Common", "Check Box", "Toggle with a label."},
    {fps::ui::WidgetType::ComboBox, "Common", "Combo Box", "Drop-down list of options."},
    {fps::ui::WidgetType::Slider, "Common", "Slider", "Drag to pick a value."},
    {fps::ui::WidgetType::ProgressBar, "Common", "Progress Bar", "Shows a 0..1 fraction."}};

// Default footprint of a widget dropped on a Canvas Panel (X, Y offsets are set by the drop).
inline fps::ui::Float2 defaultCanvasSize(fps::ui::WidgetType type) {
    switch (type) {
    case fps::ui::WidgetType::CanvasPanel:
    case fps::ui::WidgetType::Overlay:
    case fps::ui::WidgetType::VerticalBox:
    case fps::ui::WidgetType::HorizontalBox:
        return {300, 200};
    case fps::ui::WidgetType::Border:
    case fps::ui::WidgetType::SizeBox:
        return {240, 120};
    case fps::ui::WidgetType::Text:
        return {200, 32};
    case fps::ui::WidgetType::RichText:
        return {220, 36};
    case fps::ui::WidgetType::Button:
        return {200, 48};
    case fps::ui::WidgetType::CheckBox:
        return {200, 30};
    case fps::ui::WidgetType::ComboBox:
        return {220, 40};
    case fps::ui::WidgetType::Slider:
        return {240, 28};
    case fps::ui::WidgetType::ProgressBar:
        return {240, 16};
    case fps::ui::WidgetType::Image:
        return {96, 96};
    case fps::ui::WidgetType::Spacer:
        return {32, 32};
    case fps::ui::WidgetType::ScrollBox:
    case fps::ui::WidgetType::ListView:
    case fps::ui::WidgetType::TileView:
        return {300, 200};
    case fps::ui::WidgetType::UniformGrid:
    case fps::ui::WidgetType::Grid:
        return {300, 200};
    case fps::ui::WidgetType::WrapBox:
    case fps::ui::WidgetType::WidgetSwitcher:
    case fps::ui::WidgetType::NamedSlot:
        return {300, 200};
    case fps::ui::WidgetType::UserWidget:
        return {300, 200};
    case fps::ui::WidgetType::Throbber:
        return {48, 48};
    case fps::ui::WidgetType::EditableText:
    case fps::ui::WidgetType::EditableTextBox:
        return {220, 36};
    }
    return {200, 40};
}

// ---- Canvas geometry -------------------------------------------------------------------------

using fps::ui::Rect;
using fps::ui::Vec2;

// Writes `rect` (absolute, in the same units as `parent`) back into a Canvas Panel child's
// offsets, keeping its anchors and alignment: point anchors store position + size, stretched
// anchors store margins.
inline void setCanvasRect(fps::ui::WidgetProps &widget, const Rect &parent, const Rect &rect) {
    const auto &a = widget.anchors;
    const float ax0 = parent.x + a[0] * parent.w, ax1 = parent.x + a[2] * parent.w;
    const float ay0 = parent.y + a[1] * parent.h, ay1 = parent.y + a[3] * parent.h;
    if (a[0] == a[2]) {
        widget.offsets[2] = rect.w;
        widget.offsets[0] = rect.x - ax0 + widget.alignment[0] * rect.w;
    } else {
        widget.offsets[0] = rect.x - ax0;
        widget.offsets[2] = ax1 - rect.right();
    }
    if (a[1] == a[3]) {
        widget.offsets[3] = rect.h;
        widget.offsets[1] = rect.y - ay0 + widget.alignment[1] * rect.h;
    } else {
        widget.offsets[1] = rect.y - ay0;
        widget.offsets[3] = ay1 - rect.bottom();
    }
}

enum class AnchorPreset : int {
    TopLeft = 0,
    TopCenter,
    TopRight,
    CenterLeft,
    Center,
    CenterRight,
    BottomLeft,
    BottomCenter,
    BottomRight,
    StretchTop,
    StretchMiddle,
    StretchBottom,
    StretchLeft,
    StretchCenter,
    StretchRight,
    StretchAll
};
inline constexpr int anchorPresetCount = 16;
inline constexpr const char *anchorPresetNames[anchorPresetCount] = {
    "Top Left",     "Top Center",     "Top Right",      "Center Left",
    "Center",       "Center Right",   "Bottom Left",    "Bottom Center",
    "Bottom Right", "Stretch Top",    "Stretch Middle", "Stretch Bottom",
    "Stretch Left", "Stretch Center", "Stretch Right",  "Fill Screen"};

struct AnchorValues {
    scene::Color anchors;
    scene::Float2 alignment;
};

inline AnchorValues anchorPresetValues(AnchorPreset preset) {
    const int index = static_cast<int>(preset);
    if (index < 9) {
        const float x = static_cast<float>(index % 3) * .5f;
        const float y = static_cast<float>(index / 3) * .5f;
        return {{x, y, x, y}, {x, y}};
    }
    switch (preset) {
    case AnchorPreset::StretchTop:
        return {{0, 0, 1, 0}, {0, 0}};
    case AnchorPreset::StretchMiddle:
        return {{0, .5f, 1, .5f}, {0, .5f}};
    case AnchorPreset::StretchBottom:
        return {{0, 1, 1, 1}, {0, 1}};
    case AnchorPreset::StretchLeft:
        return {{0, 0, 0, 1}, {0, 0}};
    case AnchorPreset::StretchCenter:
        return {{.5f, 0, .5f, 1}, {.5f, 0}};
    case AnchorPreset::StretchRight:
        return {{1, 0, 1, 1}, {1, 0}};
    default:
        return {{0, 0, 1, 1}, {0, 0}};
    }
}

// Applies an anchor preset keeping the widget where it is (`current` is its arranged rectangle).
inline void applyAnchorPreset(fps::ui::WidgetProps &widget, const Rect &parent, const Rect &current,
                              AnchorPreset preset) {
    const auto values = anchorPresetValues(preset);
    widget.anchors = values.anchors;
    widget.alignment = values.alignment;
    setCanvasRect(widget, parent, current);
}

enum class DragHandle : int {
    None = -1,
    Move = 0,
    North,
    South,
    East,
    West,
    NorthEast,
    NorthWest,
    SouthEast,
    SouthWest
};

// The rectangle after dragging `handle` by (dx, dy) from `start`, never smaller than `minSize`.
inline Rect dragRect(const Rect &start, DragHandle handle, float dx, float dy, float minSize = 4) {
    Rect r = start;
    const auto west = [&] {
        const float right = start.right();
        r.x = std::min(start.x + dx, right - minSize);
        r.w = right - r.x;
    };
    const auto east = [&] { r.w = std::max(minSize, start.w + dx); };
    const auto north = [&] {
        const float bottom = start.bottom();
        r.y = std::min(start.y + dy, bottom - minSize);
        r.h = bottom - r.y;
    };
    const auto south = [&] { r.h = std::max(minSize, start.h + dy); };
    switch (handle) {
    case DragHandle::Move:
        r.x += dx;
        r.y += dy;
        break;
    case DragHandle::North:
        north();
        break;
    case DragHandle::South:
        south();
        break;
    case DragHandle::East:
        east();
        break;
    case DragHandle::West:
        west();
        break;
    case DragHandle::NorthEast:
        north();
        east();
        break;
    case DragHandle::NorthWest:
        north();
        west();
        break;
    case DragHandle::SouthEast:
        south();
        east();
        break;
    case DragHandle::SouthWest:
        south();
        west();
        break;
    case DragHandle::None:
        break;
    }
    return r;
}

// Positions of the eight resize handles of `rect` plus which handle each is.
struct HandlePoint {
    DragHandle handle;
    float x;
    float y;
};
inline std::array<HandlePoint, 8> handlePoints(const Rect &rect) {
    const float cx = rect.x + rect.w * .5f, cy = rect.y + rect.h * .5f;
    return {{{DragHandle::NorthWest, rect.x, rect.y},
             {DragHandle::North, cx, rect.y},
             {DragHandle::NorthEast, rect.right(), rect.y},
             {DragHandle::East, rect.right(), cy},
             {DragHandle::SouthEast, rect.right(), rect.bottom()},
             {DragHandle::South, cx, rect.bottom()},
             {DragHandle::SouthWest, rect.x, rect.bottom()},
             {DragHandle::West, rect.x, cy}}};
}

// ---- Copy and paste (ADR 0063, part 13) ------------------------------------------------------
// The clipboard holds a `.fpsui` fragment: the copied widgets under one wrapper, so it is text
// the editor can put on the system clipboard and read back, even in another window.

inline constexpr const char *clipboardMarker = "FpsWidgetClipboard";

// The selected widgets as a fragment; empty when nothing copyable is selected (the root is not).
inline std::string copyWidgetsText(const fps::ui::UiAsset &asset,
                                   const std::vector<std::string> &names) {
    fps::ui::UiAsset fragment;
    fragment.root = fps::ui::makeWidget(fps::ui::WidgetType::VerticalBox, clipboardMarker);
    for (const auto &name : names) {
        const auto *widget = fps::ui::findWidget(asset.root, name);
        if (!widget || widget == &asset.root)
            continue;
        fragment.root.children.push_back(*widget);
    }
    if (fragment.root.children.empty())
        return {};
    return fps::ui::serializeUi(fragment);
}

// Inserts the fragment's widgets into `parent` (after `index`), renaming every widget that clashes
// with the asset. Canvas children are nudged so a paste is visible. Returns the new names, or
// nothing when the text is not a fragment or the parent cannot take the widgets.
inline std::vector<std::string> pasteWidgetsText(fps::ui::UiAsset &asset, std::string_view parent,
                                                 std::string_view text, std::size_t index) {
    fps::ui::UiAsset fragment;
    try {
        fragment = fps::ui::parseUi(std::string(text));
    } catch (const std::exception &) {
        return {};
    }
    if (fragment.root.name != clipboardMarker || fragment.root.children.empty())
        return {};
    const auto *target = fps::ui::findWidget(asset.root, parent);
    if (!target || target->children.size() + fragment.root.children.size() >
                       fps::ui::maxChildren(target->type))
        return {};
    std::set<std::string> used;
    fps::ui::forEachWidget(asset.root, [&](const fps::ui::Widget &w) { used.insert(w.name); });
    // Names are unique across the whole pasted subtree, depth first.
    const auto fresh = [&](const std::string &base) {
        std::string candidate = base;
        for (int n = 1; used.contains(candidate); ++n)
            candidate = base + "_" + std::to_string(n);
        used.insert(candidate);
        return candidate;
    };
    const bool canvas = target->type == fps::ui::WidgetType::CanvasPanel;
    std::vector<std::string> created;
    for (auto &widget : fragment.root.children) {
        if (canvas) {
            widget.offsets[0] += 16;
            widget.offsets[1] += 16;
        }
        fps::ui::forEachWidget(widget, [&](fps::ui::Widget &w) { w.name = fresh(w.name); });
        created.push_back(widget.name);
        if (!fps::ui::addChild(asset.root, parent, widget, index))
            return {};
        ++index;
    }
    return created;
}

// Alignment guides (ADR 0063, part 15): a dragged rectangle's left, centre and right (top,
// middle and bottom) snap to the matching lines of its siblings within `threshold` layout units.
struct AlignGuide {
    bool vertical = true; // a vertical line at `position` (x), else a horizontal one (y)
    float position = 0;
    float from = 0; // the span of the line, along the other axis
    float to = 0;
};
struct AlignResult {
    float dx = 0;
    float dy = 0;
    std::vector<AlignGuide> guides;
};
inline AlignResult alignDragged(const Rect &moving, const std::vector<Rect> &siblings,
                                float threshold) {
    // The nearest sibling line on one axis: its shift, or 0 when none is in reach.
    const auto nearest = [&](bool vertical, const Rect &rect) {
        const float start = vertical ? rect.x : rect.y;
        const float size = vertical ? rect.w : rect.h;
        const float lines[3]{start, start + size / 2, start + size};
        float best = 0;
        float bestDistance = threshold + 1;
        for (const auto &sibling : siblings) {
            const float siblingStart = vertical ? sibling.x : sibling.y;
            const float siblingSize = vertical ? sibling.w : sibling.h;
            const float targets[3]{siblingStart, siblingStart + siblingSize / 2,
                                   siblingStart + siblingSize};
            for (const float line : lines)
                for (const float target : targets) {
                    const float distance = std::abs(target - line);
                    if (distance <= threshold && distance < bestDistance) {
                        bestDistance = distance;
                        best = target - line;
                    }
                }
        }
        return best;
    };
    AlignResult result;
    result.dx = nearest(true, moving);
    result.dy = nearest(false, moving);
    const Rect placed{moving.x + result.dx, moving.y + result.dy, moving.w, moving.h};
    // Guides: every sibling line the placed rectangle now shares, spanning both rectangles.
    const auto addGuides = [&](bool vertical) {
        const float start = vertical ? placed.x : placed.y;
        const float size = vertical ? placed.w : placed.h;
        const float lines[3]{start, start + size / 2, start + size};
        for (const auto &sibling : siblings) {
            const float siblingStart = vertical ? sibling.x : sibling.y;
            const float siblingSize = vertical ? sibling.w : sibling.h;
            const float targets[3]{siblingStart, siblingStart + siblingSize / 2,
                                   siblingStart + siblingSize};
            for (const float line : lines)
                for (const float target : targets) {
                    if (std::abs(target - line) > 0.5f)
                        continue;
                    AlignGuide guide;
                    guide.vertical = vertical;
                    guide.position = target;
                    const float otherStart = vertical ? placed.y : placed.x;
                    const float otherSize = vertical ? placed.h : placed.w;
                    const float siblingOther = vertical ? sibling.y : sibling.x;
                    const float siblingOtherSize = vertical ? sibling.h : sibling.w;
                    guide.from = std::min(otherStart, siblingOther);
                    guide.to = std::max(otherStart + otherSize, siblingOther + siblingOtherSize);
                    result.guides.push_back(guide);
                }
        }
    };
    addGuides(true);
    addGuides(false);
    return result;
}

inline float snapTo(float value, float step) {
    return step > 0 ? std::round(value / step) * step : value;
}

// ---- Multi-edit ----------------------------------------------------------------------------

// Lines of `key value` for every field of `widget` (all visited fields, defaults included).
inline std::vector<std::string> fieldLines(fps::ui::WidgetProps widget) {
    std::ostringstream out;
    scene::schema::Writer writer{out, {}};
    widget.visit(writer);
    std::vector<std::string> lines;
    std::istringstream in(out.str());
    std::string line;
    while (std::getline(in, line))
        lines.push_back(line);
    return lines;
}

// Copies every single-valued field that differs between `before` and `after` onto `target`
// (Details multi-edit). Identity, repeated lists and fields the target's type lacks are left
// alone. Returns how many fields were applied.
inline int propagateFields(const fps::ui::WidgetProps &before, const fps::ui::WidgetProps &after,
                           fps::ui::WidgetProps &target) {
    if (before.type != after.type)
        return 0;
    const auto previous = fieldLines(before);
    const auto current = fieldLines(after);
    const std::set<std::string> unchanged(previous.begin(), previous.end());
    int applied = 0;
    for (const auto &line : current) {
        if (unchanged.contains(line))
            continue;
        std::istringstream row(line);
        std::string key;
        row >> key;
        if (key == "name" || key == "option" || key == "bind")
            continue;
        std::vector<std::string> seen;
        try {
            auto copy = target;
            if (scene::schema::readRecord(copy, key, row, seen)) {
                target = copy;
                ++applied;
            }
        } catch (const std::exception &) {
            // A value that does not parse for this widget type is skipped.
        }
    }
    return applied;
}

// ---- Document --------------------------------------------------------------------------------

class WidgetDocument {
  public:
    bool open = true;
    std::string id; // project-relative path (generic)
    std::filesystem::path relative;
    std::filesystem::path absolute;
    fps::ui::UiAsset asset;
    fps::ui::UiAsset saved;
    script::Graph graph;
    std::string savedGraph; // serialized graph as last loaded or saved
    std::string graphError;
    // Selected widget names; the last entry is the primary (shown in Details).
    std::vector<std::string> selection;
    int resolution = 0;
    float zoom = 0; // 0 = fit to the pane
    // View offset of the canvas in pixels (middle-drag pans; not part of the document, no undo).
    float panX = 0, panY = 0;
    bool showGraphTab = false;
    // Pending Details edit (committed to undo when the field is released).
    std::optional<WidgetSnapshot> pending;

    static WidgetDocument load(const std::filesystem::path &projectAssets,
                               const std::filesystem::path &relativePath) {
        WidgetDocument document;
        document.relative = relativePath;
        document.id = relativePath.generic_string();
        document.absolute = projectAssets / relativePath;
        document.asset = fps::ui::parseUi(scene::readTextAsset(document.absolute));
        document.saved = document.asset;
        document.loadGraph(projectAssets);
        document.select(document.asset.root.name);
        return document;
    }

    void loadGraph(const std::filesystem::path &projectAssets) {
        graph = {};
        graphError.clear();
        savedGraph.clear();
        if (asset.graph.empty())
            return;
        const auto path = projectAssets / asset.graph;
        if (!std::filesystem::is_regular_file(path)) {
            graphError = "graph file not found: " + asset.graph;
            return;
        }
        try {
            graph = script::deserialize(scene::readTextAsset(path));
            savedGraph = script::serialize(graph);
        } catch (const std::exception &error) {
            graphError = error.what();
        }
    }

    std::string graphText() const {
        return asset.graph.empty() ? std::string{} : script::serialize(graph);
    }

    bool dirty() const {
        return !(asset == saved) || (!asset.graph.empty() && graphText() != savedGraph);
    }

    WidgetSnapshot snapshot() const {
        return {id, asset, graphText()};
    }

    // Swaps the live state with `snapshot` (used by undo/redo).
    void exchange(WidgetSnapshot &snapshotValue) {
        WidgetSnapshot live = snapshot();
        asset = std::move(snapshotValue.asset);
        graph = {};
        if (!snapshotValue.graph.empty()) {
            try {
                graph = script::deserialize(snapshotValue.graph);
            } catch (const std::exception &error) {
                graphError = error.what();
            }
        }
        snapshotValue = std::move(live);
        pruneSelection();
    }

    // ---- Selection ----
    bool selected(std::string_view name) const {
        return std::find(selection.begin(), selection.end(), name) != selection.end();
    }
    const std::string *primary() const {
        return selection.empty() ? nullptr : &selection.back();
    }
    void select(std::string_view name, bool additive = false, bool toggle = false) {
        if (!fps::ui::findWidget(asset.root, name))
            return;
        const auto found = std::find(selection.begin(), selection.end(), name);
        if (!additive) {
            selection.assign(1, std::string(name));
            return;
        }
        if (found != selection.end()) {
            if (toggle)
                selection.erase(found);
            else {
                selection.erase(found);
                selection.emplace_back(name);
            }
        } else
            selection.emplace_back(name);
    }
    void clearSelection() {
        selection.clear();
    }
    void pruneSelection() {
        std::erase_if(selection, [&](const std::string &name) {
            return !fps::ui::findWidget(asset.root, name);
        });
        if (selection.empty())
            selection.push_back(asset.root.name);
    }

    // ---- Editing ----
    // Adds a palette widget under `parent` (at `index`, default last). On a Canvas Panel the
    // widget lands at `canvasPosition` with its default footprint. Selects the new widget.
    bool addPaletteWidget(fps::ui::WidgetType type, std::string_view parent,
                          std::size_t index = SIZE_MAX,
                          std::optional<Vec2> canvasPosition = std::nullopt) {
        auto *target = fps::ui::findWidget(asset.root, parent);
        if (!target || fps::ui::maxChildren(target->type) == 0)
            return false;
        auto widget = fps::ui::makePaletteWidget(
            type, fps::ui::uniqueName(asset.root, fps::ui::widgetTypeName(type)));
        if (target->type == fps::ui::WidgetType::CanvasPanel) {
            const auto size = defaultCanvasSize(type);
            const auto at = canvasPosition.value_or(Vec2{16, 16});
            widget.anchors = {0, 0, 0, 0};
            widget.alignment = {0, 0};
            widget.offsets = {at.x, at.y, size[0], size[1]};
        }
        const auto name = widget.name;
        if (!fps::ui::addChild(asset.root, parent, std::move(widget), index))
            return false;
        select(name);
        return true;
    }

    // Names whose removal is allowed (everything but the root).
    bool deleteSelection() {
        bool any = false;
        const auto names = selection;
        for (const auto &name : names)
            any |= fps::ui::removeWidget(asset.root, name);
        pruneSelection();
        return any;
    }

    // Pastes a fragment from the clipboard next to the primary selection (inside it when it is a
    // panel). Returns true when something was added.
    bool pasteClipboard(std::string_view text) {
        const auto *primaryName = primary();
        std::string parentName = asset.root.name;
        std::size_t index = SIZE_MAX;
        if (primaryName) {
            const auto *target = fps::ui::findWidget(asset.root, *primaryName);
            const auto *parent = fps::ui::findParent(asset.root, *primaryName);
            if (target && fps::ui::isPanel(target->type)) {
                parentName = target->name;
            } else if (target && parent) {
                parentName = parent->name;
                index = static_cast<std::size_t>(std::find_if(parent->children.begin(),
                                                              parent->children.end(),
                                                              [&](const fps::ui::Widget &w) {
                                                                  return w.name == *primaryName;
                                                              }) -
                                                 parent->children.begin()) +
                        1;
            }
        }
        const auto created = pasteWidgetsText(asset, parentName, text, index);
        if (created.empty())
            return false;
        selection = created;
        return true;
    }

    bool duplicateSelection() {
        if (selection.empty())
            return false;
        std::vector<std::string> created;
        for (const auto &name : selection) {
            const auto *source = fps::ui::findWidget(asset.root, name);
            const auto *parent = fps::ui::findParent(asset.root, name);
            if (!source || !parent)
                continue;
            const auto index = static_cast<std::size_t>(
                std::find_if(parent->children.begin(), parent->children.end(),
                             [&](const fps::ui::Widget &w) { return w.name == name; }) -
                parent->children.begin());
            auto copy = *source;
            copy.name = fps::ui::uniqueName(asset.root, name);
            if (parent->type == fps::ui::WidgetType::CanvasPanel) {
                copy.offsets[0] += 16;
                copy.offsets[1] += 16;
            }
            const auto copyName = copy.name;
            if (fps::ui::addChild(asset.root, parent->name, std::move(copy), index + 1))
                created.push_back(copyName);
        }
        if (created.empty())
            return false;
        selection = created;
        return true;
    }

    bool wrapSelection(fps::ui::WidgetType type) {
        if (selection.size() != 1)
            return false;
        const auto name = selection.front();
        if (!fps::ui::wrapWidget(asset.root, name, type))
            return false;
        const auto *parent = fps::ui::findParent(asset.root, name);
        if (parent)
            select(parent->name);
        return true;
    }

    // Reparent/reorder. `index` counts among the new parent's children.
    bool moveWidgetTo(std::string_view name, std::string_view newParent,
                      std::size_t index = SIZE_MAX) {
        return fps::ui::moveWidget(asset.root, name, newParent, index);
    }

    bool rename(std::string_view from, std::string_view to) {
        if (!fps::ui::renameWidget(asset.root, from, to))
            return false;
        for (auto &name : selection)
            if (name == from)
                name = std::string(to);
        // Graph events are named after the widget: keep the handlers attached.
        const std::string oldPrefix = std::string(from) + ".";
        for (auto &node : graph.nodes)
            if (node.op == script::Op::Event && node.name.rfind(oldPrefix, 0) == 0)
                node.name = std::string(to) + "." + node.name.substr(oldPrefix.size());
        return true;
    }

    // ---- Graph ----
    // Event names a widget of `type` raises (the graph handles `<Widget>.<Event>`).
    static std::vector<std::string> eventsFor(fps::ui::WidgetType type) {
        switch (type) {
        case fps::ui::WidgetType::Button:
            return {"OnClicked", "OnHovered", "OnUnhovered"};
        case fps::ui::WidgetType::Slider:
            return {"OnValueChanged", "OnHovered", "OnUnhovered"};
        case fps::ui::WidgetType::CheckBox:
            return {"OnCheckStateChanged", "OnHovered", "OnUnhovered"};
        case fps::ui::WidgetType::ComboBox:
            return {"OnSelectionChanged", "OnHovered", "OnUnhovered"};
        case fps::ui::WidgetType::ListView:
        case fps::ui::WidgetType::TileView:
            return {"OnSelectionChanged"};
        default:
            return {};
        }
    }
    // Every handler event the graph could use: lifecycle events plus the widgets' events.
    std::vector<std::string> availableEvents() const {
        std::vector<std::string> events{"Construct", "Destruct", "Tick", "Back",
                                        "AnimationFinished"};
        fps::ui::forEachWidget(asset.root, [&](const fps::ui::Widget &widget) {
            for (const auto &event : eventsFor(widget.type))
                events.push_back(widget.name + "." + event);
        });
        return events;
    }
    // Adds an Event node named `event` (a handler to attach calls to) unless one exists.
    std::uint64_t addHandler(const std::string &event) {
        for (const auto &node : graph.nodes)
            if (node.op == script::Op::Event && node.name == event)
                return node.id;
        const auto nodeId = nextNodeId();
        script::Node node;
        node.id = nodeId;
        node.op = script::Op::Event;
        node.name = event;
        node.pins = {{"then", script::Type::Execution, true, false}};
        graph.nodes.push_back(std::move(node));
        return nodeId;
    }
    // The node that runs after `nodeId` on its exec path. A ForEach continues through Completed;
    // every other node through "then". Empty when the path ends.
    std::optional<std::uint64_t> successorOf(std::uint64_t nodeId) const {
        const auto *found = node(nodeId);
        const std::string pin =
            found && found->op == script::Op::ForEach ? std::string("Completed") : "then";
        for (const auto &link : graph.links)
            if (link.fromNode == nodeId && link.fromPin == pin)
                return link.toNode;
        return std::nullopt;
    }
    // Appends `node` to the exec branch that leaves `from` through `fromPin` (ADR 0066, part 2):
    // after the last node of that branch, or as its first node when the branch is empty.
    std::uint64_t appendAfter(std::uint64_t from, const std::string &fromPin, script::Node added) {
        std::optional<std::uint64_t> first;
        for (const auto &link : graph.links)
            if (link.fromNode == from && link.fromPin == fromPin) {
                first = link.toNode;
                break;
            }
        std::uint64_t tail = first.value_or(0);
        if (first)
            for (auto next = successorOf(tail); next; next = successorOf(tail))
                tail = *next;
        const auto nodeId = nextNodeId();
        added.id = nodeId;
        graph.nodes.push_back(std::move(added));
        if (first) {
            // A ForEach continues through Completed; other nodes through then.
            const auto *last = node(tail);
            const std::string tailPin =
                last && last->op == script::Op::ForEach ? std::string("Completed") : "then";
            graph.links.push_back({tail, tailPin, nodeId, "in"});
        } else
            graph.links.push_back({from, fromPin, nodeId, "in"});
        return nodeId;
    }
    // Appends a Call node after the last node of the handler's chain and links it.
    std::uint64_t appendCall(std::uint64_t handler, const std::string &native,
                             std::vector<script::Argument> arguments, std::string result = {}) {
        return appendCallAfter(handler, "then", native, std::move(arguments), std::move(result));
    }
    // Appends a Call node to the branch that leaves `from` through `fromPin`.
    std::uint64_t appendCallAfter(std::uint64_t from, const std::string &fromPin,
                                  const std::string &native,
                                  std::vector<script::Argument> arguments,
                                  std::string result = {}) {
        script::Node node;
        node.op = script::Op::Call;
        node.name = native;
        node.pins = {{"in", script::Type::Execution, false, false},
                     {"then", script::Type::Execution, true, false}};
        node.arguments = std::move(arguments);
        node.result = std::move(result);
        return appendAfter(from, fromPin, std::move(node));
    }
    // Appends a ForEach over `array` (ADR 0066). `element` and `index` name graph variables that
    // receive each item and its position; empty leaves them unset. Its Body and Completed pins
    // each start an exec branch.
    std::uint64_t appendForEach(std::uint64_t from, const std::string &fromPin,
                                script::Argument array, std::string element = {},
                                std::string index = {}) {
        script::Node node;
        node.op = script::Op::ForEach;
        node.name = std::move(index);
        node.result = std::move(element);
        node.arguments = {std::move(array)};
        node.pins = {{"in", script::Type::Execution, false, false},
                     {"Body", script::Type::Execution, true, false},
                     {"Completed", script::Type::Execution, true, false}};
        return appendAfter(from, fromPin, std::move(node));
    }
    // Removes a node and re-links its predecessor to its successor. A ForEach also removes the
    // nodes of its Body branch; the nodes after it (its Completed branch) move up into its place.
    void removeNode(std::uint64_t nodeId) {
        const auto *target = node(nodeId);
        if (target && target->op == script::Op::ForEach)
            removeBranch(nodeId, "Body");
        const auto successor = successorOf(nodeId);
        std::uint64_t before = 0;
        std::string beforePin = "then";
        for (const auto &link : graph.links)
            if (link.toNode == nodeId)
                before = link.fromNode, beforePin = link.fromPin;
        const std::uint64_t after = successor.value_or(0);
        std::erase_if(graph.links, [&](const script::Link &link) {
            return link.fromNode == nodeId || link.toNode == nodeId;
        });
        std::erase_if(graph.nodes, [&](const script::Node &node) { return node.id == nodeId; });
        if (before && after)
            graph.links.push_back({before, beforePin, after, "in"});
    }
    // Removes every node of the branch that leaves `from` through `fromPin`, in order.
    void removeBranch(std::uint64_t from, const std::string &fromPin) {
        for (const auto nodeId : chainFrom(from, fromPin))
            removeNode(nodeId);
    }
    // The nodes of the exec branch that leaves `from` through `fromPin`, in execution order.
    std::vector<std::uint64_t> chainFrom(std::uint64_t from, const std::string &fromPin) const {
        std::vector<std::uint64_t> chain;
        const auto head =
            std::find_if(graph.links.begin(), graph.links.end(), [&](const script::Link &link) {
                return link.fromNode == from && link.fromPin == fromPin;
            });
        if (head == graph.links.end())
            return chain;
        std::uint64_t current = head->toNode;
        chain.push_back(current);
        for (std::size_t guard = 0; guard < 256; ++guard) {
            const auto next = successorOf(current);
            if (!next)
                break;
            current = *next;
            chain.push_back(current);
        }
        return chain;
    }
    // The nodes of a handler's chain, in execution order.
    std::vector<std::uint64_t> chainOf(std::uint64_t handler) const {
        return chainFrom(handler, "then");
    }
    script::Node *node(std::uint64_t nodeId) {
        const auto found = std::find_if(graph.nodes.begin(), graph.nodes.end(),
                                        [&](const script::Node &n) { return n.id == nodeId; });
        return found == graph.nodes.end() ? nullptr : &*found;
    }
    const script::Node *node(std::uint64_t nodeId) const {
        const auto found = std::find_if(graph.nodes.begin(), graph.nodes.end(),
                                        [&](const script::Node &n) { return n.id == nodeId; });
        return found == graph.nodes.end() ? nullptr : &*found;
    }

    // ---- Saving ----
    // Validates, then writes the widget and (when present) its graph. Throws on failure.
    void save(const std::filesystem::path &projectAssets) {
        scene::saveTextAsset(absolute, fps::ui::serializeUi(asset));
        if (!asset.graph.empty() && graphError.empty()) {
            const auto path = projectAssets / asset.graph;
            std::filesystem::create_directories(path.parent_path());
            scene::saveTextAsset(path, graphText());
            savedGraph = graphText();
        }
        saved = asset;
    }

  private:
    std::uint64_t nextNodeId() const {
        std::uint64_t nodeId = 1;
        for (const auto &node : graph.nodes)
            nodeId = std::max(nodeId, node.id + 1);
        return nodeId;
    }
};

// Writes a new widget asset (a Canvas Panel root with a title text) named "NewWidget[N]" into
// `folder` (project-relative; empty = "ui") and returns its project-relative path. The widget
// graph is not created until the Graph tab asks for one.
inline std::filesystem::path createWidgetBlueprint(const std::filesystem::path &assetRoot,
                                                   std::filesystem::path folder) {
    if (folder.empty())
        folder = "ui";
    std::filesystem::path relative;
    for (int suffix = 1;; ++suffix) {
        relative = folder /
                   ("NewWidget" + (suffix > 1 ? std::to_string(suffix) : std::string()) + ".fpsui");
        if (!std::filesystem::exists(assetRoot / relative))
            break;
    }
    fps::ui::UiAsset asset;
    auto title = fps::ui::makePaletteWidget(fps::ui::WidgetType::Text, "Title");
    title.text = "Hello, UI";
    title.fontSize = 36;
    title.anchors = {.5f, .5f, .5f, .5f};
    title.alignment = {.5f, .5f};
    title.offsets = {0, 0, 400, 50};
    title.justification = fps::ui::Justify::Center;
    asset.root.children.push_back(std::move(title));
    std::filesystem::create_directories((assetRoot / relative).parent_path());
    scene::saveTextAsset(assetRoot / relative, fps::ui::serializeUi(asset));
    return relative.generic_string();
}

// A new graph file for a widget: `ui/<Widget>.fpsgraph` next to the asset, empty.
inline std::string newGraphPathFor(const std::filesystem::path &widgetRelative) {
    auto path = widgetRelative;
    path.replace_extension(".fpsgraph");
    return path.generic_string();
}

} // namespace fps::editor
