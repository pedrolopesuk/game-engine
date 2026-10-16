#pragma once

// Details-style editors for ADR 0048 gameplay content: Physical Materials (.fpsphysmat), Effects
// (.fpsfx), Sound Cues (.fpscue), Destruction Presets (.fpsdestruct), Project Settings
// (project.fpssettings), Characters (.fpschar) and Weapons (.fpsweapon, ADR 0052). The forms are
// generated from each asset's `visit` field description, so a field added to the engine type
// appears here with its label, range and resource picker. Editing works on an in-memory copy; Save
// validates through the engine serializer and replaces the file atomically, so a rejected edit
// never touches the project.

#include "engine/scene/gameplay-assets.hpp"
#include "engine/scene/material-asset.hpp"
#include "projects/fps-editor/asset-window-host.hpp"
#include "projects/fps-editor/editor-style.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace fps::editor {

using scene::Color;
using scene::FieldMeta;
using scene::Float3;
using scene::FloatRange;
using scene::validAssetReference;

// Project files by extension for resource pickers; rescanned at most every two seconds.
class AssetCatalog {
  public:
    void setRoot(const std::filesystem::path &assetRoot) {
        if (assetRoot != root) {
            root = assetRoot;
            byExtension.clear();
        }
    }
    const std::filesystem::path &assetRoot() const {
        return root;
    }
    void invalidate() {
        byExtension.clear();
    }
    const std::vector<std::string> &files(const std::string &extension) {
        const auto now = std::chrono::steady_clock::now();
        auto &entry = byExtension[extension];
        if (entry.scanned && now - entry.time < std::chrono::seconds(2))
            return entry.files;
        entry.files.clear();
        entry.scanned = true;
        entry.time = now;
        std::error_code error;
        if (root.empty() || !std::filesystem::is_directory(root, error))
            return entry.files;
        for (auto it = std::filesystem::recursive_directory_iterator(
                 root, std::filesystem::directory_options::skip_permission_denied, error);
             !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error)) {
            if (!it->is_regular_file(error))
                continue;
            const auto relative = it->path().lexically_relative(root);
            if (matches(relative, extension))
                entry.files.push_back(relative.generic_string());
        }
        std::sort(entry.files.begin(), entry.files.end());
        return entry.files;
    }

  private:
    static bool matches(const std::filesystem::path &path, std::string_view extension) {
        const auto actual = path.extension().string();
        if (extension == "mesh")
            return actual == ".fpsmesh" || actual == ".glb" || actual == ".gltf";
        if (extension == "image")
            return actual == ".png" || actual == ".jpg" || actual == ".jpeg" || actual == ".bmp";
        return actual == extension;
    }
    struct Entry {
        std::vector<std::string> files;
        std::chrono::steady_clock::time_point time{};
        bool scanned = false;
    };
    std::filesystem::path root;
    std::map<std::string, Entry> byExtension;
};

inline AssetCatalog &assetCatalog() {
    static AssetCatalog catalog;
    return catalog;
}

// Combo of `(None)` (or `noneLabel`) plus every project file with `extension`. Meshes also offer
// the built-in shapes. Returns true when the value changed.
inline bool assetPicker(const char *id, std::string &value, const char *extension,
                        const char *noneLabel = "(None)", bool mixed = false) {
    namespace ui = fps::editor::ui;
    bool changed = false;
    const std::string preview = mixed ? mixedValueText : value.empty() ? noneLabel : value;
    if (ui::beginCombo(id, preview.c_str())) {
        if (ImGui::Selectable(noneLabel, value.empty() && !mixed)) {
            changed = !value.empty() || mixed;
            value.clear();
        }
        if (std::string_view(extension) == "mesh")
            for (const char *shape : {"builtin:cube", "builtin:sphere", "builtin:cylinder",
                                      "builtin:capsule", "builtin:plane"})
                if (ImGui::Selectable(shape, value == shape) && value != shape) {
                    value = shape;
                    changed = true;
                }
        for (const auto &file : assetCatalog().files(extension))
            if (ImGui::Selectable(file.c_str(), value == file) && (value != file || mixed)) {
                value = file;
                changed = true;
            }
        ImGui::EndCombo();
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const auto *payload = ImGui::AcceptDragDropPayload("FPS_ASSET_REF")) {
            // Content payloads are "<source>:<relative path>"; only project assets apply.
            std::string text(static_cast<const char *>(payload->Data));
            if (text.rfind("0:", 0) == 0 && validAssetReference(text.substr(2), extension)) {
                value = text.substr(2);
                changed = true;
            }
        }
        ImGui::EndDragDropTarget();
    }
    return changed;
}

