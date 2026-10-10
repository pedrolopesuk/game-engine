#include "engine/scene/gameplay-assets.hpp"

#include "engine/scene/versioned-document.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <locale>
#include <optional>
#include <sstream>

namespace fps::scene {
namespace {

std::string_view trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string_view::npos)
        return {};
    return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}

// Splits a migrated document into (key, rest) records after checking its header. Blank lines
// and `#` comments are skipped. `onRecord` returns false for unknown keys.
template <typename OnRecord>
void readDocument(std::string_view text, std::string_view signature, std::uint32_t version,
                  OnRecord &&onRecord, const std::vector<DocumentMigration> &migrations = {}) {
    const auto migrated = migrateVersionedDocument(text, signature, version, migrations);
    std::istringstream input(migrated);
    input.imbue(std::locale::classic());
    std::string line;
    if (!std::getline(input, line))
        assetFail(std::string(signature) + " document is empty");
    {
        std::istringstream header(line);
        std::string magic;
        std::uint32_t declared = 0;
        if (!(header >> magic >> declared) || magic != signature || declared != version)
            assetFail("expected '" + std::string(signature) + " " + std::to_string(version) +
                      "' header");
    }
    std::size_t number = 1;
    while (std::getline(input, line)) {
        ++number;
        const auto content = trim(line);
        if (content.empty() || content.front() == '#')
            continue;
        std::istringstream record{std::string(content)};
        record.imbue(std::locale::classic());
        std::string key;
        record >> key;
        try {
            if (!onRecord(key, record))
                assetFail("unknown field '" + key + "'");
        } catch (const std::runtime_error &error) {
            assetFail(std::string(signature) + " line " + std::to_string(number) + ": " +
                      error.what());
        }
    }
    if (input.bad())
        assetFail(std::string(signature) + " document read failed");
}

template <typename T>
T parseFlat(std::string_view text, const char *signature, std::uint32_t version) {
    T asset;
    std::vector<std::string> seen;
    readDocument(text, signature, version, [&](const std::string &key, std::istringstream &rest) {
        return schema::readRecord(asset, key, rest, seen);
    });
    const auto errors = validate(asset);
    if (!errors.empty())
        assetFail(std::string(signature) + " invalid: " + errors.front());
    return asset;
}

template <typename T>
std::string serializeFlat(const T &asset, const char *signature, std::uint32_t version) {
    const auto errors = validate(asset);
    if (!errors.empty())
        throw std::invalid_argument(std::string("cannot save ") + signature + ": " +
                                    errors.front());
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << signature << ' ' << version << '\n';
    auto copy = asset;
    schema::write(text, copy);
    return text.str();
}

template <typename T> std::vector<std::pair<std::string, std::string>> collect(const T &asset) {
    schema::ReferenceCollector collector;
    auto copy = asset;
    copy.visit(collector);
    return std::move(collector.references);
}

} // namespace

const char *damageTypeName(DamageType type) noexcept {
    for (const auto &entry : damageTypeNames)
        if (entry.value == static_cast<int>(type))
            return entry.name;
    return "unknown";
}

// --- validation --------------------------------------------------------------------------------

std::vector<std::string> validate(const PhysicalMaterialAsset &asset) {
    auto copy = asset;
    auto errors = schema::validate(copy);
    if (asset.name.empty())
        errors.insert(errors.begin(), "name: must not be empty");
    return errors;
}

std::vector<std::string> validate(const SoundCueAsset &asset) {
    auto copy = asset;
    auto errors = schema::validate(copy);
    if (asset.name.empty())
        errors.insert(errors.begin(), "name: must not be empty");
    if (asset.clips.empty())
        errors.push_back("clip: a sound cue needs at least one .wav clip");
    if (asset.maximumDistance <= asset.minimumDistance)
        errors.push_back("max-distance: must be greater than min-distance");
    return errors;
}

std::vector<std::string> validate(const EffectAsset &asset) {
    auto copy = asset;
    auto errors = schema::validate(copy);
    if (asset.name.empty())
        errors.insert(errors.begin(), "name: must not be empty");
    if (asset.emitters.size() > 16)
        errors.push_back("emitter: an effect supports at most 16 emitters");
    for (std::size_t index = 0; index < asset.emitters.size(); ++index) {
        auto emitter = asset.emitters[index];
        auto emitterErrors =
            schema::validate(emitter, "emitter " + std::to_string(index + 1) + " ");
        errors.insert(errors.end(), emitterErrors.begin(), emitterErrors.end());
        if (emitter.mesh.empty())
            errors.push_back("emitter " + std::to_string(index + 1) + " mesh: must not be empty");
    }
    return errors;
}

