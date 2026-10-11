#pragma once

// Where the Game Object Blueprint editor is shown: its own OS window (default), a floating panel
// inside the main editor window, or a pane docked beside the level viewport. Pure state/geometry
// with no UI dependency, so the editor loop, the persisted preference and tests share one
// implementation (ADR 0037, amended by ADR 0060).

#include "projects/fps-editor/editor-layout.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <string>
#include <string_view>

namespace fps::editor {

// Window = floating panel docked inside the main window ("Docked in main window"),
// Split = pane beside the level viewport, Separate = a genuine top-level OS window.
enum class BlueprintHostMode { Window, Split, Separate };

struct BlueprintHostSettings {
    // First run opens in a separate OS window; afterwards the last mode the user chose is the
    // default.
    BlueprintHostMode mode = BlueprintHostMode::Separate;
    // Blueprint pane share of the central area in Split mode.
    float splitRatio = .45f;
    // Floating window rectangle; width/height 0 means "not placed yet, use the default".
    EditorRect window;

    bool operator==(const BlueprintHostSettings &other) const {
        return mode == other.mode && splitRatio == other.splitRatio && window.x == other.window.x &&
               window.y == other.window.y && window.width == other.window.width &&
               window.height == other.window.height;
    }
};

// Separate -> Window -> Split -> Separate; the command-palette toggle walks the three states.
inline BlueprintHostMode nextBlueprintHostMode(BlueprintHostMode mode) {
    switch (mode) {
    case BlueprintHostMode::Separate:
        return BlueprintHostMode::Window;
    case BlueprintHostMode::Window:
        return BlueprintHostMode::Split;
    case BlueprintHostMode::Split:
        return BlueprintHostMode::Separate;
    }
    return BlueprintHostMode::Separate;
}

inline const char *blueprintHostModeLabel(BlueprintHostMode mode) {
    switch (mode) {
    case BlueprintHostMode::Separate:
        return "Separate Window";
    case BlueprintHostMode::Window:
        return "Docked in Main Window";
    case BlueprintHostMode::Split:
        return "Beside Viewport";
    }
    return "Separate Window";
}

inline const char *blueprintHostModeTooltip(BlueprintHostMode mode) {
    switch (mode) {
    case BlueprintHostMode::Separate:
        return "Open the Blueprint editor as its own OS window you can move to another monitor, "
               "minimize or Alt+Tab to";
    case BlueprintHostMode::Window:
        return "Show the Blueprint editor as a floating panel inside the main editor window";
    case BlueprintHostMode::Split:
        return "Show the Blueprint editor beside the level viewport with a draggable splitter";
    }
    return "";
}

inline const char *blueprintHostModeToken(BlueprintHostMode mode) {
    switch (mode) {
    case BlueprintHostMode::Separate:
        return "separate";
    case BlueprintHostMode::Window:
        return "window";
    case BlueprintHostMode::Split:
        return "split";
    }
    return "separate";
}

constexpr float blueprintSplitMinimumRatio = .2f;
constexpr float blueprintSplitMaximumRatio = .8f;
constexpr float blueprintPaneMinimumWidth = 280;
constexpr float blueprintLevelMinimumWidth = 220;

inline float clampBlueprintSplitRatio(float ratio) {
    if (!std::isfinite(ratio))
        return BlueprintHostSettings{}.splitRatio;
    return std::clamp(ratio, blueprintSplitMinimumRatio, blueprintSplitMaximumRatio);
}

// "fps-blueprint-host 1\n<mode> <ratio> <x> <y> <w> <h>\n"
inline std::string serializeBlueprintHost(const BlueprintHostSettings &settings) {
    std::ostringstream out;
    out << "fps-blueprint-host 1\n"
        << blueprintHostModeToken(settings.mode) << ' ' << settings.splitRatio << ' '
        << settings.window.x << ' ' << settings.window.y << ' ' << settings.window.width << ' '
        << settings.window.height << '\n';
    return out.str();
}

// Invalid, truncated or foreign text leaves the first-run defaults.
inline BlueprintHostSettings parseBlueprintHost(std::string_view text) {
    std::istringstream in{std::string(text)};
    std::string signature;
    int version = 0;
    std::string mode;
    BlueprintHostSettings parsed;
    if (!(in >> signature >> version >> mode) || signature != "fps-blueprint-host" ||
        version != 1 || (mode != "window" && mode != "split" && mode != "separate"))
        return {};
    parsed.mode = mode == "split"    ? BlueprintHostMode::Split
                  : mode == "window" ? BlueprintHostMode::Window
                                     : BlueprintHostMode::Separate;
    float ratio = 0;
    EditorRect window;
    if (in >> ratio >> window.x >> window.y >> window.width >> window.height) {
        parsed.splitRatio = clampBlueprintSplitRatio(ratio);
        const bool finite = std::isfinite(window.x) && std::isfinite(window.y) &&
                            std::isfinite(window.width) && std::isfinite(window.height);
        if (finite && window.width >= 0 && window.height >= 0)
            parsed.window = window;
    }
    return parsed;
}

// Keeps a stored floating window on screen; an unplaced window is centered at a comfortable size.
inline EditorRect placeBlueprintWindow(EditorRect stored, float displayWidth, float displayHeight) {
    displayWidth = std::max(displayWidth, 1.f);
    displayHeight = std::max(displayHeight, 1.f);
    EditorRect rect = stored;
    if (rect.width <= 0 || rect.height <= 0) {
        rect.width = std::min(760.f, displayWidth * .6f);
        rect.height = std::min(620.f, displayHeight * .75f);
        rect.x = (displayWidth - rect.width) * .5f;
        rect.y = (displayHeight - rect.height) * .5f;
    }
    rect.width = std::clamp(rect.width, std::min(360.f, displayWidth), displayWidth);
    rect.height = std::clamp(rect.height, std::min(240.f, displayHeight), displayHeight);
    // At least the header must stay reachable so the window can be dragged back.
    rect.x = std::clamp(rect.x, 80.f - rect.width, displayWidth - 80.f);
    rect.y = std::clamp(rect.y, 0.f, displayHeight - 40.f);
    return rect;
}

struct BlueprintSplitLayout {
    bool active = false;
    EditorRect levelToolbar;
    EditorRect levelViewport;
    EditorRect splitter;
    EditorRect pane; // Spans the viewport toolbar row and the viewport.
};

// Splits the central column (viewport toolbar + viewport) into level | splitter | Blueprint.
inline BlueprintSplitLayout splitBlueprintCentral(EditorRect toolbar, EditorRect viewport,
                                                  float ratio) {
    BlueprintSplitLayout result;
    result.levelToolbar = toolbar;
    result.levelViewport = viewport;
    const float total = viewport.width;
    const float splitter = EditorLayout::splitterSize;
    if (total < blueprintPaneMinimumWidth + blueprintLevelMinimumWidth + splitter)
        return result;
    float pane = std::round(total * clampBlueprintSplitRatio(ratio));
    pane = std::clamp(pane, blueprintPaneMinimumWidth, total - blueprintLevelMinimumWidth);
    const float levelWidth = total - pane;
    result.active = true;
    result.levelToolbar.width = levelWidth;
    result.levelViewport.width = levelWidth - splitter;
    result.splitter = {viewport.x + levelWidth - splitter, toolbar.y, splitter,
                       viewport.y + viewport.height - toolbar.y};
    result.pane = {viewport.x + levelWidth, toolbar.y, pane,
                   viewport.y + viewport.height - toolbar.y};
    return result;
}

// Pane share after dragging the splitter to `mouseX` within the original central rectangle.
inline float blueprintSplitRatioFromDrag(EditorRect central, float mouseX) {
    if (central.width <= 0)
        return BlueprintHostSettings{}.splitRatio;
    return clampBlueprintSplitRatio((central.x + central.width - mouseX) / central.width);
}

inline bool rectContains(EditorRect rect, float x, float y) {
    return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

enum class EditorPointerPane { Other, Level, Blueprint };

// Pointer input goes to exactly one pane: the floating Blueprint window sits above the level
// viewport, while in Split mode the two panes never overlap.
inline EditorPointerPane routeEditorPointer(bool blueprintOpen, EditorRect levelViewport,
                                            EditorRect blueprintRect, float x, float y) {
    if (blueprintOpen && rectContains(blueprintRect, x, y))
        return EditorPointerPane::Blueprint;
    if (rectContains(levelViewport, x, y))
        return EditorPointerPane::Level;
    return EditorPointerPane::Other;
}

// What is under the pointer besides the level viewport rectangle (ADR 0060). The viewport takes
// wheel and clicks only when the pointer is over the main window itself (not a secondary OS
// window whose desktop-relative coordinates may fall inside the viewport rectangle), no editor UI
// window (Content, Details, a floating editor, a popup) is hovered, and no UI widget is being
// dragged. The transparent drop-target overlay the editor lays over the viewport does not count
// as UI.
struct PointerContext {
    bool overMainWindow = true;
    bool uiWindowHovered = false;
    bool uiItemActive = false;
};

inline bool viewportTakesPointer(EditorPointerPane pane, const PointerContext &context) {
    return pane == EditorPointerPane::Level && context.overMainWindow && !context.uiWindowHovered &&
           !context.uiItemActive;
}

// Esc closes the Blueprint editor only when it has focus and nothing else wants the key.
inline bool blueprintEscapeCloses(bool open, bool hostFocused, bool popupOpen, bool textInput) {
    return open && hostFocused && !popupOpen && !textInput;
}

} // namespace fps::editor
