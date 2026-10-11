#include "projects/fps-editor/scene-panel.hpp"

#include "engine/scene/builtin-shapes.hpp"
#include "projects/fps-editor/editor-style.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace fps::editor {
namespace {
bool outlinerSubtreeMatches(const scene::Scene &scene, std::uint64_t parent,
                            const ImGuiTextFilter &filter) {
    for (const auto &entity : scene.entities()) {
        if (entity.parent != parent)
            continue;
        const char *type = entity.gameObject                                    ? "Game Object"
                           : scene::builtinShapeFromReference(entity.meshAsset) ? "Primitive"
                                                                                : "Static Mesh";
        if (filter.PassFilter(entity.name.c_str()) || filter.PassFilter(type) ||
            outlinerSubtreeMatches(scene, entity.id, filter))
            return true;
    }
    return false;
}
} // namespace

float drawOutliner(const scene::Scene &scene, std::uint64_t parent, const SelectionSet &selection,
                   const ImGuiTextFilter &filter, OutlinerEvents &events, float guideX,
                   OutlinerVisibility *visibility) {
    namespace ui = fps::editor::ui;
    float lastMiddle = -1;
    for (const auto &entity : scene.entities()) {
        if (entity.parent != parent)
            continue;
        const bool children =
            std::any_of(scene.entities().begin(), scene.entities().end(),
                        [&](const scene::Entity &child) { return child.parent == entity.id; });
        const char *type = entity.gameObject                                    ? "Game Object"
                           : scene::builtinShapeFromReference(entity.meshAsset) ? "Primitive"
                                                                                : "Static Mesh";
        const bool matches = filter.PassFilter(entity.name.c_str()) || filter.PassFilter(type);
        const bool descendantMatches = children && outlinerSubtreeMatches(scene, entity.id, filter);
        if (filter.IsActive() && !matches && !descendantMatches)
            continue;
        auto flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAllColumns |
                     ImGuiTreeNodeFlags_DefaultOpen;
        if (!children)
            flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
        const bool isSelected = selection.contains(entity.id);
        const bool primaryActive = isSelected && selection.primary() == entity.id;
        if (isSelected)
            flags |= ImGuiTreeNodeFlags_Selected;
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::PushID(std::to_string(entity.id).c_str());
        ImGui::AlignTextToFramePadding();
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        const bool open = ImGui::TreeNodeEx("##actor", flags);
        events.visible.push_back(entity.id);
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
            events.clicked = entity.id;
            events.shift = ImGui::GetIO().KeyShift;
            events.ctrl = ImGui::GetIO().KeyCtrl;
        }
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
            events.context = entity.id;
        const ImVec2 rowMin = ImGui::GetItemRectMin();
        const ImVec2 rowMax = ImGui::GetItemRectMax();
        const float middle = std::floor((rowMin.y + rowMax.y) * .5f) + .5f;
        auto *draw = ImGui::GetWindowDrawList();
        if (guideX >= 0) {
            draw->AddLine({guideX, middle}, {cursor.x + (children ? 1.f : 10.f), middle},
                          ui::color::separator);
            lastMiddle = middle;
        }
        const float textX = cursor.x + ImGui::GetFontSize() + 4;
        ui::drawIcon(draw,
                     entity.gameObject                                    ? ui::Icon::Document
                     : scene::builtinShapeFromReference(entity.meshAsset) ? ui::Icon::Primitive
                                                                          : ui::Icon::Mesh,
                     {textX + 7, middle},
                     primaryActive ? ui::color::activeObject
                     : isSelected  ? ui::color::selectedObject
                                   : ui::color::textTertiary,
                     14);
        const float textY = middle - ImGui::GetFontSize() * .5f;
        const bool rowHidden = visibility && visibility->hidden.count(entity.id) > 0;
        const bool rowLocked = visibility && visibility->locked.count(entity.id) > 0;
        draw->AddText({textX + 20, textY},
                      rowHidden ? ui::color::textTertiary : ui::color::textPrimary,
                      entity.name.c_str());
        const auto id = "#" + std::to_string(entity.id);
        draw->AddText({textX + 26 + ImGui::CalcTextSize(entity.name.c_str()).x, textY},
                      isSelected ? ui::color::textSecondary : ui::color::textTertiary, id.c_str());
        // Visibility and selectability toggles (session state, never saved with the scene).
        for (int toggleIndex = 0; toggleIndex < 2; ++toggleIndex) {
            ImGui::TableNextColumn();
            if (!visibility)
                continue;
            const bool isEye = toggleIndex == 0;
            ImGui::PushID(toggleIndex);
            const float side = 18;
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (ImGui::GetFrameHeight() - side) * .5f);
            ImU32 iconColor = ui::color::textSecondary;
            if (isEye && rowHidden)
                iconColor = ui::color::textDisabled;
            if (!isEye)
                iconColor = rowLocked ? ui::color::activeObject : ui::color::textDisabled;
            if (ui::toolButton(
                    {.id = isEye ? "eye" : "lock",
                     .icon = isEye ? (rowHidden ? ui::Icon::EyeOff : ui::Icon::Eye)
                                   : (rowLocked ? ui::Icon::Lock : ui::Icon::Unlock),
                     .tooltip = isEye ? (rowHidden ? "Show in viewport" : "Hide in viewport")
                                      : (rowLocked ? "Allow viewport selection"
                                                   : "Lock: block viewport selection"),
                     .active = false,
                     .size = {side, side},
                     .iconColor = iconColor,
                     .iconSize = 12})) {
                if (isEye)
                    events.toggledEye = entity.id;
                else
                    events.toggledLock = entity.id;
            }
            ImGui::PopID();
        }
        if (children && open) {
            const float childLast =
                drawOutliner(scene, entity.id, selection, filter, events,
                             cursor.x + ImGui::GetFontSize() * .5f + 2, visibility);
            if (childLast >= 0)
                draw->AddLine({cursor.x + ImGui::GetFontSize() * .5f + 2, rowMax.y},
                              {cursor.x + ImGui::GetFontSize() * .5f + 2, childLast},
                              ui::color::separator);
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    return lastMiddle;
}
} // namespace fps::editor