// Records the default value of every reflected numeric/text field of a default-constructed asset
// so the forms can offer Alt+click reset to the engine default (equal to the shipped asset).
struct DefaultsCapture {
    std::map<std::string, std::array<float, 4>> numbers;
    std::map<std::string, std::string> strings;
    template <typename T> void field(const char *, T &, const FieldMeta & = {}) {}
    void field(const char *key, int &value, const FieldMeta & = {}) {
        numbers[key][0] = static_cast<float>(value);
    }
    void field(const char *key, float &value, const FieldMeta & = {}) {
        numbers[key][0] = value;
    }
    void field(const char *key, FloatRange &value, const FieldMeta & = {}) {
        numbers[key] = {value.min, value.max, 0, 0};
    }
    void field(const char *key, Float3 &value, const FieldMeta & = {}) {
        numbers[key] = {value[0], value[1], value[2], 0};
    }
    void field(const char *key, scene::Float2 &value, const FieldMeta & = {}) {
        numbers[key] = {value[0], value[1], 0, 0};
    }
    void field(const char *key, Color &value, const FieldMeta & = {}) {
        numbers[key] = {value[0], value[1], value[2], value[3]};
    }
    void field(const char *key, std::string &value, const FieldMeta & = {}) {
        strings[key] = value;
    }
};

// Visitor that draws one Details row per reflected field.
struct SchemaForm {
    float labelWidth = 120;
    bool changed = false;
    const char *category = nullptr;
    const DefaultsCapture *defaults = nullptr;

    float defaultFloat(const char *key, float fallback, std::size_t component = 0) const {
        if (defaults)
            if (const auto found = defaults->numbers.find(key); found != defaults->numbers.end())
                return found->second[component];
        return fallback;
    }

