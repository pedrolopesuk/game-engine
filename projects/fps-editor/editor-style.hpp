#pragma once

// Editor visual system: design tokens, fonts, monochrome icon set and the small set of chrome
// primitives (tool buttons, panel headers, sections, property rows, dock tabs, status items) that
// main.cpp composes. Colors and metrics live here only; panels never hard-code their own.

#include "projects/fps-editor/details-categories.hpp"
#include "projects/fps-editor/drag-field-input.hpp"
#include "projects/fps-editor/lucide-icons.hpp"
#include "projects/fps-editor/studio-theme.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <numbers>
#include <string>
#include <string_view>

namespace fps::editor::ui {

namespace color {
// Studio palette (studio-theme.hpp tokens), surfaces from the gap between areas to raised fields.
inline studio::Palette current = studio::dark();
inline ImU32 field = studio::pack(current.fieldText);
inline ImU32 background = studio::pack(current.header);
inline ImU32 panel = studio::pack(current.area);
inline ImU32 panelRaised = studio::pack(current.toolRow);
inline ImU32 border = studio::pack(current.windowGap);
inline ImU32 separator = studio::pack(current.outline);
// Title bar, menu bar and toolbars share one surface so the top reads as a single band.
inline ImU32 toolbar = background;
inline ImU32 popup = IM_COL32(36, 36, 36, 255);
inline ImU32 scrollGrab = IM_COL32(90, 90, 90, 255);
inline ImU32 icon = studio::pack(current.textSecondary);
// Interaction states.
inline ImU32 hover = studio::pack(current.hover);
inline ImU32 pressed = studio::pack(current.pressed);
inline ImU32 active = studio::pack(current.fieldNumber);
inline ImU32 selected = studio::pack(current.selection);
inline ImU32 selectedHover = studio::pack(current.accent);
// Text hierarchy.
inline ImU32 textPrimary = studio::pack(current.text);
inline ImU32 textSecondary = studio::pack(current.textSecondary);
inline ImU32 textTertiary = studio::pack(current.textDisabled);
inline ImU32 textDisabled = IM_COL32(110, 110, 110, 255);
// Active object highlight (outliner / viewport outline).
inline ImU32 activeObject = studio::pack(current.activeObject);
inline ImU32 selectedObject = studio::pack(current.selectedObject);
// Semantic colors; used only for state, never for decoration.
inline ImU32 accent = studio::pack(current.accent);
constexpr ImU32 success = IM_COL32(74, 190, 110, 255);
constexpr ImU32 warning = IM_COL32(241, 194, 27, 255);
constexpr ImU32 error = IM_COL32(250, 77, 86, 255);
// Transform axes, shared by the gizmo and vector property fields.
constexpr ImU32 axisX = IM_COL32(226, 76, 72, 255);
constexpr ImU32 axisY = IM_COL32(104, 196, 84, 255);
constexpr ImU32 axisZ = IM_COL32(70, 140, 240, 255);

// Re-derives every surface and text color from a palette (theme switch). Call applyTheme()
// afterwards to refresh ImGui's style colors.
inline void setPalette(const studio::Palette &p) {
    current = p;
    field = studio::pack(p.fieldText);
    background = studio::pack(p.header);
    panel = studio::pack(p.area);
    panelRaised = studio::pack(p.toolRow);
    border = studio::pack(p.windowGap);
    separator = studio::pack(p.outline);
    toolbar = background;
    icon = studio::pack(p.textSecondary);
    hover = studio::pack(p.hover);
    pressed = studio::pack(p.pressed);
    active = studio::pack(p.fieldNumber);
    selected = studio::pack(p.selection);
    selectedHover = studio::pack(p.accent);
    textPrimary = studio::pack(p.text);
    textSecondary = studio::pack(p.textSecondary);
    textTertiary = studio::pack(p.textDisabled);
    textDisabled = studio::pack(p.textDisabled);
    activeObject = studio::pack(p.activeObject);
    selectedObject = studio::pack(p.selectedObject);
    accent = studio::pack(p.accent);
    popup = studio::pack(p.windowGap);
    scrollGrab = studio::pack(p.hover);
}

inline ImVec4 vec(ImU32 value) {
    return ImGui::ColorConvertU32ToFloat4(value);
}
} // namespace color

namespace metric {
constexpr float fontSize = studio::metrics::fontPixels;
constexpr float smallFontSize = studio::metrics::smallFontPixels;
constexpr float iconSize = 14;
constexpr float toolButton = 26;
constexpr float railButton = 28;
// Matches EditorLayout::viewportToolbarHeight so panel headers line up with the viewport bar.
constexpr float panelHeader = 28;
constexpr float sectionHeader = 22;
constexpr float dockTab = 26;
constexpr float buttonGap = 2;
constexpr float groupGap = 10;
// Soft corner radius for controls; panels and docked windows stay square.
constexpr float rounding = studio::metrics::fieldRounding;
} // namespace metric

struct Fonts {
    ImFont *regular = nullptr;
    ImFont *strong = nullptr;
    ImFont *caption = nullptr;
    // Segoe Fluent Icons (or MDL2 Assets); null when neither system font is installed.
    ImFont *icons = nullptr;
    // Lucide icon subset (ISC); preferred over the system icon font when present.
    ImFont *lucide = nullptr;
};

inline Fonts &fonts() {
    static Fonts value;
    return value;
}

// Uses the installed Windows UI family (Segoe UI) without redistributing a font asset; falls back
// to the embedded ImGui font for every role when it is missing.
inline void loadFonts(ImGuiIO &io, const std::filesystem::path &fontDirectory,
                      const std::filesystem::path &bodyFont = {},
                      const std::filesystem::path &lucideFont = {}) {
    auto &result = fonts();
    if (!lucideFont.empty() && std::filesystem::exists(lucideFont)) {
        static ImVector<ImWchar> ranges;
        ImFontGlyphRangesBuilder builder;
        for (const auto cp : lucide::codepoints)
            builder.AddChar(static_cast<ImWchar>(cp));
        builder.BuildRanges(&ranges);
        result.lucide = io.Fonts->AddFontFromFileTTF(
            lucideFont.string().c_str(), 24.f * metric::iconSize / 14.f, nullptr, ranges.Data);
    }
    const auto load = [&](const char *file, float size) -> ImFont * {
        const auto path = fontDirectory / file;
        // Segoe UI's ascent reserves room above caps, so text sits ~1 px low in a line box;
        // lift glyphs so text is optically centred in fields, rows and headers.
        ImFontConfig config;
        config.GlyphOffset.y = -1;
        return std::filesystem::exists(path)
                   ? io.Fonts->AddFontFromFileTTF(path.string().c_str(), size, &config)
                   : nullptr;
    };
    static constexpr ImWchar iconRange[]{0xE000, 0xF8FF, 0};
    for (const char *file : {"SegoeIcons.ttf", "segmdl2.ttf"}) {
        const auto path = fontDirectory / file;
        if (!result.icons && std::filesystem::exists(path))
            result.icons = io.Fonts->AddFontFromFileTTF(path.string().c_str(), metric::iconSize,
                                                        nullptr, iconRange);
    }
    // Body text is Inter when shipped beside the editor (compact 13 px), else Segoe UI.
    const bool hasBody = !bodyFont.empty() && std::filesystem::exists(bodyFont);
    ImFontConfig bodyConfig;
    bodyConfig.GlyphOffset.y = 0;
    result.regular = hasBody ? io.Fonts->AddFontFromFileTTF(bodyFont.string().c_str(),
                                                            metric::fontSize, &bodyConfig)
                             : load("segoeui.ttf", metric::fontSize);
    if (!result.regular) {
        ImFontConfig config;
        config.SizePixels = metric::fontSize;
        result.regular = io.Fonts->AddFontDefault(&config);
        io.FontDefault = result.regular;
        result.strong = result.regular;
        result.caption = result.regular;
        return;
    }
    // The icon font is loaded first; text must not default to it.
    io.FontDefault = result.regular;
    result.strong = load("seguisb.ttf", metric::fontSize);
    result.caption = hasBody ? io.Fonts->AddFontFromFileTTF(bodyFont.string().c_str(),
                                                            metric::smallFontSize, &bodyConfig)
                             : load("segoeui.ttf", metric::smallFontSize);
    if (!result.strong)
        result.strong = result.regular;
    if (!result.caption)
        result.caption = result.regular;
}

inline void applyTheme() {
    ImGui::StyleColorsDark();
    auto &style = ImGui::GetStyle();
    style.WindowBorderSize = 0;
    style.WindowPadding = {8, 6};
    // Chrome rows are thinner than ImGui's 32 px default minimum; keep them at layout height.
    style.WindowMinSize = {1, 1};
    style.FramePadding = {6, 3};
    style.CellPadding = {6, 3};
    style.ItemSpacing = {6, 3};
    style.ItemInnerSpacing = {6, 4};
    style.IndentSpacing = 14;
    style.ScrollbarSize = 9;
    style.GrabMinSize = 10;
    // Panels have no ImGui borders; the editor draws one shared 1 px separator per seam.
    style.WindowBorderSize = 0;
    style.ChildBorderSize = 0;
    style.PopupBorderSize = 1;
    style.TabBarBorderSize = 1;
    style.FrameBorderSize = 0;
    style.WindowRounding = 0;
    style.ChildRounding = 0;
    style.FrameRounding = metric::rounding;
    style.PopupRounding = studio::metrics::panelRounding;
    style.ScrollbarRounding = 6;
    style.GrabRounding = 2;
    style.TabRounding = metric::rounding;
    style.SeparatorTextBorderSize = 1;
    style.DisabledAlpha = .45f;
    style.WindowMenuButtonPosition = ImGuiDir_None;

    using color::vec;
    auto *colors = style.Colors;
    colors[ImGuiCol_Text] = vec(color::textPrimary);
    colors[ImGuiCol_TextDisabled] = vec(color::textTertiary);
    colors[ImGuiCol_WindowBg] = vec(color::panel);
    colors[ImGuiCol_ChildBg] = {0, 0, 0, 0};
    colors[ImGuiCol_PopupBg] = vec(color::popup);
    colors[ImGuiCol_MenuBarBg] = vec(color::background);
    colors[ImGuiCol_Border] = vec(color::border);
    colors[ImGuiCol_BorderShadow] = {0, 0, 0, 0};
    colors[ImGuiCol_FrameBg] = vec(color::field);
    colors[ImGuiCol_FrameBgHovered] = vec(color::hover);
    colors[ImGuiCol_FrameBgActive] = vec(color::pressed);
    colors[ImGuiCol_TitleBg] = vec(color::background);
    colors[ImGuiCol_TitleBgActive] = vec(color::background);
    colors[ImGuiCol_TitleBgCollapsed] = vec(color::background);
    colors[ImGuiCol_ScrollbarBg] = {0, 0, 0, 0};
    colors[ImGuiCol_ScrollbarGrab] = vec(color::scrollGrab);
    colors[ImGuiCol_ScrollbarGrabHovered] = vec(color::pressed);
    colors[ImGuiCol_ScrollbarGrabActive] = vec(color::accent);
    colors[ImGuiCol_CheckMark] = vec(color::accent);
    colors[ImGuiCol_SliderGrab] = vec(color::accent);
    colors[ImGuiCol_SliderGrabActive] = vec(color::accent);
    colors[ImGuiCol_Button] = vec(color::panelRaised);
    colors[ImGuiCol_ButtonHovered] = vec(color::hover);
    colors[ImGuiCol_ButtonActive] = vec(color::pressed);
    colors[ImGuiCol_Header] = vec(color::selected);
    colors[ImGuiCol_HeaderHovered] = vec(color::hover);
    colors[ImGuiCol_HeaderActive] = vec(color::selectedHover);
    colors[ImGuiCol_Separator] = vec(color::separator);
    colors[ImGuiCol_SeparatorHovered] = vec(color::accent);
    colors[ImGuiCol_SeparatorActive] = vec(color::accent);
    colors[ImGuiCol_ResizeGrip] = {0, 0, 0, 0};
    colors[ImGuiCol_ResizeGripHovered] = {0, 0, 0, 0};
    colors[ImGuiCol_ResizeGripActive] = {0, 0, 0, 0};
    colors[ImGuiCol_Tab] = vec(color::background);
    colors[ImGuiCol_TabHovered] = vec(color::hover);
    colors[ImGuiCol_TabSelected] = vec(color::panel);
    colors[ImGuiCol_TableHeaderBg] = vec(color::background);
    colors[ImGuiCol_TableBorderStrong] = vec(color::border);
    colors[ImGuiCol_TableBorderLight] = vec(color::separator);
    colors[ImGuiCol_TableRowBg] = {0, 0, 0, 0};
    colors[ImGuiCol_TableRowBgAlt] = {0, 0, 0, .10f};
    colors[ImGuiCol_TextSelectedBg] = vec((color::accent & 0x00FFFFFFu) | 0x80000000u);
    colors[ImGuiCol_DragDropTarget] = vec(color::accent);
    colors[ImGuiCol_NavCursor] = vec(color::accent);
    colors[ImGuiCol_ModalWindowDimBg] = {0, 0, 0, .55f};
}

// Applies the current disabled alpha so custom-drawn chrome dims with ImGui::BeginDisabled.
inline ImU32 tone(ImU32 value) {
    return ImGui::GetColorU32(value);
}

enum class Icon {
    Select,
    Move,
    Rotate,
    Scale,
    Play,
    Pause,
    Stop,
    Save,
    Reload,
    Undo,
    Redo,
    AddActor,
    Snap,
    World,
    Local,
    Collision,
    Frame,
    ChevronRight,
    ChevronDown,
    ChevronUp,
    Primitive,
    Mesh,
    Folder,
    NewFolder,
    Document,
    Image,
    Scene,
    Check,
    // Vector-only icons (no icon-font glyph): drawn by detail::drawVectorIcon.
    NavMesh,
    NavBake,
    NavRoute,
    SurfaceSnap,
    // Lucide-only icons (Studio design system).
    Eye,
    EyeOff,
    Lock,
    Unlock,
    Camera,
    Grip,
    Sun,
    Light,
    Cube,
    Layers,
    Settings,
    Palette,
    Wrench,
    Sliders,
    Orbit,
    ZoomIn,
    Hand,
    Video,
    Grid,
    Search,
    Close,
    Brain,
    Bot,
    Workflow,
    Terminal,
    FolderOpen,
    Activity,
    Mountain,
    Code,
    Tag,
    Audio,
    Layout,
    List,
    Box,
    Cursor,
    Dots,
};

namespace detail {
inline void arrowHead(ImDrawList *draw, ImVec2 base, ImVec2 direction, float size, ImU32 col) {
    const ImVec2 normal{-direction.y, direction.x};
    draw->AddTriangleFilled({base.x + direction.x * size, base.y + direction.y * size},
                            {base.x + normal.x * size * .8f, base.y + normal.y * size * .8f},
                            {base.x - normal.x * size * .8f, base.y - normal.y * size * .8f}, col);
}

inline void arcArrow(ImDrawList *draw, ImVec2 center, float radius, float from, float to,
                     ImU32 col) {
    draw->PathArcTo(center, radius, from, to, 18);
    draw->PathStroke(col, 0, 1.5f);
    const float sign = to > from ? 1.f : -1.f;
    arrowHead(draw, {center.x + std::cos(to) * radius, center.y + std::sin(to) * radius},
              {-std::sin(to) * sign, std::cos(to) * sign}, 3.5f, col);
}

inline void turnArrow(ImDrawList *draw, ImVec2 c, float side, ImU32 col) {
    // A U-turn: arc on one side, a returning stem and an arrowhead pointing back across.
    const float pi = std::numbers::pi_v<float>;
    draw->PathArcTo({c.x + side, c.y + 1}, 4.5f, side > 0 ? -pi * .5f : pi * 1.5f,
                    side > 0 ? pi * .5f : pi * .5f, 14);
    draw->PathStroke(col, 0, 1.5f);
    draw->AddLine({c.x + side, c.y - 3.5f}, {c.x - side * 3, c.y - 3.5f}, col, 1.5f);
    draw->AddLine({c.x + side, c.y + 5.5f}, {c.x - side * 4, c.y + 5.5f}, col, 1.5f);
    arrowHead(draw, {c.x - side * 3, c.y - 3.5f}, {-side, 0}, 3.5f, col);
}
} // namespace detail

namespace detail {
// Stroke fallback used only when no Windows icon font is installed.
inline void drawVectorIcon(ImDrawList *draw, Icon icon, ImVec2 c, ImU32 col) {
    const float pi = std::numbers::pi_v<float>;
    const auto at = [c](float x, float y) { return ImVec2{c.x + x, c.y + y}; };
    switch (icon) {
    case Icon::Select: {
        const ImVec2 cursor[]{at(-4, -7),     at(-4, 5),   at(-1, 2.5f),  at(1.5f, 7.5f),
                              at(3.5f, 6.5f), at(1, 1.5f), at(4.5f, 1.5f)};
        draw->AddPolyline(cursor, static_cast<int>(std::size(cursor)), col, ImDrawFlags_Closed,
                          1.4f);
        break;
    }
    case Icon::Move:
        draw->AddLine(at(-5, 0), at(5, 0), col, 1.5f);
        draw->AddLine(at(0, -5), at(0, 5), col, 1.5f);
        detail::arrowHead(draw, at(5, 0), {1, 0}, 3, col);
        detail::arrowHead(draw, at(-5, 0), {-1, 0}, 3, col);
        detail::arrowHead(draw, at(0, 5), {0, 1}, 3, col);
        detail::arrowHead(draw, at(0, -5), {0, -1}, 3, col);
        break;
    case Icon::Rotate:
        detail::arcArrow(draw, c, 6, -pi * .5f, pi * 1.05f, col);
        break;
    case Icon::Scale:
        draw->AddRect(at(-6.5f, 1.5f), at(-1.5f, 6.5f), col, 0, 0, 1.4f);
        draw->AddLine(at(-1.5f, 1.5f), at(4, -4), col, 1.5f);
        detail::arrowHead(draw, at(4, -4), {.7071f, -.7071f}, 3.5f, col);
        draw->AddRect(at(-6.5f, -6.5f), at(6.5f, 6.5f), col & 0x60ffffff, 0, 0, 1);
        break;
    case Icon::Play:
        draw->AddTriangleFilled(at(-4, -6), at(-4, 6), at(6, 0), col);
        break;
    case Icon::Pause:
        draw->AddRectFilled(at(-5, -6), at(-1.5f, 6), col);
        draw->AddRectFilled(at(1.5f, -6), at(5, 6), col);
        break;
    case Icon::Stop:
        draw->AddRectFilled(at(-5, -5), at(5, 5), col);
        break;
    case Icon::Save:
        draw->AddRect(at(-6.5f, -6.5f), at(6.5f, 6.5f), col, 0, 0, 1.4f);
        draw->AddRectFilled(at(-3.5f, -6.5f), at(3, -2.5f), col);
        draw->AddRect(at(-4, 1), at(4, 6.5f), col, 0, 0, 1.2f);
        break;
    case Icon::Reload:
        detail::arcArrow(draw, c, 6, pi + .45f, pi * 2 - .35f, col);
        detail::arcArrow(draw, c, 6, .45f, pi - .35f, col);
        break;
    case Icon::Undo:
        detail::turnArrow(draw, c, 1, col);
        break;
    case Icon::Redo:
        detail::turnArrow(draw, c, -1, col);
        break;
    case Icon::AddActor:
        draw->AddRect(at(-7, -3), at(3, 7), col, 0, 0, 1.4f);
        draw->AddLine(at(1.5f, -4.5f), at(7.5f, -4.5f), col, 1.6f);
        draw->AddLine(at(4.5f, -7.5f), at(4.5f, -1.5f), col, 1.6f);
        break;
    case Icon::Snap:
        draw->AddRect(at(-6.5f, -6.5f), at(6.5f, 6.5f), col, 0, 0, 1.2f);
        draw->AddLine(at(-2, -6.5f), at(-2, 6.5f), col, 1);
        draw->AddLine(at(2, -6.5f), at(2, 6.5f), col, 1);
        draw->AddLine(at(-6.5f, -2), at(6.5f, -2), col, 1);
        draw->AddLine(at(-6.5f, 2), at(6.5f, 2), col, 1);
        break;
    case Icon::World:
        draw->AddCircle(c, 6.5f, col, 24, 1.3f);
        draw->AddEllipse(c, {2.8f, 6.5f}, col, 0, 18, 1.1f);
        draw->AddLine(at(-6.5f, 0), at(6.5f, 0), col, 1.1f);
        break;
    case Icon::Local:
        draw->AddLine(at(-5, 5), at(-5, -4), col, 1.5f);
        draw->AddLine(at(-5, 5), at(4, 5), col, 1.5f);
        detail::arrowHead(draw, at(-5, -4), {0, -1}, 3, col);
        detail::arrowHead(draw, at(4, 5), {1, 0}, 3, col);
        draw->AddRectFilled(at(-1, -1), at(3, 3), col);
        break;
    case Icon::NavMesh: {
        // Walkable triangle mesh.
        const ImVec2 outer[]{at(-7, 5), at(-1, -6), at(7, 5)};
        draw->AddPolyline(outer, 3, col, ImDrawFlags_Closed, 1.3f);
        draw->AddLine(at(-4, -0.5f), at(3, -0.5f), col, 1.1f);
        draw->AddLine(at(-4, -0.5f), at(0, 5), col, 1.1f);
        draw->AddLine(at(3, -0.5f), at(0, 5), col, 1.1f);
        break;
    }
    case Icon::NavBake: {
        // Mesh triangle with a refresh arc: rebuild navigation.
        const ImVec2 tri[]{at(-4, 3.5f), at(0, -3), at(4, 3.5f)};
        draw->AddPolyline(tri, 3, col, ImDrawFlags_Closed, 1.2f);
        detail::arcArrow(draw, c, 7, -pi * .2f, pi * 1.2f, col);
        break;
    }
    case Icon::NavRoute: {
        // Path with start and end markers.
        const ImVec2 path[]{at(-6, 5), at(-2, -1), at(2, 3), at(6, -5)};
        draw->AddPolyline(path, 4, col, 0, 1.4f);
        draw->AddCircleFilled(at(-6, 5), 2.2f, col);
        draw->AddCircle(at(6, -5), 2.4f, col, 0, 1.3f);
        break;
    }
    case Icon::SurfaceSnap:
        // Box with a down arrow resting on a ground line: place on surface.
        draw->AddLine(at(-7, 6), at(7, 6), col, 1.4f);
        draw->AddRect(at(-3.5f, -0.5f), at(3.5f, 5), col, 0, 0, 1.2f);
        draw->AddLine(at(0, -7), at(0, -3), col, 1.2f);
        detail::arrowHead(draw, at(0, -3.5f), {0, 1}, 2.5f, col);
        break;
    case Icon::Collision:
        draw->AddRect(at(-6.5f, -3), at(3, 6.5f), col, 0, 0, 1.2f);
        draw->AddRect(at(-3, -6.5f), at(6.5f, 3), col, 0, 0, 1.2f);
        draw->AddLine(at(-6.5f, -3), at(-3, -6.5f), col, 1.2f);
        draw->AddLine(at(3, -3), at(6.5f, -6.5f), col, 1.2f);
        draw->AddLine(at(3, 6.5f), at(6.5f, 3), col, 1.2f);
        draw->AddLine(at(-6.5f, 6.5f), at(-3, 3), col, 1.2f);
        break;
    case Icon::Frame:
        for (const float sx : {-1.f, 1.f}) {
            for (const float sy : {-1.f, 1.f}) {
                draw->AddLine(at(sx * 7, sy * 7), at(sx * 3, sy * 7), col, 1.4f);
                draw->AddLine(at(sx * 7, sy * 7), at(sx * 7, sy * 3), col, 1.4f);
            }
        }
        draw->AddCircleFilled(c, 2.2f, col);
        break;
    case Icon::ChevronRight: {
        const ImVec2 points[]{at(-1.5f, -3.5f), at(2, 0), at(-1.5f, 3.5f)};
        draw->AddPolyline(points, 3, col, 0, 1.4f);
        break;
    }
    case Icon::ChevronDown: {
        const ImVec2 points[]{at(-3.5f, -1.5f), at(0, 2), at(3.5f, -1.5f)};
        draw->AddPolyline(points, 3, col, 0, 1.4f);
        break;
    }
    case Icon::ChevronUp: {
        const ImVec2 points[]{at(-3.5f, 1.5f), at(0, -2), at(3.5f, 1.5f)};
        draw->AddPolyline(points, 3, col, 0, 1.4f);
        break;
    }
    case Icon::Primitive:
        draw->AddRect(at(-4, -2), at(2, 4), col, 0, 0, 1.1f);
        draw->AddLine(at(-4, -2), at(-2, -4), col, 1.1f);
        draw->AddLine(at(2, -2), at(4, -4), col, 1.1f);
        draw->AddLine(at(2, 4), at(4, 2), col, 1.1f);
        draw->AddLine(at(-2, -4), at(4, -4), col, 1.1f);
        draw->AddLine(at(4, -4), at(4, 2), col, 1.1f);
        break;
    case Icon::Mesh:
        draw->AddTriangle(at(0, -4.5f), at(-4.5f, 4), at(4.5f, 4), col, 1.1f);
        draw->AddLine(at(0, -4.5f), at(0, 4), col, 1.1f);
        break;
    default: // content-browser glyphs have no stroke fallback; a neutral box keeps layout
        draw->AddRect(at(-5, -5), at(5, 5), col, 2, 0, 1.2f);
        break;
    }
}

} // namespace detail

// Segoe Fluent Icons code points: the system icon set Windows' own shell and tools use.
inline unsigned int iconGlyph(Icon icon) {
    switch (icon) {
    case Icon::Select:
        return 0xE8B0;
    case Icon::Move:
        return 0xE7C2;
    case Icon::Rotate:
        return 0xE7AD;
    case Icon::Scale:
        return 0xE740;
    case Icon::Play:
        return 0xF5B0;
    case Icon::Pause:
        return 0xF8AE;
    case Icon::Stop:
        return 0xE73B;
    case Icon::Save:
        return 0xE74E;
    case Icon::Reload:
        return 0xE72C;
    case Icon::Undo:
        return 0xE7A7;
    case Icon::Redo:
        return 0xE7A6;
    case Icon::AddActor:
        return 0xE710;
    case Icon::Snap:
        return 0xE80A;
    case Icon::World:
        return 0xE774;
    case Icon::Local:
        return 0xF158;
    case Icon::Collision:
        return 0xE8B3;
    case Icon::Frame:
        return 0xE9A6;
    case Icon::ChevronRight:
        return 0xE76C;
    case Icon::ChevronDown:
        return 0xE70D;
    case Icon::ChevronUp:
        return 0xE70E;
    case Icon::Primitive:
        return 0xF158;
    case Icon::Mesh:
        return 0xE81E;
    case Icon::Folder:
        return 0xE8B7;
    case Icon::NewFolder:
        return 0xE8F4;
    case Icon::Document:
        return 0xE8A5;
    case Icon::Image:
        return 0xE91B;
    case Icon::Scene:
        return 0xE909;
    case Icon::Check:
        return 0xE73E;
    case Icon::NavMesh:
    case Icon::NavBake:
    case Icon::NavRoute:
    case Icon::SurfaceSnap:
        return 0;
    }
    return 0;
}

// Lucide glyph for an icon, or null when the icon only exists in the legacy set.
inline const char *lucideGlyph(Icon icon) {
    namespace l = lucide;
    switch (icon) {
    case Icon::Select:
        return l::MousePointer2;
    case Icon::Move:
        return l::Move3D;
    case Icon::Rotate:
        return l::Rotate3D;
    case Icon::Scale:
        return l::Scale3D;
    case Icon::Play:
        return l::Play;
    case Icon::Pause:
        return l::Pause;
    case Icon::Stop:
        return l::Square;
    case Icon::Save:
        return l::Save;
    case Icon::Reload:
        return l::RefreshCw;
    case Icon::Undo:
        return l::Undo2;
    case Icon::Redo:
        return l::Redo2;
    case Icon::AddActor:
        return l::Plus;
    case Icon::Snap:
        return l::Magnet;
    case Icon::World:
        return l::Globe;
    case Icon::Local:
        return l::Box;
    case Icon::Collision:
        return l::Cuboid;
    case Icon::Frame:
        return l::Focus;
    case Icon::ChevronRight:
        return l::ChevronRight;
    case Icon::ChevronDown:
        return l::ChevronDown;
    case Icon::ChevronUp:
        return l::ChevronUp;
    case Icon::Primitive:
        return l::Box;
    case Icon::Mesh:
        return l::Shapes;
    case Icon::Folder:
        return l::Folder;
    case Icon::NewFolder:
        return l::FolderOpen;
    case Icon::Document:
        return l::File;
    case Icon::Image:
        return l::Image;
    case Icon::Scene:
        return l::MountainSnow;
    case Icon::Check:
        return l::Check;
    case Icon::Eye:
        return l::Eye;
    case Icon::EyeOff:
        return l::EyeOff;
    case Icon::Lock:
        return l::Lock;
    case Icon::Unlock:
        return l::LockOpen;
    case Icon::Camera:
        return l::Camera;
    case Icon::Grip:
        return l::GripVertical;
    case Icon::Sun:
        return l::Sun;
    case Icon::Light:
        return l::Lightbulb;
    case Icon::Cube:
        return l::Box;
    case Icon::Layers:
        return l::Layers;
    case Icon::Settings:
        return l::Settings2;
    case Icon::Palette:
        return l::Palette;
    case Icon::Wrench:
        return l::Wrench;
    case Icon::Sliders:
        return l::SlidersHorizontal;
    case Icon::Orbit:
        return l::Orbit;
    case Icon::ZoomIn:
        return l::ZoomIn;
    case Icon::Hand:
        return l::Hand;
    case Icon::Video:
        return l::Video;
    case Icon::Grid:
        return l::Grid3x3;
    case Icon::Search:
        return l::Search;
    case Icon::Close:
        return l::X;
    case Icon::Brain:
        return l::Brain;
    case Icon::Bot:
        return l::Bot;
    case Icon::Workflow:
        return l::Workflow;
    case Icon::Terminal:
        return l::Terminal;
    case Icon::FolderOpen:
        return l::FolderOpen;
    case Icon::Activity:
        return l::Activity;
    case Icon::Mountain:
        return l::MountainSnow;
    case Icon::Code:
        return l::CodeXml;
    case Icon::Tag:
        return l::Tag;
    case Icon::Audio:
        return l::Volume2;
    case Icon::Layout:
        return l::PanelsTopLeft;
    case Icon::List:
        return l::ListTree;
    case Icon::Box:
        return l::Boxes;
    case Icon::Cursor:
        return l::Crosshair;
    case Icon::Dots:
        return l::Ellipsis;
    default:
        return nullptr;
    }
}

// Draws an icon centered on `c` at `size` px.
inline void drawIcon(ImDrawList *draw, Icon icon, ImVec2 c, ImU32 col,
                     float size = metric::iconSize) {
    if (fonts().lucide) {
        if (const char *text = lucideGlyph(icon)) {
            ImFont *lf = fonts().lucide;
            const unsigned int cp = (static_cast<unsigned char>(text[0]) & 0x0Fu) << 12 |
                                    (static_cast<unsigned char>(text[1]) & 0x3Fu) << 6 |
                                    (static_cast<unsigned char>(text[2]) & 0x3Fu);
            const ImFontGlyph *ink = lf->FindGlyph(static_cast<ImWchar>(cp));
            const float sc = size / lf->FontSize;
            const ImVec2 ic =
                ink ? ImVec2{(ink->X0 + ink->X1) * .5f * sc, (ink->Y0 + ink->Y1) * .5f * sc}
                    : ImVec2{size * .5f, size * .5f};
            draw->AddText(lf, size, {std::round(c.x - ic.x), std::round(c.y - ic.y)}, col, text);
            return;
        }
    }
    ImFont *font = fonts().icons;
    const unsigned int glyph = iconGlyph(icon); // private-use BMP code point: 3 UTF-8 bytes
    if (!font || glyph == 0) {
        detail::drawVectorIcon(draw, icon, c, col);
        return;
    }
    const char text[4]{static_cast<char>(0xE0 | (glyph >> 12)),
                       static_cast<char>(0x80 | ((glyph >> 6) & 0x3F)),
                       static_cast<char>(0x80 | (glyph & 0x3F)), 0};
    // Center on the glyph's ink box, not its advance/line box, so every icon is optically centered.
    const ImFontGlyph *ink = font->FindGlyph(static_cast<ImWchar>(glyph));
    const float scale = size / font->FontSize;
    const ImVec2 inkCenter =
        ink ? ImVec2{(ink->X0 + ink->X1) * .5f * scale, (ink->Y0 + ink->Y1) * .5f * scale}
            : ImVec2{size * .5f, size * .5f};
    draw->AddText(font, size, {std::round(c.x - inkCenter.x), std::round(c.y - inkCenter.y)}, col,
                  text);
}

struct ToolButton {
    const char *id = "";
    Icon icon = Icon::Select;
    const char *tooltip = nullptr;
    bool active = false;
    ImVec2 size{metric::toolButton, metric::toolButton};
    ImU32 iconColor = color::icon;
    ImU32 activeIconColor = color::accent;
    ImU32 activeFill = color::active;
    float iconSize = metric::iconSize;
};

// Flat icon command: no frame at rest, a soft rounded fill on hover/press, and when its state is
// on a raised fill with a tinted icon. Tooltips show even when disabled so shortcuts stay
// discoverable.
inline bool toolButton(const ToolButton &button) {
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(button.id, button.size);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    const ImVec2 end{origin.x + button.size.x, origin.y + button.size.y};
    auto *draw = ImGui::GetWindowDrawList();
    if (button.active || held || hovered) {
        const ImU32 fill = held ? color::pressed : button.active ? button.activeFill : color::hover;
        draw->AddRectFilled(origin, end, tone(fill), metric::rounding);
    }
    const ImU32 iconColor = button.active ? button.activeIconColor
                            : hovered     ? color::textPrimary
                                          : button.iconColor;
    drawIcon(draw, button.icon, {origin.x + button.size.x * .5f, origin.y + button.size.y * .5f},
             tone(iconColor), button.iconSize);
    if (button.tooltip &&
        ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", button.tooltip);
    return clicked;
}

// A 1 px vertical divider between toolbar groups.
inline void toolbarSeparator(float height) {
    ImGui::SameLine(0, metric::groupGap * .5f);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::Dummy({1, height});
    const float inset = height * .2f;
    ImGui::GetWindowDrawList()->AddLine({origin.x + .5f, origin.y + inset},
                                        {origin.x + .5f, origin.y + height - inset},
                                        color::separator);
    ImGui::SameLine(0, metric::groupGap * .5f);
}

// Draws 1 px seams on the current window's edges. Each seam between two panels is owned by exactly
// one of them, so neighbours never double up or leave half-pixel gaps. Call just before End().
inline void panelEdges(bool top, bool right, bool bottom, bool left) {
    const ImVec2 min = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    const ImVec2 max{min.x + size.x, min.y + size.y};
    auto *draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(min, max, false);
    if (top)
        draw->AddRectFilled(min, {max.x, min.y + 1}, color::border);
    if (right)
        draw->AddRectFilled({max.x - 1, min.y}, max, color::border);
    if (bottom)
        draw->AddRectFilled({min.x, max.y - 1}, max, color::border);
    if (left)
        draw->AddRectFilled(min, {min.x + 1, max.y}, color::border);
    draw->PopClipRect();
}

// Editor-type switcher shown at the left of an area header (icon + chevron opening a menu).
struct AreaTypeMenu {
    Icon icon = Icon::Layout;
    const char *const *items = nullptr;
    int count = 0;
    int current = 0;
};

// Draws a fixed title strip across the top of the current window and leaves the cursor below it.
// `topInset` leaves room for an ImGui title bar above the strip (separate asset editor windows).
// With a `menu`, the strip starts with the area's editor-type dropdown; returns the chosen index
// (or -1).
inline int panelHeader(const char *title, const char *meta, float topInset = 0,
                       const AreaTypeMenu *menu = nullptr) {
    ImVec2 position = ImGui::GetWindowPos();
    position.y += topInset;
    const float width = ImGui::GetWindowWidth();
    auto *draw = ImGui::GetWindowDrawList();
    int chosen = -1;
    float textLeft = 12;
    draw->PushClipRect(position, {position.x + width, position.y + metric::panelHeader}, false);
    draw->AddRectFilled(position, {position.x + width, position.y + metric::panelHeader},
                        color::toolbar); // one band with the viewport bar
    draw->AddRectFilled({position.x, position.y + metric::panelHeader - 1},
                        {position.x + width, position.y + metric::panelHeader}, color::border);
    draw->PopClipRect();
    if (menu) {
        const ImVec2 size{40, metric::panelHeader - 6};
        ImGui::SetCursorScreenPos({position.x + 4, position.y + 3});
        ImGui::PushID(title);
        const bool open = ImGui::InvisibleButton("##area-type", size);
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            draw->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), color::hover,
                                metric::rounding);
        drawIcon(draw, menu->icon, {position.x + 15, position.y + metric::panelHeader * .5f},
                 color::textPrimary, 14);
        drawIcon(draw, Icon::ChevronDown, {position.x + 31, position.y + metric::panelHeader * .5f},
                 color::textSecondary, 10);
        ImGui::SetItemTooltip("Editor type");
        if (open)
            ImGui::OpenPopup("##area-type-menu");
        if (ImGui::BeginPopup("##area-type-menu")) {
            for (int i = 0; i < menu->count; ++i)
                if (ImGui::Selectable(menu->items[i], i == menu->current))
                    chosen = i;
            ImGui::EndPopup();
        }
        ImGui::PopID();
        textLeft = 48;
    }
    draw->PushClipRect(position, {position.x + width, position.y + metric::panelHeader}, false);
    const float textY = position.y + (metric::panelHeader - fonts().strong->FontSize) * .5f;
    draw->AddText(fonts().strong, fonts().strong->FontSize, {position.x + textLeft, textY},
                  color::textPrimary, title);
    if (meta && *meta) {
        const float titleWidth =
            fonts().strong->CalcTextSizeA(fonts().strong->FontSize, 1e6f, 0, title).x;
        draw->AddText(fonts().caption, fonts().caption->FontSize,
                      {position.x + textLeft + titleWidth + 8, textY + 1.5f}, color::textTertiary,
                      meta);
    }
    draw->PopClipRect();
    ImGui::SetCursorScreenPos(
        {position.x + ImGui::GetStyle().WindowPadding.x, position.y + metric::panelHeader + 8});
    return chosen;
}