std::vector<std::string> validate(const DestructionPresetAsset &asset) {
    auto copy = asset;
    auto errors = schema::validate(copy);
    if (asset.name.empty())
        errors.insert(errors.begin(), "name: must not be empty");
    return errors;
}

std::vector<std::string> validate(const CharacterAsset &asset) {
    auto copy = asset;
    auto errors = schema::validate(copy);
    const auto requireText = [&](const char *key, const std::string &value) {
        if (value.empty())
            errors.push_back(std::string(key) + ": must not be empty");
    };
    requireText("name", asset.name);
    requireText("body-mesh", asset.bodyMesh);
    requireText("idle-clip", asset.idleClip);
    requireText("walk-clip", asset.walkClip);
    requireText("jog-clip", asset.jogClip);
    requireText("sprint-clip", asset.sprintClip);
    requireText("jump-clip", asset.jumpClip);
    requireText("aim-clip", asset.aimClip);
    requireText("upper-body-root", asset.upperBodyRoot);
    requireText("right-upper-arm", asset.rightUpperArm);
    requireText("right-forearm", asset.rightForearm);
    requireText("right-hand", asset.rightHand);
    requireText("right-middle-finger", asset.rightMiddleFinger);
    requireText("right-index-finger", asset.rightIndexFinger);
    requireText("right-pinky-finger", asset.rightPinkyFinger);
    requireText("left-upper-arm", asset.leftUpperArm);
    requireText("left-forearm", asset.leftForearm);
    requireText("left-hand", asset.leftHand);
    requireText("left-middle-finger", asset.leftMiddleFinger);
    requireText("left-index-finger", asset.leftIndexFinger);
    requireText("left-pinky-finger", asset.leftPinkyFinger);
    if (!(asset.walkSpeed < asset.jogSpeed && asset.jogSpeed < asset.sprintSpeed))
        errors.push_back("walk-speed: speeds must satisfy walk < jog < sprint");
    return errors;
}

std::vector<std::string> validate(const WeaponPresentationAsset &asset) {
    auto copy = asset;
    auto errors = schema::validate(copy);
    if (asset.name.empty())
        errors.insert(errors.begin(), "name: must not be empty");
    if (asset.mesh.empty())
        errors.push_back("mesh: must not be empty");
    if (asset.reload.size() < 2 || asset.reload.size() > 16)
        errors.push_back("keyframe: a reload needs 2 to 16 keyframes");
    for (std::size_t index = 0; index < asset.reload.size(); ++index) {
        auto key = asset.reload[index];
        auto keyErrors = schema::validate(key, "keyframe " + std::to_string(index + 1) + " ");
        errors.insert(errors.end(), keyErrors.begin(), keyErrors.end());
        if (index > 0 && !(key.time > asset.reload[index - 1].time))
            errors.push_back("keyframe " + std::to_string(index + 1) +
                             " time: keyframes must be in strictly increasing time order");
    }
    if (asset.reload.size() >= 2 &&
        (asset.reload.front().time != 0 || asset.reload.back().time != 1))
        errors.push_back("keyframe: the first keyframe must be at time 0 and the last at time 1");
    return errors;
}

std::vector<std::string> validate(const ProjectSettingsAsset &asset) {
    auto copy = asset;
    return schema::validate(copy);
}

// --- documents ---------------------------------------------------------------------------------

PhysicalMaterialAsset parsePhysicalMaterial(std::string_view text) {
    return parseFlat<PhysicalMaterialAsset>(text, "fps-physical-material",
                                            physicalMaterialFormatVersion);
}
std::string serializePhysicalMaterial(const PhysicalMaterialAsset &asset) {
    return serializeFlat(asset, "fps-physical-material", physicalMaterialFormatVersion);
}

SoundCueAsset parseSoundCue(std::string_view text) {
    return parseFlat<SoundCueAsset>(text, "fps-sound-cue", soundCueFormatVersion);
}
std::string serializeSoundCue(const SoundCueAsset &asset) {
    return serializeFlat(asset, "fps-sound-cue", soundCueFormatVersion);
}

