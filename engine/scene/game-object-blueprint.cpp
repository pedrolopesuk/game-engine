#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/gameplay-assets.hpp"
#include "engine/scene/property-reflection.hpp"
#include "engine/scene/versioned-document.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <type_traits>

namespace fps::scene {
namespace {

[[noreturn]] void fail(const std::string &message) {
    throw std::runtime_error("game-object blueprint invalid: " + message);
}

std::string_view trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string_view::npos)
        return {};
    return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}

bool validResourcePath(const std::string &value, std::string_view extension) {
    if (value.empty())
        return true;
    const std::filesystem::path path(value);
    if (value.size() > 256 || path.is_absolute() || path.has_root_path() ||
        path.extension() != extension || value.find_first_of("\\\r\n") != std::string::npos)
        return false;
    for (const auto &part : path)
        if (part == "..")
            return false;
    return true;
}

bool validMeshResourcePath(const std::string &value) {
    if (value.empty())
        return true;
    const auto extension = std::filesystem::path(value).extension().string();
    return (extension == ".fpsmesh" || extension == ".glb" || extension == ".gltf") &&
           validResourcePath(value, extension);
}

template <typename T> void expectEnd(T &stream, const std::string &what) {
    if (!(stream >> std::ws).eof())
        fail("unexpected trailing data in " + what);
}

std::string line(std::istringstream &source, const std::string &what) {
    std::string value;
    if (!std::getline(source, value))
        fail("truncated " + what);
    return std::string(trim(value));
}

std::string readQuotedLine(std::istringstream &source, const char *expected) {
    std::istringstream input(line(source, expected));
    std::string keyword, value;
    if (!(input >> keyword >> std::quoted(value)) || keyword != expected)
        fail(std::string("malformed ") + expected + " field");
    expectEnd(input, expected);
    return value;
}

void writeReflectedFields(std::ostream &output, const GameObjectComponent &component) {
    const auto *type = propertyType(component);
    if (!type)
        fail("unregistered component type");
    output << "component " << type->name << '\n';
    for (std::size_t index = 0; index < type->fieldCount; ++index) {
        const auto &field = type->fields[index];
        const auto value = field.get(component);
        output << field.name << ' ';
        if (field.type == ComponentPropertyType::String ||
            field.type == ComponentPropertyType::Resource)
            output << std::quoted(std::get<std::string>(value));
        else if (field.type == ComponentPropertyType::Boolean)
            output << (std::get<bool>(value) ? 1 : 0);
        else if (field.type == ComponentPropertyType::Integer ||
                 field.type == ComponentPropertyType::Enum)
            output << std::get<std::int64_t>(value);
        else if (const auto *number = std::get_if<double>(&value)) {
            char buffer[64]{};
            const auto converted =
                std::to_chars(std::begin(buffer), std::end(buffer), static_cast<float>(*number));
            if (converted.ec != std::errc{})
                fail(std::string("could not serialize ") + field.name);
            output.write(buffer, converted.ptr - buffer);
        } else {
            const auto &channels = std::get<std::array<float, 4>>(value);
            output << channels[0] << ' ' << channels[1] << ' ' << channels[2] << ' ' << channels[3];
        }
        output << '\n';
    }
    output << "endcomponent\n";
}

GameObjectComponent makeReflectedComponent(std::string_view name) {
    if (name == "mesh")
        return MeshComponent{};
    if (name == "collider")
        return ColliderComponent{};
    if (name == "weapon")
        return WeaponComponent{};
    if (name == "animation")
        return AnimationComponent{};
    if (name == "audio-emitter")
        return AudioEmitterComponent{};
    if (name == "script")
        return ScriptComponent{};
    if (name == "destructible")
        return DestructibleComponent{};
    if (name == "explosive")
        return ExplosiveComponent{};
    if (name == "light")
        return LightComponent{};
    if (name == "character")
        return CharacterComponent{};
    if (name == "camera")
        return CameraComponent{};
    if (name == "movement")
        return MovementComponent{};
    if (name == "post-process-volume")
        return PostProcessVolumeComponent{};
    if (name == "pickup")
        return PickupComponent{};
    fail("unknown component type '" + std::string(name) + "'");
}

