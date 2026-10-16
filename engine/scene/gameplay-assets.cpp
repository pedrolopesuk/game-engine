#include "engine/scene/gameplay-assets.hpp"

#include "engine/scene/material-asset.hpp"
#include "engine/scene/versioned-document.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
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
    requireText("weapon-socket", asset.weaponSocket);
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

std::vector<std::string> validate(const AmmoAsset &asset) {
    auto copy = asset;
    auto errors = schema::validate(copy);
    if (asset.name.empty())
        errors.insert(errors.begin(), "name: must not be empty");
    return errors;
}

std::vector<std::string> validate(const ItemAsset &asset) {
    auto copy = asset;
    auto errors = schema::validate(copy);
    if (asset.name.empty())
        errors.insert(errors.begin(), "name: must not be empty");
    if (!asset.worldObject.empty() && !validAssetReference(asset.worldObject, ".fpsobj"))
        errors.push_back("world-object: must be a project-relative .fpsobj");
    return errors;
}

std::vector<std::string> validate(const ProjectileAsset &asset) {
    auto copy = asset;
    auto errors = schema::validate(copy);
    if (asset.name.empty())
        errors.insert(errors.begin(), "name: must not be empty");
    return errors;
}

std::vector<std::string> validate(const ProjectSettingsAsset &asset) {
    auto copy = asset;
    return schema::validate(copy);
}

ProjectAntiAliasingMethod
effectiveProjectAntiAliasingMethod(const ProjectSettingsAsset &settings,
                                   std::optional<bool> legacySceneFxaa) noexcept {
    if (settings.antiAliasingMethodMigrated && legacySceneFxaa)
        return *legacySceneFxaa ? ProjectAntiAliasingMethod::Fxaa : ProjectAntiAliasingMethod::None;
    return settings.antiAliasingMethod;
}

std::vector<std::string> validate(const MovementTuningAsset &asset) {
    auto copy = asset;
    auto errors = schema::validate(copy);
    if (asset.name.empty())
        errors.insert(errors.begin(), "name: must not be empty");
    if (asset.sprintSpeed < asset.walkSpeed)
        errors.push_back("sprint-speed: must be greater than or equal to walk speed");
    return errors;
}

std::vector<std::string> validate(const GameModeAsset &asset) {
    auto copy = asset;
    auto errors = schema::validate(copy);
    if (asset.name.empty())
        errors.insert(errors.begin(), "name: must not be empty");
    if (asset.defaultPawn.empty() || !validAssetReference(asset.defaultPawn, ".fpsobj"))
        errors.push_back("default-pawn: must reference a project-relative .fpsobj");
    if (asset.respawnMode == RespawnMode::Wave && asset.respawnWaveSeconds <= 0)
        errors.push_back("respawn-wave-seconds: wave respawn needs an interval above 0");
    if (asset.teams.size() > maximumGameTeams)
        errors.push_back("team: at most " + std::to_string(maximumGameTeams) + " teams");
    for (std::size_t index = 0; index < asset.teams.size(); ++index) {
        const auto &team = asset.teams[index];
        const std::string label = "team " + std::to_string(index) + ": ";
        if (team.name.empty() || team.name.size() > 32)
            errors.push_back(label + "name must be 1-32 characters");
        for (std::size_t other = 0; other < index; ++other)
            if (asset.teams[other].name == team.name)
                errors.push_back(label + "name must be unique");
        if (team.maxPlayers < 0 || team.maxPlayers > maximumTeamPlayers)
            errors.push_back(label + "max players must be 0-" + std::to_string(maximumTeamPlayers) +
                             " (0 = unlimited)");
        for (const float channel : team.colour)
            if (!std::isfinite(channel) || channel < 0 || channel > 1)
                errors.push_back(label + "colour channels must be 0-1");
    }
    return errors;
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
    ProjectSettingsAsset asset;
    std::vector<std::string> seen;
    std::uint32_t sourceVersion = 0;
    {
        std::istringstream header{std::string(text.substr(0, text.find('\n')))};
        std::string signature;
        if (!(header >> signature >> sourceVersion) || signature != "fps-project-settings")
            assetFail("expected 'fps-project-settings' header");
    }
    static const std::vector<DocumentMigration> migrations{
        {1, [](std::string_view body) { return std::string(body); }},
        {2,
         [](std::string_view body) {
             std::string migrated(body);
             migrated += "\nanti-aliasing-method fxaa\n";
             return migrated;
         }},
        // v4 adds repeated loadout-item records; older documents have none (empty loadout).
        {3, [](std::string_view body) { return std::string(body); }},
        // v5 adds the damage-table reference; older documents use the default multipliers.
        {4, [](std::string_view body) { return std::string(body); }},
        // v6 adds default-ui-style (absent = none): nothing to rewrite.
        {5, [](std::string_view body) { return std::string(body); }}};
    asset.antiAliasingMethodMigrated = sourceVersion < projectSettingsFormatVersion;
    readDocument(
        text, "fps-project-settings", projectSettingsFormatVersion,
        [&](const std::string &key, std::istringstream &rest) {
            return schema::readRecord(asset, key, rest, seen);
        },
        migrations);
    const auto errors = validate(asset);
    if (!errors.empty())
        assetFail("fps-project-settings invalid: " + errors.front());
    return asset;
}
std::string serializeProjectSettings(const ProjectSettingsAsset &asset) {
    return serializeFlat(asset, "fps-project-settings", projectSettingsFormatVersion);
}

