#include "projects/fps-editor/viewport-backend.hpp"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <exception>

namespace fps::editor {

void convertDrawData(const ImDrawData &drawData, std::vector<renderer::UiVertex> &vertices,
                     std::vector<std::uint32_t> &indices) {
    vertices.clear();
    indices.clear();
    const float width = std::max(drawData.DisplaySize.x, 1.f);
    const float height = std::max(drawData.DisplaySize.y, 1.f);
    const float originX = drawData.DisplayPos.x;
    const float originY = drawData.DisplayPos.y;
    for (int list = 0; list < drawData.CmdListsCount; ++list) {
        const ImDrawList &commandList = *drawData.CmdLists[list];
        const auto convert = [&](const ImDrawVert &vertex) {
            const auto color = vertex.col;
            // ImGui colors are sRGB; the swapchain encodes linear fragment output back to sRGB.
            const auto linear = [](unsigned channel) {
                const float value = static_cast<float>(channel) / 255;
                return value <= .04045f ? value / 12.92f : std::pow((value + .055f) / 1.055f, 2.4f);
            };
            return renderer::UiVertex{(vertex.pos.x - originX) / width * 2 - 1,
                                      (vertex.pos.y - originY) / height * 2 - 1,
                                      vertex.uv.x,
                                      vertex.uv.y,
                                      linear(color & 0xFF),
                                      linear((color >> 8) & 0xFF),
                                      linear((color >> 16) & 0xFF),
                                      static_cast<float>((color >> 24) & 0xFF) / 255};
        };
        for (const auto &command : commandList.CmdBuffer) {
            if (command.UserCallback) {
                if (command.UserCallback != ImDrawCallback_ResetRenderState) {
                    command.UserCallback(&commandList, &command);
                }
                continue;
            }
            const float bounds[]{(command.ClipRect.x - originX) / width * 2 - 1,
                                 (command.ClipRect.y - originY) / height * 2 - 1,
                                 (command.ClipRect.z - originX) / width * 2 - 1,
                                 (command.ClipRect.w - originY) / height * 2 - 1};
            for (unsigned element = 0; element + 2 < command.ElemCount; element += 3) {
                // A triangle clipped by four planes has at most seven vertices.
                std::array<renderer::UiVertex, 8> polygon{};
                std::size_t polygonSize = 3;
                for (unsigned corner = 0; corner < 3; ++corner) {
                    polygon[corner] =
                        convert(commandList.VtxBuffer[command.VtxOffset +
                                                      commandList.IdxBuffer[command.IdxOffset +
                                                                            element + corner]]);
                }
                for (int edge = 0; edge < 4 && polygonSize != 0; ++edge) {
                    std::array<renderer::UiVertex, 8> clipped{};
                    std::size_t clippedSize = 0;
                    const auto distance = [&](const renderer::UiVertex &vertex) {
                        const float coordinate = edge % 2 == 0 ? vertex.x : vertex.y;
                        return edge < 2 ? coordinate - bounds[edge] : bounds[edge] - coordinate;
                    };
                    auto previous = polygon[polygonSize - 1];
                    float previousDistance = distance(previous);
                    for (std::size_t point = 0; point < polygonSize; ++point) {
                        const auto &current = polygon[point];
                        const float currentDistance = distance(current);
                        if ((previousDistance >= 0) != (currentDistance >= 0)) {
                            const float t = previousDistance / (previousDistance - currentDistance);
                            const auto mix = [t](float a, float b) { return a + (b - a) * t; };
                            clipped[clippedSize++] = {
                                mix(previous.x, current.x), mix(previous.y, current.y),
                                mix(previous.u, current.u), mix(previous.v, current.v),
                                mix(previous.r, current.r), mix(previous.g, current.g),
                                mix(previous.b, current.b), mix(previous.a, current.a)};
                        }
                        if (currentDistance >= 0) {
                            clipped[clippedSize++] = current;
                        }
                        previous = current;
                        previousDistance = currentDistance;
                    }
                    polygon = clipped;
                    polygonSize = clippedSize;
                }
                if (polygonSize < 3) {
                    continue;
                }
                const auto base = static_cast<std::uint32_t>(vertices.size());
                for (std::size_t point = 0; point < polygonSize; ++point) {
                    vertices.push_back(polygon[point]);
                }
                for (std::uint32_t corner = 1; corner + 1 < polygonSize; ++corner) {
                    indices.insert(indices.end(), {base, base + corner, base + corner + 1});
                }
            }
        }
    }
}

namespace {
ViewportBackend *activeBackend = nullptr;
} // namespace

struct ViewportBackend::Callbacks {
    static ViewportData *data(ImGuiViewport *viewport) {
        return static_cast<ViewportData *>(viewport->PlatformUserData);
    }
    static bool isMain(const ImGuiViewport *viewport) {
        return viewport->ID == ImGui::GetMainViewport()->ID;
    }
    static platform::WindowId windowOf(const ImGuiViewport *viewport) {
        if (isMain(viewport))
            return platform::mainWindowId;
        const auto *self = static_cast<const ViewportData *>(viewport->PlatformUserData);
        return self ? self->window : platform::mainWindowId;
    }
    static void remember(const std::string &message) {
        if (activeBackend && activeBackend->error_.empty())
            activeBackend->error_ = message;
    }
    static int round(float value) {
        return static_cast<int>(std::lround(value));
    }

