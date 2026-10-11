#pragma once

// Dedicated asset editors for typed data tables (.fpstable) and the gameplay tag registry
// (.fptags). Both edit an in-memory copy, validate through the engine loaders on save and replace
// the file atomically, so a rejected edit never touches the project.

#include "engine/gameplay/gameplay-tags.hpp"
#include "engine/resources/data-table.hpp"
#include "projects/fps-editor/asset-window-host.hpp"
#include "projects/fps-editor/editor-style.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace fps::editor {

struct DataTableEditor {
    bool open = false;
    std::filesystem::path path;     // absolute
    std::filesystem::path relative; // project-relative, for titles and reload
    resources::DataTable table;
    resources::DataTable saved;
    std::string error;
    bool closePrompt = false; // Closed with unsaved changes: ask in the editor's own window.

    void openFile(const std::filesystem::path &absolute, const std::filesystem::path &project) {
        path = absolute;
        relative = project;
        error.clear();
        table = saved = resources::loadDataTable(absolute);
        open = true;
    }
    [[nodiscard]] bool dirty() const {
        return resources::serializeDataTable(table) != resources::serializeDataTable(saved);
    }
};

struct GameplayTagEditor {
    bool open = false;
    std::filesystem::path path;
    std::filesystem::path relative;
    std::vector<std::string> names;
    std::vector<std::string> saved;
    std::array<char, 128> newTag{};
    std::string error;
    bool closePrompt = false; // Closed with unsaved changes: ask in the editor's own window.

    void openFile(const std::filesystem::path &absolute, const std::filesystem::path &project) {
        gameplay::GameplayTagRegistry registry;
        registry.load(absolute);
        names.clear();
        for (const auto &tag : registry.tags())
            names.push_back(tag.name);
        saved = names;
        path = absolute;
        relative = project;
        error.clear();
        newTag.fill('\0');
        open = true;
    }
    [[nodiscard]] bool dirty() const {
        return names != saved;
    }
};

namespace detail {
inline bool validationSafe(const resources::DataTable &table, std::string &message) {
    try {
        resources::validateDataTable(table);
        message.clear();
        return true;
    } catch (const std::exception &failure) {
        message = failure.what();
        return false;
    }
}
} // namespace detail

// Returns true after a successful save so the caller can reload the resource.
// Values for a newly added row; also what Alt+click resets a cell to.
inline resources::BotTuningRow newBotTuningRow() {
    return {"NewBot", 2.5f, 30, .35f, 3, 7};
}

