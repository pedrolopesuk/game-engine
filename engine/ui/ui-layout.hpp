#pragma once

// Widget layout (ADR 0055): a flat copy of a widget tree, a measure pass (desired size,
// children first) and an arrange pass (final rectangles, parent first), like Slate/UMG. All
// units are layout units; the runtime divides the real viewport by the DPI scale to get the
// layout viewport, so a 1080p design stays proportional at any resolution. Pure and testable:
// text and image sizes come from callbacks.

#include "engine/ui/ui-asset.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace fps::ui {

struct Vec2 {
    float x = 0;
    float y = 0;
    bool operator==(const Vec2 &) const = default;
};

struct Rect {
    float x = 0;
    float y = 0;
    float w = 0;
    float h = 0;
    bool contains(float px, float py) const noexcept {
        return px >= x && py >= y && px < x + w && py < y + h;
    }
    float right() const noexcept {
        return x + w;
    }
    float bottom() const noexcept {
        return y + h;
    }
    bool operator==(const Rect &) const = default;
};

// DPI scale for a window of `width` x `height` pixels against the design resolution: the
// smaller of the two axis ratios (so nothing leaves the screen), clamped to 0.25..4.
float dpiScaleFor(float width, float height, Float2 designSize) noexcept;

struct LayoutServices {
    // Size of `text` in layout units at `fontSize`, wrapped at `wrapWidth` when it is > 0.
    std::function<Vec2(std::string_view text, float fontSize, float wrapWidth)> measureText;
    // Natural size of a project image in layout units, {0, 0} when unknown.
    std::function<Vec2(const std::string &texture)> imageSize;
};

struct LayoutNode {
    WidgetProps props;
    int parent = -1;
    std::vector<int> children;
    // The text shown (bindings and {Variable} interpolation applied); measured instead of
    // props.text.
    std::string displayText;
    Vec2 desired;
    Rect rect;         // arranged rectangle in layout units, absolute within the viewport
    bool shown = true; // not Collapsed (itself or through an ancestor)
};

struct LayoutTree {
    std::vector<LayoutNode> nodes; // nodes[0] is the root; children follow their parent
    int find(std::string_view name) const;
};

LayoutTree buildTree(const Widget &root);
// Re-measures and arranges the whole tree into a `viewport` of layout units.
void computeLayout(LayoutTree &tree, Vec2 viewport, const LayoutServices &services);
// Draw order of `node`'s children: Canvas Panel children sort by Z-Order (stable), others keep
// authored order.
std::vector<int> drawOrder(const LayoutTree &tree, int node);

// Deepest widget at (x, y) that receives pointer input (not Collapsed/Hidden/HitTestInvisible
// and, for an interactive widget, enabled); -1 when none. `interactiveOnly` skips non-interactive
// widgets (the game keeps the mouse unless the pointer is over a button, slider, ...).
int hitTest(const LayoutTree &tree, float x, float y, bool interactiveOnly = false);

// Designer picking: the topmost widget whose rectangle contains (x, y), whatever its type or
// visibility (Collapsed widgets have no area). Used by the UI Designer's canvas, not by input.
int pickWidget(const LayoutTree &tree, float x, float y);

// Focus navigation between interactive, enabled, shown widgets. `direction`: 0 up, 1 down,
// 2 left, 3 right. Picks the nearest candidate whose centre lies in that half-plane, favouring
// alignment on the other axis; returns `from` unchanged when none qualifies. `from` -1 picks the
// first focusable widget in tree order.
int navigate(const LayoutTree &tree, int from, int direction);
std::vector<int> focusableNodes(const LayoutTree &tree);

} // namespace fps::ui