struct DetailFilter {
    int category = DetailAll;
    bool enabled = false; // only while the Details panel shows a scene (not a Blueprint)
};
inline DetailFilter &detailFilter() {
    static DetailFilter filter;
    return filter;
}

// Full-bleed collapsible category header (Transform, Rendering, ...). State persists per id.
inline bool section(const char *label, bool defaultOpen = true) {
    if (detailFilter().enabled && !sectionVisible(detailFilter().category, sectionCategory(label)))
        return false;
    bool *open = ImGui::GetStateStorage()->GetBoolRef(ImGui::GetID(label), defaultOpen);
    const auto &style = ImGui::GetStyle();
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    const float left = cursor.x - style.WindowPadding.x;
    const float right = cursor.x + ImGui::GetContentRegionAvail().x + style.WindowPadding.x;
    ImGui::PushID(label);
    // No item spacing after the header: collapsed sections stack flush, separated only by the
    // 1 px seam each header draws on its top edge.
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {style.ItemSpacing.x, 0});
    if (ImGui::InvisibleButton("##section",
                               {ImGui::GetContentRegionAvail().x, metric::sectionHeader}))
        *open = !*open;
    ImGui::PopStyleVar();
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    auto *draw = ImGui::GetWindowDrawList();
    // Intersect with the window clip so scrolled headers never paint outside their panel.
    draw->PushClipRect({left, cursor.y}, {right, cursor.y + metric::sectionHeader}, true);
    draw->AddRectFilled({left, cursor.y}, {right, cursor.y + metric::sectionHeader},
                        tone(hovered ? color::hover : color::panelRaised));
    draw->AddRectFilled({left, cursor.y}, {right, cursor.y + 1}, color::border);
    draw->PopClipRect();
    const float middle = cursor.y + metric::sectionHeader * .5f;
    drawIcon(draw, *open ? Icon::ChevronDown : Icon::ChevronRight, {left + 14, middle},
             tone(color::textSecondary), 10);
    draw->AddText(fonts().strong, fonts().strong->FontSize,
                  {left + 28, middle - fonts().strong->FontSize * .5f - 1},
                  tone(color::textPrimary), label);
    // Right-side grip: a 2 x 4 dot matrix.
    for (int row = 0; row < 2; ++row)
        for (int col = 0; col < 4; ++col)
            draw->AddRectFilled({right - 38 + col * 4.f, middle - 3 + row * 4.f},
                                {right - 36 + col * 4.f, middle - 1 + row * 4.f},
                                tone(color::textTertiary));
    if (*open)
        ImGui::Dummy({0, 2}); // breathing room between an open header and its first row
    return *open;
}

