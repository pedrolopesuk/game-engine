#include "projects/fps-editor/drag-field-input.hpp"

#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace fps::editor;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b) {
    return std::abs(a - b) < 1e-3f;
}

void keyRouting() {
    require(forwardKeyToUi(true, true, false), "text editing receives presses");
    require(!forwardKeyToUi(false, true, false), "shortcuts keep presses outside text editing");
    require(forwardKeyToUi(false, false, false),
            "a release after the field committed still reaches the UI");
    require(forwardKeyToUi(false, true, true), "modifiers always reach the UI for Ctrl+click");
    require(forwardKeyToUi(false, false, true), "modifier releases always reach the UI");
}

void speedScaling() {
    require(near(dragFieldSpeed(.05f, 0, 0, false), .2f), "plain drag is 4x the authored speed");
    require(near(dragFieldSpeed(.05f, 0, 0, true), .02f), "Shift drag is 1/10 of plain drag");
    require(near(dragFieldSpeed(.5f, 0, 0, true) / dragFieldSpeed(.5f, 0, 0, false), .1f),
            "precise ratio is independent of the field");
    require(dragFieldSpeed(.01f, 0, 1, false) > .01f, "fast drag beats ImGui's old speed");
    require(near(dragFieldSpeed(0, 0, 10, false), .4f),
            "zero speed on a bounded field uses 1% of the range, then scales");
    require(near(dragFieldSpeed(0, 0, 0, false), 0), "zero speed unbounded stays ImGui default");
    require(dragModifierScale(true) < 1 && dragModifierScale(false) > 1,
            "Shift slows, plain speeds up: modifiers never stack the wrong way");
}

void resetRule() {
    require(dragFieldResetRequested(true, true), "Alt+click resets");
    require(!dragFieldResetRequested(false, true), "plain click drags or types instead");
    require(!dragFieldResetRequested(true, false), "Alt alone does nothing");
    require(std::string_view(dragFieldHint).find("Alt+click: reset") != std::string_view::npos,
            "hint documents the reset");
    require(std::string_view(dragFieldHint).find("double-click: reset") == std::string_view::npos,
            "hint no longer mentions the old gesture");
    require(std::string_view(mixedValueText) == "--", "mixed values render in ASCII");
}

void interiorPointerStays() {
    const auto wrap = wrapDragPointer(500, 300, 0, 0, 1000, 600);
    require(!wrap.warped, "interior pointer is not warped");
    require(near(wrap.x, 500) && near(wrap.y, 300), "interior pointer is unchanged");
}

void edgesWrapToOppositeSide() {
    const auto right = wrapDragPointer(998, 300, 0, 0, 1000, 600);
    require(right.warped && right.x < 20, "right edge wraps to the left");
    require(near(right.offsetX, right.x - 998) && near(right.offsetY, 0), "offset is the jump");
    const auto left = wrapDragPointer(0, 300, 0, 0, 1000, 600);
    require(left.warped && left.x > 980, "left edge wraps to the right");
    const auto top = wrapDragPointer(500, 1, 0, 0, 1000, 600);
    require(top.warped && top.y > 580 && near(top.x, 500), "top edge wraps to the bottom");
    const auto bottom = wrapDragPointer(500, 599, 0, 0, 1000, 600);
    require(bottom.warped && bottom.y < 20, "bottom edge wraps to the top");
    const auto corner = wrapDragPointer(0, 0, 0, 0, 1000, 600);
    require(corner.warped && corner.x > 980 && corner.y > 580, "corners wrap on both axes");
}

void wrappedPointerDoesNotRewrap() {
    for (float x : {-50.f, 0.f, 2.f, 997.f, 999.f, 1200.f}) {
        const auto once = wrapDragPointer(x, 300, 0, 0, 1000, 600);
        const auto twice = wrapDragPointer(once.x, once.y, 0, 0, 1000, 600);
        require(!twice.warped, "a wrapped position lands inside the safe band");
    }
}

void offsetRectAndTinyWindow() {
    const auto wrap = wrapDragPointer(101, 50, 100, 40, 300, 240);
    require(wrap.warped && wrap.x > 280 && wrap.x < 300, "client origin is respected");
    const auto tiny = wrapDragPointer(0, 0, 0, 0, 6, 6);
    require(!tiny.warped, "too small a client area never warps");
}

void trackerKeepsTravelContinuous() {
    DragWrapTracker tracker;
    tracker.begin(900, 300);
    float x = 900;
    // Move right 98 px to the edge, wrap, then keep moving right 50 px.
    x += 98;
    const auto wrap = wrapDragPointer(x, 300, 0, 0, 1000, 600);
    require(wrap.warped, "drag reaches the right edge");
    tracker.add(wrap);
    x = wrap.x + 50;
    require(near(tracker.travelX(x), 148), "travel equals hand motion across a wrap");
    require(near(tracker.travelY(300), 0), "no vertical travel");
    tracker.end();
    require(!tracker.active && near(tracker.accumulatedX, 0), "end resets the tracker");
}
} // namespace

int main() {
    try {
        keyRouting();
        speedScaling();
        resetRule();
        interiorPointerStays();
        edgesWrapToOppositeSide();
        wrappedPointerDoesNotRewrap();
        offsetRectAndTinyWindow();
        trackerKeepsTravelContinuous();
        std::cout << "editor drag field tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "editor drag field test failed: " << error.what() << '\n';
        return 1;
    }
}