GameObjectComponent readReflectedComponent(std::istringstream &source, std::string_view name) {
    // Fields are keyed by name (ADR 0048): any order, each at most once, omitted fields keep the
    // component defaults, unknown fields fail. `endcomponent` closes the block.
    auto component = makeReflectedComponent(name);
    const auto *type = propertyType(component);
    std::vector<const PropertyFieldDescriptor *> seen;
    for (;;) {
        auto content = line(source, "component field");
        if (content == "endcomponent")
            break;
        std::istringstream input(content);
        input.imbue(std::locale::classic());
        std::string keyword;
        if (!(input >> keyword))
            fail("malformed component field");
        const auto *field = propertyField(*type, keyword);
        if (!field)
            fail("unknown field '" + keyword + "' in component '" + std::string(name) + "'");
        if (std::find(seen.begin(), seen.end(), field) != seen.end())
            fail("duplicate field '" + keyword + "' in component '" + std::string(name) + "'");
        seen.push_back(field);
        PropertyValue value;
        if (field->type == ComponentPropertyType::String ||
            field->type == ComponentPropertyType::Resource) {
            std::string text;
            if (!(input >> std::quoted(text)))
                fail(std::string("malformed ") + field->name + " field");
            value = std::move(text);
        } else if (field->type == ComponentPropertyType::Boolean ||
                   field->type == ComponentPropertyType::Integer ||
                   field->type == ComponentPropertyType::Enum) {
            std::int64_t integer = 0;
            if (!(input >> integer))
                fail(std::string("malformed ") + field->name + " field");
            if (field->type == ComponentPropertyType::Boolean && integer != 0 && integer != 1)
                fail(std::string("invalid ") + field->name + " field");
            value = field->type == ComponentPropertyType::Boolean ? PropertyValue{integer != 0}
                                                                  : PropertyValue{integer};
        } else if (std::holds_alternative<std::array<float, 4>>(field->get(component))) {
            std::array<float, 4> channels{};
            if (!(input >> channels[0] >> channels[1] >> channels[2] >> channels[3]))
                fail(std::string("malformed ") + field->name + " field");
            value = channels;
        } else {
            double number = 0;
            if (!(input >> number))
                fail(std::string("malformed ") + field->name + " field");
            value = number;
        }
        expectEnd(input, field->name);
        if (!field->set(component, value))
            fail(std::string("invalid ") + field->name + " field");
    }
    return component;
}

// v2 -> v3 (ADR 0048): collider `surface-id N` becomes a physical-material reference and the
// ADR 0047 destructible block (material + 12 tuning values) becomes a preset reference whose
// health-scale keeps the authored health relative to that preset. Other tuning values are now
// owned by the preset asset.
std::string migrateBlueprintV2(std::string_view body) {
    std::istringstream input{std::string(body)};
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<float>::max_digits10);
    std::string record, component;
    int material = 1;
    float health = 120;
    int enabled = 1;
    while (std::getline(input, record)) {
        const auto text = std::string(trim(record));
        std::istringstream fields(text);
        fields.imbue(std::locale::classic());
        std::string keyword;
        fields >> keyword;
        if (keyword == "component") {
            fields >> component;
            if (component == "destructible") {
                material = 1;
                health = 120;
                enabled = 1;
            }
            output << text << '\n';
            continue;
        }
        if (keyword == "endcomponent") {
            if (component == "destructible") {
                const float scale =
                    std::clamp(health / legacyDestructionHealth(material), .01f, 100.f);
                output << "enabled " << enabled << "\npreset "
                       << std::quoted(legacyDestructionPresetPath(material)) << "\nhealth-scale "
                       << scale << "\nanchor 0\ncell-size 0\n";
            }
            component.clear();
            output << text << '\n';
            continue;
        }
        if (component == "collider" && keyword == "surface-id") {
            std::uint32_t surface = 0;
            if (!(fields >> surface))
                fail("cannot migrate malformed surface-id field");
            output << "physical-material " << std::quoted(legacySurfaceMaterialPath(surface))
                   << '\n';
            continue;
        }
        if (component == "destructible") {
            if (keyword == "material" && !(fields >> material))
                fail("cannot migrate malformed destructible material");
            if (keyword == "health" && !(fields >> health))
                fail("cannot migrate malformed destructible health");
            if (keyword == "enabled" && !(fields >> enabled))
                fail("cannot migrate malformed destructible enabled flag");
            continue; // every v2 tuning field is now owned by the preset
        }
        output << record << '\n';
    }
    return output.str();
}

void applyOverrides(WeaponComponent &weapon, const WeaponComponentOverrides &overrides) {
    if (overrides.damage)
        weapon.damage = *overrides.damage;
    if (overrides.fireInterval)
        weapon.fireInterval = *overrides.fireInterval;
    if (overrides.magazine)
        weapon.magazine = *overrides.magazine;
    if (overrides.reserve)
        weapon.reserve = *overrides.reserve;
    if (overrides.reloadSeconds)
        weapon.reloadSeconds = *overrides.reloadSeconds;
    if (overrides.range)
        weapon.range = *overrides.range;
}

} // namespace

