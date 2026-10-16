#pragma once

// UI Designer window (ADR 0055): the editor's UMG Designer. Palette, hierarchy, a live canvas
// preview at selectable resolutions with move/resize handles and anchor presets, a Details
// panel generated from the widget reflection (Alt+click reset, multi-edit) and a Graph tab for
// the widget's `.fpsgraph`. The document model and all geometry math live in
// widget-designer.hpp; every edit enters the editor-wide undo timeline as a WidgetSnapshot.

#include "engine/ui/ui-runtime.hpp"
#include "engine/ui/ui-script.hpp"
#include "projects/fps-editor/asset-window-host.hpp"
#include "projects/fps-editor/editor-style.hpp"
#include "projects/fps-editor/editor-transactions.hpp"
#include "projects/fps-editor/gameplay-asset-editors.hpp"
#include "projects/fps-editor/widget-designer.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace fps::editor {

namespace st = fps::editor::ui;

// UiCanvas drawing into an ImGui window, so the preview shows the same layout the game draws.
class ImGuiUiCanvas final : public fps::ui::UiCanvas {
  public:
    ImGuiUiCanvas(ImDrawList *target, ImVec2 originPosition, float zoomFactor, ImFont *textFont)
        : draw(target), origin(originPosition), zoom(zoomFactor), font(textFont) {}

    void fillRounded(const Rect &rect, float radius, const scene::Color &color) override {
        const auto [a, b] = corners(rect);
        draw->AddRectFilled(a, b, packed(color), radius * zoom);
    }
    void ringRounded(const Rect &rect, float radius, float thickness,
                     const scene::Color &color) override {
        const float inset = thickness * zoom * .5f;
        auto [a, b] = corners(rect);
        a.x += inset;
        a.y += inset;
        b.x -= inset;
        b.y -= inset;
        draw->AddRect(a, b, packed(color), std::max(0.f, radius * zoom - inset), 0,
                      std::max(1.f, thickness * zoom));
    }
    void circle(float centerX, float centerY, float radius, const scene::Color &color) override {
        draw->AddCircleFilled(point(centerX, centerY), radius * zoom, packed(color), 24);
    }
    void line(float x0, float y0, float x1, float y1, float thickness,
              const scene::Color &color) override {
        draw->AddLine(point(x0, y0), point(x1, y1), packed(color), std::max(1.f, thickness * zoom));
    }
    void text(const std::string &value, int pixelSize, float x, float y,
              const scene::Color &color) override {
        if (value.empty())
            return;
        draw->AddText(font, static_cast<float>(pixelSize) * zoom, point(x, y), packed(color),
                      value.c_str());
    }
    void image(const std::string &texture, const Rect &rect, const scene::Color &tint) override {
        const auto [a, b] = corners(rect);
        draw->AddRectFilled(a, b, packed({tint[0], tint[1], tint[2], tint[3] * .25f}));
        draw->AddRect(a, b, packed({tint[0], tint[1], tint[2], tint[3] * .6f}));
        draw->AddText(font, 14.f * std::max(zoom, .6f), {a.x + 4, a.y + 2}, packed({1, 1, 1, .7f}),
                      texture.empty() ? "(no image)" : texture.c_str());
    }

  private:
    ImVec2 point(float x, float y) const {
        return {origin.x + x * zoom, origin.y + y * zoom};
    }
    std::pair<ImVec2, ImVec2> corners(const Rect &rect) const {
        return {point(rect.x, rect.y), point(rect.right(), rect.bottom())};
    }
    static ImU32 packed(const scene::Color &c) {
        return ImGui::ColorConvertFloat4ToU32({c[0], c[1], c[2], c[3]});
    }
    ImDrawList *draw;
    ImVec2 origin;
    float zoom;
    ImFont *font;
};

// What the designer needs from the editor.
struct DesignerServices {
    std::filesystem::path assetRoot;
    EditorTransactions *history = nullptr;
    std::string *status = nullptr;
    std::shared_ptr<fps::ui::UiFont> measureFont; // Inter, for text measurement in the preview
    ImFont *previewFont = nullptr;                // Inter at base size, for text drawing
};

struct DesignerPaletteDrop {
    fps::ui::WidgetType type;
};

class WidgetDesigner {
  public:
    WidgetDocument document;

    explicit WidgetDesigner(WidgetDocument value) : document(std::move(value)) {
        preview = std::make_unique<fps::ui::UiManager>();
        preview->setDesignMode(true);
    }

    // Preview manager and its single widget.
    std::unique_ptr<fps::ui::UiManager> preview;
    std::string previewHandle;

    // Animation timeline (ADR 0063, part 11): the selected animation, track and key, the playhead
    // and the key being dragged (-1 when none).
    int timelineAnimation = -1;
    int timelineTrack = -1;
    int timelineKey = -1;
    float timelineTime = 0;
    bool timelinePlaying = false;
    float timelineDragTime = -1;
    int timelineWidgetPick = 0;
    int timelineTrackPick = 0;

    // Canvas interaction.
    struct DragItem {
        std::string name;
        Rect start;  // layout units
        Rect parent; // layout units
    };
    DragHandle dragHandle = DragHandle::None;
    ImVec2 dragMouse{0, 0};
    std::vector<DragItem> dragItems;
    // Alignment guides shown while a move snaps to siblings (ADR 0063, part 15).
    bool alignGuides = true;
    std::vector<AlignGuide> guides;
    std::optional<WidgetSnapshot> dragBefore;
    bool dragMoved = false;
    bool snapToGrid = false;
    bool fontSet = false;
    bool styleLoaderSet = false;
    int focusFrames = 4; // keep the new window in front while the editor panels settle
    // Closed with unsaved changes: ask to save in the designer's own window (ADR 0060).
    bool closePrompt = false;
    float gridStep = 8;

    // Hierarchy.
    std::array<char, 64> renameBuffer{};
    std::string renameTarget;
    // Graph tab.
    std::string newVariableName;
    int newVariableType = 0;
    int newHandlerChoice = 0;
    std::string graphMessage;
};

// ---- Helpers --------------------------------------------------------------------------------

inline const scene::FieldMeta &noMeta() {
    static const scene::FieldMeta meta;
    return meta;
}

// Defaults of a widget type for Alt+click reset in Details.
inline const DefaultsCapture &widgetDefaults(fps::ui::WidgetType type) {
    static std::map<int, DefaultsCapture> cache;
    const auto key = static_cast<int>(type);
    auto found = cache.find(key);
    if (found == cache.end()) {
        DefaultsCapture capture;
        auto fresh = fps::ui::makeWidget(type, "defaults");
        fresh.visit(capture);
        found = cache.emplace(key, std::move(capture)).first;
    }
    return found->second;
}

// Runs `change`, and records one undo step when it altered the widget or its graph.
inline bool designerEdit(WidgetDesigner &designer, DesignerServices &services,
                         const std::function<void()> &change) {
    auto before = designer.document.snapshot();
    change();
    const auto after = designer.document.snapshot();
    if (before.asset == after.asset && before.graph == after.graph)
        return false;
    if (services.history)
        services.history->recordWidget(std::move(before));
    return true;
}

inline void refreshPreview(WidgetDesigner &designer, const ResolutionPreset &resolution) {
    auto &preview = *designer.preview;
    if (designer.previewHandle.empty() || !preview.exists(designer.previewHandle)) {
        auto stripped = designer.document.asset;
        stripped.graph.clear();
        designer.previewHandle = preview.create(stripped, "preview");
        preview.addToViewport(designer.previewHandle);
    } else {
        preview.replaceAsset(designer.previewHandle, designer.document.asset);
    }
    preview.update(0, {static_cast<float>(resolution.width), static_cast<float>(resolution.height)},
                   {});
}

inline std::optional<Rect> layoutRect(WidgetDesigner &designer, const std::string &name) {
    const auto pixels = designer.preview->widgetRect(designer.previewHandle, name);
    if (!pixels)
        return std::nullopt;
    const float scale = designer.preview->scaleOf(designer.previewHandle);
    return Rect{pixels->x / scale, pixels->y / scale, pixels->w / scale, pixels->h / scale};
}

// Nearest container (self included) with room for one more child.
inline const fps::ui::Widget *dropContainer(const fps::ui::Widget &root, std::string_view name) {
    const fps::ui::Widget *current = fps::ui::findWidget(root, name);
    while (current) {
        if (current->children.size() < fps::ui::maxChildren(current->type))
            return current;
        current = fps::ui::findParent(root, current->name);
    }
    return nullptr;
}

inline bool selectionHasCanvasChildren(WidgetDesigner &designer) {
    for (const auto &name : designer.document.selection) {
        const auto *parent = fps::ui::findParent(designer.document.asset.root, name);
        if (parent && parent->type == fps::ui::WidgetType::CanvasPanel)
            return true;
    }
    return false;
}

// ---- Palette ------------------------------------------------------------------------------

inline void drawPalette(WidgetDesigner &designer, DesignerServices &services) {
    std::string_view category;
    for (const auto &entry : palette) {
        if (category != entry.category) {
            category = entry.category;
            ImGui::Dummy({0, 4});
            ImGui::PushStyleColor(ImGuiCol_Text, st::color::vec(st::color::textTertiary));
            ImGui::TextUnformatted(entry.category);
            ImGui::PopStyleColor();
        }
        ImGui::PushID(static_cast<int>(entry.type));
        if (ImGui::Selectable(entry.label, false, ImGuiSelectableFlags_AllowDoubleClick) &&
            ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            // Double-click adds into the selected container (or the nearest one above it).
            const auto *primary = designer.document.primary();
            const auto *target =
                primary ? dropContainer(designer.document.asset.root, *primary) : nullptr;
            const auto name = target ? target->name : designer.document.asset.root.name;
            designerEdit(designer, services,
                         [&] { designer.document.addPaletteWidget(entry.type, name); });
        }
        if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
            const int type = static_cast<int>(entry.type);
            ImGui::SetDragDropPayload("FPS_UI_PALETTE", &type, sizeof(type));
            ImGui::TextUnformatted(entry.label);
            ImGui::EndDragDropSource();
        }
        ImGui::SetItemTooltip("%s\nDrag into the Hierarchy or the canvas, or double-click.",
                              entry.tooltip);
        ImGui::PopID();
    }
}

