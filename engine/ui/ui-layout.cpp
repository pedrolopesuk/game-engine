#include "engine/ui/ui-layout.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "engine/ui/ui-list.hpp"
#include "engine/ui/ui-rich-text.hpp"

namespace fps::ui {
namespace {

constexpr float checkBoxGap = 10;
constexpr float comboArrowSpace = 30;

bool hitTestable(WidgetType type) {
    return isInteractive(type) || type == WidgetType::Border || type == WidgetType::Image;
}

float checkBoxSize(const WidgetProps &props) {
    return std::max(16.0f, props.fontSize * 1.15f);
}

Vec2 padSize(const WidgetProps &slot) {
    return {slot.slotPadding[0] + slot.slotPadding[2], slot.slotPadding[1] + slot.slotPadding[3]};
}

// Grid track sizes (Grid panel): each column/row takes the largest single-cell child in it, and a
// spanning child that is still larger grows the last track it spans. Desired sizes must be known.
void gridTracks(const LayoutTree &tree, const LayoutNode &grid, std::vector<float> &columns,
                std::vector<float> &rows) {
    int cols = 1, rowCount = 1;
    for (const int child : grid.children) {
        const auto &c = tree.nodes[static_cast<std::size_t>(child)];
        if (!c.shown)
            continue;
        cols = std::max(cols, c.props.gridColumn + std::max(1, c.props.gridColumnSpan));
        rowCount = std::max(rowCount, c.props.gridRow + std::max(1, c.props.gridRowSpan));
    }
    columns.assign(static_cast<std::size_t>(cols), 0.0f);
    rows.assign(static_cast<std::size_t>(rowCount), 0.0f);
    for (const int child : grid.children) {
        const auto &c = tree.nodes[static_cast<std::size_t>(child)];
        if (!c.shown)
            continue;
        // A child sizes the column only when it is one column wide, and the row likewise.
        if (c.props.gridColumnSpan == 1) {
            auto &column = columns[static_cast<std::size_t>(c.props.gridColumn)];
            column = std::max(column, c.desired.x);
        }
        if (c.props.gridRowSpan == 1) {
            auto &row = rows[static_cast<std::size_t>(c.props.gridRow)];
            row = std::max(row, c.desired.y);
        }
    }
    for (const int child : grid.children) {
        const auto &c = tree.nodes[static_cast<std::size_t>(child)];
        if (!c.shown)
            continue;
        const auto grow = [](std::vector<float> &tracks, int first, int span, float wanted) {
            float sum = 0;
            for (int i = first; i < first + span; ++i)
                sum += tracks[static_cast<std::size_t>(i)];
            if (wanted > sum)
                tracks[static_cast<std::size_t>(first + span - 1)] += wanted - sum;
        };
        if (c.props.gridColumnSpan > 1)
            grow(columns, c.props.gridColumn, c.props.gridColumnSpan, c.desired.x);
        if (c.props.gridRowSpan > 1)
            grow(rows, c.props.gridRow, c.props.gridRowSpan, c.desired.y);
    }
}

// Uniform Grid: the number of rows the shown children need.
int uniformRowCount(const LayoutTree &tree, const LayoutNode &grid) {
    int rowCount = 1;
    for (const int child : grid.children) {
        const auto &c = tree.nodes[static_cast<std::size_t>(child)];
        if (c.shown)
            rowCount = std::max(rowCount, c.props.gridRow + 1);
    }
    return rowCount;
}

struct Measurer {
    LayoutTree &tree;
    const LayoutServices &services;

    Vec2 text(const LayoutNode &node, float wrapWidth) const {
        if (!services.measureText || node.displayText.empty())
            return {0, services.measureText ? services.measureText(" ", node.props.fontSize, 0).y
                                            : node.props.fontSize};
        if (node.props.type == WidgetType::RichText && services.measureRichText)
            return services.measureRichText(node.displayText, node.props.fontSize, wrapWidth);
        return services.measureText(node.displayText, node.props.fontSize, wrapWidth);
    }