    static void createWindow(ImGuiViewport *viewport) {
        auto *self = activeBackend;
        auto *entry = new ViewportData;
        viewport->PlatformUserData = entry;
        try {
            platform::SecondaryWindowConfig config;
            config.decorated = (viewport->Flags & ImGuiViewportFlags_NoDecoration) == 0;
            config.taskbarIcon = (viewport->Flags & ImGuiViewportFlags_NoTaskBarIcon) == 0;
            config.alwaysOnTop = (viewport->Flags & ImGuiViewportFlags_TopMost) != 0;
            config.focusOnShow = (viewport->Flags & ImGuiViewportFlags_NoFocusOnAppearing) == 0;
            config.ownedByMain = viewport->ParentViewportId != 0;
            const ImVec2 desktop = self->toDesktop(viewport->Pos);
            config.hasPosition = true;
            config.x = round(desktop.x);
            config.y = round(desktop.y);
            config.width = std::max(1, round(viewport->Size.x));
            config.height = std::max(1, round(viewport->Size.y));
            config.showOnCreate = false;
            entry->window = self->window_.createWindow(config);
            // Popups/tooltips (ImGuiViewportFlags_NoFocusOnClick) must never take keyboard focus:
            // hovering or clicking a combo dropdown would otherwise deactivate its editor window
            // and the title bar would flicker between active and inactive.
            entry->focusable = (viewport->Flags & ImGuiViewportFlags_NoFocusOnClick) == 0;
            if (!entry->focusable)
                self->window_.setWindowFocusable(entry->window, false);
            viewport->PlatformHandle =
                reinterpret_cast<void *>(static_cast<std::uintptr_t>(entry->window));
            ++self->secondaryCount_;
        } catch (const std::exception &error) {
            remember(std::string("Could not create an editor window: ") + error.what());
        }
    }
    static void destroyWindow(ImGuiViewport *viewport) {
        auto *self = activeBackend;
        if (auto *entry = data(viewport)) {
            if (entry->window != 0 && self) {
                self->window_.destroyWindow(entry->window);
                if (self->secondaryCount_ > 0)
                    --self->secondaryCount_;
            }
            delete entry;
        }
        viewport->PlatformUserData = nullptr;
        viewport->PlatformHandle = nullptr;
    }
    static void showWindow(ImGuiViewport *viewport) {
        if (const auto *entry = data(viewport); entry && entry->window != 0)
            activeBackend->window_.showWindow(
                entry->window, (viewport->Flags & ImGuiViewportFlags_NoFocusOnAppearing) == 0);
    }
    static void setWindowPos(ImGuiViewport *viewport, ImVec2 position) {
        if (const auto *entry = data(viewport); entry && entry->window != 0) {
            const ImVec2 desktop = activeBackend->toDesktop(position);
            activeBackend->window_.setWindowPosition(entry->window, round(desktop.x),
                                                     round(desktop.y));
        }
    }
    static ImVec2 getWindowPos(ImGuiViewport *viewport) {
        // The main viewport is the origin of ImGui space by construction.
        if (isMain(viewport))
            return {0, 0};
        const auto *entry = data(viewport);
        if (!entry || entry->window == 0)
            return viewport->Pos;
        const auto [x, y] = activeBackend->window_.windowPosition(entry->window);
        return activeBackend->toImGui({static_cast<float>(x), static_cast<float>(y)});
    }
    static void setWindowSize(ImGuiViewport *viewport, ImVec2 size) {
        if (const auto *entry = data(viewport); entry && entry->window != 0)
            activeBackend->window_.setWindowSize(entry->window, round(size.x), round(size.y));
    }
    static ImVec2 getWindowSize(ImGuiViewport *viewport) {
        const auto id = windowOf(viewport);
        const auto [width, height] = activeBackend->window_.windowSize(id);
        return {static_cast<float>(width), static_cast<float>(height)};
    }
    static void setWindowFocus(ImGuiViewport *viewport) {
        activeBackend->window_.focusWindow(windowOf(viewport));
    }
    static bool getWindowFocus(ImGuiViewport *viewport) {
        return activeBackend->window_.windowFocused(windowOf(viewport));
    }
    static bool getWindowMinimized(ImGuiViewport *viewport) {
        return activeBackend->window_.windowMinimized(windowOf(viewport));
    }
    static void setWindowTitle(ImGuiViewport *viewport, const char *title) {
        activeBackend->window_.setWindowTitle(windowOf(viewport), title ? title : "");
    }
    static void setWindowAlpha(ImGuiViewport *viewport, float alpha) {
        if (!isMain(viewport))
            activeBackend->window_.setWindowOpacity(windowOf(viewport), alpha);
    }
    static void updateWindow(ImGuiViewport *viewport) {
        auto *entry = data(viewport);
        if (!entry || entry->window == 0)
            return;
        const bool transparent = (viewport->Flags & ImGuiViewportFlags_NoInputs) != 0;
        if (transparent != entry->transparent) {
            entry->transparent = transparent;
            activeBackend->window_.setWindowInputTransparent(entry->window, transparent);
        }
        // ImGui may flag a viewport NoFocusOnClick after creation (e.g. a combo popup that just
        // became its own platform window); keep the OS focusable state in sync so it never steals
        // activation from the window that owns the dropdown.
        const bool focusable = (viewport->Flags & ImGuiViewportFlags_NoFocusOnClick) == 0;
        if (focusable != entry->focusable) {
            entry->focusable = focusable;
            activeBackend->window_.setWindowFocusable(entry->window, focusable);
        }
    }
    static float getWindowDpiScale(ImGuiViewport *viewport) {
        // The main layout is authored at 1x; secondary windows follow their monitor so text
        // stays a readable size when a window moves to a high-DPI display.
        if (isMain(viewport))
            return 1.f;
        return activeBackend->window_.windowDisplayScale(windowOf(viewport));
    }
    static void rendererCreateWindow(ImGuiViewport *viewport) {
        auto *entry = data(viewport);
        if (!entry || entry->window == 0)
            return;
        try {
            entry->renderer = activeBackend->renderer_.createUiViewport(entry->window);
            viewport->RendererUserData = entry;
        } catch (const std::exception &error) {
            entry->renderer = 0;
            viewport->RendererUserData = entry;
            remember(std::string("Could not create a window swapchain: ") + error.what());
        }
    }
    static void rendererDestroyWindow(ImGuiViewport *viewport) {
        if (auto *entry = data(viewport)) {
            if (entry->renderer != 0) {
                try {
                    activeBackend->renderer_.destroyUiViewport(entry->renderer);
                } catch (const std::exception &error) {
                    remember(std::string("Could not destroy a window swapchain: ") + error.what());
                }
                entry->renderer = 0;
            }
        }
        viewport->RendererUserData = nullptr;
    }
    static void rendererSetWindowSize(ImGuiViewport *, ImVec2) {
        // The renderer notices the new surface extent on its next frame.
    }
    static void rendererRenderWindow(ImGuiViewport *viewport, void *) {
        auto *self = activeBackend;
        const auto *entry = data(viewport);
        if (!entry || entry->renderer == 0 || !viewport->DrawData)
            return;
        convertDrawData(*viewport->DrawData, self->vertices_, self->indices_);
        try {
            if (self->renderer_.renderUiViewport(entry->renderer, self->vertices_, self->indices_))
                ++self->presentedFrames_;
        } catch (const std::exception &error) {
            remember(std::string("Editor window render failed: ") + error.what());
        }
    }
};

ViewportBackend::ViewportBackend(platform::Window &window, renderer::Renderer &renderer)
    : window_(window), renderer_(renderer) {
    activeBackend = this;
    ImGuiIO &io = ImGui::GetIO();
    io.BackendFlags |= ImGuiBackendFlags_PlatformHasViewports |
                       ImGuiBackendFlags_RendererHasViewports |
                       ImGuiBackendFlags_HasMouseHoveredViewport;
    ImGuiPlatformIO &platformIo = ImGui::GetPlatformIO();
    platformIo.Platform_CreateWindow = &Callbacks::createWindow;
    platformIo.Platform_DestroyWindow = &Callbacks::destroyWindow;
    platformIo.Platform_ShowWindow = &Callbacks::showWindow;
    platformIo.Platform_SetWindowPos = &Callbacks::setWindowPos;
    platformIo.Platform_GetWindowPos = &Callbacks::getWindowPos;
    platformIo.Platform_SetWindowSize = &Callbacks::setWindowSize;
    platformIo.Platform_GetWindowSize = &Callbacks::getWindowSize;
    platformIo.Platform_SetWindowFocus = &Callbacks::setWindowFocus;
    platformIo.Platform_GetWindowFocus = &Callbacks::getWindowFocus;
    platformIo.Platform_GetWindowMinimized = &Callbacks::getWindowMinimized;
    platformIo.Platform_SetWindowTitle = &Callbacks::setWindowTitle;
    platformIo.Platform_SetWindowAlpha = &Callbacks::setWindowAlpha;
    platformIo.Platform_UpdateWindow = &Callbacks::updateWindow;
    platformIo.Platform_GetWindowDpiScale = &Callbacks::getWindowDpiScale;
    platformIo.Renderer_CreateWindow = &Callbacks::rendererCreateWindow;
    platformIo.Renderer_DestroyWindow = &Callbacks::rendererDestroyWindow;
    platformIo.Renderer_SetWindowSize = &Callbacks::rendererSetWindowSize;
    platformIo.Renderer_RenderWindow = &Callbacks::rendererRenderWindow;
    // The main viewport is the application's own window; ImGui requires it to carry a platform
    // handle (never a valid secondary window id, which start at 1 and are SDL window ids).
    ImGui::GetMainViewport()->PlatformHandle =
        reinterpret_cast<void *>(static_cast<std::uintptr_t>(0x4D41494Eu));
}

ViewportBackend::~ViewportBackend() {
    shutdown();
    if (activeBackend == this)
        activeBackend = nullptr;
    if (!ImGui::GetCurrentContext())
        return;
    ImGuiPlatformIO &platformIo = ImGui::GetPlatformIO();
    platformIo.Platform_CreateWindow = nullptr;
    platformIo.Platform_DestroyWindow = nullptr;
    platformIo.Platform_ShowWindow = nullptr;
    platformIo.Platform_SetWindowPos = nullptr;
    platformIo.Platform_GetWindowPos = nullptr;
    platformIo.Platform_SetWindowSize = nullptr;
    platformIo.Platform_GetWindowSize = nullptr;
    platformIo.Platform_SetWindowFocus = nullptr;
    platformIo.Platform_GetWindowFocus = nullptr;
    platformIo.Platform_GetWindowMinimized = nullptr;
    platformIo.Platform_SetWindowTitle = nullptr;
    platformIo.Platform_SetWindowAlpha = nullptr;
    platformIo.Platform_UpdateWindow = nullptr;
    platformIo.Platform_GetWindowDpiScale = nullptr;
    platformIo.Renderer_CreateWindow = nullptr;
    platformIo.Renderer_DestroyWindow = nullptr;
    platformIo.Renderer_SetWindowSize = nullptr;
    platformIo.Renderer_RenderWindow = nullptr;
}

void ViewportBackend::shutdown() {
    if (shutdown_)
        return;
    shutdown_ = true;
    if (capturing_) {
        window_.capturePointer(false);
        capturing_ = false;
    }
    if (ImGui::GetCurrentContext())
        ImGui::DestroyPlatformWindows();
}

std::string ViewportBackend::takeError() {
    return std::exchange(error_, {});
}

void ViewportBackend::beginFrame(ImGuiIO &io) {
    ImGuiPlatformIO &platformIo = ImGui::GetPlatformIO();
    // Origin of ImGui space: the main window's client area on the desktop.
    const auto [originX, originY] = window_.windowPosition(platform::mainWindowId);
    const ImVec2 newOrigin{static_cast<float>(originX), static_cast<float>(originY)};
    const bool moved = originKnown_ && (newOrigin.x != origin_.x || newOrigin.y != origin_.y);
    origin_ = newOrigin;
    originKnown_ = true;
    if (moved) {
        // Secondary windows keep their desktop position: re-read it in the new frame.
        for (ImGuiViewport *viewport : platformIo.Viewports)
            if (viewport->ID != ImGui::GetMainViewport()->ID && viewport->PlatformWindowCreated)
                viewport->PlatformRequestMove = true;
    }

    // Monitors in ImGui space (used to keep popups and tooltips on one monitor).
    platformIo.Monitors.resize(0);
    for (const auto &monitor : window_.monitors()) {
        ImGuiPlatformMonitor entry;
        entry.MainPos = toImGui({static_cast<float>(monitor.x), static_cast<float>(monitor.y)});
        entry.MainSize = {static_cast<float>(monitor.width), static_cast<float>(monitor.height)};
        entry.WorkPos =
            toImGui({static_cast<float>(monitor.workX), static_cast<float>(monitor.workY)});
        entry.WorkSize = {static_cast<float>(monitor.workWidth),
                          static_cast<float>(monitor.workHeight)};
        entry.DpiScale = monitor.contentScale;
        platformIo.Monitors.push_back(entry);
    }

    // Pointer in desktop space. A button counts only when it went down over one of our windows;
    // while one is held the OS keeps reporting the pointer outside every window (drags).
    const platform::PointerState pointer = window_.pointerState();
    const bool over = pointer.hovered.has_value();
    hovered_ = pointer.hovered;
    constexpr std::array<std::uint32_t, 3> bits{platform::pointerLeft, platform::pointerRight,
                                                platform::pointerMiddle};
    for (const auto bit : bits) {
        if ((pointer.buttons & bit) == 0)
            buttonsOwned_ &= ~bit;
        else if (over)
            buttonsOwned_ |= bit;
    }
    const std::uint32_t held = pointer.buttons & buttonsOwned_;
    if ((held != 0) != capturing_) {
        capturing_ = held != 0;
        window_.capturePointer(capturing_);
    }
    if (over || held != 0)
        io.MousePos = toImGui({pointer.x, pointer.y});
    else
        io.MousePos = {-FLT_MAX, -FLT_MAX};
    for (std::size_t i = 0; i < bits.size(); ++i)
        io.MouseDown[i] = (held & bits[i]) != 0;

    ImGuiID hovered = 0;
    if (over) {
        if (*pointer.hovered == platform::mainWindowId) {
            hovered = ImGui::GetMainViewport()->ID;
        } else if (auto *viewport = ImGui::FindViewportByPlatformHandle(
                       reinterpret_cast<void *>(static_cast<std::uintptr_t>(*pointer.hovered)))) {
            hovered = viewport->ID;
        }
    }
    io.AddMouseViewportEvent(hovered);
}

bool ViewportBackend::handleEvent(const platform::WindowEvent &event) {
    if (event.window == platform::mainWindowId)
        return false;
    ImGuiViewport *viewport = ImGui::FindViewportByPlatformHandle(
        reinterpret_cast<void *>(static_cast<std::uintptr_t>(event.window)));
    if (!viewport)
        return true;
    switch (event.type) {
    case platform::WindowEventType::CloseRequested:
        viewport->PlatformRequestClose = true;
        break;
    case platform::WindowEventType::Resized:
        viewport->PlatformRequestResize = true;
        break;
    case platform::WindowEventType::Moved:
        viewport->PlatformRequestMove = true;
        break;
    default:
        break;
    }
    return true;
}

void ViewportBackend::renderPlatformWindows() {
    if (!(ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable))
        return;
    ImGui::UpdatePlatformWindows();
    ImGui::RenderPlatformWindowsDefault();
}

} // namespace fps::editor
