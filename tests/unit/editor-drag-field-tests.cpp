#include "projects/fps-editor/drag-field-input.hpp"

#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>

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