    // Size a child asks for including its slot padding; Collapsed children ask for nothing.
    Vec2 childSize(int index) const {
        const auto &child = tree.nodes[static_cast<std::size_t>(index)];
        if (!child.shown)
            return {0, 0};
        const auto pad = padSize(child.props);
        return {child.desired.x + pad.x, child.desired.y + pad.y};
    }

    void measure(int index, bool parentShown) {
        auto &node = tree.nodes[static_cast<std::size_t>(index)];
        node.shown = parentShown && node.props.visibility != Visibility::Collapsed;
        // A Widget Switcher shows only its active child; the others are measured as hidden.
        for (std::size_t i = 0; i < node.children.size(); ++i) {
            const bool active = node.props.type != WidgetType::WidgetSwitcher ||
                                static_cast<int>(i) == std::max(0, node.props.selectedIndex);
            measure(node.children[i], node.shown && active);
        }
        if (!node.shown) {
            node.desired = {0, 0};
            return;
        }
        const auto &p = node.props;
        Vec2 size;
        switch (p.type) {
        case WidgetType::VerticalBox:
            for (const int child : node.children) {
                const auto s = childSize(child);
                size.x = std::max(size.x, s.x);
                size.y += s.y;
            }
            break;
        case WidgetType::HorizontalBox:
            for (const int child : node.children) {
                const auto s = childSize(child);
                size.x += s.x;
                size.y = std::max(size.y, s.y);
            }
            break;
        case WidgetType::UniformGrid: {
            // Every cell is as large as the largest child.
            Vec2 cell;
            for (const int child : node.children)
                if (tree.nodes[static_cast<std::size_t>(child)].shown) {
                    const auto s = childSize(child);
                    cell.x = std::max(cell.x, s.x);
                    cell.y = std::max(cell.y, s.y);
                }
            size = {cell.x * static_cast<float>(std::max(1, p.gridColumns)),
                    cell.y * static_cast<float>(uniformRowCount(tree, node))};
            break;
        }
        case WidgetType::Grid: {
            std::vector<float> columns, rows;
            gridTracks(tree, node, columns, rows);
            for (const float w : columns)
                size.x += w;
            for (const float h : rows)
                size.y += h;
            break;
        }
        case WidgetType::WidgetSwitcher:
            // Sized by the active child (the others are not shown).
            for (const int child : node.children) {
                if (!tree.nodes[static_cast<std::size_t>(child)].shown)
                    continue;
                const auto s = childSize(child);
                size.x = std::max(size.x, s.x);
                size.y = std::max(size.y, s.y);
            }
            break;
        case WidgetType::WrapBox: {
            // One row at its content width; arrange wraps it when the box is narrower.
            float count = 0;
            for (const int child : node.children) {
                if (!tree.nodes[static_cast<std::size_t>(child)].shown)
                    continue;
                const auto s = childSize(child);
                size.x += s.x;
                size.y = std::max(size.y, s.y);
                count += 1;
            }
            size.x += p.horizontalSpacing * std::max(0.0f, count - 1);
            break;
        }
        case WidgetType::ScrollBox:
            // Content size: the scroll axis adds up, the other takes the largest child.
            for (const int child : node.children) {
                const auto s = childSize(child);
                if (p.scrollVertical) {
                    size.x = std::max(size.x, s.x);
                    size.y += s.y;
                } else {
                    size.x += s.x;
                    size.y = std::max(size.y, s.y);
                }
            }
            break;
        case WidgetType::Overlay:
            for (const int child : node.children) {
                const auto s = childSize(child);
                size.x = std::max(size.x, s.x);
                size.y = std::max(size.y, s.y);
            }
            break;
        case WidgetType::CanvasPanel:
            for (const int child : node.children) {
                const auto &c = tree.nodes[static_cast<std::size_t>(child)];
                if (!c.shown)
                    continue;
                const auto &a = c.props.anchors;
                const auto &o = c.props.offsets;
                const float w = c.props.autoSize ? c.desired.x : o[2];
                const float h = c.props.autoSize ? c.desired.y : o[3];
                if (a[0] == a[2])
                    size.x = std::max(size.x, std::max(0.0f, o[0]) + w);
                if (a[1] == a[3])
                    size.y = std::max(size.y, std::max(0.0f, o[1]) + h);
            }
            break;
        case WidgetType::Border:
        case WidgetType::NamedSlot:
        case WidgetType::Button: {
            size = {p.padding[0] + p.padding[2], p.padding[1] + p.padding[3]};
            for (const int child : node.children) {
                const auto s = childSize(child);
                size.x += s.x;
                size.y += s.y;
            }
            break;
        }
        case WidgetType::SizeBox: {
            for (const int child : node.children)
                size = childSize(child);
            if (p.widthHeightOverride[0] > 0)
                size.x = p.widthHeightOverride[0];
            if (p.widthHeightOverride[1] > 0)
                size.y = p.widthHeightOverride[1];
            if (p.minSize[0] > 0)
                size.x = std::max(size.x, p.minSize[0]);
            if (p.minSize[1] > 0)
                size.y = std::max(size.y, p.minSize[1]);
            if (p.maxSize[0] > 0)
                size.x = std::min(size.x, p.maxSize[0]);
            if (p.maxSize[1] > 0)
                size.y = std::min(size.y, p.maxSize[1]);
            break;
        }
        case WidgetType::Spacer:
            size = {p.desiredSize[0], p.desiredSize[1]};
            break;
        case WidgetType::Text:
        case WidgetType::RichText:
            size = text(node, p.wrap ? p.wrapWidth : 0);
            break;
        case WidgetType::Image: {
            size = {p.desiredSize[0], p.desiredSize[1]};
            if ((size.x <= 0 || size.y <= 0) && services.imageSize) {
                const auto natural = services.imageSize(p.texture);
                if (size.x <= 0 && size.y <= 0)
                    size = natural;
                else if (size.x <= 0)
                    size.x = natural.y > 0 ? natural.x * size.y / natural.y : natural.x;
                else
                    size.y = natural.x > 0 ? natural.y * size.x / natural.x : natural.y;
            }
            break;
        }
        case WidgetType::Slider:
        case WidgetType::EditableText:
        case WidgetType::EditableTextBox:
        case WidgetType::ProgressBar:
            size = {p.desiredSize[0], p.desiredSize[1]};
            break;
        case WidgetType::CheckBox: {
            const float box = checkBoxSize(p);
            const auto label = text(node, 0);
            size = {box + (node.displayText.empty() ? 0 : checkBoxGap + label.x),
                    std::max(box, label.y)};
            break;
        }
        case WidgetType::ComboBox: {
            float widest = 0;
            if (services.measureText)
                for (const auto &option : p.options)
                    widest = std::max(widest, services.measureText(option, p.fontSize, 0).x);
            const float lineHeight =
                services.measureText ? services.measureText("Ag", p.fontSize, 0).y : p.fontSize;
            size = {std::max(p.desiredSize[0], widest + 28 + comboArrowSpace),
                    std::max(p.desiredSize[1], lineHeight + 14)};
            break;
        }
        }
        node.desired = size;
    }

