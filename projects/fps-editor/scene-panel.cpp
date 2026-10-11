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
                   const ImGuiTextFilter &filter, OutlinerEvents &events, float guideX) {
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
        const bool isPrimary = selection.multiple() && selection.primary() == entity.id;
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
        // Type icons (Lucide, ADR 0062): spawn marker, light kind, sound emitter, Blueprint
        // instance, primitive or static mesh.
        const auto entityIcon = [&] {
            if (entity.playerStart)
                return ui::Icon::Video;
            if (entity.light)
                return entity.light->type == scene::LightType::Directional ||
                               entity.light->type == scene::LightType::Sky
                           ? ui::Icon::Sun
                           : ui::Icon::Light;
            if (entity.audio)
                return ui::Icon::Audio;
            if (entity.gameObject)
                return ui::Icon::Cube;
            return scene::builtinShapeFromReference(entity.meshAsset) ? ui::Icon::Primitive
                                                                      : ui::Icon::Mesh;
        }();
        ui::drawIcon(draw, entityIcon, {textX + 7, middle},
                     isPrimary    ? ui::color::accent
                     : isSelected ? ui::color::textPrimary
                                  : ui::color::textTertiary,
                     14);
        const float textY = middle - ImGui::GetFontSize() * .5f;
        draw->AddText({textX + 20, textY}, ui::color::textPrimary, entity.name.c_str());
        const auto id = "#" + std::to_string(entity.id);
        draw->AddText({textX + 26 + ImGui::CalcTextSize(entity.name.c_str()).x, textY},
                      isSelected ? ui::color::textSecondary : ui::color::textTertiary, id.c_str());
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(isSelected ? ui::color::textPrimary
                                                                       : ui::color::textTertiary));
        ImGui::TextUnformatted(type);
        ImGui::PopStyleColor();
        if (children && open) {
            const float childLast = drawOutliner(scene, entity.id, selection, filter, events,
                                                 cursor.x + ImGui::GetFontSize() * .5f + 2);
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
