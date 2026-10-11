#pragma once

// Places asset editor windows (UI Designer, gameplay/schema asset editors, data tables) either as
// genuine OS windows or as panels inside the main editor window, and remembers where the user put
// each one (ADR 0060). Editors call `prepare` right before their ImGui::Begin and `record` right
// after it; everything else (viewport selection, restoring a rect onto a still-connected monitor,
// persisting) is handled here on top of the ImGui multi-viewport backend.

#include "projects/fps-editor/asset-window-prefs.hpp"
#include "projects/fps-editor/viewport-backend.hpp"

#include <imgui.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fps::editor {

class AssetWindowHost {
  public:
    // Connects the host to the viewport backend; without a backend every editor stays a panel
    // in the main window (headless tests, platforms without secondary windows).
    void attach(ViewportBackend *backend, AssetWindowPrefs prefs) {
        backend_ = backend;
        prefs_ = std::move(prefs);
        ++epoch_;
    }
    bool separate() const {
        return backend_ && prefs_.mode == AssetEditorHostMode::SeparateWindow;
    }
    const AssetWindowPrefs &prefs() const {
        return prefs_;
    }
    // Switching the mode re-places every open editor on its next frame.
    void setMode(AssetEditorHostMode mode) {
        if (prefs_.mode == mode)
            return;
        prefs_.mode = mode;
        ++epoch_;
        dirty_ = true;
    }
    // Per frame: caches the desktop monitor list for placement.
    void beginFrame() {
        if (!backend_)
            return;
        if (monitorRefreshCountdown_-- > 0)
            return;
        monitorRefreshCountdown_ = 120;
        monitors_.clear();
        for (const auto &monitor : backend_->window().monitors())
            monitors_.push_back({static_cast<float>(monitor.workX),
                                 static_cast<float>(monitor.workY),
                                 static_cast<float>(monitor.workWidth),
                                 static_cast<float>(monitor.workHeight), monitor.primary});
    }
    bool takeDirty() {
        return std::exchange(dirty_, false);
    }

    // Call immediately before ImGui::Begin of the editor window `key`. `defaultSize` is used the
    // first time; `dockedPosition` is where a panel in the main window appears.
    void prepare(std::string_view key, ImVec2 defaultSize, ImVec2 dockedPosition) {
        ImGuiViewport *main = ImGui::GetMainViewport();
        int &applied = applied_[std::string(key)];
        const bool place = applied != epoch_;
        applied = epoch_;
        if (!separate()) {
            // A panel never leaves the main window by being dragged past its edge.
            ImGui::SetNextWindowViewport(main->ID);
            if (place) {
                const ImVec2 size{std::min(defaultSize.x, std::max(main->Size.x - 80, 360.f)),
                                  std::min(defaultSize.y, std::max(main->Size.y - 110, 240.f))};
                ImGui::SetNextWindowPos(dockedPosition, ImGuiCond_Always);
                ImGui::SetNextWindowSize(size, ImGuiCond_Always);
            }
            return;
        }
        // Free-standing top-level OS window: never merged back into the main viewport, no
        // parent, so it can be moved to another monitor, minimized and reached with Alt+Tab.
        ImGuiWindowClass windowClass;
        windowClass.ParentViewportId = 0;
        windowClass.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoAutoMerge;
        ImGui::SetNextWindowClass(&windowClass);
        if (place) {
            const EditorRect rect =
                placeAssetWindow(prefs_.find(key), monitors_, defaultSize.x, defaultSize.y);
            const ImVec2 position = backend_->toImGui({rect.x, rect.y});
            ImGui::SetNextWindowPos(position, ImGuiCond_Always);
            ImGui::SetNextWindowSize({rect.width, rect.height}, ImGuiCond_Always);
        }
    }

    // Call right after ImGui::Begin (also when it returned false) while the window is current.
    void record(std::string_view key) {
        if (!separate())
            return;
        const ImGuiViewport *viewport = ImGui::GetWindowViewport();
        if (!viewport || viewport->ID == ImGui::GetMainViewport()->ID ||
            (viewport->Flags & ImGuiViewportFlags_IsMinimized) != 0 || viewport->Size.x <= 0 ||
            viewport->Size.y <= 0)
            return;
        const ImVec2 desktop = backend_->toDesktop(viewport->Pos);
        if (prefs_.remember(key, {desktop.x, desktop.y, viewport->Size.x, viewport->Size.y}))
            dirty_ = true;
    }

    // Drops the stored position of an editor whose file was removed; harmless otherwise.
    void forget(std::string_view key) {
        applied_.erase(std::string(key));
    }

  private:
    ViewportBackend *backend_ = nullptr;
    AssetWindowPrefs prefs_;
    std::vector<DesktopMonitor> monitors_;
    std::unordered_map<std::string, int> applied_;
    int epoch_ = 1;
    int monitorRefreshCountdown_ = 0;
    bool dirty_ = false;
};

inline AssetWindowHost &assetWindows() {
    static AssetWindowHost host;
    return host;
}

enum class CloseChoice { None, Save, Discard, Cancel };

// Modal shown inside the asset editor's own window (so it appears on the right monitor) when the
// user closes an editor that has unsaved changes. Call every frame while `pending`; the result is
// None until the user decides, after which `pending` is cleared.
inline CloseChoice drawCloseChangesPrompt(bool &pending, std::string_view assetName, bool canSave) {
    if (!pending)
        return CloseChoice::None;
    constexpr const char *popup = "Unsaved Changes##close-prompt";
    if (!ImGui::IsPopupOpen(popup))
        ImGui::OpenPopup(popup);
    const ImVec2 position = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    ImGui::SetNextWindowPos({position.x + size.x * .5f, position.y + size.y * .5f},
                            ImGuiCond_Appearing, {.5f, .5f});
    CloseChoice choice = CloseChoice::None;
    if (ImGui::BeginPopupModal(
            popup, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::Text("%.*s has unsaved changes.", static_cast<int>(assetName.size()),
                    assetName.data());
        ImGui::Spacing();
        ImGui::BeginDisabled(!canSave);
        if (ImGui::Button("Save and Close", {130, 0}))
            choice = CloseChoice::Save;
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Discard", {90, 0}))
            choice = CloseChoice::Discard;
        ImGui::SameLine();
        if (ImGui::Button("Cancel", {90, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape))
            choice = CloseChoice::Cancel;
        if (!canSave) {
            ImGui::Spacing();
            ImGui::TextDisabled("Fix the problems listed in the editor to save.");
        }
        if (choice != CloseChoice::None)
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (choice != CloseChoice::None)
        pending = false;
    return choice;
}

} // namespace fps::editor