DestructionPresetAsset parseDestructionPreset(std::string_view text) {
    return parseFlat<DestructionPresetAsset>(text, "fps-destruction-preset",
                                             destructionPresetFormatVersion);
}
std::string serializeDestructionPreset(const DestructionPresetAsset &asset) {
    return serializeFlat(asset, "fps-destruction-preset", destructionPresetFormatVersion);
}

ProjectSettingsAsset parseProjectSettings(std::string_view text) {
    return parseFlat<ProjectSettingsAsset>(text, "fps-project-settings",
                                           projectSettingsFormatVersion);
}
std::string serializeProjectSettings(const ProjectSettingsAsset &asset) {
    return serializeFlat(asset, "fps-project-settings", projectSettingsFormatVersion);
}

CharacterAsset parseCharacter(std::string_view text) {
    CharacterAsset asset;
    asset.hiddenJoints.clear(); // the file lists them; defaults only apply without a file
    std::vector<std::string> seen;
    readDocument(text, "fps-character", characterFormatVersion,
                 [&](const std::string &key, std::istringstream &rest) {
                     return schema::readRecord(asset, key, rest, seen);
                 });
    const auto errors = validate(asset);
    if (!errors.empty())
        assetFail("fps-character invalid: " + errors.front());
    return asset;
}
std::string serializeCharacter(const CharacterAsset &asset) {
    return serializeFlat(asset, "fps-character", characterFormatVersion);
}

// Weapons nest reload keyframe blocks: `keyframe` opens one, `endkeyframe` closes it.
WeaponPresentationAsset parseWeaponPresentation(std::string_view text) {
    WeaponPresentationAsset asset;
    asset.reload.clear(); // the file authors the choreography
    std::vector<std::string> seen;
    std::optional<ReloadKeyframe> open;
    std::vector<std::string> keySeen;
    readDocument(text, "fps-weapon", weaponPresentationFormatVersion,
                 [&](const std::string &key, std::istringstream &rest) {
                     if (key == "keyframe") {
                         if (open)
                             assetFail("nested keyframe; close the previous one with endkeyframe");
                         if (!(rest >> std::ws).eof())
                             assetFail("unexpected data after 'keyframe'");
                         open.emplace();
                         keySeen.clear();
                         return true;
                     }
                     if (key == "endkeyframe") {
                         if (!open)
                             assetFail("endkeyframe without keyframe");
                         asset.reload.push_back(*open);
                         open.reset();
                         return true;
                     }
                     if (open)
                         return schema::readRecord(*open, key, rest, keySeen);
                     return schema::readRecord(asset, key, rest, seen);
                 });
    if (open)
        assetFail("fps-weapon: keyframe block is missing endkeyframe");
    const auto errors = validate(asset);
    if (!errors.empty())
        assetFail("fps-weapon invalid: " + errors.front());
    return asset;
}

std::string serializeWeaponPresentation(const WeaponPresentationAsset &asset) {
    const auto errors = validate(asset);
    if (!errors.empty())
        throw std::invalid_argument("cannot save fps-weapon: " + errors.front());
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << "fps-weapon " << weaponPresentationFormatVersion << '\n';
    auto copy = asset;
    schema::write(text, copy);
    for (auto &key : copy.reload) {
        text << "keyframe\n";
        schema::write(text, key, "  ");
        text << "endkeyframe\n";
    }
    return text.str();
}

// Effects nest emitter blocks: `emitter` opens one, `endemitter` closes it.
EffectAsset parseEffect(std::string_view text) {
    EffectAsset asset;
    std::vector<std::string> seen;
    std::optional<EmitterAsset> open;
    std::vector<std::string> emitterSeen;
    readDocument(text, "fps-effect", effectFormatVersion,
                 [&](const std::string &key, std::istringstream &rest) {
                     if (key == "emitter") {
                         if (open)
                             assetFail("nested emitter; close the previous one with endemitter");
                         if (!(rest >> std::ws).eof())
                             assetFail("unexpected data after 'emitter'");
                         open.emplace();
                         emitterSeen.clear();
                         return true;
                     }
                     if (key == "endemitter") {
                         if (!open)
                             assetFail("endemitter without emitter");
                         asset.emitters.push_back(std::move(*open));
                         open.reset();
                         return true;
                     }
                     if (open)
                         return schema::readRecord(*open, key, rest, emitterSeen);
                     return schema::readRecord(asset, key, rest, seen);
                 },
                 // v1 -> v2 (ADR 0050): light fields are optional and default to "no light".
                 {{1, [](std::string_view body) { return std::string(body); }}});
    if (open)
        assetFail("fps-effect: emitter block is missing endemitter");
    const auto errors = validate(asset);
    if (!errors.empty())
        assetFail("fps-effect invalid: " + errors.front());
    return asset;
}

