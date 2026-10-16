#include "engine/ui/ui-list.hpp"

#include <algorithm>
#include <cmath>

namespace fps::ui {

namespace {
std::size_t columnsOf(const ListMetrics &metrics) noexcept {
    return static_cast<std::size_t>(std::max(1, metrics.columns));
}
float pitch(const ListMetrics &metrics) noexcept {
    return std::max(0.0f, metrics.entryExtent) + std::max(0.0f, metrics.spacing);
}
} // namespace

std::size_t listRowCount(std::size_t count, const ListMetrics &metrics) noexcept {
    const std::size_t columns = metrics.vertical ? columnsOf(metrics) : 1;
    return (count + columns - 1) / columns;
}

float listContentExtent(std::size_t count, const ListMetrics &metrics) noexcept {
    const std::size_t rows = listRowCount(count, metrics);
    if (rows == 0)
        return 0;
    return static_cast<float>(rows) * std::max(0.0f, metrics.entryExtent) +
           static_cast<float>(rows - 1) * std::max(0.0f, metrics.spacing);
}

float clampListOffset(float offset, float content, float viewport) noexcept {
    return std::clamp(offset, 0.0f, std::max(0.0f, content - viewport));
}

ListWindow listWindow(std::size_t count, const ListMetrics &metrics, float offset,
                      float viewport) noexcept {
    if (count == 0)
        return {};
    const float content = listContentExtent(count, metrics);
    const float start = clampListOffset(offset, content, std::max(0.0f, viewport));
    const float step = pitch(metrics);
    const std::size_t columns = metrics.vertical ? columnsOf(metrics) : 1;
    const std::size_t rows = listRowCount(count, metrics);
    // A step of zero (no extent) would divide by zero: show everything in one row.
    if (step <= 0)
        return {0, count};
    const float bottom = start + std::max(0.0f, viewport);
    auto firstRow = static_cast<std::size_t>(std::max(0.0f, std::floor(start / step)));
    auto endRow = static_cast<std::size_t>(std::max(0.0f, std::ceil(bottom / step)));
    firstRow = firstRow > 0 ? firstRow - 1 : 0; // one row of overscan above
    endRow = std::min(rows, endRow + 1);        // and below
    const std::size_t first = std::min(count, firstRow * columns);
    const std::size_t last = std::min(count, endRow * columns);
    return {first, std::max(first, last)};
}

ListCell listCell(std::size_t index, const ListMetrics &metrics, float crossExtent) noexcept {
    const float extent = std::max(0.0f, metrics.entryExtent);
    const float gap = std::max(0.0f, metrics.spacing);
    const float crossGap = std::max(0.0f, metrics.crossSpacing);
    if (!metrics.vertical) {
        // Horizontal lists are the transpose of vertical ones: rows become columns.
        ListCell cell;
        cell.main = static_cast<float>(index) * (extent + gap);
        cell.length = extent;
        cell.width = crossExtent;
        return cell;
    }
    const std::size_t columns = columnsOf(metrics);
    const std::size_t row = index / columns;
    const std::size_t column = index % columns;
    const float cellWidth =
        columns == 1 ? crossExtent
                     : std::max(0.0f, (crossExtent - crossGap * static_cast<float>(columns - 1)) /
                                          static_cast<float>(columns));
    ListCell cell;
    cell.main = static_cast<float>(row) * (extent + gap);
    cell.cross = static_cast<float>(column) * (cellWidth + crossGap);
    cell.length = extent;
    cell.width = cellWidth;
    return cell;
}

std::size_t listItemAt(float main, float cross, std::size_t count, const ListMetrics &metrics,
                       float crossExtent) noexcept {
    if (count == 0)
        return count;
    const float extent = std::max(0.0f, metrics.entryExtent);
    const float gap = std::max(0.0f, metrics.spacing);
    const float crossGap = std::max(0.0f, metrics.crossSpacing);
    const float step = extent + gap;
    if (main < 0 || step <= 0 || cross < 0)
        return count;
    const auto row = static_cast<std::size_t>(std::floor(main / step));
    if (main - static_cast<float>(row) * step > extent)
        return count; // in the gap between rows
    std::size_t column = 0;
    if (metrics.vertical && columnsOf(metrics) > 1) {
        const std::size_t columns = columnsOf(metrics);
        const float cellWidth =
            std::max(0.0f, (crossExtent - crossGap * static_cast<float>(columns - 1)) /
                               static_cast<float>(columns));
        const float cellStep = cellWidth + crossGap;
        if (cellStep <= 0)
            return count;
        column = static_cast<std::size_t>(std::floor(cross / cellStep));
        if (column >= columns || cross - static_cast<float>(column) * cellStep > cellWidth)
            return count;
    }
    const std::size_t index = metrics.vertical ? row * columnsOf(metrics) + column : row;
    return index < count ? index : count;
}

} // namespace fps::ui