    void header(const FieldMeta &meta) {
        if (meta.category && (!category || std::string_view(category) != meta.category)) {
            ImGui::Dummy({0, 2});
            ImGui::TextDisabled("%s", meta.category);
        }
        category = meta.category;
    }
    void label(const char *key, const FieldMeta &meta) {
        header(meta);
        ui::propertyLabel(meta.label ? meta.label : key, labelWidth);
    }
    void tooltip(const FieldMeta &meta) {
        if (meta.tooltip)
            ImGui::SetItemTooltip("%s", meta.tooltip);
    }
    static float speedFor(const FieldMeta &meta) {
        const float span = meta.maximum - meta.minimum;
        return span > 0 && span < 1e6f ? std::max(.001f, span / 400) : .01f;
    }
    void field(const char *key, bool &value, const FieldMeta &meta = {}) {
        label(key, meta);
        ImGui::PushID(key);
        changed |= ImGui::Checkbox("##value", &value);
        ImGui::PopID();
        tooltip(meta);
    }
    void field(const char *key, int &value, const FieldMeta &meta = {}) {
        label(key, meta);
        ImGui::PushID(key);
        changed |= ui::dragInt("##value", &value, static_cast<int>(defaultFloat(key, float(value))),
                               .2f, static_cast<int>(meta.minimum), static_cast<int>(meta.maximum),
                               "%d", ImGuiSliderFlags_AlwaysClamp, meta.tooltip);
        ImGui::PopID();
    }
    void field(const char *key, float &value, const FieldMeta &meta = {}) {
        label(key, meta);
        ImGui::PushID(key);
        changed |=
            ui::dragFloat("##value", &value, defaultFloat(key, value), speedFor(meta), meta.minimum,
                          meta.maximum, "%.3f", ImGuiSliderFlags_AlwaysClamp, meta.tooltip);
        ImGui::PopID();
    }
    void field(const char *key, Float3 &value, const FieldMeta &meta = {}) {
        label(key, meta);
        ImGui::PushID(key);
        const float resets[3]{defaultFloat(key, value[0], 0), defaultFloat(key, value[1], 1),
                              defaultFloat(key, value[2], 2)};
        changed |= ui::vectorField("##value", value.data(), resets, speedFor(meta), meta.minimum,
                                   meta.maximum);
        ImGui::PopID();
        tooltip(meta);
    }
    void field(const char *key, FloatRange &value, const FieldMeta &meta = {}) {
        label(key, meta);
        ImGui::PushID(key);
        const float half = (ImGui::GetContentRegionAvail().x - 4) * .5f;
        ImGui::SetNextItemWidth(half);
        bool edited = ui::dragFloat("##min", &value.min, defaultFloat(key, value.min, 0),
                                    speedFor(meta), meta.minimum, meta.maximum, "%.3f",
                                    ImGuiSliderFlags_AlwaysClamp, "Minimum of the random range.");
        ImGui::SameLine(0, 4);
        ImGui::SetNextItemWidth(-1);
        edited |= ui::dragFloat("##max", &value.max, defaultFloat(key, value.max, 1),
                                speedFor(meta), meta.minimum, meta.maximum, "%.3f",
                                ImGuiSliderFlags_AlwaysClamp, "Maximum of the random range.");
        if (edited && value.max < value.min)
            value.max = value.min;
        changed |= edited;
        ImGui::PopID();
    }
    void field(const char *key, scene::Float2 &value, const FieldMeta &meta = {}) {
        label(key, meta);
        ImGui::PushID(key);
        const float half = (ImGui::GetContentRegionAvail().x - 4) * .5f;
        for (int component = 0; component < 2; ++component) {
            ImGui::PushID(component);
            ImGui::SetNextItemWidth(component == 0 ? half : -1);
            changed |= ui::dragFloat("##value", &value[static_cast<std::size_t>(component)],
                                     defaultFloat(key, value[static_cast<std::size_t>(component)],
                                                  static_cast<std::size_t>(component)),
                                     speedFor(meta), meta.minimum, meta.maximum, "%.2f",
                                     ImGuiSliderFlags_AlwaysClamp, meta.tooltip);
            ImGui::PopID();
            if (component == 0)
                ImGui::SameLine(0, 4);
        }
        ImGui::PopID();
    }
    void field(const char *key, Color &value, const FieldMeta &meta = {}) {
        label(key, meta);
        ImGui::PushID(key);
        if (meta.vector4) {
            // Rectangles and margins (anchors, offsets, padding): four number fields.
            const float width = (ImGui::GetContentRegionAvail().x - 12) / 4;
            for (std::size_t component = 0; component < 4; ++component) {
                ImGui::PushID(static_cast<int>(component));
                ImGui::SetNextItemWidth(component == 3 ? -1 : width);
                changed |= ui::dragFloat("##value", &value[component],
                                         defaultFloat(key, value[component], component),
                                         speedFor(meta), meta.minimum, meta.maximum, "%.2f",
                                         ImGuiSliderFlags_AlwaysClamp, meta.tooltip);
                ImGui::PopID();
                if (component != 3)
                    ImGui::SameLine(0, 4);
            }
        } else {
            changed |= ImGui::ColorEdit4("##value", value.data(), ImGuiColorEditFlags_Float);
        }
        ImGui::PopID();
        tooltip(meta);
    }
    void field(const char *key, std::string &value, const FieldMeta &meta = {}) {
        label(key, meta);
        ImGui::PushID(key);
        if (meta.extension) {
            changed |= assetPicker("##value", value, meta.extension);
        } else {
            std::vector<char> buffer(meta.maxLength + 1, '\0');
            std::snprintf(buffer.data(), buffer.size(), "%s", value.c_str());
            if (ImGui::InputText("##value", buffer.data(), buffer.size())) {
                value = buffer.data();
                changed = true;
            }
        }
        ImGui::PopID();
        tooltip(meta);
    }
    void field(const char *key, std::vector<std::string> &values, const FieldMeta &meta = {}) {
        header(meta);
        ImGui::PushID(key);
        std::optional<std::size_t> remove;
        for (std::size_t index = 0; index < values.size(); ++index) {
            ImGui::PushID(static_cast<int>(index));
            ui::propertyLabel(index == 0 ? (meta.label ? meta.label : key) : "", labelWidth);
            ImGui::SetNextItemWidth(-30);
            if (meta.extension) {
                changed |= assetPicker("##entry", values[index], meta.extension, "(choose)");
            } else {
                std::array<char, 65> buffer{};
                std::snprintf(buffer.data(), buffer.size(), "%s", values[index].c_str());
                if (ImGui::InputText("##entry", buffer.data(), buffer.size())) {
                    values[index] = buffer.data();
                    changed = true;
                }
            }
            ImGui::SameLine(0, 4);
            if (ImGui::SmallButton("x"))
                remove = index;
            ImGui::PopID();
        }
        if (remove) {
            values.erase(values.begin() + static_cast<std::ptrdiff_t>(*remove));
            changed = true;
        }
        ui::propertyLabel(values.empty() ? (meta.label ? meta.label : key) : "", labelWidth);
        if (meta.extension) {
            std::string added;
            if (assetPicker("##add", added, meta.extension, "+ Add") && !added.empty()) {
                values.push_back(added);
                changed = true;
            }
        } else if (ImGui::Button("+ Add", {80, 0}) && values.size() < 16) {
            // New entries get a sensible starter per list (UI widget options and bindings).
            values.emplace_back(std::string_view(key) == "option" ? "Option"
                                : std::string_view(key) == "bind" ? "visibility=Variable"
                                                                  : "joint");
            changed = true;
        }
        ImGui::PopID();
    }
    template <typename E>
        requires std::is_enum_v<E>
    void field(const char *key, E &value, const FieldMeta &meta) {
        label(key, meta);
        ImGui::PushID(key);
        const char *preview = "?";
        for (const auto &entry : meta.enumNames)
            if (entry.value == static_cast<int>(value))
                preview = entry.name;
        if (ui::beginCombo("##value", preview)) {
            for (const auto &entry : meta.enumNames)
                if (ImGui::Selectable(entry.name, entry.value == static_cast<int>(value)) &&
                    entry.value != static_cast<int>(value)) {
                    value = static_cast<E>(entry.value);
                    changed = true;
                }
            ImGui::EndCombo();
        }
        ImGui::PopID();
        tooltip(meta);
    }
};