std::string serializeEffect(const EffectAsset &asset) {
    const auto errors = validate(asset);
    if (!errors.empty())
        throw std::invalid_argument("cannot save fps-effect: " + errors.front());
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << "fps-effect " << effectFormatVersion << '\n';
    auto copy = asset;
    schema::write(text, copy);
    for (auto &emitter : copy.emitters) {
        text << "emitter\n";
        schema::write(text, emitter, "  ");
        text << "endemitter\n";
    }
    return text.str();
}

std::vector<std::pair<std::string, std::string>> references(const PhysicalMaterialAsset &asset) {
    return collect(asset);
}
std::vector<std::pair<std::string, std::string>> references(const EffectAsset &asset) {
    auto result = collect(asset);
    for (const auto &emitter : asset.emitters) {
        auto more = collect(emitter);
        result.insert(result.end(), more.begin(), more.end());
    }
    return result;
}
std::vector<std::pair<std::string, std::string>> references(const DestructionPresetAsset &asset) {
    return collect(asset);
}
std::vector<std::pair<std::string, std::string>> references(const SoundCueAsset &asset) {
    return collect(asset);
}

std::vector<std::pair<std::string, std::string>> references(const CharacterAsset &asset) {
    return collect(asset);
}
std::vector<std::pair<std::string, std::string>> references(const WeaponPresentationAsset &asset) {
    return collect(asset);
}

void saveTextAsset(const std::filesystem::path &path, const std::string &contents) {
    static std::atomic<std::uint64_t> nextSaveId{0};
    const auto saveId = std::chrono::steady_clock::now().time_since_epoch().count() ^
                        nextSaveId.fetch_add(1, std::memory_order_relaxed);
    auto temporary = path;
    temporary += ".tmp-" + std::to_string(saveId);
    auto backup = path;
    backup += ".bak-" + std::to_string(saveId);
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output || !(output << contents))
            throw std::runtime_error("could not write temporary asset file");
    }
    std::error_code error;
    const bool existed = std::filesystem::exists(path);
    if (existed) {
        std::filesystem::rename(path, backup, error);
        if (error) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw std::runtime_error("could not preserve the existing asset file");
        }
    }
    std::filesystem::rename(temporary, path, error);
    if (error) {
        if (existed) {
            std::error_code restoreError;
            std::filesystem::rename(backup, path, restoreError);
        }
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw std::runtime_error("could not atomically replace the asset file");
    }
    if (existed)
        std::filesystem::remove(backup, error);
}

std::string readTextAsset(const std::filesystem::path &path) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error)
        throw std::runtime_error("asset file is missing or inaccessible");
    if (size > 1024 * 1024)
        throw std::runtime_error("asset file exceeds the 1 MiB limit");
    std::ifstream input(path, std::ios::binary);
    std::string contents(static_cast<std::size_t>(size), '\0');
    if (!input || !input.read(contents.data(), static_cast<std::streamsize>(size)))
        throw std::runtime_error("asset file could not be read");
    return contents;
}

std::string legacySurfaceMaterialPath(std::uint32_t surfaceId) {
    switch (surfaceId) {
    case 1:
        return "physics/materials/concrete.fpsphysmat";
    case 2:
        return "physics/materials/wood.fpsphysmat";
    case 3:
        return "physics/materials/metal.fpsphysmat";
    case 4:
        return "physics/materials/flesh.fpsphysmat";
    case 5:
        return "physics/materials/glass.fpsphysmat";
    default:
        return {}; // 0 and unknown ids use the project default material
    }
}

std::string legacyDestructionPresetPath(int material) {
    switch (material) {
    case 0:
        return "destruction/glass.fpsdestruct";
    case 2:
        return "destruction/concrete.fpsdestruct";
    case 3:
        return "destruction/metal.fpsdestruct";
    default:
        return "destruction/wood.fpsdestruct"; // Wood and Custom (Custom started from Wood)
    }
}

float legacyDestructionHealth(int material) {
    switch (material) {
    case 0:
        return 20;
    case 2:
        return 600;
    case 3:
        return 5000;
    default:
        return 120;
    }
}

} // namespace fps::scene