// Vertical icon tab strip along the left of the Details panel. Draws at `origin` (screen) for
// `height` px and updates the active category.
inline void detailTabStrip(ImVec2 origin, float height) {
    struct Tab {
        Icon icon;
        const char *tooltip;
    };
    static constexpr Tab tabs[DetailCount] = {
        {Icon::Layers, "All"},       {Icon::Cube, "Object"},    {Icon::Palette, "Render"},
        {Icon::Activity, "Physics"}, {Icon::Mountain, "World"}, {Icon::Workflow, "Gameplay"}};
    auto *draw = ImGui::GetWindowDrawList();
    const float width = studio::metrics::tabStripWidth;
    draw->AddRectFilled(origin, {origin.x + width, origin.y + height}, color::background);
    draw->AddRectFilled({origin.x + width - 1, origin.y}, {origin.x + width, origin.y + height},
                        color::border);
    ImGui::PushID("detail-tabs");
    for (int i = 0; i < DetailCount; ++i) {
        ImGui::SetCursorScreenPos({origin.x + 2, origin.y + 4 + i * (width - 2)});
        if (toolButton({.id = tabs[i].tooltip,
                        .icon = tabs[i].icon,
                        .tooltip = tabs[i].tooltip,
                        .active = detailFilter().category == i,
                        .size = {width - 4, width - 4},
                        .activeFill = color::active}))
            detailFilter().category = i;
    }
    ImGui::PopID();
}