template <typename T> bool drawSchemaFields(T &value, float labelWidth) {
    // Alt+click on a numeric field resets it to the engine default (the shipped asset value).
    static const DefaultsCapture defaults = [] {
        DefaultsCapture capture;
        T fresh{};
        fresh.visit(capture);
        return capture;
    }();
    SchemaForm form;
    form.labelWidth = labelWidth;
    form.defaults = &defaults;
    value.visit(form);
    return form.changed;
}

enum class GameplayAssetKind : int {
    PhysicalMaterial = 0,
    Effect = 1,
    SoundCue = 2,
    DestructionPreset = 3,
    ProjectSettings = 4,
    Character = 5,
    Weapon = 6,
    GameMode = 7,
    MovementTuning = 8,
    Material = 9,    // render material / instance (ADR 0054)
    Ammo = 10,       // generic ammunition type (ADR 0064)
    Projectile = 11, // generic projectile (ADR 0064)
    Item = 12        // inventory item definition (ADR 0064)
};

inline std::optional<GameplayAssetKind> gameplayAssetKind(const std::filesystem::path &path) {
    const auto extension = path.extension().string();
    if (extension == ".fpsphysmat")
        return GameplayAssetKind::PhysicalMaterial;
    if (extension == ".fpsfx")
        return GameplayAssetKind::Effect;
    if (extension == ".fpscue")
        return GameplayAssetKind::SoundCue;
    if (extension == ".fpsdestruct")
        return GameplayAssetKind::DestructionPreset;
    if (extension == ".fpssettings")
        return GameplayAssetKind::ProjectSettings;
    if (extension == ".fpschar")
        return GameplayAssetKind::Character;
    if (extension == ".fpsweapon")
        return GameplayAssetKind::Weapon;
    if (extension == ".fpsgamemode")
        return GameplayAssetKind::GameMode;
    if (extension == ".fpsmove")
        return GameplayAssetKind::MovementTuning;
    if (extension == ".fpsmat")
        return GameplayAssetKind::Material;
    if (extension == ".fpsammo")
        return GameplayAssetKind::Ammo;
    if (extension == ".fpsprojectile")
        return GameplayAssetKind::Projectile;
    if (extension == ".fpsitem")
        return GameplayAssetKind::Item;
    return std::nullopt;
}

inline const char *gameplayAssetLabel(GameplayAssetKind kind) {
    constexpr const char *labels[]{"Physical Material",
                                   "Effect",
                                   "Sound Cue",
                                   "Destruction Preset",
                                   "Project Settings",
                                   "Character",
                                   "Weapon",
                                   "Game Mode",
                                   "Movement Tuning",
                                   "Material",
                                   "Ammo",
                                   "Projectile",
                                   "Item"};
    return labels[static_cast<int>(kind)];
}

inline const char *gameplayAssetExtension(GameplayAssetKind kind) {
    constexpr const char *extensions[]{".fpsphysmat",  ".fpsfx",   ".fpscue",    ".fpsdestruct",
                                       ".fpssettings", ".fpschar", ".fpsweapon", ".fpsgamemode",
                                       ".fpsmove",     ".fpsmat",  ".fpsammo",   ".fpsprojectile",
                                       ".fpsitem"};
    return extensions[static_cast<int>(kind)];
}

using GameplayAssetValue =
    std::variant<scene::PhysicalMaterialAsset, scene::EffectAsset, scene::SoundCueAsset,
                 scene::DestructionPresetAsset, scene::ProjectSettingsAsset, scene::CharacterAsset,
                 scene::WeaponPresentationAsset, scene::GameModeAsset, scene::MovementTuningAsset,
                 scene::MaterialAsset, scene::AmmoAsset, scene::ProjectileAsset, scene::ItemAsset>;

inline GameplayAssetValue parseGameplayAsset(GameplayAssetKind kind, std::string_view text) {
    switch (kind) {
    case GameplayAssetKind::PhysicalMaterial:
        return scene::parsePhysicalMaterial(text);
    case GameplayAssetKind::Effect:
        return scene::parseEffect(text);
    case GameplayAssetKind::SoundCue:
        return scene::parseSoundCue(text);
    case GameplayAssetKind::DestructionPreset:
        return scene::parseDestructionPreset(text);
    case GameplayAssetKind::ProjectSettings:
        return scene::parseProjectSettings(text);
    case GameplayAssetKind::Character:
        return scene::parseCharacter(text);
    case GameplayAssetKind::Weapon:
        return scene::parseWeaponPresentation(text);
    case GameplayAssetKind::GameMode:
        return scene::parseGameMode(text);
    case GameplayAssetKind::MovementTuning:
        return scene::parseMovementTuning(text);
    case GameplayAssetKind::Material:
        return scene::parseMaterialDocument(text).asset;
    case GameplayAssetKind::Ammo:
        return scene::parseAmmo(text);
    case GameplayAssetKind::Projectile:
        return scene::parseProjectile(text);
    case GameplayAssetKind::Item:
        return scene::parseItem(text);
    }
    throw std::invalid_argument("unknown gameplay asset kind");
}

