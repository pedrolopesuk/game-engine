#pragma once

// Widget layout (ADR 0055): a flat copy of a widget tree, a measure pass (desired size,
// children first) and an arrange pass (final rectangles, parent first), like Slate/UMG. All
// units are layout units; the runtime divides the real viewport by the DPI scale to get the
// layout viewport, so a 1080p design stays proportional at any resolution. Pure and testable:
// text and image sizes come from callbacks.

#include "engine/ui/ui-asset.hpp"
#include "engine/ui/ui-list.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fps::ui {

class UiFont;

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

// 2D affine transform in layout units: x' = a*x + c*y + e, y' = b*x + d*y + f.
struct RenderTransform {
    float a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
    bool isIdentity() const noexcept {
        return a == 1 && b == 0 && c == 0 && d == 1 && e == 0 && f == 0;
    }
    Vec2 apply(Vec2 point) const noexcept {
        return {a * point.x + c * point.y + e, b * point.x + d * point.y + f};
    }
    // this after `other`: applies `other` first.
    RenderTransform operator*(const RenderTransform &other) const noexcept {
        return {a * other.a + c * other.b,     b * other.a + d * other.b,
                a * other.c + c * other.d,     b * other.c + d * other.d,
                a * other.e + c * other.f + e, b * other.e + d * other.f + f};
    }
    // nullopt when the transform collapses an axis (zero determinant).
    std::optional<RenderTransform> inverse() const noexcept;
};

// The render transform of a widget with arranged `rect`: scale, shear, angle, then translation,
// all around the pivot inside `rect` (ADR 0063). The parent's transform is applied on top.
RenderTransform renderTransformFor(const WidgetProps &props, const Rect &rect) noexcept;

// DPI scale for a window of `width` x `height` pixels against the design resolution: the
// smaller of the two axis ratios (so nothing leaves the screen), clamped to 0.25..4.
float dpiScaleFor(float width, float height, Float2 designSize) noexcept;

// Size of Rich Text `markup` in layout units (ADR 0063): lines wrapped in the regular face, each
// run measured in its own face. Invalid markup measures as its raw text.
Vec2 measureRichTextBlock(UiFont &font, const std::string &markup, float fontSize, float wrapWidth,
                          float scale);

struct LayoutServices {
    // Size of `text` in layout units at `fontSize`, wrapped at `wrapWidth` when it is > 0.
    std::function<Vec2(std::string_view text, float fontSize, float wrapWidth)> measureText;
    // Rich Text markup: each run measured in its own face (bold/italic). Unset = plain measureText.
    std::function<Vec2(const std::string &markup, float fontSize, float wrapWidth)> measureRichText;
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
    // Scroll Box: `scrollOffset` is the input (set by the runtime) and the clamped result after
    // arrange; `scrollExtent` is the content length along the box's axis.
    float scrollOffset = 0;
    float scrollExtent = 0;
    // List View / Tile View (ADR 0063, part 14): the items the runtime generated. `children[k]`
    // shows item `listFirst + k` of `listCount`; the rest are virtualized away.
    std::size_t listCount = 0;
    std::size_t listFirst = 0;
    // Render transform composed with the ancestors' (absolute, layout units). Hit testing maps
    // the point through `worldInverse`; drawing applies `world`.
    RenderTransform world;
    RenderTransform worldInverse;
    bool worldInvertible = true;
};

struct LayoutTree {
    std::vector<LayoutNode> nodes; // nodes[0] is the root; children follow their parent
    int find(std::string_view name) const;
};

LayoutTree buildTree(const Widget &root);
// The virtualization metrics of a List View or Tile View (scroll axis, spacing, columns).
ListMetrics listMetricsOf(const WidgetProps &props);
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