std::vector<GameObjectDiagnostic> validate(const GameObjectBlueprint &blueprint) {
    std::vector<GameObjectDiagnostic> errors;
    const auto add = [&](std::string code, std::string message) {
        errors.push_back({std::move(code), std::move(message)});
    };
    if (blueprint.displayName.empty() || blueprint.displayName.size() > 64 ||
        trim(blueprint.displayName) != blueprint.displayName ||
        blueprint.displayName.find_first_of("\r\n") != std::string::npos)
        add("gameobject.name", "display name must contain 1..64 single-line characters");
    if (blueprint.components.size() > 32)
        add("gameobject.components", "a game object may contain at most 32 components");
    unsigned meshCount = 0, colliderCount = 0, weaponCount = 0, animationCount = 0,
             audioEmitterCount = 0, scriptCount = 0, destructibleCount = 0, explosiveCount = 0,
             lightCount = 0, characterCount = 0, cameraCount = 0, movementCount = 0,
             postProcessVolumeCount = 0;
    for (const auto &component : blueprint.components) {
        std::visit(
            [&](const auto &value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, MeshComponent>) {
                    ++meshCount;
                    if (!validMeshResourcePath(value.meshResource))
                        add("mesh.resource", "mesh reference must be a project-relative static "
                                             "GLB/glTF or .fpsmesh");
                    const auto textureExtension =
                        std::filesystem::path(value.textureResource).extension().string();
                    if (!value.textureResource.empty() &&
                        (textureExtension != ".bmp" && textureExtension != ".png" &&
                         textureExtension != ".jpg" && textureExtension != ".jpeg"))
                        add("mesh.texture", "texture reference must be a relative BMP/PNG/JPEG");
                    if (!validResourcePath(value.textureResource, textureExtension))
                        add("mesh.texture", "texture reference must remain inside the project");
                    if (!value.materialResource.empty() &&
                        !validResourcePath(value.materialResource, ".fpsmat"))
                        add("mesh.material",
                            "material reference must be a project-relative .fpsmat");
                    for (const auto channel : value.tint)
                        if (!std::isfinite(channel) || channel < 0 || channel > 1) {
                            add("mesh.tint", "tint channels must be finite and within 0..1");
                            break;
                        }
                    if (!std::isfinite(value.tiling) || value.tiling <= 0 || value.tiling > 64)
                        add("mesh.tiling", "tiling must be finite and within (0, 64]");
                } else if constexpr (std::is_same_v<T, ColliderComponent>) {
                    ++colliderCount;
                    if (static_cast<unsigned>(value.shape) >
                            static_cast<unsigned>(ColliderShape::Capsule) ||
                        static_cast<unsigned>(value.motion) >
                            static_cast<unsigned>(ColliderMotion::Dynamic))
                        add("collider.enum", "collider shape or motion is unsupported");
                    if (!std::isfinite(value.friction) || value.friction < 0 || value.friction > 4)
                        add("collider.friction", "friction must be finite and within 0..4");
                    if (!std::isfinite(value.restitution) || value.restitution < 0 ||
                        value.restitution > 1)
                        add("collider.restitution", "restitution must be finite and within 0..1");
                    if (value.layer == 0 || (value.layer & (value.layer - 1)) != 0)
                        add("collider.layer", "layer must contain exactly one nonzero bit");
                    if (!std::isfinite(value.massKg) ||
                        (value.massKg != 0 && (value.massKg < 0.01f || value.massKg > 100000)))
                        add("collider.mass", "mass must be 0 (automatic) or within 0.01..100000");
                    if (!std::isfinite(value.linearDamping) || value.linearDamping < 0 ||
                        value.linearDamping > 10 || !std::isfinite(value.angularDamping) ||
                        value.angularDamping < 0 || value.angularDamping > 10)
                        add("collider.damping", "damping must be finite and within 0..10");
                    if (!validAssetReference(value.physicalMaterial, ".fpsphysmat"))
                        add("collider.physical-material",
                            "physical material must be empty or a project-relative .fpsphysmat");
                    if (!std::isfinite(value.dragCoefficient) || value.dragCoefficient < 0 ||
                        value.dragCoefficient > 5)
                        add("collider.drag", "drag coefficient must be finite and within 0..5");
                    for (const float axis :
                         {value.initialVelocityX, value.initialVelocityY, value.initialVelocityZ})
                        if (!std::isfinite(axis) || axis < -1000 || axis > 1000) {
                            add("collider.initial-velocity",
                                "initial velocity axes must be finite and within -1000..1000");
                            break;
                        }
                } else if constexpr (std::is_same_v<T, WeaponComponent>) {
                    ++weaponCount;
                    if (value.weaponId.empty() || value.weaponId.size() > 48 ||
                        value.weaponId.find_first_not_of(
                            "abcdefghijklmnopqrstuvwxyz0123456789-_") != std::string::npos)
                        add("weapon.id", "id must use 1..48 lowercase letters, digits, '-' or '_'");
                    if (value.displayName.empty() || value.displayName.size() > 64 ||
                        trim(value.displayName) != value.displayName ||
                        value.displayName.find_first_of("\r\n") != std::string::npos)
                        add("weapon.name",
                            "display name must contain 1..64 single-line characters");
                    if (static_cast<unsigned>(value.fireMode) >
                            static_cast<unsigned>(WeaponFireMode::Projectile) ||
                        static_cast<unsigned>(value.triggerMode) >
                            static_cast<unsigned>(WeaponTriggerMode::Auto))
                        add("weapon.fire-mode",
                            "fire or trigger mode is not supported by the runtime");
                    if (value.fireMode == WeaponFireMode::Projectile && value.projectile.empty())
                        add("weapon.projectile",
                            "projectile fire mode requires a .fpsprojectile reference");
                    if (!std::isfinite(value.damage) || value.damage <= 0 || value.damage > 1000)
                        add("weapon.damage", "damage must be finite and within (0, 1000]");
                    if (!std::isfinite(value.fireInterval) || value.fireInterval <= 0 ||
                        value.fireInterval > 10)
                        add("weapon.fire-interval", "interval must be finite and within (0, 10]");
                    if (value.magazine <= 0 || value.magazine > 100000)
                        add("weapon.magazine", "magazine must be within 1..100000 rounds");
                    if (value.reserve < 0 || value.reserve > 100000)
                        add("weapon.reserve", "reserve must be within 0..100000 rounds");
                    if (!std::isfinite(value.reloadSeconds) || value.reloadSeconds <= 0 ||
                        value.reloadSeconds > 60)
                        add("weapon.reload", "reload time must be finite and within (0, 60]");
                    if (!std::isfinite(value.range) || value.range <= 0 || value.range > 1000)
                        add("weapon.range", "range must be finite and within (0, 1000]");
                    for (const auto *effect :
                         {&value.muzzleEffect, &value.tracerEffect, &value.casingEffect})
                        if (!validAssetReference(*effect, ".fpsfx")) {
                            add("weapon.effect", "weapon effects must be project-relative .fpsfx");
                            break;
                        }
                    for (const auto *cue :
                         {&value.fireSound, &value.dryFireSound, &value.reloadOutSound,
                          &value.reloadInSound, &value.reloadBoltSound, &value.equipSound,
                          &value.holsterSound, &value.throwSound})
                        if (!validAssetReference(*cue, ".fpscue")) {
                            add("weapon.sound", "weapon sounds must be project-relative .fpscue");
                            break;
                        }
                    if (!validAssetReference(value.ammoType, ".fpsammo"))
                        add("weapon.ammo-type",
                            "ammo type must be empty or a project-relative .fpsammo");
                    if (!validAssetReference(value.projectile, ".fpsprojectile"))
                        add("weapon.projectile",
                            "projectile must be empty or a project-relative .fpsprojectile");
                } else if constexpr (std::is_same_v<T, AnimationComponent>) {
                    ++animationCount;
                    if (value.graphResource.empty() &&
                        (value.clip.empty() || value.clip.size() > 128 ||
                         value.clip.find_first_of("\r\n") != std::string::npos))
                        add("animation.clip",
                            "clip name must contain 1..128 single-line characters");
                    if (!validResourcePath(value.graphResource, ".fpanim"))
                        add("animation.graph",
                            "graph reference must be a project-relative .fpanim");
                    if (!std::isfinite(value.playbackSpeed) || value.playbackSpeed < 0 ||
                        value.playbackSpeed > 16)
                        add("animation.speed", "playback speed must be finite and within [0, 16]");
                } else if constexpr (std::is_same_v<T, AudioEmitterComponent>) {
                    ++audioEmitterCount;
                    if (value.audioResource.empty() ||
                        !validResourcePath(value.audioResource, ".wav"))
                        add("audio.resource",
                            "audio reference must be a project-relative .wav resource");
                    if (!std::isfinite(value.gain) || value.gain < 0 || value.gain > 4)
                        add("audio.gain", "emitter gain must be finite and within [0, 4]");
                    if (!std::isfinite(value.minimumDistance) || value.minimumDistance < .01f ||
                        value.minimumDistance > 10000 || !std::isfinite(value.maximumDistance) ||
                        value.maximumDistance <= value.minimumDistance ||
                        value.maximumDistance > 10000)
                        add("audio.distance",
                            "spatial distances must satisfy 0.01 <= min < max <= 10000 meters");
                } else if constexpr (std::is_same_v<T, ScriptComponent>) {
                    ++scriptCount;
                    if (!validResourcePath(value.graphResource, ".fpsgraph") ||
                        value.graphResource.empty())
                        add("script.graph", "script graph must be a project-relative .fpsgraph");
                } else if constexpr (std::is_same_v<T, DestructibleComponent>) {
                    ++destructibleCount;
                    if (const char *field = destructibleError(value))
                        add(std::string("destructible.") + field,
                            "destructible value is outside its supported range");
                } else if constexpr (std::is_same_v<T, PickupComponent>) {
                    if (!validAssetReference(value.item, ".fpsitem"))
                        add("pickup.item", "pickup item must be a project-relative .fpsitem");
                    if (value.count < 1 || value.count > 1000)
                        add("pickup.count", "pickup count must be within 1..1000");
                    if (!std::isfinite(value.radius) || value.radius < .1f || value.radius > 10)
                        add("pickup.radius", "pickup radius must be finite and within 0.1..10");
                } else if constexpr (std::is_same_v<T, ExplosiveComponent>) {
                    ++explosiveCount;
                    if (const char *field = explosiveError(value))
                        add(std::string("explosive.") + field,
                            "explosive value is outside its supported range");
                } else if constexpr (std::is_same_v<T, LightComponent>) {
                    ++lightCount;
                    if (const char *field = lightError(value))
                        add(std::string("light.") + field,
                            "light value is outside its supported range");
                } else if constexpr (std::is_same_v<T, CharacterComponent>) {
                    ++characterCount;
                    if (!validResourcePath(value.characterResource, ".fpschar"))
                        add("character.resource",
                            "character reference must be a project-relative .fpschar");
                    if (!std::isfinite(value.capsuleRadius) || value.capsuleRadius < .1f ||
                        value.capsuleRadius > 2 || !std::isfinite(value.capsuleHeight) ||
                        value.capsuleHeight < value.capsuleRadius * 2 || value.capsuleHeight > 5)
                        add("character.capsule", "capsule dimensions are outside supported ranges");
                } else if constexpr (std::is_same_v<T, CameraComponent>) {
                    ++cameraCount;
                } else if constexpr (std::is_same_v<T, MovementComponent>) {
                    ++movementCount;
                    if (!validResourcePath(value.tuningResource, ".fpsmove"))
                        add("movement.tuning",
                            "movement tuning must be a project-relative .fpsmove");
                } else if constexpr (std::is_same_v<T, PostProcessVolumeComponent>) {
                    ++postProcessVolumeCount;
                    if (const char *field = postProcessVolumeError(value))
                        add(std::string("post-process-volume.") + field,
                            "post-process volume value is outside its supported range");
                }
            },
            component);
        const auto *type = propertyType(component);
        if (type) {
            for (std::size_t fieldIndex = 0; fieldIndex < type->fieldCount; ++fieldIndex) {
                const auto &field = type->fields[fieldIndex];
                if (validatePropertyRange(field, field.get(component)))
                    continue;
                std::string code = std::string(type->name) + "." + field.name;
                if (std::string_view(type->name) == "collider")
                    code = "collider.enum";
                else if (std::string_view(type->name) == "weapon" &&
                         std::string_view(field.name) == "reload-seconds")
                    code = "weapon.reload";
                else if (std::string_view(type->name) == "animation" &&
                         std::string_view(field.name) == "playback-speed")
                    code = "animation.speed";
                else if (std::string_view(type->name) == "audio-emitter" &&
                         (std::string_view(field.name) == "minimum-distance" ||
                          std::string_view(field.name) == "maximum-distance"))
                    code = "audio.distance";
                if (std::none_of(errors.begin(), errors.end(),
                                 [&](const auto &error) { return error.code == code; }))
                    add(std::move(code), "value is outside its reflected range or enum set");
            }
        }
    }
    if (meshCount > 1)
        add("component.mesh", "only one mesh component is currently supported");
    if (colliderCount > 1)
        add("component.collider", "only one collider component is currently supported");
    if (weaponCount > 1)
        add("component.weapon", "only one weapon component is currently supported");
    if (animationCount > 1)
        add("component.animation", "only one animation component is currently supported");
    if (audioEmitterCount > 1)
        add("component.audio-emitter", "only one AudioEmitterComponent is currently supported");
    if (scriptCount > 1)
        add("component.script", "only one ScriptComponent is currently supported");
    if (destructibleCount > 1)
        add("component.destructible", "only one DestructibleComponent is currently supported");
    if (explosiveCount > 1)
        add("component.explosive", "only one ExplosiveComponent is currently supported");
    if (lightCount > 1)
        add("component.light", "only one LightComponent is currently supported");
    if (characterCount > 1)
        add("component.character", "only one CharacterComponent is currently supported");
    if (cameraCount > 1)
        add("component.camera", "only one CameraComponent is currently supported");
    if (movementCount > 1)
        add("component.movement", "only one MovementComponent is currently supported");
    if (postProcessVolumeCount > 1)
        add("component.post-process-volume",
            "only one PostProcessVolumeComponent is currently supported");
    if (animationCount) {
        const auto mesh = std::find_if(
            blueprint.components.begin(), blueprint.components.end(),
            [](const auto &component) { return std::holds_alternative<MeshComponent>(component); });
        if (mesh == blueprint.components.end() ||
            std::get<MeshComponent>(*mesh).meshResource.empty())
            add("animation.mesh", "AnimationComponent requires a skeletal MeshComponent resource");
    }
    return errors;
}