// Left-aligned property name in the label column; the next item fills the value column.
inline void propertyLabel(const char *label, float labelWidth) {
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, color::vec(color::textSecondary));
    ImGui::TextUnformatted(label);
    ImGui::PopStyleColor();
    ImGui::SameLine(labelWidth);
    ImGui::SetNextItemWidth(-1);
}

// Property label for a field a Blueprint instance may override (ADR 0049). An overridden field's
// name is drawn in the override color with a reset arrow at the end of the label column, like
// Unreal's "Reset to Blueprint value". Returns true when the arrow was clicked.
inline bool overridableLabel(const char *label, float labelWidth, bool overridden) {
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text,
                          color::vec(overridden ? color::warning : color::textSecondary));
    ImGui::TextUnformatted(label);
    ImGui::PopStyleColor();
    bool reset = false;
    if (overridden) {
        const float size = ImGui::GetFrameHeight();
        ImGui::SameLine(std::max(labelWidth - size - 2, 0.f));
        ImGui::PushID(label);
        reset = ImGui::InvisibleButton("##reset-to-blueprint", {size, size});
        const ImVec2 min = ImGui::GetItemRectMin();
        drawIcon(ImGui::GetWindowDrawList(), Icon::Undo, {min.x + size * .5f, min.y + size * .5f},
                 ImGui::IsItemHovered() ? color::textPrimary : color::warning, 12);
        ImGui::SetItemTooltip("Reset to Blueprint value");
        ImGui::PopID();
    }
    ImGui::SameLine(labelWidth);
    ImGui::SetNextItemWidth(-1);
    return reset;
}