inline std::string serializeGameplayAsset(const GameplayAssetValue &value) {
    return std::visit(
        [](const auto &asset) -> std::string {
            using T = std::decay_t<decltype(asset)>;
            if constexpr (std::is_same_v<T, scene::PhysicalMaterialAsset>)
                return scene::serializePhysicalMaterial(asset);
            else if constexpr (std::is_same_v<T, scene::EffectAsset>)
                return scene::serializeEffect(asset);
            else if constexpr (std::is_same_v<T, scene::SoundCueAsset>)
                return scene::serializeSoundCue(asset);
            else if constexpr (std::is_same_v<T, scene::DestructionPresetAsset>)
                return scene::serializeDestructionPreset(asset);
            else if constexpr (std::is_same_v<T, scene::CharacterAsset>)
                return scene::serializeCharacter(asset);
            else if constexpr (std::is_same_v<T, scene::WeaponPresentationAsset>)
                return scene::serializeWeaponPresentation(asset);
            else if constexpr (std::is_same_v<T, scene::GameModeAsset>)
                return scene::serializeGameMode(asset);
            else if constexpr (std::is_same_v<T, scene::MovementTuningAsset>)
                return scene::serializeMovementTuning(asset);
            else if constexpr (std::is_same_v<T, scene::MaterialAsset>)
                return scene::serializeMaterial(asset);
            else if constexpr (std::is_same_v<T, scene::AmmoAsset>)
                return scene::serializeAmmo(asset);
            else if constexpr (std::is_same_v<T, scene::ProjectileAsset>)
                return scene::serializeProjectile(asset);
            else if constexpr (std::is_same_v<T, scene::ItemAsset>)
                return scene::serializeItem(asset);
            else
                return scene::serializeProjectSettings(asset);
        },
        value);
}

inline std::vector<std::string> validateGameplayAsset(const GameplayAssetValue &value) {
    return std::visit([](const auto &asset) { return scene::validate(asset); }, value);
}

// Template used by Create: sensible defaults that already pass validation (a Sound Cue needs one
// clip, so the first project .wav is used).
inline GameplayAssetValue defaultGameplayAsset(GameplayAssetKind kind, const std::string &name) {
    switch (kind) {
    case GameplayAssetKind::PhysicalMaterial: {
        scene::PhysicalMaterialAsset asset;
        asset.name = name;
        return asset;
    }
    case GameplayAssetKind::Effect: {
        scene::EffectAsset asset;
        asset.name = name;
        scene::EmitterAsset burst;
        burst.count = {6, 8};
        burst.lifetime = {.3f, .6f};
        burst.speed = {1.5f, 4};
        burst.sizeX = burst.sizeY = burst.sizeZ = {.01f, .02f};
        burst.uniformSize = true;
        burst.colorStart = burst.colorEnd = {.6f, .58f, .55f, 1};
        burst.direction = scene::EmitterDirection::Reflect;
        asset.emitters.push_back(burst);
        return asset;
    }
    case GameplayAssetKind::SoundCue: {
        scene::SoundCueAsset asset;
        asset.name = name;
        const auto &clips = assetCatalog().files(".wav");
        if (clips.empty())
            throw std::runtime_error("a Sound Cue needs a .wav clip; add one to the project first");
        asset.clips.push_back(clips.front());
        return asset;
    }
    case GameplayAssetKind::DestructionPreset: {
        scene::DestructionPresetAsset asset;
        asset.name = name;
        return asset;
    }
    case GameplayAssetKind::ProjectSettings:
        return scene::ProjectSettingsAsset{};
    case GameplayAssetKind::Character: {
        scene::CharacterAsset asset;
        asset.name = name;
        return asset;
    }
    case GameplayAssetKind::Weapon: {
        scene::WeaponPresentationAsset asset;
        asset.name = name;
        return asset;
    }
    case GameplayAssetKind::GameMode: {
        const auto &pawns = assetCatalog().files(".fpsobj");
        const auto pawn = std::find_if(pawns.begin(), pawns.end(), [&](const auto &path) {
            try {
                const auto contents = scene::readTextAsset(assetCatalog().assetRoot() / path);
                return contents.find("component character\n") != std::string::npos &&
                       contents.find("component camera\n") != std::string::npos &&
                       contents.find("component movement\n") != std::string::npos;
            } catch (const std::exception &) {
                return false;
            }
        });
        if (pawn == pawns.end())
            throw std::runtime_error("a Game Mode needs a Pawn Blueprint; create one first");
        scene::GameModeAsset asset;
        asset.name = name;
        asset.defaultPawn = *pawn;
        return asset;
    }
    case GameplayAssetKind::MovementTuning: {
        scene::MovementTuningAsset asset;
        asset.name = name;
        return asset;
    }
    case GameplayAssetKind::Material: {
        scene::MaterialAsset asset; // the engine default surface on the world grid
        asset.name = name;
        asset.uvMode = scene::MaterialUvMode::WorldTriplanar;
        return asset;
    }
    case GameplayAssetKind::Ammo: {
        scene::AmmoAsset asset;
        asset.name = name;
        return asset;
    }
    case GameplayAssetKind::Projectile: {
        scene::ProjectileAsset asset;
        asset.name = name;
        return asset;
    }
    case GameplayAssetKind::Item: {
        scene::ItemAsset asset;
        asset.name = name;
        return asset;
    }
    }
    throw std::invalid_argument("unknown gameplay asset kind");
}