inline bool drawDataTableEditor(DataTableEditor &editor, std::string &status) {
    namespace ui = fps::editor::ui;
    if (!editor.open)
        return false;
    bool savedNow = false;
    const auto title = assetWindowTitle(editor.relative.filename().string(), "Data Table") +
                       (editor.dirty() ? " *" : "") + "###data-table-editor";
    const auto windowKey = "table:" + editor.relative.generic_string();
    assetWindows().prepare(windowKey, {820, 360}, {140, 110});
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
    ImGui::TextDisabled("Schema: BotTuning  |  %zu rows", editor.table.botTuningRows.size());
    std::optional<std::size_t> removeRow;
    std::optional<std::size_t> duplicateRow;
    constexpr auto tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
    if (ImGui::BeginTable("##bot-tuning", 7, tableFlags,
                          {0, ImGui::GetContentRegionAvail().y - 64})) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.6f);
        ImGui::TableSetupColumn("Speed (m/s)");
        ImGui::TableSetupColumn("Perception (m)");
        ImGui::TableSetupColumn("Reaction (s)");
        ImGui::TableSetupColumn("Aim Error (deg)");
        ImGui::TableSetupColumn("Engage (m)");
        ImGui::TableSetupColumn("##actions", ImGuiTableColumnFlags_WidthFixed, 56);
        ImGui::TableHeadersRow();
        for (std::size_t index = 0; index < editor.table.botTuningRows.size(); ++index) {
            auto &row = editor.table.botTuningRows[index];
            ImGui::PushID(static_cast<int>(index));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            std::array<char, 65> name{};
            std::snprintf(name.data(), name.size(), "%s", row.name.c_str());
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputText("##name", name.data(), name.size()))
                row.name = name.data();
            const auto field = [](const char *id, float *value, float resetValue, float minimum,
                                  float maximum, float speed) {
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-1);
                ui::dragFloat(id, value, resetValue, speed, minimum, maximum, "%.2f",
                              ImGuiSliderFlags_AlwaysClamp);
            };
            const auto defaults = newBotTuningRow();
            field("##speed", &row.speed, defaults.speed, .1f, 10, .05f);
            field("##perception", &row.perceptionRange, defaults.perceptionRange, 1, 100, .25f);
            field("##reaction", &row.reactionSeconds, defaults.reactionSeconds, 0, 10, .01f);
            field("##aim", &row.aimErrorDegrees, defaults.aimErrorDegrees, 0, 45, .1f);
            field("##engage", &row.engageDistance, defaults.engageDistance, 1, row.perceptionRange,
                  .1f);
            ImGui::TableNextColumn();
            if (ui::toolButton({.id = "duplicate-row",
                                .icon = ui::Icon::AddActor,
                                .tooltip = "Duplicate row",
                                .size = {24, 24},
                                .iconSize = 14}))
                duplicateRow = index;
            ImGui::SameLine(0, 2);
            ImGui::BeginDisabled(editor.table.botTuningRows.size() <= 1);
            if (ui::toolButton({.id = "remove-row",
                                .icon = ui::Icon::Stop,
                                .tooltip = "Delete row (a table keeps at least one row)",
                                .size = {24, 24},
                                .iconSize = 10}))
                removeRow = index;
            ImGui::EndDisabled();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (duplicateRow) {
        auto copy = editor.table.botTuningRows[*duplicateRow];
        auto base = copy.name.substr(0, 60);
        for (int suffix = 2;; ++suffix) {
            copy.name = base + "_" + std::to_string(suffix);
            if (std::none_of(editor.table.botTuningRows.begin(), editor.table.botTuningRows.end(),
                             [&](const auto &row) { return row.name == copy.name; }))
                break;
        }
        editor.table.botTuningRows.insert(editor.table.botTuningRows.begin() +
                                              static_cast<std::ptrdiff_t>(*duplicateRow) + 1,
                                          copy);
    }
    if (removeRow)
        editor.table.botTuningRows.erase(editor.table.botTuningRows.begin() +
                                         static_cast<std::ptrdiff_t>(*removeRow));
    std::string validation;
    const bool valid = detail::validationSafe(editor.table, validation);
    if (ImGui::Button("Add Row", {110, 28})) {
        auto row = newBotTuningRow();
        for (int suffix = 2;
             std::any_of(editor.table.botTuningRows.begin(), editor.table.botTuningRows.end(),
                         [&](const auto &existing) { return existing.name == row.name; });
             ++suffix)
            row.name = "NewBot_" + std::to_string(suffix);
        editor.table.botTuningRows.push_back(row);
    }
    ImGui::SameLine();
    const auto save = [&] {
        try {
            resources::saveDataTable(editor.path, editor.table);
            editor.saved = editor.table;
            editor.error.clear();
            status = "Saved data table " + editor.relative.generic_string();
            savedNow = true;
        } catch (const std::exception &failure) {
            editor.error = failure.what();
        }
    };
    ImGui::BeginDisabled(!valid || !editor.dirty());
    if (ImGui::Button("Save", {110, 28}))
        save();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!editor.dirty());
    if (ImGui::Button("Revert", {110, 28}))
        editor.table = editor.saved;
    ImGui::EndDisabled();
    const auto &message = !valid ? validation : editor.error;
    if (!message.empty()) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::error));
        ImGui::TextWrapped("%s", message.c_str());
        ImGui::PopStyleColor();
    }
    switch (
        drawCloseChangesPrompt(editor.closePrompt, editor.relative.filename().string(), valid)) {
    case CloseChoice::Save:
        save();
        if (editor.error.empty())
            editor.open = false;
        break;
    case CloseChoice::Discard:
        editor.table = editor.saved;
        editor.open = false;
        break;
    default:
        break;
    }
    ImGui::End();
    return savedNow;
}

