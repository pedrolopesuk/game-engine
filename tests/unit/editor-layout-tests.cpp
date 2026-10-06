#include "projects/fps-editor/editor-layout.hpp"

#include <cassert>
#include <cmath>

namespace {
void verify(float width, float height) {
    const auto layout = fps::editor::EditorLayout::calculate(width, height, {});
    assert(layout.viewport.width >= 1);
    assert(layout.viewport.height >= 1);
    assert(layout.rightColumn.x + layout.rightColumn.width <= width + 1);
    assert(layout.dock.y + layout.dock.height <= height - layout.status.height + 1);
    assert(std::abs(layout.viewport.x - fps::editor::EditorLayout::toolRailWidth) < .01f);

    auto resized = fps::editor::EditorLayoutSettings{
        .rightWidth = 350, .outlinerHeight = 180, .expandedDockHeight = 200, .dockExpanded = true};
    const auto custom = fps::editor::EditorLayout::calculate(width, height, resized);
    assert(std::abs(custom.rightWidth - 350) < .01f || custom.rightWidth < 350);
    assert(std::abs(custom.outlinerHeight - 180) < .01f || custom.outlinerHeight < 180);
    assert(custom.dockHeight >= 1);
    assert(custom.viewport.width >= 1 && custom.viewport.height >= 1);
}
} // namespace

int main() {
    verify(800, 600);
    verify(1280, 720);
    verify(1920, 1080);
}