// Writes a new asset named "New <Kind>[ N]" into `folder` (project-relative; empty = a default
// folder per kind) and returns its project-relative path.
inline std::filesystem::path createGameplayAsset(const std::filesystem::path &assetRoot,
                                                 std::filesystem::path folder,
                                                 GameplayAssetKind kind) {
    if (kind == GameplayAssetKind::ProjectSettings)
        folder.clear();
    else if (folder.empty())
        folder = kind == GameplayAssetKind::PhysicalMaterial ? "physics/materials"
                 : kind == GameplayAssetKind::Effect         ? "fx"
                 : kind == GameplayAssetKind::SoundCue       ? "audio/cues"
                 : kind == GameplayAssetKind::Character      ? "characters"
                 : kind == GameplayAssetKind::Weapon         ? "weapons"
                 : kind == GameplayAssetKind::GameMode       ? "game-modes"
                 : kind == GameplayAssetKind::MovementTuning ? "movement"
                 : kind == GameplayAssetKind::Material       ? "materials"
                 : kind == GameplayAssetKind::Ammo           ? "ammo"
                 : kind == GameplayAssetKind::Projectile     ? "projectiles"
                 : kind == GameplayAssetKind::Item           ? "items"
                                                             : "destruction";
    std::string stem = kind == GameplayAssetKind::ProjectSettings ? "project" : "new-";
    if (kind != GameplayAssetKind::ProjectSettings) {
        std::string label = gameplayAssetLabel(kind);
        for (auto &c : label)
            c = c == ' ' ? '-' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        stem += label;
    }
    std::filesystem::path relative;
    for (int suffix = 1;; ++suffix) {
        relative = folder / (stem + (suffix > 1 ? "-" + std::to_string(suffix) : std::string()) +
                             gameplayAssetExtension(kind));
        if (!std::filesystem::exists(assetRoot / relative))
            break;
        if (kind == GameplayAssetKind::ProjectSettings)
            throw std::runtime_error("project.fpssettings already exists; open it instead");
    }
    std::filesystem::create_directories((assetRoot / relative).parent_path());
    const auto value = defaultGameplayAsset(kind, std::string("New ") + gameplayAssetLabel(kind));
    scene::saveTextAsset(assetRoot / relative, serializeGameplayAsset(value));
    assetCatalog().invalidate();
    return relative.generic_string();
}

struct GameplayAssetEditor {
    bool open = false;
    std::filesystem::path path;     // absolute
    std::filesystem::path relative; // project-relative
    GameplayAssetKind kind = GameplayAssetKind::PhysicalMaterial;
    GameplayAssetValue value;
    GameplayAssetValue saved;
    std::string error;
    std::filesystem::path root; // project assets folder
    bool previewing = false;    // a Material editor is driving the renderer preview

    // Materials resolve through their parent chain (ADR 0054): an instance shows its effective
    // values and saves only the fields that differ from its parent.
    [[nodiscard]] scene::MaterialAsset resolveMaterial(const std::string &material) const {
        return scene::resolveMaterial(material, [&](const std::string &file) {
            if (!scene::validAssetReference(file, ".fpsmat") || file.empty())
                throw std::runtime_error("material reference must be a project-relative .fpsmat");
            return scene::readTextAsset(root / file);
        });
    }
    [[nodiscard]] std::string serialized() const {
        if (const auto *material = std::get_if<scene::MaterialAsset>(&value);
            material && !material->parent.empty())
            return scene::serializeMaterialInstance(*material, resolveMaterial(material->parent));
        return serializeGameplayAsset(value);
    }
    // Set when the window was closed with unsaved changes; a prompt in the editor's own window
    // asks to save, discard or keep editing (ADR 0060).
    bool closePrompt = false;

    void openFile(const std::filesystem::path &absolute, const std::filesystem::path &project) {
        const auto detected = gameplayAssetKind(project);
        if (!detected)
            throw std::runtime_error("not a gameplay content asset");
        kind = *detected;
        root = absolute;
        for (auto part = project.begin(); part != project.end(); ++part)
            root = root.parent_path();
        if (kind == GameplayAssetKind::Material)
            value = saved = resolveMaterial(project.generic_string());
        else
            value = saved = parseGameplayAsset(kind, scene::readTextAsset(absolute));
        path = absolute;
        relative = project;
        error.clear();
        open = true;
    }
    [[nodiscard]] bool dirty() const {
        return !(value == saved);
    }
};