inline float propertyLabelWidth(float panelWidth) {
    return std::clamp(panelWidth * .36f, 88.f, 132.f);
}

// Modifier state the editor loop samples from the platform each frame. Alt is deliberately not
// forwarded to ImGui (it would toggle ImGui's menu nav layer), so fields read it from here.
struct DragFieldInput {
    bool alt = false;
};
inline DragFieldInput &dragFieldInput() {
    static DragFieldInput input;
    return input;
}

// The next numeric field (or ui::combo) shows a mixed value: the selected actors differ
// (ADR 0042). Consumed by that field.
inline bool &nextFieldMixed() {
    static bool mixed = false;
    return mixed;
}
inline void setNextFieldMixed(bool mixed) {
    nextFieldMixed() = mixed;
}
inline bool takeNextFieldMixed() {
    const bool mixed = nextFieldMixed();
    nextFieldMixed() = false;
    return mixed;
}

// Shared numeric drag field used by every editor panel: fast plain drag, Shift = precise, ImGui's
// own speed tweaks off, double-click/Ctrl+click types, Alt+click resets to `resetValue`, and a
// hover hint (appended to the field's own tooltip when given). A mixed field shows "--" until it
// is dragged or typed into.
template <typename T>
bool numericField(const char *id, ImGuiDataType type, T *value, T resetValue, float speed,
                  T minimum, T maximum, const char *format, ImGuiSliderFlags flags,
                  const char *tooltip) {
    const ImGuiIO &io = ImGui::GetIO();
    const bool mixed = takeNextFieldMixed();
    const bool bounded = maximum > minimum;
    const float effective = dragFieldSpeed(speed, static_cast<double>(minimum),
                                           static_cast<double>(maximum), io.KeyShift);
    const ImGuiID item = ImGui::GetID(id);
    // Typing needs the real format to parse; only an idle mixed field shows the placeholder.
    const char *shown = mixed && ImGui::GetActiveID() != item ? mixedValueText : format;
    const T before = *value;
    // Number fields use the raised field fill with a centred value (Studio design system).
    ImGui::PushStyleColor(ImGuiCol_FrameBg, color::vec(studio::pack(color::current.fieldNumber)));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, color::vec(studio::pack(color::current.hover)));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, color::vec(studio::pack(color::current.pressed)));
    bool changed = ImGui::DragScalar(id, type, value, effective, bounded ? &minimum : nullptr,
                                     bounded ? &maximum : nullptr, shown,
                                     flags | ImGuiSliderFlags_NoSpeedTweaks);
    ImGui::PopStyleColor(3);
    if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) {
        // Step arrows appear on hover at both ends of the field.
        const ImVec2 lo = ImGui::GetItemRectMin();
        const ImVec2 hi = ImGui::GetItemRectMax();
        const float cy = (lo.y + hi.y) * .5f;
        auto *arrows = ImGui::GetWindowDrawList();
        arrows->AddTriangleFilled({lo.x + 9, cy - 4}, {lo.x + 9, cy + 4}, {lo.x + 4, cy},
                                  color::textSecondary);
        arrows->AddTriangleFilled({hi.x - 9, cy - 4}, {hi.x - 9, cy + 4}, {hi.x - 4, cy},
                                  color::textSecondary);
    }
    if (dragFieldResetRequested(dragFieldInput().alt,
                                ImGui::IsItemHovered() &&
                                    ImGui::IsMouseClicked(ImGuiMouseButton_Left))) {
        // The press activated the field this frame (drag, or text editing on a double press);
        // release it so Alt+click is only a reset.
        if (ImGui::GetActiveID() == item)
            ImGui::ClearActiveID();
        *value = before;
        changed = false;
        // A mixed field always writes, so every selected actor takes the default.
        if (*value != resetValue || mixed) {
            *value = resetValue;
            changed = true;
        }
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip) && !ImGui::IsItemActive()) {
        if (tooltip)
            ImGui::SetTooltip("%s\n\n%s", tooltip, dragFieldHint);
        else
            ImGui::SetTooltip("%s", dragFieldHint);
    }
    return changed;
}