    Rect inside(const Rect &available, const LayoutNode &child) const {
        const auto &slot = child.props;
        const Rect inner{available.x + slot.slotPadding[0], available.y + slot.slotPadding[1],
                         std::max(0.0f, available.w - slot.slotPadding[0] - slot.slotPadding[2]),
                         std::max(0.0f, available.h - slot.slotPadding[1] - slot.slotPadding[3])};
        Rect result = inner;
        if (slot.hAlign != HAlign::Fill) {
            result.w = std::min(child.desired.x, inner.w);
            if (slot.hAlign == HAlign::Center)
                result.x = inner.x + (inner.w - result.w) * .5f;
            else if (slot.hAlign == HAlign::Right)
                result.x = inner.right() - result.w;
        }
        if (slot.vAlign != VAlign::Fill) {
            result.h = std::min(child.desired.y, inner.h);
            if (slot.vAlign == VAlign::Center)
                result.y = inner.y + (inner.h - result.h) * .5f;
            else if (slot.vAlign == VAlign::Bottom)
                result.y = inner.bottom() - result.h;
        }
        return result;
    }

    // Wrapped text grows taller than its one-line desired size when its width is limited.
    float verticalAsk(int index, float availableWidth) const {
        const auto &child = tree.nodes[static_cast<std::size_t>(index)];
        if (!child.shown)
            return 0;
        float height = child.desired.y;
        if ((child.props.type == WidgetType::Text || child.props.type == WidgetType::RichText) &&
            child.props.wrap && child.props.wrapWidth <= 0 && availableWidth > 0) {
            const auto pad = padSize(child.props);
            height = text(child, std::max(1.0f, availableWidth - pad.x)).y;
        }
        return height + padSize(child.props).y;
    }