// Team list for Game Modes (ADR 0065): one collapsible block per team with name, colour, max
// players and friendly fire, plus Up and Remove, and Add up to the engine limit. A team's position
// is its id, shared with PlayerStart spawn tags.
inline bool drawTeams(scene::GameModeAsset &mode, float labelWidth) {
    bool changed = false;
    std::optional<std::size_t> remove, moveUp;
    for (std::size_t index = 0; index < mode.teams.size(); ++index) {
        auto &team = mode.teams[index];
        ImGui::PushID(static_cast<int>(index));
        const auto title = "Team " + std::to_string(index + 1) + " (" + team.name + ")";
        const bool expanded = ImGui::CollapsingHeader(
            title.c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
        ImGui::SameLine(ImGui::GetContentRegionMax().x - 150);
        if (ImGui::SmallButton("Up") && index > 0)
            moveUp = index;
        ImGui::SameLine();
        if (ImGui::SmallButton("Remove"))
            remove = index;
        if (expanded) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Name");
            ImGui::SameLine(labelWidth);
            char name[33]{};
            std::snprintf(name, sizeof(name), "%s", team.name.c_str());
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::InputText("##team-name", name, sizeof(name))) {
                team.name = name;
                changed = true;
            }
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Colour");
            ImGui::SameLine(labelWidth);
            ImGui::SetNextItemWidth(-FLT_MIN);
            changed |= ImGui::ColorEdit4("##team-colour", team.colour.data());
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Max Players");
            ImGui::SameLine(labelWidth);
            int maxPlayers = team.maxPlayers;
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::InputInt("##team-max", &maxPlayers)) {
                team.maxPlayers = std::clamp(maxPlayers, 0, fps::scene::maximumTeamPlayers);
                changed = true;
            }
            ImGui::SetItemTooltip("0 = unlimited");
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Friendly Fire");
            ImGui::SameLine(labelWidth);
            changed |= ImGui::Checkbox("##team-friendly", &team.friendlyFire);
            ImGui::SetItemTooltip("Team members may damage each other when on.");
        }
        ImGui::PopID();
    }
    if (remove) {
        mode.teams.erase(mode.teams.begin() + static_cast<std::ptrdiff_t>(*remove));
        changed = true;
    }
    if (moveUp) {
        std::swap(mode.teams[*moveUp], mode.teams[*moveUp - 1]);
        changed = true;
    }
    ImGui::Dummy({0, 4});
    ImGui::BeginDisabled(mode.teams.size() >= scene::maximumGameTeams);
    if (ImGui::Button("Add Team", {120, 0})) {
        scene::GameTeamAsset team;
        team.name = "Team " + std::to_string(mode.teams.size() + 1);
        mode.teams.push_back(team);
        changed = true;
    }
    ImGui::EndDisabled();
    ImGui::TextDisabled("Teams are saved in this order. A team's position is its id.");
    return changed;
}

