#pragma once

// `.fpsuistyle` editor (ADR 0063, part 10). Edits one UI style in its own asset window (ADR 0060).
// Every field is optional: an unset field falls back to the state before it, then to the project
// default style (project.fpssettings default-ui-style), then to the engine default. The preview
// draws four sample buttons and a label with the edited style layered over the project default,
// the same way the game resolves a Button or a Text widget.

#include "projects/fps-editor/gameplay-asset-editors.hpp"

#include "engine/ui/ui-style.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>

namespace fps::editor {

// The style with each state's "written" flag derived from its fields, so an empty state is not
// written. Two styles are equal when their canonical text is equal.
inline fps::ui::UiStyle withWrittenStates(fps::ui::UiStyle style) {
    for (int i = 0; i < fps::ui::styleStateCount; ++i) {
        const auto &state = style.states[static_cast<std::size_t>(i)];
        style.stateWritten[static_cast<std::size_t>(i)] =
            state.background || state.foreground || state.border || !state.image.empty();
    }
    return style;
}

struct UiStyleEditor {
    bool open = false;
    std::filesystem::path path;     // absolute
    std::filesystem::path relative; // project-relative
    std::filesystem::path root;     // project assets folder
    fps::ui::UiStyle value;
    fps::ui::UiStyle saved;
    std::string error;
    bool closePrompt = false;
    // The project default style, resolved for the preview; empty when none is set or readable.
    std::optional<fps::ui::UiStyle> projectDefault;

    [[nodiscard]] std::string serialized() const {
        return fps::ui::writeUiStyle(withWrittenStates(value));
    }
    [[nodiscard]] bool dirty() const {
        return serialized() != fps::ui::writeUiStyle(withWrittenStates(saved));
    }

    void openFile(const std::filesystem::path &absolute, const std::filesystem::path &project,
                  const std::filesystem::path &assetRoot) {
        value = fps::ui::parseUiStyle(scene::readTextAsset(absolute));
        saved = value;
        path = absolute;
        relative = project;
        root = assetRoot;
        error.clear();
        open = true;
        loadProjectDefault();
    }

    // Reads the project default style. A missing or broken default only drops the preview's
    // fallback; it never blocks editing.
    void loadProjectDefault() {
        projectDefault.reset();
        try {
            const auto settings =
                scene::parseProjectSettings(scene::readTextAsset(root / "project.fpssettings"));
            if (settings.defaultUiStyle.empty())
                return;
            projectDefault =
                fps::ui::parseUiStyle(scene::readTextAsset(root / settings.defaultUiStyle));
        } catch (const std::exception &) {
            projectDefault.reset();
        }
    }

    // The values the game would draw for `state`: the project default, with this style on top.
    [[nodiscard]] fps::ui::ResolvedStyle preview(fps::ui::StyleState state) const {
        const fps::ui::ResolvedStyle base = projectDefault
                                                ? fps::ui::resolveUiStyle(*projectDefault, state)
                                                : fps::ui::ResolvedStyle{};
        return fps::ui::resolveUiStyle(value, state, base);
    }
};

// One optional colour: the check box turns the override on or off, the swatch edits it.
inline bool drawOptionalColor(const char *label, std::optional<scene::Color> &field) {
    bool changed = false;
    bool set = field.has_value();
    ImGui::PushID(label);
    if (ImGui::Checkbox("##set", &set)) {
        field = set ? std::optional<scene::Color>(scene::Color{1, 1, 1, 1}) : std::nullopt;
        changed = true;
    }
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(150);
    ImGui::BeginDisabled(!set);
    scene::Color colour = field.value_or(scene::Color{1, 1, 1, 1});
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::ColorEdit4("##value", colour.data(), ImGuiColorEditFlags_Float) && set) {
        field = colour;
        changed = true;
    }
    ImGui::EndDisabled();
    ImGui::PopID();
    return changed;
}

// One optional number with a fallback used when the override is first turned on.
inline bool drawOptionalFloat(const char *label, std::optional<float> &field, float fallback,
                              float minimum, float maximum) {
    bool changed = false;
    bool set = field.has_value();
    ImGui::PushID(label);
    if (ImGui::Checkbox("##set", &set)) {
        field = set ? std::optional<float>(fallback) : std::nullopt;
        changed = true;
    }
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(150);
    ImGui::BeginDisabled(!set);
    float number = field.value_or(fallback);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::DragFloat("##value", &number, 0.25f, minimum, maximum) && set) {
        field = number;
        changed = true;
    }
    ImGui::EndDisabled();
    ImGui::PopID();
    return changed;
}

// Padding is left, top, right, bottom and is one optional group.
inline bool drawOptionalPadding(std::optional<std::array<float, 4>> &field) {
    bool changed = false;
    bool set = field.has_value();
    ImGui::PushID("padding");
    if (ImGui::Checkbox("##set", &set)) {
        field = set ? std::optional<std::array<float, 4>>(std::array<float, 4>{8, 4, 8, 4})
                    : std::nullopt;
        changed = true;
    }
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Padding");
    ImGui::SameLine(150);
    ImGui::BeginDisabled(!set);
    std::array<float, 4> padding = field.value_or(std::array<float, 4>{8, 4, 8, 4});
    static constexpr const char *sides[4] = {"##left", "##top", "##right", "##bottom"};
    for (int side = 0; side < 4; ++side) {
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x / (4 - side) - 4);
        if (ImGui::DragFloat(sides[side], &padding[static_cast<std::size_t>(side)], 0.25f, 0,
                             256) &&
            set) {
            field = padding;
            changed = true;
        }
        if (side < 3)
            ImGui::SameLine(0, 4);
    }
    ImGui::EndDisabled();
    ImGui::PopID();
    return changed;
}

