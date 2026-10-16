#pragma once

// Where asset editors (Game Object Blueprint, UI Designer, schema/gameplay asset editors) open and
// how their windows are remembered: a genuine OS window by default, or a panel inside the main
// editor window (ADR 0060, amending ADR 0037/0055). Pure state and geometry with no UI, window or
// GPU dependency, so the editor loop, the persisted preference file and the tests share one
// implementation.

#include "projects/fps-editor/editor-layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace fps::editor {

// How a non-Blueprint asset editor opens. (The Blueprint editor additionally offers a pane
// beside the level viewport; see BlueprintHostMode.)
enum class AssetEditorHostMode { SeparateWindow, DockedInMain };

// A desktop work area in desktop pixels (the area a window may sit in without being covered by the
// task bar).
struct DesktopMonitor {
    float x = 0;
    float y = 0;
    float width = 0;
    float height = 0;
    bool primary = false;
};

struct AssetWindowRect {
    std::string key; // Asset id, e.g. the project-relative asset path.
    EditorRect rect; // Client area in desktop pixels.
};

constexpr std::size_t maxRememberedAssetWindows = 64;

struct AssetWindowPrefs {
    AssetEditorHostMode mode = AssetEditorHostMode::SeparateWindow;
    // Most recently used last, bounded to maxRememberedAssetWindows.
    std::vector<AssetWindowRect> rects;

    const EditorRect *find(std::string_view key) const {
        for (const auto &entry : rects)
            if (entry.key == key)
                return &entry.rect;
        return nullptr;
    }

    // Returns true when the stored value changed.
    bool remember(std::string_view key, EditorRect rect) {
        if (key.empty() || rect.width <= 0 || rect.height <= 0)
            return false;
        for (auto it = rects.begin(); it != rects.end(); ++it) {
            if (it->key != key)
                continue;
            const bool same = it->rect.x == rect.x && it->rect.y == rect.y &&
                              it->rect.width == rect.width && it->rect.height == rect.height;
            if (same)
                return false;
            rects.erase(it);
            break;
        }
        rects.push_back({std::string(key), rect});
        if (rects.size() > maxRememberedAssetWindows)
            rects.erase(rects.begin());
        return true;
    }

    bool operator==(const AssetWindowPrefs &other) const {
        if (mode != other.mode || rects.size() != other.rects.size())
            return false;
        for (std::size_t i = 0; i < rects.size(); ++i) {
            const auto &a = rects[i];
            const auto &b = other.rects[i];
            if (a.key != b.key || a.rect.x != b.rect.x || a.rect.y != b.rect.y ||
                a.rect.width != b.rect.width || a.rect.height != b.rect.height)
                return false;
        }
        return true;
    }
};

inline const char *assetHostModeLabel(AssetEditorHostMode mode) {
    return mode == AssetEditorHostMode::SeparateWindow ? "Separate Window"
                                                       : "Docked in Main Window";
}

inline AssetEditorHostMode otherAssetHostMode(AssetEditorHostMode mode) {
    return mode == AssetEditorHostMode::SeparateWindow ? AssetEditorHostMode::DockedInMain
                                                       : AssetEditorHostMode::SeparateWindow;
}

// Which editor window an asset type opens in. Every editor is hosted by the same OS-window host
// (AssetWindowHost) with the same Save / Discard / Cancel prompt; `None` types have no editor
// (they are viewed, imported or edited through the Details panel).
enum class AssetEditorHostKind {
    None,
    Blueprint,
    UiDesigner,
    GameplayAsset,
    DataTable,
    GameplayTags,
    BehaviorTree,
    Blackboard
};

inline AssetEditorHostKind assetEditorForExtension(std::string_view extension) {
    if (extension == ".fpsobj")
        return AssetEditorHostKind::Blueprint;
    if (extension == ".fpsui")
        return AssetEditorHostKind::UiDesigner;
    if (extension == ".fpstable")
        return AssetEditorHostKind::DataTable;
    if (extension == ".fptags")
        return AssetEditorHostKind::GameplayTags;
    if (extension == ".fpsbt")
        return AssetEditorHostKind::BehaviorTree;
    if (extension == ".fpsbb")
        return AssetEditorHostKind::Blackboard;
    for (const char *gameplay : {".fpsphysmat", ".fpsfx", ".fpscue", ".fpsdestruct", ".fpssettings",
                                 ".fpschar", ".fpsweapon", ".fpsgamemode", ".fpsmove", ".fpsmat",
                                 ".fpsammo", ".fpsprojectile", ".fpsitem"})
        if (extension == gameplay)
            return AssetEditorHostKind::GameplayAsset;
    return AssetEditorHostKind::None;
}

// "<asset name> - <type>", e.g. "hud.fpsui - UI Designer".
inline std::string assetWindowTitle(std::string_view assetName, std::string_view type) {
    return std::string(assetName) + " - " + std::string(type);
}

