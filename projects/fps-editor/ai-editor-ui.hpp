#pragma once

// ImGui panels for the Behavior Tree (.fpsbt) and Blackboard (.fpsbb) asset editors (issue #78).
// Editing works on an in-memory copy of the engine-owned asset; Save validates through the engine
// serializer and replaces the file atomically, so a rejected edit never touches the project. All
// structural operations go through projects/fps-editor/ai-editor.hpp, never through serialized
// text. During Play the behavior-tree panel can highlight the active branch and show the selected
// AI's live blackboard values.

#include "engine/ai/behavior-tree.hpp"
#include "engine/ai/blackboard.hpp"
#include "engine/scene/gameplay-assets.hpp"
#include "projects/fps-editor/ai-editor.hpp"
#include "projects/fps-editor/asset-window-host.hpp"
#include "projects/fps-editor/editor-style.hpp"
#include "projects/fps-editor/gameplay-asset-editors.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace fps::editor {

inline bool nodeTypeCombo(const char *id, ai::NodeType &type) {
    namespace ui = fps::editor::ui;
    bool changed = false;
    if (ui::beginCombo(id, ai::nodeTypeName(type))) {
        for (int value = 0; value <= static_cast<int>(ai::NodeType::ReloadWeapon); ++value) {
            const auto candidate = static_cast<ai::NodeType>(value);
            if (ImGui::Selectable(ai::nodeTypeName(candidate), candidate == type)) {
                type = candidate;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

inline bool blackboardKeyTypeCombo(const char *id, ai::BlackboardKeyType &type) {
    namespace ui = fps::editor::ui;
    bool changed = false;
    if (ui::beginCombo(id, ai::blackboardKeyTypeName(type))) {
        for (int value = 0; value <= static_cast<int>(ai::BlackboardKeyType::Name); ++value) {
            const auto candidate = static_cast<ai::BlackboardKeyType>(value);
            if (ImGui::Selectable(ai::blackboardKeyTypeName(candidate), candidate == type)) {
                type = candidate;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

inline bool comparisonCombo(const char *id, ai::Comparison &comparison) {
    namespace ui = fps::editor::ui;
    bool changed = false;
    if (ui::beginCombo(id, ai::comparisonName(comparison))) {
        for (int value = 0; value <= static_cast<int>(ai::Comparison::Contains); ++value) {
            const auto candidate = static_cast<ai::Comparison>(value);
            if (ImGui::Selectable(ai::comparisonName(candidate), candidate == comparison)) {
                comparison = candidate;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

inline bool abortModeCombo(const char *id, ai::AbortMode &abort) {
    namespace ui = fps::editor::ui;
    bool changed = false;
    if (ui::beginCombo(id, ai::abortModeName(abort))) {
        for (const auto candidate : {ai::AbortMode::None, ai::AbortMode::Self,
                                     ai::AbortMode::LowerPriority, ai::AbortMode::Both})
            if (ImGui::Selectable(ai::abortModeName(candidate), candidate == abort)) {
                abort = candidate;
                changed = true;
            }
        ImGui::EndCombo();
    }
    return changed;
}

inline bool finishModeCombo(const char *id, ai::FinishMode &finishMode) {
    namespace ui = fps::editor::ui;
    bool changed = false;
    if (ui::beginCombo(id, ai::finishModeName(finishMode))) {
        for (const auto candidate : {ai::FinishMode::Immediate, ai::FinishMode::Delayed})
            if (ImGui::Selectable(ai::finishModeName(candidate), candidate == finishMode)) {
                finishMode = candidate;
                changed = true;
            }
        ImGui::EndCombo();
    }
    return changed;
}

inline bool taskResultCombo(const char *id, ai::TaskResult &result) {
    namespace ui = fps::editor::ui;
    bool changed = false;
    if (ui::beginCombo(id, ai::taskResultName(result))) {
        for (const auto candidate : {ai::TaskResult::Success, ai::TaskResult::Failure})
            if (ImGui::Selectable(ai::taskResultName(candidate), candidate == result)) {
                result = candidate;
                changed = true;
            }
        ImGui::EndCombo();
    }
    return changed;
}

// --- Blackboard editor ---------------------------------------------------------------------------

struct BlackboardEditor {
    bool open = false;
    std::filesystem::path path;     // absolute
    std::filesystem::path relative; // project-relative, for titles and reload
    ai::BlackboardAsset asset;
    ai::BlackboardAsset saved;
    std::string error;
    bool closePrompt = false; // unsaved-changes prompt after the window was closed (ADR 0060)

    void openFile(const std::filesystem::path &absolute, const std::filesystem::path &project) {
        asset = saved = ai::parseBlackboard(scene::readTextAsset(absolute));
        path = absolute;
        relative = project;
        error.clear();
        open = true;
    }
    [[nodiscard]] bool dirty() const {
        return asset != saved;
    }
};

inline bool drawBlackboardEditor(BlackboardEditor &editor, std::string &status) {
    namespace ui = fps::editor::ui;
    if (!editor.open)
        return false;
    bool savedNow = false;
    const auto title = "Blackboard - " + editor.relative.generic_string() +
                       (editor.dirty() ? " *" : "") + "###blackboard-editor-" +
                       editor.relative.generic_string();
    const auto windowKey = "blackboard:" + editor.relative.generic_string();
    assetWindows().prepare(windowKey, {460, 480}, {130, 100});
    const bool visible = ImGui::Begin(title.c_str(), &editor.open, ImGuiWindowFlags_NoCollapse);
    assetWindows().record(windowKey);
    // Closing with unsaved changes asks first instead of dropping the edits.
    if (!editor.open && editor.dirty()) {
        editor.open = true;
        editor.closePrompt = true;
    }
    if (!visible) {
        ImGui::End();
        return false;
    }
    const float labelWidth = ui::propertyLabelWidth(ImGui::GetContentRegionAvail().x) + 24;

    {
        std::array<char, 128> name{};
        std::snprintf(name.data(), name.size(), "%s", editor.asset.name.c_str());
        ui::propertyLabel("Name", labelWidth);
        if (ImGui::InputText("##name", name.data(), name.size()))
            editor.asset.name = name.data();
    }

    ImGui::TextDisabled("Keys (%zu)", editor.asset.entries.size());
    ImGui::BeginChild("##blackboard-keys", {0, ImGui::GetContentRegionAvail().y - 90});
    std::optional<std::size_t> remove;
    for (std::size_t index = 0; index < editor.asset.entries.size(); ++index) {
        auto &entry = editor.asset.entries[index];
        ImGui::PushID(static_cast<int>(index));
        std::array<char, 128> name{};
        std::snprintf(name.data(), name.size(), "%s", entry.name.c_str());
        ImGui::SetNextItemWidth(-220);
        if (ImGui::InputText("##entry-name", name.data(), name.size()))
            entry.name = name.data();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(150);
        (void)blackboardKeyTypeCombo("##entry-type", entry.type);
        ImGui::SameLine();
        if (ui::toolButton({.id = "remove-key",
                            .icon = ui::Icon::Stop,
                            .tooltip = "Remove key",
                            .size = {24, 24},
                            .iconSize = 10}))
            remove = index;
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (remove)
        (void)removeKey(editor.asset, *remove);

    ImGui::BeginDisabled(editor.asset.entries.size() >= 64);
    if (ImGui::Button("Add Key", {110, 28})) {
        for (int suffix = 1;; ++suffix) {
            const std::string candidate = "Key" + std::to_string(suffix);
            if (addKey(editor.asset, candidate, ai::BlackboardKeyType::Bool))
                break;
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    const auto save = [&] {
        try {
            const auto problems = ai::validateBlackboard(editor.asset);
            if (!problems.empty())
                throw std::invalid_argument(problems.front());
            scene::saveTextAsset(editor.path, ai::serializeBlackboard(editor.asset));
            editor.saved = editor.asset;
            editor.error.clear();
            status = "Saved blackboard " + editor.relative.generic_string();
            savedNow = true;
        } catch (const std::exception &failure) {
            editor.error = failure.what();
        }
    };
    ImGui::BeginDisabled(!editor.dirty());
    if (ImGui::Button("Save", {110, 28}))
        save();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!editor.dirty());
    if (ImGui::Button("Revert", {110, 28}))
        editor.asset = editor.saved;
    ImGui::EndDisabled();
    if (!editor.error.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::error));
        ImGui::TextWrapped("%s", editor.error.c_str());
        ImGui::PopStyleColor();
    }
    switch (drawCloseChangesPrompt(editor.closePrompt, editor.relative.filename().string(),
                                   ai::validateBlackboard(editor.asset).empty())) {
    case CloseChoice::Save:
        save();
        if (editor.error.empty())
            editor.open = false;
        break;
    case CloseChoice::Discard:
        editor.asset = editor.saved;
        editor.open = false;
        break;
    default:
        break;
    }
    ImGui::End();
    return savedNow;
}

// --- Behavior tree editor ------------------------------------------------------------------------

struct BehaviorTreeEditor {
    bool open = false;
    std::filesystem::path path;
    std::filesystem::path relative;
    ai::BehaviorTreeAsset asset;
    ai::BehaviorTreeAsset saved;
    NodePath selected;
    std::string error;
    bool closePrompt = false; // unsaved-changes prompt after the window was closed (ADR 0060)

    void openFile(const std::filesystem::path &absolute, const std::filesystem::path &project) {
        asset = saved = ai::parseBehaviorTree(scene::readTextAsset(absolute));
        path = absolute;
        relative = project;
        selected.clear();
        error.clear();
        open = true;
    }
    [[nodiscard]] bool dirty() const {
        return asset != saved;
    }
};

namespace {

NodePath parentOf(const NodePath &path) {
    if (path.empty())
        return {};
    auto parent = path;
    parent.pop_back();
    return parent;
}

ai::BehaviorTreeNode makeNode(ai::NodeType type, const char *name) {
    ai::BehaviorTreeNode node;
    node.type = type;
    node.name = name;
    return node;
}

// The numeric property a node exposes in its `numberA` slot, if any.
const char *numberALabel(ai::NodeType type) {
    switch (type) {
    case ai::NodeType::Cooldown:
        return "Cooldown (s)";
    case ai::NodeType::TimeLimit:
        return "Time Limit (s)";
    case ai::NodeType::UpdateTarget:
    case ai::NodeType::DefaultFocus:
        return "Tick Interval (s)";
    case ai::NodeType::MoveTo:
    case ai::NodeType::IsAtLocation:
        return "Acceptance Radius (m)";
    case ai::NodeType::Wait:
        return "Wait (s)";
    case ai::NodeType::FindRandomLocation:
        return "Min Distance (m)";
    case ai::NodeType::FindCoverLocation:
        return "Search Radius (m)";
    case ai::NodeType::FindStrafeLocation:
        return "Strafe Step (m)";
    default:
        return nullptr;
    }
}

// The numeric property a node exposes in its `numberB` slot, if any.
const char *numberBLabel(ai::NodeType type) {
    switch (type) {
    case ai::NodeType::MoveTo:
        return "Re-path Distance (m)";
    case ai::NodeType::FindRandomLocation:
        return "Max Distance (m, 0 = anywhere)";
    case ai::NodeType::FindStrafeLocation:
        return "Keep Distance (m)";
    default:
        return nullptr;
    }
}

bool nodeNeedsKey(ai::NodeType type) {
    return type == ai::NodeType::BlackboardCondition || type == ai::NodeType::IsAtLocation ||
           type == ai::NodeType::UpdateTarget || type == ai::NodeType::DefaultFocus ||
           type == ai::NodeType::RotateToFace || type == ai::NodeType::WaitBlackboardTime ||
           type == ai::NodeType::MoveTo || type == ai::NodeType::SetBlackboardValue ||
           type == ai::NodeType::FindRandomLocation || type == ai::NodeType::FindCoverLocation ||
           type == ai::NodeType::FindStrafeLocation;
}

void renderTree(const ai::BehaviorTreeNode &node, const NodePath &path, NodePath &selected,
                const std::set<std::string> &activeNames, int &idCounter) {
    namespace ui = fps::editor::ui;
    ImGui::PushID(idCounter++);
    const bool isSelected = path == selected;
    const bool isActive = activeNames.count(node.name) != 0;
    const std::string label = std::string(ai::nodeTypeName(node.type)) + "  " +
                              (node.name.empty() ? "(unnamed)" : node.name);
    if (isActive)
        ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::accent));
    if (ImGui::Selectable(label.c_str(), isSelected))
        selected = path;
    if (isActive)
        ImGui::PopStyleColor();
    if (isActive && ImGui::IsItemHovered())
        ImGui::SetTooltip("Active during Play");
    ImGui::PopID();

    ImGui::Indent(16.f);
    for (std::size_t index = 0; index < node.children.size(); ++index) {
        auto childPath = path;
        childPath.push_back(index);
        renderTree(node.children[index], childPath, selected, activeNames, idCounter);
    }
    ImGui::Unindent(16.f);
}

bool editString(const char *label, std::string &value, float labelWidth,
                const char *id = "##text") {
    namespace ui = fps::editor::ui;
    std::array<char, 256> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "%s", value.c_str());
    ui::propertyLabel(label, labelWidth);
    if (ImGui::InputText(id, buffer.data(), buffer.size())) {
        value = buffer.data();
        return true;
    }
    return false;
}

bool editValue(std::optional<ai::BlackboardValue> &value, float labelWidth) {
    namespace ui = fps::editor::ui;
    bool changed = false;
    bool hasValue = value.has_value();
    ui::propertyLabel("Value", labelWidth);
    if (ImGui::Checkbox("##has-value", &hasValue)) {
        if (hasValue)
            value = false;
        else
            value.reset();
        changed = true;
    }
    if (!value)
        return changed;

    constexpr const char *typeNames[]{"bool", "int", "float", "vector", "entity", "name"};
    int typeIndex = static_cast<int>(value->index());
    ui::propertyLabel("Value Type", labelWidth);
    if (ui::beginCombo("##value-type", typeNames[typeIndex])) {
        for (int index = 0; index < 6; ++index) {
            if (ImGui::Selectable(typeNames[index], index == typeIndex) && index != typeIndex) {
                switch (index) {
                case 0:
                    *value = false;
                    break;
                case 1:
                    *value = std::int64_t{0};
                    break;
                case 2:
                    *value = 0.f;
                    break;
                case 3:
                    *value = core::Vec3{};
                    break;
                case 4:
                    *value = std::uint64_t{0};
                    break;
                default:
                    *value = std::string{};
                    break;
                }
                typeIndex = index;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }

    ui::propertyLabel("Value", labelWidth);
    if (std::holds_alternative<bool>(*value)) {
        auto &v = std::get<bool>(*value);
        changed |= ImGui::Checkbox("##value", &v);
    } else if (std::holds_alternative<std::int64_t>(*value)) {
        changed |=
            ImGui::InputScalar("##value", ImGuiDataType_S64, &std::get<std::int64_t>(*value));
    } else if (std::holds_alternative<float>(*value)) {
        changed |= ui::dragFloat("##value", &std::get<float>(*value), 0, .1f, -1e6f, 1e6f);
    } else if (std::holds_alternative<core::Vec3>(*value)) {
        auto &v = std::get<core::Vec3>(*value);
        const float defaults[3]{0, 0, 0};
        changed |= ui::vectorField("##value", &v.x, defaults, .1f, -1e6f, 1e6f);
    } else if (std::holds_alternative<std::uint64_t>(*value)) {
        changed |=
            ImGui::InputScalar("##value", ImGuiDataType_U64, &std::get<std::uint64_t>(*value));
    } else {
        auto &v = std::get<std::string>(*value);
        std::array<char, 256> buffer{};
        std::snprintf(buffer.data(), buffer.size(), "%s", v.c_str());
        if (ImGui::InputText("##value", buffer.data(), buffer.size())) {
            v = buffer.data();
            changed = true;
        }
    }
    return changed;
}

} // namespace

inline bool drawBehaviorTreeEditor(BehaviorTreeEditor &editor, std::string &status,
                                   const ai::Blackboard *liveBlackboard,
                                   const ai::BehaviorTreeDebugState *liveDebug,
                                   std::uint64_t liveEntityId) {
    namespace ui = fps::editor::ui;
    if (!editor.open)
        return false;
    bool savedNow = false;
    const auto title = "Behavior Tree - " + editor.relative.generic_string() +
                       (editor.dirty() ? " *" : "") + "###behavior-tree-editor-" +
                       editor.relative.generic_string();
    const auto windowKey = "behavior-tree:" + editor.relative.generic_string();
    assetWindows().prepare(windowKey, {920, 560}, {150, 110});
    const bool visible = ImGui::Begin(title.c_str(), &editor.open, ImGuiWindowFlags_NoCollapse);
    assetWindows().record(windowKey);
    if (!editor.open && editor.dirty()) {
        editor.open = true;
        editor.closePrompt = true;
    }
    if (!visible) {
        ImGui::End();
        return false;
    }

    // Root name + a live-branch hint during Play.
    const float labelWidth = ui::propertyLabelWidth(ImGui::GetContentRegionAvail().x) + 24;
    {
        std::array<char, 128> name{};
        std::snprintf(name.data(), name.size(), "%s", editor.asset.name.c_str());
        ui::propertyLabel("Name", labelWidth);
        if (ImGui::InputText("##name", name.data(), name.size()))
            editor.asset.name = name.data();
    }

    const bool playing = liveDebug != nullptr && liveBlackboard != nullptr;
    const bool debugMatches =
        playing &&
        behaviorTreeDebugMatchesAsset(editor.relative.generic_string(), liveDebug->assetPath);
    if (playing) {
        ImGui::TextDisabled("Live bot #%llu runs %s", static_cast<unsigned long long>(liveEntityId),
                            liveDebug->assetPath.c_str());
        if (debugMatches)
            ImGui::TextDisabled(
                "The active branch is highlighted below while its tasks are Running.");
        else
            ImGui::TextDisabled("Open the running tree asset to see its active-node highlights.");
    }

    ImGui::Columns(2, "##bt-columns", true);
    // Left column: node tree.
    {
        ImGui::BeginChild("##bt-tree", {0, ImGui::GetContentRegionAvail().y - 48});
        std::set<std::string> activeNames;
        if (debugMatches)
            activeNames.insert(liveDebug->activePath.begin(), liveDebug->activePath.end());
        int idCounter = 0;
        renderTree(editor.asset.root, {}, editor.selected, activeNames, idCounter);
        ImGui::EndChild();
        ImGui::NextColumn();
    }
    // Right column: details + live blackboard.
    {
        ImGui::BeginChild("##bt-details", {0, ImGui::GetContentRegionAvail().y - 48});
        auto *node = findNode(editor.asset, editor.selected);
        if (!node) {
            editor.selected.clear();
            node = &editor.asset.root;
        }

        ImGui::TextDisabled("Selected Node");
        {
            std::array<char, 128> name{};
            std::snprintf(name.data(), name.size(), "%s", node->name.c_str());
            ui::propertyLabel("Name", labelWidth);
            if (ImGui::InputText("##node-name", name.data(), name.size()))
                node->name = name.data();
        }
        ui::propertyLabel("Type", labelWidth);
        (void)nodeTypeCombo("##node-type", node->type);
        if (node->type != ai::NodeType::Sequence)
            node->memory = false; // only a Sequence can have memory

        // Structural edits.
        ImGui::Dummy({0, 4});
        const bool isRoot = editor.selected.empty();
        const bool canAddChild = !ai::isTask(node->type);
        ImGui::BeginDisabled(!canAddChild);
        if (ImGui::Button("Add Child", {110, 0}) &&
            addChild(editor.asset, editor.selected, node->children.size(),
                     makeNode(ai::NodeType::Wait, "Wait"))) {
            auto child = editor.selected;
            child.push_back(node->children.size() - 1);
            editor.selected = child;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(isRoot);
        if (ImGui::Button("Remove", {110, 0})) {
            const auto parent = parentOf(editor.selected);
            const auto index = editor.selected.back();
            if (removeChild(editor.asset, parent, index))
                editor.selected = parent;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(isRoot || editor.selected.back() == 0);
        if (ImGui::Button("Up", {70, 0})) {
            const auto parent = parentOf(editor.selected);
            const auto index = editor.selected.back();
            if (reorderChild(editor.asset, parent, index, index - 1))
                editor.selected.back() = index - 1;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        {
            const auto parent = findNode(editor.asset, parentOf(editor.selected));
            const auto last = parent ? parent->children.size() - 1 : 0;
            ImGui::BeginDisabled(isRoot || editor.selected.back() >= last);
            if (ImGui::Button("Down", {70, 0})) {
                const auto parentPath = parentOf(editor.selected);
                const auto index = editor.selected.back();
                if (reorderChild(editor.asset, parentPath, index, index + 1))
                    editor.selected.back() = index + 1;
            }
            ImGui::EndDisabled();
        }

        // Decorators + services.
        ImGui::Separator();
        ImGui::TextDisabled("Decorators");
        std::optional<std::size_t> pendingRemoveDecorator;
        for (std::size_t index = 0; index < node->decorators.size(); ++index) {
            ImGui::PushID(static_cast<int>(index));
            ImGui::TextUnformatted(ai::nodeTypeName(node->decorators[index].type));
            ImGui::SameLine(ImGui::GetContentRegionMax().x - 26);
            if (ui::toolButton({.id = "remove-decorator",
                                .icon = ui::Icon::Stop,
                                .tooltip = "Remove decorator",
                                .size = {22, 22},
                                .iconSize = 10}))
                pendingRemoveDecorator = index;
            ImGui::PopID();
        }
        if (pendingRemoveDecorator)
            (void)removeDecorator(editor.asset, editor.selected, *pendingRemoveDecorator);
        if (ImGui::Button("Add Decorator", {130, 0}) &&
            addDecorator(editor.asset, editor.selected,
                         makeNode(ai::NodeType::BlackboardCondition, "Condition"))) {
        }

        ImGui::Dummy({0, 4});
        ImGui::TextDisabled("Services");
        std::optional<std::size_t> pendingRemoveService;
        for (std::size_t index = 0; index < node->services.size(); ++index) {
            ImGui::PushID(static_cast<int>(index));
            ImGui::TextUnformatted(ai::nodeTypeName(node->services[index].type));
            ImGui::SameLine(ImGui::GetContentRegionMax().x - 26);
            if (ui::toolButton({.id = "remove-service",
                                .icon = ui::Icon::Stop,
                                .tooltip = "Remove service",
                                .size = {22, 22},
                                .iconSize = 10}))
                pendingRemoveService = index;
            ImGui::PopID();
        }
        if (pendingRemoveService)
            (void)removeService(editor.asset, editor.selected, *pendingRemoveService);
        if (ImGui::Button("Add Service", {130, 0}) &&
            addService(editor.asset, editor.selected,
                       makeNode(ai::NodeType::UpdateTarget, "Service"))) {
        }

        // Type-specific properties.
        ImGui::Separator();
        if (nodeNeedsKey(node->type))
            (void)editString("Key", node->key, labelWidth, "##node-key");
        if (node->type == ai::NodeType::SetBlackboardValue ||
            node->type == ai::NodeType::FindCoverLocation ||
            node->type == ai::NodeType::FindStrafeLocation)
            (void)editString("Source Key", node->sourceKey, labelWidth, "##node-source-key");
        if (node->type == ai::NodeType::UpdateTarget ||
            node->type == ai::NodeType::FindStrafeLocation)
            (void)editString("Result Key", node->resultKey, labelWidth, "##node-result-key");
        if (node->type == ai::NodeType::BlackboardCondition) {
            ui::propertyLabel("Comparison", labelWidth);
            (void)comparisonCombo("##node-comparison", node->comparison);
        }
        if (node->type == ai::NodeType::BlackboardCondition ||
            node->type == ai::NodeType::SetBlackboardValue)
            (void)editValue(node->value, labelWidth);
        if (const char *numberLabel = numberALabel(node->type)) {
            ui::propertyLabel(numberLabel, labelWidth);
            (void)ui::dragFloat("##node-number", &node->numberA, 0, .1f, -1e6f, 1e6f);
        }
        if (const char *numberLabel = numberBLabel(node->type)) {
            ui::propertyLabel(numberLabel, labelWidth);
            (void)ui::dragFloat("##node-number-b", &node->numberB, 0, .1f, -1e6f, 1e6f);
        }
        if (node->type == ai::NodeType::Sequence) {
            ui::propertyLabel("Memory", labelWidth);
            (void)ImGui::Checkbox("##node-memory", &node->memory);
        }
        if (node->type == ai::NodeType::Loop) {
            ui::propertyLabel("Loop Count", labelWidth);
            (void)ui::dragInt("##node-loop", &node->integerA, 1, .1f, -1, 1000000);
        }
        if (ai::isDecorator(node->type)) {
            ui::propertyLabel("Abort", labelWidth);
            (void)abortModeCombo("##node-abort", node->abort);
        }
        if (node->type == ai::NodeType::SimpleParallel) {
            ui::propertyLabel("Finish Mode", labelWidth);
            (void)finishModeCombo("##node-finish", node->finishMode);
        }
        if (node->type == ai::NodeType::FinishWithResult) {
            ui::propertyLabel("Result", labelWidth);
            (void)taskResultCombo("##node-result", node->result);
        }
        if (node->type == ai::NodeType::RunGraph)
            (void)editString("Graph", node->asset, labelWidth, "##node-graph");
        else if (node->type == ai::NodeType::PlayAnimation)
            (void)editString("Animation", node->asset, labelWidth, "##node-animation");

        // Live blackboard for the selected AI during Play.
        if (playing) {
            ImGui::Separator();
            if (ImGui::CollapsingHeader("Live Blackboard", ImGuiTreeNodeFlags_DefaultOpen)) {
                for (const auto &entry : liveBlackboard->entries()) {
                    const auto value = liveBlackboard->get(entry.name);
                    ImGui::TextUnformatted(entry.name.c_str());
                    ImGui::SameLine(180);
                    ImGui::TextColored(ui::color::vec(ui::color::textSecondary), "%s",
                                       value ? ai::blackboardValueToString(*value).c_str() : "?");
                }
            }
        }
        ImGui::EndChild();
    }
    ImGui::Columns(1);

    const auto problems = ai::validateBehaviorTree(editor.asset);
    const auto save = [&] {
        try {
            scene::saveTextAsset(editor.path, ai::serializeBehaviorTree(editor.asset));
            editor.saved = editor.asset;
            editor.error.clear();
            status = "Saved behavior tree " + editor.relative.generic_string();
            savedNow = true;
        } catch (const std::exception &failure) {
            editor.error = failure.what();
        }
    };
    ImGui::BeginDisabled(!problems.empty() || !editor.dirty());
    if (ImGui::Button("Save", {110, 28}))
        save();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!editor.dirty());
    if (ImGui::Button("Revert", {110, 28})) {
        editor.asset = editor.saved;
        editor.selected.clear();
    }
    ImGui::EndDisabled();
    const auto &message = !problems.empty() ? problems.front() : editor.error;
    if (!message.empty()) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::error));
        ImGui::TextWrapped("%s", message.c_str());
        ImGui::PopStyleColor();
    }
    switch (drawCloseChangesPrompt(editor.closePrompt, editor.relative.filename().string(),
                                   problems.empty())) {
    case CloseChoice::Save:
        save();
        if (editor.error.empty())
            editor.open = false;
        break;
    case CloseChoice::Discard:
        editor.asset = editor.saved;
        editor.selected.clear();
        editor.open = false;
        break;
    default:
        break;
    }
    ImGui::End();
    return savedNow;
}

// --- Create helpers ------------------------------------------------------------------------------

inline std::filesystem::path createBlackboardAsset(const std::filesystem::path &assetRoot,
                                                   std::filesystem::path folder) {
    if (folder.empty())
        folder = "ai";
    std::filesystem::path relative;
    for (int suffix = 1;; ++suffix) {
        relative =
            folder / ("new-blackboard" +
                      (suffix > 1 ? "-" + std::to_string(suffix) : std::string()) + ".fpsbb");
        if (!std::filesystem::exists(assetRoot / relative))
            break;
    }
    std::filesystem::create_directories((assetRoot / relative).parent_path());
    ai::BlackboardAsset asset;
    asset.name = "New Blackboard";
    scene::saveTextAsset(assetRoot / relative, ai::serializeBlackboard(asset));
    assetCatalog().invalidate();
    return relative.generic_string();
}

inline std::filesystem::path createBehaviorTreeAsset(const std::filesystem::path &assetRoot,
                                                     std::filesystem::path folder) {
    if (folder.empty())
        folder = "ai";
    std::filesystem::path relative;
    for (int suffix = 1;; ++suffix) {
        relative =
            folder / ("new-behavior-tree" +
                      (suffix > 1 ? "-" + std::to_string(suffix) : std::string()) + ".fpsbt");
        if (!std::filesystem::exists(assetRoot / relative))
            break;
    }
    std::filesystem::create_directories((assetRoot / relative).parent_path());
    ai::BehaviorTreeAsset asset;
    asset.name = "New Behavior Tree";
    asset.root = makeNode(ai::NodeType::Selector, "Root");
    asset.root.children.push_back(makeNode(ai::NodeType::Wait, "Wait"));
    scene::saveTextAsset(assetRoot / relative, ai::serializeBehaviorTree(asset));
    assetCatalog().invalidate();
    return relative.generic_string();
}

} // namespace fps::editor