// ---- Hierarchy ----------------------------------------------------------------------------

struct HierarchyAction {
    enum class Kind { None, MoveWidget, AddPalette } kind = Kind::None;
    std::string widget; // MoveWidget: the dragged widget
    fps::ui::WidgetType type = fps::ui::WidgetType::Text;
    std::string parent;
    std::size_t index = SIZE_MAX;
};

inline void drawHierarchyNode(WidgetDesigner &designer, const fps::ui::Widget &widget,
                              const fps::ui::Widget *parent, std::size_t indexInParent,
                              HierarchyAction &action, std::string &contextTarget) {
    auto &document = designer.document;
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth |
                               ImGuiTreeNodeFlags_DefaultOpen;
    if (widget.children.empty())
        flags |= ImGuiTreeNodeFlags_Leaf;
    if (document.selected(widget.name))
        flags |= ImGuiTreeNodeFlags_Selected;
    ImGui::PushID(widget.name.c_str());
    const bool open = ImGui::TreeNodeEx("##node", flags, "%s", "");
    const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen()) {
        const bool additive = ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift;
        document.select(widget.name, additive, ImGui::GetIO().KeyCtrl);
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !document.selected(widget.name))
        document.select(widget.name);
    if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        contextTarget = widget.name;
    // Name and type on the same row.
    ImGui::SameLine(0, 0);
    ImGui::TextUnformatted(widget.name.c_str());
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, st::color::vec(st::color::textTertiary));
    ImGui::Text("[%s]", std::string(fps::ui::widgetTypeName(widget.type)).c_str());
    ImGui::PopStyleColor();

    if (parent && ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload("FPS_UI_WIDGET", widget.name.c_str(), widget.name.size() + 1);
        ImGui::TextUnformatted(widget.name.c_str());
        ImGui::EndDragDropSource();
    }
    if (ImGui::BeginDragDropTarget()) {
        const float quarter = (max.y - min.y) * .25f;
        const float mouseY = ImGui::GetIO().MousePos.y;
        enum { Before, Into, After } zone = Into;
        if (parent && mouseY < min.y + quarter)
            zone = Before;
        else if (parent && mouseY > max.y - quarter)
            zone = After;
        const bool container = fps::ui::maxChildren(widget.type) > 0;
        if (zone == Into && !container)
            zone = mouseY < (min.y + max.y) * .5f && parent ? Before : (parent ? After : Into);
        constexpr ImGuiDragDropFlags flags2 =
            ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect;
        for (const char *kind : {"FPS_UI_WIDGET", "FPS_UI_PALETTE"}) {
            const auto *payload = ImGui::AcceptDragDropPayload(kind, flags2);
            if (!payload)
                continue;
            auto *draw = ImGui::GetWindowDrawList();
            const ImU32 accent = st::color::accent;
            if (zone == Into)
                draw->AddRect(min, max, accent, 2, 0, 2);
            else
                draw->AddLine({min.x, zone == Before ? min.y : max.y},
                              {max.x, zone == Before ? min.y : max.y}, accent, 2);
            if (payload->IsDelivery()) {
                HierarchyAction pending;
                if (zone == Into) {
                    pending.parent = widget.name;
                    pending.index = SIZE_MAX;
                } else {
                    pending.parent = parent->name;
                    pending.index = zone == Before ? indexInParent : indexInParent + 1;
                }
                if (std::string_view(kind) == "FPS_UI_WIDGET") {
                    pending.kind = HierarchyAction::Kind::MoveWidget;
                    pending.widget = static_cast<const char *>(payload->Data);
                } else {
                    pending.kind = HierarchyAction::Kind::AddPalette;
                    pending.type =
                        static_cast<fps::ui::WidgetType>(*static_cast<const int *>(payload->Data));
                }
                action = pending;
            }
        }
        ImGui::EndDragDropTarget();
    }
    if (open) {
        for (std::size_t i = 0; i < widget.children.size(); ++i)
            drawHierarchyNode(designer, widget.children[i], &widget, i, action, contextTarget);
        ImGui::TreePop();
    }
    ImGui::PopID();
}