// "fps-asset-windows 1\nmode <separate|docked>\nrect <x> <y> <w> <h> <key>\n..."
inline std::string serializeAssetWindowPrefs(const AssetWindowPrefs &prefs) {
    std::ostringstream out;
    out << "fps-asset-windows 1\nmode "
        << (prefs.mode == AssetEditorHostMode::SeparateWindow ? "separate" : "docked") << '\n';
    for (const auto &entry : prefs.rects) {
        out << "rect " << entry.rect.x << ' ' << entry.rect.y << ' ' << entry.rect.width << ' '
            << entry.rect.height << ' ' << entry.key << '\n';
    }
    return out.str();
}

// Invalid, truncated or foreign text yields the defaults; a bad rect line is skipped.
inline AssetWindowPrefs parseAssetWindowPrefs(std::string_view text) {
    std::istringstream in{std::string(text)};
    std::string signature;
    int version = 0;
    std::string modeWord, mode;
    if (!(in >> signature >> version) || signature != "fps-asset-windows" || version != 1)
        return {};
    AssetWindowPrefs prefs;
    if (in >> modeWord >> mode && modeWord == "mode")
        prefs.mode = mode == "docked" ? AssetEditorHostMode::DockedInMain
                                      : AssetEditorHostMode::SeparateWindow;
    std::string line;
    std::getline(in, line); // Rest of the mode line.
    while (std::getline(in, line)) {
        std::istringstream row(line);
        std::string tag;
        EditorRect rect;
        if (!(row >> tag >> rect.x >> rect.y >> rect.width >> rect.height) || tag != "rect")
            continue;
        std::string key;
        std::getline(row >> std::ws, key);
        if (!std::isfinite(rect.x) || !std::isfinite(rect.y) || !std::isfinite(rect.width) ||
            !std::isfinite(rect.height) || rect.width <= 0 || rect.height <= 0 || key.empty())
            continue;
        prefs.remember(key, rect);
    }
    return prefs;
}

constexpr float assetWindowMinimumWidth = 360;
constexpr float assetWindowMinimumHeight = 240;
// At least this much of the window's top strip must stay on a monitor so it can be dragged back.
constexpr float assetWindowReachableStrip = 80;

namespace detail {
inline const DesktopMonitor *primaryMonitor(const std::vector<DesktopMonitor> &monitors) {
    for (const auto &monitor : monitors)
        if (monitor.primary && monitor.width > 0 && monitor.height > 0)
            return &monitor;
    for (const auto &monitor : monitors)
        if (monitor.width > 0 && monitor.height > 0)
            return &monitor;
    return nullptr;
}
} // namespace detail

// The desktop rectangle an asset editor window opens at. A stored rectangle is restored as is
// when its title strip is still reachable on some monitor (monitors can be unplugged between
// sessions); it is shrunk to its monitor's work area when needed. Otherwise, or when nothing was
// stored, the window is centred on the primary monitor at `defaultWidth` x `defaultHeight`.
inline EditorRect placeAssetWindow(const EditorRect *stored,
                                   const std::vector<DesktopMonitor> &monitors, float defaultWidth,
                                   float defaultHeight) {
    const DesktopMonitor *primary = detail::primaryMonitor(monitors);
    const DesktopMonitor fallback{0, 0, 1920, 1080, true};
    if (!primary)
        primary = &fallback;
    const auto centred = [&]() {
        EditorRect rect;
        rect.width = std::clamp(defaultWidth, std::min(assetWindowMinimumWidth, primary->width),
                                primary->width);
        rect.height = std::clamp(defaultHeight, std::min(assetWindowMinimumHeight, primary->height),
                                 primary->height);
        rect.x = primary->x + (primary->width - rect.width) * .5f;
        rect.y = primary->y + (primary->height - rect.height) * .5f;
        return rect;
    };
    if (!stored || stored->width <= 0 || stored->height <= 0 || !std::isfinite(stored->x) ||
        !std::isfinite(stored->y) || !std::isfinite(stored->width) ||
        !std::isfinite(stored->height))
        return centred();
    for (const auto &monitor : monitors) {
        if (monitor.width <= 0 || monitor.height <= 0)
            continue;
        // The strip: the window's top edge band, intersected with this monitor's work area.
        const float left = std::max(stored->x, monitor.x);
        const float right = std::min(stored->x + stored->width, monitor.x + monitor.width);
        const bool stripVisible =
            std::min(assetWindowReachableStrip, stored->width) <= right - left &&
            stored->y >= monitor.y - 1 && stored->y <= monitor.y + monitor.height - 40;
        if (!stripVisible)
            continue;
        EditorRect rect = *stored;
        rect.width =
            std::clamp(rect.width, std::min(assetWindowMinimumWidth, monitor.width), monitor.width);
        rect.height = std::clamp(rect.height, std::min(assetWindowMinimumHeight, monitor.height),
                                 monitor.height);
        return rect;
    }
    return centred();
}

// Which of the three states the user is in; used so the menu text names what a click will do.
inline const char *assetHostToggleLabel(AssetEditorHostMode current) {
    return current == AssetEditorHostMode::SeparateWindow ? "Dock Asset Editors in Main Window"
                                                          : "Open Asset Editors in Own Windows";
}

} // namespace fps::editor
