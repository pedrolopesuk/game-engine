#include "projects/fps-editor/blueprint-host.hpp"

#include <cmath>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
using namespace fps::editor;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b) {
    return std::abs(a - b) < 1e-3f;
}

void firstRunDefaultsToWindow() {
    const BlueprintHostSettings settings;
    require(settings.mode == BlueprintHostMode::Window, "first run opens in a window");
    require(parseBlueprintHost("") == BlueprintHostSettings{}, "missing file keeps defaults");
    require(parseBlueprintHost("garbage 1 split") == BlueprintHostSettings{},
            "foreign signature keeps defaults");
    require(parseBlueprintHost("fps-blueprint-host 2 split") == BlueprintHostSettings{},
            "unknown version keeps defaults");
    require(parseBlueprintHost("fps-blueprint-host 1 docked") == BlueprintHostSettings{},
            "unknown mode keeps defaults");
}

void lastUsedModeRoundTrips() {
    BlueprintHostSettings settings;
    settings.mode = BlueprintHostMode::Split;
    settings.splitRatio = .6f;
    settings.window = {40, 50, 700, 500};
    const auto parsed = parseBlueprintHost(serializeBlueprintHost(settings));
    require(parsed.mode == BlueprintHostMode::Split, "split mode persists");
    require(near(parsed.splitRatio, .6f), "split ratio persists");
    require(near(parsed.window.x, 40) && near(parsed.window.width, 700), "window rect persists");
    settings.mode = otherBlueprintHostMode(settings.mode);
    require(parseBlueprintHost(serializeBlueprintHost(settings)).mode == BlueprintHostMode::Window,
            "toggling back to window persists");
    const auto modeOnly = parseBlueprintHost("fps-blueprint-host 1 split");
    require(modeOnly.mode == BlueprintHostMode::Split, "truncated file keeps the mode");
    require(modeOnly.window.width == 0, "truncated file keeps the default window");
    const auto clamped = parseBlueprintHost("fps-blueprint-host 1 window 5 0 0 -3 10");
    require(near(clamped.splitRatio, blueprintSplitMaximumRatio), "ratio is clamped on load");
    require(clamped.window.width == 0, "negative window size is rejected");
}

void toggleLabels() {
    require(otherBlueprintHostMode(BlueprintHostMode::Window) == BlueprintHostMode::Split,
            "window toggles to split");
    require(otherBlueprintHostMode(BlueprintHostMode::Split) == BlueprintHostMode::Window,
            "split toggles to window");
    require(std::string(blueprintHostToggleLabel(BlueprintHostMode::Window)) ==
                "Dock beside viewport",
            "window mode offers docking");
    require(std::string(blueprintHostToggleLabel(BlueprintHostMode::Split)) == "Open in window",
            "split mode offers a window");
}

void splitGeometry() {
    const EditorRect toolbar{44, 40, 1000, 34};
    const EditorRect viewport{44, 74, 1000, 600};
    const auto split = splitBlueprintCentral(toolbar, viewport, .4f);
    require(split.active, "wide central area splits");
    require(near(split.pane.width, 400), "pane takes its ratio");
    require(near(split.pane.x + split.pane.width, 1044), "pane ends at the central edge");
    require(near(split.pane.y, 40) && near(split.pane.height, 634),
            "pane spans toolbar and viewport");
    require(near(split.levelToolbar.width, 600), "level toolbar shrinks");
    require(near(split.levelViewport.width + split.splitter.width, 600),
            "splitter sits between the panes");
    require(near(split.splitter.x + split.splitter.width, split.pane.x), "no overlap");
    const auto extreme = splitBlueprintCentral(toolbar, viewport, .99f);
    require(extreme.levelViewport.width >= blueprintLevelMinimumWidth - EditorLayout::splitterSize,
            "level viewport keeps a minimum width");
    const auto narrow = splitBlueprintCentral({0, 0, 300, 34}, {0, 34, 300, 200}, .5f);
    require(!narrow.active && near(narrow.levelViewport.width, 300),
            "too narrow to split leaves the level viewport alone");
    require(near(blueprintSplitRatioFromDrag(viewport, 744), .3f), "drag maps to the ratio");
    require(near(blueprintSplitRatioFromDrag(viewport, 0), blueprintSplitMaximumRatio),
            "drag ratio is clamped");
    require(near(clampBlueprintSplitRatio(std::numeric_limits<float>::quiet_NaN()),
                 BlueprintHostSettings{}.splitRatio),
            "NaN ratio falls back to the default");
}

void windowPlacement() {
    const auto first = placeBlueprintWindow({}, 1600, 900);
    require(first.width > 0 && first.height > 0, "unplaced window gets a size");
    require(near(first.x + first.width * .5f, 800), "unplaced window is centered");
    const auto offscreen = placeBlueprintWindow({5000, 5000, 700, 500}, 1600, 900);
    require(offscreen.x <= 1600 - 80 && offscreen.y <= 900 - 40,
            "off-screen window is pulled back");
    const auto huge = placeBlueprintWindow({0, 0, 9000, 9000}, 1600, 900);
    require(huge.width <= 1600 && huge.height <= 900, "window never exceeds the display");
}

void pointerRouting() {
    const EditorRect level{0, 0, 800, 600};
    const EditorRect floating{100, 100, 300, 200};
    require(routeEditorPointer(true, level, floating, 150, 150) == EditorPointerPane::Blueprint,
            "floating window over the viewport takes the pointer");
    require(routeEditorPointer(false, level, floating, 150, 150) == EditorPointerPane::Level,
            "closed Blueprint editor leaves the viewport");
    require(routeEditorPointer(true, level, floating, 600, 500) == EditorPointerPane::Level,
            "outside the window the viewport has the pointer");
    require(routeEditorPointer(true, level, floating, 900, 500) == EditorPointerPane::Other,
            "other panels own the rest");
    require(blueprintEscapeCloses(true, true, false, false), "focused editor closes on Esc");
    require(!blueprintEscapeCloses(true, false, false, false), "unfocused editor ignores Esc");
    require(!blueprintEscapeCloses(true, true, true, false), "an open popup takes Esc");
    require(!blueprintEscapeCloses(true, true, false, true), "text editing takes Esc");
    require(!blueprintEscapeCloses(false, true, false, false), "closed editor ignores Esc");
}
} // namespace

int main() {
    try {
        firstRunDefaultsToWindow();
        lastUsedModeRoundTrips();
        toggleLabels();
        splitGeometry();
        windowPlacement();
        pointerRouting();
        std::cout << "editor blueprint host tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "editor blueprint host test failed: " << error.what() << '\n';
        return 1;
    }
}