// Emitter list for effects: collapsible blocks with duplicate/remove/reorder and an Add button.
inline bool drawEmitters(scene::EffectAsset &effect, float labelWidth) {
    bool changed = false;
    std::optional<std::size_t> remove, duplicate, moveUp;
    for (std::size_t index = 0; index < effect.emitters.size(); ++index) {
        auto &emitter = effect.emitters[index];
        ImGui::PushID(static_cast<int>(index));
        const char *typeName = scene::emitterTypeNames[static_cast<int>(emitter.type)].name;
        const auto title = "Emitter " + std::to_string(index + 1) + " (" + typeName + ")";
        const bool expanded = ImGui::CollapsingHeader(
            title.c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
        ImGui::SameLine(ImGui::GetContentRegionMax().x - 150);
        if (ImGui::SmallButton("Up") && index > 0)
            moveUp = index;
        ImGui::SameLine();
        if (ImGui::SmallButton("Duplicate"))
            duplicate = index;
        ImGui::SameLine();
        if (ImGui::SmallButton("Remove"))
            remove = index;
        if (expanded)
            changed |= drawSchemaFields(emitter, labelWidth);
        ImGui::PopID();
    }
    if (duplicate && effect.emitters.size() < 16) {
        effect.emitters.insert(effect.emitters.begin() + static_cast<std::ptrdiff_t>(*duplicate),
                               effect.emitters[*duplicate]);
        changed = true;
    }
    if (remove) {
        effect.emitters.erase(effect.emitters.begin() + static_cast<std::ptrdiff_t>(*remove));
        changed = true;
    }
    if (moveUp) {
        std::swap(effect.emitters[*moveUp], effect.emitters[*moveUp - 1]);
        changed = true;
    }
    ImGui::BeginDisabled(effect.emitters.size() >= 16);
    if (ImGui::Button("Add Emitter", {120, 26})) {
        effect.emitters.emplace_back();
        changed = true;
    }
    ImGui::EndDisabled();
    return changed;
}

// Reload choreography for weapons: ordered keyframes (time, off-hand target, rifle tilt).
inline bool drawReloadKeyframes(scene::WeaponPresentationAsset &weapon, float labelWidth) {
    bool changed = false;
    ImGui::TextDisabled("Reload Choreography");
    std::optional<std::size_t> remove, duplicate;
    for (std::size_t index = 0; index < weapon.reload.size(); ++index) {
        auto &key = weapon.reload[index];
        ImGui::PushID(static_cast<int>(index));
        const char *targetName = scene::reloadHandTargetNames[static_cast<int>(key.target)].name;
        const auto title = "Keyframe " + std::to_string(index + 1) + " (" + targetName + " @ " +
                           std::to_string(key.time).substr(0, 4) + ")";
        const bool expanded = ImGui::CollapsingHeader(
            title.c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
        ImGui::SameLine(ImGui::GetContentRegionMax().x - 110);
        if (ImGui::SmallButton("Duplicate"))
            duplicate = index;
        ImGui::SameLine();
        if (ImGui::SmallButton("Remove"))
            remove = index;
        if (expanded)
            changed |= drawSchemaFields(key, labelWidth);
        ImGui::PopID();
    }
    if (duplicate && weapon.reload.size() < 16) {
        auto copy = weapon.reload[*duplicate];
        copy.time = std::min(1.f, copy.time + .05f);
        weapon.reload.insert(weapon.reload.begin() + static_cast<std::ptrdiff_t>(*duplicate) + 1,
                             copy);
        changed = true;
    }
    if (remove && weapon.reload.size() > 2) {
        weapon.reload.erase(weapon.reload.begin() + static_cast<std::ptrdiff_t>(*remove));
        changed = true;
    }
    ImGui::BeginDisabled(weapon.reload.size() >= 16);
    if (ImGui::Button("Add Keyframe", {120, 26})) {
        auto key = weapon.reload.empty() ? scene::ReloadKeyframe{} : weapon.reload.back();
        weapon.reload.push_back(key);
        changed = true;
    }
    ImGui::EndDisabled();
    return changed;
}

// Returns true after a successful save so the caller can reload the resource.
inline bool drawGameplayAssetEditor(GameplayAssetEditor &editor, std::string &status) {
    if (!editor.open)
        return false;
    bool savedNow = false;
    const auto title =
        assetWindowTitle(editor.relative.filename().string(), gameplayAssetLabel(editor.kind)) +
        (editor.dirty() ? " *" : "") + "###gameplay-asset-" + editor.relative.generic_string();
    const auto windowKey = "gameplay:" + editor.relative.generic_string();
    assetWindows().prepare(windowKey, {460, 620}, {120, 90});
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
    ImGui::BeginChild("##asset-fields", {0, ImGui::GetContentRegionAvail().y - 64});
    std::visit(
        [&](auto &asset) {
            (void)drawSchemaFields(asset, labelWidth);
            if constexpr (std::is_same_v<std::decay_t<decltype(asset)>, scene::EffectAsset>) {
                ImGui::Dummy({0, 6});
                (void)drawEmitters(asset, labelWidth);
            }
            if constexpr (std::is_same_v<std::decay_t<decltype(asset)>, scene::GameModeAsset>) {
                ImGui::Dummy({0, 6});
                (void)drawTeams(asset, labelWidth);
            }
            if constexpr (std::is_same_v<std::decay_t<decltype(asset)>,
                                         scene::WeaponPresentationAsset>) {
                ImGui::Dummy({0, 6});
                (void)drawReloadKeyframes(asset, labelWidth);
            }
        },
        editor.value);
    ImGui::EndChild();
    const auto problems = validateGameplayAsset(editor.value);
    const auto save = [&] {
        try {
            scene::saveTextAsset(editor.path, editor.serialized());
            editor.saved = editor.value;
            editor.error.clear();
            status = std::string("Saved ") + gameplayAssetLabel(editor.kind) + " " +
                     editor.relative.generic_string();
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
    if (ImGui::Button("Revert", {110, 28}))
        editor.value = editor.saved;
    ImGui::EndDisabled();
    const auto &message = !problems.empty() ? problems.front() : editor.error;
    if (!message.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::error));
        ImGui::TextWrapped("%s", message.c_str());
        ImGui::PopStyleColor();
    } else {
        ImGui::TextDisabled(editor.kind == GameplayAssetKind::Material
                                ? "Unsaved changes preview live in the viewport."
                                : "Changes apply the next time Play starts.");
    }
    switch (drawCloseChangesPrompt(editor.closePrompt, editor.relative.filename().string(),
                                   problems.empty())) {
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