void saveGameObjectBlueprint(const std::filesystem::path &path,
                             const GameObjectBlueprint &blueprint) {
    const auto errors = validate(blueprint);
    if (!errors.empty())
        throw std::invalid_argument("cannot save game object: " + errors.front().code + ": " +
                                    errors.front().message);
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::setprecision(std::numeric_limits<float>::max_digits10);
    text << "fps-game-object " << gameObjectFormatVersion << "\nname "
         << std::quoted(blueprint.displayName) << '\n';
    for (const auto &component : blueprint.components)
        writeReflectedFields(text, component);
    static std::atomic<std::uint64_t> nextSaveId{0};
    const auto saveId = std::chrono::steady_clock::now().time_since_epoch().count() ^
                        nextSaveId.fetch_add(1, std::memory_order_relaxed);
    auto temporary = path;
    temporary += ".tmp-" + std::to_string(saveId);
    auto backup = path;
    backup += ".bak-" + std::to_string(saveId);
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output || !(output << text.str()))
            throw std::runtime_error("could not write temporary game-object asset");
    }
    std::error_code error;
    const bool existed = std::filesystem::exists(path);
    if (existed) {
        std::filesystem::rename(path, backup, error);
        if (error) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw std::runtime_error("could not preserve existing game-object asset");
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
        throw std::runtime_error("could not atomically replace game-object asset");
    }
    if (existed)
        std::filesystem::remove(backup, error);
}

