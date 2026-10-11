#pragma once

// Workspace tabs (Level, Blueprint, ...): each stores its own area layout. Persisted in the
// editor preferences as a small versioned text block (ADR 0061).

#include "projects/fps-editor/editor-layout.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <sstream>
#include <string>
#include <string_view>

namespace fps::editor {

constexpr std::size_t workspaceCount = 6;
constexpr std::array<const char *, workspaceCount> workspaceNames = {
    "Level", "Blueprint", "UI", "Materials", "AI", "Scripting"};

struct WorkspaceSet {
    std::array<EditorLayoutSettings, workspaceCount> layouts{};
    std::size_t active = 0;

    // Defaults differ per workspace so switching is visibly a different layout.
    static WorkspaceSet defaults() {
        WorkspaceSet set;
        for (std::size_t i = 0; i < workspaceCount; ++i) {
            auto &l = set.layouts[i];
            if (i == 1 || i == 2 || i == 5) {
                l.dockExpanded = true;
                l.expandedDockHeight = 260;
                l.rightWidth = 360;
            }
            if (i == 3 || i == 4) // Materials / AI: Details above the Outliner
                l.detailsOnTop = true;
            if (i == 4) { // AI: Output Log visible
                l.bottomTab = 1;
                l.dockExpanded = true;
            }
        }
        return set;
    }

    // Swap workspace, remembering the layout currently on screen. Returns the layout to apply.
    EditorLayoutSettings switchTo(std::size_t index, const EditorLayoutSettings &current) {
        if (index >= workspaceCount)
            return current;
        layouts[active] = current;
        active = index;
        return layouts[active];
    }
};

namespace workspace_detail {
inline bool validSettings(const EditorLayoutSettings &s) {
    return std::isfinite(s.rightWidth) && std::isfinite(s.outlinerHeight) &&
           std::isfinite(s.expandedDockHeight) && s.rightWidth >= 0 && s.outlinerHeight >= 0 &&
           s.expandedDockHeight >= 0 && s.bottomTab >= 0 && s.bottomTab <= 3;
}
} // namespace workspace_detail

inline std::string serializeWorkspaces(const WorkspaceSet &set) {
    std::ostringstream out;
    out << "fps-editor-workspaces 2 " << set.active << '\n';
    for (const auto &l : set.layouts)
        out << l.rightWidth << ' ' << l.outlinerHeight << ' ' << l.expandedDockHeight << ' '
            << (l.dockExpanded ? 1 : 0) << ' ' << l.bottomTab << ' ' << (l.surfaceSnap ? 1 : 0)
            << ' ' << (l.detailsOnTop ? 1 : 0) << '\n';
    return out.str();
}

// Invalid, stale-version or truncated input yields defaults.
inline WorkspaceSet parseWorkspaces(std::string_view text) {
    std::istringstream in{std::string(text)};
    std::string signature;
    int version = 0;
    std::size_t active = 0;
    if (!(in >> signature >> version >> active) || signature != "fps-editor-workspaces" ||
        (version != 1 && version != 2) || active >= workspaceCount)
        return WorkspaceSet::defaults();
    WorkspaceSet set;
    set.active = active;
    for (auto &l : set.layouts) {
        int expanded = 0;
        int snap = 0;
        int detailsTop = 0;
        if (!(in >> l.rightWidth >> l.outlinerHeight >> l.expandedDockHeight >> expanded >>
              l.bottomTab >> snap) ||
            (version >= 2 && !(in >> detailsTop)) || !workspace_detail::validSettings(l))
            return WorkspaceSet::defaults();
        l.detailsOnTop = detailsTop == 1;
        l.dockExpanded = expanded != 0;
        l.surfaceSnap = snap == 1;
    }
    return set;
}

} // namespace fps::editor