inline void drawHierarchy(WidgetDesigner &designer, DesignerServices &services) {
    HierarchyAction action;
    std::string contextTarget;
    drawHierarchyNode(designer, designer.document.asset.root, nullptr, 0, action, contextTarget);
    if (!contextTarget.empty()) {
        designer.renameTarget = contextTarget;
        ImGui::OpenPopup("hierarchy-context");
    }
    if (ImGui::BeginPopup("hierarchy-context")) {
        auto &document = designer.document;
        const bool isRoot = designer.renameTarget == document.asset.root.name;
        ImGui::TextDisabled("%s", designer.renameTarget.c_str());
        ImGui::Separator();
        if (ImGui::MenuItem("Rename...")) {
            designer.renameBuffer.fill('\0');
            std::snprintf(designer.renameBuffer.data(), designer.renameBuffer.size(), "%s",
                          designer.renameTarget.c_str());
            ImGui::CloseCurrentPopup();
            action.kind = HierarchyAction::Kind::None;
            ImGui::OpenPopup("rename-widget");
        }
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, !isRoot))
            designerEdit(designer, services, [&] { document.duplicateSelection(); });
        if (ImGui::MenuItem("Delete", "Del", false, !isRoot))
            designerEdit(designer, services, [&] { document.deleteSelection(); });
        if (ImGui::BeginMenu("Wrap With", !isRoot && document.selection.size() == 1)) {
            for (const auto type :
                 {fps::ui::WidgetType::CanvasPanel, fps::ui::WidgetType::VerticalBox,
                  fps::ui::WidgetType::HorizontalBox, fps::ui::WidgetType::Overlay,
                  fps::ui::WidgetType::Border, fps::ui::WidgetType::SizeBox})
                if (ImGui::MenuItem(std::string(fps::ui::widgetTypeName(type)).c_str()))
                    designerEdit(designer, services, [&] { document.wrapSelection(type); });
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Copy Name"))
            ImGui::SetClipboardText(designer.renameTarget.c_str());
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("rename-widget", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(260);
        const bool submitted = ImGui::InputText(
            "##rename", designer.renameBuffer.data(), designer.renameBuffer.size(),
            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        const std::string candidate(designer.renameBuffer.data());
        const bool valid =
            candidate == designer.renameTarget ||
            (!fps::ui::findWidget(designer.document.asset.root, candidate) && !candidate.empty());
        if (!valid) {
            ImGui::PushStyleColor(ImGuiCol_Text, st::color::vec(st::color::error));
            ImGui::TextUnformatted("Names must be unique letters, digits or underscores.");
            ImGui::PopStyleColor();
        }
        ImGui::BeginDisabled(!valid);
        if (ImGui::Button("Rename", {100, 0}) || (submitted && valid)) {
            const auto from = designer.renameTarget;
            designerEdit(designer, services, [&] { designer.document.rename(from, candidate); });
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", {100, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (action.kind == HierarchyAction::Kind::MoveWidget)
        designerEdit(designer, services, [&] {
            designer.document.moveWidgetTo(action.widget, action.parent, action.index);
            designer.document.select(action.widget);
        });
    else if (action.kind == HierarchyAction::Kind::AddPalette)
        designerEdit(designer, services, [&] {
            designer.document.addPaletteWidget(action.type, action.parent, action.index);
        });
}

// ---- Details --------------------------------------------------------------------------------

inline void drawAnchorPresets(WidgetDesigner &designer, DesignerServices &services,
                              const std::string &name) {
    auto &document = designer.document;
    const auto *parent = fps::ui::findParent(document.asset.root, name);
    if (!parent || parent->type != fps::ui::WidgetType::CanvasPanel)
        return;
    st::propertyLabel("Anchor Preset",
                      st::propertyLabelWidth(ImGui::GetContentRegionAvail().x) + 24);
    if (st::beginCombo("##anchor-preset", "Choose...")) {
        for (int preset = 0; preset < anchorPresetCount; ++preset)
            if (ImGui::Selectable(anchorPresetNames[preset])) {
                const auto parentRect = layoutRect(designer, parent->name);
                const auto selfRect = layoutRect(designer, name);
                if (parentRect && selfRect)
                    designerEdit(designer, services, [&] {
                        for (const auto &selected : document.selection) {
                            auto *widget = fps::ui::findWidget(document.asset.root, selected);
                            const auto *p = fps::ui::findParent(document.asset.root, selected);
                            const auto pr = p ? layoutRect(designer, p->name) : std::nullopt;
                            const auto sr = layoutRect(designer, selected);
                            if (widget && p && p->type == fps::ui::WidgetType::CanvasPanel && pr &&
                                sr)
                                applyAnchorPreset(*widget, *pr, *sr,
                                                  static_cast<AnchorPreset>(preset));
                        }
                    });
            }
        ImGui::EndCombo();
    }
}

inline void drawDetails(WidgetDesigner &designer, DesignerServices &services) {
    auto &document = designer.document;
    const auto *primaryName = document.primary();
    auto *primary = primaryName ? fps::ui::findWidget(document.asset.root, *primaryName) : nullptr;
    if (!primary) {
        ImGui::TextDisabled("Select a widget in the Hierarchy or on the canvas.");
        return;
    }
    const auto *parent = fps::ui::findParent(document.asset.root, primary->name);
    const std::string typeName(fps::ui::widgetTypeName(primary->type));
    if (document.selection.size() > 1)
        ImGui::Text("%zu widgets selected (editing %s)", document.selection.size(),
                    primary->name.c_str());
    else
        ImGui::Text("%s  [%s]", primary->name.c_str(), typeName.c_str());
    if (parent)
        ImGui::TextDisabled("Parent: %s [%s]", parent->name.c_str(),
                            std::string(fps::ui::widgetTypeName(parent->type)).c_str());
    ImGui::Separator();

    const float labelWidth = st::propertyLabelWidth(ImGui::GetContentRegionAvail().x) + 30;
    const auto before = document.snapshot();
    fps::ui::WidgetProps edited = *primary;
    SchemaForm form;
    form.labelWidth = labelWidth;
    form.defaults = &widgetDefaults(primary->type);
    ImGui::BeginChild("##details-fields", {0, 0});
    edited.visitCommon(form);
    if (parent) {
        form.category = nullptr;
        drawAnchorPresets(designer, services, primary->name);
        edited.visitSlot(form, parent->type);
    }
    form.category = nullptr;
    edited.visitProps(form);
    ImGui::EndChild();
    if (form.changed) {
        if (!document.pending)
            document.pending = before;
        const fps::ui::WidgetProps original = *primary;
        // Names are identity: renames go through the document so the graph follows.
        const std::string newName = edited.name;
        edited.name = original.name;
        static_cast<fps::ui::WidgetProps &>(*primary) = edited;
        for (const auto &other : document.selection) {
            if (other == original.name)
                continue;
            if (auto *widget = fps::ui::findWidget(document.asset.root, other))
                (void)propagateFields(original, edited, *widget);
        }
        if (newName != original.name && !fps::ui::findWidget(document.asset.root, newName) &&
            !newName.empty())
            document.rename(original.name, newName);
    }
    // One undo step per finished edit, not per frame of a drag.
    if (document.pending && !ImGui::IsAnyItemActive()) {
        if (services.history && !(document.pending->asset == document.asset))
            services.history->recordWidget(std::move(*document.pending));
        document.pending.reset();
    }
}

// ---- Canvas ---------------------------------------------------------------------------------

// The layout rectangles of the Canvas Panel siblings of a dragged widget, not counting the
// dragged widgets themselves.
inline std::vector<Rect> siblingRects(WidgetDesigner &designer, const std::string &dragged) {
    std::vector<Rect> rects;
    const auto *parent = fps::ui::findParent(designer.document.asset.root, dragged);
    if (!parent)
        return rects;
    for (const auto &child : parent->children) {
        const bool isDragged = std::any_of(
            designer.dragItems.begin(), designer.dragItems.end(),
            [&](const WidgetDesigner::DragItem &item) { return item.name == child.name; });
        if (isDragged)
            continue;
        if (const auto rect = layoutRect(designer, child.name))
            rects.push_back(*rect);
    }
    return rects;
}

inline void applyDrag(WidgetDesigner &designer, ImVec2 mouse, float zoom, float scale) {
    const float dx = (mouse.x - designer.dragMouse.x) / zoom / scale;
    const float dy = (mouse.y - designer.dragMouse.y) / zoom / scale;
    designer.guides.clear();
    // A move snaps the whole selection by the first widget's alignment; the rest follow it.
    std::optional<AlignResult> alignment;
    for (const auto &item : designer.dragItems) {
        auto *widget = fps::ui::findWidget(designer.document.asset.root, item.name);
        if (!widget)
            continue;
        auto rect = dragRect(item.start, designer.dragHandle, dx, dy);
        if (designer.snapToGrid) {
            rect.x = snapTo(rect.x, designer.gridStep);
            rect.y = snapTo(rect.y, designer.gridStep);
            if (designer.dragHandle != DragHandle::Move) {
                rect.w = std::max(designer.gridStep, snapTo(rect.w, designer.gridStep));
                rect.h = std::max(designer.gridStep, snapTo(rect.h, designer.gridStep));
            }
        }
        if (designer.dragHandle == DragHandle::Move && designer.alignGuides && !alignment) {
            alignment = alignDragged(rect, siblingRects(designer, item.name), 6.0f);
            designer.guides = alignment->guides;
        }
        if (alignment) {
            rect.x += alignment->dx;
            rect.y += alignment->dy;
        }
        setCanvasRect(*widget, item.parent, rect);
    }
}

inline void drawCanvas(WidgetDesigner &designer, DesignerServices &services, ImVec2 region) {
    auto &document = designer.document;
    const auto &resolution =
        resolutionPresets[std::clamp(document.resolution, 0, resolutionPresetCount - 1)];
    const float width = static_cast<float>(resolution.width);
    const float height = static_cast<float>(resolution.height);
    const float fit = std::min((region.x - 32) / width, (region.y - 32) / height);
    const float zoom = std::clamp(document.zoom > 0 ? document.zoom : fit, .05f, 4.f);
    if (services.measureFont && !designer.fontSet) {
        designer.preview->setFont(services.measureFont);
        designer.fontSet = true;
    }
    if (!designer.styleLoaderSet) {
        // Button styles (.fpsuistyle) read from the project assets; the preview shows them as the
        // game does.
        designer.preview->setStyleLoader(
            [root = services.assetRoot](const std::string &path) -> std::optional<std::string> {
                std::ifstream in(root / path, std::ios::binary);
                if (!in)
                    return std::nullopt;
                std::ostringstream text;
                text << in.rdbuf();
                return text.str();
            });
        designer.preview->setUserWidgetLoader(
            [root =
                 services.assetRoot](const std::string &path) -> std::optional<fps::ui::UiAsset> {
                std::ifstream in(root / path, std::ios::binary);
                if (!in)
                    return std::nullopt;
                std::ostringstream text;
                text << in.rdbuf();
                try {
                    return fps::ui::parseUi(text.str());
                } catch (const std::exception &) {
                    return std::nullopt;
                }
            });
        designer.styleLoaderSet = true;
    }
    refreshPreview(designer, resolution);

    const ImVec2 base = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##designer-canvas", region,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered();
    // Canvas origin for a zoom: centred in the pane, then moved by the view pan.
    const auto centredOrigin = [&](float z) {
        return ImVec2{base.x + std::max(16.f, (region.x - width * z) * .5f) + document.panX,
                      base.y + std::max(16.f, (region.y - height * z) * .5f) + document.panY};
    };
    const ImVec2 origin = centredOrigin(zoom);
    ImGuiIO &viewIo = ImGui::GetIO();
    if (hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
        document.panX += viewIo.MouseDelta.x;
        document.panY += viewIo.MouseDelta.y;
    }
    if (hovered && viewIo.MouseWheel != 0) {
        // Zoom about the cursor: the canvas point under it stays under it.
        const float newZoom = std::clamp(zoom * std::pow(1.1f, viewIo.MouseWheel), .05f, 4.f);
        const float ratio = newZoom / zoom;
        const ImVec2 target{viewIo.MousePos.x - (viewIo.MousePos.x - origin.x) * ratio,
                            viewIo.MousePos.y - (viewIo.MousePos.y - origin.y) * ratio};
        const ImVec2 centre = centredOrigin(newZoom);
        document.panX += target.x - centre.x;
        document.panY += target.y - centre.y;
        document.zoom = newZoom;
    }
    auto *draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(base, {base.x + region.x, base.y + region.y}, true);
    draw->AddRectFilled(base, {base.x + region.x, base.y + region.y}, IM_COL32(26, 26, 28, 255));
    // The screen: a flat dark backdrop so light widgets read, with a thin frame.
    const ImVec2 screenEnd{origin.x + width * zoom, origin.y + height * zoom};
    draw->AddRectFilled(origin, screenEnd, IM_COL32(48, 52, 62, 255));
    draw->PushClipRect(origin, screenEnd, true);
    // Grid lines every 64 design pixels, faint.
    for (float x = 64; x < width; x += 64)
        draw->AddLine({origin.x + x * zoom, origin.y}, {origin.x + x * zoom, screenEnd.y},
                      IM_COL32(255, 255, 255, 10));
    for (float y = 64; y < height; y += 64)
        draw->AddLine({origin.x, origin.y + y * zoom}, {screenEnd.x, origin.y + y * zoom},
                      IM_COL32(255, 255, 255, 10));
    ImFont *font = services.previewFont ? services.previewFont : ImGui::GetFont();
    ImGuiUiCanvas canvas(draw, origin, zoom, font);
    designer.preview->draw(canvas);

    const float scale = designer.preview->scaleOf(designer.previewHandle);
    const auto toScreen = [&](float px, float py) {
        return ImVec2{origin.x + px * zoom, origin.y + py * zoom};
    };
    const auto pixelRect = [&](const std::string &name) {
        return designer.preview->widgetRect(designer.previewHandle, name);
    };
    // Alignment guides: magenta lines where the dragged widget meets a sibling's edge or centre.
    for (const auto &guide : designer.guides) {
        if (guide.vertical) {
            const float x = origin.x + guide.position * scale * zoom;
            draw->AddLine({x, origin.y + guide.from * scale * zoom},
                          {x, origin.y + guide.to * scale * zoom}, IM_COL32(255, 80, 200, 230));
        } else {
            const float y = origin.y + guide.position * scale * zoom;
            draw->AddLine({origin.x + guide.from * scale * zoom, y},
                          {origin.x + guide.to * scale * zoom, y}, IM_COL32(255, 80, 200, 230));
        }
    }
    const ImGuiIO &io = ImGui::GetIO();
    const float mousePx = (io.MousePos.x - origin.x) / zoom;
    const float mousePy = (io.MousePos.y - origin.y) / zoom;
    std::string hoverName;
    if (hovered && mousePx >= 0 && mousePy >= 0 && mousePx < width && mousePy < height &&
        designer.dragHandle == DragHandle::None)
        hoverName = designer.preview->pick(designer.previewHandle, mousePx, mousePy);

    // Hover outline.
    if (!hoverName.empty() && !document.selected(hoverName))
        if (const auto r = pixelRect(hoverName))
            draw->AddRect(toScreen(r->x, r->y), toScreen(r->right(), r->bottom()),
                          IM_COL32(110, 170, 255, 150), 0, 0, 1.5f);
    // Selection outlines and handles.
    const std::string *primary = document.primary();
    std::vector<HandlePoint> handles;
    for (const auto &name : document.selection)
        if (const auto r = pixelRect(name)) {
            const bool main = primary && name == *primary;
            draw->AddRect(toScreen(r->x, r->y), toScreen(r->right(), r->bottom()),
                          main ? st::color::accent : IM_COL32(110, 160, 235, 200), 0, 0,
                          main ? 2.f : 1.5f);
        }
    const bool handlesActive = selectionHasCanvasChildren(designer) && primary;
    if (handlesActive)
        if (const auto *parent = fps::ui::findParent(document.asset.root, *primary);
            parent && parent->type == fps::ui::WidgetType::CanvasPanel)
            if (const auto r = pixelRect(*primary)) {
                for (const auto &point : handlePoints(*r)) {
                    const ImVec2 p = toScreen(point.x, point.y);
                    draw->AddRectFilled({p.x - 4, p.y - 4}, {p.x + 4, p.y + 4},
                                        IM_COL32(255, 255, 255, 255));
                    draw->AddRect({p.x - 4, p.y - 4}, {p.x + 4, p.y + 4}, st::color::accent);
                    handles.push_back(point);
                }
            }
    draw->PopClipRect();
    // Screen caption.
    char caption[96];
    std::snprintf(caption, sizeof(caption), "%s   UI scale %.2f   zoom %d%%", resolution.label,
                  static_cast<double>(scale), static_cast<int>(zoom * 100));
    draw->AddText({base.x + 8, base.y + 4}, IM_COL32(170, 170, 170, 255), caption);
    draw->PopClipRect();

    // ---- Mouse ----
    const auto startDrag = [&](DragHandle handle) {
        designer.dragItems.clear();
        for (const auto &name : document.selection) {
            const auto *parent = fps::ui::findParent(document.asset.root, name);
            if (!parent || parent->type != fps::ui::WidgetType::CanvasPanel)
                continue;
            const auto self = layoutRect(designer, name);
            const auto container = layoutRect(designer, parent->name);
            if (self && container)
                designer.dragItems.push_back({name, *self, *container});
        }
        if (designer.dragItems.empty())
            return;
        designer.dragHandle = handle;
        designer.dragMouse = io.MousePos;
        designer.dragBefore = document.snapshot();
        designer.dragMoved = false;
    };
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        designer.dragHandle == DragHandle::None) {
        bool onHandle = false;
        for (const auto &point : handles) {
            const ImVec2 p = toScreen(point.x, point.y);
            if (std::abs(io.MousePos.x - p.x) <= 7 && std::abs(io.MousePos.y - p.y) <= 7) {
                startDrag(point.handle);
                onHandle = true;
                break;
            }
        }
        if (!onHandle && !hoverName.empty()) {
            const bool additive = io.KeyCtrl || io.KeyShift;
            if (additive)
                document.select(hoverName, true, io.KeyCtrl);
            else if (!document.selected(hoverName))
                document.select(hoverName);
            else if (document.primary() && *document.primary() != hoverName)
                document.select(hoverName, true); // make the clicked one primary
            startDrag(DragHandle::Move);
        }
    }
    if (designer.dragHandle != DragHandle::None) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const float distance = std::abs(io.MousePos.x - designer.dragMouse.x) +
                                   std::abs(io.MousePos.y - designer.dragMouse.y);
            if (distance > 3)
                designer.dragMoved = true;
            if (designer.dragMoved)
                applyDrag(designer, io.MousePos, zoom, scale);
        } else {
            if (designer.dragBefore && services.history &&
                !(designer.dragBefore->asset == document.asset))
                services.history->recordWidget(std::move(*designer.dragBefore));
            designer.dragBefore.reset();
            designer.dragHandle = DragHandle::None;
            designer.dragItems.clear();
            designer.guides.clear();
        }
    }
    // Resize cursors over the handles.
    if (hovered && designer.dragHandle == DragHandle::None)
        for (const auto &point : handles) {
            const ImVec2 p = toScreen(point.x, point.y);
            if (std::abs(io.MousePos.x - p.x) <= 7 && std::abs(io.MousePos.y - p.y) <= 7) {
                ImGui::SetMouseCursor(
                    point.handle == DragHandle::North || point.handle == DragHandle::South
                        ? ImGuiMouseCursor_ResizeNS
                    : point.handle == DragHandle::East || point.handle == DragHandle::West
                        ? ImGuiMouseCursor_ResizeEW
                    : point.handle == DragHandle::NorthWest || point.handle == DragHandle::SouthEast
                        ? ImGuiMouseCursor_ResizeNWSE
                        : ImGuiMouseCursor_ResizeNESW);
                break;
            }
        }
    // Drop from the palette (or a hierarchy widget) onto the canvas.
    if (ImGui::BeginDragDropTarget()) {
        if (const auto *payload = ImGui::AcceptDragDropPayload("FPS_UI_PALETTE")) {
            const auto type =
                static_cast<fps::ui::WidgetType>(*static_cast<const int *>(payload->Data));
            const auto name = designer.preview->pick(designer.previewHandle, mousePx, mousePy);
            const auto *container =
                dropContainer(document.asset.root, name.empty() ? document.asset.root.name : name);
            if (container) {
                const auto parentRect = layoutRect(designer, container->name);
                const float x = mousePx / scale - (parentRect ? parentRect->x : 0);
                const float y = mousePy / scale - (parentRect ? parentRect->y : 0);
                const auto parentName = container->name;
                designerEdit(designer, services, [&] {
                    document.addPaletteWidget(type, parentName, SIZE_MAX, Vec2{x, y});
                });
            }
        }
        ImGui::EndDragDropTarget();
    }
    // Keyboard on the canvas.
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !io.WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_Delete) &&
            !(document.selection.size() == 1 && document.selection[0] == document.asset.root.name))
            designerEdit(designer, services, [&] { document.deleteSelection(); });
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D))
            designerEdit(designer, services, [&] { document.duplicateSelection(); });
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C)) {
            const auto text = copyWidgetsText(document.asset, document.selection);
            if (!text.empty())
                ImGui::SetClipboardText(text.c_str());
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V)) {
            const std::string text = ImGui::GetClipboardText() ? ImGui::GetClipboardText() : "";
            designerEdit(designer, services, [&] { document.pasteClipboard(text); });
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_0)) {
            document.zoom = 0;
            document.panX = document.panY = 0;
        }
        const float step = io.KeyShift ? 10.f : 1.f;
        float dx = 0, dy = 0;
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
            dx = -step;
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow))
            dx = step;
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
            dy = -step;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
            dy = step;
        if ((dx != 0 || dy != 0) && selectionHasCanvasChildren(designer))
            designerEdit(designer, services, [&] {
                for (const auto &name : document.selection) {
                    auto *widget = fps::ui::findWidget(document.asset.root, name);
                    const auto *parent = fps::ui::findParent(document.asset.root, name);
                    if (widget && parent && parent->type == fps::ui::WidgetType::CanvasPanel) {
                        widget->offsets[0] += dx;
                        widget->offsets[1] += dy;
                    }
                }
            });
    }
}