GameObjectBlueprint loadGameObjectBlueprint(resources::ResourceManager &resources,
                                            const std::filesystem::path &relativePath) {
    auto source = resources.loadGameObject(relativePath);
    if (!source && source.info.state == resources::ResourceState::Failed)
        source = resources.reloadGameObject(relativePath);
    if (!source)
        throw std::runtime_error("game-object resource '" + source.info.id.value +
                                 "': " + source.info.diagnostic.describe());
    try {
        // v1 -> v2 adds no records, so the body is unchanged; v1 must not use v2 components.
        // v2 -> v3 retires numeric surfaces and inline destruction tuning (ADR 0048).
        // v3 -> v4 adds the light component (ADR 0050) without changing existing records.
        // v4 -> v5 adds light fields with defaults (ADR 0051); existing records are unchanged.
        static const std::vector<DocumentMigration> migrations{
            {1, [](std::string_view body) { return std::string(body); }},
            {2, [](std::string_view body) { return migrateBlueprintV2(body); }},
            {3, [](std::string_view body) { return std::string(body); }},
            {4, [](std::string_view body) { return std::string(body); }},
            // v5 -> v6 adds light fields with defaults (ADR 0053); records are unchanged.
            {5, [](std::string_view body) { return std::string(body); }},
            // v6 -> v7 adds the mesh `material` field (ADR 0054); records are unchanged.
            {6, [](std::string_view body) { return std::string(body); }},
            // v7 -> v8 registers Character, Camera and Movement composition components.
            {7, [](std::string_view body) { return std::string(body); }},
            // v8 -> v9 adds generic post-process volume composition (ADR 0058).
            {8, [](std::string_view body) { return std::string(body); }},
            // v9 -> v10 extends WeaponComponent (ADR 0064); records are unchanged.
            {9, [](std::string_view body) { return std::string(body); }},
            // v10 -> v11 adds WeaponComponent equip/holster/throw sounds; they default to none.
            {10, [](std::string_view body) { return std::string(body); }},
            // v11 -> v12 adds the pickup component; records are unchanged.
            {11, [](std::string_view body) { return std::string(body); }}};
        std::uint32_t sourceVersion = 0;
        {
            std::istringstream header(
                source.data->contents.substr(0, source.data->contents.find('\n')));
            std::string signature;
            header >> signature >> sourceVersion;
        }
        const auto migrated = migrateVersionedDocument(source.data->contents, "fps-game-object",
                                                       gameObjectFormatVersion, migrations);
        std::istringstream input(migrated);
        const auto header = line(input, "header");
        std::istringstream headerInput(header);
        std::string signature;
        unsigned version = 0;
        if (!(headerInput >> signature >> version) || signature != "fps-game-object" ||
            version != gameObjectFormatVersion)
            fail("version migration did not produce the current fps-game-object version");
        expectEnd(headerInput, "header");
        GameObjectBlueprint result;
        result.displayName = readQuotedLine(input, "name");
        for (std::string record; std::getline(input, record);) {
            if (trim(record).empty())
                continue;
            std::istringstream componentHeader(record);
            std::string keyword, type;
            if (!(componentHeader >> keyword >> type) || keyword != "component")
                fail("expected component record");
            expectEnd(componentHeader, "component header");
            if (type == "destructible" && sourceVersion < 2)
                fail("the destructible component requires fps-game-object version 2");
            if (type == "pickup" && sourceVersion < 12)
                fail("the pickup component requires fps-game-object version 12");
            if (type == "explosive" && sourceVersion < 3)
                fail("the explosive component requires fps-game-object version 3");
            if (type == "light" && sourceVersion < 4)
                fail("the light component requires fps-game-object version 4");
            if ((type == "character" || type == "camera" || type == "movement") &&
                sourceVersion < 8)
                fail("the pawn components require fps-game-object version 8");
            if (type == "post-process-volume" && sourceVersion < 9)
                fail("the post-process volume component requires fps-game-object version 9");
            result.components.emplace_back(readReflectedComponent(input, type));
        }
        if (input.bad())
            fail("document read failed");
        const auto errors = validate(result);
        if (!errors.empty())
            fail(errors.front().code + ": " + errors.front().message);
        return result;
    } catch (const std::exception &error) {
        resources.reportFailure(source.info.id, "validate game-object blueprint", error.what(),
                                "Repair the .fpsobj asset, then explicitly Reload it.");
        throw std::runtime_error("game-object resource '" + source.info.id.value +
                                 "': " + error.what());
    }
}