    void arrange(int index, const Rect &rect) {
        auto &node = tree.nodes[static_cast<std::size_t>(index)];
        node.rect = rect;
        const RenderTransform parentWorld =
            node.parent >= 0 ? tree.nodes[static_cast<std::size_t>(node.parent)].world
                             : RenderTransform{};
        node.world = parentWorld * renderTransformFor(node.props, rect);
        const auto inverse = node.world.inverse();
        node.worldInvertible = inverse.has_value();
        node.worldInverse = inverse.value_or(RenderTransform{});
        if (!node.shown)
            return;
        const auto &p = node.props;
        switch (p.type) {
        case WidgetType::VerticalBox: {
            float autoTotal = 0, weights = 0;
            for (const int child : node.children) {
                const auto &c = tree.nodes[static_cast<std::size_t>(child)];
                if (!c.shown)
                    continue;
                if (c.props.fill)
                    weights += c.props.fillWeight;
                else
                    autoTotal += verticalAsk(child, rect.w);
            }
            const float remaining = std::max(0.0f, rect.h - autoTotal);
            float y = rect.y;
            for (const int child : node.children) {
                const auto &c = tree.nodes[static_cast<std::size_t>(child)];
                if (!c.shown) {
                    arrange(child, {rect.x, y, 0, 0});
                    continue;
                }
                const float height =
                    c.props.fill ? (weights > 0 ? remaining * c.props.fillWeight / weights : 0)
                                 : verticalAsk(child, rect.w);
                arrange(child, inside({rect.x, y, rect.w, height}, c));
                y += height;
            }
            break;
        }
        case WidgetType::HorizontalBox: {
            float autoTotal = 0, weights = 0;
            for (const int child : node.children) {
                const auto &c = tree.nodes[static_cast<std::size_t>(child)];
                if (!c.shown)
                    continue;
                if (c.props.fill)
                    weights += c.props.fillWeight;
                else
                    autoTotal += childSize(child).x;
            }
            const float remaining = std::max(0.0f, rect.w - autoTotal);
            float x = rect.x;
            for (const int child : node.children) {
                const auto &c = tree.nodes[static_cast<std::size_t>(child)];
                if (!c.shown) {
                    arrange(child, {x, rect.y, 0, 0});
                    continue;
                }
                const float width =
                    c.props.fill ? (weights > 0 ? remaining * c.props.fillWeight / weights : 0)
                                 : childSize(child).x;
                arrange(child, inside({x, rect.y, width, rect.h}, c));
                x += width;
            }
            break;
        }
        case WidgetType::Overlay:
            for (const int child : node.children) {
                const auto &c = tree.nodes[static_cast<std::size_t>(child)];
                arrange(child, inside(rect, c));
            }
            break;
        case WidgetType::CanvasPanel:
            for (const int child : node.children) {
                const auto &c = tree.nodes[static_cast<std::size_t>(child)];
                const auto &a = c.props.anchors;
                const auto &o = c.props.offsets;
                const float ax0 = rect.x + a[0] * rect.w, ax1 = rect.x + a[2] * rect.w;
                const float ay0 = rect.y + a[1] * rect.h, ay1 = rect.y + a[3] * rect.h;
                Rect r;
                if (a[0] == a[2]) {
                    r.w = c.props.autoSize ? c.desired.x : o[2];
                    r.x = ax0 + o[0] - c.props.alignment[0] * r.w;
                } else {
                    r.x = ax0 + o[0];
                    r.w = ax1 - o[2] - r.x;
                }
                if (a[1] == a[3]) {
                    r.h = c.props.autoSize ? c.desired.y : o[3];
                    r.y = ay0 + o[1] - c.props.alignment[1] * r.h;
                } else {
                    r.y = ay0 + o[1];
                    r.h = ay1 - o[3] - r.y;
                }
                r.w = std::max(0.0f, r.w);
                r.h = std::max(0.0f, r.h);
                arrange(child, r);
            }
            break;
        case WidgetType::WidgetSwitcher:
            for (const int child : node.children)
                arrange(child, inside(rect, tree.nodes[static_cast<std::size_t>(child)]));
            break;
        case WidgetType::WrapBox: {
            float x = rect.x, y = rect.y, lineHeight = 0;
            for (const int child : node.children) {
                const auto &c = tree.nodes[static_cast<std::size_t>(child)];
                if (!c.shown)
                    continue;
                const float w = c.desired.x, h = c.desired.y;
                if (x > rect.x && x + w > rect.right()) {
                    x = rect.x;
                    y += lineHeight + p.verticalSpacing;
                    lineHeight = 0;
                }
                arrange(child, {x, y, w, h});
                x += w + p.horizontalSpacing;
                lineHeight = std::max(lineHeight, h);
            }
            break;
        }
        case WidgetType::Border:
        case WidgetType::NamedSlot:
        case WidgetType::Button:
        case WidgetType::SizeBox: {
            Rect content = rect;
            if (p.type != WidgetType::SizeBox) {
                content = {rect.x + p.padding[0], rect.y + p.padding[1],
                           std::max(0.0f, rect.w - p.padding[0] - p.padding[2]),
                           std::max(0.0f, rect.h - p.padding[1] - p.padding[3])};
            }
            for (const int child : node.children)
                arrange(child, inside(content, tree.nodes[static_cast<std::size_t>(child)]));
            break;
        }
        case WidgetType::UniformGrid: {
            const int columns = std::max(1, p.gridColumns);
            const int rows = uniformRowCount(tree, node);
            const float cellW = rect.w / static_cast<float>(columns);
            const float cellH = rect.h / static_cast<float>(rows);
            for (const int child : node.children) {
                const auto &c = tree.nodes[static_cast<std::size_t>(child)];
                const int col = std::clamp(c.props.gridColumn, 0, columns - 1);
                const int row = std::clamp(c.props.gridRow, 0, rows - 1);
                arrange(child, {rect.x + static_cast<float>(col) * cellW,
                                rect.y + static_cast<float>(row) * cellH, cellW, cellH});
            }
            break;
        }
        case WidgetType::Grid: {
            // Tracks keep their measured size; the grid starts at the top-left of its rectangle.
            std::vector<float> columns, rows, x, y;
            gridTracks(tree, node, columns, rows);
            float cursor = rect.x;
            for (const float w : columns) {
                x.push_back(cursor);
                cursor += w;
            }
            cursor = rect.y;
            for (const float h : rows) {
                y.push_back(cursor);
                cursor += h;
            }
            for (const int child : node.children) {
                const auto &c = tree.nodes[static_cast<std::size_t>(child)];
                const int col =
                    std::clamp(c.props.gridColumn, 0, static_cast<int>(columns.size()) - 1);
                const int row = std::clamp(c.props.gridRow, 0, static_cast<int>(rows.size()) - 1);
                float w = 0, h = 0;
                for (int i = col; i < std::min<int>(col + std::max(1, c.props.gridColumnSpan),
                                                    static_cast<int>(columns.size()));
                     ++i)
                    w += columns[static_cast<std::size_t>(i)];
                for (int i = row; i < std::min<int>(row + std::max(1, c.props.gridRowSpan),
                                                    static_cast<int>(rows.size()));
                     ++i)
                    h += rows[static_cast<std::size_t>(i)];
                arrange(child,
                        {x[static_cast<std::size_t>(col)], y[static_cast<std::size_t>(row)], w, h});
            }
            break;
        }
        case WidgetType::ScrollBox: {
            // Children are laid out at their content size, filling the box across. The offset is
            // clamped to the content, and the result is stored back for the runtime.
            const bool vertical = p.scrollVertical;
            const float viewport = vertical ? rect.h : rect.w;
            float extent = 0;
            for (const int child : node.children) {
                const auto &c = tree.nodes[static_cast<std::size_t>(child)];
                if (c.shown)
                    extent += vertical ? c.desired.y : c.desired.x;
            }
            node.scrollExtent = extent;
            node.scrollOffset =
                std::clamp(node.scrollOffset, 0.0f, std::max(0.0f, extent - viewport));
            float cursor = (vertical ? rect.y : rect.x) - node.scrollOffset;
            for (const int child : node.children) {
                const auto &c = tree.nodes[static_cast<std::size_t>(child)];
                const float length = vertical ? c.desired.y : c.desired.x;
                const Rect childRect = vertical ? Rect{rect.x, cursor, rect.w, length}
                                                : Rect{cursor, rect.y, length, rect.h};
                if (c.shown)
                    cursor += length;
                arrange(child, childRect);
            }
            break;
        }
        case WidgetType::ListView:
        case WidgetType::TileView: {
            // Items are placed at their absolute position in the list and shifted by the offset;
            // only the generated children exist, so the list's cost follows what is visible.
            const bool vertical = p.scrollVertical;
            const ListMetrics metrics = listMetricsOf(p);
            const float viewport = vertical ? rect.h : rect.w;
            const float crossExtent = vertical ? rect.w : rect.h;
            node.scrollExtent = listContentExtent(node.listCount, metrics);
            node.scrollOffset = clampListOffset(node.scrollOffset, node.scrollExtent, viewport);
            for (std::size_t k = 0; k < node.children.size(); ++k) {
                const ListCell cell = listCell(node.listFirst + k, metrics, crossExtent);
                const Rect childRect =
                    vertical ? Rect{rect.x + cell.cross, rect.y + cell.main - node.scrollOffset,
                                    cell.width, cell.length}
                             : Rect{rect.x + cell.main - node.scrollOffset, rect.y + cell.cross,
                                    cell.length, cell.width};
                arrange(node.children[k], childRect);
            }
            break;
        }
        default:
            break;
        }
    }
};

void collectFocusable(const LayoutTree &tree, int index, std::vector<int> &out) {
    const auto &node = tree.nodes[static_cast<std::size_t>(index)];
    if (!node.shown || node.props.visibility == Visibility::Hidden ||
        node.props.visibility == Visibility::HitTestInvisible)
        return;
    if (isInteractive(node.props.type) && node.props.enabled &&
        node.props.visibility == Visibility::Visible)
        out.push_back(index);
    for (const int child : node.children)
        collectFocusable(tree, child, out);
}

// Each node's `world` already includes its ancestors, so the raw point is tested against every
// level through that node's own inverse.
bool containsTransformed(const LayoutNode &node, float x, float y) {
    if (!node.worldInvertible)
        return false;
    const Vec2 local = node.world.isIdentity() ? Vec2{x, y} : node.worldInverse.apply({x, y});
    return node.rect.contains(local.x, local.y);
}

// A clipping widget hides its children outside its rectangle, so they cannot be hit there.
bool childrenReachable(const LayoutNode &node, float x, float y) {
    return !node.props.clipToBounds || containsTransformed(node, x, y);
}

int hitRecursive(const LayoutTree &tree, int index, float x, float y, bool interactiveOnly) {
    const auto &node = tree.nodes[static_cast<std::size_t>(index)];
    const auto visibility = node.props.visibility;
    if (!node.shown || visibility == Visibility::Hidden ||
        visibility == Visibility::HitTestInvisible)
        return -1;
    const auto order = drawOrder(tree, index);
    if (childrenReachable(node, x, y))
        for (auto it = order.rbegin(); it != order.rend(); ++it)
            if (const int hit = hitRecursive(tree, *it, x, y, interactiveOnly); hit >= 0)
                return hit;
    if (visibility == Visibility::Visible && hitTestable(node.props.type) &&
        containsTransformed(node, x, y) && (!interactiveOnly || isInteractive(node.props.type)))
        return index;
    return -1;
}

void buildRecursive(LayoutTree &tree, const Widget &widget, int parent) {
    const int index = static_cast<int>(tree.nodes.size());
    LayoutNode node;
    node.props = widget;
    if (widget.type == WidgetType::ScrollBox || widget.type == WidgetType::ListView ||
        widget.type == WidgetType::TileView)
        node.props.clipToBounds = true; // scrolling boxes always clip their content
    node.parent = parent;
    node.displayText = widget.text;
    tree.nodes.push_back(std::move(node));
    if (parent >= 0)
        tree.nodes[static_cast<std::size_t>(parent)].children.push_back(index);
    for (const auto &child : widget.children)
        buildRecursive(tree, child, index);
}

} // namespace

std::optional<RenderTransform> RenderTransform::inverse() const noexcept {
    const float det = a * d - b * c;
    if (!std::isfinite(det) || std::abs(det) < 1e-12f)
        return std::nullopt;
    const float ia = d / det, ib = -b / det, ic = -c / det, id = a / det;
    return RenderTransform{ia, ib, ic, id, -(ia * e + ic * f), -(ib * e + id * f)};
}

RenderTransform renderTransformFor(const WidgetProps &props, const Rect &rect) noexcept {
    const Vec2 pivot{rect.x + props.renderPivot[0] * rect.w,
                     rect.y + props.renderPivot[1] * rect.h};
    const float radians = props.renderAngle * 3.14159265358979f / 180.f;
    const float cs = std::cos(radians), sn = std::sin(radians);
    const RenderTransform toPivot{1, 0, 0, 1, pivot.x, pivot.y};
    const RenderTransform fromPivot{1, 0, 0, 1, -pivot.x, -pivot.y};
    const RenderTransform translate{
        1, 0, 0, 1, props.renderTranslation[0], props.renderTranslation[1]};
    const RenderTransform scale{props.renderScale[0], 0, 0, props.renderScale[1], 0, 0};
    const RenderTransform shear{1, props.renderShear[1], props.renderShear[0], 1, 0, 0};
    const RenderTransform rotate{cs, sn, -sn, cs, 0, 0};
    return toPivot * translate * rotate * shear * scale * fromPivot;
}

float dpiScaleFor(float width, float height, Float2 designSize) noexcept {
    if (!(designSize[0] > 0) || !(designSize[1] > 0) || !(width > 0) || !(height > 0))
        return 1;
    return std::clamp(std::min(width / designSize[0], height / designSize[1]), 0.25f, 4.0f);
}

int LayoutTree::find(std::string_view name) const {
    for (std::size_t i = 0; i < nodes.size(); ++i)
        if (nodes[i].props.name == name)
            return static_cast<int>(i);
    return -1;
}

ListMetrics listMetricsOf(const WidgetProps &props) {
    const bool vertical = props.scrollVertical;
    ListMetrics metrics;
    metrics.vertical = vertical;
    metrics.entryExtent = props.entryExtent;
    // Along the scroll axis the gap is the vertical spacing; tile columns use the other one.
    metrics.spacing = vertical ? props.verticalSpacing : props.horizontalSpacing;
    metrics.crossSpacing = vertical ? props.horizontalSpacing : props.verticalSpacing;
    metrics.columns = props.type == WidgetType::TileView ? props.tileColumns : 1;
    return metrics;
}

LayoutTree buildTree(const Widget &root) {
    LayoutTree tree;
    buildRecursive(tree, root, -1);
    return tree;
}

void computeLayout(LayoutTree &tree, Vec2 viewport, const LayoutServices &services) {
    if (tree.nodes.empty())
        return;
    Measurer measurer{tree, services};
    measurer.measure(0, true);
    measurer.arrange(0, {0, 0, viewport.x, viewport.y});
}

std::vector<int> drawOrder(const LayoutTree &tree, int node) {
    const auto &n = tree.nodes[static_cast<std::size_t>(node)];
    auto order = n.children;
    if (n.props.type == WidgetType::CanvasPanel)
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
            return tree.nodes[static_cast<std::size_t>(a)].props.zOrder <
                   tree.nodes[static_cast<std::size_t>(b)].props.zOrder;
        });
    return order;
}