// ---- Graph tab ------------------------------------------------------------------------------

// Natives the Graph tab offers: the UI natives plus the built-in array natives (ADR 0066).
inline std::vector<fps::ui::UiNativeInfo> graphNativeInfos() {
    auto infos = fps::ui::uiNativeInfos();
    const script::Bindings builtins;
    for (const auto &function : builtins.signatureList())
        if (function.name.rfind("Array.", 0) == 0)
            infos.push_back({function.name, function.inputs, function.outputs,
                             "Built-in array native (ADR 0066)."});
    return infos;
}

// The literal a new pin of `type` starts with (an array literal starts empty).
inline script::Value defaultLiteral(script::Type type) {
    switch (type) {
    case script::Type::Boolean:
        return false;
    case script::Type::Integer:
        return std::int64_t{0};
    case script::Type::Float:
        return 0.0;
    case script::Type::Array:
        return script::makeArray({});
    default:
        return std::string();
    }
}

inline const char *typeLabel(script::Type type) {
    switch (type) {
    case script::Type::Boolean:
        return "bool";
    case script::Type::Integer:
        return "int";
    case script::Type::Float:
        return "float";
    case script::Type::String:
        return "string";
    case script::Type::Vec3:
        return "vec3";
    case script::Type::EntityId:
        return "entity";
    case script::Type::Execution:
        return "exec";
    }
    return "?";
}

// Edits an array literal's items (ADR 0066, part 3). Items are immutable inside a handle, so an
// edit copies them, changes the copy and stores a new array. Every item keeps one type: a new
// item copies the type of the first, and an empty array offers one button per type.
inline bool drawArrayLiteral(script::Value &literal, const script::ArrayHandle &array) {
    auto items = script::arrayItems(array);
    bool edited = false;
    ImGui::TextDisabled("%zu items", items.size());
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear")) {
        items.clear();
        edited = true;
    }
    std::optional<std::size_t> removeAt;
    for (std::size_t i = 0; i < items.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        ImGui::Indent(22);
        auto &item = items[i];
        if (auto *flag = std::get_if<bool>(&item)) {
            edited |= ImGui::Checkbox("##item-bool", flag);
        } else if (auto *integer = std::get_if<std::int64_t>(&item)) {
            int value = static_cast<int>(*integer);
            if (ImGui::InputInt("##item-int", &value, 0, 0)) {
                *integer = value;
                edited = true;
            }
        } else if (auto *real = std::get_if<double>(&item)) {
            float value = static_cast<float>(*real);
            if (ImGui::InputFloat("##item-float", &value, 0, 0, "%.3f")) {
                *real = value;
                edited = true;
            }
        } else if (auto *text = std::get_if<std::string>(&item)) {
            std::array<char, 200> buffer{};
            std::snprintf(buffer.data(), buffer.size(), "%s", text->c_str());
            ImGui::SetNextItemWidth(200);
            if (ImGui::InputText("##item-text", buffer.data(), buffer.size())) {
                *text = buffer.data();
                edited = true;
            }
        } else {
            ImGui::TextDisabled("%s", typeLabel(script::typeOf(item)));
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("x"))
            removeAt = i;
        ImGui::Unindent(22);
        ImGui::PopID();
    }
    if (removeAt) {
        items.erase(items.begin() + static_cast<std::ptrdiff_t>(*removeAt));
        edited = true;
    }
    ImGui::Indent(22);
    if (items.empty()) {
        for (const auto type : {script::Type::String, script::Type::Integer, script::Type::Float,
                                script::Type::Boolean}) {
            ImGui::SameLine();
            const std::string label = std::string("+ ") + typeLabel(type);
            if (ImGui::SmallButton(label.c_str())) {
                items.push_back(defaultLiteral(type));
                edited = true;
            }
        }
    } else if (ImGui::SmallButton("+ Item")) {
        items.push_back(defaultLiteral(script::typeOf(items.front())));
        edited = true;
    }
    ImGui::Unindent(22);
    if (edited)
        literal = script::makeArray(std::move(items));
    return edited;
}