ResolvedGameObject resolveGameObjectInstance(resources::ResourceManager &resources,
                                             const std::filesystem::path &relativePath,
                                             const GameObjectOverrides &overrides) {
    auto blueprint = loadGameObjectBlueprint(resources, relativePath);
    const auto blueprintId = resources.identify(resources::ResourceKind::GameObject, relativePath);
    ResolvedGameObject resolved{blueprintId, blueprint.displayName, blueprint.components};
    auto weapon = std::find_if(
        resolved.components.begin(), resolved.components.end(),
        [](const auto &component) { return std::holds_alternative<WeaponComponent>(component); });
    if (overrides.weapon) {
        if (weapon == resolved.components.end())
            throw std::runtime_error("game-object instance overrides a missing WeaponComponent");
        applyOverrides(std::get<WeaponComponent>(*weapon), *overrides.weapon);
    }
    // Collider overrides (ADR 0049) replace only their fields. Overrides of a Blueprint that no
    // longer has a Collider are ignored rather than failing the level; the editor shows them.
    if (!overrides.collider.empty())
        for (auto &component : resolved.components)
            if (auto *collider = std::get_if<ColliderComponent>(&component))
                overrides.collider.applyTo(*collider);
    GameObjectBlueprint composed{resolved.displayName, resolved.components};
    const auto errors = validate(composed);
    if (!errors.empty())
        throw std::runtime_error("game-object instance override invalid: " + errors.front().code +
                                 ": " + errors.front().message);

    try {
        std::vector<resources::ResourceId> dependencies;
        std::shared_ptr<const resources::Mesh> animationMesh;
        for (const auto &component : resolved.components) {
            if (const auto *mesh = std::get_if<MeshComponent>(&component)) {
                if (!mesh->meshResource.empty()) {
                    const auto resource = resources.loadMesh(mesh->meshResource);
                    if (!resource)
                        throw std::runtime_error("mesh dependency unavailable: " +
                                                 resource.info.diagnostic.describe());
                    dependencies.push_back(resource.info.id);
                    animationMesh = resource.data;
                }
                if (!mesh->textureResource.empty()) {
                    const auto resource = resources.loadImage(mesh->textureResource);
                    if (!resource)
                        throw std::runtime_error("texture dependency unavailable: " +
                                                 resource.info.diagnostic.describe());
                    dependencies.push_back(resource.info.id);
                }
            }
            if (const auto *emitter = std::get_if<AudioEmitterComponent>(&component)) {
                const auto audio = resources.loadAudio(emitter->audioResource);
                if (!audio)
                    throw std::runtime_error("audio dependency unavailable: " +
                                             audio.info.diagnostic.describe());
                dependencies.push_back(audio.info.id);
            }
            if (const auto *script = std::get_if<ScriptComponent>(&component)) {
                const auto graph = resources.loadGraph(resources::ResourceKind::VisualScript,
                                                       script->graphResource);
                if (!graph)
                    throw std::runtime_error("script graph dependency unavailable: " +
                                             graph.info.diagnostic.describe());
                dependencies.push_back(graph.info.id);
            }
            if (const auto *character = std::get_if<CharacterComponent>(&component)) {
                if (!character->characterResource.empty()) {
                    const auto source = resources.loadText(resources::ResourceKind::Character,
                                                           character->characterResource);
                    if (!source)
                        throw std::runtime_error("character dependency unavailable: " +
                                                 source.info.diagnostic.describe());
                    (void)parseCharacter(source.data->contents);
                    dependencies.push_back(source.info.id);
                }
            }
            if (const auto *movement = std::get_if<MovementComponent>(&component)) {
                if (!movement->tuningResource.empty()) {
                    const auto source = resources.loadText(resources::ResourceKind::MovementTuning,
                                                           movement->tuningResource);
                    if (!source)
                        throw std::runtime_error("movement tuning dependency unavailable: " +
                                                 source.info.diagnostic.describe());
                    (void)parseMovementTuning(source.data->contents);
                    dependencies.push_back(source.info.id);
                }
            }
        }
        const auto animation = std::find_if(
            resolved.components.begin(), resolved.components.end(), [](const auto &component) {
                return std::holds_alternative<AnimationComponent>(component);
            });
        if (animation != resolved.components.end()) {
            if (!animationMesh || animationMesh->skeleton.empty())
                throw std::runtime_error("AnimationComponent requires a skeletal MeshComponent");
            const auto &settings = std::get<AnimationComponent>(*animation);
            if (!settings.graphResource.empty()) {
                const auto graph = resources.loadGraph(resources::ResourceKind::AnimationGraph,
                                                       settings.graphResource);
                if (!graph)
                    throw std::runtime_error("animation graph dependency unavailable: " +
                                             graph.info.diagnostic.describe());
                dependencies.push_back(graph.info.id);
            } else if (std::none_of(animationMesh->animations.begin(),
                                    animationMesh->animations.end(),
                                    [&](const auto &clip) { return clip.name == settings.clip; }))
                throw std::runtime_error("AnimationComponent clip '" + settings.clip +
                                         "' is not present in its mesh resource");
        }
        for (const auto &dependency : dependencies)
            resources.registerDependency(blueprintId, dependency);
    } catch (const std::exception &error) {
        resources.reportFailure(blueprintId, "resolve game-object dependencies", error.what(),
                                "Restore the referenced asset, then Reload the game object.",
                                resources::ResourceError::DependencyMissing);
        throw std::runtime_error("game-object resource '" + blueprintId.value +
                                 "' dependency failure: " + error.what());
    }
    return resolved;
}