inline bool drawGameplayTagEditor(GameplayTagEditor &editor, std::string &status) {
    namespace ui = fps::editor::ui;
    if (!editor.open)
        return false;
    bool savedNow = false;
    const auto title = assetWindowTitle(editor.relative.filename().string(), "Gameplay Tags") +
                       (editor.dirty() ? " *" : "") + "###gameplay-tag-editor";
    const auto windowKey = "tags:" + editor.relative.generic_string();
    assetWindows().prepare(windowKey, {460, 480}, {160, 130});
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
    ImGui::TextDisabled("Hierarchical tags, e.g. Gameplay.Bot.Starter. Parents come first.");
    ImGui::SetNextItemWidth(-130);
    const bool submitted =
        ImGui::InputTextWithHint("##new-tag", "New tag (Parent.Child)", editor.newTag.data(),
                                 editor.newTag.size(), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    const std::string candidate(editor.newTag.data());
    if ((ImGui::Button("Add Tag", {120, 0}) || submitted) && !candidate.empty()) {
        // Insert missing parents first so the registry stays loadable.
        std::vector<std::string> chain;
        for (std::size_t dot = candidate.find('.'); dot != std::string::npos;
             dot = candidate.find('.', dot + 1))
            chain.push_back(candidate.substr(0, dot));
        chain.push_back(candidate);
        auto next = editor.names;
        for (const auto &name : chain)
            if (std::find(next.begin(), next.end(), name) == next.end())
                next.push_back(name);
        try {
            (void)gameplay::GameplayTagRegistry::serialize(next);
            std::stable_sort(next.begin(), next.end());
            editor.names = std::move(next);
            editor.newTag.fill('\0');
            editor.error.clear();
        } catch (const std::exception &failure) {
            editor.error = failure.what();
        }
    }
    ImGui::Separator();
    std::optional<std::string> removePrefix;
    ImGui::BeginChild("##tag-list", {0, ImGui::GetContentRegionAvail().y - 40});
    for (const auto &name : editor.names) {
        const auto depth = static_cast<float>(std::count(name.begin(), name.end(), '.'));
        ImGui::PushID(name.c_str());
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + depth * 16);
        const auto leaf =
            name.substr(name.rfind('.') == std::string::npos ? 0 : name.rfind('.') + 1);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(leaf.c_str());
        ImGui::SetItemTooltip("%s", name.c_str());
        ImGui::SameLine(ImGui::GetContentRegionMax().x - 54);
        if (ui::toolButton({.id = "add-child",
                            .icon = ui::Icon::AddActor,
                            .tooltip = "Add child tag",
                            .size = {24, 24},
                            .iconSize = 14}))
            std::snprintf(editor.newTag.data(), editor.newTag.size(), "%s.", name.c_str());
        ImGui::SameLine(0, 2);
        if (ui::toolButton({.id = "remove-tag",
                            .icon = ui::Icon::Stop,
                            .tooltip = "Remove tag and its children",
                            .size = {24, 24},
                            .iconSize = 10}))
            removePrefix = name;
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (removePrefix) {
        const auto prefix = *removePrefix;
        std::erase_if(editor.names, [&](const std::string &name) {
            return name == prefix || name.rfind(prefix + ".", 0) == 0;
        });
    }
    const auto save = [&] {
        try {
            gameplay::GameplayTagRegistry::save(editor.path, editor.names);
            editor.saved = editor.names;
            editor.error.clear();
            status = "Saved gameplay tags " + editor.relative.generic_string();
            savedNow = true;
        } catch (const std::exception &failure) {
            editor.error = failure.what();
        }
    };
    ImGui::BeginDisabled(!editor.dirty());
    if (ImGui::Button("Save", {110, 28}))
        save();
    ImGui::SameLine();
    if (ImGui::Button("Revert", {110, 28}))
        editor.names = editor.saved;
    ImGui::EndDisabled();
    if (!editor.error.empty()) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::error));
        ImGui::TextWrapped("%s", editor.error.c_str());
        ImGui::PopStyleColor();
    }
    switch (drawCloseChangesPrompt(editor.closePrompt, editor.relative.filename().string(), true)) {
    case CloseChoice::Save:
        save();
        if (editor.error.empty())
            editor.open = false;
        break;
    case CloseChoice::Discard:
        editor.names = editor.saved;
        editor.open = false;
        break;
    default:
        break;
    }
    ImGui::End();
    return savedNow;
}

} // namespace fps::editor