MovementTuningAsset parseMovementTuning(std::string_view text) {
    return parseFlat<MovementTuningAsset>(text, "fps-movement", movementTuningFormatVersion);
}
std::string serializeMovementTuning(const MovementTuningAsset &asset) {
    return serializeFlat(asset, "fps-movement", movementTuningFormatVersion);
}
GameModeAsset parseGameMode(std::string_view text) {
    GameModeAsset asset;
    std::vector<std::string> seen;
    // v2 adds the AI fields default-behavior-tree / default-blackboard; v3 adds kill-score and
    // repeated team records. Older documents migrate unchanged: omitted fields keep their
    // defaults, and a v1/v2 mode is free-for-all.
    static const std::vector<DocumentMigration> migrations{
        {1, [](std::string_view body) { return std::string(body); }},
        {2, [](std::string_view body) { return std::string(body); }},
        {3, [](std::string_view body) { return std::string(body); }},
        {4, [](std::string_view body) { return std::string(body); }},
        {5, [](std::string_view body) { return std::string(body); }},
        // v7 adds the death flow fields (ADR 0067); older modes respawn automatically, show no
        // death screen and keep the camera where it was.
        {6, [](std::string_view body) { return std::string(body); }}};
    readDocument(
        text, "fps-game-mode", gameModeFormatVersion,
        [&](const std::string &key, std::istringstream &rest) {
            if (key == "team") {
                GameTeamAsset team;
                if (!(rest >> std::quoted(team.name)))
                    assetFail("'team' expects a quoted name");
                for (auto &channel : team.colour)
                    if (!(rest >> channel))
                        assetFail("'team' expects four colour channels");
                int friendly = 0;
                if (!(rest >> team.maxPlayers >> friendly) || (friendly != 0 && friendly != 1))
                    assetFail("'team' expects max players and friendly fire 0 or 1");
                team.friendlyFire = friendly == 1;
                if (!(rest >> std::ws).eof())
                    assetFail("unexpected trailing data after 'team'");
                asset.teams.push_back(std::move(team));
                return true;
            }
            return schema::readRecord(asset, key, rest, seen);
        },
        migrations);
    const auto errors = validate(asset);
    if (!errors.empty())
        assetFail("fps-game-mode invalid: " + errors.front());
    return asset;
}
std::string serializeGameMode(const GameModeAsset &asset) {
    auto text = serializeFlat(asset, "fps-game-mode", gameModeFormatVersion);
    std::ostringstream teams;
    teams.imbue(std::locale::classic());
    for (const auto &team : asset.teams) {
        teams << "team " << std::quoted(team.name);
        for (const float channel : team.colour)
            teams << ' ' << schema::formatFloat(channel);
        teams << ' ' << team.maxPlayers << ' ' << (team.friendlyFire ? 1 : 0) << '\n';
    }
    text += teams.str();
    return text;
}