ResolvedGameObjectInstance resolveGameObjectInstance(resources::ResourceManager &resources,
                                                     const Entity &instance) {
    if (!instance.gameObject || instance.gameObject->blueprintResource.empty())
        throw std::invalid_argument("scene entity has no game-object resource reference");
    auto composition = resolveGameObjectInstance(resources, instance.gameObject->blueprintResource,
                                                 instance.gameObject->overrides);
    auto resolvedEntity = instance;
    resolvedEntity.mesh = false;
    resolvedEntity.meshAsset.clear();
    resolvedEntity.textureAsset.clear();
    resolvedEntity.materialAsset.clear();
    resolvedEntity.tint = {1, 1, 1, 1};
    resolvedEntity.tiling = 1;
    resolvedEntity.collider = disabledCollider();
    resolvedEntity.collider.target = instance.collider.target;
    for (const auto &component : composition.components) {
        if (const auto *mesh = std::get_if<MeshComponent>(&component)) {
            resolvedEntity.mesh = true;
            resolvedEntity.meshAsset = mesh->meshResource;
            resolvedEntity.textureAsset = mesh->textureResource;
            resolvedEntity.materialAsset = mesh->materialResource;
            resolvedEntity.tint = mesh->tint;
            resolvedEntity.tiling = mesh->tiling;
        } else if (const auto *collider = std::get_if<ColliderComponent>(&component)) {
            resolvedEntity.collider.shape = collider->shape;
            resolvedEntity.collider.motion = collider->motion;
            resolvedEntity.collider.collisionEnabled = collider->collisionEnabled;
            resolvedEntity.collider.queryEnabled = collider->queryEnabled;
            resolvedEntity.collider.friction = collider->friction;
            resolvedEntity.collider.restitution = collider->restitution;
            resolvedEntity.collider.physicalMaterial = collider->physicalMaterial;
            resolvedEntity.collider.layer = collider->layer;
            resolvedEntity.collider.mask = collider->mask;
            resolvedEntity.collider.massKg = collider->massKg;
            resolvedEntity.collider.linearDamping = collider->linearDamping;
            resolvedEntity.collider.angularDamping = collider->angularDamping;
            resolvedEntity.collider.enableGravity = collider->enableGravity;
            resolvedEntity.collider.dragCoefficient = collider->dragCoefficient;
            resolvedEntity.collider.initialVelocity = {
                collider->initialVelocityX, collider->initialVelocityY, collider->initialVelocityZ};
        } else if (const auto *destructible = std::get_if<DestructibleComponent>(&component)) {
            // A scene instance's own destructible record overrides the Blueprint's (ADR 0047).
            if (!instance.destructible)
                resolvedEntity.destructible = *destructible;
        } else if (const auto *explosive = std::get_if<ExplosiveComponent>(&component)) {
            // Scene-level explosive records override the Blueprint's the same way (ADR 0048).
            if (!instance.explosive)
                resolvedEntity.explosive = *explosive;
        } else if (const auto *pickup = std::get_if<PickupComponent>(&component)) {
            resolvedEntity.pickup = *pickup;
        } else if (const auto *emitter = std::get_if<AudioEmitterComponent>(&component)) {
            // Scene-level audio records override the Blueprint's emitter (ADR 0050).
            if (!instance.audio)
                resolvedEntity.audio = *emitter;
        } else if (const auto *light = std::get_if<LightComponent>(&component)) {
            // A scene instance's own light record overrides the Blueprint's (ADR 0050).
            if (!instance.light)
                resolvedEntity.light = *light;
        } else if (const auto *volume = std::get_if<PostProcessVolumeComponent>(&component)) {
            if (!instance.postProcessVolume)
                resolvedEntity.postProcessVolume = *volume;
        }
    }
    // A scene instance may override the Blueprint's physical material (ADR 0048); the ADR 0049
    // collider override of the same field wins over this legacy record.
    if (!instance.collider.physicalMaterial.empty() &&
        !(instance.gameObject->overrides.collider.fields & ColliderFieldPhysicalMaterial))
        resolvedEntity.collider.physicalMaterial = instance.collider.physicalMaterial;
    return {std::move(resolvedEntity), std::move(composition)};
}

WeaponComponent loadWeaponComponent(resources::ResourceManager &resources,
                                    const std::filesystem::path &relativePath,
                                    const GameObjectOverrides &overrides) {
    const auto resolved = resolveGameObjectInstance(resources, relativePath, overrides);
    const auto found = std::find_if(
        resolved.components.begin(), resolved.components.end(),
        [](const auto &component) { return std::holds_alternative<WeaponComponent>(component); });
    if (found == resolved.components.end())
        throw std::runtime_error("game-object resource has no WeaponComponent");
    return std::get<WeaponComponent>(*found);
}

} // namespace fps::scene
