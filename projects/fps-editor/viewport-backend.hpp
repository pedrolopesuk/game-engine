#pragma once

// Dear ImGui multi-viewport backend on top of the engine's own abstractions (ADR 0060): the
// platform side creates genuine OS windows through platform::Window, the renderer side draws each
// viewport's draw data into a UI-only swapchain through renderer::Renderer. No SDL or Vulkan
// types appear here; ImGui's official SDL/Vulkan backends are not used.
//
// Coordinates. ImGui multi-viewport coordinates are desktop coordinates. The editor lays its main
// window out from (0, 0), so ImGui space is "desktop minus the main window's client origin": the
// main viewport always sits at (0, 0) and a secondary window is reported at its desktop position
// minus that origin. When the main window moves the origin changes and every secondary viewport
// re-reads its position, so secondary windows stay where they are on screen.

#include "engine/platform/window.hpp"
#include "engine/renderer/renderer.hpp"

#include <imgui.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fps::editor {

// Converts ImGui draw data into engine UI geometry in NDC of the viewport the data was built for
// (DisplayPos/DisplaySize), clipping every triangle to its command's clip rectangle so scrolling
// panels stay inside their bounds without GPU scissor state. Vertex colors are converted from
// sRGB to linear because the swapchain encodes linear output back to sRGB.
void convertDrawData(const ImDrawData &drawData, std::vector<renderer::UiVertex> &vertices,
                     std::vector<std::uint32_t> &indices);

class ViewportBackend {
  public:
    // Installs the ImGui platform/renderer viewport callbacks and the backend flags. Call after
    // ImGui::CreateContext() and before the first NewFrame(); at most one backend exists.
    ViewportBackend(platform::Window &window, renderer::Renderer &renderer);
    ~ViewportBackend();
    ViewportBackend(const ViewportBackend &) = delete;
    ViewportBackend &operator=(const ViewportBackend &) = delete;

    // Before ImGui::NewFrame(): refreshes the origin, monitors, DPI, and feeds io.MousePos,
    // io.MouseDown and the hovered viewport. The pointer is polled in desktop space so a drag that
    // leaves a window keeps working; a button pressed over another application is ignored.
    void beginFrame(ImGuiIO &io);
    // Route every window event here; window events of secondary windows become ImGui viewport
    // requests (move/resize/close). Returns true when the event belonged to a secondary window.
    bool handleEvent(const platform::WindowEvent &event);
    // After ImGui::Render(): creates, moves, resizes and destroys platform windows, then draws
    // each secondary viewport.
    void renderPlatformWindows();
    // Destroys every secondary window; call before the renderer or ImGui context is destroyed.
    void shutdown();

    ImVec2 origin() const {
        return origin_;
    }
    ImVec2 toDesktop(ImVec2 point) const {
        return {point.x + origin_.x, point.y + origin_.y};
    }
    ImVec2 toImGui(ImVec2 desktop) const {
        return {desktop.x - origin_.x, desktop.y - origin_.y};
    }
    // The window the pointer was over when beginFrame last polled it (nullopt: another app).
    std::optional<platform::WindowId> hoveredWindow() const {
        return hovered_;
    }
    platform::Window &window() {
        return window_;
    }
    // Number of live secondary OS windows owned by ImGui viewports.
    std::size_t secondaryWindows() const {
        return secondaryCount_;
    }
    // Frames presented on secondary windows since startup.
    std::uint64_t presentedFrames() const {
        return presentedFrames_;
    }
    // First error raised by a viewport callback (window or swapchain creation), cleared on read.
    std::string takeError();

  private:
    struct ViewportData {
        platform::WindowId window = 0;
        renderer::Renderer::UiViewportId renderer = 0;
        bool transparent = false;
        bool focusable = true;
    };
    struct Callbacks;
    friend struct Callbacks;

    platform::Window &window_;
    renderer::Renderer &renderer_;
    ImVec2 origin_{0, 0};
    bool originKnown_ = false;
    std::uint32_t buttonsOwned_ = 0;
    bool capturing_ = false;
    std::optional<platform::WindowId> hovered_;
    std::size_t secondaryCount_ = 0;
    std::uint64_t presentedFrames_ = 0;
    std::string error_;
    std::vector<renderer::UiVertex> vertices_;
    std::vector<std::uint32_t> indices_;
    bool shutdown_ = false;
};

} // namespace fps::editor