CharacterAsset parseCharacter(std::string_view text) {
    CharacterAsset asset;
    asset.hiddenJoints.clear(); // the file lists them; defaults only apply without a file
    std::vector<std::string> seen;
    // v2 adds the held weapon and its socket; a v1 character keeps the defaults (no change).
    static const std::vector<DocumentMigration> migrations{
        {1, [](std::string_view body) { return std::string(body); }}};
    readDocument(
        text, "fps-character", characterFormatVersion,
        [&](const std::string &key, std::istringstream &rest) {
            return schema::readRecord(asset, key, rest, seen);
        },
        migrations);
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

AmmoAsset parseAmmo(std::string_view text) {
    return parseFlat<AmmoAsset>(text, "fps-ammo", ammoFormatVersion);
}
std::string serializeAmmo(const AmmoAsset &asset) {
    return serializeFlat(asset, "fps-ammo", ammoFormatVersion);
}

std::vector<std::string> validate(const DamageTableAsset &asset) {
    std::vector<std::string> errors;
    const auto check = [&](const std::array<float, damageTypeCount> &scales, const char *label) {
        for (std::size_t index = 0; index < damageTypeCount; ++index)
            if (!std::isfinite(scales[index]) || scales[index] < 0 || scales[index] > 10)
                errors.push_back(std::string(label) + " " +
                                 damageTypeName(static_cast<DamageType>(index)) +
                                 ": multiplier must be finite and within 0..10");
    };
    check(asset.targetScale, "target");
    check(asset.playerScale, "player");
    return errors;
}

DamageTableAsset parseDamageTable(std::string_view text) {
    DamageTableAsset asset;
    readDocument(text, "fps-damage-table", damageTableFormatVersion,
                 [&](const std::string &key, std::istringstream &rest) {
                     if (key != "target" && key != "player")
                         return false;
                     std::string name;
                     float scale = 0;
                     if (!(rest >> name >> scale))
                         assetFail("'" + key + "' expects a damage type name and a multiplier");
                     int index = -1;
                     for (const auto &entry : damageTypeNames)
                         if (name == entry.name)
                             index = entry.value;
                     if (index < 0)
                         assetFail("unknown damage type '" + name + "'");
                     if (!(rest >> std::ws).eof())
                         assetFail("unexpected trailing data after '" + key + "'");
                     (key == "target" ? asset.targetScale : asset.playerScale)[index] = scale;
                     return true;
                 });
    const auto errors = validate(asset);
    if (!errors.empty())
        assetFail("fps-damage-table invalid: " + errors.front());
    return asset;
}

std::string serializeDamageTable(const DamageTableAsset &asset) {
    const auto errors = validate(asset);
    if (!errors.empty())
        throw std::invalid_argument("fps-damage-table invalid: " + errors.front());
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(9);
    out << "fps-damage-table " << damageTableFormatVersion << '\n';
    for (const auto *label : {"target", "player"}) {
        const auto &scales =
            std::string_view(label) == "target" ? asset.targetScale : asset.playerScale;
        for (std::size_t index = 0; index < damageTypeCount; ++index)
            out << label << ' ' << damageTypeName(static_cast<DamageType>(index)) << ' '
                << scales[index] << '\n';
    }
    return out.str();
}

ItemAsset parseItem(std::string_view text) {
    return parseFlat<ItemAsset>(text, "fps-item", itemFormatVersion);
}

std::string serializeItem(const ItemAsset &asset) {
    return serializeFlat(asset, "fps-item", itemFormatVersion);
}

ProjectileAsset parseProjectile(std::string_view text) {
    return parseFlat<ProjectileAsset>(text, "fps-projectile", projectileFormatVersion);
}
std::string serializeProjectile(const ProjectileAsset &asset) {
    return serializeFlat(asset, "fps-projectile", projectileFormatVersion);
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
std::vector<std::pair<std::string, std::string>> references(const AmmoAsset &asset) {
    return collect(asset);
}
std::vector<std::pair<std::string, std::string>> references(const ItemAsset &asset) {
    return collect(asset);
}
std::vector<std::pair<std::string, std::string>> references(const ProjectileAsset &asset) {
    return collect(asset);
}
std::vector<std::pair<std::string, std::string>> references(const ProjectSettingsAsset &asset) {
    auto result = collect(asset);
    std::erase_if(result, [](const auto &reference) {
        return reference.second == ".ttf" || reference.second == "font";
    });
    return result;
}
std::vector<std::pair<std::string, std::string>> references(const GameModeAsset &asset) {
    return collect(asset);
}
std::vector<std::pair<std::string, std::string>> references(const MovementTuningAsset &asset) {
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

// --- render materials (ADR 0054) ---------------------------------------------------------------

namespace {

constexpr const char *materialSignature = "fps-material";

// `key -> whole line` for every field of a fully written material (all keys are single-valued).
std::vector<std::pair<std::string, std::string>> materialLines(const MaterialAsset &asset) {
    std::ostringstream text;
    text.imbue(std::locale::classic());
    auto copy = asset;
    schema::write(text, copy);
    std::vector<std::pair<std::string, std::string>> lines;
    std::istringstream input(text.str());
    std::string line;
    while (std::getline(input, line))
        lines.emplace_back(line.substr(0, line.find(' ')), line);
    return lines;
}

} // namespace

std::vector<std::string> validate(const MaterialAsset &asset) {
    auto copy = asset;
    auto errors = schema::validate(copy);
    if (asset.name.empty())
        errors.insert(errors.begin(), "name: must not be empty");
    return errors;
}

std::vector<std::pair<std::string, std::string>> references(const MaterialAsset &asset) {
    return collect(asset);
}

MaterialDocument parseMaterialDocument(std::string_view text) {
    MaterialDocument document;
    readDocument(text, materialSignature, materialFormatVersion,
                 [&](const std::string &key, std::istringstream &rest) {
                     return schema::readRecord(document.asset, key, rest, document.overrides);
                 });
    const auto errors = validate(document.asset);
    if (!errors.empty())
        assetFail(std::string(materialSignature) + " invalid: " + errors.front());
    return document;
}

MaterialAsset applyMaterialDocument(const MaterialAsset &base, std::string_view text) {
    auto asset = base;
    std::vector<std::string> seen;
    readDocument(text, materialSignature, materialFormatVersion,
                 [&](const std::string &key, std::istringstream &rest) {
                     return schema::readRecord(asset, key, rest, seen);
                 });
    // An instance never inherits its parent's name or parent link.
    if (std::find(seen.begin(), seen.end(), "name") == seen.end())
        asset.name = MaterialAsset{}.name;
    if (std::find(seen.begin(), seen.end(), "parent") == seen.end())
        asset.parent.clear();
    const auto errors = validate(asset);
    if (!errors.empty())
        assetFail(std::string(materialSignature) + " invalid: " + errors.front());
    return asset;
}

MaterialAsset resolveMaterial(const std::string &path,
                              const std::function<std::string(const std::string &)> &readText) {
    std::vector<std::string> chain; // leaf first
    std::vector<std::string> texts;
    for (auto current = path; !current.empty();) {
        if (std::find(chain.begin(), chain.end(), current) != chain.end())
            assetFail("material parent cycle through '" + current + "'");
        if (chain.size() == maximumMaterialChainDepth)
            assetFail("material '" + path + "' has more than " +
                      std::to_string(maximumMaterialChainDepth) + " parent levels");
        auto text = readText(current);
        try {
            const auto document = parseMaterialDocument(text);
            chain.push_back(current);
            current = document.asset.parent;
        } catch (const std::runtime_error &error) {
            assetFail("material '" + current + "': " + error.what());
        }
        texts.push_back(std::move(text));
    }
    MaterialAsset resolved;
    for (auto index = texts.size(); index-- > 0;)
        resolved = applyMaterialDocument(resolved, texts[index]);
    return resolved;
}

std::string serializeMaterial(const MaterialAsset &asset) {
    return serializeFlat(asset, materialSignature, materialFormatVersion);
}

std::string serializeMaterialInstance(const MaterialAsset &asset,
                                      const MaterialAsset &resolvedParent) {
    if (asset.parent.empty())
        throw std::invalid_argument("cannot save fps-material instance: parent is empty");
    const auto errors = validate(asset);
    if (!errors.empty())
        throw std::invalid_argument(std::string("cannot save fps-material: ") + errors.front());
    const auto parentLines = materialLines(resolvedParent);
    std::ostringstream text;
    text << materialSignature << ' ' << materialFormatVersion << '\n';
    for (const auto &[key, line] : materialLines(asset)) {
        const bool inherited =
            std::any_of(parentLines.begin(), parentLines.end(),
                        [&](const auto &parentLine) { return parentLine.second == line; });
        if (key == "name" || key == "parent" || !inherited)
            text << line << '\n';
    }
    return text.str();
}

} // namespace fps::scene