inline bool dragFloat(const char *id, float *value, float resetValue, float speed,
                      float minimum = 0, float maximum = 0, const char *format = "%.3f",
                      ImGuiSliderFlags flags = 0, const char *tooltip = nullptr) {
    return numericField(id, ImGuiDataType_Float, value, resetValue, speed, minimum, maximum, format,
                        flags, tooltip);
}

inline bool dragInt(const char *id, int *value, int resetValue, float speed, int minimum = 0,
                    int maximum = 0, const char *format = "%d", ImGuiSliderFlags flags = 0,
                    const char *tooltip = nullptr) {
    return numericField(id, ImGuiDataType_S32, value, resetValue, speed, minimum, maximum, format,
                        flags, tooltip);
}

// X/Y/Z drag fields with an axis-colored edge, as in engine transform editors. Alt+click resets
// the clicked axis to the matching entry of `defaults`. `mixed` (optional, three flags) marks axes
// whose value differs between the selected actors; `written` (optional, three flags) reports
// which axes were written this frame.
inline bool vectorField(const char *id, float *values, const float *defaults, float speed,
                        float minimum = 0, float maximum = 0, const char *format = "%.3f",
                        const bool *mixed = nullptr, bool *written = nullptr) {
    constexpr ImU32 axes[]{color::axisX, color::axisY, color::axisZ};
    const float gap = 4;
    const float width = (ImGui::GetContentRegionAvail().x - gap * 2) / 3;
    bool changed = false;
    ImGui::PushID(id);
    for (int axis = 0; axis < 3; ++axis) {
        if (axis != 0)
            ImGui::SameLine(0, gap);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImGui::SetNextItemWidth(width);
        ImGui::PushID(axis);
        setNextFieldMixed(mixed && mixed[axis]);
        const bool axisChanged =
            dragFloat("##axis", &values[axis], defaults[axis], speed, minimum, maximum, format);
        if (written)
            written[axis] = axisChanged;
        changed |= axisChanged;
        ImGui::PopID();
        // Stripe follows the field's rounded left edge.
        ImGui::GetWindowDrawList()->AddRectFilled(
            origin, {origin.x + 3, origin.y + ImGui::GetFrameHeight()}, tone(axes[axis]),
            metric::rounding, ImDrawFlags_RoundCornersLeft);
    }
    ImGui::PopID();
    return changed;
}