int hitTest(const LayoutTree &tree, float x, float y, bool interactiveOnly) {
    if (tree.nodes.empty())
        return -1;
    return hitRecursive(tree, 0, x, y, interactiveOnly);
}

namespace {
int pickRecursive(const LayoutTree &tree, int index, float x, float y) {
    const auto &node = tree.nodes[static_cast<std::size_t>(index)];
    if (!node.shown)
        return -1;
    const auto order = drawOrder(tree, index);
    if (childrenReachable(node, x, y))
        for (auto it = order.rbegin(); it != order.rend(); ++it)
            if (const int hit = pickRecursive(tree, *it, x, y); hit >= 0)
                return hit;
    return containsTransformed(node, x, y) ? index : -1;
}
} // namespace

int pickWidget(const LayoutTree &tree, float x, float y) {
    return tree.nodes.empty() ? -1 : pickRecursive(tree, 0, x, y);
}

std::vector<int> focusableNodes(const LayoutTree &tree) {
    std::vector<int> result;
    if (!tree.nodes.empty())
        collectFocusable(tree, 0, result);
    return result;
}

int navigate(const LayoutTree &tree, int from, int direction) {
    const auto candidates = focusableNodes(tree);
    if (candidates.empty())
        return from;
    if (from < 0 || std::find(candidates.begin(), candidates.end(), from) == candidates.end())
        return candidates.front();
    const auto &origin = tree.nodes[static_cast<std::size_t>(from)].rect;
    const float ox = origin.x + origin.w * .5f, oy = origin.y + origin.h * .5f;
    int best = from;
    float bestScore = 1e30f;
    for (const int candidate : candidates) {
        if (candidate == from)
            continue;
        const auto &r = tree.nodes[static_cast<std::size_t>(candidate)].rect;
        const float cx = r.x + r.w * .5f, cy = r.y + r.h * .5f;
        float primary = 0, secondary = 0;
        // Cross-axis distance is zero when the two widgets overlap on that axis (same row or
        // column), otherwise the gap between them.
        const auto gap = [](float aMin, float aMax, float bMin, float bMax) {
            return std::max(0.0f, std::max(aMin - bMax, bMin - aMax));
        };
        const float horizontalGap = gap(origin.x, origin.right(), r.x, r.right());
        const float verticalGap = gap(origin.y, origin.bottom(), r.y, r.bottom());
        switch (direction) {
        case 0:
            primary = oy - cy;
            secondary = horizontalGap;
            break;
        case 1:
            primary = cy - oy;
            secondary = horizontalGap;
            break;
        case 2:
            primary = ox - cx;
            secondary = verticalGap;
            break;
        default:
            primary = cx - ox;
            secondary = verticalGap;
            break;
        }
        if (primary <= 1.0f)
            continue;
        const float score = primary + 3 * secondary;
        if (score < bestScore) {
            bestScore = score;
            best = candidate;
        }
    }
    return best;
}

} // namespace fps::ui
