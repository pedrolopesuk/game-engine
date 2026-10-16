#pragma once

// List View / Tile View math (ADR 0063, part 14): which items a virtualized list shows and where
// each item's cell sits. Pure: no widgets, no script values. Units are layout units.
// A list stacks one item per row along its scroll axis; a tile view wraps `columns` items per
// row, filling the cross axis. `entryExtent` is the item's length along the scroll axis
// (height of a vertical row, height of a tile), `spacing` the gap between rows and columns.

#include <cstddef>

namespace fps::ui {

struct ListMetrics {
    bool vertical = true;
    float entryExtent = 48;
    float spacing = 0;      // gap between rows (main axis)
    float crossSpacing = 0; // gap between tile columns (cross axis)
    int columns = 1;        // tiles per row; 1 for a plain list
};

// Items, counted per row. A list has one item per row; a tile view has `columns` per row.
std::size_t listRowCount(std::size_t count, const ListMetrics &metrics) noexcept;
// The scroll-axis length of the whole list (rows plus the gaps between them).
float listContentExtent(std::size_t count, const ListMetrics &metrics) noexcept;
// Offset clamped to [0, content - viewport]; 0 when the content fits.
float clampListOffset(float offset, float content, float viewport) noexcept;

struct ListWindow {
    std::size_t first = 0; // first visible item
    std::size_t last = 0;  // one past the last visible item (first == last when none is visible)
};
// The items overlapping a viewport of `viewport` length at scroll `offset`, plus one extra row on
// each side so a row is ready before it scrolls in. The offset is clamped first.
ListWindow listWindow(std::size_t count, const ListMetrics &metrics, float offset,
                      float viewport) noexcept;

struct ListCell {
    float main = 0;   // start along the scroll axis, relative to the list's content origin
    float cross = 0;  // start across the scroll axis, relative to the list's origin
    float length = 0; // scroll-axis length of the cell
    float width = 0;  // cross-axis length of the cell
};
// The cell of item `index` in a list whose cross-axis length is `crossExtent`.
ListCell listCell(std::size_t index, const ListMetrics &metrics, float crossExtent) noexcept;

// The item under a point (main, cross) relative to the list's content origin, or `count` when
// the point is in a gap or past the last item.
std::size_t listItemAt(float main, float cross, std::size_t count, const ListMetrics &metrics,
                       float crossExtent) noexcept;

} // namespace fps::ui