inline bool drawArgument(script::Argument &argument, script::Type expected,
                         const script::Graph &graph) {
    bool changed = false;
    static constexpr const char *kinds[]{"Literal", "Variable", "Event Payload"};
    int kind = static_cast<int>(argument.kind);
    ImGui::SetNextItemWidth(110);
    if (st::combo("##kind", &kind, kinds, 3)) {
        argument.kind = static_cast<script::Argument::Kind>(kind);
        changed = true;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(170);
    if (argument.kind == script::Argument::Kind::Literal) {
        // Keep the literal's type in step with the native's declared input.
        if (script::typeOf(argument.literal) != expected && expected != script::Type::Execution) {
            argument.literal = defaultLiteral(expected);
            changed = true;
        }
        if (auto *array = std::get_if<script::ArrayHandle>(&argument.literal)) {
            changed |= drawArrayLiteral(argument.literal, *array);
        } else if (auto *flag = std::get_if<bool>(&argument.literal)) {
            changed |= ImGui::Checkbox("##bool", flag);
        } else if (auto *integer = std::get_if<std::int64_t>(&argument.literal)) {
            int value = static_cast<int>(*integer);
            if (ImGui::InputInt("##int", &value, 0, 0)) {
                *integer = value;
                changed = true;
            }
        } else if (auto *real = std::get_if<double>(&argument.literal)) {
            float value = static_cast<float>(*real);
            if (ImGui::InputFloat("##float", &value, 0, 0, "%.3f")) {
                *real = value;
                changed = true;
            }
        } else if (auto *text = std::get_if<std::string>(&argument.literal)) {
            std::array<char, 200> buffer{};
            std::snprintf(buffer.data(), buffer.size(), "%s", text->c_str());
            if (ImGui::InputText("##text", buffer.data(), buffer.size())) {
                *text = buffer.data();
                changed = true;
            }
        }
    } else if (argument.kind == script::Argument::Kind::Variable) {
        if (st::beginCombo("##variable",
                           argument.variable.empty() ? "(choose)" : argument.variable.c_str())) {
            for (const auto &variable : graph.variables)
                if (ImGui::Selectable(variable.name.c_str(), variable.name == argument.variable)) {
                    argument.variable = variable.name;
                    changed = true;
                }
            ImGui::EndCombo();
        }
    } else {
        int index = static_cast<int>(argument.index);
        if (ImGui::InputInt("##index", &index, 1, 1) && index >= 0 && index <= 8) {
            argument.index = static_cast<std::size_t>(index);
            changed = true;
        }
    }
    return changed;
}

// Draws one exec branch: the nodes after `from` through `pin` (ADR 0066, part 2). A ForEach
// shows its array, item and index, and its Body and Completed branches indented beneath it.
inline void drawChainBranch(WidgetDesigner &designer, DesignerServices &services,
                            std::uint64_t from, const std::string &pin, int depth) {
    auto &document = designer.document;
    if (depth > 8)
        return;
    std::optional<std::uint64_t> removeNode;
    for (const auto nodeId : document.chainFrom(from, pin)) {
        auto *node = document.node(nodeId);
        if (!node)
            continue;
        ImGui::PushID(static_cast<int>(nodeId));
        ImGui::Bullet();
        ImGui::SameLine();
        ImGui::TextUnformatted(node->op == script::Op::Call      ? node->name.c_str()
                               : node->op == script::Op::ForEach ? "For Each"
                                                                 : "(node)");
        if (node->op == script::Op::Call) {
            const auto infos = graphNativeInfos();
            const auto info =
                std::find_if(infos.begin(), infos.end(),
                             [&](const fps::ui::UiNativeInfo &i) { return i.name == node->name; });
            if (info != infos.end() && ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", info->description.c_str());
            if (info != infos.end()) {
                node->arguments.resize(info->inputs.size());
                for (std::size_t a = 0; a < info->inputs.size(); ++a) {
                    ImGui::PushID(static_cast<int>(a));
                    ImGui::Indent(22);
                    ImGui::TextDisabled("%s", typeLabel(info->inputs[a]));
                    ImGui::SameLine(70);
                    auto before = document.snapshot();
                    if (drawArgument(node->arguments[a], info->inputs[a], document.graph) &&
                        services.history)
                        services.history->recordWidget(std::move(before));
                    ImGui::Unindent(22);
                    ImGui::PopID();
                }
                if (!info->outputs.empty()) {
                    ImGui::Indent(22);
                    ImGui::TextDisabled("result");
                    ImGui::SameLine(70);
                    ImGui::SetNextItemWidth(170);
                    if (st::beginCombo("##result",
                                       node->result.empty() ? "(discard)" : node->result.c_str())) {
                        if (ImGui::Selectable("(discard)", node->result.empty())) {
                            auto before = document.snapshot();
                            node->result.clear();
                            if (services.history)
                                services.history->recordWidget(std::move(before));
                        }
                        for (const auto &variable : document.graph.variables)
                            if (variable.type == info->outputs.front() &&
                                ImGui::Selectable(variable.name.c_str(),
                                                  variable.name == node->result)) {
                                auto before = document.snapshot();
                                node->result = variable.name;
                                if (services.history)
                                    services.history->recordWidget(std::move(before));
                            }
                        ImGui::EndCombo();
                    }
                    ImGui::Unindent(22);
                }
            }
        }
        if (node->op == script::Op::ForEach) {
            node->arguments.resize(1);
            ImGui::Indent(22);
            ImGui::TextDisabled("array");
            ImGui::SameLine(70);
            auto before = document.snapshot();
            if (drawArgument(node->arguments.front(), script::Type::Array, document.graph) &&
                services.history)
                services.history->recordWidget(std::move(before));
            ImGui::TextDisabled("item");
            ImGui::SameLine(70);
            ImGui::SetNextItemWidth(170);
            if (st::beginCombo("##element",
                               node->result.empty() ? "(none)" : node->result.c_str())) {
                if (ImGui::Selectable("(none)", node->result.empty())) {
                    auto snapshot = document.snapshot();
                    node->result.clear();
                    if (services.history)
                        services.history->recordWidget(std::move(snapshot));
                }
                for (const auto &variable : document.graph.variables)
                    if (ImGui::Selectable(variable.name.c_str(), variable.name == node->result)) {
                        auto snapshot = document.snapshot();
                        node->result = variable.name;
                        if (services.history)
                            services.history->recordWidget(std::move(snapshot));
                    }
                ImGui::EndCombo();
            }
            ImGui::TextDisabled("index");
            ImGui::SameLine(70);
            ImGui::SetNextItemWidth(170);
            if (st::beginCombo("##index", node->name.empty() ? "(none)" : node->name.c_str())) {
                if (ImGui::Selectable("(none)", node->name.empty())) {
                    auto snapshot = document.snapshot();
                    node->name.clear();
                    if (services.history)
                        services.history->recordWidget(std::move(snapshot));
                }
                for (const auto &variable : document.graph.variables)
                    if (variable.type == script::Type::Integer &&
                        ImGui::Selectable(variable.name.c_str(), variable.name == node->name)) {
                        auto snapshot = document.snapshot();
                        node->name = variable.name;
                        if (services.history)
                            services.history->recordWidget(std::move(snapshot));
                    }
                ImGui::EndCombo();
            }
            ImGui::Unindent(22);
            // The body runs once per item; Completed runs after the last one.
            ImGui::Indent(22);
            ImGui::TextDisabled("Body");
            drawChainBranch(designer, services, nodeId, "Body", depth + 1);
            ImGui::TextDisabled("Completed");
            drawChainBranch(designer, services, nodeId, "Completed", depth + 1);
            ImGui::Unindent(22);
        }
        ImGui::SameLine(ImGui::GetContentRegionMax().x - 24);
        if (ImGui::SmallButton("x"))
            removeNode = nodeId;
        ImGui::PopID();
        // A ForEach continues through Completed, which is drawn beneath it.
        if (node->op == script::Op::ForEach)
            break;
    }
    if (removeNode)
        designerEdit(designer, services, [&] { document.removeNode(*removeNode); });
    ImGui::Indent(22);
    if (st::beginCombo("##add-call", "+ Add node")) {
        for (const auto &info : graphNativeInfos())
            if (ImGui::Selectable(info.name.c_str()))
                designerEdit(designer, services, [&] {
                    std::vector<script::Argument> arguments(info.inputs.size());
                    for (std::size_t a = 0; a < info.inputs.size(); ++a)
                        arguments[a].literal = defaultLiteral(info.inputs[a]);
                    document.appendCallAfter(from, pin, info.name, std::move(arguments));
                });
        ImGui::EndCombo();
    }
    ImGui::Unindent(22);
    ImGui::Indent(22);
    ImGui::SameLine();
    if (ImGui::SmallButton("+ For Each"))
        designerEdit(designer, services, [&] {
            script::Argument array;
            array.literal = script::makeArray({});
            document.appendForEach(from, pin, std::move(array));
        });
    ImGui::Unindent(22);
}

inline void drawGraphTab(WidgetDesigner &designer, DesignerServices &services) {
    auto &document = designer.document;
    // ---- Graph file ----
    ImGui::TextUnformatted("Widget graph");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(320);
    const std::string current = document.asset.graph.empty() ? "(none)" : document.asset.graph;
    if (st::beginCombo("##graph-file", current.c_str())) {
        if (ImGui::Selectable("(none)", document.asset.graph.empty()))
            designerEdit(designer, services, [&] {
                document.asset.graph.clear();
                document.graph = {};
            });
        for (const auto &file : assetCatalog().files(".fpsgraph"))
            if (ImGui::Selectable(file.c_str(), file == document.asset.graph))
                designerEdit(designer, services, [&] {
                    document.asset.graph = file;
                    document.loadGraph(services.assetRoot);
                });
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("New Graph")) {
        designerEdit(designer, services, [&] {
            document.asset.graph = newGraphPathFor(document.relative);
            document.graph = {};
            document.graphError.clear();
        });
    }
    if (document.asset.graph.empty()) {
        ImGui::Dummy({0, 6});
        ImGui::TextWrapped("A widget without a graph is static. Create or pick a graph to handle "
                           "events such as Button.OnClicked, Slider.OnValueChanged or Construct.");
        return;
    }
    if (!document.graphError.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, st::color::vec(st::color::error));
        ImGui::TextWrapped("%s", document.graphError.c_str());
        ImGui::PopStyleColor();
    }
    // ---- Compile status ----
    {
        fps::ui::UiManager scratch;
        fps::ui::UiHostCallbacks host;
        const auto bindings = fps::ui::makeUiBindings(scratch, host);
        const auto program = script::compile(document.graph, bindings);
        std::string message;
        for (const auto &diagnostic : program.diagnostics)
            if (!diagnostic.warning) {
                message = "Node " + std::to_string(diagnostic.nodeId) + ": " + diagnostic.message;
                break;
            }
        ImGui::SameLine();
        if (message.empty())
            ImGui::TextColored(st::color::vec(st::color::success), "Compiles");
        else
            ImGui::TextColored(st::color::vec(st::color::error), "%s", message.c_str());
    }
    ImGui::Separator();

    ImGui::BeginChild("##graph-body", {0, 0});
    // ---- Variables ----
    if (ImGui::CollapsingHeader("Variables", ImGuiTreeNodeFlags_DefaultOpen)) {
        std::optional<std::size_t> remove;
        for (std::size_t i = 0; i < document.graph.variables.size(); ++i) {
            auto &variable = document.graph.variables[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::Text("%s : %s", variable.name.c_str(), typeLabel(variable.type));
            ImGui::SameLine();
            ImGui::TextDisabled("= %s", script::toString(variable.initial).c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton("x"))
                remove = i;
            ImGui::PopID();
        }
        if (remove)
            designerEdit(designer, services, [&] {
                document.graph.variables.erase(document.graph.variables.begin() +
                                               static_cast<std::ptrdiff_t>(*remove));
            });
        std::array<char, 48> name{};
        std::snprintf(name.data(), name.size(), "%s", designer.newVariableName.c_str());
        ImGui::SetNextItemWidth(160);
        if (ImGui::InputTextWithHint("##var-name", "New variable name", name.data(), name.size()))
            designer.newVariableName = name.data();
        ImGui::SameLine();
        static constexpr const char *types[]{"bool", "int", "float", "string"};
        ImGui::SetNextItemWidth(90);
        st::combo("##var-type", &designer.newVariableType, types, 4);
        ImGui::SameLine();
        const bool exists = std::any_of(
            document.graph.variables.begin(), document.graph.variables.end(),
            [&](const script::Variable &v) { return v.name == designer.newVariableName; });
        ImGui::BeginDisabled(designer.newVariableName.empty() || exists);
        if (ImGui::Button("Add Variable"))
            designerEdit(designer, services, [&] {
                script::Variable variable;
                variable.name = designer.newVariableName;
                switch (designer.newVariableType) {
                case 0:
                    variable.type = script::Type::Boolean;
                    variable.initial = false;
                    break;
                case 1:
                    variable.type = script::Type::Integer;
                    variable.initial = std::int64_t{0};
                    break;
                case 2:
                    variable.type = script::Type::Float;
                    variable.initial = 0.0;
                    break;
                default:
                    variable.type = script::Type::String;
                    variable.initial = std::string();
                    break;
                }
                document.graph.variables.push_back(std::move(variable));
                designer.newVariableName.clear();
            });
        ImGui::EndDisabled();
    }
    // ---- Handlers ----
    if (ImGui::CollapsingHeader("Event Handlers", ImGuiTreeNodeFlags_DefaultOpen)) {
        // Add handler.
        const auto events = document.availableEvents();
        std::vector<std::string> free;
        for (const auto &event : events) {
            const bool used = std::any_of(document.graph.nodes.begin(), document.graph.nodes.end(),
                                          [&](const script::Node &n) {
                                              return n.op == script::Op::Event && n.name == event;
                                          });
            if (!used)
                free.push_back(event);
        }
        designer.newHandlerChoice = std::clamp(designer.newHandlerChoice, 0,
                                               std::max(0, static_cast<int>(free.size()) - 1));
        ImGui::SetNextItemWidth(260);
        if (st::beginCombo(
                "##new-handler",
                free.empty() ? "(all events handled)"
                             : free[static_cast<std::size_t>(designer.newHandlerChoice)].c_str())) {
            for (std::size_t i = 0; i < free.size(); ++i)
                if (ImGui::Selectable(free[i].c_str(),
                                      static_cast<int>(i) == designer.newHandlerChoice))
                    designer.newHandlerChoice = static_cast<int>(i);
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(free.empty());
        if (ImGui::Button("Add Handler"))
            designerEdit(designer, services, [&] {
                document.addHandler(free[static_cast<std::size_t>(designer.newHandlerChoice)]);
            });
        ImGui::EndDisabled();
        ImGui::Dummy({0, 4});

        std::vector<std::uint64_t> handlers;
        for (const auto &node : document.graph.nodes)
            if (node.op == script::Op::Event)
                handlers.push_back(node.id);
        std::optional<std::uint64_t> removeHandler;
        for (const auto handler : handlers) {
            const auto *event = document.node(handler);
            if (!event)
                continue;
            ImGui::PushID(static_cast<int>(handler));
            const bool open =
                ImGui::CollapsingHeader(event->name.c_str(), ImGuiTreeNodeFlags_DefaultOpen |
                                                                 ImGuiTreeNodeFlags_AllowOverlap);
            ImGui::SameLine(ImGui::GetContentRegionMax().x - 60);
            if (ImGui::SmallButton("Remove"))
                removeHandler = handler;
            if (open) {
                drawChainBranch(designer, services, handler, "then", 0);
            }
            ImGui::PopID();
        }
        if (removeHandler)
            designerEdit(designer, services, [&] {
                for (const auto nodeId : document.chainOf(*removeHandler))
                    document.removeNode(nodeId);
                document.removeNode(*removeHandler);
            });
    }
    ImGui::EndChild();
}

// ---- Window ----------------------------------------------------------------------------------

// Draws one designer window; returns true after a successful save so the caller can refresh the
// Content. `open` turns false when the window is closed.
// ---- Animation timeline (ADR 0063, part 11) ---------------------------------------------------
// Edits go through designerEdit, so each change is one undo step. The preview instance plays and
// scrubs the animation; the playhead is a designer field, not document state.

inline std::string uniqueAnimationName(const std::vector<fps::ui::WidgetAnimation> &animations) {
    for (int n = 1;; ++n) {
        std::string name = "Animation " + std::to_string(n);
        if (std::none_of(
                animations.begin(), animations.end(),
                [&](const fps::ui::WidgetAnimation &animation) { return animation.name == name; }))
            return name;
    }
}

// A new track's first key: the value the widget shows with no animation.
inline float defaultTrackValue(fps::ui::AnimTrack track) {
    switch (track) {
    case fps::ui::AnimTrack::Opacity:
    case fps::ui::AnimTrack::ScaleX:
    case fps::ui::AnimTrack::ScaleY:
        return 1;
    default:
        return 0;
    }
}

// Re-renders the preview with the document and puts the selected animation's pose at the playhead.
inline void syncTimelinePreview(WidgetDesigner &designer, const ResolutionPreset &resolution) {
    refreshPreview(designer, resolution);
    const auto &animations = designer.document.asset.animations;
    if (designer.timelineAnimation < 0 ||
        designer.timelineAnimation >= static_cast<int>(animations.size()))
        return;
    if (!designer.timelinePlaying)
        designer.preview->seekAnimation(
            designer.previewHandle,
            animations[static_cast<std::size_t>(designer.timelineAnimation)].name,
            designer.timelineTime);
}

inline void drawTimelineTab(WidgetDesigner &designer, DesignerServices &services,
                            const ResolutionPreset &resolution) {
    auto &document = designer.document;
    auto &preview = *designer.preview;
    const auto animationCount = static_cast<int>(document.asset.animations.size());
    // Undo and redo can remove what the selection points at.
    if (designer.timelineAnimation >= animationCount)
        designer.timelineAnimation = -1;
    if (designer.timelineAnimation < 0) {
        designer.timelineTrack = -1;
        designer.timelineKey = -1;
        designer.timelinePlaying = false;
    }
    const auto selectAnimation = [&](int index) {
        if (designer.timelinePlaying)
            preview.stopAnimation(designer.previewHandle,
                                  document.asset.animations[static_cast<std::size_t>(index)].name);
        designer.timelineAnimation = index;
        designer.timelineTrack = -1;
        designer.timelineKey = -1;
        designer.timelineTime = 0;
        designer.timelinePlaying = false;
    };

    ImGui::BeginChild("##anim-list", {200, 0}, true);
    if (ImGui::Button("New Animation", {-FLT_MIN, 0})) {
        const std::string name = uniqueAnimationName(document.asset.animations);
        const int created = animationCount;
        if (designerEdit(designer, services, [&] {
                fps::ui::WidgetAnimation animation;
                animation.name = name;
                animation.duration = 1;
                document.asset.animations.push_back(animation);
            })) {
            selectAnimation(created);
            syncTimelinePreview(designer, resolution);
        }
    }
    for (int i = 0; i < animationCount; ++i) {
        ImGui::PushID(i);
        if (ImGui::Selectable(document.asset.animations[static_cast<std::size_t>(i)].name.c_str(),
                              designer.timelineAnimation == i) &&
            designer.timelineAnimation != i) {
            selectAnimation(i);
            syncTimelinePreview(designer, resolution);
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::SameLine();

    ImGui::BeginChild("##anim-main", {0, 0}, true);
    if (designer.timelineAnimation < 0) {
        ImGui::TextDisabled("Create an animation, or select one on the left.");
        ImGui::EndChild();
        return;
    }
    const auto ai = static_cast<std::size_t>(designer.timelineAnimation);
    const std::string handle = designer.previewHandle;
    const auto animationName = [&] { return document.asset.animations[ai].name; };
    float duration = document.asset.animations[ai].duration;

    // Name (Enter applies, so typing is one undo step) and duration.
    std::array<char, 64> nameText{};
    std::snprintf(nameText.data(), nameText.size(), "%s", animationName().c_str());
    ImGui::SetNextItemWidth(220);
    if (ImGui::InputText("Name", nameText.data(), nameText.size(),
                         ImGuiInputTextFlags_EnterReturnsTrue)) {
        const std::string newName = nameText.data();
        bool unique = !newName.empty();
        for (const auto &animation : document.asset.animations)
            unique = unique &&
                     (animation.name != newName || &animation == &document.asset.animations[ai]);
        if (unique && newName != animationName() &&
            designerEdit(designer, services, [&] { document.asset.animations[ai].name = newName; }))
            syncTimelinePreview(designer, resolution);
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120);
    if (ImGui::DragFloat("Duration (s)", &duration, 0.05f, 0.05f, 3600.f, "%.2f") &&
        designerEdit(designer, services,
                     [&] { document.asset.animations[ai].duration = duration; })) {
        syncTimelinePreview(designer, resolution);
    }
    ImGui::SameLine();
    if (ImGui::Button("Delete Animation")) {
        if (designerEdit(designer, services, [&] {
                document.asset.animations.erase(document.asset.animations.begin() +
                                                static_cast<std::ptrdiff_t>(ai));
            })) {
            designer.timelineAnimation = -1;
            syncTimelinePreview(designer, resolution);
        }
        ImGui::EndChild();
        return;
    }
    duration = document.asset.animations[ai].duration;

    // Playback: the preview plays the animation; the playhead follows it.
    if (designer.timelinePlaying) {
        const auto &viewport = resolution;
        preview.update(ImGui::GetIO().DeltaTime,
                       {static_cast<float>(viewport.width), static_cast<float>(viewport.height)},
                       {});
        designer.timelineTime = preview.animationTime(handle, animationName());
        if (!preview.animationPlaying(handle, animationName()))
            designer.timelinePlaying = false;
    }
    if (ImGui::Button(designer.timelinePlaying ? "Pause" : "Play", {80, 0})) {
        if (designer.timelinePlaying) {
            preview.stopAnimation(handle, animationName());
            designer.timelinePlaying = false;
        } else {
            preview.seekAnimation(handle, animationName(), designer.timelineTime);
            preview.playAnimation(handle, animationName());
            designer.timelinePlaying = true;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop", {80, 0})) {
        preview.seekAnimation(handle, animationName(), 0);
        designer.timelinePlaying = false;
        designer.timelineTime = 0;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    float scrub = designer.timelineTime;
    if (ImGui::SliderFloat("##scrub", &scrub, 0, duration, "%.2f s")) {
        if (designer.timelinePlaying) {
            preview.stopAnimation(handle, animationName());
            designer.timelinePlaying = false;
        }
        designer.timelineTime = scrub;
        preview.seekAnimation(handle, animationName(), scrub);
    }

    // Track picker.
    std::vector<std::string> widgetNames;
    fps::ui::forEachWidget(document.asset.root, [&](const fps::ui::Widget &widget) {
        widgetNames.push_back(widget.name);
    });
    static constexpr int trackKinds = fps::ui::animTrackCount;
    if (!widgetNames.empty()) {
        ImGui::SetNextItemWidth(180);
        if (ImGui::BeginCombo("##pick-widget",
                              widgetNames[static_cast<std::size_t>(
                                              std::clamp(designer.timelineWidgetPick, 0,
                                                         static_cast<int>(widgetNames.size()) - 1))]
                                  .c_str())) {
            for (int i = 0; i < static_cast<int>(widgetNames.size()); ++i)
                if (ImGui::Selectable(widgetNames[static_cast<std::size_t>(i)].c_str(),
                                      designer.timelineWidgetPick == i))
                    designer.timelineWidgetPick = i;
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(160);
        if (ImGui::BeginCombo("##pick-track",
                              std::string(fps::ui::animTrackName(static_cast<fps::ui::AnimTrack>(
                                              designer.timelineTrackPick)))
                                  .c_str())) {
            for (int i = 0; i < trackKinds; ++i)
                if (ImGui::Selectable(
                        std::string(fps::ui::animTrackName(static_cast<fps::ui::AnimTrack>(i)))
                            .c_str(),
                        designer.timelineTrackPick == i))
                    designer.timelineTrackPick = i;
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Add Track")) {
            const auto kind = static_cast<fps::ui::AnimTrack>(designer.timelineTrackPick);
            const std::string widget = widgetNames[static_cast<std::size_t>(std::clamp(
                designer.timelineWidgetPick, 0, static_cast<int>(widgetNames.size()) - 1))];
            const auto existing =
                std::find_if(document.asset.animations[ai].tracks.begin(),
                             document.asset.animations[ai].tracks.end(),
                             [&](const fps::ui::AnimTrackData &track) {
                                 return track.widget == widget && track.track == kind;
                             });
            if (existing == document.asset.animations[ai].tracks.end()) {
                const int created = static_cast<int>(document.asset.animations[ai].tracks.size());
                if (designerEdit(designer, services, [&] {
                        fps::ui::AnimTrackData track{widget, kind, {}};
                        const float value = defaultTrackValue(kind);
                        fps::ui::setAnimKey(
                            track, {0, {value, value, value, 1}, fps::ui::AnimEasing::Linear});
                        document.asset.animations[ai].tracks.push_back(track);
                    })) {
                    designer.timelineTrack = created;
                    designer.timelineKey = -1;
                    syncTimelinePreview(designer, resolution);
                }
            } else {
                designer.timelineTrack =
                    static_cast<int>(existing - document.asset.animations[ai].tracks.begin());
            }
        }
    } else {
        ImGui::TextDisabled("Add a widget to the tree to animate it.");
    }

    // One lane per track: keys are diamonds; drag one to move it, click the lane to scrub.
    const float laneWidth = std::max(120.f, ImGui::GetContentRegionAvail().x - 4);
    const float laneHeight = 22;
    const auto tracks = document.asset.animations[ai].tracks.size();
    for (std::size_t ti = 0; ti < tracks; ++ti) {
        const auto &track = document.asset.animations[ai].tracks[ti];
        ImGui::PushID(static_cast<int>(ti));
        const std::string label =
            track.widget + " / " + std::string(fps::ui::animTrackName(track.track));
        if (ImGui::Selectable(label.c_str(), designer.timelineTrack == static_cast<int>(ti))) {
            designer.timelineTrack = static_cast<int>(ti);
            designer.timelineKey = -1;
        }
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const auto timeToX = [&](float time) {
            return origin.x + (duration > 0 ? time / duration : 0) * laneWidth;
        };
        ImGui::InvisibleButton("##lane", {laneWidth, laneHeight});
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && duration > 0) {
            const float time =
                std::clamp((ImGui::GetIO().MousePos.x - origin.x) / laneWidth, 0.f, 1.f) * duration;
            designer.timelineTrack = static_cast<int>(ti);
            designer.timelineKey = -1;
            designer.timelineTime = time;
            designer.timelinePlaying = false;
            preview.seekAnimation(handle, animationName(), time);
        }
        ImDrawList *drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(origin, {origin.x + laneWidth, origin.y + laneHeight},
                                IM_COL32(38, 42, 50, 255), 3);
        for (std::size_t ki = 0; ki < track.keys.size(); ++ki) {
            const bool dragged = designer.timelineDragTime >= 0 &&
                                 designer.timelineTrack == static_cast<int>(ti) &&
                                 designer.timelineKey == static_cast<int>(ki);
            const float time = dragged ? designer.timelineDragTime : track.keys[ki].time;
            const ImVec2 centre{timeToX(time), origin.y + laneHeight * 0.5f};
            const bool selected = designer.timelineTrack == static_cast<int>(ti) &&
                                  designer.timelineKey == static_cast<int>(ki);
            drawList->AddQuadFilled({centre.x, centre.y - 6}, {centre.x + 6, centre.y},
                                    {centre.x, centre.y + 6}, {centre.x - 6, centre.y},
                                    selected ? IM_COL32(120, 220, 255, 255)
                                             : IM_COL32(255, 200, 80, 255));
            ImGui::SetCursorScreenPos({centre.x - 7, centre.y - 7});
            ImGui::PushID(static_cast<int>(ki));
            ImGui::InvisibleButton("##key", {14, 14});
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
                designer.timelineTrack = static_cast<int>(ti);
                designer.timelineKey = static_cast<int>(ki);
            }
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left) &&
                duration > 0) {
                designer.timelineTrack = static_cast<int>(ti);
                designer.timelineKey = static_cast<int>(ki);
                designer.timelineDragTime =
                    std::clamp((ImGui::GetIO().MousePos.x - origin.x) / laneWidth, 0.f, 1.f) *
                    duration;
            }
            if (ImGui::IsItemDeactivated() && dragged) {
                const float target = std::round(designer.timelineDragTime * 100) / 100;
                designer.timelineDragTime = -1;
                if (designerEdit(designer, services, [&] {
                        const auto moved = fps::ui::moveAnimKey(
                            document.asset.animations[ai].tracks[ti], ki, target);
                        if (moved)
                            designer.timelineKey = static_cast<int>(*moved);
                    }))
                    syncTimelinePreview(designer, resolution);
            }
            ImGui::PopID();
        }
        ImGui::SetCursorScreenPos({origin.x, origin.y + laneHeight + 4});
        if (designer.timelineTrack == static_cast<int>(ti) && duration > 0) {
            const float x = timeToX(designer.timelineTime);
            drawList->AddLine({x, origin.y}, {x, origin.y + laneHeight}, IM_COL32(255, 90, 90, 255),
                              1.5f);
        }
        ImGui::PopID();
    }

    // Selected track and key: add a key at the playhead, edit the key, or remove the track.
    if (designer.timelineTrack >= 0 && designer.timelineTrack < static_cast<int>(tracks)) {
        const auto ti = static_cast<std::size_t>(designer.timelineTrack);
        if (ImGui::Button("Key at Playhead")) {
            const auto current = fps::ui::sampleAnimTrack(document.asset.animations[ai].tracks[ti],
                                                          designer.timelineTime);
            const float time = designer.timelineTime;
            if (designerEdit(designer, services, [&] {
                    fps::ui::setAnimKey(document.asset.animations[ai].tracks[ti],
                                        {time, current, fps::ui::AnimEasing::Linear});
                })) {
                const auto &keys = document.asset.animations[ai].tracks[ti].keys;
                for (std::size_t k = 0; k < keys.size(); ++k)
                    if (keys[k].time == time)
                        designer.timelineKey = static_cast<int>(k);
                syncTimelinePreview(designer, resolution);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Remove Track")) {
            if (designerEdit(designer, services, [&] {
                    auto &list = document.asset.animations[ai].tracks;
                    list.erase(list.begin() + static_cast<std::ptrdiff_t>(ti));
                })) {
                designer.timelineTrack = -1;
                designer.timelineKey = -1;
                syncTimelinePreview(designer, resolution);
            }
            ImGui::EndChild();
            return;
        }
        const auto &track = document.asset.animations[ai].tracks[ti];
        if (designer.timelineKey >= 0 &&
            designer.timelineKey < static_cast<int>(track.keys.size())) {
            const auto ki = static_cast<std::size_t>(designer.timelineKey);
            fps::ui::AnimKey key = track.keys[ki];
            float time = key.time;
            ImGui::SetNextItemWidth(120);
            if (ImGui::DragFloat("Key Time (s)", &time, 0.01f, 0, duration, "%.2f") &&
                time != key.time) {
                if (designerEdit(designer, services, [&] {
                        const auto moved = fps::ui::moveAnimKey(
                            document.asset.animations[ai].tracks[ti], ki, time);
                        if (moved)
                            designer.timelineKey = static_cast<int>(*moved);
                    }))
                    syncTimelinePreview(designer, resolution);
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(160);
            if (ImGui::BeginCombo("Easing",
                                  std::string(fps::ui::animEasingName(key.easing)).c_str())) {
                for (int e = 0; e < 4; ++e) {
                    const auto easing = static_cast<fps::ui::AnimEasing>(e);
                    if (ImGui::Selectable(std::string(fps::ui::animEasingName(easing)).c_str(),
                                          key.easing == easing) &&
                        key.easing != easing) {
                        if (designerEdit(designer, services, [&] {
                                document.asset.animations[ai].tracks[ti].keys[ki].easing = easing;
                            }))
                            syncTimelinePreview(designer, resolution);
                    }
                }
                ImGui::EndCombo();
            }
            const int values = fps::ui::animTrackValueCount(track.track);
            static constexpr const char *channel[4] = {"R", "G", "B", "A"};
            for (int j = 0; j < values; ++j) {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(90);
                float value = key.value[static_cast<std::size_t>(j)];
                const char *caption = values == 1 ? "Value" : channel[j];
                const std::string id = std::string(caption) + "##value" + std::to_string(j);
                if (ImGui::DragFloat(id.c_str(), &value, 0.01f,
                                     track.track == fps::ui::AnimTrack::Visibility ? 0 : -1e6f,
                                     track.track == fps::ui::AnimTrack::Visibility ? 4 : 1e6f) &&
                    value != key.value[static_cast<std::size_t>(j)]) {
                    if (designerEdit(designer, services, [&] {
                            auto &stored = document.asset.animations[ai].tracks[ti].keys[ki];
                            stored.value[static_cast<std::size_t>(j)] =
                                track.track == fps::ui::AnimTrack::Visibility ? std::round(value)
                                                                              : value;
                        }))
                        syncTimelinePreview(designer, resolution);
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Delete Key")) {
                if (designerEdit(designer, services, [&] {
                        fps::ui::removeAnimKey(document.asset.animations[ai].tracks[ti], ki);
                    })) {
                    designer.timelineKey = -1;
                    syncTimelinePreview(designer, resolution);
                }
            }
        } else {
            ImGui::TextDisabled("Click a key to edit it. Drag keys along the lane to move them.");
        }
    } else {
        ImGui::TextDisabled("Select a track to add keys at the playhead.");
    }
    ImGui::EndChild();
}

inline bool drawWidgetDesigner(WidgetDesigner &designer, DesignerServices &services) {
    auto &document = designer.document;
    bool saved = false;
    const auto title =
        assetWindowTitle(std::filesystem::path(document.id).filename().string(), "UI Designer") +
        (document.dirty() ? " *" : "") + "###widget-designer-" + document.id;
    const auto windowKey = "designer:" + document.id;
    assetWindows().prepare(windowKey, {1380, 820}, {40, 56});
    if (designer.focusFrames > 0) {
        ImGui::SetNextWindowFocus();
        --designer.focusFrames;
    }
    const bool visible = ImGui::Begin(title.c_str(), &document.open, ImGuiWindowFlags_NoCollapse);
    assetWindows().record(windowKey);
    // Closing with unsaved changes asks first instead of dropping the edits.
    if (!document.open && document.dirty()) {
        document.open = true;
        designer.closePrompt = true;
    }
    if (!visible) {
        ImGui::End();
        return false;
    }
    const auto problems = fps::ui::validate(document.asset);
    // ---- Toolbar ----
    const auto save = [&] {
        try {
            document.save(services.assetRoot);
            if (services.status)
                *services.status = "Saved " + document.id;
            saved = true;
            return true;
        } catch (const std::exception &error) {
            if (services.status)
                *services.status = std::string("Save failed: ") + error.what();
            return false;
        }
    };
    ImGui::BeginDisabled(!document.dirty() || !problems.empty());
    if (ImGui::Button("Save", {80, 26}))
        (void)save();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!document.dirty());
    if (ImGui::Button("Revert", {80, 26}) && services.history) {
        auto before = document.snapshot();
        document.asset = document.saved;
        document.loadGraph(services.assetRoot);
        document.pruneSelection();
        services.history->recordWidget(std::move(before));
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0, 18);
    ImGui::TextDisabled("Preview");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(190);
    if (st::beginCombo(
            "##resolution",
            resolutionPresets[std::clamp(document.resolution, 0, resolutionPresetCount - 1)]
                .label)) {
        for (int i = 0; i < resolutionPresetCount; ++i)
            if (ImGui::Selectable(resolutionPresets[i].label, i == document.resolution))
                document.resolution = i;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90);
    static constexpr float zooms[]{0, .25f, .5f, .75f, 1.f, 1.5f, 2.f};
    static constexpr const char *zoomLabels[]{"Fit", "25%", "50%", "75%", "100%", "150%", "200%"};
    int zoomIndex = 0;
    for (int i = 0; i < 7; ++i)
        if (std::abs(zooms[i] - document.zoom) < .001f)
            zoomIndex = i;
    if (st::combo("##zoom", &zoomIndex, zoomLabels, 7))
        document.zoom = zooms[zoomIndex];
    ImGui::SameLine();
    ImGui::Checkbox("Snap to 8", &designer.snapToGrid);
    ImGui::SameLine();
    ImGui::Checkbox("Alignment guides", &designer.alignGuides);
    ImGui::SameLine(0, 24);
    if (ImGui::BeginTabBar("##designer-tabs")) {
        ImGuiTabItemFlags designerFlags = 0, graphFlags = 0;
        if (document.showGraphTab) {
            graphFlags = ImGuiTabItemFlags_SetSelected;
            document.showGraphTab = false;
        }
        const bool designTab = ImGui::BeginTabItem("Designer", nullptr, designerFlags);
        if (designTab) {
            ImGui::EndTabItem();
        }
        const bool graphTab = ImGui::BeginTabItem("Graph", nullptr, graphFlags);
        if (graphTab)
            ImGui::EndTabItem();
        const bool animationTab = ImGui::BeginTabItem("Animation");
        if (animationTab)
            ImGui::EndTabItem();
        ImGui::EndTabBar();
        const float height = ImGui::GetContentRegionAvail().y - 28;
        if (animationTab) {
            ImGui::BeginChild("##animation-tab", {0, height});
            drawTimelineTab(
                designer, services,
                resolutionPresets[std::clamp(document.resolution, 0, resolutionPresetCount - 1)]);
            ImGui::EndChild();
        } else if (graphTab) {
            ImGui::BeginChild("##graph-tab", {0, height});
            drawGraphTab(designer, services);
            ImGui::EndChild();
        } else {
            const float total = ImGui::GetContentRegionAvail().x;
            const float leftWidth = 250, rightWidth = 340;
            ImGui::BeginChild("##left", {leftWidth, height}, true);
            if (ImGui::CollapsingHeader("Palette", ImGuiTreeNodeFlags_DefaultOpen))
                drawPalette(designer, services);
            ImGui::EndChild();
            ImGui::SameLine();
            ImGui::BeginChild("##center", {total - leftWidth - rightWidth - 16, height}, true,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            drawCanvas(designer, services, ImGui::GetContentRegionAvail());
            ImGui::EndChild();
            ImGui::SameLine();
            ImGui::BeginChild("##right", {rightWidth, height}, true);
            if (ImGui::CollapsingHeader("Hierarchy", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::BeginChild("##hierarchy-tree", {0, std::min(280.f, height * .4f)});
                drawHierarchy(designer, services);
                ImGui::EndChild();
            }
            if (ImGui::CollapsingHeader("Details", ImGuiTreeNodeFlags_DefaultOpen))
                drawDetails(designer, services);
            ImGui::EndChild();
        }
        (void)designTab;
    }
    // ---- Status line ----
    if (!problems.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, st::color::vec(st::color::error));
        ImGui::TextUnformatted(problems.front().c_str());
        ImGui::PopStyleColor();
    } else {
        ImGui::TextDisabled("Drag widgets from the Palette into the Hierarchy or onto the canvas. "
                            "Alt+click resets a field. Ctrl+Z / Ctrl+Y undo and redo.");
    }
    switch (drawCloseChangesPrompt(designer.closePrompt,
                                   std::filesystem::path(document.id).filename().string(),
                                   problems.empty())) {
    case CloseChoice::Save:
        if (save())
            document.open = false;
        break;
    case CloseChoice::Discard:
        document.asset = document.saved;
        document.open = false;
        break;
    default:
        break;
    }
    ImGui::End();
    return saved;
}

} // namespace fps::editor