// Combo frame without ImGui's filled arrow block: a quiet chevron inside the field instead.
inline bool beginCombo(const char *id, const char *preview) {
    auto *draw = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float width = ImGui::CalcItemWidth();
    const float height = ImGui::GetFrameHeight();
    const bool open = ImGui::BeginCombo(id, preview, ImGuiComboFlags_NoArrowButton);
    drawIcon(draw, Icon::ChevronDown, {at.x + width - 14, at.y + height * .5f},
             tone(color::textSecondary), 10);
    return open;
}

inline bool combo(const char *id, int *current, const char *const items[], int count) {
    bool changed = false;
    const bool mixed = takeNextFieldMixed();
    if (beginCombo(id, mixed                               ? mixedValueText
                       : *current >= 0 && *current < count ? items[*current]
                                                           : "")) {
        for (int index = 0; index < count; ++index) {
            const bool chosen = index == *current;
            if (ImGui::Selectable(items[index], chosen) && !chosen) {
                *current = index;
                changed = true;
            }
            if (chosen)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return changed;
}

// Search field with placeholder text bound to an ImGuiTextFilter.
inline void searchField(const char *id, const char *hint, ImGuiTextFilter &filter) {
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputTextWithHint(id, hint, filter.InputBuf, IM_ARRAYSIZE(filter.InputBuf)))
        filter.Build();
}

// Flat text tab: the open tab is lifted into the panel color with soft top corners.
inline bool dockTab(const char *label, bool selected, bool emphasized) {
    const ImVec2 textSize = ImGui::CalcTextSize(label);
    const ImVec2 size{textSize.x + 28, metric::dockTab};
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(label, size);
    const bool hovered = ImGui::IsItemHovered();
    auto *draw = ImGui::GetWindowDrawList();
    // Stops 1 px short of the strip bottom so the strip separator is never painted over.
    const ImVec2 end{origin.x + size.x, origin.y + size.y - 1};
    if (selected || hovered)
        draw->AddRectFilled({origin.x, origin.y + 3}, end, selected ? color::panel : color::hover,
                            4, ImDrawFlags_RoundCornersTop);
    const ImU32 text =
        selected || emphasized || hovered ? color::textPrimary : color::textSecondary;
    draw->AddText({origin.x + 14, origin.y + (size.y - textSize.y) * .5f - 1}, text, label);
    return clicked;
}

// Workspace tab: compact rounded pill; the active one carries the raised field fill.
inline bool workspaceTab(const char *label, bool selected) {
    const ImVec2 textSize = ImGui::CalcTextSize(label);
    const ImVec2 size{textSize.x + 22, 22};
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(label, size);
    const bool hovered = ImGui::IsItemHovered();
    auto *draw = ImGui::GetWindowDrawList();
    if (selected || hovered)
        draw->AddRectFilled(origin, {origin.x + size.x, origin.y + size.y},
                            selected ? color::active : color::hover, metric::rounding);
    draw->AddText({origin.x + 11, origin.y + (size.y - textSize.y) * .5f},
                  selected || hovered ? color::textPrimary : color::textSecondary, label);
    return clicked;
}

// Status bar text segment with an optional leading state dot.
inline void statusItem(const char *text, ImU32 textColor, ImU32 dot = 0) {
    if (dot) {
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const float middle = origin.y + ImGui::GetTextLineHeight() * .5f + 1;
        ImGui::GetWindowDrawList()->AddCircleFilled({origin.x + 4, middle}, 3.5f, dot);
        ImGui::Dummy({10, 1});
        ImGui::SameLine(0, 4);
    }
    ImGui::PushStyleColor(ImGuiCol_Text, color::vec(textColor));
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
}

inline void statusSeparator() {
    ImGui::SameLine(0, 10);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::Dummy({1, ImGui::GetTextLineHeight()});
    ImGui::GetWindowDrawList()->AddLine({origin.x + .5f, origin.y + 1},
                                        {origin.x + .5f, origin.y + ImGui::GetTextLineHeight()},
                                        color::separator);
    ImGui::SameLine(0, 10);
}

} // namespace fps::editor::ui