// Field editor for one style. Returns true when a field changed this frame.
inline bool drawUiStyleFields(fps::ui::UiStyle &style, float listHeight) {
    static constexpr const char *stateNames[fps::ui::styleStateCount] = {"Normal", "Hovered",
                                                                         "Pressed", "Disabled"};
    bool changed = false;
    ImGui::BeginChild("##style-fields", {0, listHeight});
    std::array<char, 128> name{};
    std::snprintf(name.data(), name.size(), "%s", style.name.c_str());
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Name");
    ImGui::SameLine(150);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##name", name.data(), name.size())) {
        style.name = name.data();
        changed = true;
    }
    ImGui::Dummy({0, 4});
    changed |= drawOptionalFloat("Font Size", style.fontSize, 16, 6, 256);
    changed |= drawOptionalPadding(style.padding);
    changed |= drawOptionalFloat("Corner Radius", style.cornerRadius, 6, 0, 256);
    changed |= drawOptionalFloat("Border Width", style.borderWidth, 1, 0, 32);
    for (int i = 0; i < fps::ui::styleStateCount; ++i) {
        auto &state = style.states[static_cast<std::size_t>(i)];
        ImGui::PushID(i);
        if (ImGui::CollapsingHeader(stateNames[i], i == 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
            changed |= drawOptionalColor("Background", state.background);
            changed |= drawOptionalColor("Text", state.foreground);
            changed |= drawOptionalColor("Border", state.border);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Image");
            ImGui::SameLine(150);
            ImGui::SetNextItemWidth(-FLT_MIN);
            changed |= assetPicker("##image", state.image, "image", "(None)");
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    return changed;
}

// Sample buttons per state and a label, drawn with the resolved values (ImGui, approximate: the
// font is scaled to the style's size, padding is averaged per axis, images are not drawn).
inline void drawUiStylePreview(const UiStyleEditor &editor) {
    static constexpr const char *stateNames[fps::ui::styleStateCount] = {"Normal", "Hovered",
                                                                         "Pressed", "Disabled"};
    const auto toImVec = [](const scene::Color &c) { return ImVec4(c[0], c[1], c[2], c[3]); };
    for (int i = 0; i < fps::ui::styleStateCount; ++i) {
        const auto resolved = editor.preview(static_cast<fps::ui::StyleState>(i));
        const ImVec4 background = toImVec(resolved.background);
        ImGui::PushID(i);
        ImGui::PushStyleColor(ImGuiCol_Button, background);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, background);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, background);
        ImGui::PushStyleColor(ImGuiCol_Text, toImVec(resolved.foreground));
        ImGui::PushStyleColor(ImGuiCol_Border, toImVec(resolved.border));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, resolved.cornerRadius);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, resolved.borderWidth > 0 ? 1.f : 0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                            {(resolved.padding[0] + resolved.padding[2]) * 0.5f,
                             (resolved.padding[1] + resolved.padding[3]) * 0.5f});
        const float scale = resolved.fontSize / ImGui::GetFontSize();
        ImGui::SetWindowFontScale(scale);
        ImGui::Button(stateNames[i]);
        ImGui::SetWindowFontScale(1.f);
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(5);
        ImGui::PopID();
        ImGui::SameLine();
    }
    ImGui::NewLine();
    const auto label = editor.preview(fps::ui::StyleState::Normal);
    ImGui::SetWindowFontScale(label.fontSize / ImGui::GetFontSize());
    ImGui::TextColored(toImVec(label.foreground), "Label sample");
    ImGui::SetWindowFontScale(1.f);
}

inline bool drawUiStyleEditor(UiStyleEditor &editor, std::string &status) {
    if (!editor.open)
        return false;
    bool savedNow = false;
    const auto windowKey = "uistyle:" + editor.relative.generic_string();
    const auto title = assetWindowTitle(editor.relative.filename().string(), "UI Style") +
                       (editor.dirty() ? " *" : "") + "###" + windowKey;
    assetWindows().prepare(windowKey, {520, 720}, {140, 100});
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
    const float available = ImGui::GetContentRegionAvail().y;
    const float previewHeight = 150;
    if (drawUiStyleFields(editor.value, std::max(120.f, available - previewHeight - 80)))
        editor.error.clear();
    ImGui::Separator();
    ImGui::TextDisabled("Preview: the project default style with this style on top");
    ImGui::BeginChild("##style-preview", {0, previewHeight}, true);
    drawUiStylePreview(editor);
    ImGui::EndChild();

    const auto save = [&] {
        try {
            scene::saveTextAsset(editor.path, editor.serialized());
            editor.saved = editor.value;
            editor.loadProjectDefault();
            editor.error.clear();
            status = "Saved UI style " + editor.relative.generic_string();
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
        editor.value = editor.saved;
    ImGui::EndDisabled();
    if (!editor.error.empty()) {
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
        editor.value = editor.saved;
        editor.open = false;
        break;
    default:
        break;
    }
    ImGui::End();
    return savedNow;
}

} // namespace fps::editor
